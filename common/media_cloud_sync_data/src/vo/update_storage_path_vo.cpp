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

#define MLOG_TAG "Media_Cloud_Vo"

#include "update_storage_path_vo.h"

#include <sstream>

#include "media_itypes_utils.h"
#include "media_log.h"

namespace OHOS::Media::CloudSync {
bool UpdateStoragePathReqBody::Unmarshalling(MessageParcel &parcel)
{
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->cloudId), false, "cloudId");
    CHECK_AND_RETURN_RET_LOG(AdditionFileInfo::Unmarshalling(this->info, parcel), false, "info");
    return true;
}

bool UpdateStoragePathReqBody::Marshalling(MessageParcel &parcel) const
{
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->cloudId), false, "cloudId");
    CHECK_AND_RETURN_RET_LOG(AdditionFileInfo::Marshalling(this->info, parcel), false, "info");
    return true;
}

std::string UpdateStoragePathReqBody::ToString() const
{
    std::stringstream ss;
    ss << "{\"cloudId\": \"" << this->cloudId << "\", "
       << "\"isUpdate\": " << this->info.isUpdate << "}";
    return ss.str();
}
}  // namespace OHOS::Media::CloudSync
