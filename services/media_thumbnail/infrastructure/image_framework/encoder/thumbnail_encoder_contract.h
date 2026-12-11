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

// 编码模块提供的通用契约
#ifndef SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_IMAGE_FRAMEWORK_ENCODER_THUMBNAIL_ENCODER_CONTRACT_H
#define SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_IMAGE_FRAMEWORK_ENCODER_THUMBNAIL_ENCODER_CONTRACT_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "pixel_map.h"
#include "thumbnail_const.h"

namespace OHOS {
namespace Media {

enum class EncodeFormat {
    JPEG,
    ASTC_4_4,
    ASTC_6_6,
};

struct EncodeParam {
    EncodeFormat format;
    ThumbnailQuality quality;
    EncodeDynamicRange desiredDynamicRange = EncodeDynamicRange::SDR;
};

class ThumbnailEncoderContract {
public:
    virtual ~ThumbnailEncoderContract() = default;

    virtual bool Encode(const std::shared_ptr<PixelMap> &source, std::vector<uint8_t> &output,
        const EncodeParam &param) = 0;
};

} // namespace Media
} // namespace OHOS

#endif // SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_IMAGE_FRAMEWORK_ENCODER_THUMBNAIL_ENCODER_CONTRACT_H
