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

#define MLOG_TAG "LakeRepairExecutorTest"

#include "lake_repair_executor_test.h"

#include <memory>
#include <string>
#include <vector>

#include "consistency_check_data_types.h"
#include "lake_check_decision.h"
#include "lake_repair_executor.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_errno.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "rdb_store.h"
#include "userfile_manager_types.h"

namespace OHOS {
namespace Media {
using namespace testing::ext;
using namespace OHOS::NativeRdb;

namespace {
static std::shared_ptr<MediaLibraryRdbStore> g_mlStore;
static std::shared_ptr<NativeRdb::RdbStore> g_rdbStore;
static const std::string TEST_DIR = "/data/test/lake_repair_executor";
static const std::string TEST_CONTENT = "lake_repair_executor_test_content";

// Non-existent fileId used when a real DB row is not required by the assertion.
constexpr int32_t NON_EXIST_FILE_ID = 9000001;
// Sentinel returned by QueryIntColumn when the row is missing or the column cannot be read.
constexpr int32_t QUERY_COL_NOT_FOUND = -1;
// Fixed timestamp (ms since epoch) written to MEDIA_DATE_ADDED / MEDIA_DATE_MODIFIED in InsertPhotoRow.
constexpr int64_t TEST_TIMESTAMP_MS = 1752000000000;

// Create a file at `path` with a fixed body and return its on-disk size.
static int64_t CreateMatchingFile(const std::string &path)
{
    MediaFileUtils::DeleteFile(path);
    EXPECT_TRUE(MediaFileUtils::CreateFile(path));
    EXPECT_TRUE(MediaFileUtils::WriteStrToFile(path, TEST_CONTENT));
    FileStatInfo statInfo;
    EXPECT_TRUE(MediaFileUtils::GetFileStat(path, statInfo) && statInfo.exists);
    return statInfo.size;
}

struct RecordSpec {
    int32_t fileId;
    std::string data;
    std::string storagePath;
    int64_t size;
    int32_t fileSourceType;
    int32_t hidden {0};
    int64_t timePending {0};
};

static ConsistencyCheck::PhotoRecord MakeRecord(const RecordSpec &spec)
{
    ConsistencyCheck::PhotoRecord record;
    record.fileId = spec.fileId;
    record.position = static_cast<int32_t>(PhotoPositionType::LOCAL);
    record.size = spec.size;
    record.data = spec.data;
    record.storagePath = spec.storagePath;
    record.fileSourceType = spec.fileSourceType;
    record.hidden = spec.hidden;
    record.timePending = spec.timePending;
    record.displayName = "repair_test.jpg";
    return record;
}

static int32_t QueryIntColumn(int64_t fileId, const std::string &column)
{
    if (g_rdbStore == nullptr) {
        return QUERY_COL_NOT_FOUND;
    }
    std::string sql = "SELECT " + column + " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
        MediaColumn::MEDIA_ID + "=" + std::to_string(fileId);
    auto resultSet = g_rdbStore->QuerySql(sql, std::vector<std::string> {});
    if (resultSet == nullptr || resultSet->GoToNextRow() != E_OK) {
        return QUERY_COL_NOT_FOUND;
    }
    int32_t value = QUERY_COL_NOT_FOUND;
    resultSet->GetInt(0, value);
    return value;
}

// Insert a Photos row mirroring the known-good InsertPortraitToPhotos pattern: PHOTO_FILE_SOURCE_TYPE is
// intentionally left unset so the insert_photo_insert_source_album trigger (WHEN file_source_type !=
// TEMP_FILE_MANAGER) does not fire. The repair update later sets PHOTO_FILE_SOURCE_TYPE.
static int64_t InsertPhotoRow(const std::string &data, const std::string &storagePath, int64_t size,
    int32_t hidden, int64_t timePending)
{
    NativeRdb::ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_FILE_PATH, data);
    values.PutString(PhotoColumn::PHOTO_STORAGE_PATH, storagePath);
    values.PutLong(MediaColumn::MEDIA_SIZE, size);
    values.PutInt(MediaColumn::MEDIA_HIDDEN, hidden);
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, timePending);
    values.PutLong(MediaColumn::MEDIA_DATE_TRASHED, 0);
    values.PutString(MediaColumn::MEDIA_TITLE, "repair_test");
    values.PutString(MediaColumn::MEDIA_NAME, "repair_test.jpg");
    values.PutLong(MediaColumn::MEDIA_DATE_ADDED, TEST_TIMESTAMP_MS);
    values.PutLong(MediaColumn::MEDIA_DATE_MODIFIED, TEST_TIMESTAMP_MS);
    values.PutInt(PhotoColumn::PHOTO_IS_TEMP, 0);
    values.PutInt(PhotoColumn::PHOTO_BURST_COVER_LEVEL, 1);
    int64_t fileId = -1;
    int32_t ret = g_rdbStore->Insert(fileId, PhotoColumn::PHOTOS_TABLE, values);
    EXPECT_EQ(ret, E_OK);
    EXPECT_GT(fileId, 0);
    return fileId;
}

static void DeleteAllInTestDir()
{
    for (const auto &name : {"data.jpg", "storage.jpg", "data_keep.jpg", "data_h1.jpg", "data_h0.jpg",
             "data_tp.jpg", ".temp_data_tp.jpg"}) {
        MediaFileUtils::DeleteFile(TEST_DIR + "/" + name);
    }
}
} // namespace

void LakeRepairExecutorTest::SetUpTestCase()
{
    MediaLibraryUnitTestUtils::Init();
    g_mlStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    ASSERT_NE(g_mlStore, nullptr);
    g_rdbStore = g_mlStore->GetRaw();
    ASSERT_NE(g_rdbStore, nullptr);
    MediaLibraryUnitTestUtils::CreateBasicTables(g_mlStore);
    MediaPureFileUtils::CreateDirectory(TEST_DIR);
}

void LakeRepairExecutorTest::TearDownTestCase()
{
    DeleteAllInTestDir();
    MediaFileUtils::DeleteDir(TEST_DIR);
    MediaLibraryUnitTestUtils::ClearTable(PhotoColumn::PHOTOS_TABLE);
}

void LakeRepairExecutorTest::SetUp()
{
    DeleteAllInTestDir();
}

void LakeRepairExecutorTest::TearDown() {}

// S1: nullptr store guard

/**
 * @tc.name: RepairBatch_NullptrStore_ReturnsDefault_001
 * @tc.desc: nullptr rdbStore is rejected with a default (all-zero) result, no crash.
 * @tc.type: FUNC
 */
HWTEST_F(LakeRepairExecutorTest, RepairBatch_NullptrStore_ReturnsDefault_001, TestSize.Level1)
{
    std::vector<ConsistencyCheck::PhotoRecord> records;
    records.push_back(MakeRecord({.fileId = 1, .data = "/data/test/none_a.jpg",
        .storagePath = "/data/test/none_b.jpg", .size = 100,
        .fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE)}));

    LakeRepairExecutor executor;
    RepairBatchResult result = executor.RepairBatch(nullptr, records, false);

    EXPECT_EQ(result.repairedCount, 0);
    EXPECT_EQ(result.skippedCount, 0);
    EXPECT_EQ(result.failedCount, 0);
    EXPECT_TRUE(result.repairedRecords.empty());
    EXPECT_TRUE(result.actionCounts.empty());
}

// S2: empty input

/**
 * @tc.name: RepairBatch_EmptyRecords_ReturnsDefault_001
 * @tc.desc: empty records yields a default result and never touches the store.
 * @tc.type: FUNC
 */
HWTEST_F(LakeRepairExecutorTest, RepairBatch_EmptyRecords_ReturnsDefault_001, TestSize.Level1)
{
    ASSERT_NE(g_rdbStore, nullptr);
    std::vector<ConsistencyCheck::PhotoRecord> records;

    LakeRepairExecutor executor;
    RepairBatchResult result = executor.RepairBatch(g_rdbStore, records, false);

    EXPECT_EQ(result.repairedCount, 0);
    EXPECT_EQ(result.skippedCount, 0);
    EXPECT_EQ(result.failedCount, 0);
    EXPECT_TRUE(result.repairedRecords.empty());
    EXPECT_TRUE(result.actionCounts.empty());
}

// S3: all files missing -> all skipped, bookkeeping still recorded

/**
 * @tc.name: RepairBatch_AllFilesMissing_SkipsAll_001
 * @tc.desc: records whose data and storagePath do not exist are classified as SKIP_MESSY,
 *           counted as skipped, and excluded from repairedRecords; actionCounts and
 *           timePendingCounts are still populated for every input record.
 * @tc.type: FUNC
 */
HWTEST_F(LakeRepairExecutorTest, RepairBatch_AllFilesMissing_SkipsAll_001, TestSize.Level1)
{
    ASSERT_NE(g_rdbStore, nullptr);
    std::vector<ConsistencyCheck::PhotoRecord> records;
    records.push_back(MakeRecord({.fileId = NON_EXIST_FILE_ID, .data = "/data/test/missing_a.jpg",
        .storagePath = "/data/test/missing_b.jpg", .size = 100,
        .fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA)}));
    records.push_back(MakeRecord({.fileId = NON_EXIST_FILE_ID + 1, .data = "/data/test/missing_c.jpg",
        .storagePath = "/data/test/missing_d.jpg", .size = 100,
        .fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE),
        .hidden = 1, .timePending = -5}));

    LakeRepairExecutor executor;
    RepairBatchResult result = executor.RepairBatch(g_rdbStore, records, false);

    EXPECT_EQ(result.repairedCount, 0);
    EXPECT_EQ(result.skippedCount, 2);
    EXPECT_EQ(result.failedCount, 0);
    EXPECT_TRUE(result.repairedRecords.empty());
    EXPECT_EQ(result.actionCounts[LakeRepairAction::SKIP_MESSY], 2);
    EXPECT_EQ(result.timePendingCounts[0], 1);
    EXPECT_EQ(result.timePendingCounts[-5], 1);
}

// S4: DEDUP_KEEP_STORAGE repairs, deletes the redundant data file, keeps storage, and writes the row

/**
 * @tc.name: RepairBatch_DedupKeepStorage_DeletesDataFile_001
 * @tc.desc: both data and storage files match size and file_source_type=MEDIA_HO_LAKE ->
 *           DEDUP_KEEP_STORAGE: the data file (redundant) is deleted, the storage file is kept,
 *           the record is repaired, and the DB row is normalized to lake (file_source_type=MEDIA_HO_LAKE,
 *           hidden=0, time_pending=0).
 * @tc.type: FUNC
 */
HWTEST_F(LakeRepairExecutorTest, RepairBatch_DedupKeepStorage_DeletesDataFile_001, TestSize.Level1)
{
    ASSERT_NE(g_rdbStore, nullptr);
    std::string dataPath = TEST_DIR + "/data.jpg";
    std::string storagePath = TEST_DIR + "/storage.jpg";
    int64_t size = CreateMatchingFile(dataPath);
    EXPECT_EQ(CreateMatchingFile(storagePath), size);

    int64_t fileId = InsertPhotoRow(dataPath, storagePath, size, 0, 0);
    ASSERT_GT(fileId, 0);

    auto record = MakeRecord({.fileId = static_cast<int32_t>(fileId), .data = dataPath,
        .storagePath = storagePath, .size = size,
        .fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE)});

    LakeRepairExecutor executor;
    RepairBatchResult result = executor.RepairBatch(g_rdbStore, {record}, false);

    EXPECT_EQ(result.repairedCount, 1);
    EXPECT_EQ(result.skippedCount, 0);
    EXPECT_EQ(result.actionCounts[LakeRepairAction::DEDUP_KEEP_STORAGE], 1);
    ASSERT_EQ(result.repairedRecords.size(), 1);
    EXPECT_EQ(result.repairedRecords[0].fileId, static_cast<int32_t>(fileId));

    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(dataPath));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(storagePath));

    EXPECT_EQ(QueryIntColumn(fileId, PhotoColumn::PHOTO_FILE_SOURCE_TYPE),
        static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
    EXPECT_EQ(QueryIntColumn(fileId, MediaColumn::MEDIA_HIDDEN), 0);
    EXPECT_EQ(QueryIntColumn(fileId, MediaColumn::MEDIA_TIME_PENDING), 0);
}

// S4: DEDUP_KEEP_DATA ordering — dataHidden bucket precedes dataNoHidden bucket in repairedRecords

/**
 * @tc.name: RepairBatch_DedupKeepData_OrdersHiddenBeforeNoHidden_001
 * @tc.desc: two DEDUP_KEEP_DATA records (hidden=1 and hidden=0) are both repaired; the hidden
 *           record (dataHidden bucket) precedes the non-hidden one (dataNoHidden bucket) in
 *           repairedRecords, and actionCounts[DEDUP_KEEP_DATA] == 2.
 * @tc.type: FUNC
 */
HWTEST_F(LakeRepairExecutorTest, RepairBatch_DedupKeepData_OrdersHiddenBeforeNoHidden_001, TestSize.Level1)
{
    ASSERT_NE(g_rdbStore, nullptr);
    std::string dataH1 = TEST_DIR + "/data_h1.jpg";
    std::string dataH0 = TEST_DIR + "/data_h0.jpg";
    int64_t sizeH1 = CreateMatchingFile(dataH1);
    int64_t sizeH0 = CreateMatchingFile(dataH0);

    auto recHidden = MakeRecord({.fileId = NON_EXIST_FILE_ID, .data = dataH1,
        .storagePath = "/data/test/missing_h1.jpg", .size = sizeH1,
        .fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA), .hidden = 1});
    auto recNoHidden = MakeRecord({.fileId = NON_EXIST_FILE_ID + 1, .data = dataH0,
        .storagePath = "/data/test/missing_h0.jpg", .size = sizeH0,
        .fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA)});

    LakeRepairExecutor executor;
    RepairBatchResult result = executor.RepairBatch(g_rdbStore, {recNoHidden, recHidden}, false);

    EXPECT_EQ(result.repairedCount, 2);
    EXPECT_EQ(result.actionCounts[LakeRepairAction::DEDUP_KEEP_DATA], 2);
    ASSERT_EQ(result.repairedRecords.size(), 2);
    EXPECT_EQ(result.repairedRecords[0].fileId, NON_EXIST_FILE_ID);      // hidden bucket first
    EXPECT_EQ(result.repairedRecords[1].fileId, NON_EXIST_FILE_ID + 1);  // no-hidden bucket second
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(dataH1));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(dataH0));
}

// S5: timePending == TIME_PENDING_HIDE_IN_PROGRESS keeps the .temp_ file, deletes the final file

/**
 * @tc.name: RepairBatch_TimePendingHideInProgress_KeepsTempDeletesFinal_001
 * @tc.desc: DEDUP_KEEP_STORAGE with timePending == TIME_PENDING_HIDE_IN_PROGRESS (-5) skips the
 *           .temp_ file deletion and only deletes the final redundant file: the .temp_ data file
 *           survives, the final data file is removed, and the storage file is kept.
 * @tc.type: FUNC
 */
HWTEST_F(LakeRepairExecutorTest, RepairBatch_TimePendingHideInProgress_KeepsTempDeletesFinal_001, TestSize.Level1)
{
    ASSERT_NE(g_rdbStore, nullptr);
    std::string dataPath = TEST_DIR + "/data_tp.jpg";
    std::string storagePath = TEST_DIR + "/storage.jpg";
    std::string tempDataPath = MediaPathUtils::GetTempFilePath(dataPath);
    int64_t size = CreateMatchingFile(dataPath);
    EXPECT_EQ(CreateMatchingFile(storagePath), size);
    // pre-create the .temp_ sibling of the redundant data file
    EXPECT_TRUE(MediaFileUtils::CreateFile(tempDataPath));
    EXPECT_TRUE(MediaFileUtils::WriteStrToFile(tempDataPath, TEST_CONTENT));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(tempDataPath));

    auto record = MakeRecord({.fileId = NON_EXIST_FILE_ID, .data = dataPath,
        .storagePath = storagePath, .size = size,
        .fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE),
        .timePending = TIME_PENDING_HIDE_IN_PROGRESS});

    LakeRepairExecutor executor;
    RepairBatchResult result = executor.RepairBatch(g_rdbStore, {record}, false);

    EXPECT_EQ(result.repairedCount, 1);
    EXPECT_EQ(result.actionCounts[LakeRepairAction::DEDUP_KEEP_STORAGE], 1);
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(dataPath));          // final redundant file deleted
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(tempDataPath));       // .temp_ sibling preserved
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(storagePath));        // kept file still present
}
} // namespace Media
} // namespace OHOS
