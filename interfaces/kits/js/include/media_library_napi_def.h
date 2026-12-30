/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#ifndef INTERFACES_KITS_JS_MEDIALIBRARY_INCLUDE_MEDIA_LIBRARY_NAPI_DEF_H_
#define INTERFACES_KITS_JS_MEDIALIBRARY_INCLUDE_MEDIA_LIBRARY_NAPI_DEF_H_

#include <cstdint>
#include <string>
#include <set>
#include <vector>
#include "datashare_predicates_def.h"
#include "media_column.h"
#include "medialibrary_imagevideokey_enum_comm.h"

namespace OHOS {
namespace Media {
static const unordered_set<DataShare::OperationType> API23_PLUS_OPERATIONS = {
    DataShare::NOT_EQUAL_TO,
    DataShare::LIKE,
    DataShare::BETWEEN,
    DataShare::NOTBETWEEN,
    DataShare::GREATER_THAN,
    DataShare::LESS_THAN,
    DataShare::GREATER_THAN_OR_EQUAL_TO,
    DataShare::LESS_THAN_OR_EQUAL_TO,
    DataShare::NOT_IN,
};

// 物理列段由共享门控清单派生（ACCESS_PUBLIC）；别名键（非物理列，非改造目标）手写保留。
// 必须是函数内局部 static（首次调用发生在运行期，晚于所有 namespace 级动态初始化）：
// BuildPhotoKeyAccessSet 引用 media_column.cpp 中动态初始化的 PhotoColumn/MediaColumn
// 字符串，若本集合是 namespace 级 static，跨 TU 动态初始化顺序未指定，存在 UB。
inline const unordered_set<std::string> &GetPublicPhotoKeys()
{
    static const unordered_set<std::string> PUBLIC_PHOTO_KEYS = [] {
        auto keys = BuildPhotoKeyAccessSet<unordered_set<std::string>>(ACCESS_PUBLIC);
        keys.insert(CONST_MEDIA_DATA_DB_URI);
        keys.insert(CONST_MEDIA_DATA_DB_DATE_TAKEN_MS);
        keys.insert(CONST_MEDIA_DATA_DB_DATE_ADDED_MS);
        keys.insert(CONST_MEDIA_DATA_DB_DATE_MODIFIED_MS);
        return keys;
    }();
    return PUBLIC_PHOTO_KEYS;
}
static const unordered_set<std::string> PUBLIC_ALBUM_KEYS = {
    CONST_MEDIA_DATA_DB_URI,
    PhotoAlbumColumns::ALBUM_NAME,
    PhotoAlbumColumns::ALBUM_LPATH,
    CONST_MEDIA_DATA_DB_MEDIA_TYPE,
    CONST_MEDIA_DATA_DB_DATE_ADDED,
    PhotoAlbumColumns::CHANGE_TIME,
};

} // namespace Media
} // namespace OHOS
#endif // INTERFACES_KITS_JS_MEDIALIBRARY_INCLUDE_MEDIA_LIBRARY_NAPI_DEF_H_