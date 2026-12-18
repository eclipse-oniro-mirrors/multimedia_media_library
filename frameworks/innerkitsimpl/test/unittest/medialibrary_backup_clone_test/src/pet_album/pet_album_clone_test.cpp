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
#define MLOG_TAG "PetAlbumCloneTest"

#include "pet_album_clone_test.h"
#include "pet_album_source.h"

#include "vision_column.h"
#include "vision_photo_map_column.h"
#include "vision_db_sqls_more.h"
#include "vision_db_sqls.h"
#define private public
#define protected public
#include "clone_restore_pet_album.h"
#include "clone_restore_pet_base.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_rdb_utils.h"
#include "userfile_manager_types.h"
#include "medialibrary_unittest_utils.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_data_manager.h"
#include "backup_const.h"
#include "clone_restore.h"
#include "media_log.h"
#include "media_upgrade.h"
#undef protected
#undef private

using namespace OHOS::NativeRdb;
using namespace testing::ext;

namespace OHOS {
namespace Media {
static constexpr int32_t SLEEP_FIVE_SECONDS = 5;
static constexpr int32_t FILE_INFO_NEW_ID = 101;
static const string TEST_BACKUP_PATH = "/data/test/backup/db";
static const string TEST_DB_PATH = "/data/storage/el2/database/rdb/media_library.db";
static const string TEST_BACKUP_DB_PATH = TEST_BACKUP_PATH + TEST_DB_PATH;
static shared_ptr<MediaLibraryRdbStore> newRdbStore = nullptr;
static unique_ptr<CloneRestorePet> cloneRestorePet = nullptr;

static std::vector<std::string> createTableSqlLists = {
    PhotoUpgrade::CREATE_PHOTO_TABLE,
    CREATE_ANALYSIS_ALBUM_FOR_ONCREATE,
    CREATE_ANALYSIS_ALBUM_MAP,
    CREATE_TAB_ANALYSIS_PET_TAG,
    CREATE_TAB_ANALYSIS_PET_FACE,
    CREATE_TAB_ANALYSIS_TOTAL_FOR_ONCREATE,
    CREATE_TAB_ANALYSIS_SEARCH_INDEX_FOR_ONCREATE,
};

static std::vector<std::string> testTables = {
    PhotoColumn::PHOTOS_TABLE,
    ANALYSIS_ALBUM_TABLE,
    ANALYSIS_PHOTO_MAP_TABLE,
    VISION_PET_TAG_TABLE,
    VISION_PET_FACE_TABLE,
    VISION_TOTAL_TABLE,
    ANALYSIS_SEARCH_INDEX_TABLE,
};
const int32_t EXPECTED_MAP_ALBUM = 201;
const int32_t EXPECTED_MAP_ASSET = 101;

void PetAlbumCloneTest::SetUpTestCase(void)
{
    MEDIA_INFO_LOG("Start PetAlbumCloneTest::Init");
    MediaLibraryUnitTestUtils::Init();
    newRdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    ASSERT_NE(newRdbStore, nullptr);
    MediaLibraryUnitTestUtils::CreateTestTables(newRdbStore, createTableSqlLists);
    cloneRestorePet = make_unique<CloneRestorePet>();
}

void PetAlbumCloneTest::TearDownTestCase(void)
{
    MEDIA_INFO_LOG("PetAlbumCloneTest::TearDownTestCase");
    MediaLibraryUnitTestUtils::CleanTestTables(newRdbStore, testTables, true);
    MediaLibraryDataManager::GetInstance()->ClearMediaLibraryMgr();
    cloneRestorePet = nullptr;
    std::this_thread::sleep_for(std::chrono::seconds(SLEEP_FIVE_SECONDS));
}

void PetAlbumCloneTest::SetUp()
{
    MEDIA_INFO_LOG("enter PetAlbumCloneTest::SetUp");
    MediaLibraryUnitTestUtils::CleanTestTables(newRdbStore, testTables);
    // AUTOINCREMENT 序列不随 DELETE 重置，前序用例显式播种的大 album_id 会顶号
    auto db = newRdbStore->GetRaw();
    ASSERT_NE(db, nullptr);
    ASSERT_EQ(db->ExecuteSql("DELETE FROM sqlite_sequence WHERE name = 'AnalysisAlbum'"), NativeRdb::E_OK);
}

void PetAlbumCloneTest::TearDown() {}

void PetAlbumCloneTest::Init(PetAlbumSource &petAlbumSource, const string &path,
    const vector<string>& tableList)
{
    MEDIA_INFO_LOG("Start init clone source database");
    petAlbumSource.Init(path, tableList);
}

void PetAlbumCloneTest::SetupMockPetAlbumInfoMap(std::vector<AnalysisAlbumTbl> &petAlbumInfoMap)
{
    AnalysisAlbumTbl petAlbumTbl;
    petAlbumTbl.albumIdOld = 1;
    petAlbumTbl.albumIdNew = EXPECTED_MAP_ALBUM;
    petAlbumInfoMap.push_back(petAlbumTbl);
}

void PetAlbumCloneTest::SetupMockPhotoInfoMap(std::unordered_map<int32_t, PhotoInfo> &photoInfoMap)
{
    PhotoInfo photoInfo;
    photoInfo.fileIdNew = FILE_INFO_NEW_ID;
    photoInfo.displayName = "test.jpg";
    photoInfo.cloudPath = "/storage/cloud/files/Photo/14/test.jpg";
    photoInfoMap.insert(std::make_pair(1, photoInfo));
}

void ClearCloneSource(PetAlbumSource &cloneSource, const string &dbPath)
{
    cloneSource.cloneStorePtr_ = nullptr;
    NativeRdb::RdbHelper::DeleteRdbStore(dbPath);
}

static int32_t QueryFirstInt(const std::shared_ptr<NativeRdb::RdbStore> &db,
    const std::string &sql)
{
    auto resultSet = db->QuerySql(sql);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        return -1;
    }
    int32_t value = 0;
    resultSet->GetInt(0, value);
    resultSet->Close();
    return value;
}

static void SeedTargetPetLeftovers(const std::shared_ptr<NativeRdb::RdbStore> &db)
{
    const std::vector<std::string> sqls = {
        "INSERT INTO " + ANALYSIS_ALBUM_TABLE + " (album_id, album_type, " +
        "album_subtype, album_name, tag_id) VALUES (201, 4096, 4106, 'old_pet', 'old_tag')",
        "INSERT INTO " + ANALYSIS_PHOTO_MAP_TABLE +
        " (map_album, map_asset) VALUES (201, 101)",
        "INSERT INTO " + VISION_PET_TAG_TABLE + " (tag_id, pet_label, " +
        "center_features, tag_version, analysis_version) " +
        "VALUES ('old_tag', 1, 'cf', 'tv', '1.0')",
        "INSERT INTO " + VISION_PET_FACE_TABLE + " (file_id, pet_id, " +
        "pet_tag_id, scale_x, scale_y) VALUES (101, 1, 'old_tag', 1.0, 1.0)",
        "INSERT INTO " + VISION_TOTAL_TABLE +
        " (file_id, status, pet) VALUES (101, 1, 1)",
        "INSERT INTO tab_analysis_search_index (file_id, cv_status) VALUES (101, 1)",
    };
    for (const auto &sql : sqls) {
        EXPECT_EQ(db->ExecuteSql(sql), NativeRdb::E_OK);
    }
}

static void AssertTargetPetLeftoversCleaned()
{
    auto db = newRdbStore->GetRaw();
    const string countSql = "SELECT count(1) FROM ";
    const string petAlbumSql = countSql + ANALYSIS_ALBUM_TABLE +
        " WHERE album_type = " + std::to_string(SMART) +
        " AND album_subtype = " + std::to_string(PET);
    const string petMapSql = countSql + ANALYSIS_PHOTO_MAP_TABLE +
        " WHERE map_album = 201";
    const string totalPetSql = "SELECT pet FROM " + VISION_TOTAL_TABLE +
        " WHERE file_id = 101";
    const string totalStatusSql = "SELECT status FROM " + VISION_TOTAL_TABLE +
        " WHERE file_id = 101";
    const string indexSql = "SELECT cv_status FROM " + ANALYSIS_SEARCH_INDEX_TABLE +
        " WHERE file_id = 101";
    EXPECT_EQ(QueryFirstInt(db, petAlbumSql), 0);
    EXPECT_EQ(QueryFirstInt(db, petMapSql), 0);
    EXPECT_EQ(QueryFirstInt(db, countSql + VISION_PET_TAG_TABLE), 0);
    EXPECT_EQ(QueryFirstInt(db, countSql + VISION_PET_FACE_TABLE), 0);
    EXPECT_EQ(QueryFirstInt(db, totalPetSql), 0);
    EXPECT_EQ(QueryFirstInt(db, totalStatusSql), 0);
    EXPECT_EQ(QueryFirstInt(db, indexSql), 0);
}

static void AssertRestoreObserverNotified(const std::shared_ptr<NativeRdb::RdbStore> &sourceDb,
    const std::vector<AnalysisAlbumOperation> &observed)
{
    ASSERT_EQ(observed.size(), static_cast<size_t>(1));
    const string petAlbumSql = "SELECT album_id FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE album_type = " + std::to_string(SMART) +
        " AND album_subtype = " + std::to_string(PET) +
        " ORDER BY album_id Limit 1";
    const int32_t sourceId = QueryFirstInt(sourceDb, petAlbumSql);
    const int32_t targetId = QueryFirstInt(newRdbStore->GetRaw(), petAlbumSql);
    ASSERT_GT(sourceId, 0);
    ASSERT_GT(targetId, 0);
    EXPECT_EQ(observed[0].sourceId, sourceId);
    EXPECT_EQ(observed[0].targetId, targetId);
    EXPECT_EQ(observed[0].replacedTargetId, 0);
    EXPECT_EQ(observed[0].subtype, static_cast<int32_t>(PhotoAlbumSubType::PET));
    EXPECT_TRUE(observed[0].complete);
}

static void AssertPetAlbumCoverRestored()
{
    auto db = newRdbStore->GetRaw();
    const string querySql = "SELECT album_name, tag_id, cover_uri, " +
        std::string("is_cover_satisfied FROM ") + ANALYSIS_ALBUM_TABLE +
        " WHERE album_type = " + std::to_string(SMART) +
        " AND album_subtype = " + std::to_string(PET);
    auto resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);
    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int index;
    std::string columnValue;
    (void)resultSet->GetColumnIndex("album_name", index);
    resultSet->GetString(index, columnValue);
    EXPECT_EQ(columnValue, "test_pet_album_001");
    (void)resultSet->GetColumnIndex("tag_id", index);
    resultSet->GetString(index, columnValue);
    EXPECT_EQ(columnValue, "test_tag_id");
    (void)resultSet->GetColumnIndex("cover_uri", index);
    resultSet->GetString(index, columnValue);
    EXPECT_EQ(columnValue.rfind(
        "file://media/Photo/" + std::to_string(FILE_INFO_NEW_ID) + "/", 0), 0);
    int satisfied = 0;
    (void)resultSet->GetColumnIndex("is_cover_satisfied", index);
    resultSet->GetInt(index, satisfied);
    EXPECT_EQ(satisfied, 1);
    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
}

static void AssertPetAnalysisDataRestored()
{
    auto db = newRdbStore->GetRaw();
    const string countSql = "SELECT count(1) FROM ";
    const string faceSql = "SELECT " + PET_FACE_COL_PET_TAG_ID + " FROM " +
        VISION_PET_FACE_TABLE + " WHERE " + PET_FACE_COL_FILE_ID + " = " +
        std::to_string(FILE_INFO_NEW_ID);
    auto resultSet = db->QuerySql(faceSql);
    ASSERT_NE(resultSet, nullptr);
    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    std::string petTagId;
    int index;
    (void)resultSet->GetColumnIndex(PET_FACE_COL_PET_TAG_ID, index);
    resultSet->GetString(index, petTagId);
    EXPECT_EQ(petTagId, "test_tag_id");
    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
    EXPECT_EQ(QueryFirstInt(db, countSql + VISION_PET_TAG_TABLE +
        " WHERE tag_id = 'test_tag_id'"), 1);
}

static void AssertPetMapAndTotalRestored()
{
    auto db = newRdbStore->GetRaw();
    const string petAlbumIdSql = "SELECT album_id FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE album_type = " + std::to_string(SMART) +
        " AND album_subtype = " + std::to_string(PET) +
        " ORDER BY album_id Limit 1";
    const int32_t restoredAlbumId = QueryFirstInt(db, petAlbumIdSql);
    ASSERT_GT(restoredAlbumId, 0);
    auto resultSet = db->QuerySql("SELECT map_album, map_asset FROM " +
        ANALYSIS_PHOTO_MAP_TABLE);
    ASSERT_NE(resultSet, nullptr);
    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int mapAlbum = 0;
    int mapAsset = 0;
    int index;
    (void)resultSet->GetColumnIndex("map_album", index);
    resultSet->GetInt(index, mapAlbum);
    (void)resultSet->GetColumnIndex("map_asset", index);
    resultSet->GetInt(index, mapAsset);
    EXPECT_EQ(mapAlbum, restoredAlbumId);
    EXPECT_EQ(mapAsset, FILE_INFO_NEW_ID);
    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
    const string totalPetSql = "SELECT pet FROM " + VISION_TOTAL_TABLE +
        " WHERE file_id = " + std::to_string(FILE_INFO_NEW_ID);
    EXPECT_EQ(QueryFirstInt(db, totalPetSql), 1);
}

static void AssertPetFullFlowRestored()
{
    AssertPetAlbumCoverRestored();
    AssertPetAnalysisDataRestored();
    AssertPetMapAndTotalRestored();
}

HWTEST_F(PetAlbumCloneTest, medialibrary_backup_clone_restore_pet_album_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_pet_album_test_001");
    PetAlbumSource petAlbumSource;
    vector<string> tableList = { ANALYSIS_ALBUM_TABLE, PhotoColumn::PHOTOS_TABLE, ANALYSIS_PHOTO_MAP_TABLE };
    Init(petAlbumSource, TEST_BACKUP_DB_PATH, tableList);
    cloneRestorePet = make_unique<CloneRestorePet>();
    cloneRestorePet->Init(CLONE_RESTORE_ID, "", newRdbStore->GetRaw(), petAlbumSource.cloneStorePtr_, {}, false);
    cloneRestorePet->totalPetAlbumNumber_ = 1;
    cloneRestorePet->RestoreFromGalleryPetAlbum();
    auto db = newRdbStore->GetRaw();
    EXPECT_NE(db, nullptr);
    std::string querySql = "SELECT * FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE album_type = " + std::to_string(SMART) +
        " AND album_subtype = " + std::to_string(PET);

    std::shared_ptr<NativeRdb::ResultSet> resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);
    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);

    int index;
    std::string columnValue;
    (void)resultSet->GetColumnIndex("album_name", index);
    resultSet->GetString(index, columnValue);
    EXPECT_EQ(columnValue, "test_pet_album_001");

    (void)resultSet->GetColumnIndex("tag_id", index);
    resultSet->GetString(index, columnValue);
    EXPECT_EQ(columnValue, "test_tag_id");

    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    cloneRestorePet = nullptr;
    ClearCloneSource(petAlbumSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(PetAlbumCloneTest, medialibrary_backup_clone_restore_pet_clustering_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_pet_clustering_test_001");
    PetAlbumSource petAlbumSource;
    vector<string> tableList = { VISION_PET_TAG_TABLE, PhotoColumn::PHOTOS_TABLE,
        ANALYSIS_ALBUM_TABLE, ANALYSIS_PHOTO_MAP_TABLE };
    Init(petAlbumSource, TEST_BACKUP_DB_PATH, tableList);
    cloneRestorePet = make_unique<CloneRestorePet>();
    cloneRestorePet->Init(CLONE_RESTORE_ID, "", newRdbStore->GetRaw(), petAlbumSource.cloneStorePtr_, {}, false);
    cloneRestorePet->RestorePetClusteringInfo();
    auto db = newRdbStore->GetRaw();
    EXPECT_NE(db, nullptr);
    std::string querySql = "SELECT * FROM " + VISION_PET_TAG_TABLE;
    std::shared_ptr<NativeRdb::ResultSet> resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);
    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);

    int index;
    std::string stringValue;
    int intValue;
    (void)resultSet->GetColumnIndex(PET_TAG_COL_TAG_ID, index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "test_tag_id");

    EXPECT_EQ(QueryFirstInt(db, "SELECT count(*) FROM " + VISION_PET_TAG_TABLE +
        " WHERE typeof(center_features) = 'blob' AND center_features = X'00FF0180'"), 1);

    (void)resultSet->GetColumnIndex(PET_TAG_COL_TAG_VERSION, index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "tag_version");

    (void)resultSet->GetColumnIndex(PET_TAG_COL_ANALYSIS_VERSION, index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "1.0");

    (void)resultSet->GetColumnIndex(PET_TAG_COL_PET_LABEL, index);
    resultSet->GetInt(index, intValue);
    EXPECT_EQ(intValue, 9); // 9: cat

    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    cloneRestorePet = nullptr;
    ClearCloneSource(petAlbumSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(PetAlbumCloneTest, medialibrary_backup_clone_restore_pet_face_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_pet_face_test_001");
    PetAlbumSource petAlbumSource;
    vector<string> tableList = { VISION_PET_FACE_TABLE };
    Init(petAlbumSource, TEST_BACKUP_DB_PATH, tableList);
    std::unordered_map<int32_t, PhotoInfo> photoInfoMap;
    SetupMockPhotoInfoMap(photoInfoMap);
    cloneRestorePet = make_unique<CloneRestorePet>();
    cloneRestorePet->Init(CLONE_RESTORE_ID, "", newRdbStore->GetRaw(),
        petAlbumSource.cloneStorePtr_, photoInfoMap, false);
    cloneRestorePet->RestorePetFaceInfo();
    auto db = newRdbStore->GetRaw();
    EXPECT_NE(db, nullptr);
    std::string querySql = "SELECT * FROM " + VISION_PET_FACE_TABLE +
        " WHERE " + PET_FACE_COL_FILE_ID + " = " + std::to_string(cloneRestorePet->photoInfoMap_[1].fileIdNew);

    std::shared_ptr<NativeRdb::ResultSet> resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);

    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);

    int index;
    int intValue;
    std::string stringValue;
    double doubleValue;

    (void)resultSet->GetColumnIndex(PET_FACE_COL_FILE_ID, index);
    resultSet->GetInt(index, intValue);
    EXPECT_EQ(intValue, cloneRestorePet->photoInfoMap_[1].fileIdNew);

    EXPECT_EQ(QueryFirstInt(db, "SELECT count(*) FROM " + VISION_PET_FACE_TABLE +
        " WHERE file_id = " + std::to_string(FILE_INFO_NEW_ID) +
        " AND typeof(features) = 'blob' AND features = X'8100FE02'"
        " AND typeof(face_landmarks) = 'blob' AND face_landmarks = X'FF03008000'"), 1);

    (void)resultSet->GetColumnIndex(PET_FACE_COL_PET_ID, index);
    resultSet->GetInt(index, intValue);
    EXPECT_EQ(intValue, 1);

    (void)resultSet->GetColumnIndex(PET_FACE_COL_PET_TAG_ID, index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "test_tag_id");

    (void)resultSet->GetColumnIndex(PET_FACE_COL_SCALE_X, index);
    resultSet->GetDouble(index, doubleValue);
    EXPECT_DOUBLE_EQ(doubleValue, 1.0);

    (void)resultSet->GetColumnIndex(PET_FACE_COL_SCALE_Y, index);
    resultSet->GetDouble(index, doubleValue);
    EXPECT_DOUBLE_EQ(doubleValue, 1.0);

    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    cloneRestorePet = nullptr;
    ClearCloneSource(petAlbumSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(PetAlbumCloneTest, medialibrary_backup_clone_restore_photo_map_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_photo_map_test_001");
    PetAlbumSource petAlbumSource;
    vector<string> tableList = { ANALYSIS_ALBUM_TABLE, ANALYSIS_PHOTO_MAP_TABLE };
    Init(petAlbumSource, TEST_BACKUP_DB_PATH, tableList);
    std::unordered_map<int32_t, PhotoInfo> photoInfoMap;
    SetupMockPhotoInfoMap(photoInfoMap);
    std::vector<AnalysisAlbumTbl> petAlbumInfoMap;
    SetupMockPetAlbumInfoMap(petAlbumInfoMap);
    cloneRestorePet = make_unique<CloneRestorePet>();
    cloneRestorePet->Init(CLONE_RESTORE_ID, "",
        newRdbStore->GetRaw(), petAlbumSource.cloneStorePtr_, photoInfoMap, false);
    cloneRestorePet->PetAlbumInfoMap_ = petAlbumInfoMap;
    cloneRestorePet->RestoreMaps();
    auto db = newRdbStore->GetRaw();
    EXPECT_NE(db, nullptr);
    std::string querySql = "SELECT * FROM " + ANALYSIS_PHOTO_MAP_TABLE +
        " WHERE " + MAP_ASSET + " = " + std::to_string(cloneRestorePet->photoInfoMap_[1].fileIdNew);

    std::shared_ptr<NativeRdb::ResultSet> resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);

    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);

    int index;
    int map_album;
    int map_asset;
    int fileIdNew;

    (void)resultSet->GetColumnIndex("map_album", index);
    resultSet->GetInt(index, map_album);
    EXPECT_EQ(map_album, EXPECTED_MAP_ALBUM);

    (void)resultSet->GetColumnIndex("map_asset", index);
    resultSet->GetInt(index, map_asset);
    EXPECT_EQ(map_asset, EXPECTED_MAP_ASSET);

    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    cloneRestorePet = nullptr;
    ClearCloneSource(petAlbumSource, TEST_BACKUP_DB_PATH);
}

// Source has one pet album: clean gate opens, Preprocess clears pet leftovers in target.
HWTEST_F(PetAlbumCloneTest, medialibrary_backup_clone_preprocess_clean_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start preprocess_clean_test_001");
    PetAlbumSource petAlbumSource;
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE,
        ANALYSIS_ALBUM_TABLE, ANALYSIS_PHOTO_MAP_TABLE,
        VISION_PET_TAG_TABLE, VISION_PET_FACE_TABLE };
    Init(petAlbumSource, TEST_BACKUP_DB_PATH, tableList);
    SeedTargetPetLeftovers(newRdbStore->GetRaw());
    cloneRestorePet = make_unique<CloneRestorePet>();
    cloneRestorePet->Init(CLONE_RESTORE_ID, "", newRdbStore->GetRaw(),
        petAlbumSource.cloneStorePtr_);
    cloneRestorePet->Preprocess();
    EXPECT_TRUE(cloneRestorePet->HasPetData());
    AssertTargetPetLeftoversCleaned();
    ClearCloneSource(petAlbumSource, TEST_BACKUP_DB_PATH);
}

// Source has one pet album: Preprocess keeps target data and records count.
HWTEST_F(PetAlbumCloneTest, medialibrary_backup_clone_preprocess_has_pet_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start preprocess_has_pet_test_002");
    PetAlbumSource petAlbumSource;
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE,
        ANALYSIS_ALBUM_TABLE, ANALYSIS_PHOTO_MAP_TABLE };
    Init(petAlbumSource, TEST_BACKUP_DB_PATH, tableList);
    cloneRestorePet = make_unique<CloneRestorePet>();
    cloneRestorePet->Init(CLONE_RESTORE_ID, "", newRdbStore->GetRaw(),
        petAlbumSource.cloneStorePtr_, {}, false);
    cloneRestorePet->Preprocess();
    EXPECT_TRUE(cloneRestorePet->HasPetData());
    EXPECT_EQ(cloneRestorePet->totalPetAlbumNumber_, 1);
    EXPECT_FALSE(cloneRestorePet->RefreshTotalAlbumNumber());
    ClearCloneSource(petAlbumSource, TEST_BACKUP_DB_PATH);
}
}
}
