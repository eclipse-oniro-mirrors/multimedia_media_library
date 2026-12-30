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

#ifndef MEDIALIBRARY_IMAGEVIDEOKEY_ENUM_COMM_H
#define MEDIALIBRARY_IMAGEVIDEOKEY_ENUM_COMM_H

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "media_column.h"

// 单一事实源：ImageVideoKey 枚举属性清单之 Photos 物理列段（DB 列名 -> JS 键名，第一列为主键位）。
// NAPI（medialibrary_napi_enum_comm.h）与 ANI（medialibrary_ani_enum_comm.h）
// 均通过展开 IMAGEVIDEOKEY_DB_COLUMN_LIST 定义各自的 const vector；
// 非物理列 7 条（URI/date_*_ms/PENDING/SUM_SIZE）不是改造目标，保留两侧手写。
// 新增对外开放字段：在本清单加 1 行；若需权限门控，在 PHOTO_KEY_ACCESS_LIST
// 加对应 flags 行；并同步
// result type map（media_result_type_map_utils.cpp，不可并入本清单）。

// Photos 表物理列，每行 F(dbColumnExpr, jsName)
#define IMAGEVIDEOKEY_DB_COLUMN_LIST(F) \
    F(MediaColumn::MEDIA_NAME,                     "DISPLAY_NAME") \
    F(MediaColumn::MEDIA_DATE_ADDED,               "DATE_ADDED") \
    F(MediaColumn::MEDIA_TYPE,                     "FILE_TYPE") \
    F(MediaColumn::MEDIA_TYPE,                     "PHOTO_TYPE") \
    F(MediaColumn::MEDIA_DATE_MODIFIED,            "DATE_MODIFIED") \
    F(MediaColumn::MEDIA_TITLE,                    "TITLE") \
    F(MediaColumn::MEDIA_DURATION,                 "DURATION") \
    F(PhotoColumn::PHOTO_WIDTH,                    "WIDTH") \
    F(PhotoColumn::PHOTO_HEIGHT,                   "HEIGHT") \
    F(MediaColumn::MEDIA_DATE_TAKEN,               "DATE_TAKEN") \
    F(PhotoColumn::PHOTO_DETAIL_TIME,              "DETAIL_TIME") \
    F(PhotoColumn::PHOTO_ORIENTATION,              "ORIENTATION") \
    F(PhotoColumn::PHOTO_EXIF_ROTATE,              "EXIF_ROTATE") \
    F(MediaColumn::MEDIA_IS_FAV,                   "FAVORITE") \
    F(MediaColumn::MEDIA_TYPE,                     "MEDIA_TYPE") \
    F(MediaColumn::MEDIA_DATE_TRASHED,             "DATE_TRASHED") \
    F(PhotoColumn::PHOTO_POSITION,                 "POSITION") \
    F(MediaColumn::MEDIA_HIDDEN,                   "HIDDEN") \
    F(MediaColumn::MEDIA_SIZE,                     "SIZE") \
    F(MediaColumn::MEDIA_PACKAGE_NAME,             "PACKAGE_NAME") \
    F(PhotoColumn::CAMERA_SHOT_KEY,                "CAMERA_SHOT_KEY") \
    F(PhotoColumn::PHOTO_USER_COMMENT,             "USER_COMMENT") \
    F(PhotoColumn::PHOTO_DATE_YEAR,                "DATE_YEAR") \
    F(PhotoColumn::PHOTO_DATE_MONTH,               "DATE_MONTH") \
    F(PhotoColumn::PHOTO_DATE_DAY,                 "DATE_DAY") \
    F(PhotoColumn::PHOTO_SUBTYPE,                  "PHOTO_SUBTYPE") \
    F(PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE,       "DYNAMIC_RANGE_TYPE") \
    F(PhotoColumn::PHOTO_LCD_SIZE,                 "LCD_SIZE") \
    F(PhotoColumn::PHOTO_THUMB_SIZE,               "THM_SIZE") \
    F(PhotoColumn::MOVING_PHOTO_EFFECT_MODE,       "MOVING_PHOTO_EFFECT_MODE") \
    F(PhotoColumn::PHOTO_COVER_POSITION,           "COVER_POSITION") \
    F(PhotoColumn::PHOTO_BURST_COVER_LEVEL,        "BURST_COVER_LEVEL") \
    F(PhotoColumn::PHOTO_BURST_KEY,                "BURST_KEY") \
    F(PhotoColumn::PHOTO_THUMBNAIL_READY,          "THUMBNAIL_READY") \
    F(PhotoColumn::PHOTO_CE_AVAILABLE,             "CE_AVAILABLE") \
    F(PhotoColumn::PHOTO_OWNER_ALBUM_ID,           "OWNER_ALBUM_ID") \
    F(PhotoColumn::PHOTO_THUMBNAIL_VISIBLE,        "THUMBNAIL_VISIBLE") \
    F(PhotoColumn::SUPPORTED_WATERMARK_TYPE,       "SUPPORTED_WATERMARK_TYPE") \
    F(PhotoColumn::PHOTO_HAS_APPLINK,              "PHOTO_HAS_APPLINK") \
    F(PhotoColumn::PHOTO_APPLINK,                  "PHOTO_APPLINK") \
    F(PhotoColumn::PHOTO_LATITUDE,                 "LATITUDE") \
    F(PhotoColumn::PHOTO_LONGITUDE,                "LONGITUDE") \
    F(PhotoColumn::PHOTO_IS_AUTO,                  "IS_CE_AUTO") \
    F(PhotoColumn::PHOTO_MEDIA_SUFFIX,             "MEDIA_SUFFIX") \
    F(PhotoColumn::PHOTO_IS_RECENT_SHOW,           "IS_RECENT_SHOW") \
    F(PhotoColumn::IS_STYLE_PHOTO,                 "IS_STYLE_PHOTO") \
    F(PhotoColumn::PHOTO_COMPOSITE_DISPLAY_STATUS, "COMPOSITE_DISPLAY_STATUS") \
    F(PhotoColumn::PHOTO_HAS_APPLINK,              "HAS_APPLINK") \
    F(PhotoColumn::PHOTO_APPLINK,                  "APPLINK") \
    F(PhotoColumn::PHOTO_CHANGE_TIME,              "CHANGE_TIME") \
    F(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, "EXIST_COMPATIBLE_DUPLICATE") \
    F(PhotoColumn::MUSIC_MASTER_MODE,              "MUSIC_MASTER_MODE") \
    F(PhotoColumn::PHOTO_STORAGE_PATH,             "FUSION_ASSET_STORAGE_PATH") \
    F(PhotoColumn::PHOTO_FILE_SOURCE_TYPE,         "ASSET_SOURCE_TYPE") \
    F(PhotoColumn::PHOTO_HDR_MODE,                 "HDR_MODE") \
    F(PhotoColumn::PHOTO_VIDEO_MODE,               "VIDEO_MODE") \
    F(PhotoColumn::PHOTO_CLOUD_ID,                 "CLOUD_ID") \
    F(PhotoColumn::PHOTO_EDIT_DATA_EXIST,          "EDIT_DATA_EXIST") \
    F(PhotoColumn::PHOTO_ASPECT_RATIO,             "ASPECT_RATIO") \
    F(PhotoColumn::PHOTO_IS_CRITICAL,              "IS_CRITICAL") \
    F(PhotoColumn::PHOTO_RISK_STATUS,              "PHOTO_RISK_STATUS") \
    F(PhotoColumn::PHOTO_DATE_ADDED_YEAR,          "DATE_ADDED_YEAR") \
    F(PhotoColumn::PHOTO_DATE_ADDED_MONTH,         "DATE_ADDED_MONTH") \
    F(PhotoColumn::PHOTO_DATE_ADDED_DAY,           "DATE_ADDED_DAY") \
    F(PhotoColumn::UNIQUE_ID,                      "UNIQUE_ID") \
    F(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, "LIVEPHOTO_4D_STATUS") \
    F(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, "LIVEPHOTO_4D_LATEST_PAIR") \
    F(PhotoColumn::PHOTO_LCD_FILE_SIZE,            "LCD_FILE_SIZE") \
    F(PhotoColumn::PHOTO_THUMB_STATUS,             "THUMB_STATUS") \
    F(PhotoColumn::LOCAL_ASSET_SIZE,               "LOCAL_ASSET_SIZE") \
    F(PhotoColumn::PHOTO_HIDDEN_TIME,              "HIDDEN_TIME") \
    F(PhotoColumn::PHOTO_FILE_HIDDEN,              "FILE_HIDDEN") \
    F(PhotoColumn::ATTACHMENT_SIZE,                "ATTACHMENT_SIZE") \
    F(PhotoColumn::LOCAL_ENHANCEMENT_ABILITY,      "LOCAL_ENHANCEMENT_ABILITY") \
    F(PhotoColumn::LOCAL_ENHANCEMENT_STATUS,       "LOCAL_ENHANCEMENT_STATUS") \
    F(PhotoColumn::PHOTO_SHARE_OWNER_INFO,         "SHARE_OWNER_INFO") \
    F(PhotoColumn::PHOTO_SHARE_RISK_STATUS,        "SHARE_RISK_STATUS") \
    F(PhotoColumn::PHOTO_VISIBILITY,               "PHOTO_VISIBILITY") \
    F(PhotoColumn::PHOTO_SHARE_GROUP,              "SHARE_GROUP") \
    F(PhotoColumn::PHOTO_SHARE_RISK_TYPE,          "SHARE_RISK_TYPE") \
    F(PhotoColumn::PHOTO_SHARE_DATE_DAY,           "SHARE_DATE_DAY") \
    F(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, "PHOTO_XT_STYLE_TEMPLATE_NUMBER")

// 展开辅助宏：把 X-macro 行变成 make_pair 条目（vector 内仍是 (jsName, dbColumn) 对，
// 与现状 IMAGEVIDEOKEY_ENUM_PROPERTIES 元素类型一致，下游零改动）
#define IMAGEVIDEOKEY_ENUM_ENTRY(dbColumn, jsName) \
    std::make_pair(jsName, dbColumn),

// ======================== 以下为访问门控段（方案 A+）========================
// 本段含 C++ 实体（constexpr/struct/inline 函数）。前置条件：本共享头不被任何类体
// include（两侧枚举头在 namespace 作用域 include 它），故 C++ 实体放此处安全；
// 清单区（上方宏定义）保持纯预处理。为兼容两侧枚举头在全局作用域 include 本头，
// 本段统一包在 namespace OHOS::Media 内（namespace 名字经外层作用域查找，
// 在 OHOS::Media 内 include 时同样正确重开同一 namespace）。
//
// 访问门控单一事实源：PUBLIC_PHOTO_KEYS / SYSTEM_API_KEYS / SYSTEM_API_KEYS_SINCE_API26
// 全部由本清单按 flags 位掩码过滤派生。一个键一行，多门并用位或表达。
// 与枚举清单一致：仅收录 Photos 表物理列；别名键（uri/date_*_ms/pending/sum(size)）
// 不是改造目标，保留在各消费点手写插入。
// flags 语义：ACCESS_PUBLIC=非系统应用 fetch 检索白名单；
//            ACCESS_SYSTEM=非系统应用 FileAsset 成员 get/set 门控；
//            ACCESS_SYSTEM26=SYSTEM 子集（API26 起才允许，错误码区分）。
// 新增对外开放 Photos 字段典型动作：IMAGEVIDEOKEY_DB_COLUMN_LIST +1 行，
// 本清单 +1 行（flags 按门控需求取值；不开放门控则不加），
// result type map（media_result_type_map_utils.cpp）+1 行。
namespace OHOS {
namespace Media {

constexpr uint32_t ACCESS_PUBLIC   = 0x1;
constexpr uint32_t ACCESS_SYSTEM   = 0x2;
constexpr uint32_t ACCESS_SYSTEM26 = 0x4;

struct PhotoKeyAccessEntry {
    const std::string &column;
    uint32_t flags;
};

// 门控清单：PUBLIC(29 物理列) ∪ SYSTEM(43 物理列) ∪ SYSTEM26(3, ⊂ SYSTEM) 的物理列并集。
// 顺序：PUBLIC 段（含 PUBLIC|SYSTEM 共用键）在前，SYSTEM 独占段按 NAPI 侧现行顺序。
#define PHOTO_KEY_ACCESS_LIST(F) \
    F(MediaColumn::MEDIA_NAME,                    ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_DATE_ADDED,              ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_TYPE,                    ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_DATE_MODIFIED,           ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_TITLE,                   ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_DURATION,                ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_WIDTH,                   ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_HEIGHT,                  ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_DATE_TAKEN,              ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_DETAIL_TIME,             ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_ORIENTATION,             ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_IS_FAV,                  ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_POSITION,                ACCESS_PUBLIC) \
    F(MediaColumn::MEDIA_SIZE,                    ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_SUBTYPE,                 ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE,      ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_LCD_SIZE,                ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_THUMB_SIZE,              ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_COVER_POSITION,          ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_BURST_COVER_LEVEL,       ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_BURST_KEY,               ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_OWNER_ALBUM_ID,          ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_LATITUDE,                ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_LONGITUDE,               ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_MEDIA_SUFFIX,            ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_CHANGE_TIME,             ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_ASPECT_RATIO,            ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_IS_CRITICAL,             ACCESS_PUBLIC) \
    F(PhotoColumn::LOCAL_ASSET_SIZE,              ACCESS_PUBLIC) \
    F(PhotoColumn::PHOTO_SHARE_OWNER_INFO,        ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_SHARE_RISK_STATUS,       ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_VISIBILITY,              ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_SHARE_GROUP,             ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_SHARE_RISK_TYPE,         ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_SHARE_DATE_DAY,          ACCESS_SYSTEM) \
    F(MediaColumn::MEDIA_DATE_TRASHED,            ACCESS_SYSTEM) \
    F(MediaColumn::MEDIA_HIDDEN,                  ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_USER_COMMENT,            ACCESS_SYSTEM) \
    F(PhotoColumn::CAMERA_SHOT_KEY,               ACCESS_SYSTEM) \
    F(PhotoColumn::MOVING_PHOTO_EFFECT_MODE,      ACCESS_SYSTEM) \
    F(PhotoColumn::SUPPORTED_WATERMARK_TYPE,      ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_IS_AUTO,                 ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_IS_RECENT_SHOW,          ACCESS_SYSTEM) \
    F(PhotoColumn::IS_STYLE_PHOTO,                ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE,        ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_APPLINK,                 ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_HAS_APPLINK,             ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_COMPOSITE_DISPLAY_STATUS, ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_CLOUD_ID,                ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_EXIF_ROTATE,             ACCESS_SYSTEM) \
    F(PhotoColumn::SUPPORTED_DEFERRED_EFFECTS,    ACCESS_SYSTEM) \
    F(PhotoColumn::DEFERRED_EFFECT_STATUS,        ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_STORAGE_PATH,            ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_FILE_SOURCE_TYPE,        ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_DIRTY,                   ACCESS_SYSTEM) \
    F(MediaColumn::MEDIA_OWNER_PACKAGE,           ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_DATE_ADDED_YEAR,         ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_DATE_ADDED_MONTH,        ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_DATE_ADDED_DAY,          ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_RISK_STATUS,             ACCESS_SYSTEM) \
    F(PhotoColumn::UNIQUE_ID,                     ACCESS_SYSTEM) \
    F(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, ACCESS_SYSTEM) \
    F(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, ACCESS_SYSTEM | ACCESS_SYSTEM26) \
    F(PhotoColumn::PHOTO_LCD_FILE_SIZE,           ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_THUMB_STATUS,            ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_HIDDEN_TIME,             ACCESS_SYSTEM) \
    F(PhotoColumn::ATTACHMENT_SIZE,               ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE,    ACCESS_SYSTEM) \
    F(PhotoColumn::PHOTO_TRANSCODE_TIME,          ACCESS_SYSTEM) \
    F(PhotoColumn::MUSIC_MASTER_MODE,             ACCESS_SYSTEM) \
    F(PhotoColumn::LOCAL_ENHANCEMENT_ABILITY,     ACCESS_SYSTEM | ACCESS_SYSTEM26) \
    F(PhotoColumn::LOCAL_ENHANCEMENT_STATUS,      ACCESS_SYSTEM | ACCESS_SYSTEM26) \
    F(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, ACCESS_SYSTEM)

// 展开辅助：把门控行变成表条目
#define PHOTO_KEY_ACCESS_ENTRY(dbColumn, flags) { dbColumn, flags },

// 全量访问表：函数内局部 static，inline 函数全程序唯一一份，消除"头文件 namespace 级
// static"的每 TU 重复。注意：局部 static 只保证首次调用前完成初始化，其安全性依赖
// 调用方不在动态初始化期间调用——即调用方（如 BuildPhotoKeyAccessSet 的使用点）必须
// 本身是函数内局部 static 或运行期调用，使首次调用晚于所有 namespace 级动态初始化，
// 此时 media_column.cpp 的 PhotoColumn/MediaColumn 字符串必然已就绪。禁止在任何
// namespace 级 static 变量的初始化器中调用本函数或 BuildPhotoKeyAccessSet。
inline const std::vector<PhotoKeyAccessEntry> &PhotoKeyAccessTable()
{
    static const std::vector<PhotoKeyAccessEntry> table = {
        PHOTO_KEY_ACCESS_LIST(PHOTO_KEY_ACCESS_ENTRY)
    };
    return table;
}

// 按 flags 掩码筛选的统一逻辑（单点，消费端不得自带过滤循环）：
// mask 命中任一 bit 即收录；Container 由调用方指定（set / unordered_set）。
template<typename Container>
inline Container BuildPhotoKeyAccessSet(uint32_t mask)
{
    Container keys;
    for (const auto &entry : PhotoKeyAccessTable()) {
        if ((entry.flags & mask) != 0) {
            keys.insert(entry.column);
        }
    }
    return keys;
}

} // namespace Media
} // namespace OHOS

#endif // MEDIALIBRARY_IMAGEVIDEOKEY_ENUM_COMM_H
