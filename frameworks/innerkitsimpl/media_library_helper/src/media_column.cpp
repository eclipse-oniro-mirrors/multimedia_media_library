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

#include "media_column.h"

#include "base_column.h"
#include "medialibrary_db_const.h"
#include "highlight_column.h"

namespace OHOS {
namespace Media {
using namespace std;

const std::string MediaColumn::MEDIA_ID = "file_id";
const std::string MediaColumn::MEDIA_FILE_PATH = "data";
const std::string MediaColumn::MEDIA_SIZE = "size";
const std::string MediaColumn::MEDIA_TITLE = "title";
const std::string MediaColumn::MEDIA_NAME = "display_name";
const std::string MediaColumn::MEDIA_TYPE = "media_type";
const std::string MediaColumn::MEDIA_MIME_TYPE = "mime_type";
const std::string MediaColumn::MEDIA_OWNER_PACKAGE = "owner_package";
const std::string MediaColumn::MEDIA_OWNER_APPID = "owner_appid";
const std::string MediaColumn::MEDIA_PACKAGE_NAME = "package_name";
const std::string MediaColumn::MEDIA_DEVICE_NAME = "device_name";
const std::string MediaColumn::MEDIA_DATE_MODIFIED = "date_modified";
const std::string MediaColumn::MEDIA_DATE_ADDED = "date_added";
const std::string MediaColumn::MEDIA_DATE_TAKEN = "date_taken";
const std::string MediaColumn::MEDIA_DURATION = "duration";
const std::string MediaColumn::MEDIA_TIME_PENDING = "time_pending";
const std::string MediaColumn::MEDIA_IS_FAV = "is_favorite";
const std::string MediaColumn::MEDIA_DATE_TRASHED = "date_trashed";
const std::string MediaColumn::MEDIA_DATE_DELETED = "date_deleted";
const std::string MediaColumn::MEDIA_HIDDEN = "hidden";
const std::string MediaColumn::MEDIA_PARENT_ID = "parent";
const std::string MediaColumn::MEDIA_RELATIVE_PATH = "relative_path";
const std::string MediaColumn::MEDIA_VIRTUAL_PATH = "virtual_path";
// deprecated since 6.1-release
const std::string MediaColumn::MEDIA_VIRTURL_PATH = MediaColumn::MEDIA_VIRTUAL_PATH;
const std::set<std::string> MediaColumn::MEDIA_COLUMNS = {
    MEDIA_ID, MEDIA_FILE_PATH, MEDIA_SIZE, MEDIA_TITLE, MEDIA_NAME, MEDIA_TYPE, MEDIA_MIME_TYPE,
    MEDIA_OWNER_PACKAGE, MEDIA_OWNER_APPID, MEDIA_PACKAGE_NAME, MEDIA_DEVICE_NAME, MEDIA_DATE_MODIFIED,
    MEDIA_DATE_ADDED, MEDIA_DATE_TAKEN, MEDIA_DURATION, MEDIA_TIME_PENDING, MEDIA_IS_FAV, MEDIA_DATE_TRASHED,
    MEDIA_DATE_DELETED, MEDIA_HIDDEN, MEDIA_PARENT_ID, MEDIA_RELATIVE_PATH, MEDIA_VIRTUAL_PATH
};
const std::set<std::string> MediaColumn::DEFAULT_FETCH_COLUMNS = {
    MEDIA_ID, MEDIA_FILE_PATH, MEDIA_NAME, MEDIA_TYPE,
};

const std::string PhotoColumn::PHOTO_DIRTY = "dirty";
const std::string PhotoColumn::PHOTO_CLOUD_ID = "cloud_id";
const std::string PhotoColumn::PHOTO_META_DATE_MODIFIED = "meta_date_modified";
const std::string PhotoColumn::PHOTO_SYNC_STATUS = "sync_status";
const std::string PhotoColumn::PHOTO_CLOUD_VERSION = "cloud_version";
const std::string PhotoColumn::PHOTO_ORIENTATION = "orientation";
const std::string PhotoColumn::PHOTO_EXIF_ROTATE = "exif_rotate";
const std::string PhotoColumn::PHOTO_LATITUDE = "latitude";
const std::string PhotoColumn::PHOTO_LONGITUDE = "longitude";
const std::string PhotoColumn::PHOTO_HEIGHT = "height";
const std::string PhotoColumn::PHOTO_WIDTH = "width";
const std::string PhotoColumn::PHOTO_LCD_VISIT_TIME = "lcd_visit_time";
const std::string PhotoColumn::PHOTO_EDIT_TIME = "edit_time";
const std::string PhotoColumn::PHOTO_POSITION = "position";
const std::string PhotoColumn::PHOTO_SUBTYPE = "subtype";
const std::string PhotoColumn::CAMERA_SHOT_KEY = "camera_shot_key";
const std::string PhotoColumn::PHOTO_USER_COMMENT = "user_comment";
const std::string PhotoColumn::PHOTO_SHOOTING_MODE = "shooting_mode";
const std::string PhotoColumn::PHOTO_SHOOTING_MODE_TAG = "shooting_mode_tag";
const std::string PhotoColumn::PHOTO_ALL_EXIF = "all_exif";
const std::string PhotoColumn::PHOTO_DATE_YEAR = "date_year";
const std::string PhotoColumn::PHOTO_DATE_MONTH = "date_month";
const std::string PhotoColumn::PHOTO_DATE_DAY = "date_day";
const std::string PhotoColumn::PHOTO_LAST_VISIT_TIME = "last_visit_time";
const std::string PhotoColumn::PHOTO_HIDDEN_TIME = "hidden_time";
const std::string PhotoColumn::PHOTO_THUMB_STATUS = "thumb_status";
const std::string PhotoColumn::PHOTO_CLEAN_FLAG = "clean_flag";
const std::string PhotoColumn::PHOTO_ID = "photo_id";
const std::string PhotoColumn::PHOTO_QUALITY = "photo_quality";
const std::string PhotoColumn::PHOTO_FIRST_VISIT_TIME = "first_visit_time";
const std::string PhotoColumn::PHOTO_DEFERRED_PROC_TYPE = "deferred_proc_type";
const std::string PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE = "dynamic_range_type";
const std::string PhotoColumn::PHOTO_HDR_MODE = "hdr_mode";
const std::string PhotoColumn::MOVING_PHOTO_EFFECT_MODE = "moving_photo_effect_mode";
const std::string PhotoColumn::PHOTO_LCD_SIZE = "lcd_size";
const std::string PhotoColumn::PHOTO_THUMB_SIZE = "thumb_size";
const std::string PhotoColumn::PHOTO_HAS_ASTC = "has_astc"; // This attribute has been replaced by "thumbnail_ready"
const std::string PhotoColumn::PHOTO_IS_TEMP = "is_temp";
const std::string PhotoColumn::PHOTO_THUMBNAIL_READY = "thumbnail_ready";
const std::string PhotoColumn::PHOTO_THUMBNAIL_VISIBLE = "thumbnail_visible";
const std::string PhotoColumn::PHOTO_FRONT_CAMERA = "front_camera";
const std::string PhotoColumn::PHOTO_BURST_COVER_LEVEL = "burst_cover_level";
const std::string PhotoColumn::PHOTO_BURST_KEY = "burst_key";
const std::string PhotoColumn::PHOTO_COVER_POSITION = "cover_position";
const std::string PhotoColumn::PHOTO_IS_RECTIFICATION_COVER = "is_rectification_cover";
const std::string PhotoColumn::PHOTO_ORIGINAL_SUBTYPE = "original_subtype";
const std::string PhotoColumn::PHOTO_DETAIL_TIME = "detail_time";
const std::string PhotoColumn::PHOTO_OWNER_ALBUM_ID = "owner_album_id";
const std::string PhotoColumn::PHOTO_ORIGINAL_ASSET_CLOUD_ID = "original_asset_cloud_id";
const std::string PhotoColumn::PHOTO_SOURCE_PATH = "source_path";
const std::string PhotoColumn::PHOTO_CE_AVAILABLE = "ce_available";
const std::string PhotoColumn::PHOTO_CE_STATUS_CODE = "ce_status_code";
const std::string PhotoColumn::PHOTO_MOVINGPHOTO_ENHANCEMENT_TYPE = "moving_photo_enhancement_type";
const std::string PhotoColumn::PHOTO_STRONG_ASSOCIATION = "strong_association";
const std::string PhotoColumn::PHOTO_ASSOCIATE_FILE_ID = "associate_file_id";
const std::string PhotoColumn::PHOTO_HAS_CLOUD_WATERMARK = "has_cloud_watermark";
const std::string PhotoColumn::PHOTO_COMPOSITE_DISPLAY_STATUS = "composite_display_status";
const std::string PhotoColumn::SUPPORTED_WATERMARK_TYPE = "supported_watermark_type";
const std::string PhotoColumn::PHOTO_METADATA_FLAGS = "metadata_flags";
const std::string PhotoColumn::PHOTO_CHECK_FLAG = "check_flag";
const std::string PhotoColumn::STAGE_VIDEO_TASK_STATUS = "stage_video_task_status";
const std::string PhotoColumn::SUPPORT_LUMINANCE_TRANSFER = "support_luminance_transfer";
const std::string PhotoColumn::PHOTO_IS_AUTO = "is_auto";
const std::string PhotoColumn::PHOTO_MEDIA_SUFFIX = "media_suffix";
const std::string PhotoColumn::PHOTO_REAL_LCD_VISIT_TIME = "real_lcd_visit_time";
const std::string PhotoColumn::PHOTO_VISIT_COUNT = "visit_count";
const std::string PhotoColumn::PHOTO_LCD_VISIT_COUNT = "lcd_visit_count";
const std::string PhotoColumn::PHOTO_FILE_SOURCE_TYPE = "file_source_type";
const std::string PhotoColumn::PHOTO_VIDEO_MODE = "video_mode";
const std::string PhotoColumn::PHOTO_IS_CRITICAL =  "is_critical";
const std::string PhotoColumn::PHOTO_CRITICAL_TYPE =  "critical_type";  // abandoned
const std::string PhotoColumn::PHOTO_RISK_STATUS =  "photo_risk_status";
const std::string PhotoColumn::PHOTO_IS_RECENT_SHOW = "is_recent_show";
const std::string PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME = "xt_style_template_name";
const std::string PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER = "xt_style_template_number";
const std::string PhotoColumn::PHOTO_HAS_APPLINK = "has_applink";
const std::string PhotoColumn::PHOTO_APPLINK = "applink";
const std::string PhotoColumn::PHOTO_CHANGE_TIME = "change_time";
const std::string PhotoColumn::PHOTO_TRANSCODE_TIME = "transcode_time";
const std::string PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE = "trans_code_file_size";
const std::string PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE = "exist_compatible_duplicate";
// 子弹时间兜底转码字段：file_active 取值 0=无效/1=有效/2=访问过图片/3=访问过视频
const std::string PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME = "livephoto_4d_transcode_time";
const std::string PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE = "livephoto_4d_transcode_file_size";
const std::string PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE =
    "exist_livephoto_4d_compatible_duplicate";
const std::string PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION =
    "livephoto_4d_transcode_cover_position";
const std::string PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE = "livephoto_4d_transcode_file_active";
const std::string PhotoColumn::PHOTO_ASPECT_RATIO = "aspect_ratio";
const std::string PhotoColumn::PHOTO_EDIT_DATA_EXIST = "edit_data_exist";
const std::string PhotoColumn::PHOTO_DATE_ADDED_YEAR = "date_added_year";
const std::string PhotoColumn::PHOTO_DATE_ADDED_MONTH = "date_added_month";
const std::string PhotoColumn::PHOTO_DATE_ADDED_DAY = "date_added_day";

const std::string PhotoColumn::SUPPORTED_DEFERRED_EFFECTS = "supported_defferred_effects";
const std::string PhotoColumn::DEFERRED_EFFECT_STATUS = "deferred_effect_status";

const std::string PhotoColumn::PHOTO_FILE_INODE = "inode";
const std::string PhotoColumn::PHOTO_STORAGE_PATH = "storage_path";

const std::string PhotoColumn::IS_STYLE_PHOTO = "is_style_photo";
const std::string PhotoColumn::PHOTO_CLOUD_ID_INDEX = "cloud_id_index";
const std::string PhotoColumn::PHOTO_DATE_YEAR_INDEX = "date_year_index";
const std::string PhotoColumn::PHOTO_DATE_MONTH_INDEX = "date_month_index";
const std::string PhotoColumn::PHOTO_DATE_DAY_INDEX = "date_day_index";
const std::string PhotoColumn::PHOTO_SCHPT_ADDED_INDEX = "idx_schpt_date_added";
// index of date_added for photo table
const std::string PhotoColumn::PHOTO_SCHPT_PHOTO_DATEADDED_INDEX = "idx_schpt_date_added_new";
const std::string PhotoColumn::PHOTO_SCHPT_ADDED_ALBUM_INDEX = "idx_schpt_date_added_album";
const std::string PhotoColumn::PHOTO_SCHPT_ALBUM_GENERAL_INDEX = "idx_schpt_album_general";
const std::string PhotoColumn::PHOTO_SCHPT_ALBUM_INDEX = "idx_schpt_album";
const std::string PhotoColumn::PHOTO_SCHPT_MEDIA_TYPE_INDEX = "idx_schpt_media_type";
const std::string PhotoColumn::PHOTO_SCHPT_DAY_INDEX = "idx_schpt_date_day";
const std::string PhotoColumn::PHOTO_HIDDEN_TIME_INDEX = "hidden_time_index";
const std::string PhotoColumn::PHOTO_SCHPT_HIDDEN_TIME_INDEX = "idx_schpt_hidden_time";
const std::string PhotoColumn::PHOTO_FAVORITE_INDEX = "idx_photo_is_favorite";
const std::string PhotoColumn::PHOTO_DISPLAYNAME_INDEX = "idx_display_name";
const std::string PhotoColumn::PHOTO_SCHPT_READY_INDEX = "idx_schpt_thumbnail_ready";
const std::string PhotoColumn::PHOTO_BURSTKEY_INDEX = "idx_burstkey";
const std::string PhotoColumn::PHOTO_SCHPT_MEDIA_TYPE_COUNT_READY_INDEX = "idx_schpt_media_type_ready";
const std::string PhotoColumn::PHOTO_SCHPT_DATE_YEAR_COUNT_READY_INDEX = "idx_schpt_date_year_ready";
const std::string PhotoColumn::PHOTO_SCHPT_DATE_MONTH_COUNT_READY_INDEX = "idx_schpt_date_month_ready";
const std::string PhotoColumn::PHOTO_SCHPT_CLOUD_ENHANCEMENT_ALBUM_INDEX = "idx_schpt_cloud_enhancement_album_index";
const std::string PhotoColumn::LATITUDE_INDEX = "idx_latitude";
const std::string PhotoColumn::LONGITUDE_INDEX = "idx_longtitude";
const std::string PhotoColumn::PHOTO_SORT_MEDIA_TYPE_DATE_ADDED_INDEX = "idx_photo_sort_media_type_date_added";
const std::string PhotoColumn::PHOTO_SORT_MEDIA_TYPE_DATE_TAKEN_INDEX = "idx_photo_sort_media_type_date_taken";
const std::string PhotoColumn::PHOTO_SORT_IN_ALBUM_DATE_ADDED_INDEX = "idx_photo_sort_in_album_date_added";
const std::string PhotoColumn::PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX = "idx_photo_sort_in_album_date_taken";
const std::string PhotoColumn::PHOTO_SORT_IN_ALBUM_SIZE_INDEX = "idx_photo_sort_in_album_size";
const std::string PhotoColumn::PHOTO_SORT_MEDIA_TYPE_SIZE_INDEX = "idx_photo_sort_media_type_size";
const std::string PhotoColumn::PHOTO_SORT_IN_ALBUM_DISPLAY_NAME_INDEX = "idx_photo_sort_in_album_display_name";
const std::string PhotoColumn::PHOTO_SORT_MEDIA_TYPE_DISPLAY_NAME_INDEX = "idx_photo_sort_media_type_display_name";
const std::string PhotoColumn::PHOTO_QUERY_THUMBNAIL_WHITE_BLOCKS_INDEX = "idx_query_thumbnail_white_blocks_num";
const std::string PhotoColumn::PHOTO_SHOOTING_MODE_ALBUM_GENERAL_INDEX = "idx_shooting_mode_album_general";
const std::string PhotoColumn::PHOTO_BURST_MODE_ALBUM_INDEX = "idx_burst_mode_album";
const std::string PhotoColumn::PHOTO_FRONT_CAMERA_ALBUM_INDEX = "idx_front_camera_album";
const std::string PhotoColumn::PHOTO_RAW_IMAGE_ALBUM_INDEX = "idx_raw_image_album";
const std::string PhotoColumn::PHOTO_MOVING_PHOTO_ALBUM_INDEX = "idx_moving_photo_album";
const std::string PhotoColumn::PHOTO_SCHPT_SHARE_DATE_ADDED_INDEX = "idx_schpt_share_date_added";

const std::string PhotoColumn::PHOTO_DATE_YEAR_FORMAT = "%Y";
const std::string PhotoColumn::PHOTO_DATE_MONTH_FORMAT = "%Y%m";
const std::string PhotoColumn::PHOTO_DATE_DAY_FORMAT = "%Y%m%d";
const std::string PhotoColumn::PHOTO_DETAIL_TIME_FORMAT = "%Y:%m:%d %H:%M:%S";

const std::string PhotoColumn::PHOTOS_TABLE = "Photos";
const std::string PhotoColumn::TAB_OLD_PHOTOS_TABLE = "tab_old_photos";
const std::string PhotoColumn::TAB_ASSET_AND_ALBUM_OPERATION_TABLE = "tab_asset_and_album_operation";


const std::string PhotoColumn::HIGHLIGHT_TABLE = "tab_analysis_video_label";
const std::string PhotoColumn::MEDIA_DATA_DB_HIGHLIGHT_TRIGGER = "trigger_generate_thumbnail";

const std::string PhotoColumn::PHOTO_URI_PREFIX = "file://media/Photo/";
const std::string PhotoColumn::DEFAULT_PHOTO_URI = "file://media/Photo";
const std::string PhotoColumn::PHOTO_CACHE_URI_PREFIX = "file://media/Photo/cache/";
const std::string PhotoColumn::PHOTO_TYPE_URI = "/Photo";
const std::string PhotoColumn::HIGHTLIGHT_COVER_URI = "/highlight";
const std::string PhotoColumn::HIGHTLIGHT_URI = "/highlight/video";
const std::string PhotoColumn::HIDDEN_PHOTO_URI_PREFIX = "file://media/hiddenPhoto/";
const std::string PhotoColumn::TRASHED_PHOTO_URI_PREFIX = "file://media/trashedPhoto/";

const std::string PhotoColumn::PHOTO_CLOUD_URI_PREFIX = "file://cloudsync/Photo/";
const std::string PhotoColumn::PHOTO_CLOUD_TRIGGER_PREFIX = "file://cloudsync/triggerGeneration/";
const std::string PhotoColumn::PHOTO_GALLERY_CLOUD_URI_PREFIX = "file://cloudsync/gallery/Photo/";
const std::string PhotoColumn::PHOTO_THM_DOWNLOAD_URI_PREFIX = "file://cloudsync/Photo/Thm/";

const std::string PhotoColumn::PHOTO_HEIGHT_ERROR_URI_PREFIX = "file://cloudsync/Photo/HeightError/";
const std::string PhotoColumn::PHOTO_DOWNLOAD_SUCCEED_URI_PREFIX = "file://cloudsync/Photo/DownloadSucceed/";

const std::string PhotoColumn::PHOTO_CLOUD_GALLERY_REBUILD_URI_PREFIX = "file://cloudsync/gallery/rebuild/";

const std::string PhotoColumn::PHOTO_REQUEST_PICTURE = "file://media/Photo/picture/";
const std::string PhotoColumn::PHOTO_REQUEST_PICTURE_BUFFER = "file://media/Photo/pictureBuffer/";

const std::string PhotoColumn::PHOTO_SOUTH_DEVICE_TYPE = "south_device_type";
const std::string PhotoColumn::CLOUD_TYPE = "cloud_type";
const std::string PhotoColumn::PHOTO_FILE_HIDDEN = "file_hidden";

const std::string PhotoColumn::UNIQUE_ID = "unique_id";

const std::string PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS = "livephoto_4d_status";
const std::string PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR = "livephoto_4d_latest_pair";
const std::string PhotoColumn::LOCAL_ASSET_SIZE = "local_asset_size";
const std::string PhotoColumn::PHOTO_NEED_THUMBNAIL = "need_thumbnail";
const std::string PhotoColumn::ATTACHMENT_SIZE = "attachment_size";
const std::string PhotoColumn::COMPRESSION_QUALITY = "compression_quality";
const std::string PhotoColumn::MUSIC_MASTER_MODE = "music_master_mode";

const std::string PhotoColumn::C2PA_CONFIG_INFO = "c2pa_config_info";
const std::string PhotoColumn::PHOTO_ACCOUNT_ID = "account_id";

const std::string PhotoColumn::LCD_ASPECT_RATIO = "lcd_aspect_ratio";
const std::string PhotoColumn::PHOTO_LCD_FILE_SIZE = "lcd_file_size";

const std::string PhotoColumn::PHOTO_IS_SHARED = "is_shared";
const std::string PhotoColumn::PHOTO_SHARE_OWNER_INFO = "share_owner_info";
const std::string PhotoColumn::PHOTO_SHARE_ALBUM_OWNER = "share_album_owner";
const std::string PhotoColumn::PHOTO_VISIBILITY = "photo_visibility";
const std::string PhotoColumn::PHOTO_SHARE_RISK_STATUS = "share_risk_status";
const std::string PhotoColumn::PHOTO_SHARE_RISK_TYPE = "share_risk_type";
const std::string PhotoColumn::PHOTO_SHARE_DATE_DAY = "share_date_day";
const std::string PhotoColumn::PHOTO_SHARE_GROUP = "share_group";
const std::string PhotoColumn::LOCAL_ENHANCEMENT_ABILITY = "local_enhancement_ability";
const std::string PhotoColumn::LOCAL_ENHANCEMENT_STATUS = "local_enhancement_status";

const std::set<std::string> PhotoColumn::DEFAULT_FETCH_COLUMNS = {
    PHOTO_SUBTYPE, PHOTO_BURST_KEY, PHOTO_TRANS_CODE_FILE_SIZE, PHOTO_SHOOTING_MODE_TAG,
    PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE, PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE,
};

const std::string PhotoColumn::CLONE_FILE_INFO_PATH = "path";
const std::string PhotoColumn::CLONE_FILE_INFO_NEW_PATH = "new_path";

const std::set<std::string> PhotoColumn::PHOTO_COLUMNS = {
    PhotoColumn::PHOTO_ORIENTATION, PhotoColumn::PHOTO_LATITUDE, PhotoColumn::PHOTO_LONGITUDE,
    PhotoColumn::PHOTO_HEIGHT, PhotoColumn::PHOTO_WIDTH, PhotoColumn::PHOTO_LCD_VISIT_TIME, PhotoColumn::PHOTO_POSITION,
    PhotoColumn::PHOTO_DIRTY, PhotoColumn::PHOTO_CLOUD_ID, PhotoColumn::CAMERA_SHOT_KEY, PhotoColumn::PHOTO_ALL_EXIF,
    PhotoColumn::PHOTO_USER_COMMENT, PhotoColumn::PHOTO_DATE_YEAR, PhotoColumn::PHOTO_DATE_MONTH,
    PhotoColumn::PHOTO_DATE_DAY, PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::PHOTO_CLEAN_FLAG,
    PhotoColumn::PHOTO_SHOOTING_MODE, PhotoColumn::PHOTO_SHOOTING_MODE_TAG, PhotoColumn::PHOTO_THUMB_STATUS,
    PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, PhotoColumn::PHOTO_LCD_SIZE,
    PhotoColumn::PHOTO_THUMB_SIZE, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_FRONT_CAMERA,
    PhotoColumn::PHOTO_BURST_COVER_LEVEL, PhotoColumn::PHOTO_BURST_KEY, PhotoColumn::PHOTO_COVER_POSITION,
    PhotoColumn::PHOTO_THUMBNAIL_READY, PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, PhotoColumn::PHOTO_DETAIL_TIME,
    PhotoColumn::PHOTO_CE_AVAILABLE, PhotoColumn::PHOTO_OWNER_ALBUM_ID, PhotoColumn::SUPPORTED_WATERMARK_TYPE,
    PhotoColumn::PHOTO_THUMBNAIL_VISIBLE, PhotoColumn::PHOTO_QUALITY, PhotoColumn::PHOTO_IS_AUTO,
    PhotoColumn::PHOTO_MEDIA_SUFFIX, PhotoColumn::PHOTO_IS_RECENT_SHOW, PhotoColumn::PHOTO_IS_RECTIFICATION_COVER,
    PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME,
    PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER,
    PhotoColumn::PHOTO_EXIF_ROTATE, PhotoColumn::PHOTO_HAS_APPLINK, PhotoColumn::PHOTO_APPLINK,
    PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, PhotoColumn::PHOTO_COMPOSITE_DISPLAY_STATUS,
    PhotoColumn::PHOTO_HDR_MODE,
    PhotoColumn::PHOTO_STORAGE_PATH, PhotoColumn::PHOTO_FILE_SOURCE_TYPE, PhotoColumn::PHOTO_ASPECT_RATIO,
    PhotoColumn::PHOTO_CHANGE_TIME, PhotoColumn::PHOTO_IS_CRITICAL, PhotoColumn::PHOTO_RISK_STATUS,
    PhotoColumn::PHOTO_DATE_ADDED_YEAR, PhotoColumn::PHOTO_DATE_ADDED_MONTH, PhotoColumn::PHOTO_DATE_ADDED_DAY,
    PhotoColumn::UNIQUE_ID, PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
    PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, PhotoColumn::PHOTO_HIDDEN_TIME, PhotoColumn::LOCAL_ASSET_SIZE,
    PhotoColumn::PHOTO_FILE_HIDDEN, PhotoColumn::PHOTO_NEED_THUMBNAIL, PhotoColumn::ATTACHMENT_SIZE,
    PhotoColumn::PHOTO_LCD_FILE_SIZE, PhotoColumn::COMPRESSION_QUALITY, PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE,
    PhotoColumn::PHOTO_TRANSCODE_TIME, PhotoColumn::PHOTO_IS_SHARED, PhotoColumn::PHOTO_SHARE_OWNER_INFO,
    PhotoColumn::PHOTO_SHARE_ALBUM_OWNER, PhotoColumn::PHOTO_VISIBILITY, PhotoColumn::PHOTO_SHARE_RISK_STATUS,
    PhotoColumn::PHOTO_SHARE_RISK_TYPE, PhotoColumn::PHOTO_SHARE_DATE_DAY, PhotoColumn::PHOTO_SHARE_GROUP,
    PhotoColumn::C2PA_CONFIG_INFO, PhotoColumn::PHOTO_ACCOUNT_ID, PhotoColumn::MUSIC_MASTER_MODE,
    PhotoColumn::LOCAL_ENHANCEMENT_ABILITY,
    PhotoColumn::LOCAL_ENHANCEMENT_STATUS,
    PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME, PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE,
    PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE, PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION,
    PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE, PhotoColumn::SUPPORTED_DEFERRED_EFFECTS,
    PhotoColumn::DEFERRED_EFFECT_STATUS,

};

bool PhotoColumn::IsPhotoColumn(const std::string &columnName)
{
    if (columnName == CONST_MEDIA_COLUMN_COUNT) {
        return true;
    }
    return (PHOTO_COLUMNS.find(columnName) != PHOTO_COLUMNS.end()) ||
        (MEDIA_COLUMNS.find(columnName) != MEDIA_COLUMNS.end());
}

std::string PhotoColumn::CheckUploadPhotoColumns()
{
    // Since date_modified has been checked in mdirty and fdirty, omit it here.
    const std::vector<std::string> uploadPhotoColumns = {
        MEDIA_FILE_PATH, MEDIA_SIZE, MEDIA_NAME, MEDIA_TYPE, MEDIA_MIME_TYPE, MEDIA_OWNER_PACKAGE,
        MEDIA_OWNER_APPID, MEDIA_DEVICE_NAME, MEDIA_DATE_ADDED, MEDIA_DATE_TAKEN, MEDIA_DURATION,
        MEDIA_IS_FAV, MEDIA_DATE_TRASHED, MEDIA_DATE_DELETED, MEDIA_HIDDEN, PHOTO_META_DATE_MODIFIED,
        PHOTO_ORIENTATION, PHOTO_LATITUDE, PHOTO_LONGITUDE, PHOTO_HEIGHT, PHOTO_WIDTH, PHOTO_SUBTYPE,
        PHOTO_USER_COMMENT, PHOTO_DATE_YEAR, PHOTO_DATE_MONTH, PHOTO_DATE_DAY, PHOTO_DETAIL_TIME,
        PHOTO_SHOOTING_MODE, PHOTO_SHOOTING_MODE_TAG, MOVING_PHOTO_EFFECT_MODE, PHOTO_COVER_POSITION,
        PHOTO_ORIGINAL_SUBTYPE, PHOTO_OWNER_ALBUM_ID, PHOTO_SOURCE_PATH, PHOTO_IS_RECTIFICATION_COVER,
        PHOTO_STRONG_ASSOCIATION, PHOTO_HDR_MODE,
    };

    std::string result = "(";
    size_t size = uploadPhotoColumns.size();
    for (size_t i = 0; i < size; i++) {
        std::string column = uploadPhotoColumns[i];
        if (i != size - 1) {
            result += "new." + column + " <> old." + column + " OR ";
        } else {
            result += "new." + column + " <> old." + column + ")";
        }
    }
    return result;
}

std::string PhotoColumn::CheckMetaRecoveryPhotoColumns()
{
    const std::vector<std::string> metaDirtyPhotoColumns = {
        MEDIA_DATE_MODIFIED, MEDIA_FILE_PATH, MEDIA_SIZE, MEDIA_TYPE, MEDIA_MIME_TYPE, MEDIA_OWNER_PACKAGE,
        MEDIA_OWNER_APPID, MEDIA_DEVICE_NAME, MEDIA_DATE_ADDED, MEDIA_DATE_TAKEN, MEDIA_DURATION, MEDIA_IS_FAV,
        MEDIA_DATE_TRASHED, MEDIA_DATE_DELETED, MEDIA_HIDDEN, PHOTO_META_DATE_MODIFIED, PHOTO_ORIENTATION,
        PHOTO_LATITUDE, PHOTO_LONGITUDE, PHOTO_HEIGHT, PHOTO_WIDTH, PHOTO_SUBTYPE, PHOTO_USER_COMMENT,
        PHOTO_DATE_YEAR, PHOTO_DATE_MONTH, PHOTO_DATE_DAY, PHOTO_SHOOTING_MODE, PHOTO_SHOOTING_MODE_TAG,
        PHOTO_OWNER_ALBUM_ID, PHOTO_SOURCE_PATH, MOVING_PHOTO_EFFECT_MODE, PHOTO_COVER_POSITION, PHOTO_ORIGINAL_SUBTYPE,
        PHOTO_CLOUD_ID, PHOTO_POSITION, PHOTO_DIRTY, PHOTO_SYNC_STATUS, PHOTO_CLOUD_VERSION, PHOTO_CLEAN_FLAG,
    };

    std::string result = "(";
    size_t size = metaDirtyPhotoColumns.size();
    for (size_t i = 0; i < size; i++) {
        std::string column = metaDirtyPhotoColumns[i];
        if (i != size - 1) {
            result += "new." + column + " <> old." + column + " OR ";
        } else {
            result += "new." + column + " <> old." + column + ")";
        }
    }
    return result;
}

const std::string PhotoExtColumn::PHOTOS_EXT_TABLE = "tab_photos_ext";

const std::string PhotoExtColumn::PHOTO_ID = "photo_id";
const std::string PhotoExtColumn::THUMBNAIL_SIZE = "thumbnail_size";
const std::string PhotoExtColumn::EDITDATA_SIZE = "editdata_size";
const std::string PhotoExtColumn::LCD_FILE_MODIFY_TIME = "lcd_file_modify_time";
const std::string PhotoExtColumn::LCD_USING_STATUS = "lcd_using_status";
const std::string PhotoExtColumn::LCD_DOWNLOAD_RETRY_COUNTS = "lcd_download_retry_counts";
const std::string PhotoExtColumn::LCD_DOWNLOAD_RETRY_TIME = "lcd_download_retry_time";
const std::string PhotoExtColumn::THUMB_ASTC = "thumb_astc";

}  // namespace Media
}  // namespace OHOS
