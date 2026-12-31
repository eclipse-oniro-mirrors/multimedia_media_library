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

#ifndef OHOS_MEDIA_CLOUD_SYNC_UPDATE_STORAGE_PATH_VO_H
#define OHOS_MEDIA_CLOUD_SYNC_UPDATE_STORAGE_PATH_VO_H

#include <string>
#include <sstream>

#include "i_media_parcelable.h"
#include "cloud_media_define.h"
#include "cloud_lake_info.h"

namespace OHOS::Media::CloudSync {
class EXPORT UpdateStoragePathReqBody : public IPC::IMediaParcelable {
public:
    std::string cloudId;
    AdditionFileInfo info;

public:  // functions of Parcelable.
    virtual ~UpdateStoragePathReqBody() = default;
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;

public:  // basic functions
    std::string ToString() const;
};
}  // namespace OHOS::Media::CloudSync
#endif  // OHOS_MEDIA_CLOUD_SYNC_UPDATE_STORAGE_PATH_VO_H
