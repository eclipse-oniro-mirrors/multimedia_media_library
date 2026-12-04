/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#define MLOG_TAG "MediaLakeCheck"

#include "media_lake_check.h"
#include "media_path_utils.h"

#include <sys/stat.h>
#include <unordered_map>
#include <unordered_set>

#include "parameters.h"

#include "asset_accurate_refresh.h"
#include "check_audit_reporter.h"
#include "check_scene.h"
#include "dfx_utils.h"
#include "file_scan_utils.h"
#include "lake_check_decision.h"
#include "media_column.h"
#include "media_log.h"
#include "media_file_utils.h"
#include "media_file_monitor_rdb_utils.h"
#include "media_lake_album.h"
#include "media_path_utils.h"
#include "media_thread.h"
#include "medialibrary_errno.h"
#include "medialibrary_notify.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "moving_photo_file_utils.h"
#include "photo_album_column.h"
#include "result_set_utils.h"
#include "userfile_manager_types.h"

namespace OHOS::Media {
using namespace AccurateRefresh;
namespace {
    constexpr int COLUMN_INDEX_MEDIA_ID = 0;
    constexpr int COLUMN_INDEX_STORAGE_PATH = 1;
    constexpr int COLUMN_INDEX_DATE_TAKEN = 2;
}
const char* MEDIA_IN_LAKE_CHECK_TIME = "persist.multimedia.medialibrary.in.lake.check_time"; // s
const char* MEDIA_IN_LAKE_CHECK_PRIVACY_TIME = "persist.multimedia.medialibrary.in.lake.check_privacy_time"; // s
// LCOV_EXCL_START
bool MediaInLakeNeedCheck()
{
    int64_t nowTime = MediaFileUtils::UTCTimeSeconds();
    int64_t defaultValueTime = 0;
    bool isDefaultAccount = FileScanUtils::IsDefaultAccount();
    int64_t lastTime = 0;
    if (isDefaultAccount) {
        lastTime = system::GetIntParameter(MEDIA_IN_LAKE_CHECK_TIME, defaultValueTime);
    } else {
        lastTime = system::GetIntParameter(MEDIA_IN_LAKE_CHECK_PRIVACY_TIME, defaultValueTime);
    }
    if (lastTime == 0) {
        int64_t initCheckTime = 0;
        constexpr int64_t initTimeout = 71 * 60 * 60;
        if (nowTime > initTimeout) {
            initCheckTime = nowTime - initTimeout;
        } else {
            initCheckTime = initTimeout;
        }
        int32_t ret = 0;
        if (isDefaultAccount) {
            ret = system::SetParameter(MEDIA_IN_LAKE_CHECK_TIME, std::to_string(initCheckTime));
        } else {
            ret = system::SetParameter(MEDIA_IN_LAKE_CHECK_PRIVACY_TIME, std::to_string(initCheckTime));
        }
        MEDIA_INFO_LOG("Set init time in lake check, ret:%{public}d, nowTime: %{public}" PRId64 ", checkTime: "
            "%{public}" PRId64, ret, nowTime, initCheckTime);
        lastTime = initCheckTime;
    }
    constexpr int64_t timeout = 72 * 60 * 60;
    if (nowTime > lastTime + timeout) {
        MEDIA_INFO_LOG("timeout in lake check, nowTime: %{public}" PRId64 ", last checkTime: %{public}" PRId64, nowTime, lastTime);
        return true;
    }
    return false;
}

void MediaInLakeSetCheckFinish()
{
    auto now = MediaFileUtils::UTCTimeSeconds();
    std::string keyValue = std::to_string(now);
    bool isDefaultAccount = FileScanUtils::IsDefaultAccount();
    int32_t ret = 0;
    if (isDefaultAccount) {
        ret = system::SetParameter(MEDIA_IN_LAKE_CHECK_TIME, keyValue);
    } else {
        ret = system::SetParameter(MEDIA_IN_LAKE_CHECK_PRIVACY_TIME, keyValue);
    }
    MEDIA_INFO_LOG("Set in lake check finish, ret: %{public}d", ret);
}

int32_t GetAllInLakeAssetsByAlbumId(int32_t albumId, std::unordered_set<int32_t>& fileIds)
{
    NativeRdb::AbsRdbPredicates queryPredicates(PhotoColumn::PHOTOS_TABLE);
    queryPredicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, albumId);
    queryPredicates.EqualTo(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, FileSourceType::MEDIA_HO_LAKE);
    std::vector<std::string> columns = {MediaColumn::MEDIA_ID};
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "GetAllInLakeAssetsByAlbumId failed. rdbStorePtr is null");
    auto resultSet = rdbStore->Query(queryPredicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "GetAllInLakeAssetsByAlbumId failed. resultSet is null");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t fileId = 0;
        if (resultSet->GetInt(0, fileId) == NativeRdb::E_OK) {
            fileIds.insert(fileId);
        }
    }
    resultSet->Close();

    return E_OK;
}

inline void RemoveScannerFileId(std::unordered_set<int32_t>& fileIds, const std::vector<int32_t>& scannerFileIds)
{
    for (auto fileId: scannerFileIds) {
        fileIds.erase(fileId);
    }
}

std::vector<std::string> GetQueryFileIdsStr(const std::unordered_set<int32_t>& fileIds)
{
    std::vector<std::string> fileIdsStr;
    fileIdsStr.reserve(fileIds.size());
    for (auto fileId : fileIds) {
        fileIdsStr.push_back(std::to_string(fileId));
    }

    return fileIdsStr;
}

int32_t GetAllInLakeAssetsByAlbumId(const std::vector<std::string>& fileIdsStr,
    std::vector<int32_t>& fileIds, std::vector<std::string>& paths)
{
    NativeRdb::AbsRdbPredicates queryPredicates(PhotoColumn::PHOTOS_TABLE);
    queryPredicates.In(MediaColumn::MEDIA_ID, fileIdsStr);
    std::vector<std::string> columns = {MediaColumn::MEDIA_ID, PhotoColumn::PHOTO_STORAGE_PATH};
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "GetAllInLakeAssetsByAlbumId failed. rdbStorePtr is null");
    auto resultSet = rdbStore->Query(queryPredicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "GetAllInLakeAssetsByAlbumId failed. resultSet is null");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t fileId = 0;
        std::string path;
        if (resultSet->GetInt(COLUMN_INDEX_MEDIA_ID, fileId) == NativeRdb::E_OK &&
            resultSet->GetString(COLUMN_INDEX_STORAGE_PATH, path) == NativeRdb::E_OK) {
            fileIds.emplace_back(fileId);
            paths.emplace_back(std::move(path));
        }
    }
    resultSet->Close();
    return E_OK;
}

inline int32_t GetThumbByFileId(int32_t albumId, const std::vector<std::string> &fileIdStrs,
    std::vector<int32_t> &fileIds, std::vector<int64_t> &dateTakens, std::vector<std::string> &paths)
{
    NativeRdb::AbsRdbPredicates queryPredicates(PhotoColumn::PHOTOS_TABLE);
    queryPredicates.In(MediaColumn::MEDIA_ID, fileIdStrs);
    queryPredicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, albumId);
    queryPredicates.EqualTo(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, std::to_string(FileSourceType::MEDIA_HO_LAKE));

    std::vector<std::string> columns = {MediaColumn::MEDIA_ID, PhotoColumn::PHOTO_STORAGE_PATH,
        MediaColumn::MEDIA_DATE_TAKEN};
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "GetAllInLakeAssetsByAlbumId failed. rdbStorePtr is null");
    auto resultSet = rdbStore->Query(queryPredicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "GetAllInLakeAssetsByAlbumId failed. resultSet is null");
    fileIds.reserve(fileIdStrs.size());
    dateTakens.reserve(fileIdStrs.size());
    paths.reserve(fileIdStrs.size());
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t fileId;
        int64_t dateTaken;
        std::string path;
        if (resultSet->GetInt(COLUMN_INDEX_MEDIA_ID, fileId) == NativeRdb::E_OK &&
            resultSet->GetString(COLUMN_INDEX_STORAGE_PATH, path) == NativeRdb::E_OK &&
            resultSet->GetLong(COLUMN_INDEX_DATE_TAKEN, dateTaken) == NativeRdb::E_OK) {
            paths.emplace_back(std::move(path));
            fileIds.emplace_back(fileId);
            dateTakens.emplace_back(dateTaken);
        }
    }
    resultSet->Close();

    return E_OK;
}

inline void DeleteAssetInfoByFileId(int32_t albumId, const std::vector<std::string> &fileIdStrs)
{
    std::vector<int32_t> fileIds;
    std::vector<int64_t> dateTakens;
    std::vector<std::string> paths;
    auto ret = GetThumbByFileId(albumId, fileIdStrs, fileIds, dateTakens, paths);
    CHECK_AND_RETURN_LOG(ret == E_OK, "GetThumbByFileId failed, ret: %{public}d", ret);
    for (size_t i = 0; i < fileIds.size(); ++i) {
        MediaFileMonitorRdbUtils::DeleteRelatedResource(paths[i],
            std::to_string(fileIds[i]), std::to_string(dateTakens[i]));
    }
}

inline int32_t DeleteDbAssetsByFileIds(int32_t albumId, const std::vector<std::string> &fileIdStrs)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, 0, "DeleteDbAssetsByFileIds failed. rdbStorePtr is null");

    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.In(MediaColumn::MEDIA_ID, fileIdStrs);
    predicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, albumId);
    predicates.EqualTo(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, std::to_string(FileSourceType::MEDIA_HO_LAKE));

    int deletedCount = 0;
    AccurateRefresh::AssetAccurateRefresh assetRefresh;
    int err = assetRefresh.Delete(deletedCount, predicates);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, 0, "Failed to delete assets, err: %{public}d, fileIds: %{public}zu",
        err, fileIdStrs.size());

    assetRefresh.RefreshAlbum();
    assetRefresh.Notify();
    MEDIA_INFO_LOG("DeleteDbAssetsByFileIds deleted %{public}d assets for %{public}zu fileIds",
        deletedCount, fileIdStrs.size());
    return deletedCount;
}

inline void NotifyAssetChange(int fileId)
{
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_LOG(watch != nullptr, "Can not get MediaLibraryNotify Instance");
    watch->Notify(PhotoColumn::PHOTO_URI_PREFIX + std::to_string(fileId),
        NotifyType::NOTIFY_REMOVE);
}

int32_t DeleteInLakeAssets(int32_t albumId, const std::unordered_set<int32_t>& fileIds, int32_t& deleteNum)
{
    deleteNum = 0;
    if (fileIds.empty()) {
        return E_OK;
    }

    auto fileIdStrs = GetQueryFileIdsStr(fileIds);
    std::set<std::string> analysisAlbumIds;
    MediaLibraryRdbUtils::QueryAnalysisAlbumIdOfAssets(fileIdStrs, analysisAlbumIds);
    std::vector<std::string> albumIds(analysisAlbumIds.begin(), analysisAlbumIds.end());

    // 删除缩略图
    DeleteAssetInfoByFileId(albumId, fileIdStrs);

    // 删除并通知
    deleteNum = DeleteDbAssetsByFileIds(albumId, fileIdStrs);
    CHECK_AND_RETURN_RET_LOG(deleteNum > 0, E_ERR, "No valid delete assets");
    for (auto fileId : fileIds) {
        NotifyAssetChange(fileId);
    }
    MediaFileMonitorRdbUtils::NotifyAlbums(albumIds, AlbumNotifyType::ANALYSIS_ALBUM);
    return E_OK;
}

inline bool FileExists(const char* path)
{
    struct stat st;
    return stat(path, &st) == 0;   // 0 成功 -> 存在
}

void CheckAndDeleteAssetRecord(int32_t albumId, std::unordered_set<int32_t>& fileIds, int32_t& deleteNum)
{
    if (fileIds.empty()) {
        return;
    }
    auto fileIdsIn = GetQueryFileIdsStr(fileIds);
    std::vector<int32_t> fileIdsTmp;
    std::vector<std::string> paths;
    fileIdsTmp.reserve(fileIds.size());
    paths.reserve(fileIds.size());
    auto ret = GetAllInLakeAssetsByAlbumId(fileIdsIn, fileIdsTmp, paths);
    CHECK_AND_RETURN_LOG(ret == E_OK, "GetAllInLakeAssetsByAlbumId failed. ret: %{public}d", ret);
    for (size_t i = 0; i < paths.size(); ++i) {
        if (FileExists(paths[i].c_str())) {
            fileIds.erase(fileIdsTmp[i]);
        } else {
            MEDIA_INFO_LOG("Need delete file, id: %{public}d, path: %{public}s", fileIdsTmp[i],
                DfxUtils::GetSafePath(paths[i]).c_str());
        }
    }
    DeleteInLakeAssets(albumId, fileIds, deleteNum);
}

void CheckAndIfNeedDeleteAssets(int32_t albumId, const std::vector<int32_t>& scannerFileIds, int32_t& deleteNum)
{
    std::unordered_set<int32_t> fileIdsInDb;
    fileIdsInDb.reserve(scannerFileIds.size() + 1);
    GetAllInLakeAssetsByAlbumId(albumId, fileIdsInDb);
    MEDIA_INFO_LOG("photo album: %{public}d, assetsInDb: %{public}zu, scannerFiles: %{public}zu", albumId,
        fileIdsInDb.size(), scannerFileIds.size());
    RemoveScannerFileId(fileIdsInDb, scannerFileIds);
    CheckAndDeleteAssetRecord(albumId, fileIdsInDb, deleteNum);
}

int32_t GetAllInLakePhotoAlbum(std::vector<std::string>& paths)
{
    NativeRdb::AbsRdbPredicates queryPredicates(PhotoAlbumColumns::TABLE);
    std::vector<std::string> albumTypes {
        std::to_string(PhotoAlbumType::SOURCE),
        std::to_string(PhotoAlbumType::USER)
    };
    queryPredicates.In(PhotoAlbumColumns::ALBUM_TYPE, albumTypes);
    std::vector<std::string> columns = {PhotoAlbumColumns::ALBUM_LPATH};
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "GetAllInLakeAlbum failed. rdbStorePtr is null");
    auto resultSet = rdbStore->Query(queryPredicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "GetAllInLakeAlbum failed. resultSet is null");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string path;
        if (resultSet->GetString(0, path) == NativeRdb::E_OK) {
            paths.emplace_back(std::move(path));
        }
    }
    resultSet->Close();
    return E_OK;
}

inline std::string LPathToInLakeRealPath(const std::string &uri)
{
    const std::string inLakeRoot = "/storage/media/local/files/Docs/HO_DATA_EXT_MISC";
    return inLakeRoot + uri;
}

bool CheckAndIfNeedDeletePhotoAlbum(int32_t& deletePhotoNum, std::function<bool()> isInterrupted)
{
    MEDIA_INFO_LOG("CheckAndIfNeedDeletePhotoAlbum enter");
    deletePhotoNum = 0;
    std::vector<std::string> paths;
    GetAllInLakePhotoAlbum(paths);
    for (const auto& path: paths) {
        if (isInterrupted()) {
            MEDIA_WARN_LOG("interrupted, stop lake check, lPath: %{public}s", DfxUtils::GetSafePath(path).c_str());
            return false;
        }

        std::string lakeRealPath = LPathToInLakeRealPath(path);
        if (!FileExists(lakeRealPath.c_str())) {
            MEDIA_INFO_LOG("delete photo album, lake_path: %{public}s",
                FileScanUtils::GarbleFilePath(lakeRealPath).c_str());
            // Delete PhotoAblbum
            auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
            int32_t perDelNum = 0;
            MediaFileMonitorRdbUtils::DeleteLakeDirByLakePath(lakeRealPath, rdbStore, &perDelNum);
            deletePhotoNum += perDelNum;
        } else {
            MEDIA_DEBUG_LOG("photo album in lake, lPath: %{public}s", MediaPathUtils::DesensitizePath(path).c_str());
        }
    }
    MEDIA_INFO_LOG("CheckAndIfNeedDeletePhotoAlbum exit");
    return true;
}

void ClearLakeAlbum()
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "ClearLakeAlbum failed. rdbStore is nullptr");

    NativeRdb::AbsRdbPredicates predicates(LAKE_ALBUM_TABLE);
    std::string whereClause =
        "NOT EXISTS (SELECT 1 FROM PhotoAlbum WHERE PhotoAlbum.album_id = LakeAlbum.album_id)";
    predicates.SetWhereClause(whereClause);
    int32_t deletedRows = 0;
    int32_t ret = rdbStore->Delete(deletedRows, predicates);
    if (ret != NativeRdb::E_OK || deletedRows < 0) {
        MEDIA_ERR_LOG("ClearLakeAlbum failed, ret: %{public}d, deletedRows: %{public}d", ret, deletedRows);
        return;
    }
    MEDIA_INFO_LOG("ClearLakeAlbum succeeded, deletedRows: %{public}d", deletedRows);
}

std::vector<ConsistencyCheck::PhotoRecord> GetLakePhotoRecords(int32_t lastFileId, int32_t batchSize,
    const std::vector<int64_t> &timePendings, std::shared_ptr<NativeRdb::RdbStore> rdbStore)
{
    std::vector<ConsistencyCheck::PhotoRecord> records;
    rdbStore = rdbStore != nullptr ? rdbStore : MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, records, "rdbStore is nullptr");

    static const std::vector<int64_t> DEFAULT_TIME_PENDINGS = {TIME_PENDING_HIDE_IN_PROGRESS,
        TIME_PENDING_HIDE_RESERVED, TIME_PENDING_HIDE_PROCESSING};
    std::vector<int64_t> pendings = timePendings.empty() ? DEFAULT_TIME_PENDINGS : timePendings;
    std::string placeholders;
    for (size_t i = 0; i < pendings.size(); i++) {
        placeholders += (i == 0) ? "?" : ", ?";
    }
    std::string querySql = "SELECT file_id, storage_path, data, position, display_name, "
        "file_source_type, cloud_id, date_modified, date_taken, subtype, moving_photo_effect_mode, "
        "original_subtype, hidden, hidden_time, date_trashed, time_pending, size "
        "FROM Photos WHERE file_id > ? AND file_source_type IN (?, ?) AND storage_path IS NOT NULL AND "
        "storage_path <> '' AND position IN (?, ?) AND time_pending IN (" + placeholders +
        ") AND sync_status = 0 AND clean_flag = 0 AND is_temp = 0 ORDER BY file_id LIMIT ?";
    std::vector<NativeRdb::ValueObject> args = {lastFileId,
        static_cast<int32_t>(FileSourceType::MEDIA), static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE),
        static_cast<int32_t>(PhotoPositionType::LOCAL), static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD)};
    for (auto tp : pendings) {
        args.push_back(NativeRdb::ValueObject(static_cast<int32_t>(tp)));
    }
    args.push_back(batchSize);
    auto resultSet = rdbStore->QuerySql(querySql, args);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, records, "GetLakePhotoRecords failed. resultSet is nullptr");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        ConsistencyCheck::PhotoRecord record;
        record.fileId = GetInt32Val(MediaColumn::MEDIA_ID, resultSet);
        record.storagePath = GetStringVal(PhotoColumn::PHOTO_STORAGE_PATH, resultSet);
        record.data = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
        record.position = GetInt32Val(PhotoColumn::PHOTO_POSITION, resultSet);
        record.displayName = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
        record.fileSourceType = GetInt32Val(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, resultSet);
        record.cloudId = GetStringVal(PhotoColumn::PHOTO_CLOUD_ID, resultSet);
        record.dateModified = GetInt64Val(MediaColumn::MEDIA_DATE_MODIFIED, resultSet);
        record.dateTaken = GetInt64Val(MediaColumn::MEDIA_DATE_TAKEN, resultSet);
        record.subtype = GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet);
        record.effectMode = GetInt32Val(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, resultSet);
        record.originalSubType = GetInt32Val(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, resultSet);
        record.hidden = GetInt32Val(MediaColumn::MEDIA_HIDDEN, resultSet);
        record.hiddenTime = GetInt64Val(PhotoColumn::PHOTO_HIDDEN_TIME, resultSet);
        record.dateTrashed = GetInt64Val(MediaColumn::MEDIA_DATE_TRASHED, resultSet);
        record.timePending = GetInt64Val(MediaColumn::MEDIA_TIME_PENDING, resultSet);
        record.size = GetInt64Val(MediaColumn::MEDIA_SIZE, resultSet);
        records.emplace_back(record);
    }
    resultSet->Close();
    MEDIA_INFO_LOG("GetLakePhotoRecords size: %{public}zu", records.size());
    return records;
}

static void AuditLakePhotoAction(const ConsistencyCheck::PhotoRecord &record, LakeRepairAction action)
{
    static const std::unordered_map<LakeRepairAction, std::pair<std::string, std::string>> actionInfoMap = {
        {LakeRepairAction::NORMALIZE_TO_LAKE, {"NORMALIZE_TO_LAKE", "file at storage_path, normalize to lake visible"}},
        {LakeRepairAction::NORMALIZE_TO_DATA, {"NORMALIZE_TO_DATA", "file at data path, normalize to hidden/trashed"}},
        {LakeRepairAction::DEDUP_KEEP_STORAGE, {"DEDUP_KEEP_STORAGE", "keep storage_path, delete data file + temp"}},
        {LakeRepairAction::DEDUP_KEEP_DATA, {"DEDUP_KEEP_DATA", "keep data path, delete storagePath file + temp"}},
    };
    auto it = actionInfoMap.find(action);
    CHECK_AND_RETURN_LOG(it != actionInfoMap.end(), "unknown action: %{public}d", static_cast<int32_t>(action));
    const auto& [type, reason] = it->second;
    CheckAuditReporter::ReportPhoto(record, type, std::to_string(static_cast<int32_t>(CheckScene::LAKE)));
    MEDIA_INFO_LOG("audit %{public}s, type: %{public}s, reason: %{public}s",
        record.ToString().c_str(), type.c_str(), reason.c_str());
}

template<typename Updater>
static int32_t NormalizeToLakeImpl(Updater &updater, const ConsistencyCheck::PhotoRecord &record)
{
    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, record.fileId);
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
    values.PutInt(MediaColumn::MEDIA_HIDDEN, 0);
    values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, 0);
    values.PutLong(MediaColumn::MEDIA_DATE_TRASHED, 0);
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
    int32_t changedRows = 0;
    return updater.Update(changedRows, values, predicates);
}

template<typename Updater>
static int32_t NormalizeToDataImpl(Updater &updater, const ConsistencyCheck::PhotoRecord &record)
{
    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, record.fileId);
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA));
    int64_t now = MediaFileUtils::UTCTimeMilliSeconds();
    if (record.hidden == 1 && record.hiddenTime > 0) {
    } else if (record.hidden == 1 && record.hiddenTime == 0) {
        values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, now);
    } else if (record.hidden == 0 && record.dateTrashed > 0) {
        values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, 0);
    } else {
        values.PutInt(MediaColumn::MEDIA_HIDDEN, 1);
        values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, now);
    }
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
    int32_t changedRows = 0;
    return updater.Update(changedRows, values, predicates);
}

template<typename Updater>
static int32_t DedupKeepStorageImpl(Updater &updater, const ConsistencyCheck::PhotoRecord &record)
{
    int32_t ret = NormalizeToLakeImpl(updater, record);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    if (MediaFileUtils::DeleteFileSafe(MediaPathUtils::GetTempFilePath(record.data)) == E_OK) {
        MEDIA_INFO_LOG("temp data file deleted, skip final path, id: %{public}d", record.fileId);
        return E_OK;
    }
    MediaFileUtils::DeleteFileSafe(record.data);
    return E_OK;
}

static bool IsStoragePathReferenced(const ConsistencyCheck::PhotoRecord &record)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, true, "rdbStore is nullptr");
    const std::string sql = "SELECT 1 FROM Photos WHERE file_source_type = ? AND storage_path = ? AND "
        "file_id <> ? LIMIT 1";
    std::vector<NativeRdb::ValueObject> args = {FileSourceType::MEDIA_HO_LAKE, record.storagePath, record.fileId};
    auto resultSet = rdbStore->QuerySql(sql, args);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, true, "query failed");
    bool referenced = resultSet->GoToFirstRow() == E_OK;
    resultSet->Close();
    if (referenced) {
        MEDIA_WARN_LOG("storagePath referenced by other records, id: %{public}d, storagePath: %{public}s",
            record.fileId, DfxUtils::GetSafePath(record.storagePath).c_str());
    }
    return referenced;
}

template<typename Updater>
static int32_t DedupKeepDataImpl(Updater &updater, const ConsistencyCheck::PhotoRecord &record)
{
    int32_t ret = NormalizeToDataImpl(updater, record);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    if (MediaFileUtils::DeleteFileSafe(MediaPathUtils::GetTempFilePath(record.storagePath)) == E_OK) {
        MEDIA_INFO_LOG("temp storagePath file deleted, skip final path, id: %{public}d", record.fileId);
        return E_OK;
    }
    if (!IsStoragePathReferenced(record)) {
        MediaFileUtils::DeleteFileSafe(record.storagePath);
    }
    return E_OK;
}

template<typename Updater>
static int32_t RepairLakePhotoImpl(Updater &updater, const ConsistencyCheck::PhotoRecord &record)
{
    bool isMovingPhoto = MovingPhotoFileUtils::IsMovingPhoto(record.subtype, record.effectMode,
        record.originalSubType);
    LakeFileStatus dataPathStatus = CheckPhotoFileStatus(record.data, record.size, isMovingPhoto);
    LakeFileStatus storagePathStatus = CheckPhotoFileStatus(record.storagePath, record.size, false);
    LakeRepairAction action = DecideLakeAction(dataPathStatus, storagePathStatus, record);

    MEDIA_INFO_LOG("repair id: %{public}d, dataPathStatus: %{public}d, storagePathStatus: %{public}d, "
        "action: %{public}d",
        record.fileId, static_cast<int32_t>(dataPathStatus), static_cast<int32_t>(storagePathStatus),
        static_cast<int32_t>(action));

    if (action == LakeRepairAction::SKIP_MESSY) {
        MEDIA_WARN_LOG("skip messy, id: %{public}d, dataPathStatus: %{public}d, storagePathStatus: %{public}d, "
            "size: %{public}" PRId64 ", storagePath: %{public}s, data: %{public}s",
            record.fileId, static_cast<int32_t>(dataPathStatus), static_cast<int32_t>(storagePathStatus),
            record.size, DfxUtils::GetSafePath(record.storagePath).c_str(),
            DfxUtils::GetSafePath(record.data).c_str());
        return E_OK;
    }

    int32_t ret = E_OK;
    switch (action) {
        case LakeRepairAction::NORMALIZE_TO_LAKE:
            ret = NormalizeToLakeImpl(updater, record);
            break;
        case LakeRepairAction::NORMALIZE_TO_DATA:
            ret = NormalizeToDataImpl(updater, record);
            break;
        case LakeRepairAction::DEDUP_KEEP_STORAGE:
            ret = DedupKeepStorageImpl(updater, record);
            break;
        case LakeRepairAction::DEDUP_KEEP_DATA:
            ret = DedupKeepDataImpl(updater, record);
            break;
        default:
            break;
    }
    CHECK_AND_RETURN_RET(ret == E_OK && action != LakeRepairAction::NONE, ret);
    AuditLakePhotoAction(record, action);
    return ret;
}

int32_t RepairLakePhoto(AccurateRefresh::AssetAccurateRefresh &assetRefresh,
    const ConsistencyCheck::PhotoRecord &record)
{
    return RepairLakePhotoImpl(assetRefresh, record);
}

void RepairLakePhotos(AccurateRefresh::AssetAccurateRefresh &assetRefresh, const std::vector<int64_t> &timePendings)
{
    constexpr int32_t BATCH_SIZE = 100;
    int32_t lastFileId = 0;
    int32_t totalRepaired = 0;
    int32_t batchCount = 0;
    int64_t totalTimeStart = MediaFileUtils::UTCTimeMilliSeconds();
    std::vector<ConsistencyCheck::PhotoRecord> records;
    do {
        int64_t batchStart = MediaFileUtils::UTCTimeMilliSeconds();
        int32_t repairedCount = 0;
        records = GetLakePhotoRecords(lastFileId, BATCH_SIZE, timePendings);
        for (const auto &record : records) {
            lastFileId = record.fileId;
            repairedCount += (RepairLakePhotoImpl(assetRefresh, record) == E_OK);
        }
        assetRefresh.RefreshAlbum();
        assetRefresh.Notify();
        batchCount++;
        totalRepaired += repairedCount;
        int64_t batchEnd = MediaFileUtils::UTCTimeMilliSeconds();
        MEDIA_INFO_LOG("batch %{public}d: records=%{public}zu, repaired=%{public}d, timeCostInMs=%{public}" PRId64,
            batchCount, records.size(), repairedCount, batchEnd - batchStart);
    } while (records.size() == BATCH_SIZE);
    int64_t totalTimeEnd = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("repair done: timePendings=%{public}zu, batches=%{public}d, totalRepaired=%{public}d, totalTimeInMs"
        "=%{public}" PRId64, timePendings.size(), batchCount, totalRepaired, totalTimeEnd - totalTimeStart);
}

void RepairLakePhotos(std::shared_ptr<NativeRdb::RdbStore> rdbStore, const std::vector<int64_t> &timePendings)
{
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "rdbStore is nullptr");
    constexpr int32_t BATCH_SIZE = 100;
    int32_t lastFileId = 0;
    int32_t totalRepaired = 0;
    int32_t batchCount = 0;
    int64_t totalTimeStart = MediaFileUtils::UTCTimeMilliSeconds();
    std::vector<ConsistencyCheck::PhotoRecord> records;
    do {
        int64_t batchStart = MediaFileUtils::UTCTimeMilliSeconds();
        records = GetLakePhotoRecords(lastFileId, BATCH_SIZE, timePendings, rdbStore);
        int32_t repairedCount = 0;
        for (const auto &record : records) {
            lastFileId = record.fileId;
            repairedCount += (RepairLakePhotoImpl(*rdbStore, record) == E_OK);
        }
        batchCount++;
        totalRepaired += repairedCount;
        int64_t batchEnd = MediaFileUtils::UTCTimeMilliSeconds();
        MEDIA_INFO_LOG("batch %{public}d: records=%{public}zu, repaired=%{public}d, timeCostInMs=%{public}" PRId64,
            batchCount, records.size(), repairedCount, batchEnd - batchStart);
    } while (records.size() == BATCH_SIZE);
    int64_t totalTimeEnd = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("repair done: timePendings=%{public}zu, batches=%{public}d, totalRepaired=%{public}d, totalTimeInMs"
        "=%{public}" PRId64, timePendings.size(), batchCount, totalRepaired, totalTimeEnd - totalTimeStart);
}

void ResetLakeHideReservedPhotos(AccurateRefresh::AssetAccurateRefresh &assetRefresh)
{
    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_TIME_PENDING, static_cast<int32_t>(TIME_PENDING_HIDE_RESERVED));
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
    int32_t changedRows = 0;
    int32_t ret = assetRefresh.Update(changedRows, values, predicates);
    MEDIA_INFO_LOG("ResetLakeHideReservedPhotos, ret: %{public}d, changedRows: %{public}d", ret, changedRows);
}

void RepairHidePendingPhotos()
{
    AccurateRefresh::AssetAccurateRefresh refresh;
    ResetLakeHideReservedPhotos(refresh);
    RepairLakePhotos(refresh, {static_cast<int64_t>(TIME_PENDING_HIDE_PROCESSING)});
}
// LCOV_EXCL_STOP
}