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

#ifndef SERVICES_MEDIA_THUMBNAIL_INCLUDE_THUMBNAIL_POWER_NOTIFICATION_HELPER_H
#define SERVICES_MEDIA_THUMBNAIL_INCLUDE_THUMBNAIL_POWER_NOTIFICATION_HELPER_H

#include <atomic>

namespace OHOS {
namespace Media {

// 文管大批量导入生成缩略图的功耗提示卡片（横幅通知+按钮；发布前打开bundle级槽位横幅开关，
// 权限未授予时回落通知中心/状态栏普通展示，详见 OPEN_QUESTIONS.md Q1）。
// 以进程内单例形式统一卡片发布入口：内部维护"卡片是否已展示"状态，
// 防止并发发布导致多个卡片同时弹出；业务侧每个导入会话仍按各自阈值逻辑触发。
class ThumbnailPowerNotificationHelper {
public:
    static ThumbnailPowerNotificationHelper &GetInstance();

    // 发布功耗提示卡片；若当前已有卡片在展示或本会话已发布过则直接跳过（失败不重试）
    void Publish();

    // 取消功耗提示卡片并复位展示状态（未发布过时为幂等空操作）
    void Cancel();

private:
    ThumbnailPowerNotificationHelper() = default;
    ~ThumbnailPowerNotificationHelper() = default;
    ThumbnailPowerNotificationHelper(const ThumbnailPowerNotificationHelper &) = delete;
    ThumbnailPowerNotificationHelper &operator=(const ThumbnailPowerNotificationHelper &) = delete;

    // 卡片是否已展示：Publish 时原子抢占防止重复发布，Cancel 时复位
    std::atomic<bool> isCardShown_ { false };
};

} // namespace Media
} // namespace OHOS

#endif // SERVICES_MEDIA_THUMBNAIL_INCLUDE_THUMBNAIL_POWER_NOTIFICATION_HELPER_H
