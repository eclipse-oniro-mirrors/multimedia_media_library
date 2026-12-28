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
#define MLOG_TAG "MediaLibraryMetaRecovery"

#include <array>
#include <chrono>
#include <filesystem>
#include <fcntl.h>
#include <limits>
#include <thread>

#include "cloud_sync_manager.h"
#include "cloud_sync_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_rdbstore.h"
#include "media_file_utils.h"
#include "reverse_clone_restore_marker.h"
#include "media_log.h"
#include "medialibrary_errno.h"

#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

#include "acl.h"
#include "medialibrary_unistore_manager.h"
#include "rebuild_dfx_reporter.h"
#include "rebuild_import_promoter.h"
#include "rebuild_status_store.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

static bool RecordPromoterFailure(RebuildSessionContext &context, int32_t rawRc, uint32_t line)
{
    context.rawErrorCode = rawRc;
    context.errFile = "rebuild_import_promoter.cpp";
    context.errLine = line;
    return false;
}

bool StopForceCloud(RebuildSessionContext &context)
{
    constexpr int32_t maxStopAttempts = 3;
    constexpr int32_t cloudSyncSdkUnavailable = 21; // OHOS::FileManagement::E_CLOUD_SDK
    int32_t lastRc = REBUILD_FAILED;
    for (int32_t attempt = 0; attempt < maxStopAttempts; ++attempt) {
        if (!CloudSyncUtils::IsCloudSyncSwitchOn()) {
            return true;
        }
        const int32_t rc = FileManagement::CloudSync::CloudSyncManager::GetInstance().StopSync(CONST_BUNDLE_NAME, true);
        MEDIA_INFO_LOG("[REBUILD] cloud stop attempt=%{public}d rc=%{public}d", attempt + 1, rc);
        if (rc == E_OK) {
            context.cloudStopped = true;
            (*context.progress)["cloud_stopped"] = true;
            if (!context.save()) {
                context.failReason = static_cast<uint8_t>(RebuildDfxReason::STAGE_PREPARE_FAILED);
                return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
            }
            return true;
        }
        if (rc == cloudSyncSdkUnavailable) {
            MEDIA_WARN_LOG("[REBUILD] cloud stop rc=%{public}d (E_CLOUD_SDK), cloneFlag active, continue", rc);
            return true;
        }
        lastRc = rc;
        if (attempt + 1 < maxStopAttempts) {
            this_thread::sleep_for(chrono::milliseconds(IMPORT_BUSY_BACKOFF_MS[attempt]));
        }
    }
    context.retryableFailure = true;
    context.failReason = static_cast<uint8_t>(RebuildDfxReason::STOP_CLOUD_FAILED);
    return RecordPromoterFailure(context, lastRc, __LINE__);
}

void ResumeFailedForceCloud(const RebuildSessionContext &context)
{
    if (!context.cloudStopped || !CloudSyncUtils::IsCloudSyncSwitchOn()) { return; }
    const int32_t rc = FileManagement::CloudSync::CloudSyncManager::GetInstance().StartSync(CONST_BUNDLE_NAME);
    MEDIA_INFO_LOG("[REBUILD] failed task cloud resume rc=%{public}d", rc);
}

bool IsForceDatabaseBusy(int32_t result)
{
    return result == NativeRdb::E_DATABASE_BUSY || result == NativeRdb::E_SQLITE_BUSY ||
        result == NativeRdb::E_SQLITE_LOCKED;
}

bool CheckRecoverySchemaVersion(NativeRdb::RdbStore &store)
{
    int32_t version = 0;
    const bool valid = store.GetVersion(version) == NativeRdb::E_OK && version == MEDIA_RDB_VERSION;
    CHECK_AND_PRINT_LOG(valid, "Unexpected rebuild schema version %{public}d", version);
    return valid;
}

static bool CheckRecoveryDatabase(NativeRdb::RdbStore &store)
{
    CHECK_AND_RETURN_RET(CheckRecoverySchemaVersion(store), false);
    auto rows = store.QuerySql("PRAGMA quick_check(1)");
    CHECK_AND_RETURN_RET(rows != nullptr, false);
    string check;
    const bool ok = rows->GoToFirstRow() == NativeRdb::E_OK && rows->GetString(0, check) == NativeRdb::E_OK &&
        check == "ok";
    rows->Close();
    CHECK_AND_PRINT_LOG(ok, "Rebuild database quick_check failed");
    return ok;
}

bool ReadImportedTask(NativeRdb::RdbStore &store, string &taskId)
{
    int64_t count = -1;
    const int32_t rc = store.ExecuteAndGetLong(count,
        "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='media_rebuild_commit'");
    CHECK_AND_RETURN_RET_LOG(rc == NativeRdb::E_OK, false, "Cannot read rebuild marker schema, rc=%{public}d", rc);
    if (count == 0) {
        taskId.clear();
        return true;
    }
    auto rows = store.QuerySql("SELECT task_id FROM media_rebuild_commit");
    CHECK_AND_RETURN_RET(rows != nullptr, false);
    int32_t rowCount = 0;
    const bool ok = rows->GetRowCount(rowCount) == NativeRdb::E_OK && rowCount == 1 &&
        rows->GoToFirstRow() == NativeRdb::E_OK && rows->GetString(0, taskId) == NativeRdb::E_OK &&
        IsRecoveryTaskId(taskId);
    rows->Close();
    CHECK_AND_PRINT_LOG(ok, "Invalid rebuild import marker");
    return ok;
}

static bool IsValidStagingPhotoSummary(int64_t count, int64_t maxFileId, bool allowEmpty)
{
    return count >= 0 && (allowEmpty || count > 0) && maxFileId >= 0 &&
        maxFileId <= std::numeric_limits<int32_t>::max();
}

static bool CheckStagingImportContent(const string &stagePath, const json &progress, VerifyStagingFn verifyStaging,
    int32_t &failureCode)
{
    const bool allowEmpty = progress.value("allow_empty_import", false);
    int64_t maxFileId = 0;
    shared_ptr<NativeRdb::RdbStore> stage;
    const int32_t openRc = MediaLibraryRdbStore::OpenRebuildStagingStore(stagePath, false, stage);
    int64_t count = -1;
    int32_t readRc = E_HAS_DB_ERROR;
    if (openRc == E_OK && stage != nullptr) {
        readRc = verifyStaging(*stage);
    }
    if (readRc == E_OK) {
        string stagedTask;
        if (!ReadImportedTask(*stage, stagedTask) || stagedTask != progress["task_id"]) {
            MEDIA_ERR_LOG("[REBUILD] staging import marker mismatch");
            readRc = E_HAS_DB_ERROR;
        }
    }
    if (readRc == E_OK) {
        auto rows = stage->QuerySql("SELECT COUNT(1), COALESCE(MAX(file_id), 0) FROM Photos");
        if (rows != nullptr) {
            readRc = rows->GoToFirstRow();
            if (readRc == E_OK) { readRc = rows->GetLong(0, count); }
            if (readRc == E_OK) { readRc = rows->GetLong(1, maxFileId); }
            rows->Close();
        }
    }
    const int32_t closeRc = MediaLibraryRdbStore::CloseRebuildStagingStore(stagePath, stage);
    MEDIA_INFO_LOG("[REBUILD] import_content allow_empty=%{public}d photos=%{public}lld maxFileId=%{public}lld "
        "openRc=%{public}d readRc=%{public}d closeRc=%{public}d", allowEmpty, static_cast<long long>(count),
        static_cast<long long>(maxFileId), openRc, readRc, closeRc);
    if (openRc != E_OK || readRc != E_OK || closeRc != E_OK ||
        !IsValidStagingPhotoSummary(count, maxFileId, allowEmpty)) {
        if (openRc != E_OK) {
            failureCode = openRc;
        } else if (readRc != E_OK) {
            failureCode = readRc;
        } else {
            failureCode = closeRc != E_OK ? closeRc : E_HAS_DB_ERROR;
        }
        MEDIA_ERR_LOG("[REBUILD] refuse import rc=%{public}d", failureCode);
        return false;
    }
    return true;
}

static bool PrepareRecoveryImport(NativeRdb::RdbStore &main, const string &stagePath, const json &progress,
    bool markerReadable, VerifyStagingFn verifyStaging, int32_t &failureCode)
{
    CHECK_AND_RETURN_RET_LOG(IsRecoveryStageDirectory(filesystem::path(stagePath).parent_path()), false,
        "Rebuild staging directory unavailable before import");
    const auto stageIdentity = ReadRecoveryFileIdentity(stagePath, true);
    CHECK_AND_RETURN_RET_LOG(!stageIdentity.is_null() && stageIdentity == progress["staging"], false,
        "Rebuild staging database changed before import");
    CHECK_AND_RETURN_RET(CheckStagingImportContent(stagePath, progress, verifyStaging, failureCode), false);
    const int32_t syncResult = main.ExecuteSql("PRAGMA synchronous = FULL");
    if (syncResult != NativeRdb::E_OK) {
        if (markerReadable || IsForceDatabaseBusy(syncResult)) {
            failureCode = syncResult;
            MEDIA_ERR_LOG("Cannot set rebuild primary sync mode, rc=%{public}d", syncResult);
            return false;
        }
        MEDIA_WARN_LOG("[REBUILD] corrupt main sync pragma failed rc=%{public}d; try first import", syncResult);
    }
    return true;
}

static int32_t ExecuteRecoveryImport(NativeRdb::RdbStore &main, const string &stagePath)
{
    return main.ExecuteSql("SELECT import_db_from_path(?)", {NativeRdb::ValueObject(stagePath)});
}

static bool ConfirmRecoveryImport(NativeRdb::RdbStore &main, RebuildSessionContext &context, int32_t &failureCode)
{
    auto &progress = *context.progress;
    context.importOutcome = ForceImportOutcome::COMMITTED;
    progress["import_attempted"] = true;
    // Non-fatal WAL truncate checkpoint: active readers may hold WAL frames temporarily.
    int64_t busy = -1;
    const int32_t ckptRc = main.ExecuteAndGetLong(busy, "PRAGMA wal_checkpoint(TRUNCATE)");
    if (ckptRc != NativeRdb::E_OK || busy != 0) {
        MEDIA_WARN_LOG("Rebuild primary wal_checkpoint(TRUNCATE) deferred, rc=%{public}d busy=%{public}lld",
            ckptRc, static_cast<long long>(busy));
    }
    progress["phase"] = PHASE_FINALIZING;
    if (!WriteRecoveryStatus(context.statusPath, progress)) {
        failureCode = E_HAS_FS_ERROR;
        MEDIA_ERR_LOG("Cannot persist confirmed rebuild import");
        return false;
    }
    MEDIA_INFO_LOG("Rebuild primary import confirmed, task=%{public}s", context.taskId.c_str());
    return true;
}

static shared_ptr<NativeRdb::RdbStore> ReopenImportMainStore(NativeRdb::RdbStore &main, const string &taskId,
    int32_t &failureCode)
{
    auto reopened = MediaLibraryRdbStore::GetRawChecked();
    if (reopened == nullptr || reopened.get() != &main) {
        MEDIA_WARN_LOG("[REBUILD] cannot verify owner handle before receipt recheck task=%{public}s", taskId.c_str());
        failureCode = E_HAS_DB_ERROR;
        return nullptr;
    }
    const int32_t reopenRc = MediaLibraryRdbStore::ReopenRebuiltMainStore(reopened);
    if (reopenRc != E_OK || reopened == nullptr) {
        MEDIA_WARN_LOG("[REBUILD] receipt recheck reopen failed task=%{public}s rc=%{public}d",
            taskId.c_str(), reopenRc);
        failureCode = reopenRc == E_OK ? E_HAS_DB_ERROR : reopenRc;
        return nullptr;
    }
    return reopened;
}

static bool ClearUncommittedIntent(RebuildSessionContext &context, int32_t &failureCode)
{
    auto &progress = *context.progress;
    // A restart after staging cleanup must not try to settle an import that rolled back.
    progress["import_attempted"] = false;
    if (!WriteRecoveryStatus(context.statusPath, progress)) {
        progress["import_attempted"] = true;
        failureCode = E_HAS_FS_ERROR;
        return false;
    }
    context.importOutcome = ForceImportOutcome::NOT_COMMITTED;
    return true;
}

static shared_ptr<NativeRdb::RdbStore> RecheckRecoveryImport(NativeRdb::RdbStore &main, const string &stagePath,
    RebuildSessionContext &context, int32_t &failureCode)
{
    auto reopened = ReopenImportMainStore(main, context.taskId, failureCode);
    string imported;
    CHECK_AND_RETURN_RET(reopened != nullptr && ReadImportedTask(*reopened, imported), nullptr);
    auto &progress = *context.progress;
    auto saved = progress;
    if (ReloadForceProgress(context.statusPath, saved) != ForceDatabaseMatch::MATCHED ||
        saved["phase"] != PHASE_PROMOTING || !saved.value("import_attempted", false) ||
        saved["staging"] != progress["staging"] || saved["database"] != ReadRecoveryFileIdentity(reopened->GetPath()) ||
        MediaLibraryRdbStore::GetRawChecked() != reopened) {
        failureCode = E_HAS_DB_ERROR;
        return nullptr;
    }
    if (imported == context.taskId) {
        context.importOutcome = ForceImportOutcome::COMMITTED;
        return reopened;
    }
    if (!imported.empty() || context.importOutcome == ForceImportOutcome::COMMITTED ||
        saved["staging"] != ReadRecoveryFileIdentity(stagePath, true)) {
        failureCode = E_HAS_DB_ERROR;
        return nullptr;
    }
    CHECK_AND_RETURN_RET(ClearUncommittedIntent(context, failureCode), nullptr);
    return reopened;
}

static bool CheckImportStores(NativeRdb::RdbStore &main, const string &stagePath,
    RebuildSessionContext &context, int32_t &failureCode)
{
    const auto &progress = *context.progress;
    if (!main.IsHoldingConnection()) {
        context.retryableFailure = true;
        failureCode = NativeRdb::E_ALREADY_CLOSED;
        return RecordPromoterFailure(context, failureCode, __LINE__);
    }
    if (MediaLibraryRdbStore::GetRawChecked().get() != &main ||
        ReadRecoveryFileIdentity(main.GetPath()) != progress["database"] ||
        ReadRecoveryFileIdentity(stagePath, true) != progress["staging"]) {
        failureCode = E_HAS_DB_ERROR;
        return RecordPromoterFailure(context, failureCode, __LINE__);
    }
    return true;
}

static bool ExecutePreparedRecoveryImport(NativeRdb::RdbStore &main, const string &stagePath,
    RebuildSessionContext &context, int64_t importStart, int32_t &failureCode)
{
    if (!StopForceCloud(context)) {
        failureCode = REBUILD_FAILED;
        return false;
    }
    auto &progress = *context.progress;
    const auto &taskId = progress["task_id"].get_ref<const string &>();
    CHECK_AND_RETURN_RET(CheckImportStores(main, stagePath, context, failureCode), false);
    MEDIA_INFO_LOG("Rebuild primary import start, task=%{public}s formal=1", taskId.c_str());
    progress["import_attempted"] = true;
    if (!WriteRecoveryStatus(context.statusPath, progress)) {
        context.importOutcome = ForceImportOutcome::NOT_COMMITTED;
        progress["import_attempted"] = false;
        failureCode = E_HAS_FS_ERROR;
        return RecordPromoterFailure(context, failureCode, __LINE__);
    }
    // Saving progress also notifies observers. Recheck both files before issuing SQL.
    if (!CheckImportStores(main, stagePath, context, failureCode)) {
        (void)ClearUncommittedIntent(context, failureCode);
        return false;
    }
    context.importOutcome = ForceImportOutcome::UNKNOWN;
    const int32_t rc = ExecuteRecoveryImport(main, stagePath);
    MEDIA_INFO_LOG("[REBUILD] import_returned task=%{public}s rc=%{public}d costMs=%{public}lld",
        taskId.c_str(), rc, static_cast<long long>(MediaFileUtils::UTCTimeMilliSeconds() - importStart));

    if (rc == NativeRdb::E_OK) {
        // The SQLite backup has committed. A stale reader cannot veto that commit.
        return ConfirmRecoveryImport(main, context, failureCode);
    }
    const bool busy = IsForceDatabaseBusy(rc);
    failureCode = busy ? NativeRdb::E_DATABASE_BUSY : E_HAS_DB_ERROR;
    auto reopened = RecheckRecoveryImport(main, stagePath, context, failureCode);
    CHECK_AND_RETURN_RET(reopened != nullptr, false);
    if (context.importOutcome == ForceImportOutcome::COMMITTED) {
        return ConfirmRecoveryImport(*reopened, context, failureCode);
    }
    return RecordPromoterFailure(context, rc, __LINE__);
}

bool PromoteRecoveryDatabase(NativeRdb::RdbStore &main, const string &stagePath, RebuildSessionContext &context,
    VerifyStagingFn verifyStaging, int32_t &failureCode)
{
    const int64_t importStart = MediaFileUtils::UTCTimeMilliSeconds();
    shared_ptr<NativeRdb::RdbStore> reopened;
    bool markerReadable = true;
    if (context.progress->value("import_attempted", false)) {
        reopened = RecheckRecoveryImport(main, stagePath, context, failureCode);
        CHECK_AND_RETURN_RET(reopened != nullptr, false);
        if (context.importOutcome == ForceImportOutcome::COMMITTED) {
            return ConfirmRecoveryImport(*reopened, context, failureCode);
        }
    } else {
        string importedTask;
        markerReadable = ReadImportedTask(main, importedTask);
        if (markerReadable && importedTask == context.taskId) {
            return ConfirmRecoveryImport(main, context, failureCode);
        }
    }
    auto &activeMain = reopened ? *reopened : main;
    CHECK_AND_RETURN_RET(PrepareRecoveryImport(activeMain, stagePath, *context.progress, markerReadable, verifyStaging,
        failureCode), false);
    return ExecutePreparedRecoveryImport(activeMain, stagePath, context, importStart, failureCode);
}

static bool UnlinkRebuildFailureMarker(const string &path)
{
    if (unlink(path.c_str()) == 0) {
        MEDIA_INFO_LOG("[REBUILD] removed obsolete failure marker %{private}s", path.c_str());
        return true;
    }
    CHECK_AND_RETURN_RET_LOG(errno == ENOENT, false,
        "[REBUILD] cannot remove failure marker %{private}s, errno=%{public}d", path.c_str(), errno);
    return true;
}

static bool EnsureReplicaInvalidMarker(const string &path)
{
    struct stat info {};
    if (lstat(path.c_str(), &info) == 0) {
        CHECK_AND_RETURN_RET_LOG(S_ISREG(info.st_mode), false,
            "[REBUILD] replica invalidation marker is not a regular file");
        return true;
    }
    CHECK_AND_RETURN_RET_LOG(errno == ENOENT, false,
        "[REBUILD] stat replica invalidation marker failed, errno=%{public}d", errno);
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
        S_IRUSR | S_IWUSR);
    if (fd < 0) {
        CHECK_AND_RETURN_RET_LOG(errno == EEXIST, false,
            "[REBUILD] create replica invalidation marker failed, errno=%{public}d", errno);
        return true;
    }
    const bool synced = fsync(fd) == 0;
    const int savedErrno = errno;
    close(fd);
    if (!synced) {
        errno = savedErrno;
        MEDIA_ERR_LOG("[REBUILD] fsync replica invalidation marker failed, errno=%{public}d", savedErrno);
        return false;
    }
    MEDIA_INFO_LOG("[REBUILD] created replica invalidation marker for stale replica");
    return true;
}

static bool ClearRebuildFailureMarkers(const string &path, RebuildSessionContext &context)
{
    const auto manager = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(manager != nullptr, false);
    const auto &config = manager->GetConfig();
    const filesystem::path database(path);
    const auto replicaDirectory = config.GetReplicaPath().empty() ? database.parent_path() :
        filesystem::path(config.GetReplicaPath());
    const string replica = (replicaDirectory / (database.stem().string() + "_slave.db")).string();
    struct stat info {};
    const bool replicaMissing = lstat(replica.c_str(), &info) != 0 && errno == ENOENT;
    CHECK_AND_RETURN_RET(UnlinkRebuildFailureMarker(path + ".corruptedflg"), false);
    // ArkData uses the failure marker to reject an existing invalid replica and to schedule backup.
    if (replicaMissing || config.GetHaMode() == NativeRdb::HAMode::SINGLE) {
        CHECK_AND_RETURN_RET(UnlinkRebuildFailureMarker(path + "-slaveFailure"), false);
    } else {
        // The surviving replica may be stale or half-copied without a failure marker (e.g. backup killed midway).
        // Mark it invalid so the normal charging/screen-off backup always re-syncs the replica.
        if (!EnsureReplicaInvalidMarker(path + "-slaveFailure")) {
            context.slaveAlert = true;
            context.slaveAlertRc = errno != 0 ? -errno : E_HAS_FS_ERROR;
            context.slaveAlertLine = static_cast<uint32_t>(__LINE__);
            context.errFile = "rebuild_import_promoter.cpp";
            context.errLine = context.slaveAlertLine;
            MEDIA_ERR_LOG("[REBUILD] slave invalidation failed, continue completing with alert, rc=%{public}d",
                context.slaveAlertRc);
        }
    }
    return SyncRecoveryDirectory(database.parent_path().string());
}

static bool RefreshImportedDatabaseAcl(const string &path)
{
    for (const char *suffix : {"", "-wal", "-shm", "-dwr"}) {
        const string file = path + suffix;
        struct stat info {};
        if (lstat(file.c_str(), &info) != 0) {
            if (*suffix != '\0' && errno == ENOENT) {
                continue;
            }
            MEDIA_ERR_LOG("[REBUILD] stat imported database file failed, errno=%{public}d", errno);
            return false;
        }
        CHECK_AND_RETURN_RET_LOG(S_ISREG(info.st_mode) && info.st_nlink == 1, false,
            "[REBUILD] imported database file is not a regular private file");
        CHECK_AND_RETURN_RET_LOG(Acl::EnableAcl(file, ACL_XATTR_ACCESS,
            ACL_PERM::Value::READ | ACL_PERM::Value::EXECUTE, MEDIA_DB_ACL_GROUP) == E_OK, false,
            "[REBUILD] cannot restore visitor ACL on database file suffix=%{public}s", suffix);
    }
    return true;
}

static bool ReopenConfirmedOwner(std::shared_ptr<NativeRdb::RdbStore> &main, RebuildSessionContext &context)
{
    if (context.mainStoreReopened) {
        return true;
    }
    const string path = main->GetPath();
    if (!ClearRebuildFailureMarkers(path, context)) {
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    const int32_t rc = MediaLibraryRdbStore::ReopenRebuiltMainStore(main);
    if (rc != E_OK) {
        MEDIA_ERR_LOG("[REBUILD] defer finalizing: owner reopen rc=%{public}d", rc);
        return RecordPromoterFailure(context, rc, __LINE__);
    }
    if (!CheckRecoveryDatabase(*main)) {
        MEDIA_ERR_LOG("[REBUILD] reopened owner database check failed");
        return RecordPromoterFailure(context, E_HAS_DB_ERROR, __LINE__);
    }
    context.mainStoreReopened = true;
    return true;
}

static bool ResetFinalizingFileIdState(NativeRdb::RdbStore &main, RebuildSessionContext &context,
    ResetFileIdStateFn resetFileIdState)
{
    auto &progress = *context.progress;
    if (progress.value("cursors_reset", false)) {
        return true;
    }
    int64_t maxFileId = 0;
    const int32_t maxRc = main.ExecuteAndGetLong(maxFileId, "SELECT COALESCE(MAX(file_id), 0) FROM Photos");
    if (maxRc != E_OK) {
        MEDIA_ERR_LOG("[REBUILD] finalizing max-file-id failed rc=%{public}d", maxRc);
        return RecordPromoterFailure(context, maxRc, __LINE__);
    }
    const int32_t resetRc = resetFileIdState(maxFileId);
    if (resetRc != E_OK) {
        MEDIA_ERR_LOG("[REBUILD] defer finalizing: file-id cleanup rc=%{public}d", resetRc);
        return RecordPromoterFailure(context, resetRc, __LINE__);
    }
    progress["cursors_reset"] = true;
    if (!WriteRecoveryStatus(context.statusPath, progress)) {
        progress["cursors_reset"] = false;
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    return true;
}

static bool CleanupConfirmedForceImport(const string &mainPath, RebuildSessionContext &context, int64_t count)
{
    auto &progress = *context.progress;
    const auto &statusPath = context.statusPath;
    if (!RefreshImportedDatabaseAcl(mainPath)) {
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    if (!ReverseCloneRestoreMarker::RecreateRebuildMarker(filesystem::path(statusPath).parent_path().string())) {
        MEDIA_ERR_LOG("[REBUILD] defer finalizing: visitor marker");
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    if (!RemoveForceStaging(mainPath, progress)) {
        MEDIA_ERR_LOG("[REBUILD] defer finalizing: staging cleanup");
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    if (!RemoveRecoveryStatus(GetLegacyMetaStatusPath())) {
        MEDIA_ERR_LOG("[REBUILD] defer finalizing: legacy status cleanup");
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    // Retain the durable task until its flag is cleared so a restart can retry that operation.
    if (!ClearOwnedForceFlag()) {
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    if (!PersistCompletedForceRebuild(statusPath, progress, count)) {
        return RecordPromoterFailure(context, E_HAS_FS_ERROR, __LINE__);
    }
    return true;
}

bool FinishConfirmedForceImport(std::shared_ptr<NativeRdb::RdbStore> &main, RebuildSessionContext &context,
    ResetFileIdStateFn resetFileIdState, int64_t &count)
{
    CHECK_AND_RETURN_RET(ReopenConfirmedOwner(main, context), false);
    CHECK_AND_RETURN_RET(ResetFinalizingFileIdState(*main, context, resetFileIdState), false);
    const int32_t countRc = main->ExecuteAndGetLong(count, "SELECT COUNT(1) FROM Photos");
    if (countRc != E_OK) {
        MEDIA_ERR_LOG("[REBUILD] defer finalizing: cannot count imported assets rc=%{public}d", countRc);
        return RecordPromoterFailure(context, countRc, __LINE__);
    }
    context.albumCount = 0;
    int64_t albumCount = 0;
    const int32_t albumRc = main->ExecuteAndGetLong(albumCount, "SELECT COUNT(1) FROM PhotoAlbum");
    if (albumRc == E_OK && albumCount > 0) {
        context.albumCount = static_cast<uint32_t>(albumCount);
    } else if (albumRc != E_OK) {
        MEDIA_WARN_LOG("[REBUILD] finalizing count PhotoAlbum failed rc=%{public}d", albumRc);
    }
    struct stat dbStat {};
    if (lstat(main->GetPath().c_str(), &dbStat) == 0 && dbStat.st_size > 0) {
        context.dbSizeKb = static_cast<uint32_t>(static_cast<uint64_t>(dbStat.st_size) / 1024ULL);
    } else {
        MEDIA_WARN_LOG("[REBUILD] finalizing lstat main db failed errno=%{public}d", errno);
    }
    const int32_t dropRc = main->ExecuteSql("DROP TABLE IF EXISTS media_rebuild_commit");
    if (dropRc != E_OK) {
        MEDIA_ERR_LOG("[REBUILD] defer finalizing: commit cleanup rc=%{public}d", dropRc);
        return RecordPromoterFailure(context, dropRc, __LINE__);
    }
    return CleanupConfirmedForceImport(main->GetPath(), context, count);
}
} // namespace OHOS::Media
