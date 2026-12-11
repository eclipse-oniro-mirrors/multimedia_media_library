/*
 * Copyright (C) 2023 Huawei Device Co., Ltd.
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

#ifndef FRAMEWORKS_SERVICES_MEDIA_CPMPATIBLE_INFO_H
#define FRAMEWORKS_SERVICES_MEDIA_CPMPATIBLE_INFO_H

#include <string>

#include "base_column.h"
#include "rdb_predicates.h"
#include "userfile_manager_types.h"

namespace OHOS::Media {
#define EXPORT __attribute__ ((visibility ("default")))
class TabCompatibleInfoColumn : BaseColumn {
public:
    static const std::string TABLE EXPORT;
    static const std::string TOKEN_ID EXPORT;
    static const std::string BUNDLE_NAME EXPORT;
    static const std::string HIGH_RESOLUTION EXPORT;
    static const std::string ENCODINGS EXPORT;
    static const std::string PREFERRED_COMPATIBLE_MODE EXPORT;
    // 子弹时间能力字段：不上云、不克隆；反向恢复清空
    static const std::string LIVE_PHOTO_4D_GLOBAL_ACTIVE EXPORT;
    static const std::string SUPPORTED_LIVE_PHOTO_4D EXPORT;

    static const std::string CREATE_TABLE;
    static const std::string DROP_TABLE;
    static const std::string CREATE_TABLE_NEW;
    static const std::string UPGRAE_CREATE_TABLE;
    // Photos 表新增 5 个 4D 转码字段，沿用 PhotoColumn 命名风格
    static const std::string PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME EXPORT;
    static const std::string PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE EXPORT;
    static const std::string PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE EXPORT;
    static const std::string PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION EXPORT;
    static const std::string PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE EXPORT;
};
}
#endif