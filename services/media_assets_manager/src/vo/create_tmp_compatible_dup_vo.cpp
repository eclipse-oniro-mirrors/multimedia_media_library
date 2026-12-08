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
#define MLOG_TAG "MediaCreatTmpCompatibleDupVo"

#include "create_tmp_compatible_dup_vo.h"

#include <sstream>
#include "itypes_util.h"

namespace OHOS {
namespace Media {
bool CreateTmpCompatibleDupReqBody::Unmarshalling(MessageParcel &parcel)
{
    return ITypesUtil::Unmarshal(parcel, fileId, path, hasCompatibleConfig,
        compatibleConfig.assetCompatible, compatibleConfig.supportedLivePhoto4d);
}

bool CreateTmpCompatibleDupReqBody::Marshalling(MessageParcel &parcel) const
{
    return ITypesUtil::Marshal(parcel, fileId, path, hasCompatibleConfig,
        compatibleConfig.assetCompatible, compatibleConfig.supportedLivePhoto4d);
}

std::string CreateTmpCompatibleDupReqBody::ToString() const
{
    std::stringstream ss;
    ss << "{"
        << "\"fileId\": \"" << std::to_string(this->fileId) << "\", "
        << "\"path\": \"" << this->path << "\", "
        << "\"hasCompatibleConfig\": \"" << (this->hasCompatibleConfig ? "true" : "false") << "\", "
        << "\"assetCompatible\": \"" << (this->compatibleConfig.assetCompatible ? "true" : "false") << "\", "
        << "\"supportedLivePhoto4d\": \"" << (this->compatibleConfig.supportedLivePhoto4d ? "true" : "false") << "\""
        << "}";
    return ss.str();
}
} // namespace Media
} // namespace OHOS