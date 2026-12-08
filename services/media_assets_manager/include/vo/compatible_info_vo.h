/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIA_ASSETS_MANAGER_COMPATIBLE_INFO_H
#define OHOS_MEDIA_ASSETS_MANAGER_COMPATIBLE_INFO_H

#include <string>

#include "i_media_parcelable.h"
#include "datashare_result_set.h"

namespace OHOS::Media {
class SetCompatibleInfoReqBody : public IPC::IMediaParcelable {
public:
    std::string bundleName;
    bool supportedHighResolution;
    std::vector<std::string> supportedMimeTypes;

public:  // functions of Parcelable.
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};

class GetCompatibleInfoReqBody : IPC::IMediaParcelable {
public:
    std::string bundleName;
public:
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};

class GetCompatibleInfoRespBody : IPC::IMediaParcelable {
public:
    std::string bundleName;
    bool supportedHighResolution;
    std::vector<std::string> supportedMimeTypes;

public:
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};

class GetTranscodeCheckInfoReqBody : IPC::IMediaParcelable {
public:
    std::string bundleName;
public:
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};

class GetTranscodeCheckInfoRespBody : IPC::IMediaParcelable {
public:
    std::string bundleName;
    bool supportedHighResolution;
    std::vector<std::string> supportedMimeTypes;
    int32_t preferredCompatibleMode = 0;
    // 子弹时间 4D：调用方是否支持 4D（false=需兜底，查询字段替换生效）
    bool supportedLivePhoto4d = false;

public:
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};
} // namespace OHOS::Media
#endif // OHOS_MEDIA_ASSETS_MANAGER_GET_RESULT_SET_FROM_DB_VO_H