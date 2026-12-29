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

#include <chrono>
#include <thread>

#include "acl.h"
#include "album_accurate_refresh.h"
#include "asset_accurate_refresh.h"
#include "cloud_share_sync_foundation_service.h"
#include "cloud_sync_manager.h"
#include "cloud_sync_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_meta_recovery.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_notify.h"
#include "medialibrary_notify_new.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "media_column.h"
#include "medialibrary_rdbstore.h"
#include "parameters.h"
#include "rdb_store.h"
#include "reverse_clone_restore_marker.h"
#include "thumbnail_service.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_scope.h"
#endif

#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include "file_scan_utils.h"
#include "media_file_utils.h"
#include "media_lake_check_manager.h"
#endif

#include "rebuild_post_processor.h"
#include "rebuild_status_store.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

int32_t RefreshThumbnail(bool refreshDatabaseAcl)
{
    MediaLibraryKvStoreManager::GetInstance().RebuildInvalidKvStore(KvStoreValueType::MONTH_ASTC);
    MediaLibraryKvStoreManager::GetInstance().RebuildInvalidKvStore(KvStoreValueType::YEAR_ASTC);
    if (refreshDatabaseAcl) {
        Acl::AclSetDatabase();
    }
    return E_OK;
}

static int32_t ScheduleRestoredThumbnails()
{
    auto service = ThumbnailService::GetInstance();
    const int32_t rc = service == nullptr ? E_ERR : service->RestoreThumbnailDualFrame();
    CHECK_AND_PRINT_LOG(rc == E_OK, "[REBUILD] cannot schedule restored thumbnails, rc=%{public}d", rc);
    return rc;
}

static int32_t NotifyRecoveredAlbums()
{
    AccurateRefresh::AssetAccurateRefresh::NotifyForReCheck();
    AccurateRefresh::AlbumAccurateRefresh::NotifyForReCheck();
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    watch->Notify(PhotoAlbumColumns::ALBUM_URI_PREFIX, NotifyType::NOTIFY_ADD);
    watch->Notify(PhotoAlbumColumns::ALBUM_URI_PREFIX, NotifyType::NOTIFY_UPDATE);
    watch->Notify(PhotoColumn::DEFAULT_PHOTO_URI, NotifyType::NOTIFY_ADD);
    return E_OK;
}

#ifdef MEDIALIBRARY_LAKE_SUPPORT
static int32_t MarkLakeCheckDue()
{
    constexpr int64_t CHECK_PERIOD_SECONDS = 72 * 60 * 60;
    const int64_t dueTime = MediaFileUtils::UTCTimeSeconds() - CHECK_PERIOD_SECONDS - 1;
    CHECK_AND_RETURN_RET(dueTime > 0, E_ERR);
    const string key = FileScanUtils::IsDefaultAccount() ?
        "persist.multimedia.medialibrary.in.lake.check_time" :
        "persist.multimedia.medialibrary.in.lake.check_privacy_time";
    if (!system::SetParameter(key, to_string(dueTime))) {
        MEDIA_WARN_LOG("[REBUILD] cannot roll back lake check timestamp");
        return E_ERR;
    }
    return E_OK;
}
#endif

static int32_t RequestRebuildSearchDonation()
{
    const bool useOldPath =
        system::GetBoolParameter("persist.multimedia.media_analysis_service.search_oldpath_enable", true);
    if (useOldPath) {
        MEDIA_INFO_LOG("[REBUILD] skip new search donation on old path");
        return E_OK;
    }
    auto store = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET_LOG(store != nullptr, E_ERR, "[REBUILD] search donation owner unavailable");

    DistributedRdb::DistributedConfig config {};
    config.isRebuild = true;
    const auto start = std::chrono::steady_clock::now();
    const int32_t rc = store->SetDistributedTables({PhotoColumn::PHOTOS_TABLE},
        DistributedRdb::DISTRIBUTED_SEARCH, config);
    const auto costMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    if (rc != E_OK) {
        MEDIA_WARN_LOG("[REBUILD] search donation request failed rc=%{public}d costMs=%{public}lld",
            rc, static_cast<long long>(costMs));
        return rc;
    }
    MEDIA_INFO_LOG("[REBUILD] search donation requested costMs=%{public}lld", static_cast<long long>(costMs));
    return E_OK;
}

mutex g_forcePostMutex;

static bool ReadForcePost(const string &path, json &post)
{
    CHECK_AND_RETURN_RET(ReadForceStatus(path, post) == ForceStatusRead::OK, false);
    CHECK_AND_RETURN_RET_LOG(IsValidForcePost(post), false, "[REBUILD] invalid post_process record");
    auto main = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET(main != nullptr, false);
    const auto mainPath = main->GetPath();
    return filesystem::path(mainPath).parent_path() == filesystem::path(path).parent_path() &&
        post["database"] == ReadRecoveryFileIdentity(mainPath);
}

static bool PreparePostKvStore(const string &path, json &post, const char *name,
    KvStoreValueType type, bool &writeFailed)
{
    auto &pending = post["pending"];
    auto &manager = MediaLibraryKvStoreManager::GetInstance();
    const string open = string(name) + "_open";
    const string swapping = string(name) + "_swapping";
    // A previous process may have died on either side of deletion. A handle alone proves neither.
    CHECK_AND_RETURN_RET_LOG(!pending.contains(swapping), false,
        "[REBUILD] unconfirmed kv replacement step=%{public}s", name);
    if (pending.contains(name)) {
        pending.erase(name);
        pending[swapping] = true;
        if (!SaveForcePost(path, post)) {
            writeFailed = true;
            MEDIA_ERR_LOG("[REBUILD] cannot claim post_process step=%{public}s", name);
            return false;
        }
        KvRebuildStage stage;
        const int32_t rc = manager.RebuildInvalidKvStore(type, stage);
        MEDIA_INFO_LOG("[REBUILD] post_process step=%{public}s rc=%{public}d stage=%{public}d",
            name, rc, static_cast<int32_t>(stage));
        if (rc != E_OK && stage == KvRebuildStage::REMOVING) {
            MEDIA_WARN_LOG("[REBUILD] unconfirmed kv replacement step=%{public}s", name);
            return false;
        }
        pending.erase(swapping);
        if (rc != E_OK) {
            pending[stage == KvRebuildStage::NOT_STARTED ? string(name) : open] = true;
        }
        // Only this worker knows whether deletion completed. Retry the checkpoint, never the deletion.
        if (!SaveForcePost(path, post)) {
            MEDIA_WARN_LOG("[REBUILD] retry kv checkpoint step=%{public}s", name);
            writeFailed = !SaveForcePost(path, post);
        }
        if (writeFailed || rc == E_OK || stage == KvRebuildStage::NOT_STARTED) {
            return !writeFailed && rc == E_OK;
        }
    }
    if (!pending.contains(open)) {
        return true;
    }
    const auto store = manager.GetKvStore(KvStoreRoleType::OWNER, type);
    MEDIA_INFO_LOG("[REBUILD] post_process step=%{public}s opened=%{public}d", open.c_str(), store != nullptr);
    CHECK_AND_RETURN_RET(store != nullptr, false);
    pending.erase(open);
    writeFailed = !SaveForcePost(path, post);
    return !writeFailed;
}

struct ForcePostSteps {
    const string &path;
    json &post;
    bool retry = false;
    bool writeFailed = false;

    template<typename Action>
    bool Run(const char *name, Action action)
    {
        if (writeFailed) {
            return false;
        }
        auto &pending = post["pending"];
        if (!pending.contains(name)) {
            return true;
        }
        const int32_t rc = action();
        MEDIA_INFO_LOG("[REBUILD] post_process step=%{public}s rc=%{public}d", name, rc);
        if (rc != E_OK) {
            retry = true;
            return false;
        }
        pending.erase(name);
        if (!SaveForcePost(path, post)) {
            MEDIA_ERR_LOG("[REBUILD] cannot checkpoint post_process step=%{public}s", name);
            writeFailed = true;
            return false;
        }
        return true;
    }
};

static void ProcessPostThumbnails(ForcePostSteps &steps)
{
    auto &pending = steps.post["pending"];
    const bool prepareThumbs = pending.contains("month") || pending.contains("year") ||
        pending.contains("month_open") || pending.contains("year_open");
    const bool monthReady = PreparePostKvStore(steps.path, steps.post, "month",
        KvStoreValueType::MONTH_ASTC, steps.writeFailed);
    if (steps.writeFailed) {
        return;
    }
    const bool yearReady = PreparePostKvStore(steps.path, steps.post, "year",
        KvStoreValueType::YEAR_ASTC, steps.writeFailed);
    if (steps.writeFailed) {
        return;
    }
    if (monthReady && yearReady) {
        const bool aclReady = steps.Run("kv_acl", []() {
            constexpr uint16_t permission = ACL_PERM::Value::READ | ACL_PERM::Value::WRITE | ACL_PERM::Value::EXECUTE;
            const int32_t rc = Acl::EnableAcl(KVDB_DIR, ACL_XATTR_ACCESS, permission, MEDIA_DB_ACL_GROUP);
            CHECK_AND_RETURN_RET(rc == E_OK, rc);
            return Acl::RecursiveEnableAcl(KVDB_DIR, ACL_XATTR_ACCESS, permission, MEDIA_DB_ACL_GROUP);
        });
        if (aclReady) {
            steps.Run("kv_marker", []() {
                return ReverseCloneRestoreMarker::RecreateRebuildMarker(KVDB_DIR) ? E_OK : E_ERR;
            });
        }
        if (prepareThumbs) {
            // Only accelerate the first batch when both stores become ready.
            (void)ScheduleRestoredThumbnails();
        }
    } else {
        steps.retry = prepareThumbs && (pending.contains("month") || pending.contains("year") ||
            pending.contains("month_open") || pending.contains("year_open"));
    }
}

static bool ProcessForcePost(const string &path, json &post)
{
    ForcePostSteps steps {path, post};
    ProcessPostThumbnails(steps);
    CHECK_AND_RETURN_RET(!steps.writeFailed, true);
    auto &pending = post["pending"];
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    if (pending.contains("lake") && steps.Run("lake", MarkLakeCheckDue)) {
        auto lakeCheck = MediaInLakeCheckManager::GetInstance();
        if (lakeCheck != nullptr) {
            lakeCheck->Start();
        } else {
            MEDIA_WARN_LOG("[REBUILD] lake check due, immediate start unavailable");
        }
    }
#endif
    steps.Run("search", RequestRebuildSearchDonation);
    auto &manager = FileManagement::CloudSync::CloudSyncManager::GetInstance();
    const auto resetAndStart = [&steps, &manager](const char *step, const string &bundle, auto reset) {
        if (!steps.Run(step, reset)) {
            return;
        }
        // Only the reset is durable. Later sync requests belong to the normal sync path.
        const int32_t startRc = manager.StartSync(bundle);
        MEDIA_INFO_LOG("[REBUILD] post_process step=%{public}s startRc=%{public}d", step, startRc);
    };
    if (pending.contains("share_reset") && CloudSyncUtils::IsSharedAlbumCloudSyncSwitchOn()) {
        resetAndStart("share_reset", SHARED_ALBUM_BUNDLE_NAME,
            [&manager]() { return manager.ResetCursor(true, SHARED_ALBUM_BUNDLE_NAME); });
    }
    if (pending.contains("cloud_reset") && CloudSyncUtils::IsCloudSyncSwitchOn()) {
        resetAndStart("cloud_reset", CONST_BUNDLE_NAME, [&manager]() { return manager.ResetCursor(); });
    }
    // Never flush a later step over an uncertain checkpoint. The worker reloads before retrying.
    CHECK_AND_RETURN_RET(!steps.writeFailed, true);
    if (pending.empty()) {
        CHECK_AND_RETURN_RET_LOG(RemoveRecoveryStatus(path), true, "[REBUILD] cannot remove empty post_process");
    }
    MEDIA_INFO_LOG("[REBUILD] post_process done remaining=%{public}s", pending.dump().c_str());
    return steps.retry;
}

bool MediaLibraryMetaRecovery::ResumePendingRebuildCloudSync()
{
    const string status = (filesystem::path(GetRecoveryRdbDirectory()) / FORCE_STATUS_FILE).string();
    json post;
    CHECK_AND_RETURN_RET(ReadForcePost(GetForcePostPath(status), post), false);
    const auto &pending = post["pending"];
    const bool cloud = pending.contains("cloud_reset");
    const bool cloudOn = CloudSyncUtils::IsCloudSyncSwitchOn();
    const bool share = pending.contains("share_reset") && CloudSyncUtils::IsSharedAlbumCloudSyncSwitchOn();
    if ((cloud && cloudOn) || share) {
        TriggerForceRebuildSideEffects(g_forceTaskGeneration.load());
    }
    // Keep the ordinary timer only when it can start independently of this reset.
    return cloud || (share && !cloudOn);
}

void MediaLibraryMetaRecovery::TriggerForceRebuildSideEffects(uint64_t generation, bool publishChanges)
{
    std::thread([
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        accountId = ResolveRecoveryAccountId(),
#endif
        this, generation, publishChanges]() mutable {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const AccountScope account(accountId);
#endif
        const string status = (filesystem::path(GetRecoveryRdbDirectory()) / FORCE_STATUS_FILE).string();
        const string path = GetForcePostPath(status);
        for (size_t attempt = 0;; ++attempt) {
            if (attempt > 0) {
                this_thread::sleep_for(chrono::milliseconds(FORCE_RETRY_BACKOFF_MS[attempt - 1]));
            }
            lock_guard<mutex> lock(g_forcePostMutex);
            CHECK_AND_RETURN(g_forceTaskGeneration.load() == generation && !HasRecoveryStatus(status));
            if (IsRecovering() && attempt < FORCE_RETRY_BACKOFF_MS.size()) {
                continue;
            }
            CHECK_AND_RETURN(!IsRecovering());
            if (publishChanges) {
                Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("available", "");
            }
            bool retry = false;
            json post;
            if (ReadForcePost(path, post)) {
                MEDIA_INFO_LOG("[REBUILD] post_process begin task=%{public}s attempt=%{public}zu",
                    post["task_id"].get_ref<const string &>().c_str(), attempt);
                retry = ProcessForcePost(path, post);
            }
            if (publishChanges) {
                CHECK_AND_PRINT_LOG(NotifyRecoveredAlbums() == E_OK, "[REBUILD] full change notify failed");
                publishChanges = false;
            }
            if (!retry || attempt == FORCE_RETRY_BACKOFF_MS.size()) {
                return;
            }
        }
    }).detach();
}

void NotifyForceProgress(const json &progress)
{
    const int32_t rc = Notification::MediaLibraryNotifyNew::AddRebuildProgressItem(progress.dump());
    MEDIA_INFO_LOG("[REBUILD] progress=%{public}s notifyRc=%{public}d", progress.dump().c_str(), rc);
}

void NotifyRebuildPhase(const json &progress, bool changed)
{
    const auto state = static_cast<RebuildProgressState>(progress.at("state").get<int32_t>());
    if (changed) {
        const string reason = state == RebuildProgressState::CHECKING ? "rebuilding: checking" :
            state == RebuildProgressState::IMPORTING ? "rebuilding: importing" : "Database rebuilding";
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("unavailable", reason);
    }
    NotifyForceProgress(progress);
}

} // namespace OHOS::Media
