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

#include <algorithm>
#include <sys/stat.h>
#include <unordered_set>

#include "parameters.h"

#include "asset_accurate_refresh.h"
#include "dfx_utils.h"
#include "file_scan_utils.h"
#include "lake_repair_audit.h"
#include "lake_repair_executor.h"
#include "media_column.h"
#include "media_file_monitor_rdb_utils.h"
#include "media_file_utils.h"
#include "media_lake_album.h"
#include "media_log.h"
#include "media_path_utils.h"
#include "medialibrary_errno.h"
#include "medialibrary_notify.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "consistency_check_manager.h"
#include "medialibrary_rdb_helper.h"
#include "operation_persistence.h"
#include "photo_album_column.h"
#include "recovery_scope.h"
#include "task_coordinator.h"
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
        placeholders += (i == 0) ? std::to_string(pendings[i]) : ", " + std::to_string(pendings[i]);
    }
    std::string querySql = "SELECT file_id, storage_path, data, position, display_name, "
        "file_source_type, cloud_id, date_modified, date_taken, subtype, moving_photo_effect_mode, "
        "original_subtype, hidden, hidden_time, date_trashed, time_pending, size "
        "FROM Photos WHERE file_id > ? AND file_source_type IN (?, ?) AND storage_path IS NOT NULL AND "
        "storage_path <> '' AND position IN (?, ?) AND time_pending IN (" + placeholders +
        ") AND sync_status = 0 AND clean_flag = 0 AND is_temp = 0 ORDER BY file_id LIMIT ?";
    std::vector<NativeRdb::ValueObject> args = {lastFileId,
        static_cast<int32_t>(FileSourceType::MEDIA), static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE),
        static_cast<int32_t>(PhotoPositionType::LOCAL), static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD),
        batchSize};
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

int32_t ResetLakeHideReservedPhotos(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<std::string> &fileIds)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, 0, "rdbStore is nullptr");
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), 0, "fileIds is empty");
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
    values.PutLong(PhotoColumn::PHOTO_CHANGE_TIME, MediaFileUtils::UTCTimeMilliSeconds());
    constexpr size_t CHUNK_SIZE = 1000;
    int32_t totalChanged = 0;
    for (size_t begin = 0; begin < fileIds.size(); begin += CHUNK_SIZE) {
        size_t end = std::min(begin + CHUNK_SIZE, fileIds.size());
        std::vector<std::string> chunk(fileIds.begin() + begin, fileIds.begin() + end);
        NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
        predicates.EqualTo(MediaColumn::MEDIA_TIME_PENDING, static_cast<int32_t>(TIME_PENDING_HIDE_RESERVED));
        predicates.In(MediaColumn::MEDIA_ID, chunk);
        int32_t changedRows = 0;
        int32_t ret = MediaLibraryRdbHelper::ExecSqlWithRetry([&]() {
            return rdbStore->Update(changedRows, values, predicates);
        });
        totalChanged += changedRows;
        MEDIA_INFO_LOG("ResetLakeHideReservedPhotos chunk: begin=%{public}zu, count=%{public}zu, ret=%{public}d, "
            "changedRows=%{public}d", begin, chunk.size(), ret, changedRows);
        CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, totalChanged, "reset chunk failed ret=%{public}d", ret);
    }
    MEDIA_INFO_LOG("ResetLakeHideReservedPhotos done: totalChanged=%{public}d, totalFileIds=%{public}zu",
        totalChanged, fileIds.size());
    return totalChanged;
}

std::vector<std::string> BuildUrisFromRecords(const std::vector<ConsistencyCheck::PhotoRecord> &records)
{
    std::vector<std::string> uris;
    uris.reserve(records.size());
    for (const auto &record : records) {
        uris.push_back(MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX,
            std::to_string(record.fileId), MediaFileUtils::GetExtraUri(record.displayName, record.data)));
    }
    return uris;
}

// Re-query persisted fileIds to filter to current Lake assets and build URIs.
// Chunks the IN-clause at 1000 to stay within SQLite's bind-parameter limit.
static std::vector<std::string> QueryLakeAssetUris(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<std::string> &fileIds)
{
    std::vector<std::string> uris;
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, uris, "rdbStore is nullptr");
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), uris, "fileIds is empty");
    constexpr size_t CHUNK_SIZE = 1000;
    for (size_t begin = 0; begin < fileIds.size(); begin += CHUNK_SIZE) {
        size_t end = std::min(begin + CHUNK_SIZE, fileIds.size());
        std::string placeholders;
        std::vector<NativeRdb::ValueObject> args;
        for (size_t i = begin; i < end; i++) {
            placeholders += (i == begin) ? "?" : ", ?";
            args.push_back(fileIds[i]);
        }
        args.push_back(static_cast<int32_t>(FileSourceType::MEDIA));
        args.push_back(static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
        std::string sql = "SELECT file_id, display_name, data FROM Photos WHERE file_id IN (" + placeholders +
            ") AND storage_path IS NOT NULL AND storage_path <> '' AND file_source_type IN (?, ?)";
        auto resultSet = rdbStore->QuerySql(sql, args);
        CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, uris, "QuerySql failed");
        while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
            int32_t fileId = GetInt32Val(MediaColumn::MEDIA_ID, resultSet);
            std::string displayName = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
            std::string path = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
            uris.push_back(MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX,
                std::to_string(fileId), MediaFileUtils::GetExtraUri(displayName, path)));
        }
        resultSet->Close();
    }
    MEDIA_INFO_LOG("QueryLakeAssetUris: input=%{public}zu, output=%{public}zu", fileIds.size(), uris.size());
    return uris;
}

static void RunLakeHideProcessing(std::shared_ptr<NativeRdb::RdbStore> rawStore, RecoveryScope &scope,
    LakeRepairSummaryAuditGuard &auditGuard)
{
    LakeRepairExecutor executor;
    constexpr int32_t BATCH_SIZE = 1000;
    int32_t lastFileId = 0;
    size_t queriedCount = 0;
    std::vector<ConsistencyCheck::PhotoRecord> records;
    do {
        records = GetLakePhotoRecords(lastFileId, BATCH_SIZE,
            {static_cast<int64_t>(TIME_PENDING_HIDE_PROCESSING)});
        queriedCount = records.size();
        lastFileId = !records.empty() ? records.back().fileId : lastFileId;
        auto activeFileIds = scope.GetActiveFileIds();
        records.erase(std::remove_if(records.begin(), records.end(),
            [&activeFileIds](const auto &r) { return activeFileIds.count(r.fileId) > 0; }), records.end());
        auto batchResult = executor.RepairBatch(rawStore, records, true);
        auditGuard.AddBatchResult(batchResult);
    } while (queriedCount == static_cast<size_t>(BATCH_SIZE));
}

void RepairHidePendingPhotos()
{
    LakeRepairSummaryAuditGuard auditGuard("STARTUP_REPAIR");
    auto rawStore = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_LOG(rawStore != nullptr, "rawStore is nullptr");
    constexpr const char *HIDE_SCENE = "hide";

    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    Task::TaskGuard guard(Task::TaskType::LAKE_STARTUP_REPAIR);
    ConsistencyCheckManager::GetInstance().Interrupt();
    RecoveryScope scope(HIDE_SCENE, Task::TaskType::LAKE_HIDE);
    auto recoveredTaskIds = scope.GetRecoveredTaskIds();
    if (recoveredTaskIds.empty()) {
        auditGuard.SetResult("FINISHED");
        MEDIA_INFO_LOG("no recovered tasks, skip");
        return;
    }
    auto recoveredFileIds = scope.GetRecoveredFileIds();
    int64_t afterScope = MediaFileUtils::UTCTimeMilliSeconds();
    auditGuard.MarkStage("scope");

    int32_t resetChanged = ResetLakeHideReservedPhotos(rawStore, recoveredFileIds);
    auditGuard.AddResetReserved(resetChanged);
    int64_t afterReserved = MediaFileUtils::UTCTimeMilliSeconds();
    auditGuard.MarkStage("reserved");

    RunLakeHideProcessing(rawStore, scope, auditGuard);
    int64_t afterProcessing = MediaFileUtils::UTCTimeMilliSeconds();
    auditGuard.MarkStage("processing");

    auto lakeUris = QueryLakeAssetUris(rawStore, recoveredFileIds);
    if (!lakeUris.empty()) {
        auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        MediaLibraryRdbUtils::UpdateAllAlbums(uniStore, lakeUris);
    }
    scope.CleanupRecovered();
    int64_t end = MediaFileUtils::UTCTimeMilliSeconds();
    auditGuard.MarkStage("update");
    auditGuard.SetResult("FINISHED");
    MEDIA_INFO_LOG("RepairHidePendingPhotos done: total=%{public}" PRId64 "ms, scope=%{public}" PRId64
        ", reserved=%{public}" PRId64 ", processing=%{public}" PRId64 ", update=%{public}" PRId64,
        end - start, afterScope - start, afterReserved - afterScope, afterProcessing - afterReserved,
        end - afterProcessing);
}

void RepairLakePhotosForClone(std::shared_ptr<NativeRdb::RdbStore> rawStore, bool needAlbumRefresh)
{
    LakeRepairSummaryAuditGuard auditGuard("CLONE");
    CHECK_AND_RETURN_LOG(rawStore != nullptr, "rawStore is nullptr");
    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    LakeRepairExecutor executor;
    constexpr int32_t BATCH_SIZE = 1000;
    int32_t lastFileId = 0;
    std::vector<ConsistencyCheck::PhotoRecord> records;
    std::vector<ConsistencyCheck::PhotoRecord> allRepairedRecords;
    do {
        records = GetLakePhotoRecords(lastFileId, BATCH_SIZE, {}, rawStore);
        auto result = executor.RepairBatch(rawStore, records, false);
        auditGuard.AddBatchResult(result);
        allRepairedRecords.insert(allRepairedRecords.end(),
            result.repairedRecords.begin(), result.repairedRecords.end());
        lastFileId = !records.empty() ? records.back().fileId : lastFileId;
    } while (records.size() == BATCH_SIZE);
    auditGuard.MarkStage("process");

    if (!needAlbumRefresh || allRepairedRecords.empty()) {
        auditGuard.SetResult("FINISHED");
        MEDIA_INFO_LOG("skip album refresh, needAlbumRefresh=%{public}d, repaired=%{public}zu",
            needAlbumRefresh, allRepairedRecords.size());
        return;
    }
    int64_t startUpdate = MediaFileUtils::UTCTimeMilliSeconds();
    auto uris = BuildUrisFromRecords(allRepairedRecords);
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    MediaLibraryRdbUtils::UpdateAllAlbums(uniStore, uris);
    int64_t end = MediaFileUtils::UTCTimeMilliSeconds();
    auditGuard.MarkStage("update");
    auditGuard.SetResult("FINISHED");
    MEDIA_INFO_LOG("repair done: totalTimeInMs=%{public}" PRId64 ", details=[%{public}" PRId64 ",%{public}" PRId64 "]",
        end - start, startUpdate - start, end - startUpdate);
}
// LCOV_EXCL_STOP
}
