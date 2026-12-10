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

// ANS（Advanced Notification Service）通知能力桥接接口。
// 媒体库自身存在同名头 notification_helper.h（interfaces/inner_api/media_library_helper/include），
// 在普通业务编译单元中直接 include "notification_helper.h" 会被该同名头遮蔽，无法触达 ANS 头文件。
// 为避免在源码中出现跨目录相对路径引用，本头文件只暴露基于前向声明的最小接口；
// ANS 头文件的引入与实现统一收拢到 ans_notification_helper.cpp，由 BUILD.gn 中的
// media_ans_notification_helper 编译单元通过 external_deps 提供 ANS 头文件目录。
// 业务代码统一经 AnsNotificationHelper:: 调用，受 HAS_NOTIFICATION_PART 编译开关保护。
#ifndef FRAMEWORKS_UTILS_INCLUDE_ANS_NOTIFICATION_HELPER_H
#define FRAMEWORKS_UTILS_INCLUDE_ANS_NOTIFICATION_HELPER_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace Notification {
class NotificationBundleOption;
class NotificationRequest;
} // namespace Notification

namespace Media {

class AnsNotificationHelper {
public:
    // 发布或更新通知（同一 notificationId 重复调用视为更新），返回 ANS 错误码
    static int32_t PublishNotification(const Notification::NotificationRequest &request);

    // 取消指定 notificationId 的通知，返回 ANS 错误码
    static int32_t CancelNotification(int32_t notificationId);

    // 设置指定 bundle 的槽位提醒标志（如横幅 BANNER_FLAG），返回 ANS 错误码
    static int32_t SetNotificationSlotFlagsAsBundle(
        const Notification::NotificationBundleOption &bundleOption, uint32_t slotFlags);

    // 设置指定 bundle 是否允许通知（stage 模型应用默认关闭，发布前需先打开），返回 ANS 错误码
    static int32_t SetNotificationsEnabledForSpecifiedBundle(
        const Notification::NotificationBundleOption &bundleOption, std::string &deviceId, bool enabled);
};

} // namespace Media
} // namespace OHOS

#endif // FRAMEWORKS_UTILS_INCLUDE_ANS_NOTIFICATION_HELPER_H
