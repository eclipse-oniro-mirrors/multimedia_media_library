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

#include "encoder.h"

#include "medialibrary_tracer.h"
#include "media_log.h"

namespace OHOS {
namespace Media {

constexpr uint32_t IMAGE_FRAMEWORK_SUCCESS = 0;

bool ThumbnailEncoder::EncodeParamToPackOption(const EncodeParam &param, PackOption &option)
{
    switch (param.format) {
        case EncodeFormat::JPEG:
            option.format = "image/jpeg";
            option.quality = static_cast<uint8_t>(param.quality);
            option.desiredDynamicRange = param.desiredDynamicRange;
            break;
        case EncodeFormat::ASTC_4_4:
            option.format = "image/astc/4*4";
            option.quality = static_cast<uint8_t>(param.quality);
            option.desiredDynamicRange = param.desiredDynamicRange;
            option.astcPackingOption = { .enableGPUEncode = true };
            break;
        case EncodeFormat::ASTC_6_6:
            option.format = "image/sdr_astc_6x6";
            option.quality = static_cast<uint8_t>(param.quality);
            option.desiredDynamicRange = param.desiredDynamicRange;
            option.astcPackingOption = { .enableGPUEncode = true };
            break;
        default:
            MEDIA_ERR_LOG("Encode format not supported");
            return false;
    }

    return true;
}

bool ThumbnailEncoder::Encode(const std::shared_ptr<PixelMap> &source, std::vector<uint8_t> &output,
    const EncodeParam &param)
{
    CHECK_AND_RETURN_RET_LOG(source != nullptr, false, "Encode source is nullptr");

    PackOption option;
    CHECK_AND_RETURN_RET_LOG(EncodeParamToPackOption(param, option), false, "EncodeParamToPackOption failed");

    output.resize(std::max(source->GetByteCount(), MIN_COMPRESS_BUF_SIZE));

    MediaLibraryTracer tracer;
    tracer.Start("ThumbnailEncoder::Encode StartPacking");
    ImagePacker imagePacker;
    uint32_t err = imagePacker.StartPacking(output.data(), output.size(), option);
    tracer.Finish();
    CHECK_AND_RETURN_RET_LOG(err == IMAGE_FRAMEWORK_SUCCESS, false,
        "ThumbnailEncoder::Encode StartPacking failed %{public}d", err);

    tracer.Start("ThumbnailEncoder::Encode AddImage");
    err = imagePacker.AddImage(*source);
    tracer.Finish();
    CHECK_AND_RETURN_RET_LOG(err == IMAGE_FRAMEWORK_SUCCESS, false,
        "ThumbnailEncoder::Encode AddImage failed %{public}d", err);

    tracer.Start("ThumbnailEncoder::Encode FinalizePacking");
    int64_t packedSize = 0;
    err = imagePacker.FinalizePacking(packedSize);
    tracer.Finish();
    CHECK_AND_RETURN_RET_LOG(err == IMAGE_FRAMEWORK_SUCCESS, false,
        "ThumbnailEncoder::Encode FinalizePacking failed %{public}d", err);

    output.resize(packedSize);
    return true;
}
} // namespace Media
} // namespace OHOS
