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

#define MLOG_TAG "ReverseCloneResourcePlanTest"

#include "album_asset_absorb.h"
#include "reverse_clone_candidate_resolver.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#include "reverse_clone_resource_executor.h"
#include "reverse_clone_resource_inherit_helper.h"
#include "reverse_clone_resource_inherit_service.h"
#include "reverse_clone_resource_plan_builder.h"

#include "gtest/gtest.h"
#include <gtest/hwext/gtest-ext.h>
#include "distributed_kv_data_manager.h"
#include "media_file_utils.h"
#include "media_column.h"
#include "medialibrary_db_const.h"
#include "medialibrary_errno.h"
#include "medialibrary_kvstore.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_type_const.h"
#include "rdb_helper.h"
#include "userfile_manager_types.h"

#include <fstream>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
constexpr int32_t ABSORBED_FILE_ID = 100;
constexpr int32_t DONOR_FILE_ID = 200;
const std::string CLOUD_PATH = "/storage/cloud/files/Photo/1/IMG_001.jpg";
const std::string SOURCE_ROOT = "/storage/media/local/files/reverse_restore";
const std::string SOURCE_ORIGIN_PATH = "/storage/media/local/files/reverse_restore/Photo/1/IMG_001.jpg";
const std::string RELATIVE_PATH = "/Photo/1/IMG_001.jpg";
const std::string TARGET_ORIGIN_PATH = "/storage/media/local/files/Photo/1/IMG_001.jpg";
const std::string TARGET_THUMB_DIR = "/storage/media/local/files/.thumbs/Photo/1/IMG_001.jpg";
const std::string SOURCE_THUMB_DIR = "/storage/media/local/files/reverse_restore/.thumbs/Photo/1/IMG_001.jpg";
const std::string THUMB_NAME = "THM.jpg";
const std::string LAKE_STORAGE_PATH = "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/Pictures/weibo/IMG_001.jpg";
const std::string TEST_DB_PATH = "/data/test/backup/reverse_clone_resource_plan_test.db";

FileInfo MakeFileInfo()
{
    FileInfo fileInfo;
    fileInfo.fileIdOld = ABSORBED_FILE_ID;
    fileInfo.cloudPath = CLOUD_PATH;
    fileInfo.relativePath = RELATIVE_PATH;
    fileInfo.displayName = "IMG_001.jpg";
    fileInfo.cloudUniqueId = "cloud-id-001";
    fileInfo.fileSize = 4096;
    fileInfo.orientation = 90;
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    fileInfo.dateModified = 123456789;
    fileInfo.dateTaken = 987654321;
    fileInfo.thumbnailReady = 0;
    fileInfo.lcdVisitTime = 0;
    fileInfo.fileSourceType = FileSourceType::MEDIA;
    fileInfo.valMap[PhotoColumn::PHOTO_EDIT_TIME] = static_cast<int64_t>(77);
    return fileInfo;
}

ReverseCloneAssetResource MakeDonor(const std::string &cloudPath = CLOUD_PATH)
{
    ReverseCloneAssetResource donor;
    donor.fileId = DONOR_FILE_ID;
    donor.cloudPath = cloudPath;
    donor.localRoot = MediaPathUtils::GetDir(MediaPathType::LOCAL_FILES, AdaptAccount::NO);
    donor.fingerprint.cloudId = "cloud-id-001";
    donor.fingerprint.displayName = "IMG_001.jpg";
    donor.fingerprint.fileSize = 4096;
    donor.fingerprint.orientation = 90;
    donor.fingerprint.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    donor.fileSourceType = FileSourceType::MEDIA;
    donor.dateModified = 123456789;
    donor.dateTaken = 987654321;
    return donor;
}

ReverseCloneAssetResource MakeLakeDonor()
{
    ReverseCloneAssetResource donor = MakeDonor("");
    donor.fileSourceType = FileSourceType::MEDIA_HO_LAKE;
    donor.storagePath = LAKE_STORAGE_PATH;
    donor.inode = "12345";
    return donor;
}

ReverseCloneCandidate MakeCandidate(ReverseCloneMatchType matchType, const ReverseCloneAssetResource &donor)
{
    ReverseCloneCandidate candidate;
    candidate.matchType = matchType;
    candidate.donor = donor;
    return candidate;
}

ReverseCloneResourcePlan MakePlan(int32_t absorbedFileId, int32_t donorFileId,
    ReverseCloneResourceDecision decision)
{
    ReverseCloneResourcePlan plan;
    plan.decision = decision;
    plan.matchType = ReverseCloneMatchType::NORMAL_SIGNATURE;
    plan.absorbed.fileId = absorbedFileId;
    plan.absorbed.cloudPath = CLOUD_PATH;
    plan.donor.fileId = donorFileId;
    plan.donor.cloudPath = CLOUD_PATH;
    return plan;
}

class SelfDuplicateAlbumAssetAbsorb {
public:
    using DuplicateCount = AlbumAssetAbsorb::DuplicateCount;

    void CheckAndRemoveDuplicatePhotos(const std::shared_ptr<NativeRdb::RdbStore> &,
        std::vector<FileInfo> &fileInfos, int32_t, int32_t,
        std::vector<ReverseCloneResourcePlan> &resourcePlans,
        const std::unordered_set<int32_t> &, AlbumAssetAbsorb::DuplicateCount &,
        std::unordered_map<int32_t, int32_t> &duplicateDonorMap)
    {
        if (fileInfos.empty()) {
            return;
        }

        const int32_t fileId = fileInfos.front().fileIdOld;
        fileInfos.front().deletedSrcdbFileId = fileId;
        resourcePlans.emplace_back(MakePlan(fileId, fileId, ReverseCloneResourceDecision::INHERIT));
        duplicateDonorMap.emplace(fileId, fileId);
    }
};

class ReverseCloneResourcePlanRdbCallback final : public NativeRdb::RdbOpenCallback {
public:
    int OnCreate(NativeRdb::RdbStore &store) override
    {
        int32_t ret = store.ExecuteSql("CREATE TABLE IF NOT EXISTS Photos ("
            "file_id INTEGER PRIMARY KEY, "
            "data TEXT, "
            "cloud_id TEXT, "
            "display_name TEXT, "
            "size BIGINT DEFAULT 0, "
            "orientation INT DEFAULT 0, "
            "media_type INT DEFAULT 1, "
            "date_taken BIGINT DEFAULT 0, "
            "date_modified BIGINT DEFAULT 0, "
            "edit_time BIGINT DEFAULT 0, "
            "thumbnail_ready BIGINT DEFAULT 0, "
            "lcd_visit_time INT DEFAULT 0, "
            "subtype INT DEFAULT 0, "
            "moving_photo_effect_mode INT DEFAULT 0, "
            "clean_flag INT DEFAULT 0, "
            "position INT DEFAULT 1, "
            "local_asset_size BIGINT DEFAULT 0, "
            "thumbnail_visible INT DEFAULT 0, "
            "file_source_type INT DEFAULT 0, "
            "storage_path TEXT, "
            "inode TEXT);");
        if (ret != NativeRdb::E_OK) {
            return ret;
        }
        return store.ExecuteSql("CREATE TABLE IF NOT EXISTS tab_photos_ext ("
            "photo_id INTEGER PRIMARY KEY, "
            "thumbnail_size BIGINT DEFAULT 0, "
            "editdata_size BIGINT DEFAULT 0);");
    }

    int OnUpgrade(NativeRdb::RdbStore &, int, int) override
    {
        return NativeRdb::E_OK;
    }
};

std::shared_ptr<NativeRdb::RdbStore> CreateReverseClonePlanStore(const std::string &dbPath = TEST_DB_PATH)
{
    int32_t errCode = NativeRdb::E_OK;
    ReverseCloneResourcePlanRdbCallback callback;
    NativeRdb::RdbHelper::DeleteRdbStore(dbPath);
    return NativeRdb::RdbHelper::GetRdbStore(NativeRdb::RdbStoreConfig(dbPath), 1, callback, errCode);
}

std::string GetParentDir(const std::string &path)
{
    size_t pos = path.find_last_of('/');
    return pos == std::string::npos ? "" : path.substr(0, pos);
}

void WriteTestFile(const std::string &path, const std::string &content)
{
    ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(GetParentDir(path)));
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(out.is_open());
    out << content;
    out.close();
}

std::string ReadTestFile(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void CleanReverseCloneExecutorFiles()
{
    MediaFileUtils::DeleteFile(TARGET_ORIGIN_PATH);
    MediaFileUtils::DeleteFile(SOURCE_ORIGIN_PATH);
    MediaFileUtils::DeleteFile(LAKE_STORAGE_PATH);
    MediaFileUtils::DeleteDir(TARGET_THUMB_DIR);
    MediaFileUtils::DeleteDir(SOURCE_THUMB_DIR);
}

void InsertExecutorTargetRow(const std::shared_ptr<NativeRdb::RdbStore> &store, int32_t fileId = ABSORBED_FILE_ID,
    int32_t position = static_cast<int32_t>(PhotoPositionType::CLOUD), const std::string &storagePath = "")
{
    ASSERT_NE(store, nullptr);
    const std::string sql = "INSERT OR REPLACE INTO Photos (file_id, data, cloud_id, display_name, size, "
        "orientation, media_type, date_modified, position, file_source_type, storage_path) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
    std::vector<NativeRdb::ValueObject> args = {
        fileId,
        CLOUD_PATH,
        "cloud-id-001",
        "IMG_001.jpg",
        static_cast<int64_t>(4096),
        90,
        static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE),
        static_cast<int64_t>(123456789),
        position,
        static_cast<int32_t>(FileSourceType::MEDIA),
        storagePath,
    };
    ASSERT_EQ(store->ExecuteSql(sql, args), NativeRdb::E_OK);
}

int32_t QueryPhotoPosition(const std::shared_ptr<NativeRdb::RdbStore> &store, int32_t fileId)
{
    std::vector<NativeRdb::ValueObject> args = { fileId };
    auto resultSet = store->QuerySql("SELECT position FROM Photos WHERE file_id = ?", args);
    EXPECT_NE(resultSet, nullptr);
    if (resultSet == nullptr) {
        return -1;
    }
    int32_t ret = resultSet->GoToFirstRow();
    EXPECT_EQ(ret, NativeRdb::E_OK);
    if (ret != NativeRdb::E_OK) {
        resultSet->Close();
        return -1;
    }
    int32_t position = -1;
    EXPECT_EQ(resultSet->GetInt(0, position), NativeRdb::E_OK);
    resultSet->Close();
    return position;
}

int32_t QueryPhotoFileSourceType(const std::shared_ptr<NativeRdb::RdbStore> &store, int32_t fileId)
{
    std::vector<NativeRdb::ValueObject> args = { fileId };
    auto resultSet = store->QuerySql("SELECT file_source_type FROM Photos WHERE file_id = ?", args);
    EXPECT_NE(resultSet, nullptr);
    if (resultSet == nullptr) {
        return -1;
    }
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        resultSet->Close();
        return -1;
    }
    int32_t fileSourceType = -1;
    EXPECT_EQ(resultSet->GetInt(0, fileSourceType), NativeRdb::E_OK);
    resultSet->Close();
    return fileSourceType;
}

std::string QueryPhotoStoragePath(const std::shared_ptr<NativeRdb::RdbStore> &store, int32_t fileId)
{
    std::vector<NativeRdb::ValueObject> args = { fileId };
    auto resultSet = store->QuerySql("SELECT storage_path FROM Photos WHERE file_id = ?", args);
    EXPECT_NE(resultSet, nullptr);
    if (resultSet == nullptr) {
        return "";
    }
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        resultSet->Close();
        return "";
    }
    std::string storagePath;
    EXPECT_EQ(resultSet->GetString(0, storagePath), NativeRdb::E_OK);
    resultSet->Close();
    return storagePath;
}

ReverseCloneResourcePlan MakeExecutorPlan()
{
    ReverseCloneResourcePlan plan;
    plan.decision = ReverseCloneResourceDecision::INHERIT;
    plan.matchType = ReverseCloneMatchType::SAME_CLOUD_VERSION;
    plan.absorbed.fileId = ABSORBED_FILE_ID;
    plan.absorbed.cloudPath = CLOUD_PATH;
    plan.absorbed.fingerprint.fileSize = 4096;
    plan.absorbed.fingerprint.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    plan.donor = MakeDonor();
    plan.donor.relativePath = RELATIVE_PATH;
    plan.donor.localRoot = SOURCE_ROOT;
    return plan;
}
} // namespace

class ReverseCloneResourcePlanTest : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override
    {
        CleanReverseCloneExecutorFiles();
    }
    void TearDown() override
    {
        CleanReverseCloneExecutorFiles();
        NativeRdb::RdbHelper::DeleteRdbStore(TEST_DB_PATH);
    }
};

namespace {
void ExpectSameKvTask(const ReverseCloneKvStoreTask &expected, const ReverseCloneKvStoreTask &actual)
{
    EXPECT_EQ(expected.oldFileId, actual.oldFileId);
    EXPECT_EQ(expected.oldDateKey, actual.oldDateKey);
    EXPECT_EQ(expected.newFileId, actual.newFileId);
    EXPECT_EQ(expected.newDateKey, actual.newDateKey);
    EXPECT_EQ(expected.writeMode, actual.writeMode);
}

void ExpectSameKvTasks(const std::vector<ReverseCloneKvStoreTask> &expected,
    const std::vector<ReverseCloneKvStoreTask> &actual)
{
    ASSERT_EQ(expected.size(), actual.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        ExpectSameKvTask(expected[i], actual[i]);
    }
}
} // namespace

HWTEST_F(ReverseCloneResourcePlanTest, FilterRetainedKvTasks_PreservesSurvivorOrderAndMapping_001,
    TestSize.Level1)
{
    auto store = CreateReverseClonePlanStore();
    ASSERT_NE(store, nullptr);
    constexpr int32_t firstId = 300;
    constexpr int32_t lastId = 100;
    constexpr int64_t dateTaken = 1795665000000;
    constexpr int64_t otherDateTaken = dateTaken + 1;
    const std::string insert = "INSERT INTO Photos (file_id, date_taken) VALUES (?, ?)";
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql(insert, {lastId, otherDateTaken}));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql(insert, {firstId, dateTaken}));
    const std::string dateKey = std::to_string(dateTaken);
    const std::string otherDateKey = std::to_string(otherDateTaken);
    const std::vector<ReverseCloneKvStoreTask> tasks = {
        {33, dateKey, firstId, dateKey},
        {22, dateKey, DONOR_FILE_ID, dateKey},
        {11, otherDateKey, lastId, otherDateKey},
    };

    ReverseCloneResourceInheritHelper helper;
    ASSERT_NO_FATAL_FAILURE(ExpectSameKvTasks({tasks.front(), tasks.back()},
        helper.FilterRetainedOldPhotoKvStoreTasks(store, tasks)));
}

HWTEST_F(ReverseCloneResourcePlanTest, FilterRetainedKvTasks_EmptyPhotosSkipsAllTasks_001, TestSize.Level1)
{
    auto store = CreateReverseClonePlanStore();
    ASSERT_NE(store, nullptr);
    const std::vector<ReverseCloneKvStoreTask> tasks = {{11, "1795665000000", DONOR_FILE_ID, "1795665000000"}};

    ReverseCloneResourceInheritHelper helper;
    EXPECT_TRUE(helper.FilterRetainedOldPhotoKvStoreTasks(store, tasks).empty());
}

HWTEST_F(ReverseCloneResourcePlanTest, FilterRetainedKvTasks_QueryFailureKeepsTasks_001, TestSize.Level1)
{
    auto store = CreateReverseClonePlanStore();
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("DROP TABLE Photos"));
    const std::vector<ReverseCloneKvStoreTask> tasks = {
        {11, "1795665000000", ABSORBED_FILE_ID, "1795665000000"},
        {22, "1795665000001", DONOR_FILE_ID, "1795665000001"},
    };

    ReverseCloneResourceInheritHelper helper;
    ASSERT_NO_FATAL_FAILURE(ExpectSameKvTasks(tasks, helper.FilterRetainedOldPhotoKvStoreTasks(store, tasks)));
}

namespace {
void AddKvSnapshotTables(NativeRdb::RdbStore &store)
{
    ASSERT_EQ(NativeRdb::E_OK, store.ExecuteSql("ALTER TABLE Photos ADD COLUMN time_pending BIGINT DEFAULT 0"));
    ASSERT_EQ(NativeRdb::E_OK, store.ExecuteSql("ALTER TABLE Photos ADD COLUMN is_temp INTEGER DEFAULT 0"));
    ASSERT_EQ(NativeRdb::E_OK, store.ExecuteSql("ALTER TABLE Photos ADD COLUMN date_trashed BIGINT DEFAULT 0"));
    ASSERT_EQ(NativeRdb::E_OK, store.ExecuteSql("CREATE TABLE tab_cloned_old_photos "
        "(file_id INTEGER PRIMARY KEY, old_file_id INTEGER)"));
}

int32_t CountKvTaskRows(const std::shared_ptr<NativeRdb::RdbStore> &store,
    const std::string &table, const std::string &where)
{
    const std::string countColumn = "row_count";
    auto rows = store->QuerySql("SELECT COUNT(*) AS " + countColumn + " FROM " + table + " WHERE " + where);
    if (rows == nullptr) {
        ADD_FAILURE() << "Count query did not return a result set";
        return -1;
    }
    int32_t index = -1;
    int32_t count = -1;
    EXPECT_EQ(NativeRdb::E_OK, rows->GoToFirstRow());
    EXPECT_EQ(NativeRdb::E_OK, rows->GetColumnIndex(countColumn, index));
    EXPECT_EQ(NativeRdb::E_OK, rows->GetInt(index, count));
    rows->Close();
    return count;
}
} // namespace

class ReverseCloneKvSnapshotTest : public ReverseCloneResourcePlanTest {
public:
    void SetUp() override
    {
        ReverseCloneResourcePlanTest::SetUp();
        store_ = CreateReverseClonePlanStore();
        ASSERT_NE(store_, nullptr);
        ASSERT_NO_FATAL_FAILURE(AddKvSnapshotTables(*store_));
    }

    void TearDown() override
    {
        store_.reset();
        ReverseCloneResourcePlanTest::TearDown();
    }

protected:
    static constexpr int64_t dateA = 1795665000000;
    static constexpr int64_t dateB = 1795665001000;

    void SeedSnapshotPhoto(int32_t fileId, int32_t originalFileId, int64_t dateTaken,
        int64_t timePending = 0, int32_t isTemp = 0, int64_t dateTrashed = 0)
    {
        ASSERT_EQ(store_->ExecuteSql("INSERT INTO Photos "
            "(file_id, date_taken, time_pending, is_temp, date_trashed) VALUES (?, ?, ?, ?, ?)",
            {fileId, dateTaken, timePending, isTemp, dateTrashed}), NativeRdb::E_OK);
        if (originalFileId > 0) {
            ASSERT_EQ(store_->ExecuteSql("INSERT INTO tab_cloned_old_photos (file_id, old_file_id) VALUES (?, ?)",
                {fileId, originalFileId}), NativeRdb::E_OK);
        }
    }

    void ExpectSnapshotTask(const std::vector<ReverseCloneKvStoreTask> &tasks,
        int32_t finalFileId, int32_t originalFileId, int64_t dateTaken)
    {
        const ReverseCloneKvStoreTask *matched = nullptr;
        for (const auto &task : tasks) {
            if (task.newFileId == finalFileId) {
                ASSERT_EQ(matched, nullptr);
                matched = &task;
            }
        }
        ASSERT_NE(matched, nullptr);
        EXPECT_EQ(matched->oldFileId, originalFileId);
        EXPECT_EQ(matched->newFileId, finalFileId);
        EXPECT_EQ(matched->oldDateKey, std::to_string(dateTaken));
        EXPECT_EQ(matched->newDateKey, std::to_string(dateTaken));
        EXPECT_EQ(matched->writeMode, ReverseCloneKvStoreWriteMode::OVERWRITE);
        EXPECT_TRUE(matched->IsValid());
    }

    std::shared_ptr<NativeRdb::RdbStore> store_;
};

HWTEST_F(ReverseCloneKvSnapshotTest, RetainedSnapshot_UsesOriginalAndUnmappedFileIds_001, TestSize.Level1)
{
    SeedSnapshotPhoto(200, 20, dateA);
    SeedSnapshotPhoto(201, 0, dateA);
    SeedSnapshotPhoto(202, 22, dateB);
    ASSERT_FALSE(HasFatalFailure());
    ReverseCloneResourceInheritHelper helper;

    const auto snapshot = helper.BuildRetainedOldPhotoKvStoreTasks(store_);

    ASSERT_EQ(snapshot.size(), 3);
    ExpectSnapshotTask(snapshot, 200, 20, dateA);
    ExpectSnapshotTask(snapshot, 201, 201, dateA);
    ExpectSnapshotTask(snapshot, 202, 22, dateB);
}

HWTEST_F(ReverseCloneKvSnapshotTest, RetainedSnapshot_ExcludesPendingTemporaryAndTrashedPhotos_001,
    TestSize.Level1)
{
    SeedSnapshotPhoto(200, 20, dateA);
    SeedSnapshotPhoto(201, 21, dateA, 42);
    SeedSnapshotPhoto(202, 22, dateA, 0, 1);
    SeedSnapshotPhoto(203, 23, dateA, 0, 0, dateB);
    ASSERT_FALSE(HasFatalFailure());
    ReverseCloneResourceInheritHelper helper;

    const auto snapshot = helper.BuildRetainedOldPhotoKvStoreTasks(store_);

    ASSERT_EQ(snapshot.size(), 1);
    ExpectSnapshotTask(snapshot, 200, 20, dateA);
}

HWTEST_F(ReverseCloneKvSnapshotTest, RetainedSnapshot_ReplacedRowsMatchDateAndKeepCapturedSource_001,
    TestSize.Level1)
{
    SeedSnapshotPhoto(200, 20, dateA);
    SeedSnapshotPhoto(201, 21, dateA);
    ASSERT_FALSE(HasFatalFailure());
    ReverseCloneResourceInheritHelper helper;
    const auto snapshot = helper.BuildRetainedOldPhotoKvStoreTasks(store_);
    ASSERT_EQ(snapshot.size(), 2);
    ASSERT_EQ(store_->ExecuteSql("DELETE FROM Photos WHERE file_id IN (200, 201)"), NativeRdb::E_OK);
    ASSERT_EQ(store_->ExecuteSql("DELETE FROM tab_cloned_old_photos WHERE file_id IN (200, 201)"),
        NativeRdb::E_OK);
    SeedSnapshotPhoto(200, 200, dateA);
    SeedSnapshotPhoto(201, 201, dateB);
    ASSERT_FALSE(HasFatalFailure());

    const auto filtered = helper.FilterRetainedOldPhotoKvStoreTasks(store_, snapshot);

    ASSERT_EQ(filtered.size(), 1);
    ExpectSnapshotTask(filtered, 200, 20, dateA);
}

namespace {
constexpr int64_t KV_DONOR_DATE_OFFSET_MS = 10;
constexpr int32_t KV_COMMIT_BATCH_COUNT = 2;

struct KvTaskDuplicateResolver
{
    using DuplicateCount = AlbumAssetAbsorb::DuplicateCount;
    std::vector<int32_t> donorIds {DONOR_FILE_ID};
    int32_t originalFileId {11};
    ReverseCloneMatchType matchType {ReverseCloneMatchType::NORMAL_SIGNATURE};

    void CheckAndRemoveDuplicatePhotos(const std::shared_ptr<NativeRdb::RdbStore> &,
        std::vector<FileInfo> &files, int32_t, int32_t, std::vector<ReverseCloneResourcePlan> &plans,
        const std::unordered_set<int32_t> &, DuplicateCount &,
        std::unordered_map<int32_t, int32_t> &donors)
    {
        if (files.empty() || donorIds.empty()) {
            return;
        }
        auto &file = files.front();
        file.deletedSrcdbFileId = donorIds.front();
        for (int32_t donorId : donorIds) {
            donors.emplace(donorId, file.fileIdOld);
        }
        auto plan = MakePlan(file.fileIdOld, donorIds.front(), ReverseCloneResourceDecision::NONE);
        plan.matchType = matchType;
        plan.absorbed.cloudPath.clear();
        plan.absorbed.dateTaken = file.dateTaken;
        plan.donor.cloudPath.clear();
        plan.donor.originalFileId = originalFileId;
        plan.donor.dateTaken = file.dateTaken - KV_DONOR_DATE_OFFSET_MS;
        plans.emplace_back(plan);
    }
};

ReverseClonePhotoBatchContext MakeKvTaskBatch(const FileInfo &file)
{
    ReverseClonePhotoBatchContext batch;
    NativeRdb::ValuesBucket value;
    value.PutInt(MediaColumn::MEDIA_ID, file.fileIdOld);
    value.PutLong(MediaColumn::MEDIA_DATE_TAKEN, file.dateTaken);
    value.PutInt(PhotoColumn::PHOTO_SYNC_STATUS, static_cast<int32_t>(SyncStatusType::TYPE_BACKUP));
    batch.values.emplace_back(value);
    auto plan = MakePlan(file.fileIdOld, 0, ReverseCloneResourceDecision::NONE);
    plan.absorbed.cloudPath.clear();
    plan.donor.cloudPath.clear();
    batch.resourcePlans.emplace(file.fileIdOld, plan);
    return batch;
}

void AddKvTaskCommitTables(const std::shared_ptr<NativeRdb::RdbStore> &store)
{
    ASSERT_NO_FATAL_FAILURE(AddKvSnapshotTables(*store));
    for (const std::string column : {"sync_status INT DEFAULT 0", "date_added_year TEXT",
        "date_added_month TEXT", "date_added_day TEXT"}) {
        ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("ALTER TABLE Photos ADD COLUMN " + column));
    }
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("CREATE TABLE AnalysisPhotoMap ("
        "map_album INTEGER, map_asset INTEGER, PRIMARY KEY(map_album, map_asset))"));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("CREATE TABLE tab_analysis_watermark (file_id INTEGER)"));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("CREATE TRIGGER kv_test_clear_analysis_map "
        "AFTER DELETE ON Photos BEGIN DELETE FROM AnalysisPhotoMap WHERE map_asset = OLD.file_id; END"));
}

void SeedKvRollbackDonor(const std::shared_ptr<NativeRdb::RdbStore> &store, int64_t donorDateTaken)
{
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, "
        "date_taken, thumbnail_ready, thumbnail_visible, sync_status) VALUES (200, 'donor-row', 'donor.jpg', "
        "4096, ?, 7, 1, -1)", {donorDateTaken}));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO AnalysisPhotoMap VALUES (8, 200)"));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO tab_cloned_old_photos VALUES (200, 11)"));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO tab_photos_ext VALUES (200, 7, 9)"));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO tab_analysis_watermark VALUES (200)"));
}

void SeedKvCommittedDonors(const std::shared_ptr<NativeRdb::RdbStore> &store, int64_t firstDonorDateTaken)
{
    for (int32_t index = 0; index < KV_COMMIT_BATCH_COUNT; ++index) {
        ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO Photos (file_id, date_taken) VALUES (?, ?)",
            {200 + index, firstDonorDateTaken + index}));
        ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO tab_cloned_old_photos VALUES (?, ?)",
            {200 + index, 11 + index}));
        ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO AnalysisPhotoMap VALUES (?, ?)",
            {1 + index, 200 + index}));
    }
}

} // namespace

HWTEST_F(ReverseCloneResourcePlanTest, BuildDuplicateKvTasks_SameCloudConflictCreatesNoTask_001, TestSize.Level1)
{
    ReverseCloneResourceInheritHelper helper;
    const auto file = MakeFileInfo();
    auto plan = MakePlan(file.fileIdOld, DONOR_FILE_ID, ReverseCloneResourceDecision::INHERIT);
    constexpr int32_t originalId = 11;
    const int64_t donorDateTaken = file.dateTaken - KV_DONOR_DATE_OFFSET_MS;
    plan.donor.originalFileId = originalId;
    plan.donor.dateTaken = donorDateTaken;
    plan.absorbed.dateTaken = file.dateTaken;

    const auto tasks = helper.BuildDuplicateKvStoreTasks({plan});
    ASSERT_EQ(1U, tasks.size());
    ExpectSameKvTask({originalId, std::to_string(donorDateTaken), file.fileIdOld,
        std::to_string(file.dateTaken), ReverseCloneKvStoreWriteMode::FILL_IF_MISSING}, tasks.front());

    plan.matchType = ReverseCloneMatchType::SAME_CLOUD_CONFLICT;
    EXPECT_TRUE(helper.BuildDuplicateKvStoreTasks({plan}).empty());
}

HWTEST_F(ReverseCloneResourcePlanTest, CommitFinalize_KvTasksExcludeAllDeletedDonors_001, TestSize.Level1)
{
    auto store = CreateReverseClonePlanStore();
    ASSERT_NE(store, nullptr);
    ASSERT_NO_FATAL_FAILURE(AddKvTaskCommitTables(store));
    FileInfo file = MakeFileInfo();
    file.cloudPath.clear();
    const int64_t donorDateTaken = file.dateTaken - KV_DONOR_DATE_OFFSET_MS;
    for (int32_t id : {200, 201, 202}) {
        ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql(
            "INSERT INTO Photos (file_id, date_taken) VALUES (?, ?)", {id, donorDateTaken}));
        ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql(
            "INSERT INTO tab_cloned_old_photos VALUES (?, ?)", {id, id - 189}));
    }
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("INSERT INTO AnalysisPhotoMap VALUES (1, 200), (1, 201), (2, 201)"));
    ReverseCloneResourceInheritHelper helper;
    const auto retained = helper.BuildRetainedOldPhotoKvStoreTasks(store);
    ASSERT_EQ(3U, retained.size());
    auto batch = MakeKvTaskBatch(file);
    std::vector<FileInfo> files {file};
    KvTaskDuplicateResolver resolver;
    resolver.donorIds = {200, 201};
    AlbumAssetAbsorb::DuplicateCount count;
    ASSERT_TRUE(helper.PrepareBatch(files, 202, 200, store, resolver, batch, count));
    ASSERT_EQ(2U, helper.reservedDuplicateDonorFileIds_.size());
    int64_t inserted = -1;
    ASSERT_TRUE(helper.CommitPhotosBatch(batch, store, inserted));
    EXPECT_EQ(1, inserted);
    EXPECT_EQ(0, CountKvTaskRows(store, "Photos", "file_id IN (200, 201)"));
    EXPECT_EQ(1, CountKvTaskRows(store, "Photos", "file_id = 100 AND date_taken = 987654321 AND sync_status = -1"));
    EXPECT_EQ(2, CountKvTaskRows(store, "AnalysisPhotoMap", "map_asset = 100"));
    EXPECT_EQ(0, CountKvTaskRows(store, "AnalysisPhotoMap", "map_asset IN (200, 201)"));
    EXPECT_TRUE(helper.pendingKvStoreTasks_.empty());
    EXPECT_TRUE(helper.reservedDuplicateDonorFileIds_.empty());

    const auto filtered = helper.FilterRetainedOldPhotoKvStoreTasks(store, retained);
    ASSERT_EQ(1U, filtered.size());
    const auto dateKey = std::to_string(donorDateTaken);
    const ReverseCloneKvStoreTask retainedExpected {13, dateKey, 202, dateKey,
        ReverseCloneKvStoreWriteMode::OVERWRITE};
    ExpectSameKvTask(retainedExpected, filtered.front());
    helper.FinalizeBatch(batch, store);
    EXPECT_EQ(1, CountKvTaskRows(store, "Photos", "file_id = 100 AND date_taken = 987654321 AND sync_status = 0"));
    EXPECT_EQ(1, CountKvTaskRows(store, "Photos", "file_id = 202 AND date_taken = " + dateKey));
    helper.AppendKvStoreTasks(filtered);
    ASSERT_EQ(2U, helper.pendingKvStoreTasks_.size());
    const ReverseCloneKvStoreTask duplicateExpected {11, dateKey, 100, std::to_string(file.dateTaken),
        ReverseCloneKvStoreWriteMode::FILL_IF_MISSING};
    ExpectSameKvTask(duplicateExpected, helper.pendingKvStoreTasks_.front());
    ExpectSameKvTask(retainedExpected, helper.pendingKvStoreTasks_.back());
}

HWTEST_F(ReverseCloneResourcePlanTest, CommitBatch_InsertFailureRestoresDonorAndReferences_001, TestSize.Level1)
{
    auto store = CreateReverseClonePlanStore();
    ASSERT_NE(store, nullptr);
    ASSERT_NO_FATAL_FAILURE(AddKvTaskCommitTables(store));
    FileInfo file = MakeFileInfo();
    file.cloudPath.clear();
    const int64_t donorDateTaken = file.dateTaken - KV_DONOR_DATE_OFFSET_MS;
    ASSERT_NO_FATAL_FAILURE(SeedKvRollbackDonor(store, donorDateTaken));
    ReverseCloneResourceInheritHelper helper;
    const auto retained = helper.BuildRetainedOldPhotoKvStoreTasks(store);
    ASSERT_EQ(1U, retained.size());
    auto batch = MakeKvTaskBatch(file);
    std::vector<FileInfo> files {file};
    KvTaskDuplicateResolver resolver;
    AlbumAssetAbsorb::DuplicateCount count;
    ASSERT_TRUE(helper.PrepareBatch(files, 200, 200, store, resolver, batch, count));
    ASSERT_EQ(1U, helper.reservedDuplicateDonorFileIds_.size());
    ASSERT_EQ(0, CountKvTaskRows(store, "Photos", "file_id = 100"));
    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("CREATE TRIGGER reject_kv_test_insert BEFORE INSERT ON Photos "
        "BEGIN SELECT RAISE(ABORT, 'injected insert failure'); END"));
    int64_t inserted = -1;
    EXPECT_FALSE(helper.CommitPhotosBatch(batch, store, inserted));
    EXPECT_EQ(0, inserted);
    EXPECT_EQ(0, CountKvTaskRows(store, "Photos", "file_id = 100"));
    EXPECT_EQ(1, CountKvTaskRows(store, "Photos", "file_id = 200 AND data = 'donor-row' "
        "AND display_name = 'donor.jpg' AND size = 4096 AND thumbnail_ready = 7 "
        "AND thumbnail_visible = 1 AND sync_status = -1 AND date_taken = " + std::to_string(donorDateTaken)));
    EXPECT_EQ(1, CountKvTaskRows(store, "AnalysisPhotoMap", "map_album = 8 AND map_asset = 200"));
    EXPECT_EQ(0, CountKvTaskRows(store, "AnalysisPhotoMap", "map_asset = 100"));
    EXPECT_EQ(1, CountKvTaskRows(store, "tab_cloned_old_photos", "file_id = 200 AND old_file_id = 11"));
    EXPECT_EQ(1, CountKvTaskRows(store, "tab_photos_ext",
        "photo_id = 200 AND thumbnail_size = 7 AND editdata_size = 9"));
    EXPECT_EQ(1, CountKvTaskRows(store, "tab_analysis_watermark", "file_id = 200"));
    EXPECT_TRUE(helper.pendingKvStoreTasks_.empty());
    EXPECT_TRUE(helper.reservedDuplicateDonorFileIds_.empty());
    const auto filtered = helper.FilterRetainedOldPhotoKvStoreTasks(store, retained);
    ASSERT_EQ(1U, filtered.size());
    ExpectSameKvTasks(retained, filtered);

    ASSERT_EQ(NativeRdb::E_OK, store->ExecuteSql("DROP TRIGGER reject_kv_test_insert"));
    auto retry = MakeKvTaskBatch(file);
    ASSERT_TRUE(helper.PrepareBatch(files, 200, 200, store, resolver, retry, count));
    ASSERT_EQ(1U, retry.duplicatePlans.size());
    ASSERT_EQ(1U, helper.reservedDuplicateDonorFileIds_.size());
    ASSERT_TRUE(helper.CommitPhotosBatch(retry, store, inserted));
    EXPECT_EQ(1, inserted);
    EXPECT_EQ(0, CountKvTaskRows(store, "Photos", "file_id = 200"));
    EXPECT_EQ(1, CountKvTaskRows(store, "AnalysisPhotoMap", "map_album = 8 AND map_asset = 100"));
}

HWTEST_F(ReverseCloneResourcePlanTest, FinalizeBatch_CommittedBatchesKeepOnlyDuplicateTasks_001, TestSize.Level1)
{
    auto store = CreateReverseClonePlanStore();
    ASSERT_NE(store, nullptr);
    ASSERT_NO_FATAL_FAILURE(AddKvTaskCommitTables(store));
    const auto base = MakeFileInfo();
    const int64_t firstDonorDateTaken = base.dateTaken - KV_DONOR_DATE_OFFSET_MS;
    ASSERT_NO_FATAL_FAILURE(SeedKvCommittedDonors(store, firstDonorDateTaken));
    ReverseCloneResourceInheritHelper helper;
    const auto retained = helper.BuildRetainedOldPhotoKvStoreTasks(store);
    ASSERT_EQ(static_cast<size_t>(KV_COMMIT_BATCH_COUNT), retained.size());
    std::vector<ReverseCloneKvStoreTask> expectedTasks;
    for (int32_t index = 0; index < KV_COMMIT_BATCH_COUNT; ++index) {
        FileInfo file = base;
        file.fileIdOld = 100 + index;
        file.dateTaken += index;
        file.cloudPath.clear();
        std::vector<FileInfo> files {file};
        auto batch = MakeKvTaskBatch(file);
        KvTaskDuplicateResolver resolver;
        resolver.donorIds = {200 + index};
        resolver.originalFileId = 11 + index;
        AlbumAssetAbsorb::DuplicateCount count;
        ASSERT_TRUE(helper.PrepareBatch(files, 201, 200, store, resolver, batch, count));
        ASSERT_EQ(1U, batch.kvStoreTasks.size());
        int64_t inserted = -1;
        ASSERT_TRUE(helper.CommitPhotosBatch(batch, store, inserted));
        ASSERT_EQ(1, inserted);
        EXPECT_EQ(1, CountKvTaskRows(store, "Photos", "file_id = " + std::to_string(file.fileIdOld) +
            " AND sync_status = -1"));
        helper.FinalizeBatch(batch, store);
        EXPECT_EQ(1, CountKvTaskRows(store, "Photos", "file_id = " + std::to_string(file.fileIdOld) +
            " AND sync_status = 0 AND date_taken = " + std::to_string(file.dateTaken)));
        EXPECT_EQ(1, CountKvTaskRows(store, "AnalysisPhotoMap", "map_album = " + std::to_string(1 + index) +
            " AND map_asset = " + std::to_string(file.fileIdOld)));
        const ReverseCloneKvStoreTask expected {11 + index, std::to_string(firstDonorDateTaken + index),
            file.fileIdOld, std::to_string(file.dateTaken), ReverseCloneKvStoreWriteMode::FILL_IF_MISSING};
        expectedTasks.emplace_back(expected);
        ASSERT_EQ(expectedTasks.size(), helper.pendingKvStoreTasks_.size());
        ExpectSameKvTasks(expectedTasks, helper.pendingKvStoreTasks_);
        EXPECT_TRUE(helper.reservedDuplicateDonorFileIds_.empty());
    }
    EXPECT_EQ(0, CountKvTaskRows(store, "Photos", "file_id IN (200, 201)"));
    EXPECT_EQ(0, CountKvTaskRows(store, "AnalysisPhotoMap", "map_asset IN (200, 201)"));
    helper.AppendKvStoreTasks(helper.FilterRetainedOldPhotoKvStoreTasks(store, retained));
    ExpectSameKvTasks(expectedTasks, helper.pendingKvStoreTasks_);
}

namespace {
constexpr int32_t KV_SOURCE_ID = 17;
constexpr int32_t KV_DONOR_SOURCE_ID = 18;
constexpr int32_t KV_RETAINED_ID = 1017;
constexpr int32_t KV_REMOVED_ID = 1018;
constexpr int32_t KV_ABSORBED_ID = 19;
constexpr int64_t KV_DATE_TAKEN = 1795665000000;
const std::string KV_TEST_PATH = "/data/test/backup/reverse_clone_kv_executor";
const std::string KV_OLD_MONTH_STORE = "reverse_clone_executor_old_month";
const std::string KV_OLD_YEAR_STORE = "reverse_clone_executor_old_year";
const std::string KV_NEW_MONTH_STORE = "reverse_clone_executor_new_month";
const std::string KV_NEW_YEAR_STORE = "reverse_clone_executor_new_year";
const std::vector<uint8_t> KV_OLD_MONTH_VALUE = {1, 2, 3};
const std::vector<uint8_t> KV_OLD_YEAR_VALUE = {4, 5, 6};
const std::vector<uint8_t> KV_TARGET_VALUE = {7, 8, 9};
const std::vector<uint8_t> KV_DONOR_VALUE = {10, 11, 12};

ReverseCloneKvStoreTask MakeExecutorKvTask(int32_t targetId,
    ReverseCloneKvStoreWriteMode mode = ReverseCloneKvStoreWriteMode::OVERWRITE)
{
    const auto dateKey = std::to_string(KV_DATE_TAKEN);
    return {KV_SOURCE_ID, dateKey, targetId, dateKey, mode};
}

std::string MakeExecutorTestKey(int32_t fileId)
{
    std::string key;
    EXPECT_TRUE(MediaFileUtils::GenerateKvStoreKey(std::to_string(fileId), std::to_string(KV_DATE_TAKEN), key));
    return key;
}

void ExpectExecutorKvValue(const std::shared_ptr<MediaLibraryKvStore> &store, int32_t fileId,
    const std::vector<uint8_t> &expected)
{
    std::vector<uint8_t> actual;
    ASSERT_EQ(E_OK, store->Query(MakeExecutorTestKey(fileId), actual));
    EXPECT_EQ(expected, actual);
}

void ExpectExecutorKvMissing(const std::shared_ptr<MediaLibraryKvStore> &store, int32_t fileId)
{
    ASSERT_NE(store, nullptr);
    int32_t count = -1;
    ASSERT_EQ(E_OK, store->GetCount(MakeExecutorTestKey(fileId), count));
    EXPECT_EQ(0, count);
}

} // namespace

class ReverseCloneKvFallbackExecutorTest : public testing::Test {
protected:
    void SetUp() override
    {
        std::string runId = MediaFileUtils::GenerateUUID();
        ASSERT_FALSE(runId.empty());
        for (auto pos = runId.find('-'); pos != std::string::npos; pos = runId.find('-')) {
            runId.erase(pos, 1);
        }
        storePath_ = KV_TEST_PATH + "/" + runId;
        ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(storePath_));
        auto &manager = MediaLibraryKvStoreManager::GetInstance();
        auto openStore = [this, &manager, &runId](const std::string &prefix) {
            storeIds_.emplace_back(prefix + "_" + runId);
            return manager.GetSingleKvStore(KvStoreRoleType::OWNER, storeIds_.back(), storePath_);
        };
        executor_.oldMonthKvStorePtr_ = openStore(KV_OLD_MONTH_STORE);
        executor_.oldYearKvStorePtr_ = openStore(KV_OLD_YEAR_STORE);
        executor_.newMonthKvStorePtr_ = openStore(KV_NEW_MONTH_STORE);
        executor_.newYearKvStorePtr_ = openStore(KV_NEW_YEAR_STORE);
        ASSERT_TRUE(executor_.IsReady());
    }

    void TearDown() override
    {
        executor_.Close();
        EXPECT_EQ(E_OK, ClearTestStores());
        if (!photosPath_.empty()) {
            EXPECT_EQ(NativeRdb::E_OK, NativeRdb::RdbHelper::DeleteRdbStore(photosPath_));
        }
        if (!storePath_.empty() && MediaPureFileUtils::IsFileExists(storePath_)) {
            EXPECT_TRUE(MediaFileUtils::DeleteDir(storePath_));
        }
    }

    std::shared_ptr<NativeRdb::RdbStore> CreateFilterPhotos()
    {
        photosPath_ = storePath_ + "/filter.db";
        return CreateReverseClonePlanStore(photosPath_);
    }

    int32_t ClearTestStores()
    {
        const DistributedKv::AppId appId = {CONST_BUNDLE_NAME};
        DistributedKv::DistributedKvDataManager manager;
        int32_t result = E_OK;
        for (const auto &storeId : storeIds_) {
            if (storeId.empty() || storePath_.empty()) {
                return E_FAIL;
            }
            const auto status = manager.DeleteKvStore(appId, {storeId}, storePath_);
            if (status != DistributedKv::Status::SUCCESS && status != DistributedKv::Status::NOT_FOUND) {
                result = static_cast<int32_t>(status);
            }
        }
        return result;
    }

    std::string storePath_;
    std::string photosPath_;
    std::vector<std::string> storeIds_;
    ReverseCloneKvStoreExecutor executor_;
};

HWTEST_F(ReverseCloneKvFallbackExecutorTest, FilteredTasksAndDuplicateFill_WriteOnlyFinalKeys_001, TestSize.Level2)
{
    auto photos = CreateFilterPhotos();
    ASSERT_NE(photos, nullptr);
    const std::string insertPhoto = "INSERT INTO Photos (file_id, date_taken) VALUES (?, ?)";
    ASSERT_EQ(NativeRdb::E_OK, photos->ExecuteSql(insertPhoto, {KV_RETAINED_ID, KV_DATE_TAKEN}));
    ASSERT_EQ(NativeRdb::E_OK, photos->ExecuteSql(insertPhoto, {KV_ABSORBED_ID, KV_DATE_TAKEN}));
    ASSERT_EQ(E_OK, executor_.oldMonthKvStorePtr_->Insert(MakeExecutorTestKey(KV_SOURCE_ID), KV_OLD_MONTH_VALUE));
    ASSERT_EQ(E_OK, executor_.oldYearKvStorePtr_->Insert(MakeExecutorTestKey(KV_SOURCE_ID), KV_OLD_YEAR_VALUE));
    ASSERT_EQ(E_OK, executor_.newMonthKvStorePtr_->Insert(MakeExecutorTestKey(KV_ABSORBED_ID), KV_TARGET_VALUE));

    const auto donorKey = MakeExecutorTestKey(KV_DONOR_SOURCE_ID);
    ASSERT_EQ(E_OK, executor_.oldMonthKvStorePtr_->Insert(donorKey, KV_DONOR_VALUE));
    ASSERT_EQ(E_OK, executor_.oldYearKvStorePtr_->Insert(donorKey, KV_DONOR_VALUE));
    auto removedTask = MakeExecutorKvTask(KV_REMOVED_ID);
    removedTask.oldFileId = KV_DONOR_SOURCE_ID;
    auto duplicateTask = MakeExecutorKvTask(KV_ABSORBED_ID, ReverseCloneKvStoreWriteMode::FILL_IF_MISSING);
    duplicateTask.oldFileId = KV_DONOR_SOURCE_ID;
    ReverseCloneResourceInheritHelper helper;
    const auto retainedTasks = helper.FilterRetainedOldPhotoKvStoreTasks(photos,
        {removedTask, MakeExecutorKvTask(KV_RETAINED_ID)});
    std::vector<ReverseCloneKvStoreTask> tasks = {duplicateTask};
    tasks.insert(tasks.end(), retainedTasks.begin(), retainedTasks.end());
    ASSERT_EQ(E_OK, executor_.Execute(tasks));

    ExpectExecutorKvValue(executor_.newMonthKvStorePtr_, KV_ABSORBED_ID, KV_TARGET_VALUE);
    ExpectExecutorKvValue(executor_.newYearKvStorePtr_, KV_ABSORBED_ID, KV_DONOR_VALUE);
    ExpectExecutorKvValue(executor_.newMonthKvStorePtr_, KV_RETAINED_ID, KV_OLD_MONTH_VALUE);
    ExpectExecutorKvValue(executor_.newYearKvStorePtr_, KV_RETAINED_ID, KV_OLD_YEAR_VALUE);
    ExpectExecutorKvMissing(executor_.newMonthKvStorePtr_, KV_REMOVED_ID);
    ExpectExecutorKvMissing(executor_.newYearKvStorePtr_, KV_REMOVED_ID);
    ExpectExecutorKvValue(executor_.oldMonthKvStorePtr_, KV_SOURCE_ID, KV_OLD_MONTH_VALUE);
    ExpectExecutorKvValue(executor_.oldYearKvStorePtr_, KV_SOURCE_ID, KV_OLD_YEAR_VALUE);
}

HWTEST_F(ReverseCloneKvFallbackExecutorTest, MissingSourceMonth_DoesNotPreventYearOverwrite_001, TestSize.Level2)
{
    const auto targetKey = MakeExecutorTestKey(KV_RETAINED_ID);
    ExpectExecutorKvMissing(executor_.oldMonthKvStorePtr_, KV_SOURCE_ID);
    ASSERT_EQ(E_OK, executor_.newMonthKvStorePtr_->Insert(targetKey, KV_TARGET_VALUE));
    ASSERT_EQ(E_OK, executor_.newYearKvStorePtr_->Insert(targetKey, KV_TARGET_VALUE));
    ASSERT_EQ(E_OK, executor_.oldYearKvStorePtr_->Insert(MakeExecutorTestKey(KV_SOURCE_ID), KV_OLD_YEAR_VALUE));

    ASSERT_EQ(E_OK, executor_.Execute({MakeExecutorKvTask(KV_RETAINED_ID)}));

    ExpectExecutorKvValue(executor_.newMonthKvStorePtr_, KV_RETAINED_ID, KV_TARGET_VALUE);
    ExpectExecutorKvValue(executor_.newYearKvStorePtr_, KV_RETAINED_ID, KV_OLD_YEAR_VALUE);
}

HWTEST_F(ReverseCloneKvFallbackExecutorTest, InvalidAndOversizedTasks_EachFailWithoutBlockingValidWork_001,
    TestSize.Level2)
{
    ASSERT_EQ(E_OK, executor_.oldMonthKvStorePtr_->Insert(MakeExecutorTestKey(KV_SOURCE_ID), KV_OLD_MONTH_VALUE));
    ASSERT_EQ(E_OK, executor_.oldYearKvStorePtr_->Insert(MakeExecutorTestKey(KV_SOURCE_ID), KV_OLD_YEAR_VALUE));
    const auto validTask = MakeExecutorKvTask(KV_RETAINED_ID);
    auto invalidTask = MakeExecutorKvTask(KV_REMOVED_ID);
    invalidTask.oldDateKey.clear();
    ASSERT_FALSE(invalidTask.IsValid());

    EXPECT_EQ(E_FAIL, executor_.Execute({invalidTask, validTask}));

    ExpectExecutorKvMissing(executor_.newMonthKvStorePtr_, KV_REMOVED_ID);
    ExpectExecutorKvMissing(executor_.newYearKvStorePtr_, KV_REMOVED_ID);
    ExpectExecutorKvValue(executor_.newMonthKvStorePtr_, KV_RETAINED_ID, KV_OLD_MONTH_VALUE);
    ExpectExecutorKvValue(executor_.newYearKvStorePtr_, KV_RETAINED_ID, KV_OLD_YEAR_VALUE);
    const auto targetKey = MakeExecutorTestKey(KV_RETAINED_ID);
    ASSERT_EQ(E_OK, executor_.newMonthKvStorePtr_->Delete(targetKey));
    ASSERT_EQ(E_OK, executor_.newYearKvStorePtr_->Delete(targetKey));
    ExpectExecutorKvMissing(executor_.newMonthKvStorePtr_, KV_RETAINED_ID);
    ExpectExecutorKvMissing(executor_.newYearKvStorePtr_, KV_RETAINED_ID);
    auto oversizedKeyTask = MakeExecutorKvTask(KV_REMOVED_ID);
    oversizedKeyTask.newDateKey += "0";
    ASSERT_EQ(14U, oversizedKeyTask.newDateKey.size());
    ASSERT_TRUE(oversizedKeyTask.IsValid());

    EXPECT_EQ(E_FAIL, executor_.Execute({oversizedKeyTask, validTask}));

    ExpectExecutorKvMissing(executor_.newMonthKvStorePtr_, KV_REMOVED_ID);
    ExpectExecutorKvMissing(executor_.newYearKvStorePtr_, KV_REMOVED_ID);
    ExpectExecutorKvValue(executor_.newMonthKvStorePtr_, KV_RETAINED_ID, KV_OLD_MONTH_VALUE);
    ExpectExecutorKvValue(executor_.newYearKvStorePtr_, KV_RETAINED_ID, KV_OLD_YEAR_VALUE);
}

HWTEST_F(ReverseCloneKvFallbackExecutorTest, ClosedMonthTarget_ReportsFailureAndLeavesYearUntouched_001,
    TestSize.Level2)
{
    ASSERT_EQ(E_OK, executor_.oldMonthKvStorePtr_->Insert(MakeExecutorTestKey(KV_SOURCE_ID), KV_OLD_MONTH_VALUE));
    ASSERT_EQ(E_OK, executor_.oldYearKvStorePtr_->Insert(MakeExecutorTestKey(KV_SOURCE_ID), KV_OLD_YEAR_VALUE));
    ASSERT_EQ(E_OK, executor_.newYearKvStorePtr_->Insert(MakeExecutorTestKey(KV_RETAINED_ID), KV_TARGET_VALUE));
    ASSERT_TRUE(executor_.newMonthKvStorePtr_->Close());

    EXPECT_EQ(E_FAIL, executor_.Execute({MakeExecutorKvTask(KV_RETAINED_ID)}));

    ExpectExecutorKvValue(executor_.newYearKvStorePtr_, KV_RETAINED_ID, KV_TARGET_VALUE);
}

class ReverseCloneKvExecutorStateTest : public testing::Test {};

HWTEST_F(ReverseCloneKvExecutorStateTest, EmptyWorkSucceedsButUnopenedStoresRejectTasks_001, TestSize.Level1)
{
    ReverseCloneKvStoreExecutor executor;
    EXPECT_EQ(E_OK, executor.Execute({}));
    EXPECT_EQ(E_FAIL, executor.Execute({MakeExecutorKvTask(KV_RETAINED_ID)}));
}

HWTEST_F(ReverseCloneResourcePlanTest, Build_NoCandidate_ReturnsNoAction_001, TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;
    ReverseCloneCandidate candidate;

    ReverseCloneResourcePlan plan = builder.Build(MakeFileInfo(), candidate, ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::NONE);
    EXPECT_EQ(plan.matchType, ReverseCloneMatchType::NONE);
    EXPECT_EQ(plan.absorbed.fileId, ABSORBED_FILE_ID);
    EXPECT_EQ(plan.absorbed.cloudPath, CLOUD_PATH);
    EXPECT_FALSE(plan.HasResourceAction());
}

HWTEST_F(ReverseCloneResourcePlanTest, Build_SameCloudConflict_SkipsNormalResourceInherit_001, TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;
    ReverseCloneCandidate candidate = MakeCandidate(ReverseCloneMatchType::SAME_CLOUD_CONFLICT, MakeDonor());

    ReverseCloneResourcePlan plan = builder.Build(MakeFileInfo(), candidate, ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::SKIP_CLOUD_VERSION_CONFLICT);
    EXPECT_EQ(plan.matchType, ReverseCloneMatchType::SAME_CLOUD_CONFLICT);
    EXPECT_EQ(plan.donor.fileId, DONOR_FILE_ID);
    EXPECT_FALSE(plan.HasResourceAction());
}

HWTEST_F(ReverseCloneResourcePlanTest, Build_EmptyDonorPath_SkipsNoDonorResource_001, TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;
    ReverseCloneCandidate candidate = MakeCandidate(ReverseCloneMatchType::NORMAL_SIGNATURE, MakeDonor(""));

    ReverseCloneResourcePlan plan = builder.Build(MakeFileInfo(), candidate, ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::SKIP_NO_DONOR_RESOURCE);
    EXPECT_EQ(plan.matchType, ReverseCloneMatchType::NORMAL_SIGNATURE);
    EXPECT_EQ(plan.donor.fileId, DONOR_FILE_ID);
    EXPECT_FALSE(plan.HasResourceAction());
}

HWTEST_F(ReverseCloneResourcePlanTest, Build_NormalSignatureWithPath_InheritsBasicResources_001, TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;
    ReverseCloneCandidate candidate = MakeCandidate(ReverseCloneMatchType::NORMAL_SIGNATURE, MakeDonor());

    ReverseCloneResourcePlan plan = builder.Build(MakeFileInfo(), candidate, ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::INHERIT);
    EXPECT_EQ(plan.matchType, ReverseCloneMatchType::NORMAL_SIGNATURE);
    EXPECT_TRUE(plan.inheritOrigin);
    EXPECT_TRUE(plan.inheritLcdThumbnail);
    EXPECT_TRUE(plan.inheritThumbnail);
    EXPECT_FALSE(plan.cloudRestoreSatisfied);
}

HWTEST_F(ReverseCloneResourcePlanTest, Build_SameCloudVersionNormalResource_InheritsAllResourceTypes_001,
    TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;
    ReverseCloneCandidate candidate = MakeCandidate(ReverseCloneMatchType::SAME_CLOUD_VERSION, MakeDonor());

    ReverseCloneResourcePlan plan = builder.Build(MakeFileInfo(), candidate, ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::INHERIT);
    EXPECT_EQ(plan.matchType, ReverseCloneMatchType::SAME_CLOUD_VERSION);
    EXPECT_EQ(plan.donor.fileId, DONOR_FILE_ID);
    EXPECT_FALSE(plan.donor.HasLakeStoragePath());
    EXPECT_TRUE(plan.inheritOrigin);
    EXPECT_TRUE(plan.inheritLcdThumbnail);
    EXPECT_TRUE(plan.inheritThumbnail);
}

HWTEST_F(ReverseCloneResourcePlanTest, Build_MediaAbsorbedWithLakeDonor_InheritsLakeResource_001, TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;
    FileInfo absorbed = MakeFileInfo();
    ReverseCloneCandidate candidate = MakeCandidate(ReverseCloneMatchType::SAME_CLOUD_VERSION, MakeLakeDonor());

    ReverseCloneResourcePlan plan = builder.Build(absorbed, candidate, ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::INHERIT);
    EXPECT_FALSE(plan.absorbed.IsLakeAsset());
    EXPECT_TRUE(plan.donor.IsLakeAsset());
    EXPECT_TRUE(plan.inheritOrigin);
}

HWTEST_F(ReverseCloneResourcePlanTest, Build_LakeAbsorbed_KeepsLakeTargetShape_001, TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;
    FileInfo absorbed = MakeFileInfo();
    absorbed.fileSourceType = FileSourceType::MEDIA_HO_LAKE;
    absorbed.storagePath = LAKE_STORAGE_PATH;
    absorbed.inode = "67890";
    ReverseCloneCandidate candidate = MakeCandidate(ReverseCloneMatchType::SAME_CLOUD_VERSION, MakeDonor());

    ReverseCloneResourcePlan plan = builder.Build(absorbed, candidate, ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::INHERIT);
    EXPECT_TRUE(plan.absorbed.IsLakeAsset());
    EXPECT_EQ(plan.absorbed.storagePath, LAKE_STORAGE_PATH);
    EXPECT_EQ(plan.absorbed.inode, "67890");
}

HWTEST_F(ReverseCloneResourcePlanTest, BuildFromSource_PreservesSourceAddress_001, TestSize.Level1)
{
    ReverseCloneResourcePlanBuilder builder;

    ReverseCloneResourcePlan plan = builder.BuildFromSource(MakeFileInfo(), SOURCE_ROOT, SOURCE_ORIGIN_PATH,
        ABSORBED_FILE_ID);

    EXPECT_EQ(plan.decision, ReverseCloneResourceDecision::INHERIT);
    EXPECT_EQ(plan.matchType, ReverseCloneMatchType::SOURCE_ASSET);
    EXPECT_EQ(plan.absorbed.fileId, ABSORBED_FILE_ID);
    EXPECT_EQ(plan.donor.fileId, ABSORBED_FILE_ID);
    EXPECT_EQ(plan.donor.localRoot, SOURCE_ROOT);
    EXPECT_EQ(plan.donor.originPath, SOURCE_ORIGIN_PATH);
    EXPECT_EQ(plan.donor.relativePath, RELATIVE_PATH);
}

HWTEST_F(ReverseCloneResourcePlanTest, MergeDuplicatePlans_AttachesSourceFallbackAndOrsFlags_001, TestSize.Level1)
{
    ReverseCloneResourceInheritService service;
    ReverseCloneResourcePlan sourcePlan = MakePlan(ABSORBED_FILE_ID, ABSORBED_FILE_ID,
        ReverseCloneResourceDecision::INHERIT);
    sourcePlan.matchType = ReverseCloneMatchType::SOURCE_ASSET;
    sourcePlan.inheritOrigin = true;
    sourcePlan.inheritLcdThumbnail = false;
    sourcePlan.inheritThumbnail = true;

    ReverseCloneResourcePlan duplicatePlan = MakePlan(ABSORBED_FILE_ID, DONOR_FILE_ID,
        ReverseCloneResourceDecision::INHERIT);
    duplicatePlan.inheritOrigin = false;
    duplicatePlan.inheritLcdThumbnail = true;
    duplicatePlan.inheritThumbnail = false;

    std::unordered_map<int32_t, ReverseCloneResourcePlan> resourcePlans = {{ABSORBED_FILE_ID, sourcePlan}};
    service.MergeDuplicatePlansWithSourceFallback({duplicatePlan}, resourcePlans);

    const ReverseCloneResourcePlan &mergedPlan = resourcePlans[ABSORBED_FILE_ID];
    EXPECT_EQ(mergedPlan.donor.fileId, DONOR_FILE_ID);
    EXPECT_TRUE(mergedPlan.hasFallbackSource);
    EXPECT_EQ(mergedPlan.fallbackSource.fileId, ABSORBED_FILE_ID);
    EXPECT_TRUE(mergedPlan.inheritOrigin);
    EXPECT_TRUE(mergedPlan.inheritLcdThumbnail);
    EXPECT_TRUE(mergedPlan.inheritThumbnail);
}

HWTEST_F(ReverseCloneResourcePlanTest, MergeDuplicatePlans_NonInheritDuplicateKeepsSourcePlan_001, TestSize.Level1)
{
    ReverseCloneResourceInheritService service;
    ReverseCloneResourcePlan sourcePlan = MakePlan(ABSORBED_FILE_ID, ABSORBED_FILE_ID,
        ReverseCloneResourceDecision::INHERIT);
    sourcePlan.matchType = ReverseCloneMatchType::SOURCE_ASSET;

    ReverseCloneResourcePlan conflictPlan = MakePlan(ABSORBED_FILE_ID, DONOR_FILE_ID,
        ReverseCloneResourceDecision::SKIP_CLOUD_VERSION_CONFLICT);
    std::unordered_map<int32_t, ReverseCloneResourcePlan> resourcePlans = {{ABSORBED_FILE_ID, sourcePlan}};
    service.MergeDuplicatePlansWithSourceFallback({conflictPlan}, resourcePlans);

    const ReverseCloneResourcePlan &mergedPlan = resourcePlans[ABSORBED_FILE_ID];
    EXPECT_EQ(mergedPlan.donor.fileId, ABSORBED_FILE_ID);
    EXPECT_EQ(mergedPlan.matchType, ReverseCloneMatchType::SOURCE_ASSET);
    EXPECT_FALSE(mergedPlan.hasFallbackSource);
}

HWTEST_F(ReverseCloneResourcePlanTest, PrepareBatch_SelfDuplicateDonorKeptForReplace_001, TestSize.Level1)
{
    ReverseCloneResourceInheritHelper helper;
    ReverseClonePhotoBatchContext batch;
    FileInfo fileInfo = MakeFileInfo();
    std::vector<FileInfo> fileInfos = {fileInfo};
    batch.values.emplace_back();
    batch.resourcePlans[fileInfo.fileIdOld] = MakePlan(fileInfo.fileIdOld, fileInfo.fileIdOld,
        ReverseCloneResourceDecision::INHERIT);

    SelfDuplicateAlbumAssetAbsorb albumAssetAbsorb;
    std::shared_ptr<NativeRdb::RdbStore> destRdb;
    AlbumAssetAbsorb::DuplicateCount duplicateCount;
    ASSERT_TRUE(helper.PrepareBatch(fileInfos, DONOR_FILE_ID, DONOR_FILE_ID, destRdb, albumAssetAbsorb,
        batch, duplicateCount));

    ASSERT_EQ(batch.validFileInfos.size(), 1);
    EXPECT_EQ(batch.validFileInfos.front().deletedSrcdbFileId, fileInfo.fileIdOld);
    ASSERT_EQ(batch.duplicatePlans.size(), 1);
    EXPECT_EQ(batch.duplicatePlans.front().donor.fileId, fileInfo.fileIdOld);
    EXPECT_EQ(batch.resourcePlans[fileInfo.fileIdOld].donor.fileId, fileInfo.fileIdOld);

    ASSERT_EQ(batch.duplicateDonorMap.size(), 1);
    auto donorIt = batch.duplicateDonorMap.find(fileInfo.fileIdOld);
    ASSERT_NE(donorIt, batch.duplicateDonorMap.end());
    EXPECT_EQ(donorIt->second, fileInfo.fileIdOld);
}

HWTEST_F(ReverseCloneResourcePlanTest, IsSameVersion_ImageRequiresOrientation_001, TestSize.Level1)
{
    std::unordered_set<int32_t> pureCloudFileIds;
    ReverseCloneCandidateResolver resolver(pureCloudFileIds);
    ReverseCloneAssetFingerprint absorbed;
    absorbed.displayName = "IMG_001.jpg";
    absorbed.fileSize = 4096;
    absorbed.orientation = 90;
    absorbed.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    ReverseCloneAssetFingerprint donor = absorbed;

    EXPECT_TRUE(resolver.IsSameVersion(absorbed, donor));
    donor.orientation = 180;
    EXPECT_FALSE(resolver.IsSameVersion(absorbed, donor));
    donor = absorbed;
    donor.fileSize = 8192;
    EXPECT_FALSE(resolver.IsSameVersion(absorbed, donor));
}

HWTEST_F(ReverseCloneResourcePlanTest, ResolveByFileId_LakeDonorKeepsStoragePath_001, TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    ASSERT_EQ(rdb->ExecuteSql("INSERT INTO Photos (file_id, data, cloud_id, display_name, size, orientation, "
        "media_type, date_taken, date_modified, file_source_type, storage_path, inode) VALUES (200, "
        "'/storage/cloud/files/Photo/0/IMG_001.jpg', 'cloud-id-001', 'IMG_001.jpg', 4096, 90, 1, "
        "987654321, 123456789, 3, '" + LAKE_STORAGE_PATH + "', '12345');"), NativeRdb::E_OK);

    std::unordered_set<int32_t> pureCloudFileIds;
    ReverseCloneCandidateResolver resolver(pureCloudFileIds);
    ReverseCloneCandidate candidate = resolver.ResolveByFileId(MakeFileInfo(), rdb, DONOR_FILE_ID);

    EXPECT_EQ(candidate.matchType, ReverseCloneMatchType::SAME_CLOUD_VERSION);
    EXPECT_TRUE(candidate.donor.IsLakeAsset());
    EXPECT_EQ(candidate.donor.storagePath, LAKE_STORAGE_PATH);
    EXPECT_EQ(candidate.donor.inode, "12345");
}

HWTEST_F(ReverseCloneResourcePlanTest, IsSameVersion_VideoIgnoresOrientation_001, TestSize.Level1)
{
    std::unordered_set<int32_t> pureCloudFileIds;
    ReverseCloneCandidateResolver resolver(pureCloudFileIds);
    ReverseCloneAssetFingerprint absorbed;
    absorbed.displayName = "VID_001.mp4";
    absorbed.fileSize = 4096;
    absorbed.orientation = 90;
    absorbed.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO);
    ReverseCloneAssetFingerprint donor = absorbed;
    donor.orientation = 270;

    EXPECT_TRUE(resolver.IsSameVersion(absorbed, donor));
    donor.displayName = "VID_002.mp4";
    EXPECT_FALSE(resolver.IsSameVersion(absorbed, donor));
}

HWTEST_F(ReverseCloneResourcePlanTest, Execute_TargetOriginAlreadyExistsSameSource_KeepsTarget_001,
    TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    InsertExecutorTargetRow(rdb);
    WriteTestFile(TARGET_ORIGIN_PATH, "target-origin");

    ReverseCloneResourcePlan plan = MakeExecutorPlan();
    plan.inheritOrigin = true;
    plan.donor.originPath = TARGET_ORIGIN_PATH;
    ReverseCloneResourceExecutor executor;

    EXPECT_EQ(executor.Execute(plan, rdb), E_OK);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(TARGET_ORIGIN_PATH));
    EXPECT_EQ(ReadTestFile(TARGET_ORIGIN_PATH), "target-origin");
}

HWTEST_F(ReverseCloneResourcePlanTest, Execute_ResidualLakeStoragePathMissing_FallbacksToCloudOrigin_001,
    TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    InsertExecutorTargetRow(rdb);
    WriteTestFile(SOURCE_ORIGIN_PATH, "source-origin");
    ASSERT_FALSE(MediaPureFileUtils::IsFileExists(LAKE_STORAGE_PATH));

    ReverseCloneResourcePlan plan = MakeExecutorPlan();
    plan.inheritOrigin = true;
    plan.donor.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    plan.donor.storagePath = LAKE_STORAGE_PATH;
    ReverseCloneResourceExecutor executor;

    EXPECT_EQ(executor.Execute(plan, rdb), E_OK);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(TARGET_ORIGIN_PATH));
    EXPECT_EQ(ReadTestFile(TARGET_ORIGIN_PATH), "source-origin");
}

HWTEST_F(ReverseCloneResourcePlanTest, Execute_AbsorbedStoragePathExists_MovesOriginToLakeTarget_001,
    TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    InsertExecutorTargetRow(rdb, ABSORBED_FILE_ID, static_cast<int32_t>(PhotoPositionType::CLOUD),
        LAKE_STORAGE_PATH);
    WriteTestFile(SOURCE_ORIGIN_PATH, "source-origin");
    ASSERT_FALSE(MediaPureFileUtils::IsFileExists(LAKE_STORAGE_PATH));

    ReverseCloneResourcePlan plan = MakeExecutorPlan();
    plan.inheritOrigin = true;
    plan.absorbed.position = static_cast<int32_t>(PhotoPositionType::CLOUD);
    plan.absorbed.storagePath = LAKE_STORAGE_PATH;
    plan.absorbed.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA);
    ReverseCloneResourceExecutor executor;

    EXPECT_EQ(executor.Execute(plan, rdb), E_OK);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(LAKE_STORAGE_PATH));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(TARGET_ORIGIN_PATH));
    EXPECT_EQ(ReadTestFile(LAKE_STORAGE_PATH), "source-origin");
    EXPECT_EQ(QueryPhotoPosition(rdb, ABSORBED_FILE_ID), static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    EXPECT_EQ(QueryPhotoFileSourceType(rdb, ABSORBED_FILE_ID),
        static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
    EXPECT_EQ(QueryPhotoStoragePath(rdb, ABSORBED_FILE_ID), LAKE_STORAGE_PATH);
}

HWTEST_F(ReverseCloneResourcePlanTest, Execute_ThumbnailTargetExists_CleansSourceAndKeepsTarget_001,
    TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    InsertExecutorTargetRow(rdb);
    WriteTestFile(TARGET_THUMB_DIR + "/" + THUMB_NAME, "target-thumb");
    WriteTestFile(SOURCE_THUMB_DIR + "/" + THUMB_NAME, "source-thumb");

    ReverseCloneResourcePlan plan = MakeExecutorPlan();
    plan.inheritThumbnail = true;
    ReverseCloneResourceExecutor executor;

    EXPECT_EQ(executor.Execute(plan, rdb), E_OK);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(TARGET_THUMB_DIR + "/" + THUMB_NAME));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(SOURCE_THUMB_DIR + "/" + THUMB_NAME));
    EXPECT_EQ(ReadTestFile(TARGET_THUMB_DIR + "/" + THUMB_NAME), "target-thumb");
}

HWTEST_F(ReverseCloneResourcePlanTest, Execute_CloudSatisfiedLocalAsset_KeepsLocalPosition_001, TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    InsertExecutorTargetRow(rdb, ABSORBED_FILE_ID, static_cast<int32_t>(PhotoPositionType::LOCAL));
    WriteTestFile(SOURCE_ORIGIN_PATH, "source-origin");

    ReverseCloneResourcePlan plan = MakeExecutorPlan();
    plan.cloudRestoreSatisfied = true;
    plan.inheritOrigin = true;
    plan.absorbed.position = static_cast<int32_t>(PhotoPositionType::LOCAL);
    ReverseCloneResourceExecutor executor;

    EXPECT_EQ(executor.Execute(plan, rdb), E_OK);
    EXPECT_EQ(QueryPhotoPosition(rdb, ABSORBED_FILE_ID), static_cast<int32_t>(PhotoPositionType::LOCAL));
}

HWTEST_F(ReverseCloneResourcePlanTest, Execute_CloudSatisfiedCloudAssetWithOrigin_BecomesLocalAndCloudPosition_001,
    TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    InsertExecutorTargetRow(rdb, ABSORBED_FILE_ID, static_cast<int32_t>(PhotoPositionType::CLOUD));
    WriteTestFile(SOURCE_ORIGIN_PATH, "source-origin");

    ReverseCloneResourcePlan plan = MakeExecutorPlan();
    plan.cloudRestoreSatisfied = true;
    plan.inheritOrigin = true;
    plan.absorbed.position = static_cast<int32_t>(PhotoPositionType::CLOUD);
    ReverseCloneResourceExecutor executor;

    EXPECT_EQ(executor.Execute(plan, rdb), E_OK);
    EXPECT_EQ(QueryPhotoPosition(rdb, ABSORBED_FILE_ID), static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
}

HWTEST_F(ReverseCloneResourcePlanTest, Execute_CloudSatisfiedLocalAndCloudAsset_KeepsLocalAndCloudPosition_001,
    TestSize.Level1)
{
    auto rdb = CreateReverseClonePlanStore();
    ASSERT_NE(rdb, nullptr);
    InsertExecutorTargetRow(rdb, ABSORBED_FILE_ID, static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    WriteTestFile(SOURCE_ORIGIN_PATH, "source-origin");

    ReverseCloneResourcePlan plan = MakeExecutorPlan();
    plan.cloudRestoreSatisfied = true;
    plan.inheritOrigin = true;
    plan.absorbed.position = static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD);
    ReverseCloneResourceExecutor executor;

    EXPECT_EQ(executor.Execute(plan, rdb), E_OK);
    EXPECT_EQ(QueryPhotoPosition(rdb, ABSORBED_FILE_ID), static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
}
} // namespace Media
} // namespace OHOS
