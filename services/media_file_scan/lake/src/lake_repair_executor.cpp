/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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
#define MLOG_TAG "LakeRepairExecutor"

#include "lake_repair_executor.h"

#include <unordered_map>

#include "album_accurate_refresh.h"
#include "asset_accurate_refresh.h"
#include "check_audit_reporter.h"
#include "check_scene.h"
#include "dfx_utils.h"
#include "lake_check_decision.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_path_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_errno.h"
#include "medialibrary_notify.h"
#include "moving_photo_file_utils.h"
#include "photo_album_column.h"
#include "rdb_store.h"

namespace OHOS::Media {
namespace {
struct RepairContext {
    struct Entry {
        ConsistencyCheck::PhotoRecord record;
        LakeRepairAction action;
    };
    std::vector<Entry> lakeEntries;       // NORMALIZE_TO_LAKE + DEDUP_KEEP_STORAGE
    std::vector<Entry> dataHiddenEntries;  // hidden=1
    std::vector<Entry> dataNoHiddenEntries; // hidden=0
    int32_t repairedCount {0};
    int32_t skippedCount {0};
    int32_t failedCount {0};
};

static void AuditLakePhotoAction(const ConsistencyCheck::PhotoRecord &record, LakeRepairAction action)
{
    static const std::unordered_map<LakeRepairAction, std::pair<std::string, std::string>> actionInfoMap = {
        {LakeRepairAction::NORMALIZE_TO_LAKE,
            {"NORMALIZE_TO_LAKE", "file at storage_path, normalize to lake visible"}},
        {LakeRepairAction::NORMALIZE_TO_DATA,
            {"NORMALIZE_TO_DATA", "file at data path, normalize to hidden"}},
        {LakeRepairAction::DEDUP_KEEP_STORAGE,
            {"DEDUP_KEEP_STORAGE", "keep storage_path, delete data file + temp"}},
        {LakeRepairAction::DEDUP_KEEP_DATA,
            {"DEDUP_KEEP_DATA", "keep data path, delete storagePath file + temp"}},
    };
    auto it = actionInfoMap.find(action);
    CHECK_AND_RETURN_LOG(it != actionInfoMap.end(), "unknown action: %{public}d", static_cast<int32_t>(action));
    const auto &[type, reason] = it->second;
    CheckAuditReporter::ReportPhoto(record, type, std::to_string(static_cast<int32_t>(CheckScene::LAKE)));
    MEDIA_INFO_LOG("audit %{public}s, type: %{public}s, reason: %{public}s",
        record.ToString().c_str(), type.c_str(), reason.c_str());
}

static bool IsStoragePathReferenced(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const ConsistencyCheck::PhotoRecord &record)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, true, "rdbStore is nullptr");
    const std::string sql = "SELECT 1 FROM Photos WHERE file_source_type = ? AND storage_path = ? AND "
        "file_id <> ? LIMIT 1";
    std::vector<NativeRdb::ValueObject> args = {FileSourceType::MEDIA_HO_LAKE, record.storagePath, record.fileId};
    auto resultSet = rdbStore->QuerySql(sql, args);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, true, "query failed");
    bool referenced = resultSet->GoToFirstRow() == NativeRdb::E_OK;
    resultSet->Close();
    if (referenced) {
        MEDIA_WARN_LOG("storagePath referenced by other records, id: %{public}d, storagePath: %{public}s",
            record.fileId, DfxUtils::GetSafePath(record.storagePath).c_str());
    }
    return referenced;
}

// File-delete-first: delete temp + final redundant file before DB update.
static bool DeleteFilesForRecord(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const ConsistencyCheck::PhotoRecord &record, LakeRepairAction action)
{
    if (action == LakeRepairAction::DEDUP_KEEP_STORAGE) {
        if (MediaFileUtils::DeleteFileSafe(MediaPathUtils::GetTempFilePath(record.data)) == E_OK) {
            MEDIA_INFO_LOG("temp data file deleted, skip final path, id: %{public}d", record.fileId);
            return true;
        }
        MediaFileUtils::DeleteFileSafe(record.data);
        return true;
    }
    if (action == LakeRepairAction::DEDUP_KEEP_DATA) {
        if (MediaFileUtils::DeleteFileSafe(MediaPathUtils::GetTempFilePath(record.storagePath)) == E_OK) {
            MEDIA_INFO_LOG("temp storagePath file deleted, skip final path, id: %{public}d", record.fileId);
            return true;
        }
        if (!IsStoragePathReferenced(rdbStore, record)) {
            MediaFileUtils::DeleteFileSafe(record.storagePath);
        }
        return true;
    }
    return action != LakeRepairAction::NONE && action != LakeRepairAction::SKIP_MESSY;
}

static int32_t BatchUpdateGroup(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<int32_t> &fileIds, const NativeRdb::ValuesBucket &values, int32_t &changedRows)
{
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), E_OK, "empty fileIds");
    std::vector<std::string> fileIdStrs;
    fileIdStrs.reserve(fileIds.size());
    for (auto id : fileIds) {
        fileIdStrs.push_back(std::to_string(id));
    }
    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.In(MediaColumn::MEDIA_ID, fileIdStrs);
    changedRows = 0;
    int32_t ret = rdbStore->Update(changedRows, values, predicates);
    MEDIA_INFO_LOG("BatchUpdateGroup: count=%{public}zu, changedRows=%{public}d, ret=%{public}d",
        fileIds.size(), changedRows, ret);
    return ret;
}

static NativeRdb::ValuesBucket BuildLakeValues(int64_t now)
{
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
    values.PutInt(MediaColumn::MEDIA_HIDDEN, 0);
    values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, 0);
    values.PutLong(MediaColumn::MEDIA_DATE_TRASHED, 0);
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
    values.PutLong(PhotoColumn::PHOTO_CHANGE_TIME, now);
    return values;
}

static NativeRdb::ValuesBucket BuildDataHiddenValues(int64_t now)
{
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA));
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
    values.PutLong(PhotoColumn::PHOTO_CHANGE_TIME, now);
    return values;
}

static NativeRdb::ValuesBucket BuildDataNoHiddenValues(int64_t now)
{
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA));
    values.PutInt(MediaColumn::MEDIA_HIDDEN, 1);
    values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, now);
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
    values.PutLong(PhotoColumn::PHOTO_CHANGE_TIME, now);
    return values;
}

static void UpdateAndAudit(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<RepairContext::Entry> &entries, const NativeRdb::ValuesBucket &values)
{
    std::vector<int32_t> fileIds;
    fileIds.reserve(entries.size());
    for (const auto &entry : entries) {
        fileIds.push_back(entry.record.fileId);
    }
    int32_t changedRows = 0;
    int32_t ret = BatchUpdateGroup(rdbStore, fileIds, values, changedRows);
    CHECK_AND_RETURN(ret == NativeRdb::E_OK && changedRows > 0);
    for (const auto &entry : entries) {
        AuditLakePhotoAction(entry.record, entry.action);
    }
}

static void BatchUpdateDb(std::shared_ptr<NativeRdb::RdbStore> rdbStore, const RepairContext &context)
{
    CHECK_AND_RETURN(!context.lakeEntries.empty() || !context.dataHiddenEntries.empty() ||
        !context.dataNoHiddenEntries.empty());
    int64_t now = MediaFileUtils::UTCTimeMilliSeconds();
    UpdateAndAudit(rdbStore, context.lakeEntries, BuildLakeValues(now));
    UpdateAndAudit(rdbStore, context.dataHiddenEntries, BuildDataHiddenValues(now));
    UpdateAndAudit(rdbStore, context.dataNoHiddenEntries, BuildDataNoHiddenValues(now));
}

static void SendNotifications(const std::vector<ConsistencyCheck::PhotoRecord> &records)
{
    AccurateRefresh::AssetAccurateRefresh::NotifyForReCheck();
    AccurateRefresh::AnalysisAlbumAccurateRefresh::NotifyForAnalysisAssetReCheck();
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_PRINT_LOG(watch != nullptr, "MediaLibraryNotify is nullptr");
    for (const auto &record : records) {
        watch->Notify(PhotoColumn::PHOTO_URI_PREFIX + std::to_string(record.fileId), NotifyType::NOTIFY_UPDATE);
    }
}

// Phase 1: per-record — stat, decide, delete files (file-delete-first), classify into groups.
static RepairContext ClassifyAndDeleteFiles(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<ConsistencyCheck::PhotoRecord> &records)
{
    RepairContext context;
    for (const auto &record : records) {
        bool isMovingPhoto = MovingPhotoFileUtils::IsMovingPhoto(record.subtype, record.effectMode,
            record.originalSubType);
        LakeFileStatus dataPathStatus = CheckPhotoFileStatus(record.data, record.size, isMovingPhoto);
        LakeFileStatus storagePathStatus = CheckPhotoFileStatus(record.storagePath, record.size, false);
        LakeRepairAction action = DecideLakeAction(dataPathStatus, storagePathStatus, record);

        MEDIA_INFO_LOG("repair id: %{public}d, dataStatus: %{public}d, storageStatus: %{public}d, action: %{public}d",
            record.fileId, static_cast<int32_t>(dataPathStatus), static_cast<int32_t>(storagePathStatus),
            static_cast<int32_t>(action));

        if (action == LakeRepairAction::SKIP_MESSY || action == LakeRepairAction::NONE) {
            context.skippedCount++;
            continue;
        }

        CHECK_AND_CONTINUE(DeleteFilesForRecord(rdbStore, record, action));

        auto &target = (action == LakeRepairAction::NORMALIZE_TO_LAKE ||
            action == LakeRepairAction::DEDUP_KEEP_STORAGE) ? context.lakeEntries :
            (record.hidden == 1 ? context.dataHiddenEntries : context.dataNoHiddenEntries);
        target.push_back({record, action});
        context.repairedCount++;
    }
    return context;
}
} // namespace

RepairBatchResult LakeRepairExecutor::RepairBatch(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<ConsistencyCheck::PhotoRecord> &records, bool notify)
{
    RepairBatchResult result;
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, result, "rdbStore is nullptr");

    auto context = ClassifyAndDeleteFiles(rdbStore, records);
    BatchUpdateDb(rdbStore, context);

    for (const auto &entry : context.lakeEntries) {
        result.repairedRecords.push_back(entry.record);
    }
    for (const auto &entry : context.dataHiddenEntries) {
        result.repairedRecords.push_back(entry.record);
    }
    for (const auto &entry : context.dataNoHiddenEntries) {
        result.repairedRecords.push_back(entry.record);
    }
    result.repairedCount = context.repairedCount;
    result.skippedCount = context.skippedCount;
    result.failedCount = context.failedCount;
    if (notify && !result.repairedRecords.empty()) {
        SendNotifications(result.repairedRecords);
    }

    MEDIA_INFO_LOG("RepairBatch done: repaired=%{public}d, skipped=%{public}d, failed=%{public}d",
        result.repairedCount, result.skippedCount, result.failedCount);
    return result;
}
} // namespace OHOS::Media
