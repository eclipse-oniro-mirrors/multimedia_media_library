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

#define MLOG_TAG "PetAlbumUtilsTest"

#include "pet_album_utils_test.h"
#include "pet_album_source.h"

#include "vision_column.h"
#include "vision_photo_map_column.h"
#include "vision_db_sqls_more.h"
#include "vision_db_sqls.h"
#include "pet_album_utils.h"
#include "userfile_manager_types.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_unittest_utils.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_data_manager.h"
#include "backup_const.h"
#include "medialibrary_errno.h"
#include "media_log.h"
#include "media_upgrade.h"

using namespace OHOS::NativeRdb;
using namespace testing::ext;

namespace OHOS {
namespace Media {
static constexpr int32_t SLEEP_FIVE_SECONDS = 5;
static shared_ptr<MediaLibraryRdbStore> newRdbStore = nullptr;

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

void PetAlbumUtilsTest::SetUpTestCase(void)
{
    MEDIA_INFO_LOG("Start PetAlbumUtilsTest::Init");
    MediaLibraryUnitTestUtils::Init();
    newRdbStore = MediaLibraryUnistoreManager::GetInstance()->GetRdbStore();
    ASSERT_NE(newRdbStore, nullptr);
    MediaLibraryUnitTestUtils::CreateTestTables(newRdbStore, createTableSqlLists);
}

void PetAlbumUtilsTest::TearDownTestCase(void)
{
    MEDIA_INFO_LOG("PetAlbumUtilsTest::TearDownTestCase");
    MediaLibraryUnitTestUtils::CleanTestTables(newRdbStore, testTables, true);
    MediaLibraryDataManager::GetInstance()->ClearMediaLibraryMgr();
    std::this_thread::sleep_for(std::chrono::seconds(SLEEP_FIVE_SECONDS));
}

void PetAlbumUtilsTest::SetUp()
{
    MEDIA_INFO_LOG("enter PetAlbumUtilsTest::SetUp");
    MediaLibraryUnitTestUtils::CleanTestTables(newRdbStore, testTables);
}

void PetAlbumUtilsTest::TearDown() {}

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

static int32_t CountRows(const std::shared_ptr<NativeRdb::RdbStore> &db,
    const std::string &table)
{
    return QueryFirstInt(db, "SELECT count(1) FROM " + table);
}

static int32_t CountAlbumsByType(const std::shared_ptr<NativeRdb::RdbStore> &db,
    int32_t albumSubtype)
{
    const std::string sql = "SELECT count(1) FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE album_type = " + std::to_string(SMART) +
        " AND album_subtype = " + std::to_string(albumSubtype);
    return QueryFirstInt(db, sql);
}

static void SeedPetAlbumRow(const std::shared_ptr<NativeRdb::RdbStore> &db)
{
    const std::vector<std::string> sqls = {
        "INSERT INTO " + ANALYSIS_ALBUM_TABLE + " (album_id, album_type, " +
            "album_subtype, album_name, tag_id) VALUES (201, 4096, 4106, 'old_pet', 'old_tag')",
        "INSERT INTO " + ANALYSIS_PHOTO_MAP_TABLE +
            " (map_album, map_asset) VALUES (201, 101)",
    };
    for (const auto &sql : sqls) {
        ASSERT_EQ(db->ExecuteSql(sql), NativeRdb::E_OK);
    }
}

static void SeedPetAnalysisRows(const std::shared_ptr<NativeRdb::RdbStore> &db)
{
    const std::vector<std::string> sqls = {
        "INSERT INTO " + VISION_PET_TAG_TABLE + " (tag_id, pet_label, " +
            "center_features, tag_version, analysis_version) " +
            "VALUES ('old_tag', 1, 'cf', 'tv', '1.0')",
        "INSERT INTO " + VISION_PET_FACE_TABLE + " (file_id, pet_id, " +
            "pet_tag_id, scale_x, scale_y) VALUES (101, 1, 'old_tag', 1.0, 1.0)",
        "INSERT INTO " + VISION_TOTAL_TABLE +
            " (file_id, status, pet) VALUES (101, 1, 1)",
    };
    for (const auto &sql : sqls) {
        ASSERT_EQ(db->ExecuteSql(sql), NativeRdb::E_OK);
    }
}

// Group albums 202/203 are 4103 (always kept); 204 is a 4112 human-pet group photo (stripped with pet data).
static void SeedGroupAlbumRows(const std::shared_ptr<NativeRdb::RdbStore> &db)
{
    const std::vector<std::string> sqls = {
        "INSERT INTO " + ANALYSIS_ALBUM_TABLE + " (album_id, album_type, " +
            "album_subtype, album_name, tag_id, group_tag) " +
            "VALUES (202, 4096, 4103, 'pet_group', 'ser_1', 'pet_1')",
        "INSERT INTO " + ANALYSIS_PHOTO_MAP_TABLE +
            " (map_album, map_asset) VALUES (202, 101)",
        "INSERT INTO " + ANALYSIS_ALBUM_TABLE + " (album_id, album_type, " +
            "album_subtype, album_name, tag_id, group_tag) " +
            "VALUES (203, 4096, 4103, 'person_group', 'ser_2', '')",
        "INSERT INTO " + ANALYSIS_PHOTO_MAP_TABLE +
            " (map_album, map_asset) VALUES (203, 101)",
        "INSERT INTO " + ANALYSIS_ALBUM_TABLE + " (album_id, album_type, " +
            "album_subtype, album_name, tag_id, group_tag) " +
            "VALUES (204, 4096, 4112, 'human_pet_group', 'hp_1', '')",
        "INSERT INTO " + ANALYSIS_PHOTO_MAP_TABLE +
            " (map_album, map_asset) VALUES (204, 101)",
    };
    for (const auto &sql : sqls) {
        ASSERT_EQ(db->ExecuteSql(sql), NativeRdb::E_OK);
    }
}

static void AssertPetAlbumDataDeleted(const std::shared_ptr<NativeRdb::RdbStore> &db)
{
    EXPECT_EQ(CountAlbumsByType(db, PET), 0);
    EXPECT_EQ(QueryFirstInt(db, "SELECT count(1) FROM " + ANALYSIS_PHOTO_MAP_TABLE +
        " WHERE map_album = 201"), 0);
    EXPECT_EQ(QueryFirstInt(db, "SELECT pet FROM " + VISION_TOTAL_TABLE +
        " WHERE file_id = 101"), 0);
    EXPECT_EQ(QueryFirstInt(db, "SELECT status FROM " + VISION_TOTAL_TABLE +
        " WHERE file_id = 101"), 0);
}

// DeletePetAlbumData clears pet album, maps, tag, face and resets total pet.
HWTEST_F(PetAlbumUtilsTest, medialibrary_pet_album_utils_delete_pet_album_data_test_001, TestSize.Level2)
{
    EXPECT_EQ(PetAlbumUtils::DeleteExistingAlbumData(nullptr), E_ERR);
    auto db = newRdbStore->GetRaw();
    SeedPetAlbumRow(db);
    SeedPetAnalysisRows(db);
    EXPECT_EQ(PetAlbumUtils::DeletePetAlbumData(db), E_OK);
    AssertPetAlbumDataDeleted(db);
    EXPECT_EQ(CountRows(db, VISION_PET_TAG_TABLE), 0);
    EXPECT_EQ(CountRows(db, VISION_PET_FACE_TABLE), 0);
}

// GetAlbumIdsByType returns ids of albums with the given type and subtype.
HWTEST_F(PetAlbumUtilsTest, medialibrary_pet_album_utils_get_album_ids_test_001, TestSize.Level2)
{
    std::vector<std::string> albumIds;
    EXPECT_EQ(PetAlbumUtils::GetAlbumIdsByType(nullptr, SMART, PET, albumIds), E_ERR);
    auto db = newRdbStore->GetRaw();
    SeedPetAlbumRow(db);
    EXPECT_EQ(PetAlbumUtils::GetAlbumIdsByType(db, SMART, PET, albumIds), E_OK);
    ASSERT_EQ(albumIds.size(), static_cast<size_t>(1));
    EXPECT_EQ(albumIds[0], "201");
    EXPECT_EQ(PetAlbumUtils::GetAlbumIdsByType(db, SMART, GROUP_PHOTO, albumIds), E_OK);
    EXPECT_TRUE(albumIds.empty());
}

// StripPetData keeps analysis rows when cleanPetAnalysisData is false.
HWTEST_F(PetAlbumUtilsTest, medialibrary_pet_album_utils_strip_keep_analysis_test_001, TestSize.Level2)
{
    EXPECT_EQ(PetAlbumUtils::StripPetData(nullptr, false), E_ERR);
    auto db = newRdbStore->GetRaw();
    SeedPetAlbumRow(db);
    SeedPetAnalysisRows(db);
    SeedGroupAlbumRows(db);
    EXPECT_EQ(PetAlbumUtils::StripPetData(db, false), E_OK);
    EXPECT_EQ(CountAlbumsByType(db, PET), 0);
    EXPECT_EQ(QueryFirstInt(db, "SELECT count(1) FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE album_id = 202"), 1);
    EXPECT_EQ(QueryFirstInt(db, "SELECT count(1) FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE album_id = 203"), 1);
    EXPECT_EQ(QueryFirstInt(db, "SELECT count(1) FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE album_id = 204"), 0);
    EXPECT_EQ(QueryFirstInt(db, "SELECT count(1) FROM " + ANALYSIS_PHOTO_MAP_TABLE +
        " WHERE map_album = 204"), 0);
    EXPECT_EQ(CountRows(db, VISION_PET_FACE_TABLE), 1);
    EXPECT_EQ(CountRows(db, VISION_PET_TAG_TABLE), 1);
    EXPECT_EQ(QueryFirstInt(db, "SELECT pet FROM " + VISION_TOTAL_TABLE +
        " WHERE file_id = 101"), 1);
}

// StripPetData also cleans tag/face/total when cleanPetAnalysisData is true.
HWTEST_F(PetAlbumUtilsTest, medialibrary_pet_album_utils_strip_clean_analysis_test_001, TestSize.Level2)
{
    auto db = newRdbStore->GetRaw();
    SeedPetAlbumRow(db);
    SeedPetAnalysisRows(db);
    SeedGroupAlbumRows(db);
    EXPECT_EQ(PetAlbumUtils::StripPetData(db, true), E_OK);
    AssertPetAlbumDataDeleted(db);
    EXPECT_EQ(CountRows(db, VISION_PET_TAG_TABLE), 0);
    EXPECT_EQ(CountRows(db, VISION_PET_FACE_TABLE), 0);
    EXPECT_EQ(QueryFirstInt(db, "SELECT count(1) FROM " + ANALYSIS_PHOTO_MAP_TABLE +
        " WHERE map_album IN (202, 203)"), 2);
    EXPECT_EQ(QueryFirstInt(db, "SELECT count(1) FROM " + ANALYSIS_PHOTO_MAP_TABLE +
        " WHERE map_album = 204"), 0);
}
} // namespace Media
} // namespace OHOS
