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

#ifndef OHOS_MEDIA_REBUILD_NOTIFY_INFO_H
#define OHOS_MEDIA_REBUILD_NOTIFY_INFO_H

#include <cstdint>
#include <string>
#include "media_change_info.h"

namespace OHOS::Media::Notification {
// Preserve the wire ID used by the rebuild progress sender and receiver.
constexpr NotifyUriType REBUILD_PROGRESS_URI = static_cast<NotifyUriType>(17);
static_assert(NotifyUriType::SHARE_PHOTO_ALBUM_URI < REBUILD_PROGRESS_URI, "NotifyUriType range conflict");

enum class RebuildState : int32_t {
    IDLE = 0,
    REBUILDING = 1,
    CHECKING = 2,
    IMPORTING = 3,
    COMPLETED = 4,
    FAILED = 5,
};

class RebuildProgressData {
public:
    std::string progressJson;

    bool WriteToParcel(Parcel &parcel) const
    {
        return parcel.WriteUint16(static_cast<uint16_t>(REBUILD_PROGRESS_URI)) &&
            parcel.WriteString(progressJson);
    }

    bool Unmarshalling(Parcel &parcel)
    {
        uint16_t type = 0;
        return parcel.ReadUint16(type) && type == static_cast<uint16_t>(REBUILD_PROGRESS_URI) &&
            parcel.ReadString(progressJson);
    }
};

} // namespace OHOS::Media::Notification
#endif
