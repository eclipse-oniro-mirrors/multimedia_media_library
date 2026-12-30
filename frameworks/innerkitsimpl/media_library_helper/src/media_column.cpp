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

const std::string PhotoColumn::PHOTO_DATE_YEAR_FORMAT = "%Y";
const std::string PhotoColumn::PHOTO_DATE_MONTH_FORMAT = "%Y%m";
const std::string PhotoColumn::PHOTO_DATE_DAY_FORMAT = "%Y%m%d";
const std::string PhotoColumn::PHOTO_DETAIL_TIME_FORMAT = "%Y:%m:%d %H:%M:%S";

const std::string PhotoColumn::PHOTO_URI_PREFIX = "file://media/Photo/";
const std::string PhotoColumn::DEFAULT_PHOTO_URI = "file://media/Photo";
const std::string PhotoColumn::PHOTO_CACHE_URI_PREFIX = "file://media/Photo/cache/";
const std::string PhotoColumn::PHOTO_TYPE_URI = "/Photo";
const std::string PhotoColumn::HIGHTLIGHT_COVER_URI = "/highlight";
const std::string PhotoColumn::HIGHTLIGHT_URI = "/highlight/video";
const std::string PhotoColumn::HIDDEN_PHOTO_URI_PREFIX = "file://media/hiddenPhoto/";
const std::string PhotoColumn::TRASHED_PHOTO_URI_PREFIX = "file://media/trashedPhoto/";

const std::string PhotoColumn::PHOTO_CLOUD_URI_PREFIX = "file://cloudsync/Photo/";
const std::string PhotoColumn::PHOTO_GALLERY_CLOUD_URI_PREFIX = "file://cloudsync/gallery/Photo/";
const std::string PhotoColumn::PHOTO_THM_DOWNLOAD_URI_PREFIX = "file://cloudsync/Photo/Thm/";

const std::string PhotoColumn::PHOTO_HEIGHT_ERROR_URI_PREFIX = "file://cloudsync/Photo/HeightError/";
const std::string PhotoColumn::PHOTO_DOWNLOAD_SUCCEED_URI_PREFIX = "file://cloudsync/Photo/DownloadSucceed/";

const std::string PhotoColumn::PHOTO_CLOUD_GALLERY_REBUILD_URI_PREFIX = "file://cloudsync/gallery/rebuild/";

const std::string PhotoColumn::PHOTO_REQUEST_PICTURE = "file://media/Photo/picture/";
const std::string PhotoColumn::PHOTO_REQUEST_PICTURE_BUFFER = "file://media/Photo/pictureBuffer/";

const std::string PhotoColumn::PHOTO_HAS_ASTC = "has_astc"; // This attribute has been replaced by "thumbnail_ready"
const std::string PhotoColumn::PHOTO_CRITICAL_TYPE =  "critical_type";   // abandoned
// Non-Photos-table-column constant (camera capability config key), not part of the X-macro list
const std::string PhotoColumn::SUPPORT_LUMINANCE_TRANSFER = "support_luminance_transfer";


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

const std::string PhotoColumn::PHOTOS_TABLE = "Photos";
const std::string PhotoColumn::TAB_OLD_PHOTOS_TABLE = "tab_old_photos";
const std::string PhotoColumn::TAB_ASSET_AND_ALBUM_OPERATION_TABLE = "tab_asset_and_album_operation";

const std::string PhotoColumn::HIGHLIGHT_TABLE = "tab_analysis_video_label";
const std::string PhotoColumn::MEDIA_DATA_DB_HIGHLIGHT_TRIGGER = "trigger_generate_thumbnail";

const std::string PhotoColumn::CLOUD_TYPE = "cloud_type";

const std::string PhotoColumn::LCD_ASPECT_RATIO = "lcd_aspect_ratio";

// X-macro generated column definitions (photo_table_columns.h)
PHOTO_TABLE_COLUMN_LIST(PHOTO_TABLE_COLUMN_DEFINE)

const std::set<std::string> PhotoColumn::DEFAULT_FETCH_COLUMNS = {
    PHOTO_SUBTYPE, PHOTO_BURST_KEY, PHOTO_TRANS_CODE_FILE_SIZE, PHOTO_SHOOTING_MODE_TAG,
    PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE, PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE,
};

const std::string PhotoColumn::CLONE_FILE_INFO_PATH = "path";
const std::string PhotoColumn::CLONE_FILE_INFO_NEW_PATH = "new_path";

// X-macro 列（inPhotoColumns==1）由 photo_table_columns.h 清单统一生成。
const std::set<std::string> PhotoColumn::PHOTO_COLUMNS = {
    PHOTO_TABLE_COLUMN_LIST(PHOTO_TABLE_COLUMN_ENTRY)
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
