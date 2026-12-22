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

#include "media_image_framework_utils.h"

#include <cmath>

#include "exif_metadata.h"
#include "post_proc.h"

#include "medialibrary_errno.h"
#include "media_exif.h"
#include "media_log.h"
#include "hdr_type.h"

using namespace std;

namespace OHOS {
namespace Media {

static const std::map<ImageHdrType, HdrMode> hdrMap = {
    { ImageHdrType::UNKNOWN, HdrMode::DEFAULT },
    { ImageHdrType::SDR, HdrMode::DEFAULT },
    { ImageHdrType::HDR_ISO_SINGLE, HdrMode::HDR_ISO_SINGLE },
    { ImageHdrType::HDR_ISO_DUAL, HdrMode::HDR_ISO_DUAL },
    { ImageHdrType::HDR_CUVA, HdrMode::HDR_CUVA },
    { ImageHdrType::HDR_VIVID_SINGLE, HdrMode::HDR_VIVID_SINGLE },
    { ImageHdrType::HDR_VIVID_DUAL, HdrMode::HDR_VIVID_DUAL },
};

static constexpr uint32_t COVER_OFFSET_IMAGE_INDEX = 0;

int32_t MediaImageFrameWorkUtils::GetExifRotate(
    const std::unique_ptr<ImageSource> &imageSource, int32_t &exifRotate)
{
    std::string orientationKey;
    int32_t err = GetOrientationKey(imageSource, orientationKey);
    CHECK_AND_RETURN_RET(err == E_OK, err);
    CHECK_AND_RETURN_RET_LOG(ExifRotateUtils::ConvertOrientationKeyToExifRotate(orientationKey, exifRotate),
        E_ERR, "Convert orientation to exif rotate failed, orientation value:%{public}s", orientationKey.c_str());
    return E_OK;
}

int32_t MediaImageFrameWorkUtils::GetOrientationKey(const std::unique_ptr<ImageSource> &imageSource,
    std::string &orientationKey)
{
    CHECK_AND_RETURN_RET_LOG(imageSource != nullptr, E_ERR, "ImageSource is nullptr");

    int32_t exifErr = E_ERR;
    bool getFromExif = false;
    auto exifMetadata = imageSource->GetExifMetadata();
    if (exifMetadata != nullptr) {
        exifErr = exifMetadata->GetValue(PHOTO_DATA_IMAGE_ORIENTATION, orientationKey);
        getFromExif = (exifErr == E_OK) && !orientationKey.empty();
    }
    if (getFromExif) {
        return E_OK;
    }

    uint32_t err = imageSource->GetRawPreviewOrientation(orientationKey);
    if (err == E_OK && !orientationKey.empty()) {
        MEDIA_DEBUG_LOG("Get orientation from raw preview, exif err:%{public}d", exifErr);
        return E_OK;
    }
    MEDIA_ERR_LOG("Get orientation failed, exifErr:%{public}d, rawPreviewErr:%{public}u", exifErr, err);
    return E_ERR;
}

int32_t MediaImageFrameWorkUtils::GetExifRotate(
    const std::shared_ptr<Picture> picture, int32_t &exifRotate)
{
    std::string orientationKey;
    int32_t err = GetOrientationKey(picture, orientationKey);
    CHECK_AND_RETURN_RET(err == E_OK, err);
    CHECK_AND_RETURN_RET_LOG(ExifRotateUtils::ConvertOrientationKeyToExifRotate(orientationKey, exifRotate),
        E_ERR, "Convert orientation to exif rotate failed, orientation value:%{public}s", orientationKey.c_str());
    return E_OK;
}

int32_t MediaImageFrameWorkUtils::GetOrientationKey(const std::shared_ptr<Picture> picture, std::string &orientationKey)
{
    CHECK_AND_RETURN_RET_LOG(picture != nullptr, E_ERR, "Picture is nullptr");
    std::shared_ptr<ExifMetadata> exifMetadata = picture->GetExifMetadata();
    CHECK_AND_RETURN_RET_LOG(exifMetadata != nullptr, E_ERR, "ExifMetadata is nullptr");

    int32_t err = exifMetadata->GetValue(PHOTO_DATA_IMAGE_ORIENTATION, orientationKey);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Get exif rotate value failed, err:%{public}d", err);
    return E_OK;
}

int32_t MediaImageFrameWorkUtils::GetExifRotate(const std::string &path, int32_t &exifRotate)
{
    uint32_t err = 0;
    SourceOptions opts;
    unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(path, opts, err);
    CHECK_AND_RETURN_RET_LOG(err == 0 && imageSource != nullptr,
        E_ERR, "CreateImageSource failed, error:%{public}u", err);
    return GetExifRotate(imageSource, exifRotate);
}

bool MediaImageFrameWorkUtils::FlipAndRotatePixelMap(PixelMap &pixelMap, int32_t exifRotate)
{
    FlipAndRotateInfo info;
    CHECK_AND_RETURN_RET_LOG(ExifRotateUtils::GetFlipAndRotateInfo(exifRotate, info),
        false, "GetFlipAndRotateInfo failed, exifRotate:%{public}d", exifRotate);
    return FlipAndRotatePixelMap(pixelMap, info);
}

bool MediaImageFrameWorkUtils::FlipAndRotatePixelMap(PixelMap &pixelMap, const FlipAndRotateInfo &info)
{
    if (info.isLeftAndRightFlip || info.isUpAndDownFlip) {
        pixelMap.flip(info.isLeftAndRightFlip, info.isUpAndDownFlip);
    }

    if (info.orientation != 0) {
        PostProc::RotateInRectangularSteps(pixelMap, static_cast<float>(info.orientation), true);
    }
    return true;
}

HdrMode MediaImageFrameWorkUtils::ConvertImageHdrTypeToHdrMode(ImageHdrType hdrType)
{
    if (hdrMap.find(hdrType) == hdrMap.end()) {
        return HdrMode::DEFAULT;
    }
    return hdrMap.at(hdrType);
}

int32_t MediaImageFrameWorkUtils::ParseCoverOffsetValue(const MetadataValue &value, double &offsetMs)
{
    // offset 固定从 doubleArrayValue 取（image_framework 不填 type，stringValue 不承载该值），保留符号
    CHECK_AND_RETURN_RET_LOG(!value.doubleArrayValue.empty(), E_INVALID_VALUES,
        "cover offset double array is empty");
    CHECK_AND_RETURN_RET_LOG(std::isfinite(value.doubleArrayValue[0]), E_INVALID_VALUES,
        "cover offset double is not finite");
    offsetMs = value.doubleArrayValue[0];
    return E_OK;
}

int32_t MediaImageFrameWorkUtils::GetCoverOffsetFromImage(const std::string &path, double &offsetMs)
{
    offsetMs = 0.0;
    CHECK_AND_RETURN_RET_LOG(!path.empty(), E_INVALID_VALUES, "cover offset path is empty");
    uint32_t err = 0;
    SourceOptions opts;
    std::unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(path, opts, err);
    CHECK_AND_RETURN_RET_LOG(err == E_OK && imageSource != nullptr, E_NO_SUCH_FILE,
        "CreateImageSource failed, path:%{private}s, err:%{public}u", path.c_str(), err);

    MetadataValue value;
    uint32_t ret = imageSource->GetImagePropertyByType(COVER_OFFSET_IMAGE_INDEX,
        PHOTO_DATA_IMAGE_COVER_OFFSET, value);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_INVALID_VALUES,
        "GetImagePropertyByType failed, key:%{public}s, ret:%{public}u",
        PHOTO_DATA_IMAGE_COVER_OFFSET.c_str(), ret);
    return ParseCoverOffsetValue(value, offsetMs);
}
} // namespace Media
} // namespace OHOS