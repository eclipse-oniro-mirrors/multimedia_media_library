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

#define MLOG_TAG "ReverseCloneKvStoreAbsorberTest"

#include "reverse_clone_kvstore_absorber_test.h"

#include "backup_const.h"
#include "backup_database_utils.h"
#include "distributed_kv_data_manager.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_pure_file_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_errno.h"
#include "medialibrary_kvstore_manager.h"
#include "rdb_helper.h"
#include "reverse_clone_restore/reverse_clone_kvstore_absorber.h"
#include "reverse_clone_restore/reverse_clone_resource_plan.h"
#include "result_set.h"
#include "result_set_utils.h"
#include "values_bucket.h"

#include <gtest/hwext/gtest-ext.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

using namespace testing::ext;
using namespace OHOS::NativeRdb;

namespace OHOS {
namespace Media {

static const std::string UT_KVDB_BASE = "/data/test/kvdb_absorber_ut";
static const std::string TEST_DB_PATH = UT_KVDB_BASE + "/absorber_test.db";
static std::shared_ptr<NativeRdb::RdbStore> g_rdbStore = nullptr;

class AbsorberTestRdbCallback : public NativeRdb::RdbOpenCallback {
public:
    int OnCreate(NativeRdb::RdbStore &store) override
    {
        store.ExecuteSql("CREATE TABLE IF NOT EXISTS Photos (file_id INTEGER PRIMARY KEY, "
            "date_taken INTEGER, time_pending INTEGER, is_temp INTEGER, date_trashed INTEGER, "
            "thumbnail_ready INTEGER DEFAULT 1, thumbnail_visible INTEGER DEFAULT 1)");
        store.ExecuteSql("CREATE TABLE IF NOT EXISTS tab_cloned_old_photos ("
            "file_id INTEGER, old_file_id INTEGER)");
        return NativeRdb::E_OK;
    }
    int OnUpgrade(NativeRdb::RdbStore &, int, int) override
    {
        return NativeRdb::E_OK;
    }
};

static void InsertTestPhoto(int32_t fileId, int64_t dateTaken, int32_t oldFileId)
{
    std::string insertPhoto = "INSERT OR REPLACE INTO Photos (file_id, date_taken, time_pending, "
        "is_temp, date_trashed) VALUES (" + std::to_string(fileId) + ", " +
        std::to_string(dateTaken) + ", 0, 0, 0)";
    ASSERT_EQ(g_rdbStore->ExecuteSql(insertPhoto), NativeRdb::E_OK);
    if (oldFileId > 0 && oldFileId != fileId) {
        std::string insertMap = "INSERT OR REPLACE INTO tab_cloned_old_photos (file_id, old_file_id) "
            "VALUES (" + std::to_string(fileId) + ", " + std::to_string(oldFileId) + ")";
        ASSERT_EQ(g_rdbStore->ExecuteSql(insertMap), NativeRdb::E_OK);
    }
}

static void ClearTestPhotos()
{
    g_rdbStore->ExecuteSql("DELETE FROM Photos");
    g_rdbStore->ExecuteSql("DELETE FROM tab_cloned_old_photos");
}

static int32_t QueryIntColumn(const std::string &sql)
{
    std::vector<NativeRdb::ValueObject> args;
    auto resultSet = g_rdbStore->QuerySql(sql, args);
    if (resultSet == nullptr) {
        return -1;
    }
    int32_t value = -1;
    if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        resultSet->GetInt(0, value);
    }
    resultSet->Close();
    return value;
}

static std::shared_ptr<MediaLibraryKvStore> CreateTestStore(const std::string &storeId)
{
    return MediaLibraryKvStoreManager::GetInstance().GetSingleKvStore(
        KvStoreRoleType::OWNER, storeId, UT_KVDB_BASE);
}

static void DeleteTestStore(const std::string &storeId)
{
    DistributedKv::DistributedKvDataManager dataManager;
    const DistributedKv::AppId appId = {CONST_BUNDLE_NAME};
    const auto status = dataManager.DeleteKvStore(appId, {storeId}, UT_KVDB_BASE);
    EXPECT_TRUE(status == DistributedKv::Status::SUCCESS || status == DistributedKv::Status::NOT_FOUND);
}

struct TestStores {
    std::string prefix;
    std::shared_ptr<MediaLibraryKvStore> monthMaster;
    std::shared_ptr<MediaLibraryKvStore> yearMaster;
    std::shared_ptr<MediaLibraryKvStore> monthTemp;
    std::shared_ptr<MediaLibraryKvStore> yearTemp;

    TestStores()
    {
        static std::atomic<int32_t> seq {0};
        prefix = "absorber_ut_" + std::to_string(seq.fetch_add(1));
        monthMaster = CreateTestStore(prefix + "_month_master");
        yearMaster = CreateTestStore(prefix + "_year_master");
        monthTemp = CreateTestStore(prefix + "_month_temp");
        yearTemp = CreateTestStore(prefix + "_year_temp");
    }

    ~TestStores()
    {
        CloseStore(monthMaster);
        CloseStore(yearMaster);
        CloseStore(monthTemp);
        CloseStore(yearTemp);
        DeleteTestStore(prefix + "_month_master");
        DeleteTestStore(prefix + "_year_master");
        DeleteTestStore(prefix + "_month_temp");
        DeleteTestStore(prefix + "_year_temp");
    }

    static void CloseStore(std::shared_ptr<MediaLibraryKvStore> &store)
    {
        if (store != nullptr) {
            store->Close();
            store.reset();
        }
    }

    bool IsValid() const
    {
        return monthMaster != nullptr && yearMaster != nullptr && monthTemp != nullptr && yearTemp != nullptr;
    }

    void ReopenMasters()
    {
        // Absorb closes all handles on return. Reopen to check the persisted values.
        CloseStore(monthMaster);
        CloseStore(yearMaster);
        monthMaster = CreateTestStore(prefix + "_month_master");
        yearMaster = CreateTestStore(prefix + "_year_master");
        ASSERT_NE(monthMaster, nullptr);
        ASSERT_NE(yearMaster, nullptr);
    }

    void Inject(ReverseCloneKvStoreAbsorber &absorber) const
    {
        absorber.monthStores_.name = "month";
        absorber.yearStores_.name = "year";
        absorber.monthStores_.master = monthMaster;
        absorber.yearStores_.master = yearMaster;
        absorber.monthStores_.temp = monthTemp;
        absorber.yearStores_.temp = yearTemp;
    }
};

static bool GenerateKey(int32_t fileId, int64_t dateTaken, std::string &key)
{
    return MediaFileUtils::GenerateKvStoreKey(std::to_string(fileId), std::to_string(dateTaken), key);
}

static void PutValue(const std::shared_ptr<MediaLibraryKvStore> &store, const std::string &key)
{
    std::vector<uint8_t> value(key.begin(), key.end());
    EXPECT_EQ(store->Insert(key, value), E_OK);
}

static void ExpectValue(const std::shared_ptr<MediaLibraryKvStore> &store, const std::string &key,
    const std::string &expected)
{
    std::vector<uint8_t> value;
    ASSERT_EQ(store->Query(key, value), E_OK);
    EXPECT_EQ(value, std::vector<uint8_t>(expected.begin(), expected.end()));
}

static void ExpectMissing(const std::shared_ptr<MediaLibraryKvStore> &store, const std::string &key)
{
    int32_t count = -1;
    ASSERT_EQ(store->GetCount(key, count), E_OK);
    EXPECT_EQ(count, 0);
}

static void RemoveTree(const std::string &path)
{
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    EXPECT_FALSE(ec);
}

void ReverseCloneKvStoreAbsorberTest::SetUpTestCase()
{
    RemoveTree(UT_KVDB_BASE);
    ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(UT_KVDB_BASE));

    int errCode = NativeRdb::E_OK;
    AbsorberTestRdbCallback callback;
    g_rdbStore = NativeRdb::RdbHelper::GetRdbStore(NativeRdb::RdbStoreConfig(TEST_DB_PATH), 1, callback, errCode);
    ASSERT_NE(g_rdbStore, nullptr);
}

void ReverseCloneKvStoreAbsorberTest::TearDownTestCase()
{
    g_rdbStore = nullptr;
    RemoveTree(UT_KVDB_BASE);
}

void ReverseCloneKvStoreAbsorberTest::SetUp()
{
    ClearTestPhotos();
}

void ReverseCloneKvStoreAbsorberTest::TearDown()
{
    ClearTestPhotos();
}

static void ForceNullStores(ReverseCloneKvStoreAbsorber &absorber)
{
    absorber.monthStores_.name = "month";
    absorber.yearStores_.name = "year";
    absorber.monthStores_.master = nullptr;
    absorber.monthStores_.temp = nullptr;
    absorber.yearStores_.master = nullptr;
    absorber.yearStores_.temp = nullptr;
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_NullRdb_001, TestSize.Level1)
{
    ReverseCloneKvStoreAbsorber absorber;
    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(nullptr, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_ValidRdb_NullStores_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 100);

    ReverseCloneKvStoreAbsorber absorber;
    ForceNullStores(absorber);

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_EmptyRdb_NullStores_001, TestSize.Level1)
{
    ReverseCloneKvStoreAbsorber absorber;
    ForceNullStores(absorber);

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_SameFileId_Skipped_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 0);

    ReverseCloneKvStoreAbsorber absorber;
    ForceNullStores(absorber);

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_DuplicatePlans_SameCloudConflict_001, TestSize.Level1)
{
    ReverseCloneResourcePlan plan;
    plan.matchType = ReverseCloneMatchType::SAME_CLOUD_CONFLICT;
    plan.donor.fileId = 200;
    plan.donor.dateTaken = 1700000000000;
    plan.absorbed.fileId = 1;

    ReverseCloneKvStoreAbsorber absorber;
    ForceNullStores(absorber);

    std::vector<ReverseCloneResourcePlan> plans = { plan };
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_DuplicatePlans_InvalidDonor_001, TestSize.Level1)
{
    ReverseCloneResourcePlan plan1;
    plan1.matchType = ReverseCloneMatchType::NORMAL_SIGNATURE;
    plan1.donor.fileId = 0;
    plan1.donor.dateTaken = 1700000000000;

    ReverseCloneResourcePlan plan2;
    plan2.matchType = ReverseCloneMatchType::NORMAL_SIGNATURE;
    plan2.donor.fileId = 200;
    plan2.donor.dateTaken = 0;

    ReverseCloneKvStoreAbsorber absorber;
    ForceNullStores(absorber);

    std::vector<ReverseCloneResourcePlan> plans = { plan1, plan2 };
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_DuplicatePlans_ValidDonor_NullStores_001, TestSize.Level1)
{
    ReverseCloneResourcePlan plan;
    plan.matchType = ReverseCloneMatchType::NORMAL_SIGNATURE;
    plan.donor.fileId = 200;
    plan.donor.dateTaken = 1700000000000;
    plan.donor.originalFileId = 150;
    plan.absorbed.fileId = 1;

    ReverseCloneKvStoreAbsorber absorber;
    ForceNullStores(absorber);

    std::vector<ReverseCloneResourcePlan> plans = { plan };
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_MultiplePhotos_NullStores_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 100);
    InsertTestPhoto(2, 1700000001000, 200);
    InsertTestPhoto(3, 1700000002000, 300);

    ReverseCloneKvStoreAbsorber absorber;
    ForceNullStores(absorber);

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_RetainedPhoto_Missing_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 100);

    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);

    ReverseCloneKvStoreAbsorbStats stats;
    EXPECT_EQ(absorber.AbsorbRetainedPhotos(g_rdbStore, stats), E_OK);
    EXPECT_EQ(stats.missingMonth, 1);
    EXPECT_EQ(stats.missingYear, 1);
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_RetainedPhoto_Kept_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 100);

    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);

    std::string oldKey;
    std::string newKey;
    ASSERT_TRUE(GenerateKey(100, 1700000000000, oldKey));
    ASSERT_TRUE(GenerateKey(1, 1700000000000, newKey));
    PutValue(stores.monthMaster, oldKey);
    PutValue(stores.monthMaster, newKey);
    PutValue(stores.yearMaster, oldKey);
    PutValue(stores.yearMaster, newKey);

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_TRUE(absorber.Absorb(g_rdbStore, plans));
    ASSERT_NO_FATAL_FAILURE(stores.ReopenMasters());
    for (const auto &store : {stores.monthMaster, stores.yearMaster}) {
        ExpectValue(store, newKey, newKey);
        ExpectValue(store, oldKey, oldKey);
    }
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_RetainedPhoto_Copied_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 100);

    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);

    std::string oldKey;
    ASSERT_TRUE(GenerateKey(100, 1700000000000, oldKey));
    PutValue(stores.monthMaster, oldKey);
    PutValue(stores.yearMaster, oldKey);

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_TRUE(absorber.Absorb(g_rdbStore, plans));
    std::string newKey;
    ASSERT_TRUE(GenerateKey(1, 1700000000000, newKey));
    ASSERT_NO_FATAL_FAILURE(stores.ReopenMasters());
    for (const auto &store : {stores.monthMaster, stores.yearMaster}) {
        ExpectValue(store, newKey, oldKey);
        ExpectMissing(store, oldKey);
    }
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_RetainedPhoto_GenerateKeyFail_001, TestSize.Level1)
{
    InsertTestPhoto(1, INT64_MAX, 100);

    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);

    ReverseCloneKvStoreAbsorbStats stats;
    EXPECT_EQ(absorber.AbsorbRetainedPhotos(g_rdbStore, stats), E_OK);
    EXPECT_EQ(stats.skipped, 1);
    EXPECT_EQ(stats.missingMonth, 0);
    EXPECT_EQ(stats.missingYear, 0);
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_RetainedPhoto_MasterNull_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 100);

    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);
    absorber.monthStores_.master = nullptr;

    ReverseCloneKvStoreAbsorbStats stats;
    EXPECT_EQ(absorber.AbsorbRetainedPhotos(g_rdbStore, stats), E_OK);
    EXPECT_EQ(stats.missingMonth, 0);
    EXPECT_EQ(stats.missingYear, 1);
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, ResetThumbnailStatus_Success_001, TestSize.Level1)
{
    ReverseCloneKvStoreAbsorber absorber;
    absorber.ResetThumbnailStatus(nullptr, 1);

    InsertTestPhoto(10, 1700000000000, 0);
    absorber.ResetThumbnailStatus(g_rdbStore, 10);

    EXPECT_EQ(QueryIntColumn("SELECT thumbnail_ready FROM Photos WHERE file_id = 10"), 0);
    EXPECT_EQ(QueryIntColumn("SELECT thumbnail_visible FROM Photos WHERE file_id = 10"), 0);
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_DuplicatePlans_DeleteSuccess_001, TestSize.Level1)
{
    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);

    ReverseCloneResourcePlan plan;
    plan.matchType = ReverseCloneMatchType::NORMAL_SIGNATURE;
    plan.donor.fileId = 200;
    plan.donor.dateTaken = 1700000000000;
    plan.donor.originalFileId = 150;

    std::string deleteKey;
    ASSERT_TRUE(GenerateKey(150, 1700000000000, deleteKey));
    PutValue(stores.monthMaster, deleteKey);
    PutValue(stores.yearMaster, deleteKey);

    std::vector<ReverseCloneResourcePlan> plans = { plan };
    EXPECT_TRUE(absorber.Absorb(g_rdbStore, plans));
    ASSERT_NO_FATAL_FAILURE(stores.ReopenMasters());
    ExpectMissing(stores.monthMaster, deleteKey);
    ExpectMissing(stores.yearMaster, deleteKey);
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_DuplicatePlans_DeleteFail_001, TestSize.Level1)
{
    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);
    absorber.monthStores_.master = std::make_shared<MediaLibraryKvStore>();
    absorber.yearStores_.master = std::make_shared<MediaLibraryKvStore>();

    ReverseCloneResourcePlan plan;
    plan.matchType = ReverseCloneMatchType::NORMAL_SIGNATURE;
    plan.donor.fileId = 200;
    plan.donor.dateTaken = 1700000000000;

    std::vector<ReverseCloneResourcePlan> plans = { plan };
    ReverseCloneKvStoreAbsorbStats stats;
    EXPECT_EQ(absorber.AbsorbDuplicatePhotos(plans, stats), E_OK);
    EXPECT_EQ(stats.skipped, 2);
    EXPECT_EQ(stats.deletedMonth, 0);
    EXPECT_EQ(stats.deletedYear, 0);
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_DuplicatePlans_GenerateKeyFail_001, TestSize.Level1)
{
    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);

    ReverseCloneResourcePlan plan;
    plan.matchType = ReverseCloneMatchType::NORMAL_SIGNATURE;
    plan.donor.fileId = 200;
    plan.donor.dateTaken = INT64_MAX;

    std::vector<ReverseCloneResourcePlan> plans = { plan };
    ReverseCloneKvStoreAbsorbStats stats;
    EXPECT_EQ(absorber.AbsorbDuplicatePhotos(plans, stats), E_OK);
    EXPECT_EQ(stats.skipped, 1);
    EXPECT_EQ(stats.deletedMonth, 0);
    EXPECT_EQ(stats.deletedYear, 0);
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_CopyAll_MasterNull_001, TestSize.Level1)
{
    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);
    absorber.monthStores_.master = nullptr;

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_CopyAll_TempNull_001, TestSize.Level1)
{
    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);
    absorber.monthStores_.temp = nullptr;

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_CopyAll_PutFail_001, TestSize.Level1)
{
    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);
    absorber.monthStores_.temp = std::make_shared<MediaLibraryKvStore>();

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_FALSE(absorber.Absorb(g_rdbStore, plans));
}

HWTEST_F(ReverseCloneKvStoreAbsorberTest, Absorb_Success_001, TestSize.Level1)
{
    InsertTestPhoto(1, 1700000000000, 100);

    TestStores stores;
    ASSERT_TRUE(stores.IsValid());
    ReverseCloneKvStoreAbsorber absorber;
    stores.Inject(absorber);

    std::string oldKey;
    ASSERT_TRUE(GenerateKey(100, 1700000000000, oldKey));
    PutValue(stores.monthMaster, oldKey);
    PutValue(stores.yearMaster, oldKey);

    std::string tempKey;
    ASSERT_TRUE(GenerateKey(2, 1700000001000, tempKey));
    PutValue(stores.monthTemp, tempKey);
    PutValue(stores.yearTemp, tempKey);

    std::vector<ReverseCloneResourcePlan> plans;
    EXPECT_TRUE(absorber.Absorb(g_rdbStore, plans));
    std::string newKey;
    ASSERT_TRUE(GenerateKey(1, 1700000000000, newKey));
    ASSERT_NO_FATAL_FAILURE(stores.ReopenMasters());
    for (const auto &store : {stores.monthMaster, stores.yearMaster}) {
        ExpectValue(store, newKey, oldKey);
        ExpectValue(store, tempKey, tempKey);
        ExpectMissing(store, oldKey);
    }
}

// Keep the production store IDs and isolate all data under the test root.
// InitStores checks the open results without rebuilding owner stores or modifying device ACLs.
class ReverseCloneKvStoreAbsorberProdDirTest : public testing::Test {
public:
    void SetUp() override
    {
        RemoveTree(initRoot_);
        ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(masterDir_));
        ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(tempDir_));
    }

    void TearDown() override
    {
        RemoveTree(initRoot_);
    }

protected:
    // InitSingleKvstore rejects an empty base directory before opening any device database.
    const std::string initRoot_ = UT_KVDB_BASE + "/init";
    const std::string masterDir_ = initRoot_ + "/master";
    const std::string tempDir_ = initRoot_ + "/temp";
};

HWTEST_F(ReverseCloneKvStoreAbsorberProdDirTest, Init_ProdDirs_Success_001, TestSize.Level1)
{
    ReverseCloneKvStoreAbsorber absorber;
    absorber.masterBaseDir_ = masterDir_;
    absorber.tempBaseDir_ = tempDir_;
    EXPECT_EQ(absorber.InitStores(), ReverseCloneKvStoreAbsorbResult::SUCCESS)
        << "all four stores should open when master/temp kvdb dirs are valid";
    EXPECT_NE(absorber.monthStores_.master, nullptr);
    EXPECT_NE(absorber.yearStores_.master, nullptr);
    EXPECT_NE(absorber.monthStores_.temp, nullptr);
    EXPECT_NE(absorber.yearStores_.temp, nullptr);
}

HWTEST_F(ReverseCloneKvStoreAbsorberProdDirTest, Init_ProdDirs_MasterCorrupted_001, TestSize.Level1)
{
    ReverseCloneKvStoreAbsorber absorber;
    absorber.masterBaseDir_ = "";
    absorber.tempBaseDir_ = tempDir_;
    EXPECT_EQ(absorber.InitStores(), ReverseCloneKvStoreAbsorbResult::MASTER_CORRUPTED)
        << "master stores fail to open while temp stores stay valid";
    EXPECT_EQ(absorber.monthStores_.master, nullptr);
    EXPECT_EQ(absorber.yearStores_.master, nullptr);
    EXPECT_NE(absorber.monthStores_.temp, nullptr);
    EXPECT_NE(absorber.yearStores_.temp, nullptr);
}

HWTEST_F(ReverseCloneKvStoreAbsorberProdDirTest, Init_ProdDirs_TempCorrupted_001, TestSize.Level1)
{
    ReverseCloneKvStoreAbsorber absorber;
    absorber.masterBaseDir_ = masterDir_;
    absorber.tempBaseDir_ = "";
    EXPECT_EQ(absorber.InitStores(), ReverseCloneKvStoreAbsorbResult::TEMP_CORRUPTED)
        << "temp stores fail to open while master stores stay valid";
    EXPECT_NE(absorber.monthStores_.master, nullptr);
    EXPECT_NE(absorber.yearStores_.master, nullptr);
    EXPECT_EQ(absorber.monthStores_.temp, nullptr);
    EXPECT_EQ(absorber.yearStores_.temp, nullptr);
}

HWTEST_F(ReverseCloneKvStoreAbsorberProdDirTest, Init_ProdDirs_BothCorrupted_001, TestSize.Level1)
{
    ReverseCloneKvStoreAbsorber absorber;
    absorber.masterBaseDir_ = "";
    absorber.tempBaseDir_ = "";
    EXPECT_EQ(absorber.InitStores(), ReverseCloneKvStoreAbsorbResult::BOTH_CORRUPTED)
        << "both master and temp stores fail to open";
    EXPECT_EQ(absorber.monthStores_.master, nullptr);
    EXPECT_EQ(absorber.yearStores_.master, nullptr);
    EXPECT_EQ(absorber.monthStores_.temp, nullptr);
    EXPECT_EQ(absorber.yearStores_.temp, nullptr);
}
}
}
