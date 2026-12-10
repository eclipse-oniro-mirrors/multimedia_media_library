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

#ifndef OHOS_MEDIALIBRARY_CARD_NOTIFICATION_UTIL_H
#define OHOS_MEDIALIBRARY_CARD_NOTIFICATION_UTIL_H

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>

namespace OHOS {
namespace Media {

class CardNotificationUtil {
public:
    /**
     * 卡片通知配置：业务场景只负责定制卡片展示内容、按钮文案和事件关联，
     * 通知请求构建、横幅槽位开关、按钮 WantAgent 与点击事件分发均由本类封装。
     */
    struct CardConfig {
        // 通知唯一标识，取消和去重均依赖该 id
        int32_t notificationId = 0;
        // 卡片标题
        std::string title;
        // 卡片正文
        std::string text;
        // 按钮文案，为空串时卡片不添加操作按钮
        std::string buttonText;
        // 按钮点击后经 WantAgent 发送的公共事件 action，仅当 buttonText 非空时生效
        std::string buttonEventAction;
        // 构造 WantAgent 与打开横幅槽位开关使用的 bundle 名
        std::string bundleName;
    };

    // 发布或更新卡片通知（同一 notificationId 重复调用视为更新，失败不重试）
    static void PublishCard(const CardConfig &config);

    // 取消卡片通知（未发布过时为幂等空操作）
    static void CancelCard(int32_t notificationId);

    // 注册按钮点击处理回调；同 action 重复注册时仅保留最新回调
    static void RegisterButtonClickHandler(const std::string &action,
        const std::function<void()> &handler);

private:
#ifdef HAS_NOTIFICATION_PART
    // 专用订阅者：只接收本进程发布的按钮点击事件，避免第三方伪造
    class CardEventSubscriber;

    // 为指定按钮事件 action 订阅一次（幂等，重复调用不重复订阅）
    static void SubscribeCardEvent(const std::string &action);
#endif

    CardNotificationUtil() = default;
    ~CardNotificationUtil() = default;

    static std::mutex clickHandlerMutex_;
    static std::unordered_map<std::string, std::function<void()>> clickHandlers_;
#ifdef HAS_NOTIFICATION_PART
    static std::mutex subscribeMutex_;
    static std::unordered_map<std::string, bool> subscribedActions_;
#endif
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIALIBRARY_CARD_NOTIFICATION_UTIL_H