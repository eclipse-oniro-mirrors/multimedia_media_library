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
#include "upgrade_vision_sqls.h"
#include "media_log.h"
#include "rdb_store.h"
#include "medialibrary_db_const.h"

namespace OHOS {
namespace Media {
using namespace std;
#define VISION_MODULE_NAME "Vision"
// ADD Vision Table Upgrade Code HERE

// VERSION_ADD_VISION_TABLE: 添加分析相关表
static vector<pair<int32_t, int32_t>> VersionAddVisionTable(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.DropTable(TABLE_TAB_ANALYSIS_LABEL)
                           .AddRawSql(SQL_CREATE_TAB_ANALYSIS_OCR)
                           .AddRawSql(SQL_CREATE_TAB_ANALYSIS_LABEL)
                           .AddRawSql(SQL_CREATE_TAB_ANALYSIS_AESTHETICS)
                           .AddRawSql(SQL_CREATE_TAB_ANALYSIS_TOTAL)
                           .AddRawSql(SQL_CREATE_VISION_UPDATE_TRIGGER)
                           .AddRawSql(SQL_CREATE_VISION_DELETE_TRIGGER)
                           .AddRawSql(SQL_CREATE_VISION_INSERT_TRIGGER)
                           .AddRawSql(SQL_INIT_TAB_ANALYSIS_TOTAL)
                           .Build();

    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_VISION_TABLE, VISION_MODULE_NAME, VersionAddVisionTable)

static vector<pair<int32_t, int32_t>> VersionAddCaptionTable(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.AddRawSql(SQL_UPGRADE_CREATE_TAB_ANALYSIS_CAPTION)
                           .AddColumn(TABLE_TAB_ANALYSIS_TOTAL, COLUMN_ANALYSIS_CAPTION, "INT NOT NULL DEFAULT 0")
                           .DropTrigger(TRIGGER_ANALYSIS_UPDATE_SEARCH_TRIGGER)
                           .AddRawSql(SQL_UPGRADE_CREATE_ANALYSIS_UPDATE_SEARCH_TRIGGER)
                           .Build();

    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_ANALYSIS_CAPTION_TABLE, VISION_MODULE_NAME, VersionAddCaptionTable)

static vector<pair<int32_t, int32_t>> AddOcrTimeSubtype(NativeRdb::RdbStore &store)
{
    // add column
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_TAB_ANALYSIS_OCR, COLUMN_OCR_TIME, "BIGINT NOT NULL DEFAULT 0")
                        .AddColumn(TABLE_TAB_ANALYSIS_OCR, COLUMN_OCR_SUBTYPE, "TEXT")
                        .Build();
    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_OCR_TIME_SUBTYPE, VISION_MODULE_NAME, AddOcrTimeSubtype)

static vector<pair<int32_t, int32_t>> VersionAddClsSched(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_TAB_ANALYSIS_OCR, COLUMN_IS_CLS_SCHED, "INT DEFAULT 0")
                           .AddColumn(TABLE_TAB_ANALYSIS_OCR, COLUMN_IS_SHEET, "INT DEFAULT 0")
                           .AddColumn(TABLE_TAB_ANALYSIS_OCR, COLUMN_CLS_SCHED_VERSION, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_TOTAL, COLUMN_CLS_SCHED, "INT NOT NULL DEFAULT 0")
                           .AddColumn(TABLE_TAB_ANALYSIS_TOTAL, COLUMN_SHEET, "INT NOT NULL DEFAULT 0")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(
    VERSION_ADD_CLS_SCHED, VISION_MODULE_NAME, VersionAddClsSched)

static vector<pair<int32_t, int32_t>> VersionAddAffectiveColumn(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_VALENCE_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_AROUSAL_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_AUTHENTICITY, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_ATMOSPHERE, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_AFFECTIVE_EMOTION, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_INTERESTINGNESS, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_CUTENESS, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_AFFECTIVE_CAPTION, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AFFECTIVE, COLUMN_AFFECTIVE_DETECTOR_VERSION, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_TOTAL, COLUMN_AFFECTIVE_DETECTOR, "INT NOT NULL DEFAULT 0")
                           .Build();

    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(VERSION_ADD_AFFECTIVE_COLUMN, VISION_MODULE_NAME, VersionAddAffectiveColumn)

static vector<pair<int32_t, int32_t>> VersionAddAestheticsVlm(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_NARRATIVE_TAGS, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_NARRATIVE_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_PORTRAIT_TAGS, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_PORTRAIT_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_COMPOSITION_TAGS, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_COMPOSITION_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_QUALITY_TAGS, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_QUALITY_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_AESTHETICS_CAPTION, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_VLM_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_AESTHETICS_SCORE, COLUMN_AESTHETICS_VLM_VERSION, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_IMAGE_FACE, COLUMN_FACIAL_EXPRESSION_SCORE, "INT")
                           .AddColumn(TABLE_TAB_ANALYSIS_IMAGE_FACE, COLUMN_FACIAL_EXPRESSION_DETAIL, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_IMAGE_FACE, COLUMN_FACIAL_EXPRESSION_VERSION, "TEXT")
                           .AddColumn(TABLE_TAB_ANALYSIS_TOTAL, COLUMN_AESTHETICS_VLM, "INT NOT NULL DEFAULT 0")
                           .AddColumn(TABLE_TAB_ANALYSIS_TOTAL, COLUMN_FACIAL_DETECTION, "INT NOT NULL DEFAULT 0")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(
    VERSION_ADD_AESTHETICS_VLM, VISION_MODULE_NAME, VersionAddAestheticsVlm)

static vector<pair<int32_t, int32_t>> VersionAddMainCharacterArea(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_TAB_ANALYSIS_SALIENCY_DETECT, COLUMN_MAIN_CHARACTER_AREA,
                                "BLOB DEFAULT NULL")
                           .AddColumn(TABLE_TAB_ANALYSIS_SALIENCY_DETECT, COLUMN_MAIN_CHARACTER_VERSION,
                                "TEXT DEFAULT NULL")
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(
    VERSION_ADD_MAIN_CHARACTER_AREA, VISION_MODULE_NAME, VersionAddMainCharacterArea)

// VERSION_ADD_PHOTO_BEHAVIOR_INFO: 新建情绪唤醒事件表
static vector<pair<int32_t, int32_t>> VersionAddPhotoBehaviorInfo(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.AddRawSql(SQL_UPGRADE_CREATE_TAB_ANALYSIS_PHOTO_BEHAVIOR_INFO)
                           .Build();
    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(
    VERSION_ADD_PHOTO_BEHAVIOR_INFO, VISION_MODULE_NAME, VersionAddPhotoBehaviorInfo)

static vector<pair<int32_t, int32_t>> VersionAddPetFaceColumns(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_BEAUTY_BOUNDER_VERSION, "TEXT")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_JOINT_BEAUTY_BOUNDER_X, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_JOINT_BEAUTY_BOUNDER_Y, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_JOINT_BEAUTY_BOUNDER_WIDTH, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_JOINT_BEAUTY_BOUNDER_HEIGHT, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_GROUP_VERSION, "TEXT")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_CATEGORY_ID, "INT")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_CATEGORY_PROB, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_FACE_LANDMARKS, "BLOB")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_FACE_SCORE, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_FACE_SCORE_VERSION, "TEXT")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_IS_EXCLUDED, "INT")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_FACE_CLARITY, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_FACE_LUMINANCE, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_FACE, COLUMN_PET_FACE_SATURATION, "REAL")
            .AddColumn(TABLE_TAB_ANALYSIS_PET_TAG, COLUMN_PET_SELF, "REAL")
            .DropTrigger(TRIGGER_PORTRAIT_NICKNAME_DELETE)
            .AddRawSql(SQL_UPGRADE_CREATE_PORTRAIT_NICKNAME_DELETE_TRIGGER)
            .DropTrigger(TRIGGER_ANALYSIS_ALBUM_UPDATE_SEARCH)
            .AddRawSql(SQL_UPGRADE_CREATE_ANALYSIS_ALBUM_UPDATE_SEARCH_TRIGGER)
            .DropTrigger(TRIGGER_ANALYSIS_ALBUM_UPDATE_ALBUM_STATUS)
            .AddRawSql(SQL_UPGRADE_CREATE_ANALYSIS_ALBUM_UPDATE_ALBUM_STATUS_TRIGGER)
            .Build();
 
    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_SYNC_UPGRADE_MODULE_TASK(
    VERSION_ADD_PET_FACE_COLUMNS, VISION_MODULE_NAME, VersionAddPetFaceColumns)
 
static vector<pair<int32_t, int32_t>> UpdatePetTagIdIndex(NativeRdb::RdbStore& store)
{
    SqlBuilder builder;
    auto commands = builder.DropIndex(INDEX_PET_TAG_ID)
            .AddRawSql(SQL_UPGRADE_CREATE_PET_TAG_ID_INDEX)
            .Build();
 
    return UpgradeHelper::ExecuteCommands(commands, store);
}
REGISTER_ASYNC_UPGRADE_MODULE_TASK(
    VERSION_ADD_PET_FACE_COLUMNS, VISION_MODULE_NAME, UpdatePetTagIdIndex)
}
}