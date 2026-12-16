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
#define MLOG_TAG "MediaLibraryRestore"

#include <chrono>

#include "acl.h"
#include "medialibrary_meta_recovery.h"
#include "medialibrary_restore.h"
#include "dfx_utils.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_tracer.h"
#include "medialibrary_unistore_manager.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "parameter.h"
#include "parameters.h"
#include "post_event_utils.h"
#include "medialibrary_notify_new.h"
#ifdef CLOUD_SYNC_MANAGER
#include "cloud_sync_manager.h"
#endif

namespace OHOS {
namespace Media {
namespace {
    const std::string SWITCH_STATUS_KEY = "persist.multimedia.medialibrary.rdb_switch_status";
    const std::string CLOUD_STOP_FLAG_K = "persist.kernel.medialibrarydata.stopflag";
    const std::string CLOUD_STOP_FLAG_V = "1";
    constexpr int PARAMETER_E_OK        = 0;
    constexpr int WAIT_SECONDS          = 30;
    constexpr int SLEEP_SECONDS         = 60;
    constexpr int MAX_RETRY_TIMES       = 2;
    constexpr auto RESTORE_FAILURE_COOLDOWN = std::chrono::seconds(30);
    enum HA_SWITCH_STATUS : uint32_t {
        HA_SWITCH_READY = 0,
        HA_SWITCHING = 1
    };
} // namespace

MediaLibraryRestore &MediaLibraryRestore::GetInstance()
{
    static MediaLibraryRestore instance;
    return instance;
}

void MediaLibraryRestore::SaveHAModeSwitchStatusToPara(const int64_t &status)
{
    int ret = SetParameter(SWITCH_STATUS_KEY.c_str(), std::to_string(status).c_str());
    CHECK_AND_RETURN_LOG((ret == PARAMETER_E_OK), "MediaLibraryRestore SetParameter switch error");
}

static int64_t RestoreClockMs(std::chrono::steady_clock::time_point time)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
}

bool MediaLibraryRestore::IsUnavailableBackupResult(int32_t rc)
{
    // Only explicit backup absence/corruption/invalid-key/unsupported results permit rebuilding.
    return rc == NativeRdb::E_INVALID_FILE_PATH || rc == NativeRdb::E_DB_NOT_EXIST ||
        rc == NativeRdb::E_ALREADY_CLOSED ||
        rc == NativeRdb::E_SQLITE_CORRUPT || rc == NativeRdb::E_SQLITE_NOT_DB || rc == NativeRdb::E_SQLITE_IOERR ||
        rc == NativeRdb::E_INVALID_SECRET_KEY || rc == NativeRdb::E_NOT_SUPPORT || rc == NativeRdb::E_NOT_SUPPORTED;
}

void MediaLibraryRestore::CheckRestore(const int32_t &errCode)
{
    MEDIA_DEBUG_LOG("CheckRestore is called, errcode=%{public}d", errCode);
    if (errCode != NativeRdb::E_SQLITE_CORRUPT ||
        RestoreClockMs(std::chrono::steady_clock::now()) < restoreRetryAfterMs_.load() ||
        MediaLibraryMetaRecovery::GetInstance().IsRecovering() ||
        MediaLibraryMetaRecovery::GetInstance().HasPendingForceRebuild()) {
        return;
    }
    MEDIA_INFO_LOG("Restore is called");
    // bug33: check(!isRestoring_) 与 set(isRestoring_=true) 原为两条独立原子指令，数据库损坏时
    // 多个 RDB 失败路径可并发进入并各自 detach restore 线程，对同一 DB 并发执行破坏性 Restore("")。
    // compare_exchange 将 check-set 合并为单条原子指令，仅一个线程能转出并起线程。
    bool expected = false;
    CHECK_AND_RETURN_LOG(isRestoring_.compare_exchange_strong(expected, true), "RdbStore is restoring");

    if (RestoreClockMs(std::chrono::steady_clock::now()) < restoreRetryAfterMs_.load() ||
        MediaLibraryMetaRecovery::GetInstance().IsRecovering() ||
        MediaLibraryMetaRecovery::GetInstance().HasPendingForceRebuild()) {
        isRestoring_ = false;
        return;
    }
    std::string date = DfxUtils::GetCurrentDateMillisecond();
    VariantMap map = {{KEY_DB_CORRUPT, std::move(date)}};
    PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_CORRUPT_ERR, map);

    std::thread([] {
        MEDIA_INFO_LOG("MediaLibraryRestore::Restore [start]");
        auto rdb = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        if (rdb == nullptr) {
            MediaLibraryRestore::GetInstance().isRestoring_ = false;
            MEDIA_ERR_LOG("Restore rdbStore is nullptr");
            return;
        }

void MediaLibraryRestore::RestoreDatabase()
{
    MEDIA_INFO_LOG("MediaLibraryRestore::Restore [start]");
    auto rdb = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdb == nullptr) {
        isRestoring_ = false;
        MEDIA_ERR_LOG("Restore rdbStore is nullptr");
        return;
    }
    int retryTimes = MAX_RETRY_TIMES;
    int errCode = NativeRdb::E_OK;
    do {
        MediaLibraryTracer tracer;
        tracer.Start("MediaLibraryRestore::Restore");
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("unavailable", "Database corrupted");
        errCode = rdb->Restore("");
        MEDIA_INFO_LOG("MediaLibraryRestore::Restore errCode = %{public}d", errCode);
        if (errCode == NativeRdb::E_SQLITE_BUSY) {
            retryTimes--;
            continue;
        }
        if (errCode == NativeRdb::E_OK) {
            restoreRetryAfterMs_.store(0);
            Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("available", "");
        } else if (IsUnavailableBackupResult(errCode)) {
            const auto retryAfter = std::chrono::steady_clock::now() + RESTORE_FAILURE_COOLDOWN;
            restoreRetryAfterMs_.store(RestoreClockMs(retryAfter));
            MEDIA_WARN_LOG("Restore paused after unusable backup, rc=%{public}d", errCode);
        }
        break;
    } while (retryTimes > 0);
    MEDIA_INFO_LOG("MediaLibraryRestore::Restore [end]. errCode = %{public}d", errCode);
    isRestoring_ = false;
}

#ifdef CLOUD_SYNC_MANAGER
void MediaLibraryRestore::StopCloudSync()
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryRestore::StopCloudSync");
    int32_t ret = FileManagement::CloudSync::CloudSyncManager::GetInstance().StopSync(CONST_BUNDLE_NAME, true);
    CHECK_AND_RETURN_LOG(ret == PARAMETER_E_OK, "StopCloudSync fail, errcode = %{public}d", ret);
    std::this_thread::sleep_for(std::chrono::seconds(WAIT_SECONDS));
    MEDIA_INFO_LOG("StopCloudSync wait done, start backup");
}
#endif

static bool IsForceRebuildBlockingBackup()
{
    auto &recovery = MediaLibraryMetaRecovery::GetInstance();
    return recovery.IsRecovering() || recovery.HasPendingForceRebuild();
}

void MediaLibraryRestore::CheckBackup()
{
    MEDIA_INFO_LOG("CheckBackup is called");
    CHECK_AND_RETURN_LOG((!isRestoring_), "CheckBackup: is restoring, return");
    CHECK_AND_RETURN_LOG(!IsForceRebuildBlockingBackup(), "CheckBackup: rebuild in progress");

    auto rdb = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG((rdb != nullptr), "CheckBackup: rdbStore is nullptr");
    if (!rdb->IsSlaveDiffFromMaster()) {
        MEDIA_INFO_LOG("CheckBackup: isSlaveDiffFromMaster [false], return");
        return;
    }
    MEDIA_INFO_LOG("CheckBackup: isSlaveDiffFromMaster [true]");
    DoRdbBackup();
}

#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
namespace {
struct ResetBackupState {
    std::atomic<bool> &flag;
    ~ResetBackupState() { flag = false; }
};
} // namespace

void MediaLibraryRestore::BackupForCurrentAccount()
{
    CHECK_AND_RETURN_LOG(!IsForceRebuildBlockingBackup(), "rebuild in progress");
    MEDIA_INFO_LOG("BackupForCurrentAccount is called");
    auto rdb = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdb != nullptr, "BackupForCurrentAccount: rdbStore is nullptr");
    if (!rdb->IsSlaveDiffFromMaster()) {
        MEDIA_INFO_LOG("BackupForCurrentAccount: slave in sync, skip");
        return;
    }
    if (!MediaLibraryRdbUtils::ExecuteDatabaseQuickCheck(rdb)) {
        MEDIA_ERR_LOG("BackupForCurrentAccount: QuickCheck fail");
        return;
    }
    bool expected = false;
    CHECK_AND_RETURN_LOG(isBackuping_.compare_exchange_strong(expected, true), "backup already in progress");
    ResetBackupState reset {isBackuping_};
    CHECK_AND_RETURN_LOG(!IsForceRebuildBlockingBackup(), "rebuild in progress");
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryRestore::BackupForCurrentAccount");
    int errCode = rdb->Backup("", false);
    MEDIA_INFO_LOG("BackupForCurrentAccount: Backup done, errCode=%{public}d", errCode);
    if (errCode == NativeRdb::E_OK) {
        Acl::AclSetSlaveDatabase();
    }
}
#endif

void MediaLibraryRestore::ResetHAModeSwitchStatus()
{
    auto switchStatus = HA_SWITCH_READY;
    SaveHAModeSwitchStatusToPara(std::move(switchStatus));
#ifdef CLOUD_SYNC_MANAGER
    if (IsForceRebuildBlockingBackup()) {
        MEDIA_INFO_LOG("ResetHAModeSwitchStatus: skip cloud sync resume during rebuild");
        return;
    }
    auto ret = FileManagement::CloudSync::CloudSyncManager::GetInstance().StartSync(CONST_BUNDLE_NAME);
    MEDIA_INFO_LOG("ResetHAModeSwitchStatus::StartSync [%{public}d]", ret);
    ret = FileManagement::CloudSync::CloudSyncManager::GetInstance().DownloadThumb();
    MEDIA_INFO_LOG("ResetHAModeSwitchStatus::DownloadThumb [%{public}d]", ret);
#endif
}

void MediaLibraryRestore::DoRdbBackup()
{
    CHECK_AND_RETURN_LOG(!IsForceRebuildBlockingBackup(), "Rebuild in progress");
    bool expected = false;
    CHECK_AND_RETURN_LOG(isBackuping_.compare_exchange_strong(expected, true), "Backup already in progress");
    if (IsForceRebuildBlockingBackup()) {
        isBackuping_ = false;
        return;
    }

    std::thread([] { GetInstance().RunDeferredRdbBackup(); }).detach();
}

void MediaLibraryRestore::RunDeferredRdbBackup()
{
    MEDIA_INFO_LOG("DoRdbBackup: Backup [start]");
    {
        MEDIA_INFO_LOG("DoRdbBackup: wait_for [start]");
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait_for(lock, std::chrono::seconds(SLEEP_SECONDS),
            [this] { return !IsBackuping(); });
        MEDIA_INFO_LOG("DoRdbBackup: wait_for [end]");
    }
    CHECK_AND_RETURN_LOG(IsBackuping(),
        "DoRdbBackup: backup interrupted during wait");
    auto currentTime = MediaFileUtils::UTCTimeSeconds();
    SaveHAModeSwitchStatusToPara(currentTime);
#ifdef CLOUD_SYNC_MANAGER
    StopCloudSync();
#endif
    auto rdb = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdb == nullptr || !IsBackuping() || IsForceRebuildBlockingBackup()) {
        ResetHAModeSwitchStatus();
        isBackuping_ = false;
        MEDIA_ERR_LOG("DoRdbBackup: rdb is nullptr or interrupt or isbackuping false");
        return;
    }
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryRestore::DoRdbBackup Backup");
    if (!MediaLibraryRdbUtils::ExecuteDatabaseQuickCheck(rdb)
        || !IsBackuping()) {
        ResetHAModeSwitchStatus();
        isBackuping_ = false;
        MEDIA_ERR_LOG("DoRdbBackup: QuickCheck fail");
        return;
    }
    MEDIA_INFO_LOG("DoRdbBackup: Backup [start]");
    isDoingBackup_ = true;
    int errCode = rdb->Backup("", false);
    isDoingBackup_ = false;
    if (errCode == NativeRdb::E_OK) {
        Acl::AclSetSlaveDatabase();
    }
    MEDIA_INFO_LOG("DoRdbBackup: Backup [end]. errCode = %{public}d", errCode);
    ResetHAModeSwitchStatus();
    if (errCode != NativeRdb::E_CANCEL) {
        isBackuping_ = false;
    }
}

void MediaLibraryRestore::InterruptBackup()
{
    MEDIA_INFO_LOG("InterruptBackup [start]");
    if (!isBackuping_.load()) {
        MEDIA_INFO_LOG("rdb is not backuping, no need to interrupt");
        return;
    }
    auto rdb = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG((rdb != nullptr), "[InterruptBackup] rdbStore is nullptr");
    int errCode = rdb->InterruptBackup();
    isBackuping_ = false;
    ResetHAModeSwitchStatus();
    cv_.notify_all();
    MEDIA_INFO_LOG("InterruptBackup [end]. errCode = %{public}d", errCode);
}

void MediaLibraryRestore::CheckResultSet(const std::shared_ptr<NativeRdb::ResultSet> &resultSet)
{
    MediaLibraryTracer tracer;
    tracer.Start("CheckResultSet");
    if (resultSet == nullptr) {
        return;
    }
    int count;
    int errCode = resultSet->GetRowCount(count);
    CheckRestore(errCode);
}

bool MediaLibraryRestore::IsRestoring() const
{
    return isRestoring_;
}

bool MediaLibraryRestore::IsBackuping() const
{
    return isBackuping_.load();
}

bool MediaLibraryRestore::IsRealBackuping() const
{
    return isDoingBackup_;
}
} // namespace Media
} // namespace OHOS
