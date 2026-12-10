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

#include "check_audit_reporter.h"
#include "dfx_utils.h"
#include "lake_check_decision.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_path_utils.h"
#include "medialibrary_errno.h"
#include "medialibrary_notify.h"
#include "medialibrary_type_const.h"
#include "moving_photo_file_utils.h"
#include "photo_album_column.h"
#include "result_set_utils.h"
#include "userfile_manager_types.h"

namespace OHOS::Media {
namespace {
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
// Returns true if the record needs a DB update (action != NONE && != SKIP_MESSY).
static bool DeleteFilesForRecord(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const ConsistencyCheck::PhotoRecord &record, LakeRepairAction action)
{
    if (action == LakeRepairAction::DEDUP_KEEP_STORAGE) {
        // Keep storage_path, delete data file
        if (MediaFileUtils::DeleteFileSafe(MediaPathUtils::GetTempFilePath(record.data)) == E_OK) {
            MEDIA_INFO_LOG("temp data file deleted, skip final path, id: %{public}d", record.fileId);
            return true;
        }
        MediaFileUtils::DeleteFileSafe(record.data);
        return true;
    }
    if (action == LakeRepairAction::DEDUP_KEEP_DATA) {
        // Keep data, delete storage_path file (with ref check)
        if (MediaFileUtils::DeleteFileSafe(MediaPathUtils::GetTempFilePath(record.storagePath)) == E_OK) {
            MEDIA_INFO_LOG("temp storagePath file deleted, skip final path, id: %{public}d", record.fileId);
            return true;
        }
        if (!IsStoragePathReferenced(rdbStore, record)) {
            MediaFileUtils::DeleteFileSafe(record.storagePath);
        }
        return true;
    }
    // NORMALIZE_TO_LAKE / NORMALIZE_TO_DATA: no file deletion
    return action != LakeRepairAction::NONE && action != LakeRepairAction::SKIP_MESSY;
}

static int32_t BatchUpdateGroup(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<int32_t> &fileIds, const NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), E_OK, "empty fileIds");
    std::vector<std::string> fileIdStrs;
    fileIdStrs.reserve(fileIds.size());
    for (auto id : fileIds) {
        fileIdStrs.push_back(std::to_string(id));
    }
    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.In(MediaColumn::MEDIA_ID, fileIdStrs);
    int32_t changedRows = 0;
    int32_t ret = rdbStore->Update(changedRows, values, predicates);
    MEDIA_INFO_LOG("BatchUpdateGroup: count=%{public}zu, changedRows=%{public}d, ret=%{public}d",
        fileIds.size(), changedRows, ret);
    return ret;
}

static int32_t BatchUpdateDb(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<int32_t> &lakeIds, const std::vector<int32_t> &dataHiddenIds,
    const std::vector<int32_t> &dataNoHiddenIds)
{
    int64_t now = MediaFileUtils::UTCTimeMilliSeconds();
    int32_t ret = rdbStore->BeginTransaction();
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, ret, "BeginTransaction failed: %{public}d", ret);

    auto rollback = [&]() {
        MEDIA_ERR_LOG("BatchUpdateDb rolling back");
        rdbStore->RollBackTransaction();
    };

    // Group L: NormalizeToLake (fst=3, hidden=0, hidden_time=0, date_trashed=0, pending=0)
    if (!lakeIds.empty()) {
        NativeRdb::ValuesBucket lakeValues;
        lakeValues.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
        lakeValues.PutInt(MediaColumn::MEDIA_HIDDEN, 0);
        lakeValues.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, 0);
        lakeValues.PutLong(MediaColumn::MEDIA_DATE_TRASHED, 0);
        lakeValues.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
        lakeValues.PutLong(PhotoColumn::PHOTO_CHANGE_TIME, now);
        ret = BatchUpdateGroup(rdbStore, lakeIds, lakeValues);
        if (ret != NativeRdb::E_OK) { rollback(); return ret; }
    }

    // Group D-hidden: hidden=1, only update fst + pending
    if (!dataHiddenIds.empty()) {
        NativeRdb::ValuesBucket dataHiddenValues;
        dataHiddenValues.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA));
        dataHiddenValues.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
        dataHiddenValues.PutLong(PhotoColumn::PHOTO_CHANGE_TIME, now);
        ret = BatchUpdateGroup(rdbStore, dataHiddenIds, dataHiddenValues);
        if (ret != NativeRdb::E_OK) { rollback(); return ret; }
    }

    // Group D-no-hidden: hidden=0, set hidden=1, hidden_time=now
    if (!dataNoHiddenIds.empty()) {
        NativeRdb::ValuesBucket dataNoHiddenValues;
        dataNoHiddenValues.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA));
        dataNoHiddenValues.PutInt(MediaColumn::MEDIA_HIDDEN, 1);
        dataNoHiddenValues.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, now);
        dataNoHiddenValues.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);
        dataNoHiddenValues.PutLong(PhotoColumn::PHOTO_CHANGE_TIME, now);
        ret = BatchUpdateGroup(rdbStore, dataNoHiddenIds, dataNoHiddenValues);
        if (ret != NativeRdb::E_OK) { rollback(); return ret; }
    }

    ret = rdbStore->Commit();
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, ret, "Commit failed: %{public}d", ret);
    return E_OK;
}

static void SendNotifications(const std::vector<int32_t> &fileIds)
{
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_PRINT_LOG(watch != nullptr, "MediaLibraryNotify is nullptr");
    for (auto fileId : fileIds) {
        watch->Notify(PhotoColumn::PHOTO_URI_PREFIX + std::to_string(fileId), NotifyType::NOTIFY_UPDATE);
    }
}
} // namespace

RepairBatchResult LakeRepairExecutor::RepairBatch(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
    const std::vector<ConsistencyCheck::PhotoRecord> &records, bool notify)
{
    RepairBatchResult result;
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, result, "rdbStore is nullptr");

    std::vector<int32_t> lakeIds;        // NORMALIZE_TO_LAKE + DEDUP_KEEP_STORAGE
    std::vector<int32_t> dataHiddenIds;  // NORMALIZE_TO_DATA + DEDUP_KEEP_DATA, hidden=1
    std::vector<int32_t> dataNoHiddenIds; // NORMALIZE_TO_DATA + DEDUP_KEEP_DATA, hidden=0

    // Phase 1: per-record — stat, decide, delete files (file-delete-first), classify
    for (const auto &record : records) {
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
            MEDIA_WARN_LOG("skip messy, id: %{public}d", record.fileId);
            result.skippedCount++;
            continue;
        }
        if (action == LakeRepairAction::NONE) {
            result.skippedCount++;
            continue;
        }

        // File-delete-first: delete files before DB update
        bool needsDbUpdate = DeleteFilesForRecord(rdbStore, record, action);
        if (!needsDbUpdate) {
            result.failedCount++;
            continue;
        }

        // Audit per record (after file delete, before DB update)
        AuditLakePhotoAction(record, action);

        // Classify into DB update group
        if (action == LakeRepairAction::NORMALIZE_TO_LAKE || action == LakeRepairAction::DEDUP_KEEP_STORAGE) {
            lakeIds.push_back(record.fileId);
        } else {
            // NORMALIZE_TO_DATA or DEDUP_KEEP_DATA: 2-case simplified logic
            if (record.hidden == 1) {
                dataHiddenIds.push_back(record.fileId);
            } else {
                dataNoHiddenIds.push_back(record.fileId);
            }
        }
        result.repairedFileIds.push_back(record.fileId);
        result.repairedCount++;
    }

    // Phase 2: batched DB update in one transaction (≤3 UPDATE statements)
    if (!lakeIds.empty() || !dataHiddenIds.empty() || !dataNoHiddenIds.empty()) {
        int32_t ret = BatchUpdateDb(rdbStore, lakeIds, dataHiddenIds, dataNoHiddenIds);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("BatchUpdateDb failed: %{public}d, repairedCount: %{public}d", ret, result.repairedCount);
            // DB update failed — file deletions are already done (idempotent on re-run)
            // Records still have time_pending=-7, so re-run will find and re-decide
            result.failedCount = result.repairedCount;
            result.repairedCount = 0;
            result.repairedFileIds.clear();
            return result;
        }
    }

    // Phase 3: per-asset notifications (after DB commit)
    if (notify && !result.repairedFileIds.empty()) {
        SendNotifications(result.repairedFileIds);
    }

    MEDIA_INFO_LOG("RepairBatch done: repaired=%{public}d, skipped=%{public}d, failed=%{public}d",
        result.repairedCount, result.skippedCount, result.failedCount);
    return result;
}
} // namespace OHOS::Media
