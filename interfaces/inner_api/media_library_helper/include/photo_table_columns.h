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

#ifndef PHOTO_TABLE_COLUMNS_H
#define PHOTO_TABLE_COLUMNS_H
// Photos 表 X-macro 列清单 + 统一展开宏。
// 硬约束：本文件只含预处理指令与注释，禁止任何 C++ 实体（会被 include 进 class PhotoColumn 体内）。
//
// 清单条目 4 参数：F(token, name, type, inPhotoColumns)
//   token          : PhotoColumn 常量成员名
//   name           : DB 列名（字符串字面量）
//   type           : 建表类型裸片段（唯一真源，两消费点共用；禁止改动历史条目）
//   inPhotoColumns : 1=进 PHOTO_COLUMNS 集合, 0=不进
// 准入规则：仅真实 Photos 表物理列可入表；索引/废弃/内部/未建表常量禁止入表（保持手写）。
// 顺序约束：只允许在清单末尾追加新条目（CREATE TABLE 列序 = 清单序，见设计文档 §4）。
// 本清单为全量清单：Photos 表全部历史物理列已迁入（建表序）。
// 历史条目禁止改动（token/name/type/inPhotoColumns/顺序均冻结），只允许末尾追加新条目。

/* X-macro 清单：新增字段在此追加（一行一条），例如： */
/* F(PHOTO_XXX_NEW_FIELD, "xxx_new_field", "INT NOT NULL DEFAULT 0", 1) */
#define PHOTO_TABLE_COLUMN_LIST(F) \
    F(PHOTO_DIRTY, "dirty", "INT DEFAULT 1", 1) \
    F(PHOTO_CLOUD_ID, "cloud_id", "TEXT", 1) \
    F(PHOTO_META_DATE_MODIFIED, "meta_date_modified", "BIGINT DEFAULT 0", 0) \
    F(PHOTO_SYNC_STATUS, "sync_status", "INT DEFAULT 0", 0) \
    F(PHOTO_CLOUD_VERSION, "cloud_version", "BIGINT DEFAULT 0", 0) \
    F(PHOTO_ORIENTATION, "orientation", "INT DEFAULT 0", 1) \
    F(PHOTO_EXIF_ROTATE, "exif_rotate", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_LATITUDE, "latitude", "DOUBLE DEFAULT 0", 1) \
    F(PHOTO_LONGITUDE, "longitude", "DOUBLE DEFAULT 0", 1) \
    F(PHOTO_HEIGHT, "height", "INT", 1) \
    F(PHOTO_WIDTH, "width", "INT", 1) \
    F(PHOTO_EDIT_TIME, "edit_time", "BIGINT DEFAULT 0", 1) \
    F(PHOTO_LCD_VISIT_TIME, "lcd_visit_time", "BIGINT DEFAULT 0", 1) \
    F(PHOTO_POSITION, "position", "INT DEFAULT 1", 1) \
    F(PHOTO_SUBTYPE, "subtype", "INT DEFAULT 0", 1) \
    F(PHOTO_ORIGINAL_SUBTYPE, "original_subtype", "INT", 1) \
    F(CAMERA_SHOT_KEY, "camera_shot_key", "TEXT", 1) \
    F(PHOTO_USER_COMMENT, "user_comment", "TEXT", 1) \
    F(PHOTO_ALL_EXIF, "all_exif", "TEXT", 1) \
    F(PHOTO_DATE_YEAR, "date_year", "TEXT", 1) \
    F(PHOTO_DATE_MONTH, "date_month", "TEXT", 1) \
    F(PHOTO_DATE_DAY, "date_day", "TEXT", 1) \
    F(PHOTO_SHOOTING_MODE, "shooting_mode", "TEXT", 1) \
    F(PHOTO_SHOOTING_MODE_TAG, "shooting_mode_tag", "TEXT", 1) \
    F(PHOTO_LAST_VISIT_TIME, "last_visit_time", "BIGINT DEFAULT 0", 0) \
    F(PHOTO_HIDDEN_TIME, "hidden_time", "BIGINT DEFAULT 0", 1) \
    F(PHOTO_THUMB_STATUS, "thumb_status", "INT DEFAULT 0", 1) \
    F(PHOTO_CLEAN_FLAG, "clean_flag", "INT DEFAULT 0", 1) \
    F(PHOTO_ID, "photo_id", "TEXT", 0) \
    F(PHOTO_QUALITY, "photo_quality", "INT", 1) \
    F(PHOTO_FIRST_VISIT_TIME, "first_visit_time", "BIGINT DEFAULT 0", 0) \
    F(PHOTO_DEFERRED_PROC_TYPE, "deferred_proc_type", "INT DEFAULT 0", 0) \
    F(PHOTO_DYNAMIC_RANGE_TYPE, "dynamic_range_type", "INT DEFAULT 0", 1) \
    F(MOVING_PHOTO_EFFECT_MODE, "moving_photo_effect_mode", "INT DEFAULT 0", 1) \
    F(PHOTO_COVER_POSITION, "cover_position", "BIGINT DEFAULT 0", 1) \
    F(PHOTO_IS_RECTIFICATION_COVER, "is_rectification_cover", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_THUMBNAIL_READY, "thumbnail_ready", "BIGINT DEFAULT 0", 1) \
    F(PHOTO_LCD_SIZE, "lcd_size", "TEXT", 1) \
    F(PHOTO_THUMB_SIZE, "thumb_size", "TEXT", 1) \
    F(PHOTO_FRONT_CAMERA, "front_camera", "TEXT", 1) \
    F(PHOTO_IS_TEMP, "is_temp", "INT DEFAULT 0", 0) \
    F(PHOTO_BURST_COVER_LEVEL, "burst_cover_level", "INT DEFAULT 1", 1) \
    F(PHOTO_BURST_KEY, "burst_key", "TEXT", 1) \
    F(PHOTO_CE_AVAILABLE, "ce_available", "INT DEFAULT 0", 1) \
    F(PHOTO_CE_STATUS_CODE, "ce_status_code", "INT", 0) \
    F(PHOTO_STRONG_ASSOCIATION, "strong_association", "INT DEFAULT 0", 0) \
    F(PHOTO_ASSOCIATE_FILE_ID, "associate_file_id", "INT DEFAULT 0", 0) \
    F(PHOTO_HAS_CLOUD_WATERMARK, "has_cloud_watermark", "INT DEFAULT 0", 0) \
    F(PHOTO_DETAIL_TIME, "detail_time", "TEXT", 1) \
    F(PHOTO_OWNER_ALBUM_ID, "owner_album_id", "INT DEFAULT 0", 1) \
    F(PHOTO_ORIGINAL_ASSET_CLOUD_ID, "original_asset_cloud_id", "TEXT", 0) \
    F(PHOTO_THUMBNAIL_VISIBLE, "thumbnail_visible", "INT DEFAULT 0", 1) \
    F(PHOTO_SOURCE_PATH, "source_path", "TEXT", 0) \
    F(SUPPORTED_WATERMARK_TYPE, "supported_watermark_type", "INT", 1) \
    F(PHOTO_METADATA_FLAGS, "metadata_flags", "INT DEFAULT 0", 0) \
    F(PHOTO_CHECK_FLAG, "check_flag", "INT DEFAULT 0", 0) \
    F(STAGE_VIDEO_TASK_STATUS, "stage_video_task_status", "INT NOT NULL DEFAULT 0", 0) \
    F(PHOTO_IS_AUTO, "is_auto", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_MEDIA_SUFFIX, "media_suffix", "TEXT", 1) \
    F(PHOTO_IS_RECENT_SHOW, "is_recent_show", "INT NOT NULL DEFAULT 1", 1) \
    F(IS_STYLE_PHOTO, "is_style_photo", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_REAL_LCD_VISIT_TIME, "real_lcd_visit_time", "BIGINT NOT NULL DEFAULT 0", 0) \
    F(PHOTO_VISIT_COUNT, "visit_count", "INT NOT NULL DEFAULT 0", 0) \
    F(PHOTO_LCD_VISIT_COUNT, "lcd_visit_count", "INT NOT NULL DEFAULT 0", 0) \
    F(PHOTO_XT_STYLE_TEMPLATE_NAME, "xt_style_template_name", "TEXT DEFAULT '-1'", 1) \
    F(SUPPORTED_DEFERRED_EFFECTS, "supported_deferred_effects", "INT NOT NULL DEFAULT 0", 1) \
    F(DEFERRED_EFFECT_STATUS, "deferred_effect_status", "INT NOT NULL DEFAULT -1", 1) \
    F(PHOTO_SOUTH_DEVICE_TYPE, "south_device_type", "INT NOT NULL DEFAULT 0", 0) \
    F(PHOTO_HAS_APPLINK, "has_applink", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_APPLINK, "applink", "TEXT", 1) \
    F(PHOTO_TRANSCODE_TIME, "transcode_time", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_TRANS_CODE_FILE_SIZE, "trans_code_file_size", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_EXIST_COMPATIBLE_DUPLICATE, "exist_compatible_duplicate", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_COMPOSITE_DISPLAY_STATUS, "composite_display_status", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_FILE_INODE, "inode", "TEXT", 0) \
    F(PHOTO_STORAGE_PATH, "storage_path", "TEXT", 1) \
    F(PHOTO_FILE_SOURCE_TYPE, "file_source_type", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_HDR_MODE, "hdr_mode", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_VIDEO_MODE, "video_mode", "INT NOT NULL DEFAULT -1", 1) \
    F(PHOTO_EDIT_DATA_EXIST, "edit_data_exist", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_ASPECT_RATIO, "aspect_ratio", "DOUBLE NOT NULL DEFAULT -2", 1) \
    F(PHOTO_CHANGE_TIME, "change_time", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_IS_CRITICAL, "is_critical", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_RISK_STATUS, "photo_risk_status", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_MOVINGPHOTO_ENHANCEMENT_TYPE, "moving_photo_enhancement_type", "INT NOT NULL DEFAULT 0", 0) \
    F(PHOTO_DATE_ADDED_DAY, "date_added_day", "TEXT", 1) \
    F(PHOTO_DATE_ADDED_MONTH, "date_added_month", "TEXT", 1) \
    F(PHOTO_DATE_ADDED_YEAR, "date_added_year", "TEXT", 1) \
    F(UNIQUE_ID, "unique_id", "TEXT DEFAULT '-1'", 1) \
    F(MOVING_PHOTO_LIVEPHOTO_4D_STATUS, "livephoto_4d_status", "INT NOT NULL DEFAULT 0", 1) \
    F(MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, "livephoto_4d_latest_pair", "TEXT", 1) \
    F(PHOTO_LCD_FILE_SIZE, "lcd_file_size", "INT NOT NULL DEFAULT 0", 1) \
    F(LOCAL_ASSET_SIZE, "local_asset_size", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(COMPRESSION_QUALITY, "compression_quality", "INT NOT NULL DEFAULT -1", 1) \
    F(PHOTO_NEED_THUMBNAIL, "need_thumbnail", "INT NOT NULL DEFAULT 1", 1) \
    F(MUSIC_MASTER_MODE, "music_master_mode", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_FILE_HIDDEN, "file_hidden", "INT NOT NULL DEFAULT 0", 1) \
    F(ATTACHMENT_SIZE, "attachment_size", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(LOCAL_ENHANCEMENT_ABILITY, "local_enhancement_ability", "INT NOT NULL DEFAULT 0", 1) \
    F(LOCAL_ENHANCEMENT_STATUS, "local_enhancement_status", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_IS_SHARED, "is_shared", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_SHARE_OWNER_INFO, "share_owner_info", "TEXT DEFAULT NULL", 1) \
    F(PHOTO_SHARE_ALBUM_OWNER, "share_album_owner", "TEXT DEFAULT NULL", 1) \
    F(PHOTO_VISIBILITY, "photo_visibility", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_SHARE_RISK_STATUS, "share_risk_status", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_SHARE_RISK_TYPE, "share_risk_type", "TEXT DEFAULT NULL", 1) \
    F(PHOTO_SHARE_DATE_DAY, "share_date_day", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_SHARE_GROUP, "share_group", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(C2PA_CONFIG_INFO, "c2pa_config_info", "TEXT", 1) \
    F(PHOTO_ACCOUNT_ID, "account_id", "INT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_XT_STYLE_TEMPLATE_NUMBER, "xt_style_template_number", "INT NOT NULL DEFAULT -2", 1) \
    /* 子弹时间兜底转码字段（不上云、不克隆；正向不克隆；反向旧设备保留至 24h 清理，新设备不吸收） */ \
    F(PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME, "livephoto_4d_transcode_time", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE, "livephoto_4d_transcode_file_size", "BIGINT NOT NULL DEFAULT 0", 1) \
    F(PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE, "exist_livephoto_4d_compatible_duplicate", \
        "INTEGER NOT NULL DEFAULT 0", 1) \
    F(PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION, "livephoto_4d_transcode_cover_position", \
        "BIGINT NOT NULL DEFAULT 0", 1) \
    /* file_active 取值 0=无效/1=有效/2=访问过图片/3=访问过视频 */ \
    F(PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE, "livephoto_4d_transcode_file_active", \
        "INTEGER NOT NULL DEFAULT 0", 1)

/* ---------- 统一展开宏（各消费点直接引用，无需本地 #define/#undef） ---------- */

/* 展开点 1：media_column.h 类体内声明 */
#define PHOTO_TABLE_COLUMN_DECLARE(token, name, type, inPhotoColumns) \
    static const std::string token EXPORT;

/* 展开点 2a：media_column.cpp 常量定义 */
#define PHOTO_TABLE_COLUMN_DEFINE(token, name, type, inPhotoColumns) \
    const std::string PhotoColumn::token = name;

/* 展开点 2b：media_column.cpp PHOTO_COLUMNS 初始化列表条目（inPhotoColumns 分派） */
#define PHOTO_TABLE_COLUMN_ENTRY_1(token) PhotoColumn::token,
#define PHOTO_TABLE_COLUMN_ENTRY_0(token)
#define PHOTO_TABLE_COLUMN_ENTRY(token, name, type, inPhotoColumns) \
    PHOTO_TABLE_COLUMN_ENTRY_##inPhotoColumns(token)

/* 展开点 3：media_upgrade.cpp CREATE_PHOTO_TABLE 尾部列（前导逗号式，理由见设计文档 §2.3） */
#define PHOTO_TABLE_COLUMN_CREATE(token, name, type, inPhotoColumns) \
    (", " + PhotoColumn::token + " " type) +

/* 展开点 4：medialibrary_rdbstore.cpp PHOTO_TABLE_COLUMNS[] 条目 */
#define PHOTO_TABLE_COLUMN_INFO(token, name, type, inPhotoColumns) \
    { PhotoColumn::token, type },

#endif // PHOTO_TABLE_COLUMNS_H
