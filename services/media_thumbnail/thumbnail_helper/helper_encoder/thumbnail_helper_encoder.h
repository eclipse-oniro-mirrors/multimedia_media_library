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

#ifndef SERVICES_MEDIA_THUMBNAIL_THUMBNAIL_HELPER_HELPER_ENCODER_THUMBNAIL_HELPER_ENCODER_H
#define SERVICES_MEDIA_THUMBNAIL_THUMBNAIL_HELPER_HELPER_ENCODER_THUMBNAIL_HELPER_ENCODER_H

#include <memory>
#include <vector>

#include "pixel_map.h"
#include "thumbnail_encoder_contract.h"

namespace OHOS {
namespace Media {

class ThumbnailHelperEncoder {
public:
    explicit ThumbnailHelperEncoder(std::shared_ptr<ThumbnailEncoderContract> encoder);
    ~ThumbnailHelperEncoder() = default;

    bool EncodeToDayViewThumbJpg(const std::shared_ptr<PixelMap> &source,
        std::vector<uint8_t> &output);

    bool EncodeToDayViewThumbAstc(const std::shared_ptr<PixelMap> &source,
        std::vector<uint8_t> &output);

    bool EncodeToDayViewThumbAstc6_6(const std::shared_ptr<PixelMap> &source,
        std::vector<uint8_t> &output);

    bool EncodeToMonthViewThumbAstc(const std::shared_ptr<PixelMap> &source,
        std::vector<uint8_t> &output);

    bool EncodeToYearViewThumbAstc(const std::shared_ptr<PixelMap> &source,
        std::vector<uint8_t> &output);

private:
    // 通用编码实现：判空与错误日志单点维护，各意图接口以 EncodeParam 差异化委托
    bool EncodeWithParam(const std::shared_ptr<PixelMap> &source,
        std::vector<uint8_t> &output, const EncodeParam &param);

    std::shared_ptr<ThumbnailEncoderContract> encoder_;
};

} // namespace Media
} // namespace OHOS

#endif // SERVICES_MEDIA_THUMBNAIL_THUMBNAIL_HELPER_HELPER_ENCODER_THUMBNAIL_HELPER_ENCODER_H
