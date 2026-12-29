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

#include "medialibrary_meta_recovery.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>
#include <type_traits>
#include <unistd.h>
#include <variant>

#include "acl.h"
#ifdef HAS_BATTERY_MANAGER_PART
#endif
#include "application_context.h"
#include "rdb_helper.h"
#include <fstream>
#include "dfx_utils.h"
#include "directory_ex.h"
#include "fdsan_fd.h"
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
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_tracer.h"
#include "metadata_extractor.h"
#include "mimetype_utils.h"
#include "moving_photo_file_utils.h"
#include "photo_file_utils.h"
#include "post_event_utils.h"
#include "permission_utils.h"
#include "rdb_sql_utils.h"
#include "result_set_utils.h"
#include "scanner_utils.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_utils.h"
#ifdef HAS_THERMAL_MANAGER_PART
#endif
#include "media_string_utils.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include <sstream>

#include "file_const.h"
#include "file_scan_utils.h"
#endif


#include "meta_backup_serializer.h"
#include "rebuild_meta_restorer.h"
#include "rebuild_staging_calibrator.h"
#include "rebuild_status_store.h"

#include "rebuild_original_metadata.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

static json ReadRecoveryDirectoryIdentity(const filesystem::path &path)
{
    struct stat info {};
    CHECK_AND_RETURN_RET(lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode), json());
    return json::array({static_cast<uint64_t>(info.st_dev), static_cast<uint64_t>(info.st_ino),
        MediaFileUtils::Timespec2Millisecond(info.st_mtim)});
}

static bool IsExcludedRecoveryOriginal(const string &dataPath)
{
    string metaPath;
    struct stat info {};
    if (PhotoFileUtils::GetMetaPathFromOrignalPath(dataPath, metaPath) != E_OK ||
        lstat(metaPath.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
        return false;
    }
    std::ifstream input(metaPath);
    return input.is_open() && SkipRecoveryMeta(json::parse(input, nullptr, false));
}

static void PopulateMissingMovingPhoto(MediaType type, const string &path, const string &dataPath,
    const struct stat &info, Metadata &metadata)
{
    if (type != MEDIA_TYPE_IMAGE || !MediaFileUtils::CheckMovingPhotoImage(path)) {
        return;
    }
    RecoveryMovingPhotoMetadata moving;
    if (ReadRecoveryMovingPhotoMetadata(path, dataPath, info, moving)) {
        metadata.SetPhotoSubType(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
        metadata.SetFileDuration(moving.duration);
        metadata.SetFileSize(moving.size);
        metadata.SetLocalAssetSize(moving.localAssetSize);
        metadata.SetFileDateModified(moving.modified);
        if (moving.coverPosition) {
            metadata.SetCoverPosition(*moving.coverPosition);
        }
    }
}

static int32_t InsertRecoveredOriginal(MediaScannerDb &scannerDb, const string &dataPath, Metadata &metadata)
{
    metadata.SetFilePath(dataPath);
    string table;
    CHECK_AND_RETURN_RET(!scannerDb.InsertMetadata(metadata, table, MediaLibraryApi::API_10).empty() &&
        table == PhotoColumn::PHOTOS_TABLE && CountRecoveryPhotos(dataPath) == 1, E_HAS_DB_ERROR);
    RecoveryValues attachments;
    ReadRecoveryAttachments(dataPath, metadata.GetFileDateModified(), 0, attachments);
    if (!attachments.empty()) {
        CHECK_AND_RETURN_RET(UpdateExistingRecoveryPhoto(dataPath, attachments) == E_OK, E_HAS_DB_ERROR);
    }
    return E_OK;
}

struct RecoveryOriginalCounters {
    int32_t &inserted;
    int32_t &skipped;
    ForceUnitStats *counts {nullptr};
};

static void CountSkippedRecoveryOriginal(RecoveryOriginalCounters &counters)
{
    if (counters.counts != nullptr) {
        ++counters.counts->skipped;
        ++counters.skipped;
    }
}

static int32_t PrepareMissingOriginalMetadata(const string &path, struct stat &info,
    unique_ptr<Metadata> &metadata, bool &skipped)
{
    skipped = false;
    if (lstat(path.c_str(), &info) != 0) {
        const int error = errno;
        if (!IsRecoveryFileMissing(error)) {
            MEDIA_ERR_LOG("Rebuild cannot stat original, errno=%{public}d, path=%{private}s", error, path.c_str());
            return E_HAS_FS_ERROR;
        }
        skipped = true;
        return E_OK;
    }
    if (!S_ISREG(info.st_mode) || info.st_size <= 0 ||
        MediaFileUtils::CheckFileDisplayName(ScannerUtils::GetFileNameFromUri(path)) != E_OK ||
        ReadRecoveryFileMetadata(path, info, metadata) != E_OK) {
        MEDIA_WARN_LOG("Rebuild original could not be read, path=%{private}s", path.c_str());
        skipped = true;
        return E_OK;
    }
    return E_OK;
}

static int32_t RestoreMissingOriginal(MediaScannerDb &scannerDb, const string &path, const string &dataPath,
    RecoveryOriginalCounters &counters)
{
    if (counters.counts != nullptr) {
        ++counters.counts->scanned;
        CountForceCheckedFile();
    }
    const string extension = ScannerUtils::GetFileExtension(path);
    const auto type = MimeTypeUtils::GetMediaTypeFromMimeType(MimeTypeUtils::GetMimeTypeFromExtension(extension));
    if (type != MEDIA_TYPE_IMAGE && type != MEDIA_TYPE_VIDEO) {
        CountSkippedRecoveryOriginal(counters);
        return E_OK;
    }
    if (counters.counts == nullptr) {
        CountForceCheckedFile();
    }
    const int32_t existing = CountRecoveryPhotos(dataPath);
    CHECK_AND_RETURN_RET(existing >= 0, E_HAS_DB_ERROR);
    if (existing == 1 || IsExcludedRecoveryOriginal(dataPath) ||
        (type == MEDIA_TYPE_VIDEO && MediaFileUtils::CheckMovingPhotoVideoExtension(extension) &&
         IsRecoveryMovingVideo(path, dataPath, g_forceContext != nullptr))) {
        CountSkippedRecoveryOriginal(counters);
        return E_OK;
    }
    struct stat info {};
    auto metadata = make_unique<Metadata>();
    bool skipped = false;
    const int32_t prepRc = PrepareMissingOriginalMetadata(path, info, metadata, skipped);
    CHECK_AND_RETURN_RET(prepRc == E_OK, prepRc);
    if (skipped) {
        ++counters.skipped;
        if (counters.counts != nullptr) {
            ++counters.counts->skipped;
        }
        return E_OK;
    }
    PopulateMissingMovingPhoto(type, path, dataPath, info, *metadata);
    const int32_t rc = InsertRecoveredOriginal(scannerDb, dataPath, *metadata);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    ++counters.inserted;
    if (counters.counts != nullptr) {
        ++counters.counts->inserted;
    }
    return E_OK;
}

static int32_t ScanRecoveryOriginalBucket(MediaScannerDb &scannerDb, const filesystem::path &bucket,
    const filesystem::path &cloudBucket, RecoveryOriginalCounters &counters)
{
    std::error_code error;
    if (counters.counts != nullptr) {
        vector<filesystem::path> files;
        for (filesystem::directory_iterator file(bucket, error), end; !error && file != end; file.increment(error)) {
            std::error_code statusError;
            if (filesystem::is_regular_file(file->symlink_status(statusError))) {
                files.push_back(file->path());
            }
        }
        CHECK_AND_RETURN_RET(!error, E_HAS_FS_ERROR);
        std::sort(files.begin(), files.end());
        for (const auto &file : files) {
            const int32_t rc = RestoreMissingOriginal(scannerDb, file.string(),
                (cloudBucket / file.filename()).string(), counters);
            if (rc != E_OK) {
                ++counters.counts->failed;
                return rc;
            }
        }
        return E_OK;
    }
    for (filesystem::directory_iterator file(bucket, error), end; !error && file != end; file.increment(error)) {
        std::error_code statusError;
        if (!filesystem::is_regular_file(file->symlink_status(statusError))) {
            continue;
        }
        const auto rc = RestoreMissingOriginal(scannerDb, file->path().string(),
            (cloudBucket / file->path().filename()).string(), counters);
        CHECK_AND_RETURN_RET(rc == E_OK, rc);
    }
    return error ? E_HAS_FS_ERROR : E_OK;
}

static int32_t RestoreForceLocalBucket(MediaScannerDb &scannerDb, const filesystem::path &bucketPath,
    const filesystem::path &cloudBucket, int32_t &inserted, int32_t &skipped)
{
    auto &context = *g_forceContext;
    const string unit = cloudBucket.filename().string();
    if (context.progress->at("local_buckets").contains(unit)) { return E_OK; }
    ForceUnitStats counts;
    bool replay = false;
    const int32_t begin = BeginForceUnit("local", unit, counts, replay);
    CHECK_AND_RETURN_RET(begin == E_OK, begin);
    if (replay) { return PublishForceLedger(); }
    ForceUnitGuard guard {true};
    const int64_t beforeChecked = context.checkedCount;
    const auto identity = ReadRecoveryDirectoryIdentity(bucketPath);
    RecoveryOriginalCounters counters {inserted, skipped, &counts};
    int32_t rc = identity.is_null() ? E_HAS_FS_ERROR :
        ScanRecoveryOriginalBucket(scannerDb, bucketPath, cloudBucket, counters);
    if (rc == E_OK && ReadRecoveryDirectoryIdentity(bucketPath) != identity) { rc = E_HAS_FS_ERROR; }
    if (rc != E_OK) {
        context.checkedCount = beforeChecked;
        return rc;
    }
    rc = FinishForceUnit("local", unit, counts, guard);
    if (rc != E_OK && guard.active) { context.checkedCount = beforeChecked; }
    return rc;
}

static int32_t RestoreLocalOriginals(const string &cloudPhotoRoot, int32_t &inserted, int32_t &skipped,
    const std::function<void(int32_t)> &onBucketInserted)
{
    const string root = MediaPathUtils::ConvertCloudPathToLocalPath(cloudPhotoRoot);
    CHECK_AND_RETURN_RET(!root.empty() && root != cloudPhotoRoot, E_INVALID_PATH);
    MediaScannerDb scannerDb;
    std::vector<std::pair<int32_t, filesystem::path>> sortedBuckets;
    std::error_code error;
    for (filesystem::directory_iterator bucket(root, error), end; !error && bucket != end; bucket.increment(error)) {
        const string name = bucket->path().filename().string();
        std::error_code statusError;
        if (!IsNormalPhotoBucket(name) || !filesystem::is_directory(bucket->symlink_status(statusError))) {
            continue;
        }
        sortedBuckets.emplace_back(atoi(name.c_str()), bucket->path());
    }
    if (error == std::errc::no_such_file_or_directory && g_forceContext == nullptr) {
        return E_OK;
    }
    CHECK_AND_RETURN_RET(!error, E_HAS_FS_ERROR);
    std::sort(sortedBuckets.begin(), sortedBuckets.end(),
        [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &[bucketNum, bucketPath] : sortedBuckets) {
        const auto cloudBucketPath = filesystem::path(cloudPhotoRoot).append(to_string(bucketNum));
        if (g_forceContext != nullptr) {
            const int32_t rc = RestoreForceLocalBucket(scannerDb, bucketPath,
                cloudBucketPath, inserted, skipped);
            CHECK_AND_RETURN_RET(rc == E_OK, rc);
            continue;
        }
        const auto identity = ReadRecoveryDirectoryIdentity(bucketPath);
        CHECK_AND_RETURN_RET(!identity.is_null(), E_HAS_FS_ERROR);
        const int32_t beforeInserted = inserted;
        RecoveryOriginalCounters counters {inserted, skipped};
        const int32_t rc = ScanRecoveryOriginalBucket(scannerDb, bucketPath, cloudBucketPath, counters);
        CHECK_AND_RETURN_RET(rc == E_OK, rc);
        CHECK_AND_RETURN_RET(ReadRecoveryDirectoryIdentity(bucketPath) == identity, E_HAS_FS_ERROR);
        onBucketInserted(inserted - beforeInserted);
    }
    return E_OK;
}

int32_t ScanOutOfLakeOriginals(const string &cloudFilesDir, const string &taskId,
    const function<void(int32_t)> &onScanInserted)
{
    const int64_t phaseStart = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("[REBUILD] phase_begin task=%{public}s phase=%{public}s",
        taskId.c_str(), PHASE_SCAN_OUT_OF_LAKE);
    int32_t inserted = 0;
    int32_t skipped = 0;
    MEDIA_INFO_LOG("Rebuild scan out-of-lake originals start");
    const int32_t scanResult = RestoreLocalOriginals(cloudFilesDir + "Photo", inserted, skipped, onScanInserted);
    MEDIA_INFO_LOG("Rebuild local originals end, rc=%{public}d inserted=%{public}d skipped=%{public}d",
        scanResult, inserted, skipped);
    MEDIA_INFO_LOG("[REBUILD] phase_end task=%{public}s phase=%{public}s rc=%{public}d costMs=%{public}lld",
        taskId.c_str(), PHASE_SCAN_OUT_OF_LAKE, scanResult,
        static_cast<long long>(MediaFileUtils::UTCTimeMilliSeconds() - phaseStart));
    return scanResult;
}

} // namespace OHOS::Media
