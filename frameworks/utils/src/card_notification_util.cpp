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

#define MLOG_TAG "CardNotification"

#include "card_notification_util.h"

#include <memory>
#include <unistd.h>

#include "common_event_manager.h"
#include "common_event_subscribe_info.h"
#include "common_event_subscriber.h"
#include "common_event_support.h"
#include "media_log.h"
#include "os_account_manager.h"
#include "parameter.h"
#include "want.h"

#ifdef HAS_NOTIFICATION_PART
#include "ans_notification_helper.h"
#include "notification_bundle_option.h"
#include "notification_constant.h"
#include "notification_request.h"
#include "want_agent_helper.h"
#include "want_agent_info.h"
#endif

namespace OHOS {
namespace Media {
namespace {
#ifdef HAS_NOTIFICATION_PART
void AddActionButton(OHOS::Notification::NotificationRequest &request,
    const std::string &buttonName, const std::string &eventAction, const std::string &bundleName)
{
    auto want = std::make_shared<AAFwk::Want>();
    // 对HAP调用方校验wantSenderInfo.bundleName必须等于调用方包名，缺失时GetWantSender直接拒绝
    want->SetBundle(bundleName);
    want->SetAction(eventAction);
    std::vector<std::shared_ptr<AAFwk::Want>> wants;
    wants.push_back(want);
    std::vector<AbilityRuntime::WantAgent::WantAgentConstant::Flags> flags;
    flags.push_back(AbilityRuntime::WantAgent::WantAgentConstant::Flags::CONSTANT_FLAG);
    AbilityRuntime::WantAgent::WantAgentInfo wantAgentInfo(0,
        AbilityRuntime::WantAgent::WantAgentConstant::OperationType::SEND_COMMON_EVENT, flags, wants, nullptr);
    auto wantAgent = AbilityRuntime::WantAgent::WantAgentHelper::GetWantAgent(wantAgentInfo);
    CHECK_AND_RETURN_LOG(wantAgent != nullptr, "GetWantAgent failed for action button");
    request.SetWantAgent(wantAgent);
    auto actionButton = OHOS::Notification::NotificationActionButton::Create(nullptr, buttonName, wantAgent);
    CHECK_AND_RETURN_LOG(actionButton != nullptr, "Create action button failed");
    request.AddActionButton(actionButton);
}

// HAP进程请求级横幅位（SA_SELF_BANNER_FLAG）仅对原生SA进程生效，媒体库HAP需打开bundle级
// 槽位横幅开关（与系统设置"通知管理-横幅"同一持久化状态）。
// stage模型应用的通知开关默认关闭（ANS对无偏好记录的stage应用按默认关处理），发布前需先打开
// 本bundle"允许通知"开关，否则PublishNotification返回ERR_ANS_NOT_ALLOWED。
// 开关与槽位接口均要求调用方为系统应用并持有ohos.permission.NOTIFICATION_CONTROLLER；
// 权限未授予时本调用失败，卡片回落通知中心普通展示
void EnableBannerSlotAsBundle(const std::string &bundleName)
{
    OHOS::Notification::NotificationBundleOption bundleOption(bundleName,
        static_cast<int32_t>(getuid()));
    std::string deviceId = "";
    auto ret = AnsNotificationHelper::SetNotificationsEnabledForSpecifiedBundle(
        bundleOption, deviceId, true);
    MEDIA_INFO_LOG("Set notifications enabled for bundle, ret: %{public}d", ret);
    ret = AnsNotificationHelper::SetNotificationSlotFlagsAsBundle(
        bundleOption, OHOS::Notification::NotificationConstant::ReminderFlag::BANNER_FLAG);
    MEDIA_INFO_LOG("Set banner slot flags as bundle, ret: %{public}d", ret);
}
#endif
} // namespace

std::mutex CardNotificationUtil::clickHandlerMutex_;
std::unordered_map<std::string, std::function<void()>> CardNotificationUtil::clickHandlers_;

#ifdef HAS_NOTIFICATION_PART
std::mutex CardNotificationUtil::subscribeMutex_;
std::unordered_map<std::string, bool> CardNotificationUtil::subscribedActions_;

// LCOV_EXCL_START
class CardNotificationUtil::CardEventSubscriber : public EventFwk::CommonEventSubscriber {
public:
    explicit CardEventSubscriber(const EventFwk::CommonEventSubscribeInfo &subscriberInfo)
        : EventFwk::CommonEventSubscriber(subscriberInfo) {}
    ~CardEventSubscriber() override = default;

    void OnReceiveEvent(const EventFwk::CommonEventData &eventData) override
    {
        std::string action = eventData.GetWant().GetAction();
        MEDIA_INFO_LOG("CardEventSubscriber receive event");
        std::function<void()> handler;
        {
            std::lock_guard<std::mutex> lock(clickHandlerMutex_);
            auto it = clickHandlers_.find(action);
            if (it == clickHandlers_.end()) {
                return;
            }
            handler = it->second;
        }
        if (handler) {
            handler();
        }
    }
};
// LCOV_EXCL_STOP

void CardNotificationUtil::SubscribeCardEvent(const std::string &action)
{
    if (action.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(subscribeMutex_);
    auto it = subscribedActions_.find(action);
    if (it != subscribedActions_.end() && it->second) {
        return;
    }
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(action);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    subscribeInfo.SetPublisherUid(getuid());
    auto subscriber = std::make_shared<CardEventSubscriber>(subscribeInfo);
    CHECK_AND_RETURN_LOG(subscriber != nullptr, "Create CardEventSubscriber failed");
    bool ret = EventFwk::CommonEventManager::SubscribeCommonEvent(subscriber);
    CHECK_AND_RETURN_LOG(ret, "SubscribeCommonEvent for card event failed");
    subscribedActions_[action] = true;
    MEDIA_INFO_LOG("SubscribeCardEvent success");
}
#endif

void CardNotificationUtil::PublishCard(const CardConfig &config)
{
#ifdef HAS_NOTIFICATION_PART
    if (!config.buttonText.empty()) {
        SubscribeCardEvent(config.buttonEventAction);
    }
    auto normalContent = std::make_shared<OHOS::Notification::NotificationNormalContent>();
    CHECK_AND_RETURN_LOG(normalContent != nullptr, "Notification normal content is null");
    normalContent->SetTitle(config.title);
    normalContent->SetText(config.text);
    auto content = std::make_shared<OHOS::Notification::NotificationContent>(normalContent);
    CHECK_AND_RETURN_LOG(content != nullptr, "Notification content is null");

    OHOS::Notification::NotificationRequest request;
    request.SetCreatorUid(getuid());
    int32_t creatorUserId = 0;
    AccountSA::OsAccountManager::GetOsAccountLocalIdFromUid(getuid(), creatorUserId);
    request.SetCreatorUserId(creatorUserId);
    request.SetCreatorPid(getpid());
    request.SetTapDismissed(false);
    request.SetAutoDeletedTime(OHOS::Notification::NotificationConstant::INVALID_AUTO_DELETE_TIME);
    request.SetSlotType(OHOS::Notification::NotificationConstant::SlotType::SOCIAL_COMMUNICATION);
    request.SetContent(content);
    request.SetNotificationId(config.notificationId);
    if (!config.buttonText.empty()) {
        AddActionButton(request, config.buttonText, config.buttonEventAction, config.bundleName);
    }

    // 横幅形态：发布前打开bundle级槽位横幅开关；设置失败（如权限未授予）时按槽位默认
    // 提醒方式展示（通知中心+状态栏），不影响通知本身发布
    EnableBannerSlotAsBundle(config.bundleName);
    auto ret = AnsNotificationHelper::PublishNotification(request);
    MEDIA_INFO_LOG("Publish card notification, ret: %{public}d", ret);
    return;
#else
    MEDIA_INFO_LOG("Notification part unavailable, skip card");
    return;
#endif
}

void CardNotificationUtil::CancelCard(int32_t notificationId)
{
#ifdef HAS_NOTIFICATION_PART
    auto ret = AnsNotificationHelper::CancelNotification(notificationId);
    MEDIA_INFO_LOG("Cancel card notification, ret: %{public}d", ret);
#else
    MEDIA_INFO_LOG("Notification part unavailable, card not shown");
#endif
}

void CardNotificationUtil::RegisterButtonClickHandler(const std::string &action,
    const std::function<void()> &handler)
{
    std::lock_guard<std::mutex> lock(clickHandlerMutex_);
    clickHandlers_[action] = handler;
}

} // namespace Media
} // namespace OHOS