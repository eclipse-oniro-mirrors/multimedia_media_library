/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#include "medialibrary_meta_recovery.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>
#include <sys/statvfs.h>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unistd.h>
#include <variant>

#include "acl.h"
#ifdef HAS_BATTERY_MANAGER_PART
#include "battery_srv_client.h"
#endif
#include "cloud_sync_manager.h"
#include "cloud_sync_utils.h"
#include "application_context.h"
#include "rdb_helper.h"
#include "medialibrary_restore.h"
#include "medialibrary_subscriber.h"
#ifdef MEDIALIBRARY_FILE_MGR_SUPPORT
#include "media_file_change_manager.h"
#endif
#include "reverse_clone_restore_marker.h"
#include "media_change_info.h"
#include <fstream>
#include "dfx_utils.h"
#include "directory_ex.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_manager.h"
#include "account_scope.h"
#endif
#include "fdsan_fd.h"
#include "hisysevent.h"
#include "ipc_skeleton.h"
#include "media_asset_bucket_type.h"
#include "media_edit_utils.h"
#include "media_image_framework_utils.h"
#include "media_player_framework_utils.h"
#include "media_scanner_db.h"
#include "media_scanner_manager.h"
#include "global_scanner.h"
#include "media_unique_number_column.h"
#include "medialibrary_album_fusion_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_notify.h"
#include "medialibrary_notify_new.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_tracer.h"
#include "metadata_extractor.h"
#include "mimetype_utils.h"
#include "moving_photo_file_utils.h"
#include "photo_file_utils.h"
#include "post_event_utils.h"
#include "parameters.h"
#include "permission_utils.h"
#include "preferences_helper.h"
#include "rdb_sql_utils.h"
#include "result_set_utils.h"
#include "scanner_utils.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_utils.h"
#ifdef HAS_THERMAL_MANAGER_PART
#include "thermal_mgr_client.h"
#endif
#include "media_string_utils.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include <sstream>
#include <sys/vfs.h>

#include "file_const.h"
#include "file_scan_utils.h"
#endif

#include "meta_backup_serializer.h"
#include "rebuild_admission.h"
#include "rebuild_dfx_reporter.h"
#include "rebuild_meta_restorer.h"
#include "rebuild_staging_calibrator.h"
#include "rebuild_status_store.h"
#include "rebuild_file_id_cleaner.h"
#include "rebuild_import_promoter.h"
#include "rebuild_post_processor.h"

namespace OHOS {
namespace Media {
using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

static int32_t CheckRebuildSpace(const string &mainDbPath, RebuildSessionContext &context)
{
    const string rdbDir = filesystem::path(mainDbPath).parent_path().string();
    struct statvfs vfs {};
    if (statvfs(rdbDir.c_str(), &vfs) != 0) {
        const int err = errno;
        context.rawErrorCode = err != 0 ? -err : E_HAS_FS_ERROR;
        context.errFile = "medialibrary_meta_recovery.cpp";
        context.errLine = static_cast<uint32_t>(__LINE__);
        MEDIA_WARN_LOG("CheckRebuildSpace: statvfs failed, errno=%{public}d", err);
        return E_HAS_FS_ERROR;
    }
    const uint64_t availBytes = static_cast<uint64_t>(vfs.f_bavail) * static_cast<uint64_t>(vfs.f_frsize);
    context.freeSpaceMb = static_cast<uint32_t>(availBytes / (1024ULL * 1024ULL));
    uint64_t dbSize = 0;
    struct stat dbStat {};
    if (lstat(mainDbPath.c_str(), &dbStat) == 0 && dbStat.st_size > 0) {
        dbSize = static_cast<uint64_t>(dbStat.st_size);
    }
    const uint64_t requiredBytes = std::max<uint64_t>(REBUILD_MIN_FREE_BYTES, dbSize * static_cast<uint64_t>(2));
    if (availBytes < requiredBytes) {
        context.failReason = static_cast<uint8_t>(RebuildDfxReason::NO_SPACE);
        context.rawErrorCode = -ENOSPC;
        context.errFile = "medialibrary_meta_recovery.cpp";
        context.errLine = static_cast<uint32_t>(__LINE__);
        MEDIA_ERR_LOG("Insufficient space for rebuild: avail=%{public}llu required=%{public}llu",
            static_cast<unsigned long long>(availBytes), static_cast<unsigned long long>(requiredBytes));
        return REBUILD_FAILED;
    }
    return E_OK;
}

static bool SetStartupParam()
{
    auto currentTime = to_string(MediaFileUtils::UTCTimeSeconds());
    MEDIA_INFO_LOG("SetParameterForClone currentTime:%{public}s", currentTime.c_str());
    bool retFlag = system::SetParameter(CLONE_FLAG, currentTime);
    if (!retFlag) {
        MEDIA_ERR_LOG("Failed to set parameter cloneFlag, retFlag:%{public}d", retFlag);
    }
    return retFlag;
}

// Recovery updates verified fields and adds missing assets without deleting existing rows.

MediaLibraryMetaRecovery &MediaLibraryMetaRecovery::GetInstance()
{
    static MediaLibraryMetaRecovery instance;
    return instance;
}

void MediaLibraryMetaRecovery::CheckRecoveryState()
{
    auto &restore = MediaLibraryRestore::GetInstance();
    if (restore.IsRestoring() || restore.IsBackuping() || HasPendingForceRebuild()) {
        return;
    }
    bool inactive = false;
    if (!metaBackupRunning_.compare_exchange_strong(inactive, true)) {
        return;
    }
    MediaLibraryMetaRecoveryState expect = MediaLibraryMetaRecoveryState::STATE_NONE;
    if (recoveryState_.compare_exchange_strong(expect, MediaLibraryMetaRecoveryState::STATE_BACKING_UP) &&
        !restore.IsRestoring() && !restore.IsBackuping() && !HasPendingForceRebuild()) {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const int32_t accountId = ResolveRecoveryAccountId();
#endif
        std::thread([
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
            accountId,
#endif
            this]() {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
            const AccountScope scope(accountId);
#endif
            struct BackupRunningGuard {
                atomic<bool> &running;
                ~BackupRunningGuard() { running.store(false); }
            } runningGuard {metaBackupRunning_};
            int64_t backupStartTime = MediaFileUtils::UTCTimeMilliSeconds();
            this->DoBackupMetadata();
            int64_t backupTotalTime = MediaFileUtils::UTCTimeMilliSeconds() - backupStartTime;
            backupCostTime_ += backupTotalTime;
            MediaLibraryMetaRecoveryState expect = MediaLibraryMetaRecoveryState::STATE_BACKING_UP;
            if (recoveryState_.compare_exchange_strong(expect, MediaLibraryMetaRecoveryState::STATE_NONE)) {
                MEDIA_INFO_LOG("End backing up normaly, elapse time %{public}" PRId64 " ms", backupTotalTime);
            } else {
                MEDIA_INFO_LOG("End backing up interrupted, elapse time %{public}" PRId64 " ms", backupTotalTime);
            }
        }).detach();
    } else {
        if (expect == MediaLibraryMetaRecoveryState::STATE_NONE) {
            recoveryState_.store(MediaLibraryMetaRecoveryState::STATE_NONE);
        }
        metaBackupRunning_.store(false);
        MEDIA_INFO_LOG("Ignore backing up, current status = %{public}d", expect);
    }
}
void MediaLibraryMetaRecovery::InterruptRecovery()
{
    switch (recoveryState_.load()) {
        case MediaLibraryMetaRecoveryState::STATE_BACKING_UP: {
            MediaLibraryMetaRecoveryState expect = MediaLibraryMetaRecoveryState::STATE_BACKING_UP;
            if (recoveryState_.compare_exchange_strong(expect, MediaLibraryMetaRecoveryState::STATE_NONE)) {
                MEDIA_INFO_LOG("InterruptRecovery: success send interrupt request");
            } else {
                MEDIA_INFO_LOG("InterruptRecovery: backup process is finished, no need to interrupt");
            }
            break;
        }
        case MediaLibraryMetaRecoveryState::STATE_RECOVERING: {
            MEDIA_INFO_LOG("InterruptRecovery: need to interrupt recovery process");
            break;
        }
        default: {
            MEDIA_INFO_LOG("InterruptRecovery: nother recovery or backup is processing, ignore");
            break;
        }
    }
}

bool MediaLibraryMetaRecovery::RecoverAndFinalizeStaging(RebuildSessionContext &context,
    const shared_ptr<NativeRdb::RdbStore> &stage, int32_t &failureCode)
{
    MediaLibraryRdbStore::ScopedRebuildStagingStore scope(stage);
    (void)stage->ExecuteAndGetLong(context.metaCount, "SELECT COUNT(1) FROM Photos");
    CHECK_AND_RETURN_RET(RestoreRecoveryRecords(context, failureCode), false);
    const int32_t rc = FinalizeRecoveryStaging(*stage, context.taskId);
    if (rc != E_OK) {
        failureCode = rc;
        return false;
    }
    return true;
}

static int32_t OpenRecoveryStage(const string &stagePath, bool preparing,
    shared_ptr<NativeRdb::RdbStore> &stage)
{
    const int32_t rc = MediaLibraryRdbStore::OpenRebuildStagingStore(stagePath, preparing, stage);
    if (rc != E_OK) {
        MEDIA_ERR_LOG("Cannot open rebuild staging database, rc=%{public}d", rc);
        const int32_t closeResult = MediaLibraryRdbStore::CloseRebuildStagingStore(stagePath, stage);
        CHECK_AND_PRINT_LOG(closeResult == E_OK, "Cannot close failed rebuild staging store, rc=%{public}d",
            closeResult);
    }
    return rc;
}

static bool SyncRecoveryStageDirectory(const filesystem::path &directory, RebuildSessionContext &context,
    int32_t &failureCode)
{
    if (SyncRecoveryDirectory(directory.string())) {
        return true;
    }
    context.retryableFailure = true;
    failureCode = E_HAS_FS_ERROR;
    return false;
}

static bool ValidateAndResetRecoveryStage(const filesystem::path &directory, const string &stagePath,
    const json &progress, bool preparing, int32_t &failureCode)
{
    const bool unrecorded = preparing && progress["staging"].is_null();
    CHECK_AND_RETURN_RET_LOG(IsRecoveryStageDirectory(directory, nullptr, unrecorded), false,
        "Rebuild staging directory unavailable");
    const auto identity = ReadRecoveryFileIdentity(stagePath, true);
    const bool matchesLedger = !identity.is_null() && identity == progress["staging"];
    CHECK_AND_RETURN_RET_LOG(matchesLedger || (unrecorded && (!identity.is_null() || !HasRecoveryStatus(stagePath))),
        false, "Rebuild staging database changed");
    if (preparing && !identity.is_null()) {
        const int32_t discard = MediaLibraryRdbStore::DeleteRebuildStagingStore(stagePath);
        if (discard != E_OK) {
            failureCode = discard;
        }
        CHECK_AND_RETURN_RET_LOG(discard == E_OK, false,
            "Cannot replace incomplete rebuild staging schema, rc=%{public}d", discard);
    }
    return true;
}

bool MediaLibraryMetaRecovery::PrepareRebuildStaging(RebuildSessionContext &context,
    const string &stagePath, int32_t &failureCode)
{
    auto &progress = *context.progress;
    const auto &statusPath = context.statusPath;
    const auto &taskId = context.taskId;
    const auto directory = filesystem::path(stagePath).parent_path();
    const bool preparing = progress["phase"] == PHASE_PREPARING;
    const int64_t prepareStart = MediaFileUtils::UTCTimeMilliSeconds();
    CHECK_AND_RETURN_RET(ValidateAndResetRecoveryStage(directory, stagePath, progress, preparing, failureCode), false);
    MEDIA_INFO_LOG("[REBUILD] stage_open task=%{public}s create=%{public}d path=%{private}s",
        taskId.c_str(), preparing, stagePath.c_str());
    shared_ptr<NativeRdb::RdbStore> stage;
    const int32_t openResult = OpenRecoveryStage(stagePath, preparing, stage);
    if (openResult != E_OK) {
        failureCode = openResult;
        return false;
    }
    bool ready = true;
    if (preparing) {
        progress["staging"] = ReadRecoveryFileIdentity(stagePath, true);
        progress["phase"] = PHASE_ALBUMS;
        ready = !progress["staging"].is_null() && SyncRecoveryStageDirectory(directory, context, failureCode) &&
            WriteRecoveryStatus(statusPath, progress);
    }
    if (ready) {
        ready = RecoverAndFinalizeStaging(context, stage, failureCode);
    }
    const int32_t closeResult = MediaLibraryRdbStore::CloseRebuildStagingStore(stagePath, stage);
    if (ready && closeResult != E_OK) {
        failureCode = closeResult;
    }
    CHECK_AND_RETURN_RET_LOG(ready && closeResult == E_OK &&
        SyncRecoveryStageDirectory(directory, context, failureCode), false,
        "Cannot finish rebuild staging database, ready=%{public}d, closeRc=%{public}d", ready, closeResult);
    progress["phase"] = PHASE_PROMOTING;
    CHECK_AND_RETURN_RET_LOG(WriteRecoveryStatus(statusPath, progress), false,
        "Cannot persist rebuild promoting phase");
    MEDIA_INFO_LOG("[REBUILD] stage_ready task=%{public}s costMs=%{public}" PRId64, taskId.c_str(),
        MediaFileUtils::UTCTimeMilliSeconds() - prepareStart);
    return true;
}

static int32_t RecordRebuildStageFailure(RebuildSessionContext &context, const string &stagePath,
    int32_t failureCode, uint32_t line)
{
    if (context.rawErrorCode == 0) {
        context.rawErrorCode = failureCode;
    }
    const uint32_t stageSizeKb = QueryRebuildDbSizeKb(stagePath);
    if (stageSizeKb > 0) {
        context.dbSizeKb = stageSizeKb;
    }
    if (context.errFile == nullptr || context.errFile[0] == '\0') {
        context.errFile = "medialibrary_meta_recovery.cpp";
        context.errLine = line;
    }
    return failureCode;
}

static int32_t PrepareForceRecoveryPrereqs(const string &mainPath, RebuildSessionContext &context)
{
    auto &progress = *context.progress;
    if (progress["phase"] == PHASE_PROMOTING) {
        return E_OK;
    }
    if (progress["phase"] != PHASE_VERIFYING && !WaitForceSourcesReady(context)) {
        context.failReason = static_cast<uint8_t>(RebuildDfxReason::SOURCE_UNAVAILABLE);
        context.errFile = "medialibrary_meta_recovery.cpp";
        context.errLine = static_cast<uint32_t>(__LINE__);
        return REBUILD_SOURCE_UNAVAILABLE;
    }
    const int32_t spaceResult = CheckRebuildSpace(mainPath, context);
    if (spaceResult != E_OK) {
        if (spaceResult == E_HAS_FS_ERROR) {
            context.retryableFailure = true;
        }
        return spaceResult;
    }
    if (!StopForceCloud(context)) {
        if (context.failReason == 0) {
            context.failReason = static_cast<uint8_t>(RebuildDfxReason::STOP_CLOUD_FAILED);
        }
        if (context.errFile == nullptr || context.errFile[0] == '\0') {
            context.errFile = "medialibrary_meta_recovery.cpp";
            context.errLine = static_cast<uint32_t>(__LINE__);
        }
        return REBUILD_FAILED;
    }
    return E_OK;
}

int32_t MediaLibraryMetaRecovery::DoDataBaseRecovery(RebuildSessionContext &context)
{
    if (!SetStartupParam()) {
        context.retryableFailure = true;
        context.errFile = "medialibrary_meta_recovery.cpp";
        context.errLine = static_cast<uint32_t>(__LINE__);
        return REBUILD_FAILED;
    }
    auto &progress = *context.progress;
    if (progress["phase"] == PHASE_FINALIZING) {
        return E_OK;
    }
    auto main = MediaLibraryRdbStore::GetRawChecked();
    if (main == nullptr) {
        context.retryableFailure = true;
        context.rawErrorCode = E_HAS_DB_ERROR;
        context.errFile = "medialibrary_meta_recovery.cpp";
        context.errLine = static_cast<uint32_t>(__LINE__);
        return E_HAS_DB_ERROR;
    }
    const int32_t prereqRc = PrepareForceRecoveryPrereqs(main->GetPath(), context);
    if (prereqRc != E_OK) {
        return prereqRc;
    }
    const auto directory = GetRecoveryStageDirectory(main->GetPath(), context.taskId);
    const string stagePath = (directory / filesystem::path(main->GetPath()).filename()).string();
    int32_t failureCode = E_HAS_DB_ERROR;
    if (progress["phase"] != PHASE_PROMOTING && !PrepareRebuildStaging(context, stagePath, failureCode)) {
        return RecordRebuildStageFailure(context, stagePath, failureCode, __LINE__);
    }
    if (!PromoteRecoveryDatabase(*main, stagePath, context, VerifyRecoveryStagingForImport, failureCode)) {
        return RecordRebuildStageFailure(context, stagePath, failureCode, __LINE__);
    }
    return progress["phase"] == PHASE_FINALIZING ? E_OK : E_HAS_DB_ERROR;
}

int32_t MediaLibraryMetaRecovery::WriteMetaStatusToFile(const string &keyPath, const int32_t status)
{
    json j;
    if (!ReadJsonFile(GetLegacyMetaStatusPath(), j) || !j.is_object()) {
        MEDIA_WARN_LOG("ReadFile META_STATUS_PATH failed, will write new META_STATUS_PATH file");
        j = json::object();
    }

    j[keyPath] = json::number_integer_t(status);

    if (!WriteRecoveryStatus(GetLegacyMetaStatusPath(), j)) {
        MEDIA_ERR_LOG("Write recovery bucket status failed");
        return E_FILE_OPER_FAIL;
    }

    return E_OK;
}

int32_t MediaLibraryMetaRecovery::ReadMetaStatusFromFile(set<int32_t> &status)
{
    json j;
    if (!ReadJsonFile(GetLegacyMetaStatusPath(), j) || !j.is_object()) {
        MEDIA_ERR_LOG("ReadFile META_STATUS_PATH failed");
        return E_FILE_OPER_FAIL;
    }

    for (const auto& [key, value] : j.items()) {
        if (!IsNormalPhotoBucket(key)) {
            continue;
        }
        if (!value.is_number_integer()) {
            MEDIA_ERR_LOG("key: %{public}s not is number", key.c_str());
            continue;
        }
        // Read bucket_id which finish recovery
        int32_t val = atoi(key.c_str());
        MEDIA_INFO_LOG("finish recovery bucket_id: %{public}s", key.c_str());
        status.insert(val);
    }

    return E_OK;
}

int32_t MediaLibraryMetaRecovery::ReadMetaRecoveryCountFromFile()
{
    json j;
    int32_t recoverySuccessCnt = 0;

    if (!ReadJsonFile(GetLegacyMetaStatusPath(), j) || !j.is_object()) {
        MEDIA_ERR_LOG("ReadFile META_STATUS_PATH failed");
        return E_FILE_OPER_FAIL;
    }

    for (const auto& [key, value] : j.items()) {
        if (!IsNormalPhotoBucket(key)) {
            continue;
        }
        if (!value.is_number_integer()) {
            MEDIA_ERR_LOG("key: %{public}s not is number", key.c_str());
            continue;
        }
        int32_t val = value.get<int32_t>();
        recoverySuccessCnt += val;
        MEDIA_INFO_LOG("finish recovery bucket_id: %{public}s, recovery success count=%{public}d", key.c_str(), val);
    }

    return recoverySuccessCnt;
}

int32_t MediaLibraryMetaRecovery::SetRdbRebuiltStatus(bool status)
{
    rdbRebuilt_.store(status);
    reBuiltCount_++;
    return E_OK;
}

static void RecoveryStartTimeSave()
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs =
        NativePreferences::PreferencesHelper::GetPreferences(
            MediaPathUtils::AdaptPreferencesPathForAllDevice(RECOVERY_CONFIG, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return;
    }
    prefs->PutLong(RECOVERY_START_TIME, MediaFileUtils::UTCTimeMilliSeconds());
    prefs->FlushSync();
}

static int64_t RecoveryStartTimeRestore()
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs =
        NativePreferences::PreferencesHelper::GetPreferences(
            MediaPathUtils::AdaptPreferencesPathForAllDevice(RECOVERY_CONFIG, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return MediaFileUtils::UTCTimeMilliSeconds();
    }
    return prefs->GetLong(RECOVERY_START_TIME, 0);
}

bool MediaLibraryMetaRecovery::IsRecovering() const
{
    return recoveryState_.load() == MediaLibraryMetaRecoveryState::STATE_RECOVERING;
}

static int64_t FlushForcePhaseTiming(RebuildSessionContext &context, int64_t now)
{
    if (context.timedPhase.empty()) {
        return 0;
    }
    const int64_t elapsed = std::max<int64_t>(0, now - context.phaseStart);
    const int64_t total = context.phaseCosts.value(context.timedPhase, int64_t(0)) + elapsed;
    context.phaseCosts[context.timedPhase] = total;
    context.phaseStart = now;
    return total;
}

static void UpdateForceTiming(const json &progress, RebuildSessionContext &context)
{
    const int64_t now = MediaFileUtils::UTCTimeMilliSeconds();
    const string phase = progress.value("phase", string(PHASE_PREPARING));
    if (context.timedPhase == phase) {
        return;
    }
    const string previousPhase = context.timedPhase;
    if (!previousPhase.empty()) {
        const int64_t totalCost = FlushForcePhaseTiming(context, now);
        MEDIA_INFO_LOG("[REBUILD] phase_done task=%{public}s phase=%{public}s costMs=%{public}" PRId64,
            context.taskId.c_str(), previousPhase.c_str(), totalCost);
    }
    MEDIA_INFO_LOG("[REBUILD] phase_transition task=%{public}s from=%{public}s to=%{public}s",
        context.taskId.c_str(), previousPhase.empty() ? "none" : previousPhase.c_str(), phase.c_str());
    context.timedPhase = phase;
    context.phaseStart = now;
}

void MediaLibraryMetaRecovery::DecorateForceProgress(json &progress)
{
    auto &context = *g_forceContext;
    UpdateForceTiming(progress, context);
    const json stats = progress.value("stats", EmptyForceStats());
    metaSkippedCnt_ = stats.value("metaSkippedCount", int64_t(0));
    recoveredFromScanCnt_ = stats.value("recoveredFromScanCount", int64_t(0));
    fieldMismatchCnt_ = stats.value("fieldMismatchCount", int64_t(0));
    consistentCnt_ = stats.value("consistentCount", int64_t(0));
    recoverySuccCnt_ = ForceBucketTotal(progress, "meta_buckets", 1);
    recoveryTotalBackupCnt_ = ForceBucketTotal(progress, "meta_buckets", 0);
}

void MediaLibraryMetaRecovery::TickForceRebuildProgress()
{
    auto *context = g_forceContext;
    if (context == nullptr || context->progress == nullptr || context->reporting) {
        return;
    }
    context->reporting = true;
    PublishForceProgress(*context->progress, true);
    context->reporting = false;
}

void MediaLibraryMetaRecovery::StartForceRebuildWorker(json progress, const string &path,
    int32_t callerUid, int32_t callerPid, uint64_t callerToken, bool resumed,
    int64_t admissionCostMs, int32_t restoreRawRc)
{
    const uint64_t generation = g_forceTaskGeneration.fetch_add(1) + 1;
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    const int32_t accountId = ResolveRecoveryAccountId();
#endif
    std::thread([
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        accountId,
#endif
        this, progress = std::move(progress), path, callerUid, callerPid, callerToken, resumed,
        admissionCostMs, restoreRawRc, generation]() mutable {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const AccountScope account(accountId);
#endif
        RunForceRebuild(std::move(progress), path, callerUid, callerPid, callerToken, resumed,
            admissionCostMs, restoreRawRc, generation);
    }).detach();
}

static bool CleanupFailedForceRebuild(NativeRdb::RdbStore *main, const string &path,
    const json &progress)
{
    const string mainPath = main != nullptr ? main->GetPath() :
        (filesystem::path(path).parent_path() / "media_library.db").string();
    CHECK_AND_RETURN_RET_LOG(RemoveForceStaging(mainPath, progress, true), false,
        "[REBUILD] failed staging cleanup");
    CHECK_AND_RETURN_RET(ClearOwnedForceFlag(), false);
    if (!RemoveRecoveryStatus(path)) {
        CHECK_AND_PRINT_LOG(WriteRecoveryStatus(path, progress), "[REBUILD] cannot retain failed task for cleanup");
        return false;
    }
    return true;
}

int32_t MediaLibraryMetaRecovery::CompleteForceRebuild(RebuildSessionContext &context, int32_t result,
    int64_t count, json &terminalEvent)
{
    auto &progress = *context.progress;
    const auto &path = context.statusPath;
    const string phase = progress.value("phase", string(PHASE_PREPARING));
    const auto &taskId = progress["task_id"].get_ref<const string &>();
    const int32_t rawRc = context.rawErrorCode != 0 ? context.rawErrorCode : result;
    if (result != E_OK) {
        auto main = MediaLibraryRdbStore::GetRawChecked();
        bool cleaned = CleanupFailedForceRebuild(main.get(), path, progress);
        for (int32_t delay : FORCE_RETRY_BACKOFF_MS) {
            if (cleaned) {
                break;
            }
            this_thread::sleep_for(chrono::milliseconds(delay));
            cleaned = CleanupFailedForceRebuild(main.get(), path, progress);
        }
        MEDIA_WARN_LOG("[REBUILD] terminal failure task=%{public}s phase=%{public}s rc=%{public}d cleaned=%{public}d",
            taskId.c_str(), phase.c_str(), result, cleaned);
        if (cleaned) {
            ResumeFailedForceCloud(context);
        }
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("unavailable", "rebuild failed");
        if (result != REBUILD_SOURCE_UNAVAILABLE) {
            result = REBUILD_FAILED;
        }
    }
    if (result == E_OK) {
        rdbRebuilt_.store(false);
    }
    context.taskId = taskId;
    context.finalRc = result;
    context.recoveredPhotos = result == E_OK ? count : 0;
    FlushForcePhaseTiming(context, MediaFileUtils::UTCTimeMilliSeconds());
    recoveryCostTime_.store(std::max<int64_t>(0, MediaFileUtils::UTCTimeMilliSeconds() - context.startedAt));
    terminalEvent = result == E_OK ? BuildCompletedForceProgress(progress, count) :
        json {{"state", static_cast<int32_t>(RebuildProgressState::FAILED)},
            {"processedCount", ForceStateForPhase(phase) == 1 ? context.metaCount : context.checkedCount},
            {"errorCode", result}};
    MEDIA_INFO_LOG("[REBUILD] finish task=%{public}s result=%{public}d rawRc=%{public}d totalCostMs=%{public}" PRId64,
        taskId.c_str(), result, rawRc, recoveryCostTime_.load());
    ReportRebuildSessionDfx(context, result == E_OK ? RebuildDfxResult::COMPLETED : RebuildDfxResult::FAILED,
        result, rawRc, phase);
    return result;
}

struct RebuildSessionInit {
    int32_t callerUid {0};
    int32_t callerPid {0};
    uint64_t callerToken {0};
    bool resumed {false};
    int64_t admissionCostMs {0};
    int32_t restoreRawRc {0};
};

static void InitRebuildSessionContext(RebuildSessionContext &context, const string &path, json &progress,
    const RebuildSessionInit &init)
{
    context.statusPath = path;
    context.taskId = ReadJsonStringOrDefault(progress, "task_id");
    context.progress = &progress;
    context.callerUid = init.callerUid;
    context.callerPid = init.callerPid;
    context.callerToken = init.callerToken;
    context.resumed = init.resumed;
    const string dbPath = (filesystem::path(path).parent_path() / CONST_MEDIA_DATA_ABILITY_DB_NAME).string();
    context.envFlags = CollectRebuildEnvFlags(dbPath);
    context.freeSpaceMb = QueryRebuildFreeSpaceMb(dbPath);
    context.dbSizeKb = QueryRebuildDbSizeKb(dbPath);
    context.trigger = init.resumed ? "ResumeForceRebuild" : "StartForceRebuild";
    context.accepted = true;
    context.admissionCostMs = init.admissionCostMs;
    context.restoreRawRc = init.restoreRawRc;
    context.cloudStopped = progress.value("cloud_stopped", false);
    context.startedAt = progress.value("started_at_ms", context.startedAt);
    context.timedPhase = progress.value("phase", string(PHASE_PREPARING));
    context.phaseStart = MediaFileUtils::UTCTimeMilliSeconds();
    context.lastState = ForceStateForPhase(context.timedPhase);
    context.lastReportMs = context.phaseStart;
}

int32_t MediaLibraryMetaRecovery::RecoverFromStoredForceProgress(RebuildSessionContext &context,
    bool priorImportIntent)
{
    auto &progress = *context.progress;
    // A verified rollback supersedes the import attempt recorded on disk for this session.
    progress["import_attempted"] = context.importOutcome != ForceImportOutcome::NOT_COMMITTED &&
        (priorImportIntent || progress.value("import_attempted", false));
    context.cloudStopped = context.cloudStopped || progress.value("cloud_stopped", false);
    progress["cloud_stopped"] = context.cloudStopped;
    RestoreForceCounters(progress);
    const auto lastState = static_cast<RebuildProgressState>(context.lastState);
    context.lastCount = lastState == RebuildProgressState::REBUILDING ? context.metaCount : context.checkedCount;
    const int32_t result = DoDataBaseRecovery(context);
    RollbackForceUnit();
    context.unitStore.reset();
    DecorateForceProgress(progress);
    return result;
}

static void RetainForceRebuild(RebuildSessionContext &context, const string &phase, int32_t result)
{
    PublishForcePendingState(true);
    MEDIA_WARN_LOG("[REBUILD] retry exhausted; retain task=%{public}s phase=%{public}s rc=%{public}d",
        context.taskId.c_str(), phase.c_str(), result);
    FlushForcePhaseTiming(context, MediaFileUtils::UTCTimeMilliSeconds());
    ReportRebuildSessionDfx(context, RebuildDfxResult::RETAIN, REBUILD_FAILED,
        context.rawErrorCode != 0 ? context.rawErrorCode : result, phase);
}

static void ResetForceAttemptState(RebuildSessionContext &context)
{
    context.retryableFailure = false;
    context.rawErrorCode = 0;
    context.failReason = 0;
    context.errFile = "";
    context.errLine = 0;
}

static int32_t FinalizeRecoveredMainStore(RebuildSessionContext &context, int64_t &count)
{
    auto main = MediaLibraryRdbStore::GetRawChecked();
    if (main == nullptr || ReadRecoveryFileIdentity(main->GetPath()) != (*context.progress)["database"]) {
        context.rawErrorCode = E_HAS_DB_ERROR;
        context.errFile = "medialibrary_meta_recovery.cpp";
        context.errLine = static_cast<uint32_t>(__LINE__);
        return REBUILD_FAILED;
    }
    const auto resetFileId = [](int64_t maxFileId) {
        return ResetRecoveryFileIdState(maxFileId, PHASE_FINALIZING);
    };
    return FinishConfirmedForceImport(main, context, resetFileId, count) ? E_OK : REBUILD_FAILED;
}

static void SleepForceRetryBackoff(RebuildSessionContext &context, const string &phase,
    int32_t result, bool retain, size_t attempt)
{
    const int32_t delay = FORCE_RETRY_BACKOFF_MS[attempt];
    MEDIA_WARN_LOG("[REBUILD] retry task=%{public}s phase=%{public}s rc=%{public}d preserve=%{public}d "
        "delayMs=%{public}d", context.taskId.c_str(), phase.c_str(), result, retain, delay);
    FlushForcePhaseTiming(context, MediaFileUtils::UTCTimeMilliSeconds());
    this_thread::sleep_for(chrono::milliseconds(delay));
    context.phaseStart = MediaFileUtils::UTCTimeMilliSeconds();
}

optional<int32_t> MediaLibraryMetaRecovery::RunForceRebuildAttempts(RebuildSessionContext &context, int64_t &count)
{
    auto &progress = *context.progress;
    const auto &path = context.statusPath;
    size_t localCheckpoint = progress.at("local_buckets").size();
    for (size_t attempt = 0;; ++attempt) {
        ResetForceAttemptState(context);
        const bool priorImportIntent = progress.value("import_attempted", false);
        const auto reload = ReloadForceProgress(path, progress);
        if (reload == ForceDatabaseMatch::REPLACED) {
            CacheForceProgress(path, json());
            (void)HasPendingForceRebuild();
            MEDIA_WARN_LOG("[REBUILD] task status was replaced; stop worker task=%{public}s", context.taskId.c_str());
            return nullopt;
        }
        const bool reloadDeferred = reload == ForceDatabaseMatch::DEFER;
        int32_t result = E_HAS_FS_ERROR;
        if (reloadDeferred || reload == ForceDatabaseMatch::MAIN_UNAVAILABLE) {
            context.rawErrorCode = E_HAS_FS_ERROR;
            context.errFile = "medialibrary_meta_recovery.cpp";
            context.errLine = static_cast<uint32_t>(__LINE__);
        } else {
            result = RecoverFromStoredForceProgress(context, priorImportIntent);
        }
        if (result == E_OK) {
            result = FinalizeRecoveredMainStore(context, count);
            if (result == E_OK) {
                return E_OK;
            }
        }
        const string phase = progress.value("phase", string(PHASE_PREPARING));
        const bool retain = reloadDeferred || IsForceImportUnsettled(progress);
        const bool retryable = context.retryableFailure || result == E_HAS_FS_ERROR ||
            result == NativeRdb::E_SQLITE_IOERR || IsForceDatabaseBusy(result);
        // A later bucket must not inherit the retries spent on a previously committed bucket.
        if (!reloadDeferred && phase == PHASE_SCAN_OUT_OF_LAKE && result == E_HAS_FS_ERROR &&
            progress.at("local_buckets").size() > localCheckpoint) {
            localCheckpoint = progress.at("local_buckets").size();
            attempt = 0;
        }
        const auto action = ChooseForceRetryAction(retain, retryable, attempt);
        if (action == ForceRetryAction::FINISH) {
            return result;
        }
        // Keep the last visible progress during backoff. Only the worker rolls back to the checkpoint.
        if (action == ForceRetryAction::RETAIN) {
            CacheForceProgress(path, json());
            RetainForceRebuild(context, phase, result);
            return nullopt;
        }
        SleepForceRetryBackoff(context, phase, result, retain, attempt);
    }
}

void MediaLibraryMetaRecovery::RunForceRebuild(json progress, const string &path,
    int32_t callerUid, int32_t callerPid, uint64_t callerToken, bool resumed,
    int64_t admissionCostMs, int32_t restoreRawRc, uint64_t generation)
{
    struct BackgroundStatusRefreshGuard {
        ~BackgroundStatusRefreshGuard()
        {
            MedialibrarySubscriber::RefreshBackgroundTaskStatus();
#ifdef MEDIALIBRARY_FILE_MGR_SUPPORT
            if (!MediaLibraryMetaRecovery::GetInstance().IsForceRebuildBlockingTasks()) {
                MediaFileChangeManager::ResumeDeferredFileChanges();
            }
#endif
        }
    } refreshBgOnExit;
    ForceStateReset reset(recoveryState_);
    MedialibrarySubscriber::RefreshBackgroundTaskStatus();
    RebuildSessionContext context;
    const RebuildSessionInit init {callerUid, callerPid, callerToken, resumed, admissionCostMs, restoreRawRc};
    InitRebuildSessionContext(context, path, progress, init);
    context.decorate = [this](json &p) { DecorateForceProgress(p); };
    context.tick = [this]() { TickForceRebuildProgress(); };
    context.save = [&context, &progress]() { return WriteRecoveryStatus(context.statusPath, progress); };
    context.notifyProgress = NotifyRebuildPhase;
    ForceContextScope scope(context);
    int64_t count = 0;
    const auto result = RunForceRebuildAttempts(context, count);
    if (!result.has_value()) {
        if (IsForceImportUnsettled(progress)) {
            lock_guard<mutex> control(g_forceControlMutex);
            ScheduleRetainedResume(path, context.taskId);
        }
        return;
    }
    json terminalEvent;
    const int32_t completed = CompleteForceRebuild(context, *result, count, terminalEvent);
    {
        lock_guard<mutex> control(g_forceControlMutex);
        CacheForceProgress(path, json());
        g_forceActive.store(false);
        recoveryState_.store(MediaLibraryMetaRecoveryState::STATE_NONE);
        reset.armed = false;
    }
    if (terminalEvent.is_object()) {
        NotifyForceProgress(terminalEvent);
    }
    // If a newer attempt failed before importing, the preceding database still owns its pending work.
    if (completed == E_OK || HasRecoveryStatus(GetForcePostPath(path))) {
        TriggerForceRebuildSideEffects(generation, completed == E_OK);
    }
}

int32_t MediaLibraryMetaRecovery::StartLegacyMetaRecovery(bool isNeedReport)
{
    auto &restore = MediaLibraryRestore::GetInstance();
    if (metaBackupRunning_.load() || restore.IsRestoring() || restore.IsBackuping()) {
        return E_OK;
    }
    auto state = recoveryState_.load();
    do {
        if (state != MediaLibraryMetaRecoveryState::STATE_NONE &&
            state != MediaLibraryMetaRecoveryState::STATE_RECOVERING_ABORT) { return E_OK; }
    } while (!recoveryState_.compare_exchange_weak(state, MediaLibraryMetaRecoveryState::STATE_RECOVERING));
    if (metaBackupRunning_.load() || restore.IsRestoring() || restore.IsBackuping()) {
        recoveryState_.store(state);
        return E_OK;
    }
    StatisticRestore();
    const string statusPath = GetLegacyMetaStatusPath();
    const bool hasStatus = HasRecoveryStatus(statusPath);
    if (!hasStatus && !rdbRebuilt_.load()) {
        recoveryState_.store(MediaLibraryMetaRecoveryState::STATE_NONE);
        MEDIA_INFO_LOG("StartAsyncRecovery: no need to recovery");
        return E_OK;
    }
    metaStatus.clear();
    const int32_t prepareRc = hasStatus ? ReadMetaStatusFromFile(metaStatus) :
        (WriteRecoveryStatus(statusPath, json::object()) ? E_OK : E_FILE_OPER_FAIL);
    if (prepareRc != E_OK) {
        recoveryState_.store(MediaLibraryMetaRecoveryState::STATE_RECOVERING_ABORT);
        MEDIA_ERR_LOG("[LEGACY_META] cannot prepare bucket progress rc=%{public}d", prepareRc);
        return prepareRc;
    }
    LaunchLegacyMetaWorker(isNeedReport);
    return E_OK;
}

void MediaLibraryMetaRecovery::LaunchLegacyMetaWorker(bool isNeedReport)
{
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    const int32_t accountId = ResolveRecoveryAccountId();
#endif
    std::thread([
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        accountId,
#endif
        this, isNeedReport]() {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const AccountScope scope(accountId);
#endif
        const int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
        DoLegacyDataBaseRecovery();
        const int64_t cost = MediaFileUtils::UTCTimeMilliSeconds() - start;
        recoveryCostTime_.fetch_add(cost);
        const bool pending = HasRecoveryStatus(GetLegacyMetaStatusPath());
        recoveryState_.store(pending ? MediaLibraryMetaRecoveryState::STATE_RECOVERING_ABORT :
            MediaLibraryMetaRecoveryState::STATE_NONE);
        if (isNeedReport) {
            StatisticReport();
        } else {
            StatisticSave();
        }
        MEDIA_INFO_LOG("[LEGACY_META] finish pending=%{public}d rebuilt=%{public}d recovered=%{public}" PRId64
            " costMs=%{public}" PRId64, pending, rdbRebuilt_.load(), recoverySuccCnt_.load(), cost);
    }).detach();
}

void MediaLibraryMetaRecovery::DoLegacyDataBaseRecovery()
{
    activeRebuildProgress_ = nullptr;
    activeRebuildStatusPath_.clear();
    excludedLakePaths_.clear();
    oldAlbumIdToLpath.clear();
    lpathToNewAlbumId.clear();
    emptyLpathUserAlbumIds_.clear();
    recoverySuccCnt_.store(0);
    recoveryTotalBackupCnt_.store(0);
    metaSkippedCnt_.store(0);
    recoveredFromScanCnt_.store(0);
    fieldMismatchCnt_.store(0);
    consistentCnt_.store(0);
    MEDIA_INFO_LOG("[LEGACY_META] begin target=main rebuilt=%{public}d", rdbRebuilt_.load());
    SetStartupParam();
    const bool cloudStopped = CloudSyncUtils::IsCloudSyncSwitchOn() &&
        FileManagement::CloudSync::CloudSyncManager::GetInstance().StopSync(CONST_BUNDLE_NAME, true) == E_OK;
    RefreshThumbnail();
    const string root = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES);
    const string albumPath = root + ".meta/album.json";
    const int32_t albumRc = AlbumRecovery(albumPath);
    MEDIA_INFO_LOG("[LEGACY_META] album recovery rc=%{public}d", albumRc);
    int32_t photoRc = albumRc;
    if (albumRc == E_OK) {
        if (HasRecoveryStatus(albumPath)) {
            LoadAlbumMaps(albumPath);
        }
        photoRc = PhotoRecovery(root + ".meta/Photo");
    }
    if (photoRc == E_OK) {
        CHECK_AND_PRINT_LOG(RemoveRecoveryStatus(GetLegacyMetaStatusPath()), "[LEGACY_META] status cleanup failed");
        rdbRebuilt_.store(false);
    }
    MEDIA_INFO_LOG("[LEGACY_META] photo recovery rc=%{public}d", photoRc);
    RefreshLegacyAlbumCount();
    RestartCloudSync(cloudStopped && CloudSyncUtils::IsCloudSyncSwitchOn());
    oldAlbumIdToLpath.clear();
    lpathToNewAlbumId.clear();
    emptyLpathUserAlbumIds_.clear();
    excludedLakePaths_.clear();
}

int32_t MediaLibraryMetaRecovery::StartAsyncRecovery()
{
    return StartAsyncRecovery(true);
}

int32_t MediaLibraryMetaRecovery::StartAsyncRecovery(bool isNeedReport)
{
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    const int32_t accountId = ResolveRecoveryAccountId();
    const AccountScope scope(accountId);
#endif
    ResumeForceRebuild();
    lock_guard<mutex> control(g_forceControlMutex);
    const string formalPath = (filesystem::path(GetRecoveryRdbDirectory()) / FORCE_STATUS_FILE).string();
    json formal;
    if (IsForceRebuilding() || ReadForceStatus(formalPath, formal) != ForceStatusRead::MISSING) {
        return E_OK;
    }
    return StartLegacyMetaRecovery(isNeedReport);
}

int32_t MediaLibraryMetaRecovery::DeleteMetaDataByPath(const string &filePath)
{
    string metaFilePath;
    if (PhotoFileUtils::GetMetaPathFromOrignalPath(filePath, metaFilePath) != E_OK) {
        MEDIA_ERR_LOG("DeleteMetaDataByPath: invalid photo filePath, %{public}s",
            DfxUtils::GetSafePath(filePath).c_str());
        return E_INVALID_PATH;
    }

    if (remove(metaFilePath.c_str()) != 0 && errno != ENOENT) {
        MEDIA_ERR_LOG("remove metafile failed %{public}d, path %s", errno, DfxUtils::GetSafePath(metaFilePath).c_str());
    }

    MEDIA_DEBUG_LOG("metafile removed Succ. %{public}s",
        DfxUtils::GetSafePath(metaFilePath).c_str());
    return E_OK;
}

void MediaLibraryMetaRecovery::StopCloudSync()
{
    MEDIA_INFO_LOG("Begin StopCloudSync");
    FileManagement::CloudSync::CloudSyncManager::GetInstance().StopSync(CONST_BUNDLE_NAME, true);
}

void MediaLibraryMetaRecovery::RestartCloudSync()
{
    RestartCloudSync(false);
}

void MediaLibraryMetaRecovery::RestartCloudSync(bool triggerFullSync)
{
    bool retFlag = system::SetParameter(CLONE_FLAG, "0");
    if (!retFlag) {
        MEDIA_ERR_LOG("Failed to set parameter cloneFlag, retFlag:%{public}d", retFlag);
    }
    if (triggerFullSync) {
        auto &manager = FileManagement::CloudSync::CloudSyncManager::GetInstance();
        const int32_t resetRc = manager.ResetCursor();
        const int32_t syncRc = manager.StartSync(CONST_BUNDLE_NAME);
        MEDIA_INFO_LOG("[REBUILD] cloud full sync resetRc=%{public}d startRc=%{public}d", resetRc, syncRc);
        CHECK_AND_PRINT_LOG(resetRc == E_OK && syncRc == E_OK,
            "[REBUILD] cloud full sync request failed; recovered database remains committed");
    }
    MEDIA_INFO_LOG("End StartCloudSync full=%{public}d", triggerFullSync);
}

static int32_t QueryInt(const NativeRdb::AbsRdbPredicates &predicates,
    const std::vector<std::string> &columns, const std::string &queryColumn, int32_t &value)
{
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        return E_DB_FAIL;
    }
    value = GetInt32Val(queryColumn, resultSet);
    return E_OK;
}

static int32_t QueryAllPhoto(bool backup)
{
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.And()->BeginWrap()->EqualTo(PhotoColumn::PHOTO_POSITION, "1")->Or()
        ->EqualTo(PhotoColumn::PHOTO_POSITION, "3")->EndWrap();

    if (backup) {
        predicates.BeginWrap()
                  ->EqualTo(PhotoColumn::PHOTO_METADATA_FLAGS, static_cast<int>(MetadataFlags::TYPE_NEW))
                  ->Or()
                  ->EqualTo(PhotoColumn::PHOTO_METADATA_FLAGS, static_cast<int>(MetadataFlags::TYPE_DIRTY))
                  ->Or()
                  ->IsNull(PhotoColumn::PHOTO_METADATA_FLAGS)
                  ->EndWrap();
    }

    std::vector<std::string> columns = { "count(1) AS count" };
    std::string queryColumn = "count";
    int32_t count = 0;
    int32_t errCode = QueryInt(predicates, columns, queryColumn, count);
    if (errCode != E_OK) {
        MEDIA_ERR_LOG("query local image fail: %{public}d", errCode);
    }
    return count;
}

void MediaLibraryMetaRecovery::StatisticSave()
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(RECOVERY_CONFIG, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return;
    }
    prefs->PutLong(BACKUP_PHOTO_COUNT, backupSuccCnt_.load());
    prefs->PutLong(BACKUP_COST_TIME, backupCostTime_.load());
    prefs->PutLong(REBUILT_COUNT, reBuiltCount_.load());
    prefs->PutLong(RECOVERY_BACKUP_TOTAL_COUNT, recoveryTotalBackupCnt_.load());
    prefs->PutLong(RECOVERY_SUCC_PHOTO_COUNT, recoverySuccCnt_.load());
    prefs->PutLong(RECOVERY_COST_TIME, recoveryCostTime_.load());
    prefs->FlushSync();
}

void MediaLibraryMetaRecovery::StatisticRestore()
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(RECOVERY_CONFIG, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return;
    }
    backupSuccCnt_ = prefs->GetLong(BACKUP_PHOTO_COUNT, 0);
    backupCostTime_ = prefs->GetLong(BACKUP_COST_TIME, 0);
    reBuiltCount_ += prefs->GetLong(REBUILT_COUNT, 0);  // reBuiltCount_ will be set before Restore
    recoveryTotalBackupCnt_ = prefs->GetLong(RECOVERY_BACKUP_TOTAL_COUNT, 0);
    recoverySuccCnt_ = prefs->GetLong(RECOVERY_SUCC_PHOTO_COUNT, 0);
    recoveryCostTime_ = prefs->GetLong(RECOVERY_COST_TIME, 0);
}

void MediaLibraryMetaRecovery::StatisticReset()
{
    backupSuccCnt_ = 0;
    backupCostTime_ = 0;

    if (recoveryState_.load() != MediaLibraryMetaRecoveryState::STATE_RECOVERING) {
        reBuiltCount_ = 0;
        recoverySuccCnt_ = 0;
        recoveryCostTime_ = 0;
        recoveryTotalBackupCnt_ = 0;
    }

    StatisticSave();
}

void MediaLibraryMetaRecovery::StatisticReport(bool instant)
{
    static constexpr char MEDIA_LIBRARY[] = "MEDIALIBRARY";
    int64_t totalPhotoCount = QueryAllPhoto(false);
    int64_t totalBackupCount = GetTotalBackupFileCount();
    int64_t reBuiltCount = (instant == true ? -1 : reBuiltCount_.load());
    int ret = HiSysEventWrite(
        MEDIA_LIBRARY,
        "MEDIALIB_META_RECOVERY_INFO",
        HiviewDFX::HiSysEvent::EventType::STATISTIC,
        "TOTAL_PHOTO_COUNT", totalPhotoCount,
        "TOTAL_BACKUP_COUNT", totalBackupCount,
        "BACKUP_PHOTO_COUNT", backupSuccCnt_.load(),
        "BACKUP_COST_TIME", backupCostTime_.load(),
        "REBUILT_COUNT", reBuiltCount,
        "RECOVERY_BACKUP_TOTAL_COUNT", recoveryTotalBackupCnt_.load(),
        "RECOVERY_SUCC_PHOTO_COUNT", recoverySuccCnt_.load(),
        "RECOVERY_COST_TIME", recoveryCostTime_.load());
    if (ret != 0) {
        MEDIA_ERR_LOG("RecoveryStatistic error:%{public}d", ret);
    }
    MEDIA_INFO_LOG("instant %{public}d, TOTAL_PHOTO_COUNT %{public}" PRId64 ", TOTAL_BACKUP_COUNT %{public}" PRId64 ","
        "BACKUP_PHOTO_COUNT %{public}" PRId64 " BACKUP_COST_TIME %{public}" PRId64 ", "
        "REBUILT_COUNT %{public}" PRId64 ", RECOVERY_BACKUP_TOTAL_COUNT %{public}" PRId64 ","
        " RECOVERY_SUCC_PHOTO_COUNT %{public}" PRId64 ","
        "RECOVERY_COST_TIME %{public}" PRId64,
        instant, totalPhotoCount, totalBackupCount, backupSuccCnt_.load(), backupCostTime_.load(),
        reBuiltCount, recoveryTotalBackupCnt_.load(), recoverySuccCnt_.load(), recoveryCostTime_.load());
}

void MediaLibraryMetaRecovery::RecoveryStatistic()
{
    StatisticReport();
    StatisticReset();
}

MediaLibraryMetaRecovery::ForceStateReset::~ForceStateReset()
{
    if (armed) {
        g_forceActive.store(false);
        state_.store(MediaLibraryMetaRecoveryState::STATE_NONE);
    }
}

bool MediaLibraryMetaRecovery::HasPendingForceRebuild() const
{
    return HasStoredForceRebuild();
}

bool MediaLibraryMetaRecovery::IsForceRebuildBlockingTasks() const
{
    return g_forceActive.load(std::memory_order_acquire) || forcePending_.load(std::memory_order_acquire);
}

void MediaLibraryMetaRecovery::SetForceRebuildPending(bool pending)
{
    forcePending_.store(pending, std::memory_order_release);
}

string MediaLibraryMetaRecovery::GetForceRebuildInfo() const
{
    lock_guard<mutex> control(g_forceControlMutex);
    const string directory = GetRecoveryRdbDirectory();
    if (directory.empty()) {
        return {};
    }
    return ReadStoredForceRebuildInfo((filesystem::path(directory) / FORCE_STATUS_FILE).string());
}

int32_t MediaLibraryMetaRecovery::ClearForceRebuildInfo()
{
    lock_guard<mutex> control(g_forceControlMutex);
    const string directory = GetRecoveryRdbDirectory();
    if (directory.empty()) {
        return REBUILD_ADMISSION_FAILED;
    }
    const string path = (filesystem::path(directory) / FORCE_STATUS_FILE).string();
    if (IsForceRebuilding() || HasRecoveryStatus(path)) {
        return REBUILD_BUSY;
    }
    if (!RemoveCompletedForceRebuild(path)) {
        return REBUILD_ADMISSION_FAILED;
    }
    CacheForceProgress(path, json());
    MEDIA_INFO_LOG("[REBUILD] clear_info rc=0");
    return E_OK;
}

static std::atomic<bool> g_forceResumeRetryPending {false};

MediaLibraryMetaRecovery::ForceAcquireResult MediaLibraryMetaRecovery::AcquireForceRebuildTask()
{
    // Never replace the owner while an old post operation is in flight, or wait here on IPC.
    unique_lock<mutex> post(g_forcePostMutex, try_to_lock);
    CHECK_AND_RETURN_RET(post.owns_lock(), ForceAcquireResult::BUSY_CONFLICT);
    auto state = recoveryState_.load();
    do {
        if (state == MediaLibraryMetaRecoveryState::STATE_RECOVERING) {
            return ForceAcquireResult::ALREADY_RECOVERING;
        }
        if (state == MediaLibraryMetaRecoveryState::STATE_BACKING_UP) {
            return ForceAcquireResult::BUSY_CONFLICT;
        }
    } while (!recoveryState_.compare_exchange_weak(state, MediaLibraryMetaRecoveryState::STATE_RECOVERING));
    auto &restore = MediaLibraryRestore::GetInstance();
    if (restore.IsRestoring() || restore.IsBackuping() || metaBackupRunning_.load()) {
        recoveryState_.store(state);
        return ForceAcquireResult::BUSY_CONFLICT;
    }
    return ForceAcquireResult::ACQUIRED;
}

bool MediaLibraryMetaRecovery::IsForceRebuilding() const
{
    return g_forceActive.load();
}

static void ResetIdleForceFlag(bool hadFormalStatus)
{
    if (!hadFormalStatus) {
        return;
    }
    auto &recovery = MediaLibraryMetaRecovery::GetInstance();
    auto &restore = MediaLibraryRestore::GetInstance();
    const string path = (filesystem::path(GetRecoveryRdbDirectory()) / FORCE_STATUS_FILE).string();
    json saved;
    const bool pendingFormal = ReadForceStatus(path, saved) != ForceStatusRead::MISSING;
    if (!recovery.IsRecovering() && !restore.IsRestoring() && !restore.IsBackuping() &&
        !pendingFormal) { ClearOwnedForceFlag(); }
}

static bool PrepareStoredForceStatus(const string &path, json &progress, bool rebuilt)
{
    const auto match = MatchForceDatabase(path, progress, rebuilt);
    if (match == ForceDatabaseMatch::MATCHED) {
        return true;
    }
    if (match == ForceDatabaseMatch::REPLACED) {
        (void)CleanInvalidForceStatus(path, progress);
    }
    return false;
}

void MediaLibraryMetaRecovery::ScheduleRetainedResume(const string &path, const string &taskId)
{
    // All registrations and wake-ups are serialized by g_forceControlMutex.
    static set<pair<string, string>> waiting;
    if (!waiting.emplace(path, taskId).second) {
        return;
    }
    std::thread([
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        accountId = ResolveRecoveryAccountId(),
#endif
        this, path, taskId]() {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const AccountScope account(accountId);
#endif
        constexpr auto RETAINED_RETRY_INTERVAL = chrono::seconds(30);
        bool retry = true;
        while (retry) {
            this_thread::sleep_for(RETAINED_RETRY_INTERVAL);
            lock_guard<mutex> control(g_forceControlMutex);
            retry = ResumeForceRebuildLocked(path, taskId);
            if (!retry) {
                waiting.erase({path, taskId});
            }
        }
    }).detach();
}

void MediaLibraryMetaRecovery::ScheduleForceRebuildResumeRetry()
{
    if (g_forceResumeRetryPending.exchange(true)) {
        return;
    }
    std::thread([
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        accountId = ResolveRecoveryAccountId(),
#endif
        this]() {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const AccountScope account(accountId);
#endif
        RunForceRebuildResumeRetry();
    }).detach();
}

void MediaLibraryMetaRecovery::RunForceRebuildResumeRetry()
{
    constexpr int32_t MAX_RESUME_RETRY_ATTEMPTS = 150;
    constexpr int32_t RESUME_RETRY_INTERVAL_MS = 100;
    for (int32_t attempt = 0; attempt < MAX_RESUME_RETRY_ATTEMPTS; ++attempt) {
        this_thread::sleep_for(chrono::milliseconds(RESUME_RETRY_INTERVAL_MS));
        if (IsRecovering() || !HasPendingForceRebuild()) {
            break;
        }
        auto &restore = MediaLibraryRestore::GetInstance();
        if (recoveryState_.load() == MediaLibraryMetaRecoveryState::STATE_BACKING_UP ||
            restore.IsRestoring() || restore.IsBackuping() || metaBackupRunning_.load()) {
            continue;
        }
        g_forceResumeRetryPending.store(false);
        ResumeForceRebuild();
        return;
    }
    g_forceResumeRetryPending.store(false);
    if (!IsRecovering() && HasPendingForceRebuild()) {
        MEDIA_ERR_LOG("[REBUILD] resume retry exhausted while pending status remains");
    }
}

void MediaLibraryMetaRecovery::ResumeForceRebuild()
{
    lock_guard<mutex> control(g_forceControlMutex);
    const string path = (filesystem::path(GetRecoveryRdbDirectory()) / FORCE_STATUS_FILE).string();
    (void)ResumeForceRebuildLocked(path, {});
}

// Return true only when the same retained task needs another delayed check.
bool MediaLibraryMetaRecovery::ResumeForceRebuildLocked(const string &path, const string &expectedTask)
{
    if (IsRecovering()) {
        return true;
    }
    json progress;
    const auto readResult = ReadForceStatus(path, progress);
    if (readResult == ForceStatusRead::READ_ERROR) {
        return true;
    }
    if (readResult == ForceStatusRead::MISSING) {
        PublishForcePendingState(false);
        if (expectedTask.empty() && HasRecoveryStatus(GetForcePostPath(path))) {
            TriggerForceRebuildSideEffects(g_forceTaskGeneration.load());
        }
        return false;
    }
    if (IsFutureForceStatus(progress)) {
        PublishForcePendingState(false);
        MEDIA_WARN_LOG("[REBUILD] skip resume of newer status version");
        return false;
    }
    const bool retained = readResult == ForceStatusRead::OK && HasActiveForceStatus(progress) &&
        IsForceImportUnsettled(progress);
    if (!expectedTask.empty() && (!retained || progress["task_id"] != expectedTask)) {
        return false;
    }
    const auto acquire = AcquireForceRebuildTask();
    if (acquire != ForceAcquireResult::ACQUIRED) {
        if (acquire == ForceAcquireResult::BUSY_CONFLICT) {
            PublishForcePendingState(readResult == ForceStatusRead::OK);
            if (!retained) {
                ScheduleForceRebuildResumeRetry();
            } else if (expectedTask.empty()) {
                ScheduleRetainedResume(path, progress.at("task_id").get_ref<const string &>());
            }
        }
        return retained;
    }
    if (StartStoredForceTask(path, progress)) {
        return false;
    }
    const bool stillExists = HasRecoveryStatus(path);
    PublishForcePendingState(stillExists);
    ResetIdleForceFlag(!stillExists);
    if (retained && stillExists && expectedTask.empty()) {
        ScheduleRetainedResume(path, progress.at("task_id").get_ref<const string &>());
    }
    return retained && stillExists;
}

bool MediaLibraryMetaRecovery::StartStoredForceTask(const string &path, json &progress)
{
    ForceStateReset reset(recoveryState_);
    if (!PrepareStoredForceStatus(path, progress, rdbRebuilt_.load())) {
        return false;
    }
    DecodeForceProgress(progress);
    PublishForcePendingState(true);
    g_forceActive.store(true);
    CacheForceProgress(path, ForcePublicProgress(progress));
    MEDIA_INFO_LOG("[REBUILD] resume task=%{public}s phase=%{public}s",
        progress["task_id"].get_ref<const string &>().c_str(),
        progress["phase"].get_ref<const string &>().c_str());
    StartForceRebuildWorker(std::move(progress), path);
    reset.armed = false;
    return true;
}
} // namespace Media
} // namespace OHOS
