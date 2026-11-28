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

#include "thumbnail_helper_encoder.h"

#include "media_log.h"

namespace OHOS {
namespace Media {

ThumbnailHelperEncoder::ThumbnailHelperEncoder(std::shared_ptr<ThumbnailEncoderContract> encoder)
    : encoder_(encoder)
{
}

bool ThumbnailHelperEncoder::EncodeWithParam(const std::shared_ptr<PixelMap> &source,
    std::vector<uint8_t> &output, const EncodeParam &param)
{
    CHECK_AND_RETURN_RET_LOG(source != nullptr, false, "source is nullptr");
    CHECK_AND_RETURN_RET_LOG(encoder_ != nullptr, false, "encoder_ is nullptr");
    CHECK_AND_RETURN_RET_LOG(encoder_->Encode(source, output, param),
        false, "Thumbnail encoder contract: Encode failed");
    return true;
}

bool ThumbnailHelperEncoder::EncodeToDayViewThumbJpg(const std::shared_ptr<PixelMap> &source,
    std::vector<uint8_t> &output)
{
    return EncodeWithParam(source, output, { EncodeFormat::JPEG, ThumbnailQuality::DEFAULT });
}

bool ThumbnailHelperEncoder::EncodeToDayViewThumbAstc(const std::shared_ptr<PixelMap> &source,
    std::vector<uint8_t> &output)
{
    return EncodeWithParam(source, output, { EncodeFormat::ASTC_4_4,
        ThumbnailQuality::ASTC_LOW_QUALITY });
}

bool ThumbnailHelperEncoder::EncodeToDayViewThumbAstc6_6(const std::shared_ptr<PixelMap> &source,
    std::vector<uint8_t> &output)
{
    return EncodeWithParam(source, output, { EncodeFormat::ASTC_6_6,
        ThumbnailQuality::ASTC_6_6_QUALITY });
}

bool ThumbnailHelperEncoder::EncodeToMonthViewThumbAstc(const std::shared_ptr<PixelMap> &source,
    std::vector<uint8_t> &output)
{
    return EncodeWithParam(source, output, { EncodeFormat::ASTC_4_4,
        ThumbnailQuality::ASTC_LOW_QUALITY });
}

bool ThumbnailHelperEncoder::EncodeToYearViewThumbAstc(const std::shared_ptr<PixelMap> &source,
    std::vector<uint8_t> &output)
{
    return EncodeWithParam(source, output, { EncodeFormat::ASTC_4_4,
        ThumbnailQuality::ASTC_LOW_QUALITY });
}

} // namespace Media
} // namespace OHOS
