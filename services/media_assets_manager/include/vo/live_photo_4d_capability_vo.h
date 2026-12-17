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

#ifndef OHOS_MEDIA_ASSETS_MANAGER_LIVE_PHOTO_4D_CAPABILITY_VO_H
#define OHOS_MEDIA_ASSETS_MANAGER_LIVE_PHOTO_4D_CAPABILITY_VO_H

#include <string>

#include "i_media_parcelable.h"

namespace OHOS::Media {
/**
 * @brief 子弹时间 4D 能力查询请求体
 * 入参：bundleName 应用包名
 */
class GetLivePhoto4dCapabilityReqBody : public IPC::IMediaParcelable {
public:
    std::string bundleName;

public:
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};

/**
 * @brief 子弹时间 4D 能力查询响应体
 * 出参：
 * - isGlobalActive：是否全场景生效，首次上库为 false
 * - supportedLivePhoto4d：是否支持子弹时间
 */
class GetLivePhoto4dCapabilityRespBody : public IPC::IMediaParcelable {
public:
    bool isGlobalActive = false;
    bool supportedLivePhoto4d = false;

public:
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};
} // namespace OHOS::Media
#endif // OHOS_MEDIA_ASSETS_MANAGER_LIVE_PHOTO_4D_CAPABILITY_VO_H
