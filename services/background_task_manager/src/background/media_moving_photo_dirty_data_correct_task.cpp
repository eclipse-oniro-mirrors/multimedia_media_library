/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");software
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
 
#include "media_moving_photo_dirty_data_correct_task.h"
 
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
 
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
 
#include "avmetadatahelper.h"
#include "dfx_utils.h"
#include "fdsan_fd.h"
#include "image_format_convert.h"
#include "image_source.h"
#include "image_packer.h"
#include "media_column.h"
#include "media_edit_utils.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#include "media_scanner_manager.h"
#include "medialibrary_errno.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_subscriber.h"
#include "result_set_utils.h"
#include "rdb_predicates.h"
#include "userfile_manager_types.h"
 
using namespace OHOS::NativeRdb;
// LCOV_EXCL_START
namespace OHOS::Media::Background {
namespace {
constexpr int32_t FULL_QUALITY = 100;
constexpr mode_t TEMP_FILE_MODE = 0644;
// upper bound of decode target size, avoid oversized memory allocation from abnormal metadata
constexpr int32_t MAX_DECODE_SIZE = 10000;
// extracted frame is scaled proportionally so that its long side equals this value
constexpr int32_t MAX_IMAGE_LONG_SIDE = 4096;
 
struct DirtyPhotoInfo {
    int32_t fileId = 0;
    std::string path;
    int64_t coverPosition = 0;
};
 
// parse int32 from external metadata string safely, return false when invalid or out of range
bool ParseInt32FromMetadata(const std::string &value, int32_t &result)
{
    if (value.empty()) {
        return false;
    }
    errno = 0;
    char *endPtr = nullptr;
    long parsed = std::strtol(value.c_str(), &endPtr, 10);
    if ((endPtr == nullptr) || (*endPtr != '\0') || (errno == ERANGE) ||
        (parsed < std::numeric_limits<int32_t>::min()) || (parsed > std::numeric_limits<int32_t>::max())) {
        return false;
    }
    result = static_cast<int32_t>(parsed);
    return true;
}
 
std::string GetSafePathStr(const std::string &path)
{
    return DfxUtils::GetSafePath(path);
}
 
// encode pixel map to temp path by format, clean temp file when encode failed
bool EncodePixelMapToTempFile(const std::shared_ptr<PixelMap> &pixelMap, const std::string &format,
    const std::string &tempPath)
{
    CHECK_AND_RETURN_RET_LOG(pixelMap != nullptr, false, "pixelMap is nullptr");
    FdsanFd tempFd(open(tempPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, TEMP_FILE_MODE));
    CHECK_AND_RETURN_RET_LOG(tempFd.Get() >= 0, false, "open temp file failed, errno: %{public}d", errno);
 
    Media::PackOption packOption;
    packOption.format = format;
    packOption.desiredDynamicRange = Media::EncodeDynamicRange::AUTO;
    packOption.quality = FULL_QUALITY;
 
    Media::ImagePacker imagePacker;
    uint32_t packRet = imagePacker.StartPacking(tempFd.Get(), packOption);
    CHECK_AND_RETURN_RET_LOG(packRet == 0, false, "start packing failed, ret: %{public}u", packRet);
 
    std::shared_ptr<PixelMap> auxPixelMap = pixelMap;
    std::unique_ptr<Media::Picture> picture = Media::Picture::Create(auxPixelMap);
    CHECK_AND_RETURN_RET_LOG(picture != nullptr, false, "create picture from pixel map failed");
 
    if (format == "image/heif") {
        // heif encode pipeline: pixel map -> picture -> heif encode, ref DecodeEncodeSaveAsset
        packRet = imagePacker.AddPicture(*picture);
        CHECK_AND_RETURN_RET_LOG(packRet == 0, false, "add picture failed, ret: %{public}u", packRet);
    } else {
        packRet = imagePacker.AddImage(*pixelMap);
        CHECK_AND_RETURN_RET_LOG(packRet == 0, false, "add image failed, ret: %{public}u", packRet);
    }
    packRet = imagePacker.FinalizePacking();
    CHECK_AND_RETURN_RET_LOG(packRet == 0, false, "finalize packing failed, ret: %{public}u", packRet);
    return true;
}
 
std::shared_ptr<PixelMap> FetchDecodeFrame(const std::shared_ptr<AVMetadataHelper> &avMetadataHelper,
    const int64_t coverPosition, const std::string &path)
{
    PixelMapParams param = {};
    auto resultMap = avMetadataHelper->ResolveMetadata();
    if ((resultMap.count(AVMetadataCode::AV_KEY_VIDEO_WIDTH) != 0) &&
        (resultMap.count(AVMetadataCode::AV_KEY_VIDEO_HEIGHT) != 0)) {
        int32_t videoWidth = 0;
        int32_t videoHeight = 0;
        if (ParseInt32FromMetadata(resultMap[AVMetadataCode::AV_KEY_VIDEO_WIDTH], videoWidth) &&
            ParseInt32FromMetadata(resultMap[AVMetadataCode::AV_KEY_VIDEO_HEIGHT], videoHeight) &&
            (videoWidth > 0) && (videoHeight > 0) &&
            (videoWidth <= MAX_DECODE_SIZE) && (videoHeight <= MAX_DECODE_SIZE)) {
            param.dstWidth = videoWidth;
            param.dstHeight = videoHeight;
        } else {
            MEDIA_WARN_LOG("MovingPhotoDirtyDataCorrect video size invalid or exceeds bound, keep original size");
        }
    }
    param.colorFormat = PixelFormat::RGBA_8888;
 
    std::shared_ptr<PixelMap> pixelMap = nullptr;
    if (coverPosition > 0) {
        MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect fetch cover frame, position: %{public}" PRId64, coverPosition);
        pixelMap = avMetadataHelper->FetchFrameYuv(coverPosition, AVMetadataQueryOption::AV_META_QUERY_CLOSEST, param);
    } else {
        MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect cover position invalid, use first frame");
    }
    if (pixelMap == nullptr) {
        // fall back to the first frame when cover position frame fetch failed
        MEDIA_WARN_LOG("MovingPhotoDirtyDataCorrect fetch cover frame failed, fall back to first frame");
        pixelMap = avMetadataHelper->FetchFrameYuv(0, AVMetadataQueryOption::AV_META_QUERY_NEXT_SYNC, param);
    }
    CHECK_AND_RETURN_RET_LOG(pixelMap != nullptr, nullptr, "fetch frame failed, path: %{public}s",
        GetSafePathStr(path).c_str());
    if (pixelMap->GetPixelFormat() == PixelFormat::YCBCR_P010) {
        uint32_t convertRet = ImageFormatConvert::ConvertImageFormat(pixelMap, PixelFormat::RGBA_1010102);
        CHECK_AND_RETURN_RET_LOG(convertRet == E_OK, nullptr, "convert pixel map format failed, ret: %{public}u",
            convertRet);
    }
    return pixelMap;
}
 
bool ResizeFrame(const std::shared_ptr<PixelMap> &pixelMap)
{
    int32_t frameWidth = pixelMap->GetWidth();
    int32_t frameHeight = pixelMap->GetHeight();
    int32_t longSide = std::max(frameWidth, frameHeight);
    if ((longSide <= 0) || (longSide == MAX_IMAGE_LONG_SIDE)) {
        return true;
    }
    float scale = static_cast<float>(MAX_IMAGE_LONG_SIDE) / static_cast<float>(longSide);
    bool resizeRet = pixelMap->resize(scale, scale);
    CHECK_AND_RETURN_RET_LOG(resizeRet, false, "resize pixel map failed, width: %{public}d, "
        "height: %{public}d", frameWidth, frameHeight);
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect resize frame, origin: %{public}d * %{public}d, "
        "target long side: %{public}d", frameWidth, frameHeight, MAX_IMAGE_LONG_SIDE);
    return true;
}
}  // namespace
 
bool MediaMovingPhotoDirtyDataCorrectTask::Accept()
{
    return MedialibrarySubscriber::IsCurrentStatusOn();
}
 
void MediaMovingPhotoDirtyDataCorrectTask::Execute()
{
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect start");
    // ids handled in this Execute: content-check skipped, failed or corrected.
    // Used to avoid decoding the same non-dirty record repeatedly before scan refresh.
    std::unordered_set<int32_t> handledIds;
    int32_t iterations = 0;
    while ((iterations < MAX_ITERATION) && Accept()) {
        iterations++;
        auto resultSet = QueryDirtyData();
        CHECK_AND_RETURN_LOG(resultSet != nullptr, "MovingPhotoDirtyDataCorrect query failed end");
 
        std::vector<DirtyPhotoInfo> dirtyPhotoInfos;
        while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
            int32_t fileId = std::get<int32_t>(
                ResultSetUtils::GetValFromColumn(MediaColumn::MEDIA_ID, resultSet, TYPE_INT32));
            if ((failedIds_.count(fileId) != 0) || (handledIds.count(fileId) != 0)) {
                continue;
            }
            DirtyPhotoInfo info;
            info.fileId = fileId;
            info.path = std::get<std::string>(
                ResultSetUtils::GetValFromColumn(MediaColumn::MEDIA_FILE_PATH, resultSet, TYPE_STRING));
            info.coverPosition = std::get<int64_t>(
                ResultSetUtils::GetValFromColumn(PhotoColumn::PHOTO_COVER_POSITION, resultSet, TYPE_INT64));
            dirtyPhotoInfos.push_back(info);
        }
 
        if (dirtyPhotoInfos.empty()) {
            MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect end, no more dirty files, iterations: %{public}d",
                iterations);
            return;
        }
 
        for (const auto &info : dirtyPhotoInfos) {
            CHECK_AND_RETURN_LOG(Accept(), "MovingPhotoDirtyDataCorrect status off, end task");
            if (!IsMovingPhotoDirtyData(info.path)) {
                // image part not damaged or content destroyed, skip and never re-check in this Execute
                handledIds.insert(info.fileId);
                continue;
            }
            if (!ProcessOneFile(info.fileId, info.path, info.coverPosition)) {
                MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect process failed, id: %{public}d, path: %{public}s",
                    info.fileId, GetSafePathStr(info.path).c_str());
                failedIds_.insert(info.fileId);
            }
            handledIds.insert(info.fileId);
        }
    }
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect end, iterations: %{public}d", iterations);
}
 
std::shared_ptr<NativeRdb::ResultSet> MediaMovingPhotoDirtyDataCorrectTask::QueryDirtyData()
{
    std::vector<std::string> columns = {
        MediaColumn::MEDIA_ID,
        MediaColumn::MEDIA_FILE_PATH,
        PhotoColumn::PHOTO_COVER_POSITION,
    };
 
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    // type condition group: moving photo related records
    predicates.BeginWrap();
    predicates.EqualTo(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    predicates.Or();
    predicates.BeginWrap();
    predicates.EqualTo(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    predicates.And();
    predicates.EqualTo(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
    predicates.EndWrap();
    predicates.Or();
    predicates.EqualTo(PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
        static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY));
    predicates.EndWrap();
    // height and width condition group: dirty data has 0 or -1 size
    predicates.BeginWrap();
    predicates.BeginWrap();
    predicates.EqualTo(PhotoColumn::PHOTO_HEIGHT, 0);
    predicates.Or();
    predicates.EqualTo(PhotoColumn::PHOTO_HEIGHT, -1);
    predicates.EndWrap();
    predicates.And();
    predicates.BeginWrap();
    predicates.EqualTo(PhotoColumn::PHOTO_WIDTH, 0);
    predicates.Or();
    predicates.EqualTo(PhotoColumn::PHOTO_WIDTH, -1);
    predicates.EndWrap();
    predicates.EndWrap();
    predicates.OrderByAsc(MediaColumn::MEDIA_ID);
    predicates.Limit(BATCH_SIZE);
    return MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
}
 
bool MediaMovingPhotoDirtyDataCorrectTask::IsMovingPhotoDirtyData(const std::string &path)
{
    CHECK_AND_RETURN_RET_LOG(!path.empty(), false, "path is empty");
 
    // step 1: image decode check, image source created means image part is not damaged
    uint32_t err = 0;
    SourceOptions opts;
    std::unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(path, opts, err);
    CHECK_AND_RETURN_RET_LOG(imageSource != nullptr, false, "imageSource is nullptr");
 
    ImageInfo imageInfo;
    err = imageSource->GetImageInfo(0, imageInfo);
    if (err == E_OK) {
        MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect image part valid, skip, path: %{public}s",
            GetSafePathStr(path).c_str());
        return false;
    }
 
    // step 2: video meta check, av metadata parsed means the path content is a video
    std::shared_ptr<AVMetadataHelper> avMetadataHelper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    CHECK_AND_RETURN_RET_LOG(avMetadataHelper != nullptr, false, "avMetadataHelper is nullptr");
 
    FdsanFd videoFd(open(path.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(videoFd.Get() >= 0, false, "open file failed, errno: %{public}d", errno);
    struct stat64 st = {};
    CHECK_AND_RETURN_RET_LOG(fstat64(videoFd.Get(), &st) == 0, false, "fstat failed, errno: %{public}d", errno);
    int32_t ret = avMetadataHelper->SetSource(videoFd.Get(), 0, static_cast<int64_t>(st.st_size),
        AV_META_USAGE_META_ONLY);
    CHECK_AND_RETURN_RET_LOG(ret == 0, false, "av metadata set source failed, ret: %{public}d", ret);
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect path content is video, need correct, path: %{public}s",
        GetSafePathStr(path).c_str());
    return true;
}
 
bool MediaMovingPhotoDirtyDataCorrectTask::ExtractAndEncodeFrame(const std::string &path,
    const int64_t coverPosition, const std::string &tempPath)
{
    CHECK_AND_RETURN_RET_LOG(!path.empty() && !tempPath.empty(), false, "path or tempPath is empty");
 
    std::shared_ptr<AVMetadataHelper> avMetadataHelper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    CHECK_AND_RETURN_RET_LOG(avMetadataHelper != nullptr, false, "avMetadataHelper is nullptr");
    FdsanFd videoFd(open(path.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(videoFd.Get() >= 0, false, "open file failed, errno: %{public}d", errno);
    struct stat64 st = {};
    CHECK_AND_RETURN_RET_LOG(fstat64(videoFd.Get(), &st) == 0, false, "fstat failed, errno: %{public}d", errno);
    int32_t ret = avMetadataHelper->SetSource(videoFd.Get(), 0, static_cast<int64_t>(st.st_size),
        AV_META_USAGE_PIXEL_MAP);
    CHECK_AND_RETURN_RET_LOG(ret == 0, false, "av metadata set source failed, ret: %{public}d", ret);
 
    std::shared_ptr<PixelMap> pixelMap = FetchDecodeFrame(avMetadataHelper, coverPosition, path);
    CHECK_AND_RETURN_RET_LOG(pixelMap != nullptr, false, "fetch decode frame failed, path: %{public}s",
        GetSafePathStr(path).c_str());
 
    CHECK_AND_RETURN_RET_LOG(ResizeFrame(pixelMap), false, "resize frame failed, path: %{public}s",
        GetSafePathStr(path).c_str());
 
    // encode by original image extension, jpg/jpeg -> jpeg, heif/heic -> heif, others -> jpeg
    std::string extension = MediaPathUtils::GetExtension(path);
    std::transform(extension.begin(), extension.end(), extension.begin(), ::tolower);
    bool isHeif = (extension == "heif") || (extension == "heic");
    std::string format = isHeif ? "image/heif" : "image/jpeg";
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect encode frame, extension: %{public}s, format: %{public}s",
        extension.c_str(), format.c_str());
    if (!EncodePixelMapToTempFile(pixelMap, format, tempPath)) {
        // encode failed, clean temp file to avoid garbage left
        MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect encode frame to temp file failed, clean it");
        int32_t removeRet = remove(tempPath.c_str());
        CHECK_AND_RETURN_RET_LOG(removeRet == 0, false, "remove temp file failed, errno: %{public}d", errno);
        return false;
    }
    return true;
}
 
bool MediaMovingPhotoDirtyDataCorrectTask::MoveVideoToTarget(const std::string &path, std::string &movedTo)
{
    CHECK_AND_RETURN_RET_LOG(!path.empty(), false, "path is empty");
 
    // real moving photo video path, empty when path has no extension, caller records failure
    std::string realVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(path);
    CHECK_AND_RETURN_RET_LOG(!realVideoPath.empty(), false, "get real video path failed, it is empty");
 
    // real video path exists, rename to cover it (spec-defined behavior confirmed by requirement)
    if (access(realVideoPath.c_str(), F_OK) == 0) {
        int32_t renameRet = rename(path.c_str(), realVideoPath.c_str());
        CHECK_AND_RETURN_RET_LOG(renameRet == 0, false, "rename video to real path failed, errno: %{public}d",
            errno);
        movedTo = realVideoPath;
        MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect move video to real path done");
        return true;
    }
 
    // real video path not exists, rename to editdata source mp4
    std::string editDataPath = MediaEditUtils::GetEditDataSourcePath(realVideoPath);
    CHECK_AND_RETURN_RET_LOG(!editDataPath.empty(), false, "get editdata source path failed, it is empty");
    std::filesystem::path parentPath = std::filesystem::path(editDataPath).parent_path();
    std::error_code errorCode;
    if (!parentPath.empty() && !std::filesystem::exists(parentPath, errorCode)) {
        // editdata dir not exists, create it first
        bool createRet = std::filesystem::create_directories(parentPath, errorCode);
        CHECK_AND_RETURN_RET_LOG(createRet, false, "create editdata dir failed, errno: %{public}d",
            static_cast<int32_t>(errorCode.value()));
    }
    int32_t renameRet = rename(path.c_str(), editDataPath.c_str());
    CHECK_AND_RETURN_RET_LOG(renameRet == 0, false, "rename video to editdata failed, errno: %{public}d", errno);
    movedTo = editDataPath;
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect move video to editdata source done");
    return true;
}
 
void MediaMovingPhotoDirtyDataCorrectTask::TriggerFileScan(const std::string &path)
{
    CHECK_AND_RETURN_LOG(!path.empty(), "path is empty");
    int32_t ret = MediaScannerManager::GetInstance()->ScanFile(path, nullptr, MediaLibraryApi::API_10, true);
    if (ret != E_OK) {
        // scan failed only delays metadata refresh, file has been moved correctly, do not rollback
        MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect trigger file scan failed, ret: %{public}d, path: %{public}s",
            ret, GetSafePathStr(path).c_str());
    }
}
 
bool MediaMovingPhotoDirtyDataCorrectTask::CopySourceImage(const std::string &path,
    const std::string &tempPath)
{
    CHECK_AND_RETURN_RET_LOG(!path.empty() && !tempPath.empty(), false, "path or tempPath is empty");
 
    // source backup lives in editdata dir, named source.<ext>
    std::string sourcePath = MediaEditUtils::GetEditDataSourcePath(path);
    CHECK_AND_RETURN_RET_LOG(!sourcePath.empty(), false, "get source path failed");
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(sourcePath), false,
        "source not exists, path: %{public}s", GetSafePathStr(sourcePath).c_str());
 
    // source is normal only when it can be decoded as an image
    uint32_t err = 0;
    SourceOptions opts;
    std::unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(sourcePath, opts, err);
    CHECK_AND_RETURN_RET_LOG(imageSource != nullptr, false,
        "create source image failed, err: %{public}u, path: %{public}s", err,
        GetSafePathStr(sourcePath).c_str());
    ImageInfo imageInfo;
    err = imageSource->GetImageInfo(0, imageInfo);
    CHECK_AND_RETURN_RET_LOG(err == 0, false,
        "source image invalid, err: %{public}u, path: %{public}s", err,
        GetSafePathStr(sourcePath).c_str());
 
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileSafe(sourcePath, tempPath), false,
        "copy source image failed, path: %{public}s", GetSafePathStr(sourcePath).c_str());
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect use source image as replacement, path: %{public}s",
        GetSafePathStr(sourcePath).c_str());
    return true;
}
 
bool MediaMovingPhotoDirtyDataCorrectTask::ApplyCameraEditData(const std::string &path,
    const std::string &tempPath)
{
    CHECK_AND_RETURN_RET_LOG(!path.empty() && !tempPath.empty(), false, "path or tempPath is empty");
 
    // no camera editdata is treated as success and the temp image stays as is
    int32_t ret = MediaLibraryPhotoOperations::ApplyCameraEditDataToFile(path, tempPath);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, false,
        "apply camera editdata to temp image failed, ret: %{public}d, path: %{public}s", ret,
        GetSafePathStr(path).c_str());
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect apply camera editdata done, path: %{public}s",
        GetSafePathStr(path).c_str());
    return true;
}
 
bool MediaMovingPhotoDirtyDataCorrectTask::ProcessOneFile(const int32_t fileId, const std::string &path,
    const int64_t coverPosition)
{
    CHECK_AND_RETURN_RET_LOG(!path.empty(), false, "path is empty");
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect process one file, id: %{public}d, path: %{public}s", fileId,
        GetSafePathStr(path).c_str());
 
    // step 1: build temp image path in the same dir, prefer source backup image,
    // otherwise extract frame from the video and encode to it
    size_t lastSlashIndex = path.find_last_of('/');
    CHECK_AND_RETURN_RET_LOG(lastSlashIndex != std::string::npos, false, "invalid path, no slash found");
    std::string tempPath = path.substr(0, lastSlashIndex + 1) + "temp_" + path.substr(lastSlashIndex + 1);
    // source image copied successfully, no need to extract frame from the video
    if (!CopySourceImage(path, tempPath)) {
        if (!ExtractAndEncodeFrame(path, coverPosition, tempPath)) {
            MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect extract and encode frame failed, clean temp, path: %{public}s",
                GetSafePathStr(tempPath).c_str());
            remove(tempPath.c_str());
            return false;
        }
    }
 
    // step 2: move video on path to real video path or editdata source mp4
    std::string movedTo;
    if (!MoveVideoToTarget(path, movedTo)) {
        MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect move video to target failed, clean temp");
        remove(tempPath.c_str());
        return false;
    }
 
    // step 3: apply camera editdata to temp image before moving it to image path
    if (!ApplyCameraEditData(path, tempPath)) {
        MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect apply camera editdata failed, clean temp and roll back video move");
        int32_t rollBackRet = rename(movedTo.c_str(), path.c_str());
        if (rollBackRet != 0) {
            MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect roll back video move failed, errno: %{public}d, "
                "movedTo: %{public}s", errno, GetSafePathStr(movedTo).c_str());
        }
        remove(tempPath.c_str());
        return false;
    }
 
    // step 4: move temp image to image path, roll back the video move and clean temp when failed,
    // avoid leaving the record in a half-migrated state which will never be retried in this lifecycle
    int32_t renameRet = rename(tempPath.c_str(), path.c_str());
    if (renameRet != 0) {
        MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect move temp image to image path failed, errno: %{public}d, "
            "roll back video move", errno);
        int32_t rollBackRet = rename(movedTo.c_str(), path.c_str());
        if (rollBackRet != 0) {
            MEDIA_ERR_LOG("MovingPhotoDirtyDataCorrect roll back video move failed, errno: %{public}d, "
                "movedTo: %{public}s", errno, GetSafePathStr(movedTo).c_str());
        }
        remove(tempPath.c_str());
        return false;
    }
 
    // step 5: trigger file scan to refresh width/height metadata
    TriggerFileScan(path);
    MEDIA_INFO_LOG("MovingPhotoDirtyDataCorrect process one file done, id: %{public}d", fileId);
    return true;
}
}  // namespace OHOS::Media::Background
// LCOV_EXCL_STOP