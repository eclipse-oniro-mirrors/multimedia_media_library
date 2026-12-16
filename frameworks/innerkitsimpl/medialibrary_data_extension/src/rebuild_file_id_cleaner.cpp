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

#include <cerrno>
#include <limits>
#include <string>
#include <vector>
#include <string_view>
#include <unistd.h>

#include "media_path_utils.h"
#include "preferences_helper.h"
#include "media_log.h"
#include "medialibrary_errno.h"

#include "rebuild_file_id_cleaner.h"

namespace OHOS::Media {

using namespace std;

static int32_t DiscardOldDeletionQueues(int32_t &clearedQueues)
{
    const string deletedFileEvents = MediaPathUtils::AdaptPreferencesPathForAllDevice(
        "/data/storage/el2/base/preferences/deleted_file_events.xml", true);
    const string cloneEvents = "/data/storage/el2/base/preferences/clone_pending_events.xml";
    const string thumbEvents = MediaPathUtils::AdaptPreferencesPathForAllDevice(
        "/data/storage/el2/base/preferences/file_manager_thumb_task_sp.xml", false);
    const string chargingThumbEvents = MediaPathUtils::AdaptPreferencesPathForAllDevice(
        "/data/storage/el2/base/preferences/file_manager_thumb_charging_task_sp.xml", false);
    clearedQueues = 0;
    for (const auto &path : {deletedFileEvents, cloneEvents, thumbEvents, chargingThumbEvents}) {
        if (access(path.c_str(), F_OK) != 0) {
            const int error = errno;
            if (error == ENOENT) { continue; }
            MEDIA_ERR_LOG("[REBUILD] queue access failed, errno=%{public}d path=%{private}s", error, path.c_str());
            return E_HAS_FS_ERROR;
        }
        int32_t rc = E_OK;
        auto prefs = NativePreferences::PreferencesHelper::GetPreferences(path, rc);
        CHECK_AND_RETURN_RET_LOG(prefs != nullptr && rc == E_OK, E_HAS_FS_ERROR,
            "[REBUILD] queue open failed, rc=%{public}d path=%{private}s", rc, path.c_str());
        CHECK_AND_RETURN_RET_LOG(prefs->Clear() == E_OK && prefs->FlushSync() == E_OK && prefs->GetAll().empty(),
            E_HAS_FS_ERROR, "[REBUILD] queue clear or flush failed, path=%{private}s", path.c_str());
        ++clearedQueues;
        MEDIA_INFO_LOG("[REBUILD] old file-id queue cleared, path=%{private}s", path.c_str());
    }
    return E_OK;
}

static int32_t ResetRebuildCursorFile(int64_t maxFileId, const char *file,
    const std::vector<const char *> &keys, int32_t &resetFiles)
{
    const string path = MediaPathUtils::AdaptPreferencesPathForAllDevice(
        string("/data/storage/el2/base/preferences/") + file, true);
    if (access(path.c_str(), F_OK) != 0) {
        const int error = errno;
        if (error == ENOENT) { return E_OK; }
        MEDIA_ERR_LOG("[REBUILD] cursor access failed, file=%{public}s errno=%{public}d", file, error);
        return E_HAS_FS_ERROR;
    }
    int32_t rc = E_OK;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(path, rc);
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr && rc == E_OK, E_HAS_FS_ERROR,
        "[REBUILD] cursor open failed, file=%{public}s rc=%{public}d", file, rc);
    const auto saved = prefs->GetAll();
    for (const auto *key : keys) {
        if (saved.find(key) == saved.end()) { continue; }
        constexpr int64_t missing = std::numeric_limits<int64_t>::min();
        const bool isLong = prefs->GetLong(key, missing) != missing;
        rc = isLong ? prefs->PutLong(key, 0) : prefs->PutInt(key, 0);
        CHECK_AND_RETURN_RET_LOG(rc == E_OK, E_HAS_FS_ERROR,
            "[REBUILD] cursor reset failed, file=%{public}s key=%{public}s rc=%{public}d", file, key, rc);
    }
    if (string_view(file) == "height_width_correct.xml") {
        CHECK_AND_RETURN_RET_LOG(prefs->PutString("check_fail_ids", "") == E_OK, E_HAS_FS_ERROR,
            "[REBUILD] cannot clear height-width failed ids");
    }
    if (string_view(file) == "date_added_date_upgrade.xml") {
        CHECK_AND_RETURN_RET_LOG(maxFileId >= 0 && maxFileId <= std::numeric_limits<int32_t>::max(), E_HAS_DB_ERROR,
            "[REBUILD] invalid imported file-id maximum=%{public}lld", static_cast<long long>(maxFileId));
        CHECK_AND_RETURN_RET_LOG(prefs->PutInt("max_file_id", static_cast<int32_t>(maxFileId)) == E_OK &&
            prefs->PutInt("is_task_finished", maxFileId == 0 ? 1 : 0) == E_OK, E_HAS_FS_ERROR,
            "[REBUILD] cannot reset date-added task bounds");
    }
    if (string_view(file) == "task_progress.xml" && (saved.count("update_editdata_size_count") != 0 ||
        saved.count("no_update_editdata_size") != 0)) {
        CHECK_AND_RETURN_RET_LOG(prefs->PutInt("no_update_editdata_size", 0) == E_OK, E_HAS_FS_ERROR,
            "[REBUILD] cannot reset editdata task flag");
    }
    CHECK_AND_RETURN_RET_LOG(prefs->FlushSync() == E_OK, E_HAS_FS_ERROR,
        "[REBUILD] cursor flush failed, file=%{public}s", file);
    ++resetFiles;
    MEDIA_INFO_LOG("[REBUILD] old file-id cursor reset, file=%{public}s", file);
    return E_OK;
}

static int32_t ResetLegacyFileIdTaskProgress(int64_t maxFileId, int32_t &resetFiles)
{
    resetFiles = 0;
    struct PrefsResetSpec {
        const char *file;
        std::vector<const char *> keys;
    };
    static const std::vector<PrefsResetSpec> specs = {
        {"task_progress.xml", {"origin_shooting_mode_assets_number", "origin_attachment_size_assets_number",
            "origin_slow_motion_number", "xt_style_template_by_db_name_progress",
            "xt_style_template_by_file_exif_progress", "music_master_mode_progress", "repair_last_file_id",
            "lake_size_repair_cursor", "permission_added_file_id", "recognize_ce_photos_file_id_progress",
            "no_origin_photo_number", "update_editdata_size_count", "fm_local_delete_cursor",
            "fm_file_delete_cursor", "fm_burst_convert_cursor", "fm_local_cloud_cursor",
            "fm_cloud_only_cursor", "fm_album_migrate_cursor"}},
        {"repair_date_time.xml", {"CURRENT_FILE_ID"}},
        {"height_width_correct.xml", {"current_check_id"}},
        {"date_added_date_upgrade.xml", {"task_progress"}},
        {"file_video_mode_events.xml", {"startFileId"}},
        {"live_photo_4d_status_events.xml", {"startFileId"}},
        {"lcd_aging.xml", {"lcd_size_cursor_key"}},
        {"repair_future_date_task.xml", {"last_repair_file_id"}},
        {"background_cloud_file_config.xml", {"last_processed_file_id", "last_mimetype_repair",
            "last_location_repair"}},
        {"cloud_dentry_config.xml", {"last_processed_file_id"}},
        {"clean_all_dirty_files_events.xml", {"startFileId"}},
        {"file_manager_temp_file_aging_events.xml", {"startFileId"}},
    };
    for (const auto &spec : specs) {
        const int32_t rc = ResetRebuildCursorFile(maxFileId, spec.file, spec.keys, resetFiles);
        CHECK_AND_RETURN_RET(rc == E_OK, rc);
    }
    return E_OK;
}

int32_t ResetRecoveryFileIdState(int64_t maxFileId, const char *phase)
{
    CHECK_AND_RETURN_RET(maxFileId >= 0 && maxFileId <= std::numeric_limits<int32_t>::max(), E_HAS_DB_ERROR);
    int32_t clearedQueues = 0;
    int32_t resetFiles = 0;
    int32_t rc = DiscardOldDeletionQueues(clearedQueues);
    if (rc == E_OK) {
        rc = ResetLegacyFileIdTaskProgress(maxFileId, resetFiles);
    }
    MEDIA_INFO_LOG("[REBUILD] file-id state phase=%{public}s queues=%{public}d "
        "cursorFiles=%{public}d maxFileId=%{public}lld rc=%{public}d", phase, clearedQueues,
        resetFiles, static_cast<long long>(maxFileId), rc);
    return rc;
}
} // namespace OHOS::Media
