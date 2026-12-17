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

#define MLOG_TAG "MediaLivePhoto4dCapabilityVo"

#include "live_photo_4d_capability_vo.h"

namespace OHOS::Media {
bool GetLivePhoto4dCapabilityReqBody::Unmarshalling(MessageParcel &parcel)
{
    if (!parcel.ReadString(this->bundleName)) {
        return false;
    }
    return true;
}

bool GetLivePhoto4dCapabilityReqBody::Marshalling(MessageParcel &parcel) const
{
    if (!parcel.WriteString(this->bundleName)) {
        return false;
    }
    return true;
}

bool GetLivePhoto4dCapabilityRespBody::Unmarshalling(MessageParcel &parcel)
{
    if (!parcel.ReadBool(this->isGlobalActive)) {
        return false;
    }
    if (!parcel.ReadBool(this->supportedLivePhoto4d)) {
        return false;
    }
    return true;
}

bool GetLivePhoto4dCapabilityRespBody::Marshalling(MessageParcel &parcel) const
{
    if (!parcel.WriteBool(this->isGlobalActive)) {
        return false;
    }
    if (!parcel.WriteBool(this->supportedLivePhoto4d)) {
        return false;
    }
    return true;
}
} // namespace OHOS::Media
