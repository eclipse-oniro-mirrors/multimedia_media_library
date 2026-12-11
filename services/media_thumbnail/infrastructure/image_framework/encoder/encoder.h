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

#ifndef SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_IMAGE_FRAMEWORK_ENCODER_ENCODER_H
#define SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_IMAGE_FRAMEWORK_ENCODER_ENCODER_H

#include "image_packer.h"
#include "thumbnail_encoder_contract.h"

namespace OHOS {
namespace Media {

class ThumbnailEncoder : public ThumbnailEncoderContract {
public:
    ThumbnailEncoder() = default;
    ~ThumbnailEncoder() override = default;

    bool Encode(const std::shared_ptr<PixelMap> &source, std::vector<uint8_t> &output,
        const EncodeParam &param) override;

private:
    bool EncodeParamToPackOption(const EncodeParam &param, PackOption &option);
};

} // namespace Media
} // namespace OHOS

#endif // SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_IMAGE_FRAMEWORK_ENCODER_ENCODER_H
