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

static void ScheduleRestoredThumbnails()
{
    auto service = ThumbnailService::GetInstance();
    CHECK_AND_PRINT_LOG(service != nullptr && service->RestoreThumbnailDualFrame() == E_OK,
        "[REBUILD] cannot schedule restored thumbnails");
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
static void ScheduleLakeCheckAfterRebuild()
{
    constexpr int64_t CHECK_PERIOD_SECONDS = 72 * 60 * 60;
    const int64_t dueTime = MediaFileUtils::UTCTimeSeconds() - CHECK_PERIOD_SECONDS - 1;
    CHECK_AND_RETURN(dueTime > 0);
    const string key = FileScanUtils::IsDefaultAccount() ?
        "persist.multimedia.medialibrary.in.lake.check_time" :
        "persist.multimedia.medialibrary.in.lake.check_privacy_time";
    if (!system::SetParameter(key, to_string(dueTime))) {
        MEDIA_WARN_LOG("[REBUILD] cannot roll back lake check timestamp");
        return;
    }
    auto lakeCheck = MediaInLakeCheckManager::GetInstance();
    if (lakeCheck != nullptr) {
        lakeCheck->Start();
    }
}
#endif

static void RequestRebuildSearchDonation(uint64_t generation)
{
    const bool useOldPath =
        system::GetBoolParameter("persist.multimedia.media_analysis_service.search_oldpath_enable", true);
    CHECK_AND_RETURN_INFO_LOG(!useOldPath, "[REBUILD] skip new search donation on old path");
    auto store = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_LOG(store != nullptr, "[REBUILD] search donation owner unavailable");
    CHECK_AND_RETURN_INFO_LOG(g_forceTaskGeneration.load() == generation &&
        !MediaLibraryMetaRecovery::GetInstance().IsRecovering(), "[REBUILD] skip stale search donation");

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
        return;
    }
    MEDIA_INFO_LOG("[REBUILD] search donation requested costMs=%{public}lld", static_cast<long long>(costMs));
}

static void StartCloudSyncAfterRebuild(const MediaLibraryMetaRecovery &recovery, uint64_t generation)
{
    auto &manager = FileManagement::CloudSync::CloudSyncManager::GetInstance();
    const int32_t resetRc = manager.ResetCursor();
    if (resetRc != E_OK) {
        MEDIA_WARN_LOG("[REBUILD] cloud reset cursor failed, rc=%{public}d", resetRc);
    }
    if (g_forceTaskGeneration.load() != generation || recovery.IsRecovering()) {
        MEDIA_INFO_LOG("[REBUILD] post_process aborted generation=%{public}llu",
            static_cast<unsigned long long>(generation));
        return;
    }
    const int32_t startRc = manager.StartSync(CONST_BUNDLE_NAME);
    if (startRc != E_OK) {
        MEDIA_WARN_LOG("[REBUILD] cloud start failed, rc=%{public}d", startRc);
    }
    MEDIA_INFO_LOG("[REBUILD] post_process done generation=%{public}llu cloudSync=1 "
        "resetRc=%{public}d startRc=%{public}d",
        static_cast<unsigned long long>(generation), resetRc, startRc);
}

void MediaLibraryMetaRecovery::TriggerForceRebuildSideEffects(uint64_t generation)
{
    std::thread([
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        accountId = AccountScope::Get(),
#endif
        this, generation]() {
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const AccountScope account(accountId);
#endif
        if (g_forceTaskGeneration.load() != generation || IsRecovering()) {
            MEDIA_INFO_LOG("[REBUILD] skip stale side effects generation=%{public}llu",
                static_cast<unsigned long long>(generation));
            return;
        }
        MEDIA_INFO_LOG("[REBUILD] post_process begin generation=%{public}llu",
            static_cast<unsigned long long>(generation));
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("available", "");
        CHECK_AND_PRINT_LOG(RefreshThumbnail(false) == E_OK, "[REBUILD] thumbnail refresh failed");
        CHECK_AND_RETURN(g_forceTaskGeneration.load() == generation && !IsRecovering());
        ScheduleRestoredThumbnails();
        CHECK_AND_RETURN(g_forceTaskGeneration.load() == generation && !IsRecovering());
        CHECK_AND_PRINT_LOG(NotifyRecoveredAlbums() == E_OK, "[REBUILD] full change notify failed");
#ifdef MEDIALIBRARY_LAKE_SUPPORT
        ScheduleLakeCheckAfterRebuild();
#endif
        RequestRebuildSearchDonation(generation);
        CHECK_AND_RETURN(g_forceTaskGeneration.load() == generation && !IsRecovering());
        CloudShareSyncFoundationService sharedSync;
        sharedSync.ResetCursor();
        CHECK_AND_RETURN(g_forceTaskGeneration.load() == generation && !IsRecovering());
        sharedSync.TryToStartSync();
        if (g_forceTaskGeneration.load() != generation || IsRecovering() || !CloudSyncUtils::IsCloudSyncSwitchOn()) {
            MEDIA_INFO_LOG("[REBUILD] post_process done generation=%{public}llu cloudSync=0",
                static_cast<unsigned long long>(generation));
            return;
        }
        StartCloudSyncAfterRebuild(*this, generation);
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
