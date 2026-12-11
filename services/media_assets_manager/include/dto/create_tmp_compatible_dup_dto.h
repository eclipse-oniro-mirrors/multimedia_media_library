/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#ifndef CREATE_TMP_COMPATIBLE_DUP_DTO_H
#define CREATE_TMP_COMPATIBLE_DUP_DTO_H

#include <string>
#include <sstream>

namespace OHOS {
namespace Media {
/**
 * @brief 临时兼容性转码配置（与 ANI/TS 侧 TemporaryCompatibleConfig 对应）
 * 语义：字段表示是否需要转码，true=需要转码，false=不需要
 * - assetCompatible=true：需要原兼容性兜底转码（HEIF/200M/4K）
 * - supportedLivePhoto4d=true：需要子弹时间视频兜底转码
 * 不传时按原 assetCompatible 行为（向后兼容）。
 */
struct TemporaryCompatibleConfigDto {
    /** 是否需要原兼容性兜底转码（true=需要，false=不需要），默认 false 保持向后兼容 */
    bool assetCompatible = false;
    /** 是否需要子弹时间视频兜底转码（true=需要，false=不需要） */
    bool supportedLivePhoto4d = true;
};

class CreateTmpCompatibleDupDto {
public:
    int32_t fileId;
    std::string path;
    /** 是否携带 TemporaryCompatibleConfig 参数 */
    bool hasCompatibleConfig = false;
    /** 临时兼容性转码配置 */
    TemporaryCompatibleConfigDto compatibleConfig {};

public:
    std::string ToString() const
    {
        std::stringstream ss;
        ss << "{"
           << "\"fileId\": \"" << std::to_string(this->fileId) << "\", "
           << "\"path\": \"" << this->path << "\", "
           << "\"hasCompatibleConfig\": \"" << (this->hasCompatibleConfig ? "true" : "false") << "\", "
           << "\"assetCompatible\": \"" << (this->compatibleConfig.assetCompatible ? "true" : "false") << "\", "
           << "\"supportedLivePhoto4d\": \""
           << (this->compatibleConfig.supportedLivePhoto4d ? "true" : "false") << "\", "
           << "}";
        return ss.str();
    }
};
} // namespace Media
} // namespace OHOS

#endif // CREATE_TMP_COMPATIBLE_DUP_DTO_H