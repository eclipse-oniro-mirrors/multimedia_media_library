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

#include "ans_notification_helper.h"

#ifdef HAS_NOTIFICATION_PART
#include "notification_bundle_option.h"
#include "notification_helper.h"
#include "notification_request.h"
#endif

namespace OHOS {
namespace Media {

int32_t AnsNotificationHelper::PublishNotification(const Notification::NotificationRequest &request)
{
#ifdef HAS_NOTIFICATION_PART
    return static_cast<int32_t>(Notification::NotificationHelper::PublishNotification(request));
#else
    return -1;
#endif
}

int32_t AnsNotificationHelper::CancelNotification(int32_t notificationId)
{
#ifdef HAS_NOTIFICATION_PART
    return static_cast<int32_t>(Notification::NotificationHelper::CancelNotification(notificationId));
#else
    return -1;
#endif
}

int32_t AnsNotificationHelper::SetNotificationSlotFlagsAsBundle(
    const Notification::NotificationBundleOption &bundleOption, uint32_t slotFlags)
{
#ifdef HAS_NOTIFICATION_PART
    return static_cast<int32_t>(
        Notification::NotificationHelper::SetNotificationSlotFlagsAsBundle(bundleOption, slotFlags));
#else
    return -1;
#endif
}

int32_t AnsNotificationHelper::SetNotificationsEnabledForSpecifiedBundle(
    const Notification::NotificationBundleOption &bundleOption, std::string &deviceId, bool enabled)
{
#ifdef HAS_NOTIFICATION_PART
    return static_cast<int32_t>(
        Notification::NotificationHelper::SetNotificationsEnabledForSpecifiedBundle(bundleOption, deviceId, enabled));
#else
    return -1;
#endif
}

} // namespace Media
} // namespace OHOS
