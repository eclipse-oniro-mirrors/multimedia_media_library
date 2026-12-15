/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIA_NOTIFY_NEW_H
#define OHOS_MEDIA_NOTIFY_NEW_H

#include <string>
#include <mutex>

#include "notify_info_inner.h"
#include "user_define_notify_info.h"

namespace OHOS {
namespace Media {
namespace Notification {
#define EXPORT __attribute__ ((visibility ("default")))
class MediaLibraryNotifyNew {
public:
    EXPORT MediaLibraryNotifyNew();
    EXPORT ~MediaLibraryNotifyNew();
    EXPORT static void NotifyInner(NotifyInfoInner notifyInfoInner);
    EXPORT static void UpdateItem(NotifyInfoInner notifyInfoInner);
    EXPORT static void AddItem(NotifyInfoInner &notifyInfoInner);
    EXPORT static void DeleteItem(NotifyInfoInner notifyInfoInner);
    EXPORT static void AddAlbum(const std::string &albumId);
    EXPORT static void AddUserDefineItem(const UserDefineNotifyInfo &notifyInfoInner);
    EXPORT static int32_t AddRebuildProgressItem(const std::string &progressJson);
    EXPORT static std::string GetRebuildAvailabilityReason();
    EXPORT static void AddDbAvailabilityItem(const std::string& status, const std::string& reason);
};
} // namespace Notification
} // namespace Media
} // namespace OHOS

#endif  // OHOS_MEDIA_NOTIFY_NEW_H