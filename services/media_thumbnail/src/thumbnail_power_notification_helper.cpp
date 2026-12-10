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

#define MLOG_TAG "ThumbPowerNotification"

#include "thumbnail_power_notification_helper.h"

#include <string>
#include "card_notification_util.h"
#include "file_manager_thumbnail_helper.h"
#include "locale_config.h"
#include "media_log.h"

namespace OHOS {
namespace Media {
namespace {
// LCOV_EXCL_START

// 发布通知的媒体库HAP包名，用于构造NotificationBundleOption设置bundle级槽位开关
const std::string MEDIALIB_DATA_BUNDLE_NAME = "com.ohos.medialibrary.medialibrarydata";

// 文管大批量导入生成缩略图的功耗提示卡片通知ID
constexpr int32_t THUMB_POWER_NOTIFICATION_ID = 106000;

// 卡片按钮点击后经 WantAgent 发送的公共事件，由媒体库进程内的专用订阅者处理
const std::string THUMB_CHARGING_OPTIMIZE_EVENT = "multimedia.medialibrary.THUMB_POWER_CHARGING_OPTIMIZE";

// 卡片占位文案：中文与英文兜底两套，发布时按系统语言选择；
// 产品定稿后替换为系统资源字符串（见项目根目录 OPEN_QUESTIONS.md Q2）
static void FillLocalizedCardStrings(CardNotificationUtil::CardConfig &config)
{
    std::string language = Global::I18n::LocaleConfig::GetSystemLanguage();
    bool isChinese = (language.compare(0, 2, "zh") == 0);
    if (isChinese) {
        config.title = "正在生成图片缩略图";
        config.text = "导入图片较多，生成缩略图可能增加耗电";
        config.buttonText = "充电时优化";
    } else {
        config.title = "Generating picture thumbnails";
        config.text = "A large number of pictures were imported. Thumbnail generation may increase power consumption.";
        config.buttonText = "Optimize While Charging";
    }
    MEDIA_DEBUG_LOG("Card language: %{public}s, system language: %{public}s",
        isChinese ? "zh" : "en", language.c_str());
}
// LCOV_EXCL_STOP
} // namespace

ThumbnailPowerNotificationHelper &ThumbnailPowerNotificationHelper::GetInstance()
{
    static ThumbnailPowerNotificationHelper instance;
    return instance;
}

void ThumbnailPowerNotificationHelper::Publish()
{
    // 原子抢占展示状态：已有卡片在展示或本会话已发布过则跳过，防止多个卡片同时弹出
    if (isCardShown_.exchange(true)) {
        MEDIA_INFO_LOG("Power card already shown, skip publish");
        return;
    }

    CardNotificationUtil::CardConfig config;
    FillLocalizedCardStrings(config);
    config.notificationId = THUMB_POWER_NOTIFICATION_ID;
    config.buttonEventAction = THUMB_CHARGING_OPTIMIZE_EVENT;
    config.bundleName = MEDIALIB_DATA_BUNDLE_NAME;
    CardNotificationUtil::RegisterButtonClickHandler(THUMB_CHARGING_OPTIMIZE_EVENT,
        []() { FileManagerThumbnailHelper::HandleChargingOptimizeClicked(); });
    CardNotificationUtil::PublishCard(config);
}

void ThumbnailPowerNotificationHelper::Cancel()
{
    isCardShown_.store(false);
    CardNotificationUtil::CancelCard(THUMB_POWER_NOTIFICATION_ID);
}

} // namespace Media
} // namespace OHOS
