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

#include <cinttypes>
#include <filesystem>
#include <mutex>

#include "ipc_skeleton.h"
#include "medialibrary_db_const.h"
#include "medialibrary_meta_recovery.h"
#include "medialibrary_restore.h"
#include "medialibrary_rdbstore.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "medialibrary_errno.h"

#include "rebuild_admission.h"
#include "rebuild_dfx_reporter.h"
#include "rebuild_status_store.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

enum class ForceCoreTableCheck { HEALTHY, CORRUPT, BUSY, ERROR };

static bool IsForceAdmissionBusy(int32_t rc)
{
    return rc == NativeRdb::E_DATABASE_BUSY || rc == NativeRdb::E_SQLITE_BUSY || rc == NativeRdb::E_SQLITE_LOCKED;
}

static bool IsForceDatabaseCorrupt(int32_t rc)
{
    return rc == NativeRdb::E_SQLITE_CORRUPT || rc == NativeRdb::E_SQLITE_NOT_DB;
}

static ForceCoreTableCheck CheckSingleCoreTable(NativeRdb::RdbStore &main, const char *pragmaSql,
    const char *existsSql, string &detail)
{
    detail.clear();
    const auto [rc, result] = main.Execute(pragmaSql);
    if (rc == E_OK && result.GetString(detail) != E_OK) {
        return ForceCoreTableCheck::ERROR;
    }
    if (IsForceAdmissionBusy(rc)) { return ForceCoreTableCheck::BUSY; }
    if (IsForceDatabaseCorrupt(rc)) { return ForceCoreTableCheck::CORRUPT; }
    if (rc == E_OK) {
        if (detail.empty()) { return ForceCoreTableCheck::ERROR; }
        return detail == "ok" ? ForceCoreTableCheck::HEALTHY : ForceCoreTableCheck::CORRUPT;
    }
    if (rc == NativeRdb::E_SQLITE_ERROR) {
        int64_t tableCount = -1;
        const int32_t metaRc = main.ExecuteAndGetLong(tableCount, existsSql);
        if (IsForceAdmissionBusy(metaRc)) { return ForceCoreTableCheck::BUSY; }
        if (IsForceDatabaseCorrupt(metaRc) || (metaRc == E_OK && tableCount == 0)) {
            detail = "missing core table";
            return ForceCoreTableCheck::CORRUPT;
        }
    }
    return ForceCoreTableCheck::ERROR;
}

static ForceCoreTableCheck CheckForceCoreTables(NativeRdb::RdbStore &main, string &detail)
{
    constexpr const char *photosExistsSql = "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='Photos'";
    const int64_t startMs = MediaFileUtils::UTCTimeMilliSeconds();
    auto photosState = CheckSingleCoreTable(main, "PRAGMA quick_check(Photos)", photosExistsSql, detail);
    const int64_t quickEndMs = MediaFileUtils::UTCTimeMilliSeconds();
    string albumDetail;
    const auto albumState = CheckSingleCoreTable(main, "PRAGMA integrity_check(PhotoAlbum)",
        "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='PhotoAlbum'", albumDetail);
    const int64_t albumEndMs = MediaFileUtils::UTCTimeMilliSeconds();
    // A clean quick_check cannot rule out a missing Photos index entry.
    const bool checkIndexes = photosState == ForceCoreTableCheck::HEALTHY && albumState == ForceCoreTableCheck::HEALTHY;
    if (checkIndexes) {
        photosState = CheckSingleCoreTable(main, "PRAGMA integrity_check(Photos)", photosExistsSql, detail);
    }
    MEDIA_INFO_LOG("[REBUILD] admission timing photosQuickMs=%{public}" PRId64 " albumMs=%{public}" PRId64
        " photosFull=%{public}d photosFullMs=%{public}" PRId64, quickEndMs - startMs, albumEndMs - quickEndMs,
        checkIndexes, MediaFileUtils::UTCTimeMilliSeconds() - albumEndMs);
    if (photosState == ForceCoreTableCheck::BUSY || albumState == ForceCoreTableCheck::BUSY) {
        return ForceCoreTableCheck::BUSY;
    }
    if (photosState == ForceCoreTableCheck::ERROR || albumState == ForceCoreTableCheck::ERROR) {
        return ForceCoreTableCheck::ERROR;
    }
    if (photosState == ForceCoreTableCheck::CORRUPT) {
        return photosState;
    }
    detail = std::move(albumDetail);
    return albumState;
}

static int32_t CheckForceRebuildAdmission(NativeRdb::RdbStore &main, int32_t &restoreRawRc)
{
    restoreRawRc = 0;
    string check;
    const auto firstState = CheckForceCoreTables(main, check);
    if (firstState == ForceCoreTableCheck::BUSY) { return REBUILD_BUSY; }
    if (firstState == ForceCoreTableCheck::HEALTHY) { return REBUILD_HEALTHY; }
    if (firstState == ForceCoreTableCheck::ERROR) { return REBUILD_ADMISSION_FAILED; }
    MEDIA_INFO_LOG("[REBUILD] core table check detected corruption detail=%{public}s", check.c_str());
    restoreRawRc = main.Restore("");
    MEDIA_INFO_LOG("[REBUILD] admission Restore rawRc=%{public}d", restoreRawRc);
    if (IsForceAdmissionBusy(restoreRawRc)) { return REBUILD_BUSY; }
    if (restoreRawRc != E_OK && !MediaLibraryRestore::IsUnavailableBackupResult(restoreRawRc)) {
        return REBUILD_ADMISSION_FAILED;
    }
    const auto recheckState = CheckForceCoreTables(main, check);
    MEDIA_INFO_LOG("[REBUILD] admission recheckState=%{public}d result=%{public}s",
        static_cast<int32_t>(recheckState), check.c_str());
    if (recheckState == ForceCoreTableCheck::BUSY) { return REBUILD_BUSY; }
    if (recheckState == ForceCoreTableCheck::CORRUPT) { return E_OK; }
    if (recheckState == ForceCoreTableCheck::HEALTHY) { return REBUILD_RESTORED; }
    return REBUILD_ADMISSION_FAILED;
}

struct RebuildAdmission {
    int64_t startedAt {MediaFileUtils::UTCTimeMilliSeconds()};
    int32_t restoreRawRc {0};
    uint32_t errLine {0};
    string dbPath;

    int32_t Reject(int32_t code, uint32_t line)
    {
        errLine = line;
        return code;
    }
};

static void LogRebuildAdmissionOutcome(int32_t rc, int32_t restoreRawRc, int64_t elapsed, uint32_t errLine)
{
    if (rc == E_OK) {
        MEDIA_INFO_LOG("[REBUILD] admission accepted restoreRawRc=%{public}d costMs=%{public}" PRId64,
            restoreRawRc, elapsed);
        return;
    }
    if (rc == REBUILD_HEALTHY || rc == REBUILD_RESTORED || rc == REBUILD_BUSY) {
        MEDIA_INFO_LOG("[REBUILD] admission rejected rc=%{public}d restoreRawRc=%{public}d "
            "costMs=%{public}" PRId64 " line=%{public}u",
            rc, restoreRawRc, elapsed, errLine);
        return;
    }
    MEDIA_ERR_LOG("[REBUILD] admission failed rc=%{public}d restoreRawRc=%{public}d "
        "costMs=%{public}" PRId64 " line=%{public}u",
        rc, restoreRawRc, elapsed, errLine);
}

int32_t MediaLibraryMetaRecovery::StartForceRebuild()
{
    RebuildAdmission admission;
    const int32_t rc = StartForceRebuildLocked(admission);
    const int64_t elapsed = MediaFileUtils::UTCTimeMilliSeconds() - admission.startedAt;
    LogRebuildAdmissionOutcome(rc, admission.restoreRawRc, elapsed, admission.errLine);
    if (rc != E_OK) {
        if (admission.dbPath.empty()) {
            const string directory = GetRecoveryRdbDirectory();
            if (!directory.empty()) {
                admission.dbPath = (filesystem::path(directory) / CONST_MEDIA_DATA_ABILITY_DB_NAME).string();
            }
        }
        const RebuildAdmissionDfxInput dfxInput {
            admission.dbPath, rc, admission.restoreRawRc, elapsed, "rebuild_admission.cpp", admission.errLine};
        ReportRebuildAdmissionDfx(dfxInput);
    }
    return rc;
}

int32_t MediaLibraryMetaRecovery::StartForceRebuildLocked(RebuildAdmission &admission)
{
    lock_guard<mutex> control(g_forceControlMutex);
    if (IsRecovering()) { return admission.Reject(REBUILD_BUSY, __LINE__); }
    const string directory = GetRecoveryRdbDirectory();
    if (directory.empty()) { return admission.Reject(REBUILD_ADMISSION_FAILED, __LINE__); }
    const string path = (filesystem::path(directory) / FORCE_STATUS_FILE).string();
    json progress;
    const auto readResult = ReadForceStatus(path, progress);
    if (readResult == ForceStatusRead::MISSING) { PublishForcePendingState(false); }
    if (readResult == ForceStatusRead::READ_ERROR) { return admission.Reject(REBUILD_ADMISSION_FAILED, __LINE__); }
    if (IsFutureForceStatus(progress)) {
        PublishForcePendingState(false);
        MEDIA_WARN_LOG("[REBUILD] refusing to overwrite newer status");
        return admission.Reject(REBUILD_ADMISSION_FAILED, __LINE__);
    }
    if (AcquireForceRebuildTask() != ForceAcquireResult::ACQUIRED) {
        return admission.Reject(REBUILD_BUSY, __LINE__);
    }
    ForceStateReset reset(recoveryState_);
    if (readResult != ForceStatusRead::MISSING) {
        const auto match = MatchForceDatabase(path, progress, rdbRebuilt_.load());
        if (match == ForceDatabaseMatch::DEFER) {
            PublishForcePendingState(true);
            return admission.Reject(REBUILD_BUSY, __LINE__);
        }
        if (match == ForceDatabaseMatch::MATCHED) {
            DecodeForceProgress(progress);
            CacheForceProgress(path, ForcePublicProgress(progress));
            PublishForcePendingState(true);
            g_forceActive.store(true);
            StartForceRebuildWorker(std::move(progress), path);
            reset.armed = false;
            return admission.Reject(REBUILD_BUSY, __LINE__);
        }
        if (!CleanInvalidForceStatus(path, progress)) {
            return admission.Reject(REBUILD_ADMISSION_FAILED, __LINE__);
        }
        ClearOwnedForceFlag();
    }
    const int32_t rc = AdmitNewForceRebuild(path, progress, admission);
    reset.armed = rc != E_OK;
    return rc;
}

int32_t MediaLibraryMetaRecovery::AdmitNewForceRebuild(const string &path, json &progress, RebuildAdmission &admission)
{
    auto main = MediaLibraryRdbStore::GetRawChecked();
    if (main == nullptr) {
        return admission.Reject(REBUILD_ADMISSION_FAILED, __LINE__);
    }
    admission.dbPath = main->GetPath();
    const int32_t rc = CheckForceRebuildAdmission(*main, admission.restoreRawRc);
    if (rc != E_OK) {
        return admission.Reject(rc, __LINE__);
    }
    const int64_t elapsed = MediaFileUtils::UTCTimeMilliSeconds() - admission.startedAt;
    const int32_t launchRc = LaunchAcceptedForceRebuild(path, *main, elapsed, admission.restoreRawRc, progress);
    return launchRc == E_OK ? E_OK : admission.Reject(launchRc, __LINE__);
}

int32_t MediaLibraryMetaRecovery::LaunchAcceptedForceRebuild(const string &path, NativeRdb::RdbStore &main,
    int64_t admissionCostMs, int32_t restoreRawRc, json &progress)
{
    RebuildSessionContext context;
    context.callerUid = IPCSkeleton::GetCallingUid();
    context.callerPid = IPCSkeleton::GetCallingPid();
    context.callerToken = IPCSkeleton::GetCallingFullTokenID();
    context.admissionCostMs = admissionCostMs;
    context.restoreRawRc = restoreRawRc;
    context.decorate = [this](json &p) { DecorateForceProgress(p); };
    ForceContextScope scope(context);
    string statusPath = path;
    if (!PrepareRecoveryProgress(progress, statusPath)) {
        if (progress.is_object() && progress.contains("task_id")) {
            (void)RemoveForceStaging(main.GetPath(), progress);
        }
        (void)RemoveRecoveryStatus(path);
        return REBUILD_ADMISSION_FAILED;
    }
    if (!RemoveCompletedForceRebuild(path)) {
        if (progress.is_object() && progress.contains("task_id")) {
            (void)RemoveForceStaging(main.GetPath(), progress);
        }
        (void)RemoveRecoveryStatus(path);
        return REBUILD_ADMISSION_FAILED;
    }
    CacheForceProgress(path, json());
    progress = EncodeForceProgress(progress);
    DecodeForceProgress(progress);
    context.statusPath = path;
    context.accepted = true;
    g_forceActive.store(true);
    PublishForceProgress(progress);
    StartForceRebuildWorker(std::move(progress), path, context.callerUid, context.callerPid, context.callerToken,
        false, admissionCostMs, restoreRawRc);
    return E_OK;
}
} // namespace OHOS::Media
