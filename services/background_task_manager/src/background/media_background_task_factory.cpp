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
#define MLOG_TAG "Media_Background"

#include "media_background_task_factory.h"
#include "media_clear_invalid_user_comment_task.h"
#include "media_clone_pending_task.h"
#ifdef MEDIALIBRARY_CLOUD_SYNC_SERVICE_SUPPORT
#include "media_cloud_sync_backgroud_task.h"
#endif
#include "media_file_manager_temp_file_aging_task.h"
#include "media_video_mode_task.h"
#include "media_deleted_file_task.h"
#include "media_thumbnail_acl_task.h"
#include "media_live_photo_4d_status_task.h"
#include "media_live_photo_4d_cleanup_task.h"
#include "media_music_master_mode_task.h"
#include "media_xt_style_template_task.h"
#ifdef MEDIALIBRARY_SECURE_ALBUM_ENABLE
#include "media_critical_label_task.h"
#endif
#include "medialibrary_subscriber.h"
#include "media_log.h"
#include "media_update_local_asset_size_task.h"
#include "media_update_moving_photo_duration_task.h"
#include "media_clean_all_dirty_files_task.h"
#include "media_burst_key_duplicate_task.h"
#include "media_lcd_size_task.h"
#include "media_share_dirty_data_task.h"
#include "media_map_code_upgrade_task.h"
#include "media_camera_cache_clean_task.h"
#include "media_fix_lcd_file_size_task.h"
#include "dirty_file_report_task.h"
#include "media_file_manager_offline_cleanup_task.h"
#include "media_migrate_live_photo_4d_pair_task.h"
#include "media_moving_photo_dirty_data_correct_task.h"
#include "media_reverse_clone_marker_aging_task.h"
#include "media_fix_duplicate_unique_id_task.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include "media_lake_size_repair_task.h"
#endif

namespace OHOS::Media::Background {
MediaBackgroundTaskFactory::MediaBackgroundTaskFactory()
{
    this->tasks_ = {
        #ifdef MEDIALIBRARY_CLOUD_SYNC_SERVICE_SUPPORT
        std::make_shared<MediaCloudSyncBackgroundTask>(),
        #endif
        std::make_shared<MediaFileManagerTempFileAgingTask>(),
        std::make_shared<MediaVideoModeTask>(),
        std::make_shared<MediaMusicMasterModeTask>(),
        std::make_shared<MediaXtStyleTemplateTask>(),
        std::make_shared<MediaClearInvalidUserCommentTask>(),
        std::make_shared<MediaDeletedFileTask>(),
        std::make_shared<MediaThumbnailAclTask>(),
        std::make_shared<MediaLcdSizeTask>(),
        #ifdef MEDIALIBRARY_SECURE_ALBUM_ENABLE
        std::make_shared<MediaCriticalLabelTask>(),
        #endif
        std::make_shared<MediaLivePhoto4dStatusTask>(),
        std::make_shared<MediaLivePhoto4dCleanupTask>(),
        std::make_shared<MediaUpdateMovingPhotoDurationTask>(),
        std::make_shared<MediaBurstKeyDuplicateTask>(),
        std::make_shared<MediaUpdateLocalAssetSizeTask>(),
        std::make_shared<MediaClonePendingTask>(),
        std::make_shared<MediaShareDirtyDataTask>(),
        std::make_shared<MediaCameraCacheCleanTask>(),
        std::make_shared<MediaMapCodeUpgradeTask>(),
        std::make_shared<MediaReverseCloneMarkerAgingTask>(),
        std::make_shared<MediaFixLcdFileSizeTask>(),
        std::make_shared<DirtyFileReportTask>(),
        std::make_shared<MediaFileManagerOfflineCleanupTask>(),
        std::make_shared<MediaMigrateLivePhoto4dPairTask>(),
        std::make_shared<MediaFixDuplicateUniqueIdTask>(),
        std::make_shared<MediaMovingPhotoDirtyDataCorrectTask>(),
#ifdef MEDIALIBRARY_LAKE_SUPPORT
        std::make_shared<MediaLakeSizeRepairTask>(),
#endif
    };
}

// Check if the task can be executed.
bool MediaBackgroundTaskFactory::Accept()
{
    return MedialibrarySubscriber::IsCurrentStatusOn();
}

void MediaBackgroundTaskFactory::Execute()
{
    // Only one task can be executed at the same time.
    std::unique_lock<std::mutex> taskLock(mutex_, std::defer_lock);
    CHECK_AND_RETURN_WARN_LOG(taskLock.try_lock(), "task is running");
    // Execute all tasks.
    for (auto &task : this->tasks_) {
        CHECK_AND_CONTINUE_ERR_LOG(task != nullptr, "task is null");
        CHECK_AND_CONTINUE_INFO_LOG(task->Accept(), "check accept failed");
        task->Execute();
    }
    return;
}
}  // namespace OHOS::Media::Background