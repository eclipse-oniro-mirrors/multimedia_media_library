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

#define MLOG_TAG "BackupDatabaseHelperTest"

#include "backup_database_helper_test.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "backup_const.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "rdb_helper.h"

#include "backup_database_helper.h"

using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
const std::string TEST_ROOT_DIR = "/data/test/backup_database_helper";
const std::string NOT_EXIST_PREFIX = "/data/test/backup_database_helper_not_exist";
const std::string TEST_FILE_PATH = "/storage/emulated/0/Pictures/test.jpg";
const std::string OTHER_FILE_PATH = "/storage/emulated/0/Pictures/other.jpg";
const int32_t TEST_RDB_VERSION = 1;

class HelperRdbCallback : public NativeRdb::RdbOpenCallback {
public:
    explicit HelperRdbCallback(const std::string &createSql) : createSql_(createSql) {}

    int OnCreate(NativeRdb::RdbStore &store) override
    {
        return store.ExecuteSql(createSql_);
    }

    int OnUpgrade(NativeRdb::RdbStore &store, int oldVersion, int newVersion) override
    {
        return NativeRdb::E_OK;
    }

private:
    std::string createSql_;
};

std::shared_ptr<NativeRdb::RdbStore> CreateRdbStore(const std::string &dbName, const std::string &createSql)
{
    std::filesystem::create_directories(TEST_ROOT_DIR);
    std::string dbPath = TEST_ROOT_DIR + "/" + dbName;
    NativeRdb::RdbHelper::DeleteRdbStore(dbPath);
    NativeRdb::RdbStoreConfig config(dbPath);
    HelperRdbCallback callback(createSql);
    int32_t errCode = 0;
    auto rdbStore = NativeRdb::RdbHelper::GetRdbStore(config, TEST_RDB_VERSION, callback, errCode);
    return rdbStore;
}

std::shared_ptr<NativeRdb::RdbStore> CreateFileStore(const std::string &dbName)
{
    return CreateRdbStore(dbName, "CREATE TABLE IF NOT EXISTS files (_data TEXT)");
}

std::shared_ptr<NativeRdb::RdbStore> CreateSmallFileStore(const std::string &dbName)
{
    return CreateRdbStore(dbName, "CREATE TABLE IF NOT EXISTS small_file (filepath TEXT)");
}

std::shared_ptr<NativeRdb::RdbStore> CreateNormalFileStore(const std::string &dbName)
{
    return CreateRdbStore(dbName, "CREATE TABLE IF NOT EXISTS normal_file (filepath TEXT)");
}

void CreateEmptyDbFile(const std::string &prefix, const std::string &dbPath)
{
    std::string fullPath = prefix + dbPath;
    std::filesystem::create_directories(std::filesystem::path(fullPath).parent_path());
    std::ofstream file(fullPath);
    file.close();
}

FileInfo CreateFileInfo(bool isInternal, int32_t fileType, int64_t fileSize, const std::string &oldPath)
{
    FileInfo fileInfo;
    fileInfo.isInternal = isInternal;
    fileInfo.fileType = fileType;
    fileInfo.fileSize = fileSize;
    fileInfo.oldPath = oldPath;
    return fileInfo;
}
} // namespace

void BackupDatabaseHelperTest::SetUpTestCase(void)
{
    std::filesystem::create_directories(TEST_ROOT_DIR);
}

void BackupDatabaseHelperTest::TearDownTestCase(void)
{
    std::error_code errCode;
    std::filesystem::remove_all(TEST_ROOT_DIR, errCode);
}

void BackupDatabaseHelperTest::SetUp(void) {}

void BackupDatabaseHelperTest::TearDown(void) {}

/**
 * @tc.name: Init_NonDualScene_001
 * @tc.desc: Init should return early for non-dual-frame-clone scene even when db files exist.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, Init_NonDualScene_001, TestSize.Level0)
{
    std::string prefix = TEST_ROOT_DIR + "/init_non_dual";
    CreateEmptyDbFile(prefix, "/photo_sd_Cache.db");
    BackupDatabaseHelper helper;
    helper.Init(CLONE_RESTORE_ID, true, prefix);
    EXPECT_TRUE(helper.dbInfoMap_.empty());
}

/**
 * @tc.name: Init_DualFrameWithoutSd_001
 * @tc.desc: Init in dual-frame-clone scene without sd should only initialize photo/video cache dbs.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, Init_DualFrameWithoutSd_001, TestSize.Level0)
{
    std::string prefix = TEST_ROOT_DIR + "/init_dual_no_sd";
    CreateEmptyDbFile(prefix, "/storage/emulated/0/photo_Cache.db");
    CreateEmptyDbFile(prefix, "/storage/emulated/0/video_Cache.db");
    CreateEmptyDbFile(prefix, "/photo_sd_Cache.db");
    CreateEmptyDbFile(prefix, "/video_sd_Cache.db");
    BackupDatabaseHelper helper;
    helper.Init(DUAL_FRAME_CLONE_RESTORE_ID, false, prefix);
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_CACHE));
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::VIDEO_CACHE));
    EXPECT_FALSE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_SD_CACHE));
    EXPECT_FALSE(helper.HasDb(BackupDatabaseHelper::DbType::VIDEO_SD_CACHE));
    EXPECT_EQ(helper.dbInfoMap_.size(), 2);
}

/**
 * @tc.name: Init_DualFrameWithSd_001
 * @tc.desc: Init in dual-frame-clone scene with sd should initialize all four cache dbs.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, Init_DualFrameWithSd_001, TestSize.Level0)
{
    std::string prefix = TEST_ROOT_DIR + "/init_dual_sd";
    CreateEmptyDbFile(prefix, "/storage/emulated/0/photo_Cache.db");
    CreateEmptyDbFile(prefix, "/storage/emulated/0/video_Cache.db");
    CreateEmptyDbFile(prefix, "/photo_sd_Cache.db");
    CreateEmptyDbFile(prefix, "/video_sd_Cache.db");
    BackupDatabaseHelper helper;
    helper.Init(DUAL_FRAME_CLONE_RESTORE_ID, true, prefix);
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_CACHE));
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::VIDEO_CACHE));
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_SD_CACHE));
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::VIDEO_SD_CACHE));
    EXPECT_EQ(helper.dbInfoMap_.size(), 4);
}

/**
 * @tc.name: Init_WithExistingSdDb_001
 * @tc.desc: Init in dual-frame-clone scene should skip the internal cache dbs whose files are absent.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, Init_WithExistingSdDb_001, TestSize.Level0)
{
    std::string prefix = TEST_ROOT_DIR + "/init_sd";
    CreateEmptyDbFile(prefix, "/photo_sd_Cache.db");
    CreateEmptyDbFile(prefix, "/video_sd_Cache.db");
    BackupDatabaseHelper helper;
    helper.Init(DUAL_FRAME_CLONE_RESTORE_ID, true, prefix);
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_SD_CACHE));
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::VIDEO_SD_CACHE));
    EXPECT_FALSE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_CACHE));
    EXPECT_FALSE(helper.HasDb(BackupDatabaseHelper::DbType::VIDEO_CACHE));
    EXPECT_EQ(helper.dbInfoMap_.size(), 2);
}

/**
 * @tc.name: InitDb_AlreadyExists_001
 * @tc.desc: InitDb should do nothing when the db already exists.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, InitDb_AlreadyExists_001, TestSize.Level0)
{
    auto store = CreateSmallFileStore("already_exists.db");
    ASSERT_NE(store, nullptr);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, store);
    helper.InitDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, TEST_ROOT_DIR);
    ASSERT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_CACHE));
    EXPECT_EQ(helper.dbInfoMap_.at(BackupDatabaseHelper::DbType::PHOTO_CACHE).rdbStore, store);
}

/**
 * @tc.name: InitDb_UnknownType_001
 * @tc.desc: InitDb should return when the db type is not in DB_INFO_MAP.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, InitDb_UnknownType_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    helper.InitDb(BackupDatabaseHelper::DbType::EXTERNAL, TEST_ROOT_DIR);
    EXPECT_FALSE(helper.HasDb(BackupDatabaseHelper::DbType::EXTERNAL));
    EXPECT_TRUE(helper.dbInfoMap_.empty());
}

/**
 * @tc.name: InitDb_FileNotExist_001
 * @tc.desc: InitDb should return when the db file does not exist.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, InitDb_FileNotExist_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    helper.InitDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, NOT_EXIST_PREFIX);
    EXPECT_FALSE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_CACHE));
}

/**
 * @tc.name: InitDb_FileExist_001
 * @tc.desc: InitDb should add the db when the db file exists.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, InitDb_FileExist_001, TestSize.Level0)
{
    std::string prefix = TEST_ROOT_DIR + "/init_exist";
    CreateEmptyDbFile(prefix, "/photo_sd_Cache.db");
    BackupDatabaseHelper helper;
    helper.InitDb(BackupDatabaseHelper::DbType::PHOTO_SD_CACHE, prefix);
    ASSERT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_SD_CACHE));
    EXPECT_NE(helper.dbInfoMap_.at(BackupDatabaseHelper::DbType::PHOTO_SD_CACHE).rdbStore, nullptr);
}

/**
 * @tc.name: InitDb_List_001
 * @tc.desc: InitDb with list should iterate every db type in the list.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, InitDb_List_001, TestSize.Level0)
{
    std::string prefix = TEST_ROOT_DIR + "/init_list";
    CreateEmptyDbFile(prefix, "/video_sd_Cache.db");
    BackupDatabaseHelper helper;
    std::vector<int32_t> dbTypeList = {
        BackupDatabaseHelper::DbType::EXTERNAL,
        BackupDatabaseHelper::DbType::VIDEO_SD_CACHE
    };
    helper.InitDb(dbTypeList, prefix);
    EXPECT_FALSE(helper.HasDb(BackupDatabaseHelper::DbType::EXTERNAL));
    EXPECT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::VIDEO_SD_CACHE));
}

/**
 * @tc.name: InitDb_EmptyList_001
 * @tc.desc: InitDb with an empty list should not iterate and should keep the map unchanged.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, InitDb_EmptyList_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    std::vector<int32_t> dbTypeList;
    helper.InitDb(dbTypeList, TEST_ROOT_DIR);
    EXPECT_TRUE(helper.dbInfoMap_.empty());
}

/**
 * @tc.name: AddDb_NewDb_001
 * @tc.desc: AddDb should insert a new db info.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, AddDb_NewDb_001, TestSize.Level0)
{
    auto store = CreateSmallFileStore("add_new.db");
    ASSERT_NE(store, nullptr);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, store);
    ASSERT_TRUE(helper.HasDb(BackupDatabaseHelper::DbType::PHOTO_CACHE));
    EXPECT_EQ(helper.dbInfoMap_.size(), 1);
    EXPECT_EQ(helper.dbInfoMap_.at(BackupDatabaseHelper::DbType::PHOTO_CACHE).rdbStore, store);
}

/**
 * @tc.name: AddDb_Duplicate_001
 * @tc.desc: AddDb should keep the first db when adding a duplicated db type.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, AddDb_Duplicate_001, TestSize.Level0)
{
    auto firstStore = CreateSmallFileStore("add_dup_first.db");
    auto secondStore = CreateSmallFileStore("add_dup_second.db");
    ASSERT_NE(firstStore, nullptr);
    ASSERT_NE(secondStore, nullptr);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, firstStore);
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, secondStore);
    EXPECT_EQ(helper.dbInfoMap_.size(), 1);
    EXPECT_EQ(helper.dbInfoMap_.at(BackupDatabaseHelper::DbType::PHOTO_CACHE).rdbStore, firstStore);
}

/**
 * @tc.name: IsFileExist_DbNotExist_001
 * @tc.desc: IsFileExist should set dbStatus to E_DB_FAIL when the target db does not exist.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_DbNotExist_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_OK;
    helper.IsFileExist(CLONE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::PHOTO_CACHE);
    EXPECT_EQ(dbStatus, E_DB_FAIL);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: IsFileExist_UpgradeRestore_001
 * @tc.desc: IsFileExist should query the files table when sceneCode is UPGRADE_RESTORE_ID.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_UpgradeRestore_001, TestSize.Level0)
{
    auto store = CreateFileStore("upgrade_files.db");
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(store->ExecuteSql("INSERT INTO files (_data) VALUES ('" + TEST_FILE_PATH + "')"), NativeRdb::E_OK);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::EXTERNAL, store);
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_NO_SUCH_FILE;
    helper.IsFileExist(UPGRADE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::EXTERNAL);
    EXPECT_EQ(dbStatus, E_OK);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: IsFileExist_UpgradeRestore_002
 * @tc.desc: IsFileExist should set E_NO_SUCH_FILE when the queried file does not exist.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_UpgradeRestore_002, TestSize.Level0)
{
    auto store = CreateFileStore("upgrade_files_not_exist.db");
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(store->ExecuteSql("INSERT INTO files (_data) VALUES ('" + TEST_FILE_PATH + "')"), NativeRdb::E_OK);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::EXTERNAL, store);
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, OTHER_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_OK;
    helper.IsFileExist(UPGRADE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::EXTERNAL);
    EXPECT_EQ(dbStatus, E_OK);
    EXPECT_EQ(fileStatus, E_NO_SUCH_FILE);
}

/**
 * @tc.name: IsFileExist_QueryFailed_001
 * @tc.desc: IsFileExist should set dbStatus to E_HAS_DB_ERROR when query fails.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_QueryFailed_001, TestSize.Level0)
{
    auto store = CreateFileStore("query_failed.db");
    ASSERT_NE(store, nullptr);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, store);
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_OK;
    helper.IsFileExist(CLONE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::PHOTO_CACHE);
    EXPECT_EQ(dbStatus, E_HAS_DB_ERROR);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: IsFileExist_InternalImage_001
 * @tc.desc: IsFileExist should query small_file of PHOTO_CACHE for internal image.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_InternalImage_001, TestSize.Level0)
{
    auto store = CreateSmallFileStore("internal_image.db");
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(store->ExecuteSql("INSERT INTO small_file (filepath) VALUES ('" + TEST_FILE_PATH + "')"),
        NativeRdb::E_OK);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, store);
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_NO_SUCH_FILE;
    helper.IsFileExist(CLONE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::PHOTO_CACHE);
    EXPECT_EQ(dbStatus, E_OK);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: IsFileExist_InternalVideo_001
 * @tc.desc: IsFileExist should query small_file of VIDEO_CACHE for internal video.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_InternalVideo_001, TestSize.Level0)
{
    auto store = CreateSmallFileStore("internal_video.db");
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(store->ExecuteSql("INSERT INTO small_file (filepath) VALUES ('" + TEST_FILE_PATH + "')"),
        NativeRdb::E_OK);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::VIDEO_CACHE, store);
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::VIDEO_TYPE, 0, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_NO_SUCH_FILE;
    helper.IsFileExist(CLONE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::VIDEO_CACHE);
    EXPECT_EQ(dbStatus, E_OK);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: IsFileExist_ExternalImage_001
 * @tc.desc: IsFileExist should query small_file of PHOTO_SD_CACHE for external image.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_ExternalImage_001, TestSize.Level0)
{
    auto store = CreateSmallFileStore("external_image.db");
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(store->ExecuteSql("INSERT INTO small_file (filepath) VALUES ('" + TEST_FILE_PATH + "')"),
        NativeRdb::E_OK);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_SD_CACHE, store);
    FileInfo fileInfo = CreateFileInfo(false, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_NO_SUCH_FILE;
    helper.IsFileExist(CLONE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::PHOTO_SD_CACHE);
    EXPECT_EQ(dbStatus, E_OK);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: IsFileExist_ExternalVideo_001
 * @tc.desc: IsFileExist should query small_file of VIDEO_SD_CACHE for external video.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_ExternalVideo_001, TestSize.Level0)
{
    auto store = CreateSmallFileStore("external_video.db");
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(store->ExecuteSql("INSERT INTO small_file (filepath) VALUES ('" + TEST_FILE_PATH + "')"),
        NativeRdb::E_OK);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::VIDEO_SD_CACHE, store);
    FileInfo fileInfo = CreateFileInfo(false, DUAL_MEDIA_TYPE::VIDEO_TYPE, 0, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_NO_SUCH_FILE;
    helper.IsFileExist(CLONE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::VIDEO_SD_CACHE);
    EXPECT_EQ(dbStatus, E_OK);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: IsFileExist_BigFile_001
 * @tc.desc: IsFileExist should query normal_file when file size reaches TAR_FILE_LIMIT.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, IsFileExist_BigFile_001, TestSize.Level0)
{
    auto store = CreateNormalFileStore("normal_file.db");
    ASSERT_NE(store, nullptr);
    ASSERT_EQ(store->ExecuteSql("INSERT INTO normal_file (filepath) VALUES ('" + TEST_FILE_PATH + "')"),
        NativeRdb::E_OK);
    BackupDatabaseHelper helper;
    helper.AddDb(BackupDatabaseHelper::DbType::PHOTO_CACHE, store);
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, TAR_FILE_LIMIT, TEST_FILE_PATH);
    int32_t dbType = -1;
    int32_t dbStatus = E_OK;
    int32_t fileStatus = E_NO_SUCH_FILE;
    helper.IsFileExist(CLONE_RESTORE_ID, fileInfo, dbType, dbStatus, fileStatus);
    EXPECT_EQ(dbType, BackupDatabaseHelper::DbType::PHOTO_CACHE);
    EXPECT_EQ(dbStatus, E_OK);
    EXPECT_EQ(fileStatus, E_OK);
}

/**
 * @tc.name: GetFileQueryInfo_UpgradeRestore_001
 * @tc.desc: GetFileQueryInfo should build the files/_data query info for upgrade restore.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, GetFileQueryInfo_UpgradeRestore_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    BackupDatabaseHelper::FileQueryInfo queryInfo;
    helper.GetFileQueryInfo(UPGRADE_RESTORE_ID, fileInfo, queryInfo);
    EXPECT_EQ(queryInfo.dbType, BackupDatabaseHelper::DbType::EXTERNAL);
    EXPECT_EQ(queryInfo.tableName, "files");
    EXPECT_EQ(queryInfo.columnName, "_data");
    EXPECT_EQ(queryInfo.path, TEST_FILE_PATH);
}

/**
 * @tc.name: GetFileQueryInfo_InternalImageSmall_001
 * @tc.desc: GetFileQueryInfo should use PHOTO_CACHE/small_file for internal small image.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, GetFileQueryInfo_InternalImageSmall_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    BackupDatabaseHelper::FileQueryInfo queryInfo;
    helper.GetFileQueryInfo(CLONE_RESTORE_ID, fileInfo, queryInfo);
    EXPECT_EQ(queryInfo.dbType, BackupDatabaseHelper::DbType::PHOTO_CACHE);
    EXPECT_EQ(queryInfo.tableName, "small_file");
    EXPECT_EQ(queryInfo.columnName, "filepath");
    EXPECT_EQ(queryInfo.path, TEST_FILE_PATH);
}

/**
 * @tc.name: GetFileQueryInfo_InternalVideoSmall_001
 * @tc.desc: GetFileQueryInfo should use VIDEO_CACHE/small_file for internal small video.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, GetFileQueryInfo_InternalVideoSmall_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::VIDEO_TYPE, 0, TEST_FILE_PATH);
    BackupDatabaseHelper::FileQueryInfo queryInfo;
    helper.GetFileQueryInfo(CLONE_RESTORE_ID, fileInfo, queryInfo);
    EXPECT_EQ(queryInfo.dbType, BackupDatabaseHelper::DbType::VIDEO_CACHE);
    EXPECT_EQ(queryInfo.tableName, "small_file");
    EXPECT_EQ(queryInfo.columnName, "filepath");
    EXPECT_EQ(queryInfo.path, TEST_FILE_PATH);
}

/**
 * @tc.name: GetFileQueryInfo_InternalImageBoundary_001
 * @tc.desc: GetFileQueryInfo should use small_file when file size is just below TAR_FILE_LIMIT.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, GetFileQueryInfo_InternalImageBoundary_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    FileInfo fileInfo = CreateFileInfo(true, DUAL_MEDIA_TYPE::IMAGE_TYPE, TAR_FILE_LIMIT - 1, TEST_FILE_PATH);
    BackupDatabaseHelper::FileQueryInfo queryInfo;
    helper.GetFileQueryInfo(CLONE_RESTORE_ID, fileInfo, queryInfo);
    EXPECT_EQ(queryInfo.dbType, BackupDatabaseHelper::DbType::PHOTO_CACHE);
    EXPECT_EQ(queryInfo.tableName, "small_file");
}

/**
 * @tc.name: GetFileQueryInfo_ExternalImageSmall_001
 * @tc.desc: GetFileQueryInfo should use PHOTO_SD_CACHE/small_file for external small image.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, GetFileQueryInfo_ExternalImageSmall_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    FileInfo fileInfo = CreateFileInfo(false, DUAL_MEDIA_TYPE::IMAGE_TYPE, 0, TEST_FILE_PATH);
    BackupDatabaseHelper::FileQueryInfo queryInfo;
    helper.GetFileQueryInfo(CLONE_RESTORE_ID, fileInfo, queryInfo);
    EXPECT_EQ(queryInfo.dbType, BackupDatabaseHelper::DbType::PHOTO_SD_CACHE);
    EXPECT_EQ(queryInfo.tableName, "small_file");
    EXPECT_EQ(queryInfo.columnName, "filepath");
    EXPECT_EQ(queryInfo.path, TEST_FILE_PATH);
}

/**
 * @tc.name: GetFileQueryInfo_ExternalVideoBig_001
 * @tc.desc: GetFileQueryInfo should use VIDEO_SD_CACHE/normal_file for external big video.
 * @tc.type: FUNC
 */
HWTEST_F(BackupDatabaseHelperTest, GetFileQueryInfo_ExternalVideoBig_001, TestSize.Level0)
{
    BackupDatabaseHelper helper;
    FileInfo fileInfo = CreateFileInfo(false, DUAL_MEDIA_TYPE::VIDEO_TYPE, TAR_FILE_LIMIT, TEST_FILE_PATH);
    BackupDatabaseHelper::FileQueryInfo queryInfo;
    helper.GetFileQueryInfo(CLONE_RESTORE_ID, fileInfo, queryInfo);
    EXPECT_EQ(queryInfo.dbType, BackupDatabaseHelper::DbType::VIDEO_SD_CACHE);
    EXPECT_EQ(queryInfo.tableName, "normal_file");
    EXPECT_EQ(queryInfo.columnName, "filepath");
    EXPECT_EQ(queryInfo.path, TEST_FILE_PATH);
}
} // namespace Media
} // namespace OHOS
