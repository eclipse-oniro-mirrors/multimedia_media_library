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
#include "rebuild_session.h"
#include "rebuild_staging_calibrator.h"
#include "rebuild_status_store.h"

#include "rebuild_original_metadata.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

int32_t CountRecoveryPhotos(const string &dataPath)
{
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_FILE_PATH, dataPath);
    auto rows = MediaLibraryRdbStore::Query(predicates, { MediaColumn::MEDIA_ID });
    CHECK_AND_RETURN_RET(rows != nullptr, E_HAS_DB_ERROR);
    int32_t count = 0;
    const int32_t result = rows->GetRowCount(count);
    rows->Close();
    return result == NativeRdb::E_OK && count <= 1 ? count : E_HAS_DB_ERROR;
}

int32_t ReadRecoveryFileMetadata(const string &path, const struct stat &info, unique_ptr<Metadata> &metadata)
{
    const string extension = ScannerUtils::GetFileExtension(path);
    const string mime = MimeTypeUtils::GetMimeTypeFromExtension(extension);
    const MediaType type = MimeTypeUtils::GetMediaTypeFromMimeType(mime);
    CHECK_AND_RETURN_RET(type == MEDIA_TYPE_IMAGE || type == MEDIA_TYPE_VIDEO, E_INVALID_VALUES);
    const string name = ScannerUtils::GetFileNameFromUri(path);
    const int64_t modified = MediaFileUtils::Timespec2Millisecond(info.st_mtim);
    metadata->SetFilePath(path);
    metadata->SetFileName(name);
    metadata->SetFileTitle(ScannerUtils::GetFileTitle(name));
    metadata->SetFileExtension(extension);
    metadata->SetFileMimeType(mime);
    metadata->SetFileMediaType(static_cast<int32_t>(type));
    metadata->SetFileSize(static_cast<int64_t>(info.st_size));
    metadata->SetLocalAssetSize(static_cast<int64_t>(info.st_size));
    metadata->SetFileDateModified(modified);
    if (metadata->GetDateTaken() <= 0) {
        metadata->SetDateTaken(modified);
    }
    const int32_t rc = type == MEDIA_TYPE_IMAGE ? MetadataExtractor::ExtractImageMetadata(metadata) :
        MetadataExtractor::ExtractAVMetadata(metadata);
    if (g_forceContext != nullptr && rc == E_SYSCALL) {
        return E_HAS_FS_ERROR;
    }
    CHECK_AND_RETURN_RET(rc == E_OK && metadata->GetFileWidth() > 0 && metadata->GetFileHeight() > 0,
        E_INVALID_VALUES);
    return E_OK;
}

static int32_t ReadRecoveryExifRotate(const string &path, MediaType type, int32_t &exifRotate)
{
    return type == MEDIA_TYPE_IMAGE ? MediaImageFrameWorkUtils::GetExifRotate(path, exifRotate) :
        MediaPlayerFrameWorkUtils::GetExifRotate(path, exifRotate);
}

bool RecoveryFileUnchanged(const string &path, const struct stat &original)
{
    struct stat current {};
    return lstat(path.c_str(), &current) == 0 && current.st_dev == original.st_dev &&
        current.st_ino == original.st_ino && current.st_size == original.st_size &&
        current.st_mtim.tv_sec == original.st_mtim.tv_sec && current.st_mtim.tv_nsec == original.st_mtim.tv_nsec &&
        current.st_ctim.tv_sec == original.st_ctim.tv_sec && current.st_ctim.tv_nsec == original.st_ctim.tv_nsec;
}

static bool ValidateRecoveryExtraData(const string &extraPath, const struct stat &extraInfo)
{
    constexpr off_t legacySize = LIVE_TAG_LEN + PLAY_INFO_LEN;
    CHECK_AND_RETURN_RET(extraInfo.st_size == legacySize || extraInfo.st_size >= MIN_STANDARD_SIZE, false);
    FdsanFd fd(open(extraPath.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    CHECK_AND_RETURN_RET(fd.Get() >= 0, false);
    struct stat opened {};
    CHECK_AND_RETURN_RET(fstat(fd.Get(), &opened) == 0 && opened.st_dev == extraInfo.st_dev &&
        opened.st_ino == extraInfo.st_ino && opened.st_size == extraInfo.st_size, false);
    // CheckExtraData reads only the trailer, even when CinemagraphInfo precedes it.
    const off_t trailerSize = opened.st_size == legacySize ? legacySize : MIN_STANDARD_SIZE;
    const off_t start = opened.st_size - trailerSize;
    string extraData(static_cast<size_t>(trailerSize), '\0');
    size_t offset = 0;
    while (offset < extraData.size()) {
        const ssize_t n = pread(fd.Get(), extraData.data() + offset, extraData.size() - offset,
            start + static_cast<off_t>(offset));
        if (n < 0 && errno == EINTR) {
            continue;
        }
        CHECK_AND_RETURN_RET(n > 0, false);
        offset += static_cast<size_t>(n);
    }
    return MovingPhotoFileUtils::CheckExtraData(extraData) == E_OK;
}

bool ReadRecoveryMovingPhotoMetadata(const string &imagePath, const string &dataPath,
    const struct stat &imageInfo, RecoveryMovingPhotoMetadata &moving)
{
    const string extraPath = MediaPathUtils::ConvertCloudPathToLocalPath(
        MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(dataPath));
    const string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(imagePath);
    struct stat extraInfo {};
    struct stat videoInfo {};
    CHECK_AND_RETURN_RET(S_ISREG(imageInfo.st_mode) && imageInfo.st_size > 0 &&
        lstat(extraPath.c_str(), &extraInfo) == 0 && S_ISREG(extraInfo.st_mode) && extraInfo.st_size > 0 &&
        lstat(videoPath.c_str(), &videoInfo) == 0 && S_ISREG(videoInfo.st_mode) && videoInfo.st_size > 0, false);

    CHECK_AND_RETURN_RET(ValidateRecoveryExtraData(extraPath, extraInfo), false);
    const int32_t duration = MovingPhotoFileUtils::GetMovingPhotoVideoDuration(videoPath);
    CHECK_AND_RETURN_RET(MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(duration), false);
    const int64_t imageSize = imageInfo.st_size;
    const int64_t videoSize = videoInfo.st_size;
    const int64_t extraSize = extraInfo.st_size;
    constexpr int64_t maxSize = std::numeric_limits<int64_t>::max();
    CHECK_AND_RETURN_RET(videoSize <= maxSize - imageSize && extraSize <= maxSize - imageSize - videoSize, false);

    std::optional<int64_t> coverPosition;
    constexpr int64_t microsecondsPerMillisecond = 1000;
    int64_t position = 0;
    if (MovingPhotoFileUtils::GetCoverPositionFromExtraData(videoPath, extraPath, position) == E_OK &&
        position >= 0 && position <= static_cast<int64_t>(duration) * microsecondsPerMillisecond) {
        coverPosition = position;
    }

    CHECK_AND_RETURN_RET_LOG(RecoveryFileUnchanged(imagePath, imageInfo) &&
        RecoveryFileUnchanged(videoPath, videoInfo) && RecoveryFileUnchanged(extraPath, extraInfo), false,
        "Rebuild moving photo changed while being read, path=%{private}s", imagePath.c_str());
    const int64_t size = imageSize + videoSize + extraSize;
    moving = { size, size, std::max(MediaFileUtils::Timespec2Millisecond(imageInfo.st_mtim),
        MediaFileUtils::Timespec2Millisecond(videoInfo.st_mtim)), duration, coverPosition };
    return true;
}

static bool ReadableRecoveryEditFile(const string &cloudPath)
{
    const auto path = MediaPathUtils::ConvertCloudPathToLocalPath(cloudPath);
    struct stat info {};
    CHECK_AND_RETURN_RET(!path.empty() && lstat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
        info.st_size > 0, false);
    FdsanFd fd(open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat opened {};
    return fd.Get() >= 0 && fstat(fd.Get(), &opened) == 0 && opened.st_dev == info.st_dev &&
        opened.st_ino == info.st_ino && opened.st_size == info.st_size;
}

void ReadRecoveryAttachments(const string &dataPath, int64_t sourceModifiedMs, int64_t editTime,
    RecoveryValues &fields)
{
    const bool hasSource = ReadableRecoveryEditFile(MediaEditUtils::GetEditDataSourcePath(dataPath));
    const bool hasEditData = hasSource && ReadableRecoveryEditFile(MediaEditUtils::GetEditDataPath(dataPath));
    const bool hasCameraEdit = !hasEditData && hasSource &&
        ReadableRecoveryEditFile(MediaEditUtils::GetEditDataCameraPath(dataPath));
    if (hasEditData || hasCameraEdit) {
        fields.emplace_back(PhotoColumn::PHOTO_EDIT_DATA_EXIST, int32_t{1});
        if (hasEditData && editTime <= 0) {
            // Match the dirty-file repair fallback for a gallery edit; camera-only edits keep edit_time=0.
            fields.emplace_back(PhotoColumn::PHOTO_EDIT_TIME, MediaFileUtils::UTCTimeSeconds());
        }
    }
    for (const auto &entry : {make_pair(ThumbnailType::THUMB, PhotoColumn::PHOTO_THUMB_SIZE),
        make_pair(ThumbnailType::LCD, PhotoColumn::PHOTO_LCD_SIZE)}) {
        const auto path = ThumbnailFileUtils::GetLocalThumbnailFilePath(dataPath, entry.first);
        struct stat info {};
        if (path.empty() || lstat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
            MediaFileUtils::Timespec2Millisecond(info.st_mtim) < sourceModifiedMs) {
            continue;
        }
        string size;
        if (ThumbnailUtils::CalcLcdSize(path, size)) {
            fields.emplace_back(entry.second, std::move(size));
        }
    }
}

static string RecoveryStampPart(const string &path)
{
    struct stat info {};
    if (lstat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
        return {};
    }
    return to_string(info.st_dev) + "/" + to_string(info.st_ino) + "/" + to_string(info.st_size) + "/" +
        to_string(info.st_mtim.tv_sec) + "/" + to_string(info.st_mtim.tv_nsec) + "/" +
        to_string(info.st_ctim.tv_sec) + "/" + to_string(info.st_ctim.tv_nsec);
}

string RecoveryOriginalStamp(const RecoveryOriginal &original)
{
    string stamp = RecoveryStampPart(original.path);
    if (stamp.empty() || original.lake || MediaFileUtils::GetMediaType(original.path) != MEDIA_TYPE_IMAGE) {
        return stamp;
    }
    const string extraPath = MediaPathUtils::ConvertCloudPathToLocalPath(
        MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(original.data));
    return stamp + ":" + RecoveryStampPart(MediaFileUtils::GetMovingPhotoVideoPath(original.path)) + ":" +
        RecoveryStampPart(extraPath);
}

static void AddVerifiedMediaDimensionsAndRotation(const string &path, Metadata &metadata,
    RecoveryValues &fields)
{
    const int32_t width = metadata.GetFileWidth();
    const int32_t height = metadata.GetFileHeight();
    fields.emplace_back(PhotoColumn::PHOTO_WIDTH, width);
    fields.emplace_back(PhotoColumn::PHOTO_HEIGHT, height);
    fields.emplace_back(PhotoColumn::PHOTO_ASPECT_RATIO, MediaFileUtils::CalculateAspectRatio(height, width));
    const auto parsedType = static_cast<MediaType>(metadata.GetFileMediaType());
    if (parsedType == MEDIA_TYPE_VIDEO && metadata.GetFileDuration() > 0) {
        fields.emplace_back(MediaColumn::MEDIA_DURATION, metadata.GetFileDuration());
    }
    int32_t exifRotate = metadata.GetExifRotate();
    const auto topLeft = static_cast<int32_t>(ExifRotateType::TOP_LEFT);
    // The parser also returns TOP_LEFT when it cannot find the rotation tag.
    const bool hasRotation = exifRotate != topLeft ||
        ReadRecoveryExifRotate(path, parsedType, exifRotate) == E_OK;
    if (hasRotation) {
        fields.emplace_back(PhotoColumn::PHOTO_EXIF_ROTATE, exifRotate);
    }
    if (metadata.GetOrientation() != 0 || (hasRotation && exifRotate == topLeft)) {
        fields.emplace_back(PhotoColumn::PHOTO_ORIENTATION, metadata.GetOrientation());
    }
}

static void ApplySplitMovingPhotoValues(const RecoveryMovingPhotoMetadata &moving, const struct stat &info,
    const RecoveryMovingHints &hints, RecoveryValues &fields)
{
    const bool imageOnly = hints.effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY);
    const bool preserveStatic = imageOnly ||
        MovingPhotoFileUtils::IsGraffiti(hints.subtype, hints.originalSubtype);
    fields.emplace_back(MediaColumn::MEDIA_SIZE, moving.size);
    fields.emplace_back(PhotoColumn::LOCAL_ASSET_SIZE, imageOnly ? static_cast<int64_t>(info.st_size) :
        moving.localAssetSize);
    fields.emplace_back(MediaColumn::MEDIA_DATE_MODIFIED, moving.modified);
    if (preserveStatic) {
        MEDIA_DEBUG_LOG("Rebuild preserves static moving photo, effectMode=%{public}d, originalSubtype=%{public}d",
            hints.effectMode, hints.originalSubtype);
        fields.emplace_back(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
        fields.emplace_back(MediaColumn::MEDIA_DURATION, int32_t{0});
        return;
    }
    fields.emplace_back(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    fields.emplace_back(MediaColumn::MEDIA_DURATION, moving.duration);
    if (moving.coverPosition) {
        fields.emplace_back(PhotoColumn::PHOTO_COVER_POSITION, *moving.coverPosition);
    }
}

static void SeedRecoveryTimeHints(const RecoveryMovingHints &hints, Metadata &metadata)
{
    metadata.SetForAdd(false);
    if (hints.dateTaken <= 0) {
        return;
    }
    metadata.SetDateTaken(hints.dateTaken);
    const auto [year, month, day] = PhotoFileUtils::ExtractYearMonthDay(hints.detailTime);
    const bool validDetail = !year.empty() && !month.empty() && !day.empty();
    const string detailTime = validDetail ? hints.detailTime :
        MediaFileUtils::StrCreateTimeByMilliseconds(PhotoColumn::PHOTO_DETAIL_TIME_FORMAT, hints.dateTaken);
    metadata.SetDetailTime(detailTime);
}

static bool HasMeaningfulAllExif(const string &allExif)
{
    if (allExif.empty()) {
        return false;
    }
    const auto parsed = json::parse(allExif, nullptr, false);
    if (!parsed.is_object()) {
        return false;
    }
    for (const auto &entry : parsed.items()) {
        const auto &val = entry.value();
        if (val.is_string() && !val.get<string>().empty()) {
            return true;
        }
        if (val.is_number() && val.get<double>() != 0.0) {
            return true;
        }
        if (val.is_boolean() && val.get<bool>()) {
            return true;
        }
    }
    return false;
}

static void AddVerifiedOptionalMediaTags(const Metadata &metadata, RecoveryValues &fields)
{
    if (metadata.HasLatitude()) {
        fields.emplace_back(PhotoColumn::PHOTO_LATITUDE, metadata.GetLatitude());
    }
    if (metadata.HasLongitude()) {
        fields.emplace_back(PhotoColumn::PHOTO_LONGITUDE, metadata.GetLongitude());
    }
    if (!metadata.GetShootingMode().empty()) {
        fields.emplace_back(PhotoColumn::PHOTO_SHOOTING_MODE, metadata.GetShootingMode());
    }
    if (!metadata.GetShootingModeTag().empty()) {
        fields.emplace_back(PhotoColumn::PHOTO_SHOOTING_MODE_TAG, metadata.GetShootingModeTag());
    }
    if (!metadata.GetUserComment().empty()) {
        fields.emplace_back(PhotoColumn::PHOTO_USER_COMMENT, metadata.GetUserComment());
    }
    if (!metadata.GetFrontCamera().empty() && metadata.GetFrontCamera() != "0") {
        fields.emplace_back(PhotoColumn::PHOTO_FRONT_CAMERA, metadata.GetFrontCamera());
    }
    const string xtTemplateName = metadata.GetXtStyleTemplateName();
    if (!xtTemplateName.empty() && xtTemplateName != "-1" &&
        (g_forceContext == nullptr || xtTemplateName != "default_exif_value")) {
        fields.emplace_back(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, xtTemplateName);
    }
    if (metadata.GetXtStyleTemplateNumber() >= 0) {
        fields.emplace_back(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, metadata.GetXtStyleTemplateNumber());
    }
    if (metadata.GetVideoMode() > 0) {
        fields.emplace_back(PhotoColumn::PHOTO_VIDEO_MODE, metadata.GetVideoMode());
    }
}

static void AddVerifiedExtraFileMetadata(const Metadata &metadata, RecoveryValues &fields)
{
    if (!metadata.GetFileMimeType().empty()) {
        fields.emplace_back(MediaColumn::MEDIA_MIME_TYPE, metadata.GetFileMimeType());
    }
    if (!metadata.GetFileExtension().empty()) {
        fields.emplace_back(PhotoColumn::PHOTO_MEDIA_SUFFIX, metadata.GetFileExtension());
    }
    fields.emplace_back(PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, metadata.GetDynamicRangeType());
    if (metadata.GetHdrMode() > 0) {
        fields.emplace_back(PhotoColumn::PHOTO_HDR_MODE, metadata.GetHdrMode());
    }
    if (HasMeaningfulAllExif(metadata.GetAllExif())) {
        fields.emplace_back(PhotoColumn::PHOTO_ALL_EXIF, metadata.GetAllExif());
    }
    if (metadata.GetDateTaken() > 0 && !metadata.GetDetailTime().empty()) {
        fields.emplace_back(MediaColumn::MEDIA_DATE_TAKEN, metadata.GetDateTaken());
        fields.emplace_back(PhotoColumn::PHOTO_DETAIL_TIME, metadata.GetDetailTime());
        if (!metadata.GetDateYear().empty() && !metadata.GetDateMonth().empty() &&
            !metadata.GetDateDay().empty()) {
            fields.emplace_back(PhotoColumn::PHOTO_DATE_YEAR, metadata.GetDateYear());
            fields.emplace_back(PhotoColumn::PHOTO_DATE_MONTH, metadata.GetDateMonth());
            fields.emplace_back(PhotoColumn::PHOTO_DATE_DAY, metadata.GetDateDay());
        }
    }
    AddVerifiedOptionalMediaTags(metadata, fields);
}

int32_t ReadVerifiedMediaValues(const RecoveryOriginal &original, const struct stat &info,
    const RecoveryMovingHints &hints, RecoveryValues &fields, int64_t &modified)
{
    const bool movingCandidate = MediaFileUtils::CheckMovingPhotoImage(original.path);
    const bool movingHint = MovingPhotoFileUtils::IsMovingPhoto(hints.subtype, hints.effectMode, hints.originalSubtype);
    modified = MediaFileUtils::Timespec2Millisecond(info.st_mtim);
    RecoveryMovingPhotoMetadata moving;
    const bool splitMoving = !original.lake && movingCandidate &&
        ReadRecoveryMovingPhotoMetadata(original.path, original.data, info, moving);
    if (splitMoving) {
        ApplySplitMovingPhotoValues(moving, info, hints, fields);
        modified = moving.modified;
    } else if (original.lake || !movingHint) {
        fields.emplace_back(MediaColumn::MEDIA_SIZE, static_cast<int64_t>(info.st_size));
        fields.emplace_back(MediaColumn::MEDIA_DATE_MODIFIED, modified);
        fields.emplace_back(PhotoColumn::LOCAL_ASSET_SIZE, static_cast<int64_t>(info.st_size));
    } else {
        MEDIA_WARN_LOG("Rebuild preserves moving photo composite fields, incomplete components");
    }
    if (original.lake) {
        fields.emplace_back(PhotoColumn::PHOTO_FILE_INODE, to_string(info.st_ino));
        fields.emplace_back(PhotoColumn::PHOTO_STORAGE_PATH, original.path);
        const string lakeName = ScannerUtils::GetFileNameFromUri(original.path);
        if (!lakeName.empty()) {
            fields.emplace_back(MediaColumn::MEDIA_NAME, lakeName);
            fields.emplace_back(MediaColumn::MEDIA_TITLE, ScannerUtils::GetFileTitle(lakeName));
        }
        // The lake exposes the image only, even if the file still contains motion data.
        if (movingHint) {
            fields.emplace_back(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
            fields.emplace_back(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
            fields.emplace_back(PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
                static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT));
            fields.emplace_back(PhotoColumn::PHOTO_COVER_POSITION, int64_t{0});
            fields.emplace_back(MediaColumn::MEDIA_DURATION, int32_t{0});
        }
    }

    auto metadata = make_unique<Metadata>();
    SeedRecoveryTimeHints(hints, *metadata);
    const int32_t rc = ReadRecoveryFileMetadata(original.path, info, metadata);
    if (rc != E_OK) {
        MEDIA_WARN_LOG("Rebuild cannot parse existing original, path=%{private}s", original.path.c_str());
        return g_forceContext != nullptr ? rc : E_OK;
    }
    if (g_forceContext != nullptr) {
        fields.emplace_back(MediaColumn::MEDIA_TYPE, static_cast<int32_t>(metadata->GetFileMediaType()));
    }
    AddVerifiedMediaDimensionsAndRotation(original.path, *metadata, fields);
    AddVerifiedExtraFileMetadata(*metadata, fields);
    return E_OK;
}

struct RecoveryFieldCursor {
    NativeRdb::ResultSet &rows;
    int32_t index;
    bool isNull;
    const string &name;
};

template<typename T>
static int32_t CollectRecoveryFieldChange(const RecoveryFieldCursor &cursor,
    const T &expected, NativeRdb::ValuesBucket &values)
{
    using DbType = conditional_t<is_same_v<T, int32_t>, int64_t, T>;
    DbType current {};
    int32_t rc = NativeRdb::E_OK;
    if (!cursor.isNull) {
        if constexpr (is_same_v<T, string>) {
            rc = cursor.rows.GetString(cursor.index, current);
        } else if constexpr (is_same_v<T, double>) {
            rc = cursor.rows.GetDouble(cursor.index, current);
        } else {
            rc = cursor.rows.GetLong(cursor.index, current);
        }
    }
    if (rc != NativeRdb::E_OK || (!cursor.isNull && current == expected)) {
        return rc;
    }
    if constexpr (is_same_v<T, int64_t>) {
        if (cursor.name == PhotoColumn::PHOTO_EDIT_TIME && !cursor.isNull && current > 0) {
            return rc;
        }
    }
    values.Put(cursor.name, expected);
    return rc;
}

static int32_t UpdateVerifiedRecoveryValues(NativeRdb::RdbStore &store, const NativeRdb::RdbPredicates &predicates,
    const RecoveryValues &fields)
{
    CHECK_AND_RETURN_RET(!fields.empty(), E_OK);
    vector<string> columns;
    for (const auto &field : fields) {
        columns.push_back(field.first);
    }
    auto rows = store.Query(predicates, columns);
    CHECK_AND_RETURN_RET(rows != nullptr, E_HAS_DB_ERROR);
    struct ScopedResultSetClose {
        decltype(rows) &resultSet;
        ~ScopedResultSetClose()
        {
            if (resultSet != nullptr) {
                resultSet->Close();
            }
        }
    } closeGuard {rows};
    CHECK_AND_RETURN_RET(rows->GoToFirstRow() == NativeRdb::E_OK, E_HAS_DB_ERROR);
    NativeRdb::ValuesBucket values;
    for (size_t i = 0; i < fields.size(); ++i) {
        const int32_t index = static_cast<int32_t>(i);
        bool isNull = false;
        CHECK_AND_RETURN_RET(rows->IsColumnNull(index, isNull) == NativeRdb::E_OK, E_HAS_DB_ERROR);
        const RecoveryFieldCursor cursor {*rows, index, isNull, fields[i].first};
        const auto &field = fields[i].second;
        const int32_t result = visit([&cursor, &values](const auto &expected) {
            return CollectRecoveryFieldChange(cursor, expected, values);
        }, field);
        CHECK_AND_RETURN_RET(result == NativeRdb::E_OK, E_HAS_DB_ERROR);
    }
    rows->Close();
    rows.reset();
    CHECK_AND_RETURN_RET(!values.IsEmpty(), E_OK);
    int32_t changedRows = 0;
    const int32_t rc = store.Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(rc == NativeRdb::E_OK && changedRows == 1, E_HAS_DB_ERROR,
        "Rebuild existing original update failed, rc=%{public}d, changedRows=%{public}d", rc, changedRows);
    MEDIA_INFO_LOG("Rebuild reconciled existing original");
    return E_OK;
}

static bool SameRecoveryFile(const string &path, const struct stat &expected)
{
    struct stat actual {};
    return lstat(path.c_str(), &actual) == 0 && S_ISREG(actual.st_mode) &&
        actual.st_dev == expected.st_dev && actual.st_ino == expected.st_ino;
}

static bool CanRecoveryImageHostMovingVideo(const string &image, const string &imageData, const struct stat &info)
{
    if (CountRecoveryPhotos(imageData) == 1) {
        return true;
    }
    auto metadata = make_unique<Metadata>();
    return ReadRecoveryFileMetadata(image, info, metadata) == E_OK;
}

static bool ReadRestoredMovingPhoto(const string &imageData, RecoveryMovingPhotoMetadata &moving)
{
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_FILE_PATH, imageData)
        ->And()->EqualTo(MediaColumn::MEDIA_TYPE, static_cast<int32_t>(MEDIA_TYPE_IMAGE))
        ->And()->EqualTo(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    auto rows = MediaLibraryRdbStore::Query(predicates,
        { MediaColumn::MEDIA_SIZE, MediaColumn::MEDIA_DURATION, PhotoColumn::PHOTO_COVER_POSITION });
    CHECK_AND_RETURN_RET(rows != nullptr, false);
    int32_t count = 0;
    int64_t cover = 0;
    const bool found = rows->GetRowCount(count) == NativeRdb::E_OK && count == 1 &&
        rows->GoToFirstRow() == NativeRdb::E_OK && rows->GetLong(0, moving.size) == NativeRdb::E_OK &&
        rows->GetInt(1, moving.duration) == NativeRdb::E_OK && rows->GetLong(2, cover) == NativeRdb::E_OK;
    rows->Close();
    moving.coverPosition = cover;
    return found;
}

static bool MatchesRestoredMovingVideo(const string &imageData, const string &videoData,
    const string &video, const struct stat &imageInfo, const struct stat &videoInfo)
{
    const string extra = MediaPathUtils::ConvertCloudPathToLocalPath(
        MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(imageData));
    struct stat ignored {};
    if (extra.empty() || lstat(extra.c_str(), &ignored) == 0 || errno != ENOENT) {
        return false;
    }
    // A separate video backup is evidence of an independent asset, even if its restore failed.
    string videoMeta;
    if (PhotoFileUtils::GetMetaPathFromOrignalPath(videoData, videoMeta) != E_OK ||
        lstat(videoMeta.c_str(), &ignored) == 0 || errno != ENOENT) {
        return false;
    }
    RecoveryMovingPhotoMetadata saved;
    CHECK_AND_RETURN_RET(ReadRestoredMovingPhoto(imageData, saved), false);
    float coverMs = 0.0f;
    CHECK_AND_RETURN_RET(MovingPhotoFileUtils::GetCoverTimeFromVideoMeta(video, coverMs) == E_OK && coverMs > 0, false);
    return saved.MatchesMissingExtraVideo(imageInfo.st_size, videoInfo.st_size,
        MovingPhotoFileUtils::GetMovingPhotoVideoDuration(video), coverMs);
}

bool IsRecoveryMovingVideo(const string &video, const string &dataPath, bool checkRestoredPhoto)
{
    const string ext = ScannerUtils::GetFileExtension(video);
    if (!MediaFileUtils::CheckMovingPhotoVideoExtension(ext)) {
        return false;
    }
    struct stat videoInfo {};
    CHECK_AND_RETURN_RET(lstat(video.c_str(), &videoInfo) == 0 && S_ISREG(videoInfo.st_mode), false);
    for (const char *extension : {".jpg", ".jpeg", ".jpe", ".heic", ".heif", ".hif",
        ".JPG", ".JPEG", ".JPE", ".HEIC", ".HEIF", ".HIF"}) {
        const string image = filesystem::path(video).replace_extension(extension).string();
        struct stat info {};
        if (lstat(image.c_str(), &info) != 0 || !S_ISREG(info.st_mode) ||
            !SameRecoveryFile(MediaFileUtils::GetMovingPhotoVideoPath(image), videoInfo)) {
            continue;
        }
        const string imageData = filesystem::path(dataPath).replace_extension(extension).string();
        RecoveryMovingPhotoMetadata moving;
        if (ReadRecoveryMovingPhotoMetadata(image, imageData, info, moving) &&
            CanRecoveryImageHostMovingVideo(image, imageData, info)) {
            return true;
        }
        if (checkRestoredPhoto && MatchesRestoredMovingVideo(imageData, dataPath, video, info, videoInfo) &&
            RecoveryFileUnchanged(image, info) && RecoveryFileUnchanged(video, videoInfo)) {
            return true;
        }
    }
    return false;
}

int32_t UpdateExistingRecoveryPhoto(const string &path, const RecoveryValues &fields)
{
    auto store = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET(store != nullptr, E_HAS_DB_ERROR);
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_FILE_PATH, path);
    return UpdateVerifiedRecoveryValues(*store, predicates, fields);
}

} // namespace OHOS::Media
