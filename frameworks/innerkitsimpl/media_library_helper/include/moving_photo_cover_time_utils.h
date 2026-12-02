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

#ifndef FRAMEWORKS_INNERKITSIMPL_MEDIA_LIBRARY_INCLUDE_MOVING_PHOTO_COVER_TIME_UTILS_H
#define FRAMEWORKS_INNERKITSIMPL_MEDIA_LIBRARY_INCLUDE_MOVING_PHOTO_COVER_TIME_UTILS_H

#include <string>

namespace OHOS {
namespace Media {
#define EXPORT __attribute__ ((visibility ("default")))

class EXPORT MovingPhotoCoverTimeUtils {
public:
    MovingPhotoCoverTimeUtils() = delete;
    ~MovingPhotoCoverTimeUtils() = delete;

    /**
     * @brief 重封装动图视频并写入新的 com.openharmony.covertime。
     *        既有自定义元数据（customInfo）全量透传，仅覆盖 covertime。
     *        成功时用临时文件 rename 替换原视频；失败时原视频保持不变。
     */
    static int32_t RewriteCoverTime(const std::string &videoPath, float newCoverTimeMs);
};
} // namespace Media
} // namespace OHOS

#endif // FRAMEWORKS_INNERKITSIMPL_MEDIA_LIBRARY_INCLUDE_MOVING_PHOTO_COVER_TIME_UTILS_H
