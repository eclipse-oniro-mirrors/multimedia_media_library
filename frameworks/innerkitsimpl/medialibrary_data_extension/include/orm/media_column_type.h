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

#ifndef OHOS_MEDIA_ORM_MEDIA_COLUMN_TYPE_H
#define OHOS_MEDIA_ORM_MEDIA_COLUMN_TYPE_H

#include <string>
#include <map>

#include "media_column.h"
#include "photo_album_column.h"
#include "photos_orm_fields.h"

namespace OHOS::Media::ORM {
namespace MediaColumnType {
enum class DataType : int32_t { INT, LONG, DOUBLE, STRING };

/*
 * 宏未覆盖、但 record 管道需要类型分派的列（无 PO 成员，或排除字段）。
 * 注意：本表口径是"record 管道类型分派"而非"表 schema"——schema 唯一真源是
 * CREATE_PHOTO_TABLE（由 core-column 设计的 photo_table_columns.h 清单收敛）。
 * 准入判据：仅 record 管道需要类型分派但无强类型成员的列才入此表——
 * 新增常规字段应在 photos_orm_fields.h 的宏清单追加一行，禁止绕行写入此表
 * （std::map::insert 不覆盖，撞键会被静默丢弃，靠 UT 键集快照断言兜底）。
 */
static const std::map<std::string, DataType> PHOTOS_COLUMNS_EXTRA = {
    {PhotoColumn::MEDIA_FILE_PATH, DataType::STRING},   // 排除字段
    {PhotoColumn::MEDIA_TITLE, DataType::STRING},       // 排除字段
    {PhotoColumn::MEDIA_OWNER_PACKAGE, DataType::STRING},
    {PhotoColumn::MEDIA_OWNER_APPID, DataType::STRING},
    {PhotoColumn::MEDIA_DATE_DELETED, DataType::LONG},
    {PhotoColumn::MEDIA_PARENT_ID, DataType::INT},
    {PhotoColumn::PHOTO_CLOUD_ID, DataType::STRING},    // 排除字段
    {PhotoColumn::PHOTO_LATITUDE, DataType::DOUBLE},    // 排除字段
    {PhotoColumn::PHOTO_LONGITUDE, DataType::DOUBLE},   // 排除字段
    {PhotoColumn::CAMERA_SHOT_KEY, DataType::STRING},
    {PhotoColumn::PHOTO_ALL_EXIF, DataType::STRING},
    {PhotoColumn::PHOTO_LAST_VISIT_TIME, DataType::LONG},
    {PhotoColumn::PHOTO_CLEAN_FLAG, DataType::INT},
    {PhotoColumn::PHOTO_ID, DataType::STRING},
    {PhotoColumn::PHOTO_QUALITY, DataType::INT},
    {PhotoColumn::PHOTO_FIRST_VISIT_TIME, DataType::LONG},
    {PhotoColumn::PHOTO_DEFERRED_PROC_TYPE, DataType::INT},
    {PhotoColumn::PHOTO_IS_TEMP, DataType::INT},
    {PhotoColumn::PHOTO_CE_AVAILABLE, DataType::INT},
    {PhotoColumn::PHOTO_CE_STATUS_CODE, DataType::INT},
    {PhotoColumn::PHOTO_ASSOCIATE_FILE_ID, DataType::INT},
    {PhotoColumn::PHOTO_HAS_CLOUD_WATERMARK, DataType::INT},
    {PhotoColumn::PHOTO_COMPOSITE_DISPLAY_STATUS, DataType::INT},
    {PhotoColumn::PHOTO_THUMBNAIL_VISIBLE, DataType::INT},
    {PhotoColumn::PHOTO_METADATA_FLAGS, DataType::INT},
    {PhotoColumn::PHOTO_CHECK_FLAG, DataType::INT},
    {PhotoColumn::STAGE_VIDEO_TASK_STATUS, DataType::INT},
    {PhotoColumn::PHOTO_IS_AUTO, DataType::INT},
    {MediaColumn::MEDIA_ID, DataType::INT},             // 排除字段
    {"album_cloud_id", DataType::STRING},               // 排除字段（EXTRA_HANDLERS 字面量键）
    {"lpath", DataType::STRING},                        // 排除字段（EXTRA_HANDLERS 字面量键）
    {PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, DataType::INT},
    {PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME, DataType::LONG},
    {PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE, DataType::LONG},
    {PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE, DataType::INT},
    {PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION, DataType::LONG},
    {PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE, DataType::INT},
    {PhotoColumn::ATTACHMENT_SIZE, DataType::LONG},
    {PhotoColumn::LOCAL_ENHANCEMENT_ABILITY, DataType::INT},
    {PhotoColumn::LOCAL_ENHANCEMENT_STATUS, DataType::INT},
    {PhotoColumn::PHOTO_VISIBILITY, DataType::INT},
    {PhotoColumn::PHOTO_SHARE_RISK_STATUS, DataType::INT},
    {PhotoColumn::PHOTO_SHARE_RISK_TYPE, DataType::STRING},
    {PhotoColumn::C2PA_CONFIG_INFO, DataType::STRING},
};

/*
 * Photos 表 record 管道类型分派表：宏清单展开条目 + EXTRA 残留表合并。
 * std::map 按 key 排序，初始化顺序对最终 map 无影响。
 */
static const std::map<std::string, DataType> PHOTOS_COLUMNS = [] {
    std::map<std::string, DataType> m = {
        PHOTOS_PO_FIELDS_LIST(PHOTOS_PO_COLTYPE)
    };
    for (const auto &e : PHOTOS_COLUMNS_EXTRA) {
        m.insert(e);  // insert 不覆盖：EXTRA 与宏撞键会被静默丢弃，靠 UT 键集断言兜底
    }
    return m;
}();

static const std::map<std::string, DataType> PHOTO_ALBUM_COLUMNS = {
    {PhotoAlbumColumns::ALBUM_ID, DataType::INT},
    {PhotoAlbumColumns::ALBUM_TYPE, DataType::INT},
    {PhotoAlbumColumns::ALBUM_SUBTYPE, DataType::INT},
    {PhotoAlbumColumns::ALBUM_NAME, DataType::STRING},
    {PhotoAlbumColumns::ALBUM_COVER_URI, DataType::STRING},
    {PhotoAlbumColumns::ALBUM_COUNT, DataType::INT},
    {PhotoAlbumColumns::ALBUM_DATE_MODIFIED, DataType::LONG},
    {PhotoAlbumColumns::ALBUM_DIRTY, DataType::INT},
    {PhotoAlbumColumns::ALBUM_CLOUD_ID, DataType::STRING},
    {PhotoAlbumColumns::ALBUM_RELATIVE_PATH, DataType::STRING},
    {PhotoAlbumColumns::CONTAINS_HIDDEN, DataType::INT},
    {PhotoAlbumColumns::HIDDEN_COUNT, DataType::INT},
    {PhotoAlbumColumns::HIDDEN_COVER, DataType::STRING},
    {PhotoAlbumColumns::ALBUM_ORDER, DataType::INT},
    {PhotoAlbumColumns::ALBUM_IMAGE_COUNT, DataType::INT},
    {PhotoAlbumColumns::ALBUM_VIDEO_COUNT, DataType::INT},
    {PhotoAlbumColumns::ALBUM_BUNDLE_NAME, DataType::STRING},
    {PhotoAlbumColumns::ALBUM_LOCAL_LANGUAGE, DataType::STRING},
    {PhotoAlbumColumns::ALBUM_IS_LOCAL, DataType::INT},
    {PhotoAlbumColumns::ALBUM_DATE_ADDED, DataType::LONG},
    {PhotoAlbumColumns::ALBUM_LPATH, DataType::STRING},
    {PhotoAlbumColumns::ALBUM_PRIORITY, DataType::INT},
    {PhotoAlbumColumns::ALBUM_CHECK_FLAG, DataType::INT},
    {PhotoAlbumColumns::COVER_URI_SOURCE, DataType::INT},
    {PhotoAlbumColumns::COVER_CLOUD_ID, DataType::STRING},
    {PhotoAlbumColumns::UPLOAD_STATUS, DataType::INT},
    {PhotoAlbumColumns::UNIQUE_ID, DataType::STRING},
    {PhotoAlbumColumns::SHARE_RISK_STATUS, DataType::INT},
    {PhotoAlbumColumns::SHARE_RISK_TYPE, DataType::STRING},
    {PhotoAlbumColumns::SHARE_ALBUM_OWNER, DataType::STRING},
};
}  // namespace MediaColumnType
}  // namespace OHOS::Media::ORM
#endif  // OHOS_MEDIA_ORM_MEDIA_COLUMN_TYPE_H
