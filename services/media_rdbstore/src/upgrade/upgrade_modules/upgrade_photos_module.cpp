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

#define MLOG_TAG "Media_Upgrade"

#include "media_library_upgrade_macros.h"
#include "media_library_upgrade_helper.h"
#include "upgrade_photos_sqls.h"
#include "media_log.h"
#include "rdb_store.h"
#include "medialibrary_db_const.h"

namespace OHOS {
namespace Media {
using namespace std;
#define PHOTOS_MODULE_NAME "Photos"
// ADD Photos Table Upgrade Code HERE

static vector<pair<int32_t, int32_t>> AddPhotoRiskStatusColumnsAndDeleteCritical(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_RISK_STATUS, "INT DEFAULT 0 NOT NULL")
                           .DropColumn(TABLE_PHOTOS, COLUMN_CRITICAL_TYPE)
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_PHOTO_RISK_STATUS,
    "Photos", AddPhotoRiskStatusColumnsAndDeleteCritical);

static vector<pair<int32_t, int32_t>> AddPhotoMusicMasterModeColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_MUSIC_MASTER_MODE, "INT DEFAULT 0 NOT NULL")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_MUSIC_MASTER_MODE_COLUMN,
    PHOTOS_MODULE_NAME, AddPhotoMusicMasterModeColumn);
static vector<pair<int32_t, int32_t>> AddPhotoNeedThumbnailColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_NEED_THUMBNAIL, "INT DEFAULT 1 NOT NULL")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_NEED_THUMBNAIL, PHOTOS_MODULE_NAME, AddPhotoNeedThumbnailColumn);

static vector<pair<int32_t, int32_t>> AddAttachmentSizeColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_ATTACHMENT_SIZE, "BIGINT DEFAULT 0 NOT NULL")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_ATTACHMENT_SIZE_COLUMN, PHOTOS_MODULE_NAME, AddAttachmentSizeColumn);

static vector<pair<int32_t, int32_t>> AddPhotoLocalEnhancementColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_LOCAL_ENHANCEMENT_ABILITY, "INT DEFAULT 0 NOT NULL")
                           .AddColumn(TABLE_PHOTOS, COLUMN_LOCAL_ENHANCEMENT_STATUS, "INT DEFAULT 0 NOT NULL")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, false);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_LOCAL_ENHANCEMENT_COLUMN,
    PHOTOS_MODULE_NAME, AddPhotoLocalEnhancementColumn);

static vector<pair<int32_t, int32_t>> UpdateIndexsOnPhotos(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DATE_ADDED_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DATE_ADDED_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DISPLAY_NAME_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DISPLAY_NAME_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_SIZE_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_SIZE_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_DATE_ADDED_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_DATE_ADDED_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_DATE_TAKEN_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_DATE_TAKEN_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_DISPLAY_NAME_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_DISPLAY_NAME_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_SIZE_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_SIZE_INDEX)
                           .DropIndex(INDEX_PHOTO_FAVORITE_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_FAVORITE_INDEX)
                           .DropIndex(INDEX_PHOTO_SHOOTING_MODE_ALBUM_GENERAL_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SHOOTING_MODE_ALBUM_GENERAL_INDEX)
                           .DropIndex(INDEX_PHOTO_MOVING_PHOTO_ALBUM_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_MOVING_PHOTO_ALBUM_INDEX)
                           .DropIndex(INDEX_PHOTO_RAW_IMAGE_ALBUM_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_RAW_IMAGE_ALBUM_INDEX)
                           .DropIndex(INDEX_PHOTO_SCHPT_PHOTO_DATEADDED_INDEX)
                           .AddRawSql(SQL_UPGRADE_INDEX_SCTHP_PHOTO_DATEADDED)
                           .DropIndex(INDEX_PHOTO_SCHPT_HIDDEN_TIME_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_HIDDEN_TIME_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_LPATH_INDEX)
                           .Build();

    return UpgradeHelper::ExecuteCommands(commands, store, true);
}

REGISTER_ASYNC_UPGRADE_MODULE_TASK(VERSION_ADD_TAB_COVER_RECORD_AND_INDEX, PHOTOS_MODULE_NAME, UpdateIndexsOnPhotos)

static vector<pair<int32_t, int32_t>> AddPhotoCompressionQualityColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_COMPRESSION_QUALITY, "INT DEFAULT -1").Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_PHOTO_COMPRESSION_QUALITY, PHOTOS_MODULE_NAME,
    AddPhotoCompressionQualityColumn);

static vector<pair<int32_t, int32_t>> AddPhotosShareColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_IS_SHARED, "INT DEFAULT 0 NOT NULL")
                           .AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_SHARE_OWNER_INFO, "TEXT DEFAULT NULL")
                           .AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_SHARE_ALBUM_OWNER, "TEXT DEFAULT NULL")
                           .AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_VISIBILITY, "INT DEFAULT 0 NOT NULL")
                           .AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_SHARE_RISK_STATUS, "INT NOT NULL DEFAULT 0")
                           .AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_SHARE_RISK_TYPE, "TEXT DEFAULT NULL")
                           .AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_SHARE_DATE_DAY, "BIGINT NOT NULL DEFAULT 0")
                           .AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_SHARE_GROUP, "BIGINT NOT NULL DEFAULT 0")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_UPDATE_TAB_PHOTOS_SHARE, PHOTOS_MODULE_NAME, AddPhotosShareColumn);

static vector<pair<int32_t, int32_t>> AddPhotoC2PAConfigInfoColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_C2PA_CONFIG_INFO, "TEXT").Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_PHOTO_C2PA_CONFIG_INFO, PHOTOS_MODULE_NAME,
    AddPhotoC2PAConfigInfoColumn);

static vector<pair<int32_t, int32_t>> UpdatePositionIndexesOnPhotos(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DATE_ADDED_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DATE_ADDED_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DISPLAY_NAME_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DISPLAY_NAME_INDEX)
                           .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_SIZE_INDEX)
                           .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_SIZE_INDEX)
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_ASYNC_UPGRADE_MODULE_TASK(VERSION_UPDATE_POSITION_INDEX_ON_PHOTO, PHOTOS_MODULE_NAME,
    UpdatePositionIndexesOnPhotos);

static vector<pair<int32_t, int32_t>> UpdateIndexedWithIsShared(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder
        .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DATE_ADDED_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DATE_ADDED_INDEX)
        .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX)
        .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_DISPLAY_NAME_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_DISPLAY_NAME_INDEX)
        .DropIndex(INDEX_PHOTO_SORT_IN_ALBUM_SIZE_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_IN_ALBUM_SIZE_INDEX)
        .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_DATE_ADDED_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_DATE_ADDED_INDEX)
        .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_DATE_TAKEN_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_DATE_TAKEN_INDEX)
        .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_DISPLAY_NAME_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_DISPLAY_NAME_INDEX)
        .DropIndex(INDEX_PHOTO_SORT_MEDIA_TYPE_SIZE_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SORT_MEDIA_TYPE_SIZE_INDEX)
        .DropIndex(INDEX_PHOTO_SCHPT_PHOTO_DATEADDED_INDEX)
        .AddRawSql(SQL_UPGRADE_INDEX_SCTHP_PHOTO_DATEADDED)
        .DropIndex(INDEX_PHOTO_SCHPT_HIDDEN_TIME_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_HIDDEN_TIME_INDEX)
        .DropIndex(INDEX_BURST_MODE_ALBUM)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_BURST_MODE_ALBUM_INDEX)
        .DropIndex(INDEX_FRONT_CAMERA_ALBUM)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_FRONT_CAMERA_ALBUM_INDEX)
        .DropIndex(INDEX_PHOTO_MOVING_PHOTO_ALBUM_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_MOVING_PHOTO_ALBUM_INDEX)
        .DropIndex(INDEX_PHOTO_RAW_IMAGE_ALBUM_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_RAW_IMAGE_ALBUM_INDEX)
        .DropIndex(INDEX_QUERY_THUBNAIL_WHITE_BLOCKS)
        .AddRawSql(SQL_UPGRADE_CREATE_QUERY_THUMBNAIL_WHITE_BLOCKS_INDEX)
        .DropIndex(INDEX_SCHPT_DATE_DAY)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_DATE_DAY_INDEX)
        .DropIndex(INDEX_SCHPT_DATE_YEAR_READY)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_DATE_YEAR_READY_INDEX)
        .DropIndex(INDEX_SCHPT_DATE_MONTH_READY)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_DATE_MONTH_READY_INDEX)
        .DropIndex(INDEX_SCHPT_MEDIA_TYPE)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_MEDIA_TYPE_INDEX)
        .DropIndex(INDEX_SCHPT_THUBNAIL_READY)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_THUBNAIL_READY_INDEX)
        .DropIndex(INDEX_PHOTO_SHOOTING_MODE_ALBUM_GENERAL_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_SHOOTING_MODE_ALBUM_GENERAL_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_SHARE_DATE_ADDED_INDEX)
        .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_ASYNC_UPGRADE_MODULE_TASK(VERSION_ADD_IS_SHARED_TO_INDEXES, PHOTOS_MODULE_NAME,
    UpdateIndexedWithIsShared);

static vector<pair<int32_t, int32_t>> UpdateIndexedWithFavoriteIsShared(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder
        .DropIndex(INDEX_PHOTO_FAVORITE_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_PHOTO_FAVORITE_INDEX_ADD_IS_SHARED)
        .DropIndex(INDEX_LPATH_INDEX)
        .AddRawSql(SQL_UPGRADE_CREATE_LPATH_INDEX_REBUILD)
        .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_ASYNC_UPGRADE_MODULE_TASK(VERSION_ADD_FAVRATE_IS_SHARED_TO_INDEXS, PHOTOS_MODULE_NAME,
    UpdateIndexedWithFavoriteIsShared);

static vector<pair<int32_t, int32_t>> UpdateIndexedWithShareDateAddedIndexAddPosition(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder
        .DropIndex(INDEX_SCHPT_SHARE_DATE_ADDED)
        .AddRawSql(SQL_UPGRADE_CREATE_SCHPT_SHARE_DATE_ADDED_INDEX_ADD_POSITION)
        .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_ASYNC_UPGRADE_MODULE_TASK(VERSION_UPDATE_SHARE_DATE_ADDED_INDEX, PHOTOS_MODULE_NAME,
    UpdateIndexedWithShareDateAddedIndexAddPosition);

static vector<pair<int32_t, int32_t>> AddPhotoXtStyleTemplateNumberColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_XT_STYLE_TEMPLATE_NUMBER, "INT NOT NULL DEFAULT -2")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_XT_STYLE_TEMPLATE_NUMBER_COLUMN, PHOTOS_MODULE_NAME,
    AddPhotoXtStyleTemplateNumberColumn);

static vector<pair<int32_t, int32_t>> AddPhotoAccountIdColumn(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_PHOTO_ACCOUNT_ID, "INT NOT NULL DEFAULT 0")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_PHOTO_ACCOUNT_ID_COLUMN, PHOTOS_MODULE_NAME, AddPhotoAccountIdColumn);

static vector<pair<int32_t, int32_t>> AddMultiShotColumns(NativeRdb::RdbStore &store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_PHOTOS, COLUMN_SUPPORTED_DEFERRED_EFFECTS, "INT NOT NULL DEFAULT 0")
                        .AddColumn(TABLE_PHOTOS, COLUMN_DEFERRED_EFFECT_STATUS, "INT NOT NULL DEFAULT -1")
                        .Build();
    return UpgradeHelper::ExecuteCommands(commands, store, true);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_MULTISHOT_COLUMNS, PHOTOS_MODULE_NAME, AddMultiShotColumns);
} // namespace Media
} // namespace OHOS