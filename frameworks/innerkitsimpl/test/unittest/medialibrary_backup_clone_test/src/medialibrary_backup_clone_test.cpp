/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#define MLOG_TAG "BackupCloneTest"

#include "medialibrary_backup_clone_test.h"
#include "media_pure_file_utils.h"

#define private public
#define protected public
#include "backup_file_utils.h"
#include "upgrade_restore.h"
#include "media_column.h"
#include "media_log.h"
#include "media_file_utils.h"
#include "backup_restore_service.h"
#include "base_restore.h"
#include "clone_restore_analysis_data.h"
#include "clone_restore_geo.h"
#include "clone_restore_classify.h"
#include "clone_restore_portrait_album.h"
#include "video_face_clone.h"
#include "beauty_score_clone.h"
#include "search_index_clone.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_data_manager.h"
#include "others_clone_restore.h"
#include "photos_dao.h"
#include "photos_data_handler.h"
#include "burst_key_generator.h"
#include "vision_db_sqls.h"
#include "story_db_sqls.h"
#include "classify_restore.h"
#include "values_bucket.h"
#include "classify_aggregate_types.h"
#undef protected
#undef private
#include <fstream>
#include <optional>
#include <random>
#include <algorithm>
#include "parameters.h"
#include "media_config_info_column.h"
#include "media_path_utils.h"
#include "medialibrary_photo_operations.h"
#include "values_bucket.h"
#include "group_photo_album_restore.h"
#include "media_audio_column.h"
#include "media_values_bucket_utils.h"

using namespace std;
using namespace OHOS;
using namespace testing::ext;
using namespace OHOS::NativeRdb;

namespace OHOS {
namespace Media {
const int32_t OTHER_DYNAMIC_VIDEO_TYPE = 14;
void MediaLibraryBackupCloneTest::SetUpTestCase(void)
{
    MEDIA_INFO_LOG("Start Init");
    MediaLibraryUnitTestUtils::Init();
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    ASSERT_NE(g_rdbStore, nullptr);
    MediaLibraryUnitTestUtils::CreateTestTables(g_rdbStore, createTableSqlLists);
    MEDIA_INFO_LOG("Start init restoreService");
    restoreService = make_unique<CloneRestore>();
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
}

void MediaLibraryBackupCloneTest::TearDownTestCase(void)
{
    MEDIA_INFO_LOG("TearDownTestCase");
    MediaLibraryUnitTestUtils::CleanTestTables(g_rdbStore, testTables, true);
    restoreService->mediaLibraryRdb_ = nullptr;
    MediaFileUtils::DeleteDir(CONFIG_DB_DIRECTORY);
    MediaLibraryDataManager::GetInstance()->ClearMediaLibraryMgr();
    std::this_thread::sleep_for(std::chrono::seconds(SLEEP_FIVE_SECONDS));
}

void MediaLibraryBackupCloneTest::SetUp()
{
    OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP));
    OHOS::system::SetParameter(BACKUP_FLAG, std::to_string(DEFAULT_TIME_STAMP));
    OHOS::system::SetParameter(BACKUP_FLAG, std::to_string(DEFAULT_TIME_STAMP));
    ClearData();
}

void MediaLibraryBackupCloneTest::TearDown(void) {}

/*
 * Test interface: CloneRestore::CheckTableColumnStatus
 * Test content: Verify table column status check for Photos table
 * Cover branches: Normal flow with single table
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_table_column_status_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_start_restore_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    restoreService->CheckTableColumnStatus(restoreService->mediaRdb_, CLONE_TABLE_LISTS_PHOTO);
    EXPECT_EQ(restoreService->IsReadyForRestore(PhotoColumn::PHOTOS_TABLE), true);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Test interface: CloneRestore::CheckTableColumnStatus
 * Test content: Verify table column status check for multiple photo-related tables
 * Cover branches: Normal flow with multiple tables
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_table_column_status_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_table_column_status_test_002");
    CloneSource cloneSource;
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE, PhotoAlbumColumns::TABLE, PhotoMap::TABLE,
        ANALYSIS_ALBUM_TABLE, ANALYSIS_PHOTO_MAP_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    restoreService->CheckTableColumnStatus(restoreService->mediaRdb_, CLONE_TABLE_LISTS_PHOTO);
    for (const auto &tableName : tableList) {
        EXPECT_EQ(restoreService->IsReadyForRestore(tableName), true);
    }
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

int32_t GetAlbumCountByCondition(shared_ptr<NativeRdb::RdbStore> rdbStore, const string &tableName,
    PhotoAlbumSubType albumSubType, const string &albumName = "")
{
    string querySql = "SELECT " + string(CONST_MEDIA_COLUMN_COUNT_1) + " FROM " + tableName + " WHERE " +
        "album_subtype = " + to_string(static_cast<int32_t>(albumSubType));
    querySql += albumName.empty() ? "" : " AND album_name = '" + albumName + "'";
    int32_t result = INVALID_COUNT;
    QueryInt(rdbStore, querySql, CONST_MEDIA_COLUMN_COUNT_1, result);
    return result;
}

/*
 * Test interface: CloneRestore::RestoreAlbum
 * Test content: Verify album restoration for shooting mode portrait album
 * Cover branches: Normal flow with shooting mode album
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_album_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_clone_restore_album_test_001 start");
    CloneSource cloneSource;
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE, ANALYSIS_ALBUM_TABLE, ANALYSIS_PHOTO_MAP_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    restoreService->CheckTableColumnStatus(restoreService->mediaRdb_, CLONE_TABLE_LISTS_PHOTO);
    restoreService->RestoreAlbum();
    int32_t shootingModeAlbumCount = GetAlbumCountByCondition(g_rdbStore->GetRaw(), ANALYSIS_ALBUM_TABLE,
        PhotoAlbumSubType::SHOOTING_MODE, SHOOTING_MODE_PORTRAIT_ALBUM_NAME);
    EXPECT_EQ(shootingModeAlbumCount, EXPECTED_SHOOTING_MODE_ALBUM_COUNT);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

int32_t GetCountByWhereClause(const string &tableName, shared_ptr<NativeRdb::RdbStore> rdbStore,
    const string &whereClause = "")
{
    string querySql = string("SELECT ") + CONST_MEDIA_COLUMN_COUNT_1 + " FROM " + tableName;
    querySql += whereClause.empty() ? "" : " WHERE " + whereClause;
    int32_t result = INVALID_COUNT;
    QueryInt(rdbStore, querySql, CONST_MEDIA_COLUMN_COUNT_1, result);
    return result;
}

bool HasZeroSizeFile(const vector<FileInfo> &fileInfos)
{
    for (const auto &fileInfo : fileInfos) {
        if (fileInfo.fileSize <= 0) {
            return true;
        }
    }
    return false;
}

vector<NativeRdb::ValuesBucket> GetInsertValues(vector<FileInfo> &fileInfos, int32_t sourceType)
{
    vector<NativeRdb::ValuesBucket> values;
    for (auto &fileInfo : fileInfos) {
        fileInfo.cloudPath = BackupFileUtils::GetFullPathByPrefixType(PrefixType::CLOUD, fileInfo.relativePath);
        if (restoreService->IsSameFileForClone(PhotoColumn::PHOTOS_TABLE, fileInfo)) {
            MEDIA_INFO_LOG("Has same file, skip");
            continue;
        }
        NativeRdb::ValuesBucket value = restoreService->GetInsertValue(fileInfo, fileInfo.cloudPath, sourceType);
        fileInfo.isNew = true;
        values.emplace_back(value);
    }
    return values;
}

void InsertPhoto(vector<FileInfo> &fileInfos)
{
    vector<NativeRdb::ValuesBucket> values = GetInsertValues(fileInfos, SourceType::PHOTOS);
    int64_t photoRowNum = 0;
    int32_t errCode = restoreService->BatchInsertWithRetry(PhotoColumn::PHOTOS_TABLE, values, photoRowNum);
    EXPECT_EQ(errCode, E_OK);
    restoreService->BatchQueryPhoto(fileInfos);
    int64_t mapRowNum = 0;
    restoreService->BatchInsertMap(fileInfos, mapRowNum);
}

void RestorePhoto()
{
    unordered_map<string, string> srcColumnInfoMap = BackupDatabaseUtils::GetColumnInfoMap(restoreService->mediaRdb_,
        PhotoColumn::PHOTOS_TABLE);
    unordered_map<string, string> dstColumnInfoMap = BackupDatabaseUtils::GetColumnInfoMap(
        restoreService->mediaLibraryRdb_, PhotoColumn::PHOTOS_TABLE);
    if (!restoreService->PrepareCommonColumnInfoMap(PhotoColumn::PHOTOS_TABLE, srcColumnInfoMap, dstColumnInfoMap)) {
        MEDIA_ERR_LOG("Prepare common column info failed");
        return;
    }
    vector<FileInfo> fileInfos = restoreService->QueryFileInfos(0);
    InsertPhoto(fileInfos);
}

int32_t GetMapCountByTable(shared_ptr<NativeRdb::RdbStore> rdbStore, const string &tableName)
{
    string querySql = "SELECT " + string(CONST_MEDIA_COLUMN_COUNT_1) + " FROM " + tableName;
    int32_t result = INVALID_COUNT;
    QueryInt(rdbStore, querySql, CONST_MEDIA_COLUMN_COUNT_1, result);
    return result;
}

int32_t GetAlbumOrMapTotalCount(shared_ptr<NativeRdb::RdbStore> rdbStore,
    const unordered_map<TestAlbumType, pair<string, string>> &albumTableMap, bool isAlbum)
{
    int32_t totalCount = 0;
    for (auto it = albumTableMap.begin(); it != albumTableMap.end(); ++it) {
        TestAlbumType albumType = it->first;
        auto tablePair = it->second;
        string tableName = isAlbum ? tablePair.first : tablePair.second;
        if (!isAlbum) {
            totalCount += GetMapCountByTable(rdbStore, tableName);
            continue;
        }
        if (ALBUM_CONDITION_MAP.count(albumType) == 0) {
            MEDIA_ERR_LOG("Get album condition failed: %{public}d", albumType);
            continue;
        }
        auto conditionPair = ALBUM_CONDITION_MAP.at(albumType);
        totalCount += GetAlbumCountByCondition(rdbStore, tableName, conditionPair.first, conditionPair.second);
    }
    return totalCount;
}

/*
 * Test interface: CloneRestore::CheckTableColumnStatus
 * Test content: Verify table column status check for Audios table
 * Cover branches: Normal flow with audio table
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_table_column_status_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_table_column_status_test_003");
    CloneSource cloneSource;
    vector<string> tableList = { AudioColumn::AUDIOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    restoreService->CheckTableColumnStatus(restoreService->mediaRdb_, CLONE_TABLE_LISTS_AUDIO);
    EXPECT_EQ(restoreService->IsReadyForRestore(AudioColumn::AUDIOS_TABLE), true);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Test interface: CloneRestore::QueryFileInfos
 * Test content: Query audio file infos and verify count and file sizes
 * Cover branches: Normal flow with audio table
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_audio_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_clone_restore_audio_test_001 start");
    CloneSource cloneSource;
    vector<string> tableList = { AudioColumn::AUDIOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    restoreService->CheckTableColumnStatus(restoreService->mediaRdb_, CLONE_TABLE_LISTS_AUDIO);
    vector<FileInfo> fileInfos = restoreService->QueryFileInfos(AudioColumn::AUDIOS_TABLE, 0);
    int32_t audioCount = static_cast<int32_t>(fileInfos.size());
    EXPECT_EQ(audioCount, EXPECTED_AUDIO_COUNT);
    EXPECT_EQ(HasZeroSizeFile(fileInfos), false);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

void PrepareFileInfos(const string &tableName, vector<FileInfo> &fileInfos)
{
    for (auto &fileInfo : fileInfos) {
        fileInfo.cloudPath = BackupFileUtils::GetFullPathByPrefixType(PrefixType::CLOUD, fileInfo.relativePath);
        fileInfo.isNew = !restoreService->HasSameAudioFile(restoreService->mediaLibraryRdb_, tableName, fileInfo);
    }
}

/*
 * Test interface: CloneRestore::CheckTableColumnStatus
 * Test content: Verify audio count matches expected value
 * Cover branches: Normal flow with audio table
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_audio_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_clone_restore_audio_test_002 start");
    CloneSource cloneSource;
    vector<string> tableList = { AudioColumn::AUDIOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    restoreService->CheckTableColumnStatus(restoreService->mediaRdb_, CLONE_TABLE_LISTS_AUDIO);
    EXPECT_EQ(restoreService->tableColumnStatusMap_.count(AudioColumn::AUDIOS_TABLE), 1);
    EXPECT_TRUE(restoreService->tableColumnStatusMap_[AudioColumn::AUDIOS_TABLE]);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Test interface: CloneRestore::CheckTableColumnStatus, GetCountByWhereClause
 * Test content: Verify audio count before and after restoration
 * Cover branches: Normal flow with audio table
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_audio_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_clone_restore_audio_test_003 start");
    int32_t audioCountBefore = GetCountByWhereClause(AudioColumn::AUDIOS_TABLE, g_rdbStore->GetRaw());
    int32_t count = 3;
    CloneSource cloneSource;
    vector<string> tableList = { AudioColumn::AUDIOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    restoreService->CheckTableColumnStatus(restoreService->mediaRdb_, CLONE_TABLE_LISTS_AUDIO);
    EXPECT_EQ(restoreService->tableColumnStatusMap_.count(AudioColumn::AUDIOS_TABLE), 1);
    EXPECT_TRUE(restoreService->tableColumnStatusMap_[AudioColumn::AUDIOS_TABLE]);
    int32_t audioCountAfter = GetCountByWhereClause(AudioColumn::AUDIOS_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(audioCountAfter, audioCountBefore);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

void ClearRestoreExInfo()
{
    restoreService->errorCode_ = RestoreError::SUCCESS;
    restoreService->errorInfo_.clear();
    restoreService->failedFilesMap_.clear();
}

/*
 * Test interface: BackupRestoreService::StartRestoreEx
 * Test content: Start restore with upgrade restore scene code
 * Cover branches: Normal flow with UPGRADE_RESTORE_ID
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_service_start_restore_ex_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_service_start_restore_ex_001 start");
    RestoreInfo info;
    info.sceneCode = UPGRADE_RESTORE_ID;
    info.galleryAppName = EMPTY_STR;
    info.mediaAppName = EMPTY_STR;
    info.backupDir = EMPTY_STR;
    info.bundleInfo = EMPTY_STR;
    string restoreExInfo = INVALID_STR;
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP)));
    BackupRestoreService::GetInstance().restoreService_ = nullptr;
    BackupRestoreService::GetInstance().StartRestoreEx(nullptr, info, restoreExInfo);
    MEDIA_INFO_LOG("Get restoreExInfo: %{public}s", restoreExInfo.c_str());
    EXPECT_NE(restoreExInfo, EMPTY_STR);
}

/*
 * Test interface: BackupRestoreService::StartRestoreEx
 * Test content: Start restore with dual frame clone restore scene code
 * Cover branches: Normal flow with DUAL_FRAME_CLONE_RESTORE_ID
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_service_start_restore_ex_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_service_start_restore_ex_002 start");
    RestoreInfo info;
    info.sceneCode = DUAL_FRAME_CLONE_RESTORE_ID;
    info.galleryAppName = EMPTY_STR;
    info.mediaAppName = EMPTY_STR;
    info.backupDir = EMPTY_STR;
    info.bundleInfo = EMPTY_STR;
    string restoreExInfo = INVALID_STR;
    BackupRestoreService::GetInstance().restoreService_ = nullptr;
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP)));
    BackupRestoreService::GetInstance().StartRestoreEx(nullptr, info, restoreExInfo);
    MEDIA_INFO_LOG("Get restoreExInfo: %{public}s", restoreExInfo.c_str());
    EXPECT_NE(restoreExInfo, EMPTY_STR);
}

/*
 * Test interface: BackupRestoreService::StartRestoreEx
 * Test content: Start restore with clone restore scene code
 * Cover branches: Normal flow with CLONE_RESTORE_ID
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_service_start_restore_ex_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_service_start_restore_ex_003 start");
    RestoreInfo info;
    info.sceneCode = CLONE_RESTORE_ID;
    info.galleryAppName = EMPTY_STR;
    info.mediaAppName = EMPTY_STR;
    info.backupDir = EMPTY_STR;
    info.bundleInfo = EMPTY_STR;
    string restoreExInfo = INVALID_STR;
    BackupRestoreService::GetInstance().restoreService_ = nullptr;
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP)));
    BackupRestoreService::GetInstance().StartRestoreEx(nullptr, info, restoreExInfo);
    MEDIA_INFO_LOG("Get restoreExInfo: %{public}s", restoreExInfo.c_str());
    EXPECT_NE(restoreExInfo, EMPTY_STR);
}

/*
 * Test interface: BackupRestoreService::GetBackupInfo
 * Test content: Get backup info with upgrade restore scene code
 * Cover branches: Normal flow with UPGRADE_RESTORE_ID
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_service_get_backup_info_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_service_get_backup_info_001 start");
    string backupInfo = INVALID_STR;
    BackupRestoreService::GetInstance().GetBackupInfo(UPGRADE_RESTORE_ID, backupInfo);
    MEDIA_INFO_LOG("Get backupInfo: %{public}s", backupInfo.c_str());
    EXPECT_EQ(backupInfo, EMPTY_STR);
}

/*
 * Test interface: CloneRestore::GetRestoreExInfo
 * Test content: Get restore extended info and verify JSON format
 * Cover branches: Normal flow with valid error info
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_base_get_restore_ex_info_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_base_get_restore_ex_info_001 start");
    ClearRestoreExInfo();
    string restoreExInfo = restoreService->GetRestoreExInfo();
    MEDIA_INFO_LOG("Get restoreExInfo: %{public}s", restoreExInfo.c_str());
    EXPECT_GT(restoreExInfo.size(), 0);
    nlohmann::json jsonObject = nlohmann::json::parse(restoreExInfo);
    EXPECT_EQ(jsonObject.empty(), false);
    EXPECT_EQ(jsonObject.is_discarded(), false);
}

/*
 * Test interface: CloneRestore::SetErrorCode
 * Test content: Set error code with INIT_FAILED and verify error info
 * Cover branches: Normal flow with valid error code
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_base_set_error_code_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_base_set_error_code_001 start");
    ClearRestoreExInfo();
    restoreService->SetErrorCode(RestoreError::INIT_FAILED);
    MEDIA_INFO_LOG("Get errorCode: %{public}d, errorInfo: %{public}s", restoreService->errorCode_,
        restoreService->errorInfo_.c_str());
    EXPECT_EQ(restoreService->errorCode_; static_cast<int32_t>(RestoreError::INIT_FAILED));
    EXPECT_EQ(restoreService->errorInfo_, "RESTORE_INIT_FAILED");
}

/*
 * Test interface: CloneRestore::SetErrorCode
 * Test content: Set error code with invalid value and verify error info
 * Cover branches: Invalid error code branch
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_base_set_error_code_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_base_set_error_code_002 start");
    ClearRestoreExInfo();
    restoreService->SetErrorCode(INVALID_ERROR_CODE);
    MEDIA_INFO_LOG("Get errorCode: %{public}d, errorInfo: %{public}s", restoreService->errorCode_,
        restoreService->errorInfo_.c_str());
    EXPECT_EQ(restoreService->errorInfo_.size(), 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_base_update_failed_files_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_base_update_failed_files_001 start");
    ClearRestoreExInfo();
    FileInfo fileInfo;
    fileInfo.oldPath = TEST_FILE_PATH_PHOTO;
    restoreService->UpdateFailedFiles(static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE), fileInfo,
        RestoreError::FILE_INVALID);
    fileInfo.oldPath = TEST_FILE_PATH_VIDEO;
    restoreService->UpdateFailedFiles(static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO), fileInfo,
        RestoreError::MOVE_FAILED);
    fileInfo.oldPath = TEST_FILE_PATH_AUDIO;
    restoreService->UpdateFailedFiles(static_cast<int32_t>(MediaType::MEDIA_TYPE_AUDIO), fileInfo,
        RestoreError::PATH_INVALID);
    MEDIA_INFO_LOG("Get failedFilesMap size: %{public}zu", restoreService->failedFilesMap_.size());
    EXPECT_EQ(restoreService->failedFilesMap_.size(), 3);
    EXPECT_EQ(restoreService->failedFilesMap_.count(STAT_TYPE_PHOTO), 1);
    EXPECT_EQ(restoreService->failedFilesMap_.count(STAT_TYPE_VIDEO), 1);
    EXPECT_EQ(restoreService->failedFilesMap_.count(STAT_TYPE_AUDIO), 1);
    EXPECT_EQ(restoreService->errorCode_, static_cast<int32_t>(RestoreError::PATH_INVALID));
    EXPECT_EQ(restoreService->errorCode_, "DEVICE_PATH_INVALID");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_backup_info_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_base_get_backup_info_001 start");
    string backupInfo = restoreService->GetBackupInfo();
    MEDIA_INFO_LOG("Get backupInfo: %{public}s", backupInfo.c_str());
    EXPECT_GT(backupInfo.size(), 0);
    nlohmann::json jsonObject = nlohmann::json::parse(backupInfo);
    EXPECT_EQ(jsonObject.empty(), false);
    EXPECT_EQ(jsonObject.is_discarded(), false);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_file_get_failed_files_str_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_file_get_failed_files_str_001 start");
    FileInfo fileInfo;
    unordered_map<string, FailedFileInfo> failedFiles = {
        { TEST_FILE_PATH_PHOTO, FailedFileInfo(CLONE_RESTORE_ID, fileInfo, RestoreError::FILE_INVALID) },
        { TEST_FILE_PATH_VIDEO, FailedFileInfo(CLONE_RESTORE_ID, fileInfo, RestoreError::MOVE_FAILED) },
        { TEST_FILE_PATH_AUDIO, FailedFileInfo(CLONE_RESTORE_ID, fileInfo, RestoreError::PATH_INVALID) },
    };
    string failedFilesStr = BackupFileUtils::GetFailedFilesStr(CLONE_RESTORE_ID, failedFiles, MAX_FAILED_FILES_LIMIT);
    MEDIA_INFO_LOG("Get failedFilesStr: %{public}s", failedFilesStr.c_str());
    EXPECT_EQ(failedFilesStr.front(), '[');
    EXPECT_EQ(failedFilesStr.back(), ']');
    EXPECT_EQ(std::count(failedFilesStr.begin(), failedFilesStr.end(), '/'), 3);
}

/**
 * @brief BurstKeyGenerator should give the same uuid for diffirent FileInfo in one Bucket
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_file_burst_key_generator_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_file_burst_key_generator_001 start");
    BurstKeyGenerator burstKeyGenerator;
    std::vector<FileInfo> fileInfos;
    std::vector<std::string> hashs = {
        "374c3cacde794191acd933529e860997",
        "fe02dx0ea6115ce236151a1a11d144c8",
        "3e3a7bf47a15aec4ac10f4fa08dc8b99",
        "d18a6a01bd430b2bb91d8f3d0a9b4bee",
        "1cdde93b419c574ef39e5893179743c5"
    };
    for (int i = 0; i < 5; i++) {
        FileInfo item;
        item.title = "IMG_20240619_022412_BURST00" + std::to_string(i);
        item.relativeBucketId = "2064266562";
        item.recycleFlag = 0;
        item.isBurst = 2;
        item.hashCode = hashs[i];
        fileInfos.push_back(item);
    }
    fileInfos[0].isBurst = 1;
    string burstKey;
    for (int i = 0; i < fileInfos.size(); i++) {
        if (burstKey.empty()) {
            burstKey = burstKeyGenerator.FindBurstKey(fileInfos[i]);
        }
        else {
            EXPECT_EQ(burstKey, burstKeyGenerator.FindBurstKey(fileInfos[i]));
        }
    }
    MEDIA_INFO_LOG("medialibrary_backup_file_burst_key_generator_001 end");
}

/**
 * @brief BurstKeyGenerator should give the different uuid for same FileInfo in Recycle Bin
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_file_burst_key_generator_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_file_burst_key_generator_002 start");
    BurstKeyGenerator burstKeyGenerator;
    std::vector<FileInfo> fileInfos;
    for (int i = 0; i < 5; i++) {
        FileInfo item;
        item.title = "IMG_20240619_022412_BURST001";
        item.relativeBucketId = "2064266562";
        item.recycleFlag = 2;
        item.isBurst = 2;
        item.hashCode = "374c3cacde794191acd933529e860997";
        fileInfos.push_back(item);
    }
    string burstKey;
    for (int i = 0; i < fileInfos.size(); i++) {
        if (burstKey.empty()) {
            burstKey = burstKeyGenerator.FindBurstKey(fileInfos[i]);
        }
        else {
            EXPECT_NE(burstKey, burstKeyGenerator.FindBurstKey(fileInfos[i]));
        }
    }
    MEDIA_INFO_LOG("medialibrary_backup_file_burst_key_generator_002 end");
}

/*
 * Test interface: BurstKeyGenerator::FindBurstKey
 * Test content: Verify burst key generation for same file in different buckets
 * Cover branches: Different bucket branch with different UUIDs
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_file_burst_key_generator_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_file_burst_key_generator_003 start");
    BurstKeyGenerator burstKeyGenerator;
    std::vector<FileInfo> fileInfos;
    for (int i = 0; i < 5; i++) {
        FileInfo item;
        item.title = "IMG_20240619_022412_BURST001";
        item.relativeBucketId = "2064266562" + std::to_string(i);
        item.recycleFlag = 0;
        item.isBurst = 2;
        item.hashCode = "374c3cacde794191acd933529e860997";
        fileInfos.push_back(item);
    }
    string burstKey;
    for (int i = 0; i < fileInfos.size(); i++) {
        if (burstKey.empty()) {
            burstKey = burstKeyGenerator.FindBurstKey(fileInfos[i]);
        }
        else {
            EXPECT_NE(burstKey, burstKeyGenerator.FindBurstKey(fileInfos[i]));
        }
    }
    MEDIA_INFO_LOG("medialibrary_backup_file_burst_key_generator_003 end");
}

static std::string GetPhoneName()
{
    int arr[] = { PHONE_FIRST_NUMBER, PHONE_SECOND_NUMBER, PHONE_THIRD_NUMBER, PHONE_FOURTH_NUMBER, PHONE_FIFTH_NUMBER,
        PHONE_SIXTH_NUMBER };
    int len = sizeof(arr) / sizeof(arr[0]);
    std::string phoneName = "";
    for (int i = 0; i < len; i++) {
        phoneName += static_cast<char>(arr[i]);
    }
    return phoneName;
}

/*
 * Test interface: OthersCloneRestore constructor
 * Test content: Verify OthersCloneRestore initialization with OTHERS_PHONE_CLONE_RESTORE
 * Cover branches: Normal flow with OTHERS_PHONE_CLONE_RESTORE
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_OthersCloneRestore_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_restore_OthersCloneRestore_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "");
    EXPECT_EQ(othersClone->clonePhoneName_, "");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_OthersCloneRestore_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_OthersCloneRestore_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "[\n\t\t\"type\":\t\"backupInfo\"]");
    EXPECT_EQ(othersClone->clonePhoneName_, GetPhoneName());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_OthersCloneRestore_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_OthersCloneRestore_003");

    std::string json = string("[{\n\t\t\"type\":\t\"deviceType\",\n\t\t\"detail\":\t\"test\"\n\t},") +
        " {\n\t\t\"type\":\t\"userId\",\n\t\t\"detail\":\t\"100\"\n\t}]";
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", json);
    EXPECT_EQ(othersClone->clonePhoneName_, "test");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_OthersCloneRestore_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_OthersCloneRestore_004");

    std::string json = string("[{\n\t\t\"type\":\t\"device\",\n\t\t\"detail\":\t\"test\"\n\t},") +
        " {\n\t\t\"type\":\t\"userId\",\n\t\t\"detail\":\t\"100\"\n\t}]";
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", json);
    EXPECT_EQ(othersClone->clonePhoneName_, GetPhoneName());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_GetCloneDbInfos_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_GetCloneDbInfos_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    std::vector<CloneDbInfo> vec;
    othersClone->GetCloneDbInfos("aaa", vec);
    EXPECT_TRUE(vec.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_GetCloneDbInfos_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_GetCloneDbInfos_002");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;
    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);

    store->ExecuteSql(string("CREATE TABLE IF NOT EXISTS mediaInfo ") +
        "(_data TEXT, latitude DOUBLE, longitude DOUBLE, datetaken DOUBLE, date_modified DOUBLE, primaryStr TEXT)");
    store->ExecuteSql(string("INSERT INTO mediaInfo (_data, latitude, longitude, datetaken,") +
        " date_modified, primaryStr) VALUES ('/storage/emulated', 0, 0, 1726123123, 1726123.123, '1234563.jpg')");
    std::vector<CloneDbInfo> vec;
    othersClone->GetCloneDbInfos("photo_MediaInfo.db", vec);
    EXPECT_FALSE(vec.empty());
    store->ExecuteSql("DROP TABLE IF EXISTS mediaInfo");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_Init_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_Init_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
        EXPECT_EQ(othersClone->mediaLibraryRdb_, nullptr);
        EXPECT_EQ(othersClone->Init("/data/photo", "/data/test", true), E_FAIL);
        EXPECT_EQ(othersClone->errorCode_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_Init_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_Init_002");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;

    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);
    othersClone->mediaLibraryRdb_ = store;
    EXPECT_TRUE(othersClone->backupRestoreDir_.empty());
    EXPECT_EQ(othersClone->Init("/data/photo", "/data/test", true), ERR_NOT_ACCESSIBLE);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_Init_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_Init_003");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;

    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);
    othersClone->mediaLibraryRdb_ = store;
    othersClone->backupRestoreDir_ = "/storage/media/100/local/files/";
    EXPECT_EQ(othersClone->Init("/data/photo", "/data/test", true), E_OK);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_GetInsertValue_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_GetInsertValue_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.dateTaken = 1;
    fileInfo.dateModified = 1;
    auto value = othersClone->GetInsertValue(fileInfo, "/data", 1);
    int64_t taken;
    int64_t modified;
    value.values_[MediaColumn::MEDIA_DATE_TAKEN].GetLong(taken);
    value.values_[MediaColumn::MEDIA_DATE_MODIFIED].GetLong(modified);
    EXPECT_EQ(taken, 1);
    EXPECT_EQ(modified, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_GetInsertValue_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_GetInsertValue_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    auto value = othersClone->GetInsertValue(fileInfo, "/data", 1);
    int64_t taken;
    int64_t modified;
    value.values_[MediaColumn::MEDIA_DATE_TAKEN].GetLong(taken);
    value.values_[MediaColumn::MEDIA_DATE_MODIFIED].GetLong(modified);
    EXPECT_EQ(taken, 0);
    EXPECT_EQ(modified, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_SetFileInfosInCurrentDir_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_SetFileInfosInCurrentDir_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    struct stat st;
    othersClone->SetFileInfosInCurrentDir("filePath/test.gif", st);
    EXPECT_EQ(othersClone->photoInfos_[0].filePath, "filePath/test.gif");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_SetFileInfosInCurrentDir_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_SetFileInfosInCurrentDir_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    struct stat st;
    othersClone->SetFileInfosInCurrentDir("filePath/test.mp4", st);
    EXPECT_EQ(othersClone->photoInfos_[0].filePath, "filePath/test.mp4");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_SetFileInfosInCurrentDir_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_SetFileInfosInCurrentDir_003");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    struct stat st;
    othersClone->SetFileInfosInCurrentDir("filePath/test.mp3", st);
    EXPECT_EQ(othersClone->audioInfos_[0].filePath, "filePath/test.mp3");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_SetFileInfosInCurrentDir_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_SetFileInfosInCurrentDir_004");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    struct stat st;
    othersClone->SetFileInfosInCurrentDir("filePath/test.ief", st);
    EXPECT_EQ(othersClone->photoInfos_[0].filePath, "filePath/test.ief");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_SetFileInfosInCurrentDir_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_SetFileInfosInCurrentDir_005");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    struct stat st;
    othersClone->SetFileInfosInCurrentDir("filePath/test.txt", st);
    EXPECT_TRUE(othersClone->photoInfos_.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_SetFileInfosInCurrentDir_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_SetFileInfosInCurrentDir_006");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    struct stat st;
    othersClone->SetFileInfosInCurrentDir("filePath/0000000000000000000_BURST000_COVER.jpg", st);
    EXPECT_EQ(othersClone->photoInfos_[0].isBurst, static_cast<int32_t>(BurstCoverLevelType::COVER));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_SetFileInfosInCurrentDir_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_SetFileInfosInCurrentDir_007");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    struct stat st;
    othersClone->SetFileInfosInCurrentDir("filePath/0000000000000000000_BURST000.jpg", st);
    EXPECT_EQ(othersClone->photoInfos_[0].isBurst, static_cast<int32_t>(BurstCoverLevelType::MEMBER));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_001");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "TddTest", "");
    EXPECT_EQ(othersClone->mediaAppName_, "TddTest");

    FileInfo fileInfo;
    fileInfo.displayName = "test.mp3";
    fileInfo.fileType = MediaType::MEDIA_TYPE_AUDIO;
    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "test.mp3";

    othersClone->UpDateFileModifiedTime(fileInfo);
    othersClone->audioDbMap_.insert(std::make_pair("test.mp3", &cloneDbInfo));
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(othersClone->audioDbMap_["test.mp3"]->fileExists, true);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_lite, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_lite");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(LITE_PHONE_CLONE_RESTORE,
        "TDDTest", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    EXPECT_EQ(othersClone->mediaAppName_, "TDDTest");
    FileInfo fileInfo;
    fileInfo.filePath = "/storage/media/local/files/.backup/restore/test.jpg";
    fileInfo.displayName = "/test.jpg";
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;

    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "/test.jpg";
    cloneDbInfo.dateModified = 1;
    cloneDbInfo.dateTaken = 1;

    othersClone->UpDateFileModifiedTime(fileInfo);
    othersClone->photoDbMap_.insert(std::make_pair("/test.jpg", &cloneDbInfo));
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(othersClone->photoDbMap_["/test.jpg"]->fileExists, true);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.displayName = "test.jpg";
    fileInfo.fileType = MediaType::MEDIA_TYPE_AUDIO;
    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "";
    cloneDbInfo.dateModified = 1;
    cloneDbInfo.dateTaken = 1;
    othersClone->audioDbInfo_.push_back(cloneDbInfo);
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(fileInfo.dateModified, 0);
    EXPECT_EQ(fileInfo.dateTaken, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_003");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "TestDT", "[{\"type\":\"deviceType\",\"detail\":\"IKUNI\"}]");
    EXPECT_EQ(othersClone->clonePhoneName_, "IKUNI");
    FileInfo fileInfo;
    fileInfo.displayName = "test.jpg";
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "test.jpg";
    cloneDbInfo.dateModified = 1;
    cloneDbInfo.dateTaken = 1;

    othersClone->UpDateFileModifiedTime(fileInfo);
    othersClone->photoDbMap_.insert(std::make_pair("test.jpg", &cloneDbInfo));
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(othersClone->photoDbMap_["test.jpg"]->fileExists, true);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_004");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "TDDTest", "[{\"type\":\"deviceType\",\"detail\":\"IKUNI\"}]");
    EXPECT_EQ(othersClone->mediaAppName_, "TDDTest");
    FileInfo fileInfo;
    fileInfo.displayName = "test.jpg";
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;

    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "test.jpg";
    cloneDbInfo.dateModified = 1;
    cloneDbInfo.dateTaken = 1;
    othersClone->photoDbMap_.insert(std::make_pair("test.jpg", &cloneDbInfo));
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(othersClone->photoDbMap_["test.jpg"]->fileExists, true);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_005");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.displayName = "test.jpg";
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    CloneDbInfo cloneDbInfoPh;
    cloneDbInfoPh.displayName = "";
    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "";
    othersClone->photoDbInfo_.push_back(cloneDbInfoPh);
    othersClone->audioDbInfo_.push_back(cloneDbInfo);
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(fileInfo.dateModified, 0);
    EXPECT_EQ(fileInfo.dateTaken, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_006");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.displayName = "test.jpg";
    fileInfo.fileType = MediaType::MEDIA_TYPE_VIDEO;
    CloneDbInfo cloneDbInfoPh;
    cloneDbInfoPh.displayName = "";
    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "";
    othersClone->photoDbInfo_.push_back(cloneDbInfoPh);
    othersClone->audioDbInfo_.push_back(cloneDbInfo);
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(fileInfo.dateModified, 0);
    EXPECT_EQ(fileInfo.dateTaken, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_007");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.displayName = "test.jpg";
    fileInfo.fileType = MediaType::MEDIA_TYPE_FILE;
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(fileInfo.dateModified, 0);
    EXPECT_EQ(fileInfo.dateTaken, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_008, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_008");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "TestTDD", "[{\"type\":\"deviceType\",\"detail\":\"\"}]");
    EXPECT_EQ(othersClone->clonePhoneName_.empty(), false);
    FileInfo fileInfo;
    fileInfo.displayName = "test.mov";
    fileInfo.fileType = MediaType::MEDIA_TYPE_VIDEO;

    CloneDbInfo cloneDbInfo;
    cloneDbInfo.displayName = "test.mov";
    cloneDbInfo.dateModified = 1;
    cloneDbInfo.dateTaken = 1;
    othersClone->UpDateFileModifiedTime(fileInfo);

    othersClone->photoDbMap_.insert(std::make_pair("test.mov", &cloneDbInfo));
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(othersClone->photoDbMap_["test.mov"]->fileExists, true);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpDateFileModifiedTime_009, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpDateFileModifiedTime_009");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.filePath = "/data/photo";
    fileInfo.fileType = MediaType::MEDIA_TYPE_AUDIO;
    CloneDbInfo cloneDbInfo;
    othersClone->audioDbInfo_.push_back(cloneDbInfo);
    othersClone->UpDateFileModifiedTime(fileInfo);
    EXPECT_EQ(fileInfo.dateModified, 0);
    EXPECT_EQ(fileInfo.dateTaken, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_GetAllfilesInCurrentDir_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_GetAllfilesInCurrentDir_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    auto err = othersClone->GetAllfilesInCurrentDir("/storage/media/100/local/test/test");
    EXPECT_EQ(err, ERR_NOT_ACCESSIBLE);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_GetAllfilesInCurrentDir_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_GetAllfilesInCurrentDir_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    auto err = othersClone->GetAllfilesInCurrentDir("/storage/media/100/local/files/");
    EXPECT_EQ(err, E_OK);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestorePhoto_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestorePhoto_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    othersClone->RestorePhoto();
    EXPECT_EQ(othersClone->totalNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestorePhoto_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestorePhoto_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.fileType = MediaType::MEDIA_TYPE_FILE;
    othersClone->photoInfos_.push_back(fileInfo);
    othersClone->RestorePhoto();
    EXPECT_EQ(othersClone->totalNumber_, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestorePhoto_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestorePhoto_003");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    for (int i = 0;i < 200;i ++) {
        othersClone->photoInfos_.push_back(fileInfo);
    }
    othersClone->RestorePhoto();
    EXPECT_EQ(othersClone->totalNumber_, 200);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestorePhoto_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestorePhoto_004");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.fileType = MediaType::MEDIA_TYPE_VIDEO;
    othersClone->photoInfos_.push_back(fileInfo);
    othersClone->RestorePhoto();
    EXPECT_EQ(othersClone->totalNumber_, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_InsertPhoto_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_InsertPhoto_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    std::vector<FileInfo> fileInfos;
    othersClone->InsertPhoto(fileInfos);
    EXPECT_EQ(othersClone->migrateDatabaseNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_InsertPhoto_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_InsertPhoto_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    std::vector<FileInfo> fileInfos;
    FileInfo tmpInfo;
    struct stat statInfo;
    lstat("/vendor/etc/firmware/nvram_ap6275s.txt", &statInfo);
    tmpInfo.filePath = "/vendor/etc/firmware/nvram_ap6275s.txt";
    tmpInfo.displayName = "nvram_ap6275s.txt";
    tmpInfo.title = BackupFileUtils::GetFileTitle(tmpInfo.displayName);
    tmpInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    tmpInfo.fileSize = statInfo.st_size;
    tmpInfo.dateModified = MediaFileUtils::Timespec2Millisecond(statInfo.st_mtim);
    fileInfos.push_back(tmpInfo);
    othersClone->imageNumber_ = 1;
    othersClone->hasLowQualityImage_ = true;
    othersClone->InsertPhoto(fileInfos);
    EXPECT_EQ(othersClone->migrateDatabaseNumber_, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestoreAudio_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestoreAudio_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    othersClone->RestoreAudio();
    EXPECT_EQ(othersClone->audioTotalNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestoreAudio_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestoreAudio_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    othersClone->RestoreAudio();
    EXPECT_EQ(othersClone->audioTotalNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestoreAudio_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestoreAudio_003");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    othersClone->audioInfos_.push_back(fileInfo);
    othersClone->RestoreAudio();
    EXPECT_EQ(othersClone->audioTotalNumber_, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestoreAlbum_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestoreAlbum_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    EXPECT_EQ(othersClone->mediaLibraryRdb_, nullptr);
    FileInfo fileInfo;
    fileInfo.filePath = "test_DYNAMIC.MOV";
    EXPECT_EQ(fileInfo.otherSubtype, 0);
    EXPECT_TRUE(fileInfo.lPath.empty());
    std::vector<FileInfo> fileInfos;
    fileInfos.push_back(fileInfo);
    othersClone->RestoreAlbum(fileInfos);
    ASSERT_EQ(fileInfos.size(), 1);
    EXPECT_EQ(fileInfos[0].otherSubtype, 13);
    EXPECT_TRUE(fileInfos[0].lPath.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_RestoreAlbum_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_RestoreAlbum_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    EXPECT_EQ(othersClone->mediaLibraryRdb_, nullptr);
    FileInfo fileInfo;
    EXPECT_TRUE(fileInfos.filePath.empty());
    EXPECT_TRUE(fileInfos.lPath.empty());
    std::vector<FileInfo> fileInfos;
    fileInfos.push_back(fileInfo);
    othersClone->RestoreAlbum(fileInfos);
    ASSERT_EQ(fileInfos.size(), 1);
    EXPECT_EQ(fileInfos[0].lPath, FILE_SEPARATOR);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HasSameFileForDualClone_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HasSameFileForDualClone_001");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;

    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);
    othersClone->photosRestore_.OnStart(store, store);
    EXPECT_FALSE(othersClone->HasSameFileForDualClone(fileInfo));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HasSameFileForDualClone_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HasSameFileForDualClone_002");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.fileType = MEDIA_TYPE_VIDEO;
    fileInfo.displayName = "test.jpg";
    fileInfo.fileSize = 100;

    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;

    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);
    store->ExecuteSql(PhotoUpgrade::CREATE_PHOTO_TABLE);
    store->ExecuteSql(string("INSERT INTO Photos (file_id, data, display_name, size, owner_album_id") +
        ") VALUES (1, 'test', 'test.jpg', 100, 0)");

    othersClone->photosRestore_.photosBasicInfo_.maxFileId = 100;
    othersClone->photosRestore_.OnStart(store, store);
    EXPECT_TRUE(othersClone->HasSameFileForDualClone(fileInfo));
    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpdateAlbumInfo_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpdateAlbumInfo_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    othersClone->clonePhoneName_ = "testPhone";
    othersClone->UpdateAlbumInfo(fileInfo);
    EXPECT_EQ(fileInfo.bundleName, "");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_UpdateAlbumInfo_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_UpdateAlbumInfo_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.lPath = "/data/test";
    PhotoAlbumDao::PhotoAlbumRowData photoAlbumRowData;
    photoAlbumRowData.albumId = 1;
    othersClone->photoAlbumDao_.photoAlbumCache_.Insert("/data/test", photoAlbumRowData);
    othersClone->UpdateAlbumInfo(fileInfo);
    EXPECT_EQ(fileInfo.ownerAlbumId, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_NeedBatchQueryPhotoForPortrait_001,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_NeedBatchQueryPhotoForPortrait_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    std::vector<FileInfo> fileInfos;
    NeedQueryMap needQueryMap;
    EXPECT_TRUE(othersClone->NeedBatchQueryPhotoForPortrait(fileInfos, needQueryMap));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HandleRestData_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HandleRestData_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    othersClone->HandleRestData();
    EXPECT_EQ(othersClone->otherProcessStatus_, ProcessStatus::STOP);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_ParseResultSet_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_ParseResultSet_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    std::shared_ptr<NativeRdb::ResultSet> resultSet;
    FileInfo fileInfo;
    std::string dbName;
    EXPECT_TRUE(othersClone->ParseResultSet(resultSet, fileInfo, dbName));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_ParseResultSetForAudio_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_ParseResultSetForAudio_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    std::shared_ptr<NativeRdb::ResultSet> resultSet;
    FileInfo fileInfo;
    EXPECT_TRUE(othersClone->ParseResultSetForAudio(resultSet, fileInfo));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_CloneInfoPushBack_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_CloneInfoPushBack_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    CloneDbInfo cloneDbInfo = {"test.jpg", "/data/photo", 100, 100};
    std::vector<CloneDbInfo> pushInfos;
    std::vector<CloneDbInfo> popInfos = {cloneDbInfo};
    othersClone->CloneInfoPushBack(pushInfos, popInfos);
    EXPECT_EQ(pushInfos[0].displayName, "test.jpg");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_CloneInfoPushBack_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_CloneInfoPushBack_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    std::vector<CloneDbInfo> pushInfos;
    std::vector<CloneDbInfo> popInfos;
    othersClone->CloneInfoPushBack(pushInfos, popInfos);
    EXPECT_TRUE(pushInfos.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HandleSelectBatch_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HandleSelectBatch_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    std::shared_ptr<NativeRdb::RdbStore> mediaRdb = nullptr;
    int32_t offset = 1;
    int32_t sceneCode = I_PHONE_CLONE_RESTORE;
    std::vector<CloneDbInfo> mediaDbInfo;
    othersClone->HandleSelectBatch(mediaRdb, offset, sceneCode, mediaDbInfo);
    EXPECT_TRUE(mediaDbInfo.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HandleSelectBatch_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HandleSelectBatch_002");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;
    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);

    std::shared_ptr<NativeRdb::RdbStore> mediaRdb = store;
    int32_t offset = 1;
    int32_t sceneCode = I_PHONE_CLONE_RESTORE;
    std::vector<CloneDbInfo> mediaDbInfo;
    othersClone->HandleSelectBatch(mediaRdb, offset, sceneCode, mediaDbInfo);
    EXPECT_TRUE(mediaDbInfo.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HandleSelectBatch_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HandleSelectBatch_003");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;
    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);

    store->ExecuteSql(string("CREATE TABLE IF NOT EXISTS mediaInfo ") +
        "(_data TEXT, latitude DOUBLE, longitude DOUBLE, datetaken DOUBLE, date_modified DOUBLE, primaryStr TEXT)");
    store->ExecuteSql(string("INSERT INTO mediaInfo (_data, latitude, longitude, datetaken,") +
        " date_modified, primaryStr) VALUES ('/storage/medialib', 0, 0, 17283946, 17283.946, '123456789.jpg')");
    store->ExecuteSql(string("INSERT INTO mediaInfo (_data, latitude, longitude, datetaken,") +
        " date_modified, primaryStr) VALUES ('/storage/media', 0, 0, 17283946, 17283.946, '963852741.jpg')");

    std::shared_ptr<NativeRdb::RdbStore> mediaRdb = store;
    int32_t offset = 1;
    int32_t sceneCode = I_PHONE_CLONE_RESTORE;
    std::vector<CloneDbInfo> mediaDbInfo;
    othersClone->HandleSelectBatch(mediaRdb, offset, sceneCode, mediaDbInfo);
    EXPECT_EQ(mediaDbInfo[0].displayName, "963852741.jpg");
    store->ExecuteSql("DROP TABLE IF EXISTS mediaInfo");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HandleSelectBatch_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HandleSelectBatch_004");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");

    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;
    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    ASSERT_NE(store, nullptr);

    store->ExecuteSql(string("CREATE TABLE IF NOT EXISTS mediaInfo ") +
        "(_data TEXT, latitude DOUBLE, longitude DOUBLE, datetaken DOUBLE, date_modified DOUBLE, primaryStr TEXT)");
    store->ExecuteSql(string("INSERT INTO mediaInfo (_data, latitude, longitude, datetaken,") +
        " date_modified, primaryStr) VALUES ('/storage/medialib', 0, 0, 17283946, 17283.946, '123456789.jpg')");
    store->ExecuteSql(string("INSERT INTO mediaInfo (_data, latitude, longitude, datetaken,") +
        " date_modified, primaryStr) VALUES ('/storage/media', 0, 0, 17283946, 17283.946, '963852741.jpg')");

    std::shared_ptr<NativeRdb::RdbStore> mediaRdb = store;
    int32_t offset = 1;
    int32_t sceneCode = OTHERS_PHONE_CLONE_RESTORE;
    std::vector<CloneDbInfo> mediaDbInfo;
    othersClone->HandleSelectBatch(mediaRdb, offset, sceneCode, mediaDbInfo);
    EXPECT_EQ(mediaDbInfo[0].data, "/storage/media");
    store->ExecuteSql("DROP TABLE IF EXISTS mediaInfo");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HandleInsertBatch_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HandleInsertBatch_001");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    int32_t offset = 0;
    FileInfo fileInfo;
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    othersClone->photoInfos_.push_back(fileInfo);
    othersClone->HandleInsertBatch(offset);
    EXPECT_EQ(othersClone->migrateDatabaseNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_HandleInsertBatch_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_HandleInsertBatch_002");

    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    int32_t offset = 0;
    FileInfo fileInfo;
    for (int i = 0;i < 200;i ++) {
        othersClone->photoInfos_.push_back(fileInfo);
    }
    othersClone->HandleInsertBatch(offset);
    EXPECT_EQ(othersClone->migrateDatabaseNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_service_start_backup_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_service_start_rebackup_001 start");
    BackupRestoreService &instance = BackupRestoreService::GetInstance();
    ASSERT_NE(&instance, nullptr);
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP)));
    instance.restoreService_ = nullptr;
    instance.StartBackup(UPGRADE_RESTORE_ID, EMPTY_STR, EMPTY_STR);
    EXPECT_EQ(instance.restoreService_, nullptr);
    instance.restoreService_ = nullptr;
    instance.StartBackup(CLONE_RESTORE_ID, EMPTY_STR, EMPTY_STR);
    EXPECT_NE(instance.restoreService_, nullptr);
    instance.restoreService_ = nullptr;
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_service_start_backup_ex_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_service_start_backup_ex_001 start");

    BackupRestoreService &instance = BackupRestoreService::GetInstance();
    ASSERT_NE(&instance, nullptr);
    std::string backupExResult = EMPTY_STR;
    instance.restoreService_ = nullptr;
    instance.StartBackupEx(UPGRADE_RESTORE_ID, EMPTY_STR, EMPTY_STR, EMPTY_STR, backupExResult);
    EXPECT_NE(backupExResult.find("ErrorInfo"), std::string::npos);
    EXPECT_NE(backupExResult.find("13500099"), std::string::npos);
    instance.restoreService_ = nullptr;
    instance.StartBackupEx(CLONE_RESTORE_ID, EMPTY_STR, EMPTY_STR, EMPTY_STR, backupExResult);
    EXPECT_NE(backupExResult, EMPTY_STR);
    ASSERT_NE(instance.restoreService_, nullptr);
    EXPECT_EQ(instance.restoreService_->sceneCode_, CLONE_RESTORE_ID);
    instance.restoreService_ = nullptr;
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_service_release_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_service_release_001 start");
    BackupRestoreService &instance = BackupRestoreService::GetInstance();
    instance.restoreService_ = nullptr;
    instance.Release(nullptr, UPGRADE_RESTORE_ID, RELEASE_SCENE_RESTORE);
    EXPECT_EQ(OHOS::system::GetParameter("multimedia.medialibrary.cloneFlag", ""), "0");
    EXPECT_EQ(OHOS::system::GetParameter("multimedia.medialibrary.restoreFlag", ""), "");

    instance.restoreService_ = nullptr;
    instance.Release(nullptr, CLONE_RESTORE_ID, RELEASE_SCENE_RESTORE);
    EXPECT_EQ(OHOS::system::GetParameter("multimedia.medialibrary.cloneFlag", ""), "0");
    EXPECT_EQ(OHOS::system::GetParameter("multimedia.medialibrary.restoreFlag", ""), "");

    instance.restoreService_ = nullptr;
    instance.Release(nullptr, CLONE_RESTORE_ID, RELEASE_SCENE_BACKUP);

    instance.restoreService_ = nullptr;
    instance.Release(nullptr, CLONE_RESTORE_ID, -1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_move_thumbnail_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_move_thumbnail_test_001");
    restoreService->hasCloneThumbnailDir_ = false;
    FileInfo testFileInfo;
    int32_t ret = restoreService->MoveThumbnail(testFileInfo);
    EXPECT_EQ(ret, E_NO_SUCH_FILE);

    restoreService->hasCloneThumbnailDir_ = true;
    testFileInfo.thumbnailReady = 0;
    testFileInfo.lcdVisitTime = 0;
    ret = restoreService->MoveThumbnail(testFileInfo);
    EXPECT_EQ(ret, E_NO_SUCH_FILE);

    restoreService->hasCloneThumbnailDir_ = true;
    testFileInfo.thumbnailReady = 4;
    testFileInfo.lcdVisitTime = 0;
    testFileInfo.relativePath = "";
    ret = restoreService->MoveThumbnail(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    restoreService->hasCloneThumbnailDir_ = true;
    testFileInfo.thumbnailReady = 0;
    testFileInfo.lcdVisitTime = 2;
    testFileInfo.relativePath = "";
    ret = restoreService->MoveThumbnail(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_move_thumbnail_dir_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_move_thumbnail_dir_test_001");
    FileInfo testFileInfo;
    testFileInfo.relativePath = "";
    int32_t ret = restoreService->MoveThumbnailDir(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    testFileInfo.relativePath = "testPath";
    testFileInfo.cloudPath = "";
    ret = restoreService->MoveThumbnailDir(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    testFileInfo.relativePath = "testPath";
    testFileInfo.cloudPath = "/storage/cloud/files/test";
    ret = restoreService->MoveThumbnailDir(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_move_astc_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_move_astc_test_001");
    FileInfo testFileInfo;
    restoreService->oldMonthKvStorePtr_ = nullptr;
    int32_t ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    restoreService->oldMonthKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->oldYearKvStorePtr_ = nullptr;
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    restoreService->oldYearKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->newMonthKvStorePtr_ = nullptr;
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    restoreService->newMonthKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->newYearKvStorePtr_ = nullptr;
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_move_astc_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_move_astc_test_002");
    FileInfo testFileInfo;
    restoreService->oldMonthKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->oldYearKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->newMonthKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->newYearKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();

    testFileInfo.fileIdOld = -1;
    int32_t ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    testFileInfo.fileIdOld = 1;
    testFileInfo.fileIdNew = -1;
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    testFileInfo.fileIdOld = 1;
    testFileInfo.fileIdNew = 1;
    testFileInfo.oldAstcDateKey = "";
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    testFileInfo.oldAstcDateKey = "0000000000000a";
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    testFileInfo.oldAstcDateKey = "0000000000000";
    testFileInfo.newAstcDateKey = "";
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);

    testFileInfo.oldAstcDateKey = "0";
    testFileInfo.newAstcDateKey = "0000000000000a";
    ret = restoreService->MoveAstc(testFileInfo);
    EXPECT_EQ(ret, E_FAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_move_astc_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_move_astc_test_003");
    FileInfo testFileInfo;
    std::string testStoreId = "medialibrary_backup_clone_restore_move_astc_test_003";
    std::vector<uint8_t> testValue;
    testValue.assign(testStoreId.begin(), testStoreId.end());
    restoreService->oldMonthKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->oldYearKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->newMonthKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    restoreService->newYearKvStorePtr_ = std::make_shared<MediaLibraryKvStore>();
    int32_t testFileId = 1;
    std::string testAstcDateKey = "1";
    testFileInfo.fileIdOld = testFileId;
    testFileInfo.oldAstcDateKey = testAstcDateKey;
    testFileInfo.fileIdNew = testFileId;
    testFileInfo.newAstcDateKey = testAstcDateKey;
    testFileInfo.isRelatedToPhotoMap = 1;
    std::string testAstckey;
    EXPECT_EQ(MediaFileUtils::GenerateKvStoreKey(to_string(testFileId), testAstcDateKey, testAstckey), true);
    EXPECT_EQ(restoreService->MoveAstc(testFileInfo), E_FAIL);

    restoreService->oldMonthKvStorePtr_ = MediaLibraryKvStoreManager::GetInstance()
        .GetSingleKvStore(KvStoreRoleType::OWNER, testStoreId + "old_month", TEST_PATH);
    ASSERT_NE(restoreService->oldMonthKvStorePtr_, nullptr);

    EXPECT_EQ(restoreService->oldMonthKvStorePtr_->Insert(testAstckey, testValue), E_OK);
    EXPECT_EQ(restoreService->MoveAstc(testFileInfo), E_FAIL);

    restoreService->newMonthKvStorePtr_ = MediaLibraryKvStoreManager::GetInstance()
        .GetSingleKvStore(KvStoreRoleType::OWNER, testStoreId + "new_month", TEST_PATH);
    ASSERT_NE(restoreService->newMonthKvStorePtr_, nullptr);
    EXPECT_EQ(restoreService->MoveAstc(testFileInfo), E_FAIL);

    restoreService->oldYearKvStorePtr_ = MediaLibraryKvStoreManager::GetInstance()
        .GetSingleKvStore(KvStoreRoleType::OWNER, testStoreId + "old_year", TEST_PATH);
    ASSERT_NE(restoreService->oldYearKvStorePtr_, nullptr);
    EXPECT_EQ(restoreService->oldYearKvStorePtr_->Insert(testAstckey, testValue), E_OK);
    EXPECT_EQ(restoreService->MoveAstc(testFileInfo), E_FAIL);

    restoreService->newYearKvStorePtr_ = MediaLibraryKvStoreManager::GetInstance()
        .GetSingleKvStore(KvStoreRoleType::OWNER, testStoreId + "new_year", TEST_PATH);
    ASSERT_NE(restoreService->newYearKvStorePtr_, nullptr);
    EXPECT_EQ(restoreService->MoveAstc(testFileInfo), E_OK);

    testFileInfo.isRelatedToPhotoMap = 0;
    EXPECT_EQ(restoreService->MoveAstc(testFileInfo), E_OK);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_move_astc_test_003");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_geo_dictionary_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_geo_dictionary_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_DICTIONARY_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::shared_ptr<CloneRestoreGeoDictionary> cloneRestoreGeoDictionary = make_shared<CloneRestoreGeoDictionary>();
    cloneRestoreGeoDictionary->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_);
    EXPECT_EQ(cloneRestoreGeoDictionary->taskId_, TASK_ID);
    EXPECT_EQ(cloneRestoreGeoDictionary->sceneCode_, CLONE_RESTORE_ID);
    EXPECT_NE(cloneRestoreGeoDictionary->mediaRdb_, nullptr);
    EXPECT_NE(cloneRestoreGeoDictionary->mediaLibraryRdb_, nullptr);

    cloneRestoreGeoDictionary->RestoreAlbums();
    EXPECT_EQ(cloneRestoreGeoDictionary->geoDictionaryInfos_.size(), 1);
    EXPECT_EQ(cloneRestoreGeoDictionary->successInsertCnt_.load(), 1);

    cloneRestoreGeoDictionary->successInsertCnt_ = 0;
    cloneRestoreGeoDictionary->RestoreAlbums();
    EXPECT_EQ(cloneRestoreGeoDictionary->geoDictionaryInfos_.size(), 0);
    EXPECT_EQ(cloneRestoreGeoDictionary->successInsertCnt_.load(), 0);
    VerifyGeoDictionaryRestore(cloneRestoreGeoDictionary->mediaLibraryRdb_);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

void MediaLibraryBackupCloneTest::VerifyGeoDictionaryRestore(const std::shared_ptr<NativeRdb::RdbStore>& db)
{
    std::string querySql = "SELECT * FROM " + GEO_DICTIONARY_TABLE;
    std::shared_ptr<NativeRdb::ResultSet> resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);

    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int index;
    std::string stringValue;

    (void)resultSet->GetColumnIndex(CITY_ID, index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "945032946426347352");

    (void)resultSet->GetColumnIndex(LANGUAGE, index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "zh-Hans");

    (void)resultSet->GetColumnIndex(CITY_NAME, index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "武汉");

    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_geo_dictionary_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_geo_dictionary_test_002");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_DICTIONARY_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    shared_ptr<CloneRestoreGeoDictionary> cloneRestoreGeoDictionary = make_shared<CloneRestoreGeoDictionary>();
    cloneRestoreGeoDictionary->Init(CLONE_RESTORE_ID, TASK_ID, nullptr, cloneSource.cloneStorePtr_);
    EXPECT_NE(cloneRestoreGeoDictionary->mediaRdb_, nullptr);
    EXPECT_EQ(cloneRestoreGeoDictionary->mediaLibraryRdb_, nullptr);
    cloneRestoreGeoDictionary->RestoreAlbums();
    EXPECT_EQ(cloneRestoreGeoDictionary->successInsertCnt_.load(), 0);

    cloneRestoreGeoDictionary->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), nullptr);
    EXPECT_EQ(cloneRestoreGeoDictionary->mediaRdb_, nullptr);
    EXPECT_NE(cloneRestoreGeoDictionary->mediaLibraryRdb_, nullptr);
    cloneRestoreGeoDictionary->RestoreAlbums();
    EXPECT_EQ(cloneRestoreGeoDictionary->successInsertCnt_.load(), 0);

    cloneRestoreGeoDictionary->Init(CLONE_RESTORE_ID, TASK_ID, nullptr, nullptr);
    EXPECT_EQ(cloneRestoreGeoDictionary->mediaRdb_, nullptr);
    EXPECT_EQ(cloneRestoreGeoDictionary->mediaLibraryRdb_, nullptr);
    cloneRestoreGeoDictionary->RestoreAlbums();
    EXPECT_EQ(cloneRestoreGeoDictionary->successInsertCnt_.load(), 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_geo_dictionary_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_geo_dictionary_test_003");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_DICTIONARY_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::shared_ptr<CloneRestoreGeoDictionary> cloneRestoreGeoDictionary = make_shared<CloneRestoreGeoDictionary>();
    cloneRestoreGeoDictionary->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_);
    cloneRestoreGeoDictionary->GetGeoDictionaryInfos();
    EXPECT_EQ(cloneRestoreGeoDictionary->geoDictionaryInfos_.size(), 1);
    cloneRestoreGeoDictionary->InsertIntoGeoDictionaryAlbums(true);
    EXPECT_EQ(cloneRestoreGeoDictionary->successInsertCnt_.load(), 1);

    cloneRestoreGeoDictionary->successInsertCnt_ = 0;
    cloneRestoreGeoDictionary->geoDictionaryInfos_.clear();
    cloneSource.Insert(tableList);
    cloneRestoreGeoDictionary->GetGeoDictionaryInfos();
    EXPECT_EQ(cloneRestoreGeoDictionary->geoDictionaryInfos_.size(), 2);
    cloneRestoreGeoDictionary->InsertIntoGeoDictionaryAlbums(true);
    EXPECT_EQ(cloneRestoreGeoDictionary->successInsertCnt_.load(), 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_geo_dictionary_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_geo_dictionary_test_004");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_DICTIONARY_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::shared_ptr<CloneRestoreGeoDictionary> cloneRestoreGeoDictionary = make_shared<CloneRestoreGeoDictionary>();
    cloneRestoreGeoDictionary->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_);
    cloneRestoreGeoDictionary->RestoreAlbums();
    EXPECT_EQ(cloneRestoreGeoDictionary->geoDictionaryInfos_.size(), 1);

    cloneRestoreGeoDictionary->GeoDictionaryDeduplicate();
    EXPECT_EQ(cloneRestoreGeoDictionary->geoDictionaryInfos_.size(), 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_geo_dictionary_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_geo_dictionary_test_005");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_DICTIONARY_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::shared_ptr<CloneRestoreGeoDictionary> cloneRestoreGeoDictionary = make_shared<CloneRestoreGeoDictionary>();
    cloneRestoreGeoDictionary->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_);
    std::unordered_map<std::string, std::string> columns;
    columns[CITY_ID] = "TEXT";
    columns[LANGUAGE] = "TEXT";
    columns[CITY_NAME] = "TEXT";
    EXPECT_TRUE(cloneRestoreGeoDictionary->CheckTableColumns(GEO_DICTIONARY_TABLE, columns));
    columns.clear();
    columns[FILE_ID] = "INT";
    EXPECT_FALSE(cloneRestoreGeoDictionary->CheckTableColumns(GEO_DICTIONARY_TABLE, columns));
    EXPECT_EQ(cloneRestoreGeoDictionary->GetCommonColumns(GEO_DICTIONARY_TABLE).size(), 3);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

void InitCloneRestoreAnalysisTotal(shared_ptr<CloneRestoreClassify> cloneRestoreClassify, int32_t fileIdNew)
{
    CloneRestoreAnalysisTotal::AnalysisTotalInfo info;
    info.fileIdOld = 1;
    info.fileIdNew = fileIdNew;
    cloneRestoreClassify->cloneRestoreAnalysisTotal_.analysisTotalInfos_.push_back(info);
}

void InitPhotoInfoMap(unique_ptr<CloneRestore> &cloneRestoreService, int32_t fileIdNew)
{
    PhotoInfo info;
    info.fileIdNew = fileIdNew;
    cloneRestoreService->photoInfoMap_.insert({ 1, info });
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_VIDEO_LABEL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    shared_ptr<CloneRestoreClassify> cloneRestoreClassify = make_shared<CloneRestoreClassify>();
    cloneRestoreClassify->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_);
    EXPECT_EQ(cloneRestoreClassify->taskId_, TASK_ID);
    EXPECT_EQ(cloneRestoreClassify->sceneCode_, CLONE_RESTORE_ID);
    EXPECT_NE(cloneRestoreClassify->mediaRdb_, nullptr);
    EXPECT_NE(cloneRestoreClassify->mediaLibraryRdb_, nullptr);

    InitCloneRestoreAnalysisTotal(cloneRestoreClassify, FILE_INFO_NEW_ID);
    cloneRestoreClassify->RestoreMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertLabelCnt_, 1);
    cloneRestoreClassify->RestoreVideoMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertVideoLabelCnt_, 1);
    VerifyClassifyRestore(cloneRestoreClassify->mediaLibraryRdb_);
    VerifyClassifyVideoRestore(cloneRestoreClassify->mediaLibraryRdb_);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_001");
}

void MediaLibraryBackupCloneTest::VerifyClassifyRestore(const std::shared_ptr<NativeRdb::RdbStore>& db)
{
    std::string querySql = "SELECT * FROM " + VISION_LABEL_TABLE;
    std::shared_ptr<NativeRdb::ResultSet> resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);

    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int index;
    int intValue;
    std::string stringValue;

    (void)resultSet->GetColumnIndex("file_id", index);
    resultSet->GetInt(index, intValue);
    EXPECT_EQ(intValue, FILE_INFO_NEW_ID);

    (void)resultSet->GetColumnIndex("sub_label", index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "44");

    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
}

void MediaLibraryBackupCloneTest::VerifyClassifyVideoRestore(const std::shared_ptr<NativeRdb::RdbStore>& db)
{
    std::string querySql = "SELECT * FROM " + VISION_VIDEO_LABEL_TABLE;
    std::shared_ptr<NativeRdb::ResultSet> resultSet = db->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);

    EXPECT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int index;
    int intValue;
    std::string stringValue;

    (void)resultSet->GetColumnIndex("file_id", index);
    resultSet->GetInt(index, intValue);
    EXPECT_EQ(intValue, FILE_INFO_NEW_ID);

    (void)resultSet->GetColumnIndex("sub_label", index);
    resultSet->GetString(index, stringValue);
    EXPECT_EQ(stringValue, "153");

    EXPECT_FALSE(resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_002");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_VIDEO_LABEL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::vector<FileInfo> fileInfos {};
    shared_ptr<CloneRestoreClassify> cloneRestoreClassify = make_shared<CloneRestoreClassify>();
    cloneRestoreClassify->Init(CLONE_RESTORE_ID, TASK_ID, nullptr, cloneSource.cloneStorePtr_);
    EXPECT_NE(cloneRestoreClassify->mediaRdb_, nullptr);
    EXPECT_EQ(cloneRestoreClassify->mediaLibraryRdb_, nullptr);
    cloneRestoreClassify->RestoreMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertLabelCnt_.load(), 0);
    cloneRestoreClassify->RestoreVideoMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertVideoLabelCnt_.load(), 0);

    cloneRestoreClassify->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), nullptr);
    EXPECT_EQ(cloneRestoreClassify->mediaRdb_, nullptr);
    EXPECT_NE(cloneRestoreClassify->mediaLibraryRdb_, nullptr);
    cloneRestoreClassify->RestoreMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertLabelCnt_.load(), 0);
    cloneRestoreClassify->RestoreVideoMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertVideoLabelCnt_.load(), 0);

    cloneRestoreClassify->Init(CLONE_RESTORE_ID, TASK_ID, nullptr, nullptr);
    EXPECT_EQ(cloneRestoreClassify->mediaRdb_, nullptr);
    EXPECT_EQ(cloneRestoreClassify->mediaLibraryRdb_, nullptr);
    cloneRestoreClassify->RestoreMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertLabelCnt_.load(), 0);
    cloneRestoreClassify->RestoreVideoMaps();
    EXPECT_EQ(cloneRestoreClassify->successInsertVideoLabelCnt_.load(), 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_002");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_003");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_VIDEO_LABEL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    shared_ptr<CloneRestoreClassify> cloneRestoreClassify = make_shared<CloneRestoreClassify>();
    cloneRestoreClassify->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_);
    std::vector<ClassifyCloneInfo> classifyInfo;
    std::vector<ClassifyVideoCloneInfo> classifyVideoInfo;
    cloneRestoreClassify->GetClassifyInfos(classifyInfo);
    cloneRestoreClassify->GetClassifyVideoInfos(classifyVideoInfo);
    EXPECT_EQ(classifyInfo.size(), 0);
    EXPECT_EQ(classifyVideoInfo.size(), 0);

    InitCloneRestoreAnalysisTotal(cloneRestoreClassify, FILE_INFO_NEW_ID);
    cloneRestoreClassify->GetClassifyInfos(classifyInfo);
    cloneRestoreClassify->GetClassifyVideoInfos(classifyVideoInfo);
    EXPECT_EQ(classifyInfo.size(), 1);
    EXPECT_EQ(classifyVideoInfo.size(), 1);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_003");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_004");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_VIDEO_LABEL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    shared_ptr<CloneRestoreClassify> cloneRestoreClassify = make_shared<CloneRestoreClassify>();
    cloneRestoreClassify->Init(CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_);
    std::vector<ClassifyCloneInfo> classifyInfo;
    std::vector<ClassifyVideoCloneInfo> classifyVideoInfo;
    InitCloneRestoreAnalysisTotal(cloneRestoreClassify, FILE_INFO_NEW_ID);
    cloneRestoreClassify->GetClassifyInfos(classifyInfo);
    cloneRestoreClassify->InsertClassifyAlbums(classifyInfo);
    EXPECT_EQ(classifyInfo.size(), 1);
    cloneRestoreClassify->GetClassifyVideoInfos(classifyVideoInfo);
    cloneRestoreClassify->InsertClassifyVideoAlbums(classifyVideoInfo);
    EXPECT_EQ(classifyVideoInfo.size(), 1);

    cloneRestoreClassify->cloneRestoreAnalysisTotal_.analysisTotalInfos_.clear();
    cloneRestoreClassify->DeduplicateClassifyInfos(classifyInfo);
    EXPECT_EQ(classifyInfo.size(), 0);
    cloneRestoreClassify->DeduplicateClassifyVideoInfos(classifyVideoInfo);
    EXPECT_EQ(classifyVideoInfo.size(), 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_004");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_005");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_VIDEO_LABEL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::unordered_map<int32_t, uint32_t> scoreMaskMap;
    shared_ptr<CloneRestoreClassify> cloneRestoreClassify = make_shared<CloneRestoreClassify>();
    cloneRestoreClassify->Init(
        CLONE_RESTORE_ID, TASK_ID, g_rdbStore->GetRaw(), cloneSource.cloneStorePtr_, &scoreMaskMap);
    std::unordered_map<std::string, std::string> columns;
    columns[FILE_ID] = "INT";
    EXPECT_TRUE(cloneRestoreClassify->CheckTableColumns(VISION_LABEL_TABLE, columns));
    EXPECT_TRUE(cloneRestoreClassify->CheckTableColumns(VISION_VIDEO_LABEL_TABLE, columns));
    columns.clear();
    columns[LANGUAGE] = "TEXT";
    EXPECT_FALSE(cloneRestoreClassify->CheckTableColumns(VISION_LABEL_TABLE, columns));
    EXPECT_FALSE(cloneRestoreClassify->CheckTableColumns(VISION_VIDEO_LABEL_TABLE, columns));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_005");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_006");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();

    cloneRestoreService->RestoreAnalysisClassify();
    int32_t count = GetCountByWhereClause(VISION_LABEL_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(count, 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_006");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_007");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_VIDEO_LABEL_TABLE, VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    InitPhotoInfoMap(cloneRestoreService, FILE_INFO_NEW_ID);

    cloneRestoreService->RestoreAnalysisClassify();
    int32_t count = GetCountByWhereClause(VISION_LABEL_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(count, 1);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_007");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_008, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_008");
    CloneSource cloneSource;
    vector<string> tableList;
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    InitPhotoInfoMap(cloneRestoreService, FILE_INFO_NEW_ID);

    cloneRestoreService->RestoreAnalysisClassify();
    int32_t count = GetCountByWhereClause(VISION_VIDEO_LABEL_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(count, 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_008");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_classify_test_009, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_classify_test_009");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_LABEL_TABLE, VISION_VIDEO_LABEL_TABLE, VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    InitPhotoInfoMap(cloneRestoreService, FILE_INFO_NEW_ID);

    cloneRestoreService->RestoreAnalysisClassify();
    int32_t countBefore = GetCountByWhereClause(VISION_LABEL_TABLE, g_rdbStore->GetRaw());
    cloneRestoreService->RestoreAnalysisClassify();
    int32_t countAfter = GetCountByWhereClause(VISION_LABEL_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(countBefore, countAfter);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_classify_test_009");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_dirty_count_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_dirty_count_test");
    PhotosDao photosDao_;
    photosDao_.SetMediaLibraryRdb(g_rdbStore->GetRaw());
    int32_t count = photosDao_.GetDirtyFilesCount();
    EXPECT_EQ(count, EXPECTED_COUNT_0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_dirty_files_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_dirty_files_test");
    PhotosDao photosDao_;
    photosDao_.SetMediaLibraryRdb(g_rdbStore->GetRaw());
    auto result = photosDao_.GetDirtyFiles(EXPECTED_COUNT_0);
    EXPECT_EQ(result.size(), EXPECTED_COUNT_0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_handle_dirty_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_handle_dirty_test");
    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(EXPECTED_COUNT_0, "", g_rdbStore->GetRaw());
    photosDataHandler_.HandleDirtyFiles(true);
    EXPECT_EQ(photosDataHandler_.dirtyFileCleanNumber_, EXPECTED_COUNT_0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_clean_dirty_files_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_clean_dirty_files_test");
    std::vector<PhotosDao::PhotosRowData> dirtyFiles;
    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(EXPECTED_COUNT_0, "", g_rdbStore->GetRaw());
    int32_t count = photosDataHandler_.CleanDirtyFiles(dirtyFiles);
    EXPECT_EQ(count, EXPECTED_COUNT_0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_delete_db_dirty_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_delete_db_dirty_test");
    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(EXPECTED_COUNT_0, "", g_rdbStore->GetRaw());
    int32_t count = photosDataHandler_.DeleteDirtyFilesInDb();
    EXPECT_EQ(count, EXPECTED_COUNT_0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_service_init_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_service_init_test_001");
    BackupRestoreService backupRestoreService;
    RestoreInfo info;
    info.sceneCode = UPGRADE_RESTORE_ID;
    backupRestoreService.Init(info);
    EXPECT_EQ(backupRestoreService.restoreService_->sceneCode_, UPGRADE_RESTORE_ID);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_service_init_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_service_init_test_002");
    BackupRestoreService backupRestoreService;
    RestoreInfo info;
    info.sceneCode = DUAL_FRAME_CLONE_RESTORE_ID;
    backupRestoreService.Init(info);
    EXPECT_EQ(backupRestoreService.restoreService_->sceneCode_, DUAL_FRAME_CLONE_RESTORE_ID);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_service_init_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_service_init_test_003");
    BackupRestoreService backupRestoreService;
    RestoreInfo info;
    info.sceneCode = I_PHONE_CLONE_RESTORE;
    backupRestoreService.Init(info);
    EXPECT_EQ(backupRestoreService.restoreService_->sceneCode_, I_PHONE_CLONE_RESTORE);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_service_init_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_service_init_test_004");
    BackupRestoreService backupRestoreService;
    RestoreInfo info;
    info.sceneCode = OTHERS_PHONE_CLONE_RESTORE;
    backupRestoreService.Init(info);
    EXPECT_EQ(backupRestoreService.restoreService_->sceneCode_, OTHERS_PHONE_CLONE_RESTORE);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_service_init_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_service_init_test_005");
    BackupRestoreService backupRestoreService;
    RestoreInfo info;
    info.sceneCode = LITE_PHONE_CLONE_RESTORE;
    backupRestoreService.Init(info);
    EXPECT_EQ(backupRestoreService.restoreService_->sceneCode_, LITE_PHONE_CLONE_RESTORE);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_service_init_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_service_init_test_006");
    BackupRestoreService backupRestoreService;
    RestoreInfo info;
    info.sceneCode = DEFAULT_RESTORE_ID;
    backupRestoreService.Init(info);
    EXPECT_EQ(backupRestoreService.restoreService_->sceneCode_, CLONE_RESTORE_ID);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_service_init_test_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_service_init_test_007");
    BackupRestoreService backupRestoreService;
    RestoreInfo info;
    info.sceneCode = CLOUD_BACKUP_RESTORE_ID;
    backupRestoreService.Init(info);
    EXPECT_EQ(backupRestoreService.restoreService_->sceneCode_, CLOUD_BACKUP_RESTORE_ID);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_backup_info_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_backup_info_test");
    BackupRestoreService backupRestoreService;
    std::string backupInfo;
    backupRestoreService.GetBackupInfo(CLONE_RESTORE_ID, backupInfo);
    EXPECT_EQ(backupInfo, "");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_account_valid_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_account_valid_test");
    restoreService->restoreInfo_ = R"([{"type":"singleAccountId", "detail":"test"}])";
    (void)restoreService->GetAccountValid();
    EXPECT_FALSE(restoreService->isAccountValid_);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_photo_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_photo_test");
    restoreService->RestorePhoto();
    restoreService->RestorePhotoForCloud();
    EXPECT_EQ(restoreService->totalNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_move_migrate_file_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_move_migrate_file_test");
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.filePath = TEST_DIR_PATH;
    fileInfo.cloudPath = TEST_DIR_PATH;
    fileInfo.specialFileType = LIVE_PHOTO_TYPE;
    std::vector<FileInfo> fileInfos = {fileInfo};
    int64_t fileMoveCount = 0;
    int64_t videoFileMoveCount = 0;
    restoreService->MoveMigrateFile(fileInfos, fileMoveCount, videoFileMoveCount);
    EXPECT_FALSE(fileInfos[0].needVisible);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_move_migrate_cloud_file_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_move_migrate_cloud_file_test");
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.filePath = TEST_DIR_PATH;
    fileInfo.specialFileType = LIVE_PHOTO_TYPE;
    std::vector<FileInfo> fileInfos = {fileInfo};
    int32_t fileMoveCount = 0;
    int32_t videoFileMoveCount = 0;
    int32_t sceneCode = 0;
    restoreService->MoveMigrateCloudFile(fileInfos, fileMoveCount, videoFileMoveCount, sceneCode);
    EXPECT_EQ(restoreService->migrateFileNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_cloud_photo_file_exist_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_cloud_photo_file_exist_test");
    FileInfo fileInfo;
    CloudPhotoFileExistFlag resultExistFlag;
    restoreService->GetCloudPhotoFileExistFlag(fileInfo, resultExistFlag);
    EXPECT_FALSE(resultExistFlag.isLcdExist);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_cloud_photo_files_verify_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_cloud_photo_files_verify_test");
    FileInfo fileInfo1;
    fileInfo1.cloudPath = TEST_DIR_PATH;
    fileInfo1.orientation = TEST_ORIENTATION_NINETY;
    FileInfo fileInfo2;
    fileInfo2.cloudPath = TEST_DIR_PATH;
    fileInfo2.orientation = TEST_ORIENTATION_ZERO;
    std::vector<FileInfo> fileInfos = {fileInfo1, fileInfo2};
    std::vector<FileInfo> LCDNotFound;
    std::vector<FileInfo> THMNotFound;
    CloudPhotoFileExistFlag resultExistFlag;
    unordered_map<string, CloudPhotoFileExistFlag> resultExistMap = {
        {"test", resultExistFlag}
    };
    restoreService->CloudPhotoFilesVerify(fileInfos, LCDNotFound, THMNotFound, resultExistMap);
    EXPECT_EQ(LCDNotFound.size(), fileInfos.size());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_insert_photo_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_insert_photo_test");
    FileInfo fileInfo;
    fileInfo.isNew = true;
    std::vector<FileInfo> fileInfos = {fileInfo};
    restoreService->InsertPhoto(fileInfos);
    EXPECT_EQ(restoreService->migrateDatabaseNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_prevail_photo_unique_id_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_prevail_photo_unique_id_test_001.");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    ASSERT_NE(restoreService->mediaLibraryRdb_, nullptr);

    ExecuteSqls(restoreService->mediaLibraryRdb_, {
        "INSERT INTO " + PhotoColumn::PHOTOS_TABLE +
        " (file_id, unique_id, media_type) " +
        "VALUES (1343, 'new_test_uuid_1343', " + std::to_string(MediaType::MEDIA_TYPE_IMAGE) + ")",
    });
    FileInfo fileInfo;
    fileInfo.isNew = false;
    fileInfo.fileIdNew = 1343;
    fileInfo.uuid = "old_test_uuid_1343";
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    fileInfo.newUniqueId = "new_test_uuid_1343";
    std::vector<FileInfo> fileInfos = {fileInfo};
    restoreService->InsertPhoto(fileInfos);
    std::string querySql = "SELECT unique_id FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE file_id = 1343";
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(restoreService->mediaLibraryRdb_, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query DB for verification";

    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string uniqueId;
        resultSet->GetString(0, uniqueId);
        EXPECT_EQ(uniqueId, "new_test_uuid_1343");
    } else {
        ASSERT_EQ(true, false) << "Failed unique_id did not prevailed.";
    }
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_prevail_photo_unique_id_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_prevail_photo_unique_id_test_002");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    ASSERT_NE(restoreService->mediaLibraryRdb_, nullptr);

    ExecuteSqls(restoreService->mediaLibraryRdb_, {
        "INSERT INTO " + PhotoColumn::PHOTOS_TABLE +
        " (file_id, unique_id, media_type) " +
        "VALUES (1343, NULL, " + std::to_string(MediaType::MEDIA_TYPE_IMAGE) + ")",
    });
    FileInfo fileInfo;
    fileInfo.isNew = false;
    fileInfo.fileIdNew = 1343;
    fileInfo.uuid = "old_test_uuid_1343";
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    std::vector<FileInfo> fileInfos = {fileInfo};
    restoreService->InsertPhoto(fileInfos);
    std::string querySql = "SELECT unique_id FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE file_id = 1343";
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(restoreService->mediaLibraryRdb_, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query DB for verification";

    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string uniqueId;
        resultSet->GetString(0, uniqueId);
        EXPECT_EQ(uniqueId, "old_test_uuid_1343");
    } else {
        ASSERT_EQ(true, false) << "Failed unique_id did not prevailed.";
    }
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_prevail_photo_unique_id_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_prevail_photo_unique_id_test_003");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    ASSERT_NE(restoreService->mediaLibraryRdb_, nullptr);

    ExecuteSqls(restoreService->mediaLibraryRdb_, {
        "INSERT INTO " + PhotoColumn::PHOTOS_TABLE +
        " (file_id, unique_id, media_type) " +
        "VALUES (1343, 'new_test_uuid_1343', " + std::to_string(MediaType::MEDIA_TYPE_IMAGE) + ")",
    });
    FileInfo fileInfo;
    fileInfo.isNew = false;
    fileInfo.fileIdNew = 1343;
    fileInfo.uuid = "old_test_uuid_1343";
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    fileInfo.newUniqueId = "new_test_uuid_1343";
    std::vector<FileInfo> fileInfos = {fileInfo};
    restoreService->UpdatePreStatusForSamePhotos(fileInfos);
    std::string querySql = "SELECT unique_id FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE file_id = 1343";
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(restoreService->mediaLibraryRdb_, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query DB for verification";

    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string uniqueId;
        resultSet->GetString(0, uniqueId);
        EXPECT_EQ(uniqueId, "new_test_uuid_1343");
    } else {
        ASSERT_EQ(true, false) << "Failed unique_id did not prevailed.";
    }
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_prevail_album_unique_id_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_prevail_album_unique_id_test_001");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    ASSERT_NE(restoreService->mediaLibraryRdb_, nullptr);

    ExecuteSqls(restoreService->mediaLibraryRdb_, {
        "INSERT INTO " + PhotoAlbumColumns::TABLE +
        " (album_id, unique_id, album_type, album_subtype) " +
        "VALUES (1343, 'new_test_uuid_1343', " + std::to_string(PhotoAlbumType::SOURCE) +
            + ", " + std::to_string(PhotoAlbumSubType::SOURCE_GENERIC) + ")",
    });
    AlbumInfo albumInfo;
    albumInfo.albumIdNew = 1343;
    albumInfo.uuid = "old_test_uuid_1343";
    std::vector<AlbumInfo> albumInfos = {albumInfo};
    restoreService->InsertAlbum(albumInfos, PhotoAlbumColumns::TABLE);
    std::string querySql = "SELECT unique_id FROM " + PhotoAlbumColumns::TABLE + " WHERE album_id = 1343";
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(restoreService->mediaLibraryRdb_, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query DB for verification";

    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string uniqueId;
        resultSet->GetString(0, uniqueId);
        EXPECT_EQ(uniqueId, "new_test_uuid_1343");
    } else {
        ASSERT_EQ(true, false) << "Failed unique_id did not prevailed.";
    }
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_prevail_album_unique_id_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_prevail_album_unique_id_test_002");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    ASSERT_NE(restoreService->mediaLibraryRdb_, nullptr);

    ExecuteSqls(restoreService->mediaLibraryRdb_, {
        "INSERT INTO " + PhotoAlbumColumns::TABLE +
        " (album_id, unique_id, album_type, album_subtype) " +
        "VALUES (1343, NULL, " + std::to_string(PhotoAlbumType::SOURCE) +
            + ", " + std::to_string(PhotoAlbumSubType::SOURCE_GENERIC) + ")",
    });
    AlbumInfo albumInfo;
    albumInfo.albumIdNew = 1343;
    albumInfo.uuid = "old_test_uuid_1343";
    std::vector<AlbumInfo> albumInfos = {albumInfo};
    restoreService->InsertAlbum(albumInfos, PhotoAlbumColumns::TABLE);
    std::string querySql = "SELECT unique_id FROM " + PhotoAlbumColumns::TABLE + " WHERE album_id = 1343";
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(restoreService->mediaLibraryRdb_, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query DB for verification";

    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string uniqueId;
        resultSet->GetString(0, uniqueId);
        EXPECT_EQ(uniqueId, "old_test_uuid_1343");
    } else {
        ASSERT_EQ(true, false) << "Failed unique_id did not prevailed.";
    }
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_prevail_album_unique_id_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_prevail_album_unique_id_test_003");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    ASSERT_NE(restoreService->mediaLibraryRdb_, nullptr);

    ExecuteSqls(restoreService->mediaLibraryRdb_, {
        "INSERT INTO " + PhotoAlbumColumns::TABLE +
        " (album_id, unique_id, album_type, album_subtype) " +
        "VALUES (1343, 'new_test_uuid_1343', " + std::to_string(PhotoAlbumType::SOURCE) +
            + ", " + std::to_string(PhotoAlbumSubType::SOURCE_GENERIC) + ")",
    });
    AlbumInfo albumInfo;
    albumInfo.albumIdNew = 1343;
    albumInfo.uuid = "old_test_uuid_1343";
    restoreService->UpdateAlbumOrderColumns(albumInfo, PhotoAlbumColumns::TABLE);
    std::string querySql = "SELECT unique_id FROM " + PhotoAlbumColumns::TABLE + " WHERE album_id = 1343";
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(restoreService->mediaLibraryRdb_, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query DB for verification";

    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string uniqueId;
        resultSet->GetString(0, uniqueId);
        EXPECT_EQ(uniqueId, "new_test_uuid_1343");
    } else {
        ASSERT_EQ(true, false) << "Failed unique_id did not prevailed.";
    }
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_insert_cloud_photo_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_insert_cloud_photo_test");
    FileInfo fileInfo;
    std::vector<FileInfo> fileInfos = {fileInfo};
    restoreService->InsertCloudPhoto(CLONE_RESTORE_ID, fileInfos, 0);
    EXPECT_EQ(restoreService->migrateCloudSuccessNumber_, 1);
    restoreService->migrateCloudSuccessNumber_ = 0;
    restoreService->migrateDatabaseNumber_ = 0;
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_photo_batch_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_photo_batch_test");
    restoreService->RestorePhotoBatch(0, 0);
    EXPECT_EQ(restoreService->migrateDatabaseNumber_, 0);
    restoreService->RestorePhotoBatch(0, 1);
    EXPECT_EQ(restoreService->migrateDatabaseNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_batch_for_cloud_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_batch_for_cloud_test");
    restoreService->RestoreBatchForCloud(0, 0);
    EXPECT_EQ(restoreService->migrateDatabaseNumber_, 0);
    restoreService->RestoreBatchForCloud(0, 1);
    EXPECT_EQ(restoreService->migrateDatabaseNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_move_asset_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_move_asset_test_001");
    FileInfo fileInfo;
    fileInfo.isRelatedToPhotoMap = 1;
    fileInfo.thumbnailReady = RESTORE_THUMBNAIL_READY_SUCCESS;
    int32_t ret = restoreService->MoveAsset(fileInfo);
    EXPECT_EQ(ret, E_FAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_move_asset_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_move_asset_test_002");
    FileInfo fileInfo;
    fileInfo.isRelatedToPhotoMap = 0;
    fileInfo.thumbnailReady = RESTORE_THUMBNAIL_READY_NO_THUMBNAIL;
    int32_t ret = restoreService->MoveAsset(fileInfo);
    EXPECT_EQ(ret, E_FAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_thumbnail_insert_value_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_thumbnail_insert_value_test_001");
    FileInfo fileInfo;
    NativeRdb::ValuesBucket values;
    restoreService->hasCloneThumbnailDir_ = false;
    restoreService->GetThumbnailInsertValue(fileInfo, values);
    int lcdVisitTime;
    ValueObject valueObject;
    values.GetObject(PhotoColumn::PHOTO_LCD_VISIT_TIME, valueObject);
    valueObject.GetInt(lcdVisitTime);
    EXPECT_EQ(lcdVisitTime, RESTORE_LCD_VISIT_TIME_NO_LCD);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_thumbnail_insert_value_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_thumbnail_insert_value_test_002");
    FileInfo fileInfo;
    NativeRdb::ValuesBucket values;
    restoreService->hasCloneThumbnailDir_ = true;
    restoreService->isInitKvstoreSuccess_ = false;
    restoreService->GetThumbnailInsertValue(fileInfo, values);
    int thumbnailReady;
    ValueObject valueObject;
    values.GetObject(PhotoColumn::PHOTO_THUMBNAIL_READY, valueObject);
    valueObject.GetInt(thumbnailReady);
    EXPECT_EQ(thumbnailReady, RESTORE_THUMBNAIL_READY_NO_THUMBNAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_thumbnail_insert_value_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_thumbnail_insert_value_test_003");
    FileInfo fileInfo;
    fileInfo.thumbnailReady = RESTORE_THUMBNAIL_READY_NO_THUMBNAIL;
    NativeRdb::ValuesBucket values;
    restoreService->hasCloneThumbnailDir_ = true;
    restoreService->isInitKvstoreSuccess_ = true;
    restoreService->GetThumbnailInsertValue(fileInfo, values);
    int thumbnailReady;
    ValueObject valueObject;
    values.GetObject(PhotoColumn::PHOTO_THUMBNAIL_READY, valueObject);
    valueObject.GetInt(thumbnailReady);
    EXPECT_EQ(thumbnailReady, RESTORE_THUMBNAIL_READY_NO_THUMBNAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_gallery_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_gallery_test");
    restoreService->RestoreGallery();
    EXPECT_EQ(restoreService->isSyncSwitchOn_, false);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_prepare_cloud_path_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_prepare_cloud_path_test");
    FileInfo fileInfo1;
    fileInfo1.relativePath = TEST_DIR_PATH;
    fileInfo1.isNew = true;
    fileInfo1.isRelatedToPhotoMap = 1;
    std::string tableName = TEST_DIR_PATH;
    bool ret = restoreService->PrepareCloudPath(tableName, fileInfo1);
    EXPECT_EQ(ret, false);

    FileInfo fileInfo2;
    fileInfo2.relativePath = TEST_DIR_PATH;
    fileInfo2.isNew = false;
    ret = restoreService->PrepareCloudPath(tableName, fileInfo2);
    EXPECT_EQ(ret, true);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_music_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_music_test");
    restoreService->RestoreMusic();
    EXPECT_EQ(restoreService->audioTotalNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_insert_audio_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_insert_audio_test");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    FileInfo fileInfo;
    fileInfo.filePath = TEST_DIR_PATH;
    std::vector<FileInfo> fileInfos = {fileInfo};
    restoreService->InsertAudio(fileInfos);
    EXPECT_EQ(restoreService->migrateAudioFileNumber_, 0);
    restoreService->mediaLibraryRdb_ = nullptr;
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_batch_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_batch_test");
    restoreService->RestorePhotoBatch(0, 0);
    restoreService->RestoreBatchForCloud(0, 0);
    EXPECT_EQ(restoreService->migrateDatabaseNumber_, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_insert_photo_related_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_insert_photo_related_test");
    FileInfo fileInfo;
    std::vector<FileInfo> fileInfos = {fileInfo};
    restoreService->InsertPhotoRelated(fileInfos, SourceType::PHOTOS);
    EXPECT_EQ(restoreService->migrateDatabaseMapNumber_, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_batch_update_file_info_data_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_batch_update_file_info_data_test");
    FileInfo fileInfo1, fileInfo2;
    fileInfo1.cloudPath = TEST_DIR_PATH;
    fileInfo1.orientation = TEST_ORIENTATION_ZERO;
    fileInfo2.cloudPath = TEST_DIR_PATH;
    fileInfo2.orientation = TEST_ORIENTATION_NINETY;
    std::vector<FileInfo> fileInfos = {fileInfo1, fileInfo2};
    CloudPhotoFileExistFlag resultExistFlag;
    unordered_map<string, CloudPhotoFileExistFlag> resultExistMap;
    resultExistFlag.isThmExist = true;
    resultExistFlag.isLcdExist = true;
    resultExistMap[TEST_DIR_PATH] = resultExistFlag;
    restoreService->BatchUpdateFileInfoData(fileInfos, resultExistMap);
    EXPECT_EQ(restoreService->CheckThumbReady(fileInfos[0], resultExistFlag), RESTORE_THUMBNAIL_READY_FAIL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_001");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_ZERO;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isThmExist = true;
    resultExistFlag.isLcdExist = true;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_ALL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_002");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_ZERO;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isThmExist = true;
    resultExistFlag.isLcdExist = false;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_NOT_LCD);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_003");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_ZERO;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isThmExist = false;
    resultExistFlag.isLcdExist = true;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_NOT_THUMB);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_004");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_ZERO;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isThmExist = false;
    resultExistFlag.isLcdExist = false;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_NOT_ALL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_005");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_NINETY;
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isExThmExist = true;
    resultExistFlag.isExLcdExist = true;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_ALL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_006");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_NINETY;
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isExThmExist = true;
    resultExistFlag.isExLcdExist = false;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_NOT_LCD);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_007");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_NINETY;
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isExThmExist = false;
    resultExistFlag.isExLcdExist = true;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_NOT_THUMB);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_check_thumb_status_test_008, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_check_thumb_status_test_008");
    FileInfo fileInfo;
    fileInfo.orientation = TEST_ORIENTATION_NINETY;
    CloudPhotoFileExistFlag resultExistFlag;
    resultExistFlag.isExThmExist = false;
    resultExistFlag.isExLcdExist = false;
    int32_t ret = restoreService->CheckThumbStatus(fileInfo, resultExistFlag);
    EXPECT_EQ(ret, RESTORE_THUMBNAIL_STATUS_NOT_ALL);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_start_backup_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_start_backup_test_001");
    bool ret = restoreService->BackupKvStore();
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP)));
    restoreService->errorCode_ = RestoreError::SUCCESS;
    restoreService->StartBackup();
    EXPECT_NE(restoreService->errorCode_, RestoreError::SUCCESS);
    EXPECT_EQ(ret, MediaPureFileUtils::IsFileExists(CLONE_KVDB_BACKUP_DIR));
}


HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_start_backup_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_start_backup_test_002");
    bool ret = restoreService->BackupKvStore();
    int64_t triggerTimeoutStartTime = MediaFileUtils::UTCTimeMilliSeconds() - \
                RESTORE_OR_BACKUP_WAIT_FORCE_RETAIN_CLOUD_MEDIA_TIMEOUT_MILLISECOND - TIMEOUT_DELTA;
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(triggerTimeoutStartTime)));
    restoreService->errorCode_ = RestoreError::SUCCESS;
    restoreService->StartBackup();
    EXPECT_NE(restoreService->errorCode_, RestoreError::SUCCESS);
    EXPECT_EQ(ret, MediaPureFileUtils::IsFileExists(CLONE_KVDB_BACKUP_DIR));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_start_backup_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_start_backup_test_003");
    bool ret = restoreService->BackupKvStore();
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaLibraryRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP)));
    restoreService->errorCode_ = RestoreError::SUCCESS;
    restoreService->StartBackup();
    EXPECT_NE(restoreService->errorCode_, RestoreError::SUCCESS);
    EXPECT_EQ(ret, MediaPureFileUtils::IsFileExists(CLONE_KVDB_BACKUP_DIR));
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_start_backup_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_start_backup_test_004");
    bool ret = restoreService->BackupKvStore();
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE, ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaLibraryRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, std::to_string(DEFAULT_TIME_STAMP)));
    restoreService->errorCode_ = RestoreError::SUCCESS;
    restoreService->StartBackup();
    EXPECT_EQ(restoreService->errorCode_, RestoreError::SUCCESS);
    EXPECT_EQ(ret, MediaPureFileUtils::IsFileExists(CLONE_KVDB_BACKUP_DIR));
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_test_geo_knowledge_clone_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_test_geo_knowledge_clone_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_KNOWLEDGE_TABLE, VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();

    cloneRestoreService->RestoreAnalysisGeo();
    int32_t count = GetCountByWhereClause(GEO_KNOWLEDGE_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(count, 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_test_geo_knowledge_clone_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_test_geo_knowledge_clone_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_test_geo_knowledge_clone_test_002");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_KNOWLEDGE_TABLE, VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    InitPhotoInfoMap(cloneRestoreService, FILE_INFO_NEW_ID);

    cloneRestoreService->RestoreAnalysisGeo();
    int32_t count = GetCountByWhereClause(GEO_KNOWLEDGE_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(count, 1);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_test_geo_knowledge_clone_test_002");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_test_geo_knowledge_clone_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_test_geo_knowledge_clone_test_003");
    CloneSource cloneSource;
    vector<string> tableList;
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    InitPhotoInfoMap(cloneRestoreService, FILE_INFO_NEW_ID);

    cloneRestoreService->RestoreAnalysisGeo();
    int32_t count = GetCountByWhereClause(GEO_KNOWLEDGE_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(count, 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_test_geo_knowledge_clone_test_003");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_test_geo_knowledge_clone_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_test_geo_knowledge_clone_test_004");
    CloneSource cloneSource;
    vector<string> tableList = { GEO_KNOWLEDGE_TABLE, VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    cloneRestoreService->mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneRestoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    InitPhotoInfoMap(cloneRestoreService, FILE_INFO_NEW_ID);

    cloneRestoreService->RestoreAnalysisGeo();
    int32_t countBefore = GetCountByWhereClause(GEO_KNOWLEDGE_TABLE, g_rdbStore->GetRaw());
    cloneRestoreService->RestoreAnalysisGeo();
    int32_t countAfter = GetCountByWhereClause(GEO_KNOWLEDGE_TABLE, g_rdbStore->GetRaw());
    EXPECT_EQ(countBefore, countAfter);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_test_geo_knowledge_clone_test_004");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_001");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.filePath = "/storage/media/100/local/test/test.jpg";
    bool isDynamic = othersClone->IsIosMovingPhotoVideo(fileInfo, I_PHONE_CLONE_RESTORE);
    EXPECT_FALSE(isDynamic);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_002");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.filePath = "/storage/media/100/local/test/test_DYNAMIC.jpg";
    othersClone->IsIosMovingPhotoVideo(fileInfo, I_PHONE_CLONE_RESTORE);
    EXPECT_EQ(fileInfo.subtype, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_003");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(I_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"iosDeviceType\",\"detail\":\"test\"}]}");
    FileInfo fileInfo;
    fileInfo.filePath = "/storage/media/100/local/test/test_DYNAMIC.MOV";
    othersClone->IsIosMovingPhotoVideo(fileInfo, I_PHONE_CLONE_RESTORE);
    EXPECT_EQ(fileInfo.otherSubtype, I_PHONE_DYNAMIC_VIDEO_TYPE);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_004");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"otherDeviceType\",\"detail\":\"test\"}]}");
    const std::string testDir = "/data/test/others_clone_dynamic_ut";
    const std::string imagePath = testDir + "/test_DYNAMIC.jpg";
    const std::string videoPath = testDir + "/test_DYNAMIC.mp4";
    MediaPureFileUtils::CreateDirectory(testDir);
    {
        std::ofstream imageFile(imagePath, std::ios::binary);
        imageFile << "img";
    }
    {
        std::ofstream videoFile(videoPath, std::ios::binary);
        videoFile << "video";
    }
    FileInfo fileInfo;
    fileInfo.filePath = imagePath;
    bool isDynamicVideo = othersClone->IsIosMovingPhotoVideo(fileInfo, OTHERS_PHONE_CLONE_RESTORE);
    EXPECT_FALSE(isDynamicVideo);
    EXPECT_EQ(fileInfo.subtype, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    (void)MediaFileUtils::DeleteFile(imagePath);
    (void)MediaFileUtils::DeleteFile(videoPath);
    (void)MediaFileUtils::DeleteDir(testDir);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_IsIosMovingPhotoVideo_test_005");
    unique_ptr<OthersCloneRestore> othersClone = std::make_unique<OthersCloneRestore>(OTHERS_PHONE_CLONE_RESTORE,
        "", "{\"type\":\"unicast\",\"details\":[{\"type\":\"otherDeviceType\",\"detail\":\"test\"}]}");
    const std::string testDir = "/data/test/others_clone_dynamic_ut";
    const std::string imagePath = testDir + "/test_DYNAMIC.jpg";
    const std::string videoPath = testDir + "/test_DYNAMIC.mp4";
    MediaPureFileUtils::CreateDirectory(testDir);
    {
        std::ofstream imageFile(imagePath, std::ios::binary);
        imageFile << "img";
    }
    {
        std::ofstream videoFile(videoPath, std::ios::binary);
        videoFile << "video";
    }
    FileInfo fileInfo;
    fileInfo.filePath = videoPath;
    bool isDynamicVideo = othersClone->IsIosMovingPhotoVideo(fileInfo, OTHERS_PHONE_CLONE_RESTORE);
    EXPECT_TRUE(isDynamicVideo);
    EXPECT_EQ(fileInfo.otherSubtype, OTHER_DYNAMIC_VIDEO_TYPE);
    (void)MediaFileUtils::DeleteFile(imagePath);
    (void)MediaFileUtils::DeleteFile(videoPath);
    (void)MediaFileUtils::DeleteDir(testDir);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clean_dirty_files_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clean_dirty_files_test_001");
    PhotosDao::PhotosRowData dirtyFileNotLocal;
    dirtyFileNotLocal.position = static_cast<int32_t>(PhotoPositionType::CLOUD);

    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(UPGRADE_RESTORE_ID, "", g_rdbStore->GetRaw());
    int32_t count = photosDataHandler_.CleanDirtyFiles({ dirtyFileNotLocal });
    EXPECT_EQ(photosDataHandler_.setVisibleFiles_.size(), EXPECTED_COUNT_0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clean_dirty_files_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clean_dirty_files_test_002");
    PhotosDao::PhotosRowData dirtyFileNotExist;
    dirtyFileNotExist.data = "";
    dirtyFileNotExist.position = static_cast<int32_t>(PhotoPositionType::LOCAL);

    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(UPGRADE_RESTORE_ID, "", g_rdbStore->GetRaw());
    int32_t count = photosDataHandler_.CleanDirtyFiles({ dirtyFileNotExist });
    EXPECT_EQ(photosDataHandler_.setVisibleFiles_.size(), EXPECTED_COUNT_0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clean_dirty_files_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clean_dirty_files_test_003");
    PhotosDao::PhotosRowData dirtyFileNotSameSize;
    dirtyFileNotSameSize.data = DIRTY_FILE_PATH;
    dirtyFileNotSameSize.position = static_cast<int32_t>(PhotoPositionType::LOCAL);

    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(UPGRADE_RESTORE_ID, "", g_rdbStore->GetRaw());
    int32_t count = photosDataHandler_.CleanDirtyFiles({ dirtyFileNotSameSize });
    EXPECT_EQ(photosDataHandler_.setVisibleFiles_.size(), EXPECTED_COUNT_0);
}

void ClearPhotosData()
{
    MEDIA_INFO_LOG("Start clear Photos data");
    ExecuteSqls(g_rdbStore->GetRaw(), { "DELETE FROM Photos" });
}

void InsertDirtyFile(const std::string &path)
{
    ClearPhotosData();
    const std::string INSERT_SQL = "INSERT INTO Photos (file_id, data, sync_status) VALUES (?, ?, -1)";
    int32_t errCode = g_rdbStore->GetRaw()->ExecuteSql(INSERT_SQL, { DIRTY_FILE_ID, path });
    ASSERT_EQ(errCode, E_OK);
}

void QueryDirtyFileCount(int32_t &result)
{
    const std::string QUERY_SQL = "SELECT count(1) FROM Photos WHERE file_id = " + DIRTY_FILE_ID;
    QueryInt(g_rdbStore->GetRaw(), QUERY_SQL, "count(1)", result);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_set_visible_files_in_db_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_set_visible_files_in_db_test_001");
    InsertDirtyFile("path_with_invalid_prefix");

    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(UPGRADE_RESTORE_ID, "", g_rdbStore->GetRaw());
    photosDataHandler_.setVisibleFiles_.emplace_back(DIRTY_FILE_ID);
    int32_t count = photosDataHandler_.SetVisibleFilesInDb();
    EXPECT_EQ(count, 1);
    int32_t visibleResult = INVALID_COUNT;
    QueryDirtyFileCount(visibleResult);
    EXPECT_EQ(visibleResult, 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_delete_dirty_files_in_db_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_delete_dirty_files_in_db_test_001");
    InsertDirtyFile("path_with_invalid_prefix");

    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(UPGRADE_RESTORE_ID, "", g_rdbStore->GetRaw());
    photosDataHandler_.HandleDirtyFiles(true);

    int32_t result = INVALID_COUNT;
    QueryDirtyFileCount(result);
    EXPECT_EQ(result, 0);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_delete_dirty_files_in_db_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_delete_dirty_files_in_db_test_002");
    InsertDirtyFile("path_with_invalid_prefix");

    PhotosDataHandler photosDataHandler_;
    photosDataHandler_.OnStart(UPGRADE_RESTORE_ID, "", g_rdbStore->GetRaw());
    photosDataHandler_.HandleDirtyFiles(false);

    int32_t result = INVALID_COUNT;
    QueryDirtyFileCount(result);
    EXPECT_EQ(result, 1);
}

void MediaLibraryBackupCloneTest::InsertSampleSearchIndexData(const std::shared_ptr<NativeRdb::RdbStore>& db,
    int32_t fileId, const std::string& data, const std::string& displayName, double latitude, double longitude,
    int64_t dateModified, int32_t photoStatus, int32_t cvStatus, int32_t geoStatus, int32_t version,
    const std::string& systemLanguage)
{
    ValuesBucket values;
    values.PutInt(SEARCH_IDX_COL_FILE_ID, fileId);
    values.PutString(SEARCH_IDX_COL_DATA, data);
    values.PutString(SEARCH_IDX_COL_DISPLAY_NAME, displayName);
    values.PutDouble(SEARCH_IDX_COL_LATITUDE, latitude);
    values.PutDouble(SEARCH_IDX_COL_LONGITUDE, longitude);
    values.PutLong(SEARCH_IDX_COL_DATE_MODIFIED, dateModified);
    values.PutInt(SEARCH_IDX_COL_PHOTO_STATUS, photoStatus);
    values.PutInt(SEARCH_IDX_COL_CV_STATUS, cvStatus);
    values.PutInt(SEARCH_IDX_COL_GEO_STATUS, geoStatus);
    values.PutInt(SEARCH_IDX_COL_VERSION, version);
    values.PutString(SEARCH_IDX_COL_SYSTEM_LANGUAGE, systemLanguage);

    int64_t rowId;
    int ret = db->Insert(rowId, ANALYSIS_SEARCH_INDEX_TABLE, values);
    ASSERT_EQ(ret, NativeRdb::E_OK);
    MEDIA_INFO_LOG("Inserted sample search index data: fileId=%{public}d", fileId);
}

void MediaLibraryBackupCloneTest::VerifySearchIndexRestore(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    const std::unordered_map<int32_t, PhotoInfo>& photoInfoMap)
{
    if (!destRdb) {
        MEDIA_ERR_LOG("Destination RDB store is null for verification");
        return;
    }

    std::string querySql = "SELECT " + SEARCH_IDX_COL_FILE_ID + ", " + SEARCH_IDX_COL_ID +
                           " FROM " + ANALYSIS_SEARCH_INDEX_TABLE;
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(destRdb, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query destination DB for verification";

    std::unordered_map<int32_t, int> fileIdCounts;
    std::unordered_map<int32_t, std::vector<int64_t>> fileIdToIds;

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t fileId = 0;
        int64_t id = 0;
        if (resultSet->GetInt(0, fileId) == NativeRdb::E_OK && resultSet->GetLong(1, id) == NativeRdb::E_OK) {
            fileIdCounts[fileId]++;
            fileIdToIds[fileId].push_back(id);
            MEDIA_DEBUG_LOG("Verify: Found entry fileId: %{public}d, id: %{public}" PRId64, fileId, id);
        }
    }
    resultSet->Close();

    for (const auto& pair : fileIdCounts) {
        int32_t fileId = pair.first;
        bool foundInMap = false;
        for (const auto& mapPair : photoInfoMap) {
            if (mapPair.second.fileIdNew == fileId) {
                foundInMap = true;
                break;
            }
        }
        ASSERT_TRUE(foundInMap) << "Unexpected fileId " << fileId << " found in destination DB";
    }
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_search_index_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_search_index_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { ANALYSIS_SEARCH_INDEX_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");

    int32_t destInitialFileId = 500;
    InsertSampleSearchIndexData(g_rdbStore->GetRaw(), destInitialFileId,
        "initial dest data", "Initial Dest Photo.jpg",
        10.0, 20.0, 1600000000000, 0, 0, 0, 1, "en");

    int64_t maxSearchId = BackupDatabaseUtils::QueryMaxId(g_rdbStore->GetRaw(),
        ANALYSIS_SEARCH_INDEX_TABLE, SEARCH_IDX_COL_ID);
    MEDIA_INFO_LOG("Calculated maxSearchId_ from destination DB: %{public}" PRId64, maxSearchId);
    ASSERT_GE(maxSearchId, 1) << "maxSearchId_ should be at least 1 after inserting initial data";

    int32_t sourceOldFileId1 = 101;
    int32_t sourceOldFileId2 = 102;
    int32_t sourceOldFileId3 = 103;
    int32_t sourceOldFileId4 = 104;

    InsertSampleSearchIndexData(cloneSource.cloneStorePtr_, sourceOldFileId1,
        "source data 1", "Source Photo 1.jpg",
        34.0522, -118.2437, 1678886400000, 1, 2, 1, 1, "en");
    InsertSampleSearchIndexData(cloneSource.cloneStorePtr_, sourceOldFileId2,
        "source data 2", "Source Photo 2.jpg",
        40.7128, -74.0060, 1678886401000, 0, 1, 0, 1, "zh");
    InsertSampleSearchIndexData(cloneSource.cloneStorePtr_, sourceOldFileId3,
        "source data 3 (new)", "Source Photo 3.jpg",
        41.0, -75.0, 1678886402000, 0, 0, 0, 1, "fr");
    InsertSampleSearchIndexData(cloneSource.cloneStorePtr_, sourceOldFileId4,
        "source data 4 (maps to initial dest)", "Source Photo 4.jpg",
        10.0, 20.0, 1678886403000, 0, 0, 0, 1, "es");

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t newFileId1 = 601;
    int32_t newFileId2 = 602;
    int32_t newFileId3 = 603;
    int32_t newFileId4 = destInitialFileId;

    photoInfoMap[sourceOldFileId1] = {.fileIdNew = newFileId1 };
    photoInfoMap[sourceOldFileId2] = {.fileIdNew = newFileId2 };
    photoInfoMap[sourceOldFileId3] = {.fileIdNew = newFileId3 };
    photoInfoMap[sourceOldFileId4] = {.fileIdNew = newFileId4 };

    SearchIndexClone searchIndexClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap, maxSearchId);
    bool cloneSuccess = searchIndexClone.Clone();
    ASSERT_TRUE(cloneSuccess) << "SearchIndexClone::Clone failed";
    VerifySearchIndexRestore(g_rdbStore->GetRaw(), photoInfoMap);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_search_index_test_001");
}

void MediaLibraryBackupCloneTest::VerifyBeautyScoreRestore(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    const std::unordered_map<int32_t, OHOS::Media::PhotoInfo>& photoInfoMap)
{
    if (!destRdb) {
        MEDIA_ERR_LOG("Destination RDB store is null for verification");
        return;
    }

    std::string querySql = "SELECT " + BEAUTY_SCORE_COL_AESTHETICS_VERSION +
                           " FROM " + ANALYSIS_BEAUTY_SCORE_TABLE;
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(destRdb, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query destination DB for beauty score verification";

    int32_t aestheticsVersionIdx = -1;
    int32_t rowCount = 0;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        rowCount++;
        std::string aestheticsVersionVal;
        resultSet->GetColumnIndex(BEAUTY_SCORE_COL_AESTHETICS_VERSION, aestheticsVersionIdx);
        ASSERT_NE(aestheticsVersionIdx, -1) << "Column " << BEAUTY_SCORE_COL_AESTHETICS_VERSION <<
            " not found in result set.";
        resultSet->GetString(aestheticsVersionIdx, aestheticsVersionVal);
        ASSERT_EQ(aestheticsVersionVal, "v1.1")
            << "Aesthetics version mismatch for row " << rowCount
            << ": expected 'v1.1', got '" << aestheticsVersionVal << "'";
    }
    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_beauty_score_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_beauty_score_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { ANALYSIS_BEAUTY_SCORE_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 10112;
    int32_t newFileId = 60005;
    photoInfoMap[sourceOldFileId] = { .fileIdNew = newFileId };

    std::unordered_map<int32_t, uint32_t> scoreMaskMap;
    BeautyScoreClone beautyScoreClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap, 0, &scoreMaskMap);
    bool cloneSuccess = beautyScoreClone.CloneBeautyScoreInfo();
    ASSERT_TRUE(cloneSuccess) << "BeautyScoreClone::CloneBeautyScoreInfo failed";

    VerifyBeautyScoreRestore(g_rdbStore->GetRaw(), photoInfoMap);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_beauty_score_test_001");
}

static void VerifyVideoFaceRestore(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    const std::unordered_map<int32_t, OHOS::Media::PhotoInfo>& photoInfoMap)
{
    if (!destRdb) {
        MEDIA_ERR_LOG("Destination RDB store is null for verification");
        return;
    }

    std::string querySql = "SELECT * FROM " + ANALYSIS_VIDEO_FACE_TABLE;
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(destRdb, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query destination DB for video face verification";

    std::unordered_map<int32_t, std::vector<VideoFaceTbl>> destVideoFaces;
    int32_t fileIdIdx = -1;

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        VideoFaceTbl face;
        int32_t currentFileId = -1;
        resultSet->GetColumnIndex(VIDEO_FACE_COL_FILE_ID, fileIdIdx);
        if (fileIdIdx != -1) {
            resultSet->GetInt(fileIdIdx, currentFileId);
            face.file_id = currentFileId;
        }

        if (currentFileId != -1) {
            destVideoFaces[currentFileId].push_back(face);
        }
    }
    resultSet->Close();

    ASSERT_GE(destVideoFaces.size(), photoInfoMap.size())
        << "The number of file IDs with video faces does not match the expected count.";

    for (const auto& pair : photoInfoMap) {
        int32_t sourceOldFileId = pair.first;
        int32_t newFileId = pair.second.fileIdNew;

        auto it = destVideoFaces.find(newFileId);
        ASSERT_TRUE(it != destVideoFaces.end()) << "Expected new fileId " << newFileId
                                                  << " not found in destination video face table.";
        ASSERT_FALSE(it->second.empty()) << "No video faces found for new fileId " << newFileId;
    }
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_video_face_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_video_face_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { ANALYSIS_VIDEO_FACE_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 10111;
    int32_t newFileId = 60005;
    photoInfoMap[sourceOldFileId] = { .fileIdNew = newFileId };

    VideoFaceClone videoFaceClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap);
    bool cloneSuccess = videoFaceClone.CloneVideoFaceInfo();
    ASSERT_TRUE(cloneSuccess) << "VideoFaceClone::CloneVideoFaceInfo failed";

    VerifyVideoFaceRestore(g_rdbStore->GetRaw(), photoInfoMap);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_video_face_test_001");
}

static void VerifyVideoTotalRestore(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    int32_t expectFileId, int32_t expectFace, int32_t expectLabel, int32_t expectStatus)
{
    if (!destRdb) {
        MEDIA_ERR_LOG("Destination RDB store is null for verification");
        return;
    }

    std::string querySql = "SELECT * FROM " + VISION_VIDEO_TOTAL_TABLE + " WHERE file_id = "
        + std::to_string(expectFileId);
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(destRdb, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query destination DB for video face verification";

    std::unordered_map<int32_t, std::vector<VideoFaceTbl>> destVideoFaces;
    int32_t index = -1;
    int32_t currentFileid = -1;
    int32_t currentFace = -1;
    int32_t currentLabel = -1;
    int32_t currentStatus;
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        resultSet->GetColumnIndex("file_id", index);
        resultSet->GetInt(index, currentFileid);
        resultSet->GetColumnIndex("face", index);
        resultSet->GetInt(index, currentFace);
        resultSet->GetColumnIndex("label", index);
        resultSet->GetInt(index, currentLabel);
        resultSet->GetColumnIndex("status", index);
        resultSet->GetInt(index, currentStatus);
    }
    EXPECT_EQ(currentFileid, expectFileId);
    EXPECT_EQ(currentFace, expectFace);
    EXPECT_EQ(currentLabel, expectLabel);
    EXPECT_EQ(currentStatus, expectStatus);

    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_video_face_test_002, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_video_face_test_002");
    CloneSource cloneSource;
    vector<string> tableList = { ANALYSIS_VIDEO_FACE_TABLE, PhotoColumn::PHOTOS_TABLE, VISION_TOTAL_TABLE,
        ANALYSIS_VIDEO_TOTAL_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 101;
    int32_t newFileId = 11;
    photoInfoMap[sourceOldFileId] = { .fileIdNew = newFileId };

    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "DROP TABLE IF EXISTS tab_analysis_video_total;",
        CREATE_TAB_ANALYSIS_VIDEO_TOTAL,
        "DROP TABLE IF EXISTS tab_analysis_video_face;",
        CREATE_VIDEO_FACE_TBL,
     });

    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "INSERT OR REPLACE INTO Photos (file_id, media_type) VALUES (101,2);",
        "INSERT OR REPLACE INTO tab_analysis_video_total (file_id, status, label, face) VALUES (101,1,2,3);",
        "INSERT OR REPLACE INTO tab_analysis_video_face (file_id, face_id) VALUES (101, 3);",
    });

    MEDIA_INFO_LOG("Start executesql distance");

    ExecuteSqls(g_rdbStore->GetRaw(), {
        "INSERT OR REPLACE INTO tab_analysis_video_total (file_id, status, label, face) VALUES (10,1,2,3);",
        "INSERT OR REPLACE INTO tab_analysis_video_total (file_id, status, label, face) VALUES (11,0,0,3);",
    });

    VideoFaceClone videoFaceClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap);
    bool cloneSuccess = videoFaceClone.CloneVideoFaceInfo();
    ASSERT_TRUE(cloneSuccess) << "VideoFaceClone::CloneVideoFaceInfo failed";
    VerifyVideoTotalRestore(g_rdbStore->GetRaw(), 10, 0, 2, 0);
    VerifyVideoTotalRestore(g_rdbStore->GetRaw(), 11, 3, 0, 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_video_face_test_002");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_analysis_data_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_analysis_data_test_001");
    CloneSource cloneSource;
    vector<std::string> tableList = { SEGMENTATION_ANALYSIS_TABLE, VISION_TOTAL_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::shared_ptr<CloneRestoreAnalysisData> cloneAnalysisData = make_shared<CloneRestoreAnalysisData>();
    cloneAnalysisData->Init(CLONE_RESTORE_ID, TASK_ID, cloneSource.cloneStorePtr_, g_rdbStore->GetRaw());
    cloneAnalysisData->table_ = SEGMENTATION_ANALYSIS_TABLE;
    std::unordered_set<std::string> excludedColumns = {"id", "file_id"};
    auto commonColumns = cloneAnalysisData->GetTableCommonColumns(excludedColumns);
    EXPECT_EQ(commonColumns.size(), SEGMENTATION_TABLE_SIZE - excludedColumns.size());
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_analysis_data_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_analysis_data_test_002");
    CloneSource cloneSource;
    vector<std::string> tableList = { SEGMENTATION_ANALYSIS_TABLE, VISION_TOTAL_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    std::shared_ptr<CloneRestoreAnalysisData> cloneAnalysisData = make_shared<CloneRestoreAnalysisData>();
    cloneAnalysisData->Init(CLONE_RESTORE_ID, TASK_ID, cloneSource.cloneStorePtr_, g_rdbStore->GetRaw());
    cloneAnalysisData->table_ = SEGMENTATION_ANALYSIS_TABLE;

    cloneSource.Insert(tableList);
    std::unordered_map<int32_t, PhotoInfo> photoInfoMap;
    PhotoInfo photoInfo;
    photoInfoMap[1] = photoInfo;
    cloneAnalysisData->cloneRestoreAnalysisTotal_.mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneAnalysisData->cloneRestoreAnalysisTotal_.types_ = { SEGMENTATION_TYPE };
    cloneAnalysisData->cloneRestoreAnalysisTotal_.lastId_ = 0;
    cloneAnalysisData->cloneRestoreAnalysisTotal_.pageSize_ = 200;

    cloneAnalysisData->cloneRestoreAnalysisTotal_.GetInfos(photoInfoMap);
    cloneAnalysisData->GetAnalysisDataInfo();
    EXPECT_EQ(cloneAnalysisData->analysisDataInfos_.size(), 0);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_analysis_data_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_analysis_data_test_003");
    CloneSource cloneSource;
    vector<std::string> tableList = { SEGMENTATION_ANALYSIS_TABLE, VISION_TOTAL_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    std::shared_ptr<CloneRestoreAnalysisData> cloneAnalysisData = make_shared<CloneRestoreAnalysisData>();
    cloneAnalysisData->Init(CLONE_RESTORE_ID, TASK_ID, cloneSource.cloneStorePtr_, g_rdbStore->GetRaw());
    cloneAnalysisData->table_ = SEGMENTATION_ANALYSIS_TABLE;

    cloneSource.Insert(tableList);
    std::unordered_map<int32_t, PhotoInfo> photoInfoMap;
    PhotoInfo photoInfo;
    photoInfoMap[1] = photoInfo;
    cloneAnalysisData->cloneRestoreAnalysisTotal_.mediaRdb_ = cloneSource.cloneStorePtr_;
    cloneAnalysisData->cloneRestoreAnalysisTotal_.types_ = { SEGMENTATION_TYPE };
    cloneAnalysisData->cloneRestoreAnalysisTotal_.lastId_ = 0;
    cloneAnalysisData->cloneRestoreAnalysisTotal_.pageSize_ = 200;

    cloneAnalysisData->cloneRestoreAnalysisTotal_.GetInfos(photoInfoMap);
    cloneAnalysisData->GetAnalysisDataInfo();
    std::unordered_set<int32_t> existingFileIds = cloneAnalysisData->GetExistingFileIds();
    EXPECT_EQ(existingFileIds.size(), 0);
    cloneAnalysisData->RemoveDuplicateInfos(existingFileIds);
    EXPECT_EQ(cloneAnalysisData->analysisDataInfos_.size(), 0);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_analysis_data_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_analysis_data_test_004");
    CloneSource cloneSource;
    vector<std::string> tableList = { SEGMENTATION_ANALYSIS_TABLE, VISION_TOTAL_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    std::shared_ptr<CloneRestoreAnalysisData> cloneAnalysisData = make_shared<CloneRestoreAnalysisData>();
    cloneAnalysisData->Init(CLONE_RESTORE_ID, TASK_ID, cloneSource.cloneStorePtr_, g_rdbStore->GetRaw());
    cloneAnalysisData->table_ = SEGMENTATION_ANALYSIS_TABLE;

    cloneSource.Insert(tableList);
    std::unordered_map<int32_t, PhotoInfo> photoInfoMap;
    PhotoInfo photoInfo;
    photoInfoMap[1] = photoInfo;
    std::unordered_set<std::string> excludedColumns = {"id", "file_id"};

    cloneAnalysisData->CloneAnalysisData(SEGMENTATION_ANALYSIS_TABLE, { SEGMENTATION_TYPE }, photoInfoMap,
        excludedColumns);
    EXPECT_EQ(cloneAnalysisData->successCnt_, 1);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_insert_value_from_val_map_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_insert_value_from_val_map_test_001");
    FileInfo fileInfo;
    fileInfo.valMap[PhotoColumn::PHOTO_EDIT_TIME] = int64_t(123456789);
    fileInfo.valMap[PhotoColumn::MEDIA_DATE_TAKEN] = int64_t(987654321);
    fileInfo.valMap[MediaColumn::MEDIA_MIME_TYPE] = string("image/jpeg");
    fileInfo.valMap[PhotoColumn::PHOTO_SHOOTING_MODE] = string("-1");
    fileInfo.valMap[PhotoColumn::PHOTO_SHOOTING_MODE_TAG] = string("23");
    NativeRdb::ValuesBucket values;
    restoreService->GetInsertValueFromValMap(fileInfo, values);
    string shootingMode;
    ValueObject valueObject;
    if (values.GetObject(PhotoColumn::PHOTO_SHOOTING_MODE, valueObject)) {
        valueObject.GetString(shootingMode);
    }
    EXPECT_EQ(shootingMode, "1");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_insert_value_from_val_map_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_insert_value_from_val_map_test_001");
    FileInfo fileInfo;
    fileInfo.valMap[PhotoColumn::PHOTO_EDIT_TIME] = int64_t(123456789);
    fileInfo.valMap[PhotoColumn::MEDIA_DATE_TAKEN] = int64_t(987654321);
    fileInfo.valMap[MediaColumn::MEDIA_MIME_TYPE] = string("image/jpeg");
    fileInfo.valMap[PhotoColumn::PHOTO_SHOOTING_MODE] = string("-1");
    NativeRdb::ValuesBucket values;
    restoreService->GetInsertValueFromValMap(fileInfo, values);
    string shootingMode;
    ValueObject valueObject;
    if (values.GetObject(PhotoColumn::PHOTO_SHOOTING_MODE, valueObject)) {
        valueObject.GetString(shootingMode);
    }
    EXPECT_EQ(shootingMode, "");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_wait_device_exit_timeout_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialib_backup_wait_south_device_exit_timeout_test_001");
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, "0"));
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    EXPECT_FALSE(cloneRestoreService->WaitSouthDeviceExitTimeout());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_wait_device_exit_timeout_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialib_backup_wait_south_device_exit_timeout_test_002");
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY,
        std::to_string(MediaFileUtils::UTCTimeMilliSeconds())));
    std::thread t([&]() -> void {
        EXPECT_FALSE(cloneRestoreService->WaitSouthDeviceExitTimeout());
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    EXPECT_TRUE(OHOS::system::SetParameter(CLOUDSYNC_SWITCH_STATUS_KEY, "0"));
    t.join();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_set_parameter_for_backup_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialib_backup_set_parameter_for_backup_test_001");
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    EXPECT_TRUE(OHOS::system::SetParameter(BACKUP_FLAG, std::to_string(DEFAULT_TIME_STAMP)));
    cloneRestoreService->SetParameterForBackup();
    EXPECT_TRUE(OHOS::system::GetIntParameter(BACKUP_FLAG, DEFAULT_TIME_STAMP) != DEFAULT_TIME_STAMP);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_stop_parameter_for_backup_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialib_backup_set_parameter_for_backup_test_001");
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    EXPECT_TRUE(OHOS::system::SetParameter(BACKUP_FLAG, std::to_string(MediaFileUtils::UTCTimeSeconds())));
    cloneRestoreService->StopParameterForBackup();
    EXPECT_EQ(OHOS::system::GetIntParameter(BACKUP_FLAG, DEFAULT_TIME_STAMP), DEFAULT_TIME_STAMP);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_backup_errinfo_json_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_backup_errinfo_json_test_001");
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    ASSERT_NE(cloneRestoreService.get(), nullptr);
    cloneRestoreService->errorCode_ = RestoreError::SUCCESS;
    cloneRestoreService->errorInfo_ = "ERRORINFO";
    auto errorInfoJson = cloneRestoreService->GetBackupErrorInfoJson();
    EXPECT_EQ(errorInfoJson[STAT_KEY_ERROR_CODE], "0");

    cloneRestoreService->errorCode_ = RestoreError::RETAIN_FORCE_TIMEOUT;
    errorInfoJson = cloneRestoreService->GetBackupErrorInfoJson();
    EXPECT_EQ(errorInfoJson[STAT_KEY_ERROR_CODE], "13500099");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_release_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_release_001");
    unique_ptr<CloneRestore> cloneRestoreService = make_unique<CloneRestore>();
    ASSERT_NE(cloneRestoreService.get(), nullptr);
    cloneRestoreService->SetErrorCode(RestoreError::INIT_FAILED);
    cloneRestoreService->Release(ReleaseScene::BACKUP);
    EXPECT_EQ(cloneRestoreService->errorCode_, static_cast<int32_t>(RestoreError::INIT_FAILED));
    EXPECT_EQ(cloneRestoreService->errorInfo_, "RESTORE_INIT_FAILED");
    cloneRestoreService->Release(ReleaseScene::RESTORE);
    EXPECT_EQ(cloneRestoreService->errorCode_, static_cast<int32_t>(RestoreError::INIT_FAILED));
    EXPECT_EQ(cloneRestoreService->errorInfo_, "RESTORE_INIT_FAILED");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_query_old_no_face_status_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_query_old_no_face_status_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    auto oldRdbStore = cloneSource.cloneStorePtr_;
    ASSERT_NE(oldRdbStore, nullptr);

    ExecuteSqls(oldRdbStore, {
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (101, -1)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (102, -2)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (103, 0)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (104, -3)"
    });

    vector<int32_t> oldFileIds = {101, 102, 103, 104, 105};

    auto result = BackupDatabaseUtils::QueryOldNoFaceStatus(oldRdbStore, oldFileIds);

    EXPECT_EQ(result.size(), 3);
    EXPECT_EQ(result[101], -1);
    EXPECT_EQ(result[102], -2);
    EXPECT_EQ(result[104], -3);
    EXPECT_EQ(result.count(103), 0);
    EXPECT_EQ(result.count(105), 0);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_query_old_no_face_status_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_query_old_no_face_status_test_002");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    auto oldRdbStore = cloneSource.cloneStorePtr_;
    ASSERT_NE(oldRdbStore, nullptr);

    vector<int32_t> oldFileIds = {};

    auto result = BackupDatabaseUtils::QueryOldNoFaceStatus(oldRdbStore, oldFileIds);

    EXPECT_TRUE(result.empty());

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_update_new_no_face_status_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_update_new_no_face_status_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    auto oldRdbStore = cloneSource.cloneStorePtr_;
    auto newRdbStore = g_rdbStore->GetRaw();
    ASSERT_NE(oldRdbStore, nullptr);
    ASSERT_NE(newRdbStore, nullptr);

    ExecuteSqls(oldRdbStore, {
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (101, -1)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (102, -2)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (103, 0)"
    });

    ExecuteSqls(newRdbStore, {
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (201, 5)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (202, 6)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (203, 7)"
    });

    unordered_map<int32_t, int32_t> oldFileIdToFaceMap = {
        {101, -1},
        {102, -2},
        {104, -4}
    };

    vector<FileIdPair> fileIdPair = {
        {101, 201},
        {102, 202},
        {103, 203},
        {104, 204}
    };

    BackupDatabaseUtils::UpdateNewNoFaceStatus(newRdbStore, oldFileIdToFaceMap, fileIdPair);

    auto verifyFaceValue = [&](int32_t fileId, int32_t expectedFace) {
        string querySql = "SELECT face FROM " + VISION_TOTAL_TABLE + " WHERE file_id = " + to_string(fileId);
        auto resultSet = newRdbStore->QuerySql(querySql);
        ASSERT_NE(resultSet, nullptr);
        if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
            int32_t faceValue;
            resultSet->GetInt(0, faceValue);
            EXPECT_EQ(faceValue, expectedFace);
        }
        resultSet->Close();
    };

    verifyFaceValue(201, -1);
    verifyFaceValue(202, -2);
    verifyFaceValue(203, 7);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_update_new_no_face_status_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_update_new_no_face_status_test_002");
    auto newRdbStore = g_rdbStore->GetRaw();
    ASSERT_NE(newRdbStore, nullptr);

    unordered_map<int32_t, int32_t> oldFileIdToFaceMap = {};
    vector<FileIdPair> fileIdPair = {{101, 201}, {102, 202}};

    BackupDatabaseUtils::UpdateNewNoFaceStatus(newRdbStore, oldFileIdToFaceMap, fileIdPair);

    EXPECT_EQ(BackupDatabaseUtils::QueryOldNoFaceStatus(newRdbStore, {201, 202}).size(), 0);
    MEDIA_INFO_LOG("Empty old face status map test completed");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_update_total_no_face_status_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_update_total_no_face_status_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    auto oldRdbStore = cloneSource.cloneStorePtr_;
    auto newRdbStore = g_rdbStore->GetRaw();
    ASSERT_NE(oldRdbStore, nullptr);
    ASSERT_NE(newRdbStore, nullptr);

    ExecuteSqls(oldRdbStore, {
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (101, -1)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (102, -2)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (103, 0)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (104, -3)"
    });

    ExecuteSqls(newRdbStore, {
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (201, 5)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (202, 6)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (203, 7)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (204, 8)"
    });

    vector<FileIdPair> fileIdPair = {
        {101, 201},
        {102, 202},
        {103, 203},
        {104, 204},
        {105, 205}
    };

    BackupDatabaseUtils::UpdateAnalysisTotalTblNoFaceStatus(newRdbStore, oldRdbStore, fileIdPair);

    auto verifyFaceValue = [&](int32_t fileId, int32_t expectedFace) {
        string querySql = "SELECT face FROM " + VISION_TOTAL_TABLE + " WHERE file_id = " + to_string(fileId);
        auto resultSet = newRdbStore->QuerySql(querySql);
        ASSERT_NE(resultSet, nullptr);
        if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
            int32_t faceValue;
            resultSet->GetInt(0, faceValue);
            EXPECT_EQ(faceValue, expectedFace);
        }
        resultSet->Close();
    };

    verifyFaceValue(201, -1);
    verifyFaceValue(202, -2);
    verifyFaceValue(203, 7);
    verifyFaceValue(204, -3);
    verifyFaceValue(205, 8);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_update_total_no_face_status_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_update_total_no_face_status_test_002");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    auto oldRdbStore = cloneSource.cloneStorePtr_;
    auto newRdbStore = g_rdbStore->GetRaw();
    ASSERT_NE(oldRdbStore, nullptr);
    ASSERT_NE(newRdbStore, nullptr);

    ExecuteSqls(oldRdbStore, {
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (101, 1)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (102, 2)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (103, 3)"
    });

    ExecuteSqls(newRdbStore, {
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (201, 5)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (202, 6)",
        "INSERT INTO " + VISION_TOTAL_TABLE + " (file_id, face) VALUES (203, 7)"
    });

    vector<FileIdPair> fileIdPair = {
        {101, 201},
        {102, 202},
        {103, 203}
    };

    BackupDatabaseUtils::UpdateAnalysisTotalTblNoFaceStatus(newRdbStore, oldRdbStore, fileIdPair);
    auto verifyFaceValue = [&](int32_t fileId, int32_t expectedFace) {
        string querySql = "SELECT face FROM " + VISION_TOTAL_TABLE + " WHERE file_id = " + to_string(fileId);
        auto resultSet = newRdbStore->QuerySql(querySql);
        ASSERT_NE(resultSet, nullptr);
        if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
            int32_t faceValue;
            resultSet->GetInt(0, faceValue);
            EXPECT_EQ(faceValue, expectedFace);
        }
        resultSet->Close();
    };

    verifyFaceValue(201, 5);
    verifyFaceValue(202, 6);
    verifyFaceValue(203, 7);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_update_config_info_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_update_config_info_test_001");
    restoreService->mediaLibraryRdb_ = nullptr;
    EXPECT_FALSE(restoreService->UpdateConfigInfo());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_update_config_info_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_update_config_info_test_002");
    restoreService->mediaLibraryRdb_ = g_rdbStore->GetRaw();
    EXPECT_TRUE(restoreService->mediaLibraryRdb_ != nullptr);
    restoreService->srcCloneRestoreConfigInfo_ = {
        .deviceId = DEFAULT_DEVICE_ID,
        .isValid = true,
        .switchStatus = SwitchStatus::HDC,
    };
    EXPECT_TRUE(restoreService->UpdateConfigInfo());
    auto configInfo = BackupDatabaseUtils::QueryConfigInfo(restoreService->mediaLibraryRdb_);
    EXPECT_TRUE(configInfo.count(ConfigInfoSceneId::CLONE_RESTORE) &&
        configInfo[ConfigInfoSceneId::CLONE_RESTORE].count(CONFIG_INFO_CLONE_PHOTO_SYNC_OPTION_KEY) &&
        configInfo[ConfigInfoSceneId::CLONE_RESTORE].count(CONFIG_INFO_CLONE_HDC_DEVICE_ID_KEY));
    EXPECT_EQ(configInfo[ConfigInfoSceneId::CLONE_RESTORE][CONFIG_INFO_CLONE_PHOTO_SYNC_OPTION_KEY],
        std::to_string(static_cast<int>(SwitchStatus::HDC)));
    EXPECT_EQ(configInfo[ConfigInfoSceneId::CLONE_RESTORE][CONFIG_INFO_CLONE_HDC_DEVICE_ID_KEY],
        DEFAULT_DEVICE_ID);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_asset_map_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_asset_map_test_001");
    CloneSource cloneSource;
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 1;
    int32_t newFileId = 60005;
    photoInfoMap[sourceOldFileId] = { .fileIdNew = newFileId };

    AssetMapClone assetMapClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap);
    bool cloneSuccess = assetMapClone.CloneAssetMapInfo();
    ASSERT_TRUE(cloneSuccess) << "AssetMapClone::CloneAssetMapInfo failed";

    VerifyAssetMapRestore(g_rdbStore->GetRaw(), photoInfoMap);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_asset_map_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_get_next_clone_sequence_test, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_get_next_clone_sequence_test");
    ClearData();

    // Clear tab_old_albums table to ensure clean state
    std::string clearSql = "DELETE FROM " + TAB_OLD_ALBUMS;
    g_rdbStore->GetRaw()->ExecuteSql(clearSql);

    CloneSource cloneSource;
    vector<string> tableList = {PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    const std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    TabOldAlbumsClone tabOldAlbumsClone(cloneSource.cloneStorePtr_, nullptr, tableAlbumIdMap);

    auto result = tabOldAlbumsClone.GetNextCloneSequence();
    constexpr int32_t INITIAL_CLONE_SEQUENCE = 1;

    EXPECT_EQ(result, INITIAL_CLONE_SEQUENCE);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_get_next_clone_sequence_test");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_validate_AlbumMapTbl_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_validate_AlbumMapTbl_test_001");
    ClearData();

    const std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    TabOldAlbumsClone tabOldAlbumsClone(nullptr, nullptr, tableAlbumIdMap);

    // Test case 1: All fields have values, should return true
    AlbumMapTbl albumMapTbl;
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, 10, 100, 1);
    EXPECT_TRUE(tabOldAlbumsClone.ValidateAlbumMapTbl(albumMapTbl)) << "All fields have values, should return true";

    // Test case 2: oldAlbumId is missing, should return false
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, 10, std::nullopt, 1);
    EXPECT_FALSE(tabOldAlbumsClone.ValidateAlbumMapTbl(albumMapTbl)) << "oldAlbumId is missing, should return false";
    
    // Test case 3: albumId is missing, should return false
    ModifyAlbumMapTbl(albumMapTbl, std::nullopt, 1, 10, 100, 1);
    EXPECT_FALSE(tabOldAlbumsClone.ValidateAlbumMapTbl(albumMapTbl)) << "albumId is missing, should return false";
    
    // Test case 4: albumType is missing, should return false
    ModifyAlbumMapTbl(albumMapTbl, 1100, std::nullopt, 10, 100, 1);
    EXPECT_FALSE(tabOldAlbumsClone.ValidateAlbumMapTbl(albumMapTbl)) << "albumtype is missing, should return false";

    // Test case 5: albumSubtype is missing, should return false
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, std::nullopt, 100, 1);
    EXPECT_FALSE(tabOldAlbumsClone.ValidateAlbumMapTbl(albumMapTbl)) << "albumSubtype is missing, should return false";

    // Test case 6: cloneSequence is missing, should return false
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, 10, 100, std::nullopt);
    EXPECT_FALSE(tabOldAlbumsClone.ValidateAlbumMapTbl(albumMapTbl)) << "cloneSequence is missing, should return false";

    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_validate_AlbumMapTbl_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_create_values_bucket_test, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_create_values_bucket_test");
    ClearData();
    
    const std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    TabOldAlbumsClone tabOldAlbumsClone(nullptr, nullptr, tableAlbumIdMap);

    // Test case 1: All fields have values
    AlbumMapTbl albumMapTbl;
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, 10, 100, 1);

    auto result = tabOldAlbumsClone.CreateValuesBucketFromAlbumMapTbl(albumMapTbl);
    EXPECT_TRUE(result.HasColumn(OLD_ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_TYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_SUBTYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_CLONE_SEQUENCE_COL));

    // Test case 2: oldAlbumId is missing
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, 10, std::nullopt, 1);
    
    result = tabOldAlbumsClone.CreateValuesBucketFromAlbumMapTbl(albumMapTbl);
    EXPECT_FALSE(result.HasColumn(OLD_ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_TYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_SUBTYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_CLONE_SEQUENCE_COL));

    // Test case 3: albumId is missing
    ModifyAlbumMapTbl(albumMapTbl, std::nullopt, 1, 10, 100, 1);

    result = tabOldAlbumsClone.CreateValuesBucketFromAlbumMapTbl(albumMapTbl);
    EXPECT_TRUE(result.HasColumn(OLD_ALBUM_ID_COL));
    EXPECT_FALSE(result.HasColumn(ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_TYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_SUBTYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_CLONE_SEQUENCE_COL));

    // Test case 4: albumType is missing
    ModifyAlbumMapTbl(albumMapTbl, 1100, std::nullopt, 10, 100, 1);

    result = tabOldAlbumsClone.CreateValuesBucketFromAlbumMapTbl(albumMapTbl);
    EXPECT_TRUE(result.HasColumn(OLD_ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_ID_COL));
    EXPECT_FALSE(result.HasColumn(ALBUM_TYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_SUBTYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_CLONE_SEQUENCE_COL));

    // Test case 5: albumSubtype is missing
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, std::nullopt, 100, 1);

    result = tabOldAlbumsClone.CreateValuesBucketFromAlbumMapTbl(albumMapTbl);
    EXPECT_TRUE(result.HasColumn(OLD_ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_TYPE_COL));
    EXPECT_FALSE(result.HasColumn(ALBUM_SUBTYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_CLONE_SEQUENCE_COL));

    // Test case 6: cloneSequence is missing
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, 10, 100, std::nullopt);

    result = tabOldAlbumsClone.CreateValuesBucketFromAlbumMapTbl(albumMapTbl);
    EXPECT_TRUE(result.HasColumn(OLD_ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_ID_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_TYPE_COL));
    EXPECT_TRUE(result.HasColumn(ALBUM_SUBTYPE_COL));
    EXPECT_FALSE(result.HasColumn(ALBUM_CLONE_SEQUENCE_COL));

    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_create_values_bucket_test");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_insert_album_data_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_insert_album_data_test_001");
    ClearData();

    // Clear tab_old_albums table to ensure clean state
    std::string clearSql = "DELETE FROM " + TAB_OLD_ALBUMS;
    g_rdbStore->GetRaw()->ExecuteSql(clearSql);

    CloneSource cloneSource;
    vector<string> tableList = {PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    const std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    TabOldAlbumsClone tabOldAlbumsClone(cloneSource.cloneStorePtr_, nullptr, tableAlbumIdMap);

    std::vector<AlbumMapTbl> albumMaptbls;
    int32_t result = tabOldAlbumsClone.InsertAlbumData(albumMaptbls);
    EXPECT_EQ(result, E_INVALID_ARGUMENTS);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_insert_album_data_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_insert_album_data_test_003, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_insert_album_data_test_003");
    ClearData();

    // Clear tab_old_albums table to ensure clean state
    std::string clearSql = "DELETE FROM " + TAB_OLD_ALBUMS;
    g_rdbStore->GetRaw()->ExecuteSql(clearSql);

    CloneSource cloneSource;
    vector<string> tableList = {PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    const std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    TabOldAlbumsClone tabOldAlbumsClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), tableAlbumIdMap);

    // Need missing fields because, return value should be false
    AlbumMapTbl albumMapTbl;
    // oldAlbumId is missing
    ModifyAlbumMapTbl(albumMapTbl, 1100, 1, 10, std::nullopt, 1);

    int32_t result = tabOldAlbumsClone.InsertAlbumData({albumMapTbl});
    EXPECT_EQ(result, E_INVALID_ARGUMENTS);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_insert_album_data_test_003");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_query_albums_from_tbl_test, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_query_albums_from_tbl_test");
    ClearData();
    
    // Clear tab_old_albums table to ensure clean state
    std::string clearSql = "DELETE FROM " + TAB_OLD_ALBUMS;
    g_rdbStore->GetRaw()->ExecuteSql(clearSql);
    
    const std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    TabOldAlbumsClone tabOldAlbumsClone(nullptr, g_rdbStore->GetRaw(), tableAlbumIdMap);
    
    std::vector<AlbumMapTbl> expectedResult;

    std::string emptySource;
    const int32_t pageSize = 100;
    int32_t offset = 0;

    auto result = tabOldAlbumsClone.QueryAlbumsFromTable(emptySource, offset, pageSize);
    EXPECT_EQ(result.empty(), expectedResult.empty());
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_query_albums_from_tbl_test");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_get_new_albumId_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_get_new_albumId_test_001");
    ClearData();
    
    // Clear tab_old_albums table to ensure clean state
    std::string clearSql = "DELETE FROM " + TAB_OLD_ALBUMS;
    g_rdbStore->GetRaw()->ExecuteSql(clearSql);

    // Step 1: Create source database with known test data
    CloneSource cloneSource;
    vector<string> tableList = { PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    // Step 2: Clear existing data from source tables to ensure clean test environment
    std::string clearPhotoAlbum = "DELETE FROM " + PhotoAlbumColumns::TABLE;
    std::string clearAnalysisAlbum = "DELETE FROM " + ANALYSIS_ALBUM_TABLE;

    ASSERT_EQ(cloneSource.cloneStorePtr_->ExecuteSql(clearPhotoAlbum), NativeRdb::E_OK);
    ASSERT_EQ(cloneSource.cloneStorePtr_->ExecuteSql(clearAnalysisAlbum), NativeRdb::E_OK);

    // Step 3: Insert specific test album data into source tables
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 100, 1, 10);
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 101, 2, 20);
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 102, 3, 30);

    InsertTestAlbumData(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE, 200, 4, 40);
    InsertTestAlbumData(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE, 201, 5, 50);

    // Step 4: Count source data BEFORE cloning - this is critical for validation!
    int32_t photoAlbumCount = CountAlbumsInSourceTable(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE);
    int32_t analysisAlbumCount = CountAlbumsInSourceTable(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE);

    ASSERT_GE(photoAlbumCount, 0) << "Failed to count PhotoAlbum table records";
    ASSERT_GE(analysisAlbumCount, 0) << "Failed to count AnalysisAlbum table records";

    int32_t totalSourceCount = photoAlbumCount + analysisAlbumCount;

    EXPECT_EQ(photoAlbumCount, 3) << "Expected 3 albums in PhotoAlbum table";
    EXPECT_EQ(analysisAlbumCount, 2) << "Expected 2 albums in AnalysisAlbum table";
    MEDIA_INFO_LOG("Source data counts: PhotoAlbum=%{public}d, AnalysisAlbum=%{public}d, Total=%{public}d",
                photoAlbumCount, analysisAlbumCount, totalSourceCount);

    // Step 5: Setup album ID mapping (old -> new)
    std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    
    //Map all PhotoAlbum test data
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][100] = 1100;
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][101] = 1101;
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][102] = 1102;
    
    //Map all AnalysisAlbum test data
    tableAlbumIdMap[ANALYSIS_ALBUM_TABLE][200] = 2200;
    tableAlbumIdMap[ANALYSIS_ALBUM_TABLE][201] = 2201;

    // Step 6: Perform cloning operation
    TabOldAlbumsClone tabOldAlbumsClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), tableAlbumIdMap);
    vector<string> sourceTables = {PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };

    int32_t oldAlbumId = 500; // 500 is not exist!

    for (auto& sourceTable: sourceTables)
    {
        auto result = tabOldAlbumsClone.GetNewAlbumId(sourceTable, 500);
        EXPECT_EQ(result, std::nullopt) << "Expected std::nullopt for non-existent oldAlbumId";
    }

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_get_new_albumId_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_tab_old_albums_src_data_test, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_tab_old_albums_src_data_test");
    ClearData();
    
    // Clear tab_old_albums table to ensure clean state
    std::string clearSql = "DELETE FROM " + TAB_OLD_ALBUMS;
    g_rdbStore->GetRaw()->ExecuteSql(clearSql);
    
    // Step 1: Create source database with known test data
    CloneSource cloneSource;
    vector<string> tableList = { PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    
    // Step 2: Clear existing data from source tables to ensure clean test environment
    std::string clearPhotoAlbum = "DELETE FROM " + PhotoAlbumColumns::TABLE;
    std::string clearAnalysisAlbum = "DELETE FROM " + ANALYSIS_ALBUM_TABLE;
    
    ASSERT_EQ(cloneSource.cloneStorePtr_->ExecuteSql(clearPhotoAlbum), NativeRdb::E_OK);
    ASSERT_EQ(cloneSource.cloneStorePtr_->ExecuteSql(clearAnalysisAlbum), NativeRdb::E_OK);
    
    MEDIA_INFO_LOG("Cleared source tables for clean test environment");
    
    // Step 3: Insert specific test album data into source tables
    // PhotoAlbum table test data
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 100, 1, 10);
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 101, 2, 20);
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 102, 3, 30);
    
    // AnalysisAlbum table test data
    InsertTestAlbumData(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE, 200, 4, 40);
    InsertTestAlbumData(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE, 201, 5, 50);
    
    // Step 4: Count source data BEFORE cloning - this is critical for validation!
    int32_t photoAlbumCount = CountAlbumsInSourceTable(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE);
    int32_t analysisAlbumCount = CountAlbumsInSourceTable(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE);
    
    ASSERT_GE(photoAlbumCount, 0) << "Failed to count PhotoAlbum table records";
    ASSERT_GE(analysisAlbumCount, 0) << "Failed to count AnalysisAlbum table records";
    
    int32_t totalSourceCount = photoAlbumCount + analysisAlbumCount;
    
    EXPECT_EQ(photoAlbumCount, 3) << "Expected 3 albums in PhotoAlbum table";
    EXPECT_EQ(analysisAlbumCount, 2) << "Expected 2 albums in AnalysisAlbum table";
    MEDIA_INFO_LOG("Source data counts: PhotoAlbum=%{public}d, AnalysisAlbum=%{public}d, Total=%{public}d",
        photoAlbumCount, analysisAlbumCount, totalSourceCount);
        
    // Step 5: Setup album ID mapping (old -> new)
    std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    
    //Map all PhotoAlbum test data
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][100] = 1100;
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][101] = 1101;
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][102] = 1102;
    
    //Map all AnalysisAlbum test data
    tableAlbumIdMap[ANALYSIS_ALBUM_TABLE][200] = 2200;
    tableAlbumIdMap[ANALYSIS_ALBUM_TABLE][201] = 2201;
    
    // Step 6: Perform cloning operation
    TabOldAlbumsClone tabOldAlbumsClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), tableAlbumIdMap);
    tabOldAlbumsClone.GetNextCloneSequence();
    vector<string> sourceTables = {PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };

    int32_t cloneResult = tabOldAlbumsClone.CloneAlbums(sourceTables);
    ASSERT_EQ(cloneResult, E_OK) << "TabOldAlbumsClone::CloneAlbums failed";
    
    // Step 7: Verify count matches source data (CRITICAL TEST!)
    int32_t clonedCount = GetCountByWhereClause(TAB_OLD_ALBUMS, g_rdbStore->GetRaw());
    EXPECT_EQ(clonedCount, totalSourceCount);

    // Step 7: Verify each record was cloned correctly with proper ID mapping and data perservation
    VerifyTabOldAlbumsRecord(g_rdbStore->GetRaw(), 100, 1100, 1, 10);
    VerifyTabOldAlbumsRecord(g_rdbStore->GetRaw(), 101, 1101, 2, 20);
    VerifyTabOldAlbumsRecord(g_rdbStore->GetRaw(), 102, 1102, 3, 30);
    VerifyTabOldAlbumsRecord(g_rdbStore->GetRaw(), 200, 2200, 4, 40);
    VerifyTabOldAlbumsRecord(g_rdbStore->GetRaw(), 201, 2201, 5, 50);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_tab_old_albums_src_data_test");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_clone_sequence_logic_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_clone_sequence_logic_test_001");
    ClearData();
    
    // Clear tab_old_albums table to ensure clean state
    g_rdbStore->GetRaw()->ExecuteSql("DELETE FROM " + TAB_OLD_ALBUMS);

    std::vector<std::string> insertSqlValues = {"(10, 1000, 1, 1, 1)", "(11, 1000, 1, 1, 1)",
    "(12, 1000, 2, 1, 2)", "(13, 2000, 1, 1, 2)"};

    for (auto& val: insertSqlValues) {
        // Step 1: Insert existing records to test sequence logic
        // First clone operation - all records have clone sequence = 1
        // Second clone operation when clone_sequence is 2.
        std::string insertSql = "INSERT INTO " + TAB_OLD_ALBUMS +
        " (old_album_id, album_id, album_type, album_subtype, clone_sequence) VALUES " + val;
        ASSERT_EQ(g_rdbStore->GetRaw()->ExecuteSql(insertSql), NativeRdb::E_OK);
    }

    TabOldAlbumsClone tabOldAlbumsClone(nullptr, g_rdbStore->GetRaw(), {});

    //Test: Global max sequence is 2, should get 3 for any combination
    EXPECT_EQ(tabOldAlbumsClone.GetNextCloneSequence(), 3);

    // Step 3: Test actual cloning wit source data to verify end-to-end sequence logic
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, { PhotoAlbumColumns::TABLE });

    // Clear source table for clean test environment
    ASSERT_EQ(cloneSource.cloneStorePtr_->ExecuteSql("DELETE FROM " + PhotoAlbumColumns::TABLE), NativeRdb::E_OK);

    // Insert test data that will map to existing album combinations
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 300, 1, 10);
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 301, 2, 20);

    // Setup mapping to existing album combinations
    std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][300] = 1000;
    tableAlbumIdMap[PhotoAlbumColumns::TABLE][301] = 1000;

    TabOldAlbumsClone tabOldAlbumsClone2(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), tableAlbumIdMap);
    tabOldAlbumsClone2.GetNextCloneSequence();
    int32_t cloneResult = tabOldAlbumsClone2.CloneAlbums({PhotoAlbumColumns::TABLE});
    ASSERT_EQ(cloneResult, E_OK) << "Clone operation failed";

    // Step 4: Verify the clone sequences were set correctly - all should be 3
    std::string querySql = "SELECT old_album_id, album_id, album_type, clone_sequence FROM " + TAB_OLD_ALBUMS +
                            " WHERE old_album_id IN (300, 301) ORDER BY old_album_id";
    auto resultSet = g_rdbStore->GetRaw()->QuerySql(querySql);
    ASSERT_NE(resultSet, nullptr);

    // Verify first record (old_id=300 -> new_id=1000, type=1, should have sequence=3)
    ASSERT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);

    std::vector<int32_t> columns(4);
    std::vector<int32_t> expectedValues = {300, 1000, 1, 3};
    for (int i = 0; i < columns.size(); i++) {
        resultSet->GetInt(i, columns[i]);
        EXPECT_EQ(columns[i], expectedValues[i]);
    }

    // Verify second record (old_id=301 -> new_id=1000, type=2, should also have sequence=3)
    ASSERT_EQ(resultSet->GoToNextRow(), NativeRdb::E_OK);

    expectedValues = {301, 1000, 2, 3};
    for (int i = 0; i < columns.size(); i++) {
        resultSet->GetInt(i, columns[i]);
        EXPECT_EQ(columns[i], expectedValues[i]);
    }

    resultSet->Close();
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_tab_old_albums_clone_sequence_logic_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_error_handling_test, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_error_handling_test");
    ClearData();
    
    // Clear tab_old_albums table to ensure clean state
    std::string clearSql = "DELETE FROM " + TAB_OLD_ALBUMS;
    g_rdbStore->GetRaw()->ExecuteSql(clearSql);
    
    // Test 1: Null RdbStore parameters
    std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> emptyMap;
    
    TabOldAlbumsClone nullSourceClone(nullptr, g_rdbStore->GetRaw(), emptyMap);
    int32_t result1 = nullSourceClone.CloneAlbums({PhotoAlbumColumns::TABLE});
    EXPECT_EQ(result1, E_INVALID_ARGUMENTS);
    
    TabOldAlbumsClone nullDestClone(g_rdbStore->GetRaw(), nullptr, emptyMap);
    int32_t result2 = nullDestClone.CloneAlbums({PhotoAlbumColumns::TABLE});
    EXPECT_EQ(result2, E_INVALID_ARGUMENTS);
    
    // Test 2: Empty source tables vector
    TabOldAlbumsClone validClone(g_rdbStore->GetRaw(), g_rdbStore->GetRaw(), emptyMap);
    int32_t result3 = validClone.CloneAlbums({});
    EXPECT_EQ(result3, E_INVALID_ARGUMENTS);
    
    // Test 3: Empty table names
    int32_t result4 = validClone.CloneAlbums({""});
    EXPECT_EQ(result4, E_INVALID_ARGUMENTS);
    
    // Test 4: Albums with no mapping found (should skip those albums)
    CloneSource cloneSource;
    vector<string> tableList = { PhotoAlbumColumns::TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    
    // Clear source table for clean test environment
    std::string clearPhotoAlbum = "DELETE FROM " + PhotoAlbumColumns::TABLE;
    ASSERT_EQ(cloneSource.cloneStorePtr_->ExecuteSql(clearPhotoAlbum), NativeRdb::E_OK);

    // Insert albums but don't provide mapping for them
    InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, 999, 1, 10);

    std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> partialMap;
    // No mapping provided for album ID 999

    TabOldAlbumsClone noMappingClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), partialMap);
    int32_t result5 = noMappingClone.CloneAlbums({PhotoAlbumColumns::TABLE});
    EXPECT_EQ(result5, NativeRdb::E_OK);
    
    // Verify no records were inserted since no mapping was provided
    int32_t clonedCount = GetCountByWhereClause(TAB_OLD_ALBUMS, g_rdbStore->GetRaw());
    EXPECT_EQ(clonedCount, 0);
    
    // Test 5: Empty source tables (should succeed with 0 records)
    CloneSource emptySource;
    vector<string> emptyTableList = { PhotoAlbumColumns::TABLE };
    Init(emptySource, TEST_BACKUP_DB_PATH, emptyTableList);
    
    // Clear source table to ensure it's truly empty for this test
    std::string clearEmptyPhotoAlbum = "DELETE FROM " + PhotoAlbumColumns::TABLE;
    ASSERT_EQ(emptySource.cloneStorePtr_->ExecuteSql(clearEmptyPhotoAlbum), NativeRdb::E_OK);
    // Don't insert any data - table is now guaranteed empty
    
    TabOldAlbumsClone emptySourceClone(emptySource.cloneStorePtr_, g_rdbStore->GetRaw(), partialMap);
    int32_t result6 = emptySourceClone.CloneAlbums({PhotoAlbumColumns::TABLE});
    EXPECT_EQ(result6, NativeRdb::E_OK) << "Should succeed with empty source table";
    
    int32_t clonedCount2 = GetCountByWhereClause(TAB_OLD_ALBUMS, g_rdbStore->GetRaw());
    EXPECT_EQ(clonedCount2, 0);
    
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    ClearCloneSource(emptySource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_error_handling_test");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_tab_old_albums_workflow_test, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_tab_old_albums_complete_workflow_test");
    ClearData();
    g_rdbStore->GetRaw()->ExecuteSql("DELETE FROM " + TAB_OLD_ALBUMS);
    
    CloneSource cloneSource;
    vector<string> tableList = { PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);

    for (auto& table: tableList) {
        ASSERT_EQ(cloneSource.cloneStorePtr_->ExecuteSql("DELETE FROM " + table), NativeRdb::E_OK);
    }

    for (int i = 0; i < 3; i++) {
        InsertTestAlbumData(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE, (100 + i), (i + 1), (10 * (i + 1)));
        InsertTestAlbumData(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE, (200 + i), (i + 4), (10 * (i + 4)));
    }
    
    int32_t photoAlbumCount = CountAlbumsInSourceTable(cloneSource.cloneStorePtr_, PhotoAlbumColumns::TABLE);
    int32_t analysisAlbumCount = CountAlbumsInSourceTable(cloneSource.cloneStorePtr_, ANALYSIS_ALBUM_TABLE);
    
    EXPECT_EQ(photoAlbumCount, 3);
    EXPECT_EQ(analysisAlbumCount, 3);
    EXPECT_EQ((photoAlbumCount + analysisAlbumCount), 6);

    std::unordered_map<std::string, std::unordered_map<int32_t, int32_t>> tableAlbumIdMap;
    for (int i = 0; i < 3; i++) {
        tableAlbumIdMap[PhotoAlbumColumns::TABLE][(100 + i)] = (1100 + i);
        tableAlbumIdMap[ANALYSIS_ALBUM_TABLE][(200 + i)] = (2200 + i);
    }
    
    TabOldAlbumsClone tabOldAlbumsClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), tableAlbumIdMap);
    int32_t cloneResult = tabOldAlbumsClone.CloneAlbums({PhotoAlbumColumns::TABLE, ANALYSIS_ALBUM_TABLE});
    ASSERT_EQ(cloneResult, E_OK);
    EXPECT_EQ(GetCountByWhereClause(TAB_OLD_ALBUMS, g_rdbStore->GetRaw()), 6);

    auto resultSet = g_rdbStore->GetRaw()->QuerySql("SELECT clone_sequence FROM " + TAB_OLD_ALBUMS +
        " WHERE old_album_id IN (100, 101, 102, 200, 201, 202) LIMIT 1");
    ASSERT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    int32_t expectedSequence;
    resultSet->GetInt(0, expectedSequence);
    resultSet->Close();
    
    resultSet = g_rdbStore->GetRaw()->QuerySql("SELECT COUNT(*) FROM " + TAB_OLD_ALBUMS +
        " WHERE old_album_id IN (100, 101, 102, 200, 201, 202) AND clone_sequence = " +
        std::to_string(expectedSequence));
    ASSERT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    int32_t sequenceCount;
    resultSet->GetInt(0, sequenceCount);
    EXPECT_EQ(sequenceCount, 6);
    resultSet->Close();
    
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_tab_old_albums_complete_workflow_test");
}

static void ModifyAlbumMapTbl(AlbumMapTbl& albumMapTbl, std::optional<int32_t> albumId,
    std::optional<int32_t> albumType, std::optional<int32_t> albumSubtype,
    std::optional<int32_t> oldAlbumId, std::optional<int32_t> cloneSequence)
{
    albumMapTbl.albumId = albumId;
    albumMapTbl.albumType = albumType;
    albumMapTbl.albumSubtype = albumSubtype;
    albumMapTbl.oldAlbumId = oldAlbumId;
    albumMapTbl.cloneSequence = cloneSequence;
}

void MediaLibraryBackupCloneTest::VerifyTabOldAlbumsRecord(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    int32_t expectedOldAlbumId, int32_t expectedNewAlbumId, int32_t exptectedAlbumType, int32_t exptectedAlbumSubType)
{
    ASSERT_NE(destRdb, nullptr);
    std::string querySql = "SELECT old_album_id, album_id, album_type, album_subtype, clone_sequence FROM " +
                            TAB_OLD_ALBUMS + " WHERE old_album_id = ? AND album_id = ?";

    std::vector<NativeRdb::ValueObject> bindArgs;
    bindArgs.push_back(NativeRdb::ValueObject(expectedOldAlbumId));
    bindArgs.push_back(NativeRdb::ValueObject(expectedNewAlbumId));

    auto resultSet = destRdb->QuerySql(querySql, bindArgs);
    ASSERT_NE(resultSet, nullptr);
    ASSERT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);

    int32_t oldId;
    int32_t newId;
    int32_t albumType;
    int32_t albumSubtype;
    int32_t cloneSequence;

    resultSet->GetInt(COLUMN_INDEX_ZERO, oldId);
    resultSet->GetInt(COLUMN_INDEX_ONE, newId);
    resultSet->GetInt(COLUMN_INDEX_TWO, albumType);
    resultSet->GetInt(COLUMN_INDEX_THREE, albumSubtype);
    resultSet->GetInt(COLUMN_INDEX_FOUR, cloneSequence);

    EXPECT_EQ(oldId, expectedOldAlbumId) << "Old album ID mismatch";
    EXPECT_EQ(newId, expectedNewAlbumId) << "New album ID mismatch";
    EXPECT_EQ(albumType, exptectedAlbumType) << "Album type mismatch";
    EXPECT_EQ(albumSubtype, exptectedAlbumSubType) << "Album subtype mismatch";
    EXPECT_GE(cloneSequence, 1) << "Clone Sequence should be >= 1";

    resultSet->Close();
}

int32_t MediaLibraryBackupCloneTest::CountAlbumsInSourceTable(const std::shared_ptr<NativeRdb::RdbStore>& rdbStore,
    const std::string& tableName)
{
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("RdbStore is null");
        return -1;
    }

    std::string querySql = "SELECT COUNT(*) FROM " + tableName;
    auto resultSet = rdbStore->QuerySql(querySql);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("Failed to query count from %{public}s", tableName.c_str());
        return -1;
    }
    
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Failed to navigate to first row count query on %{public}s", tableName.c_str());
        resultSet->Close();
        return -1;
    }
    
    int32_t count = 0;
    int32_t result = resultSet->GetInt(0, count);
    resultSet->Close();

    if (result != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Failed to get count value from result set for table %{public}s", tableName.c_str());
        return -1;
    }

    MEDIA_INFO_LOG("Count in source table %{public}s: %{public}d", tableName.c_str(), count);
    return count;
}

void MediaLibraryBackupCloneTest::InsertTestAlbumData(const std::shared_ptr<NativeRdb::RdbStore>& rdbStore,
    const std::string& tableName, int32_t albumId, int32_t albumType, int32_t albumSubtype)
{
    ASSERT_NE(rdbStore, nullptr);

    std::string insertSql;
    std::vector<NativeRdb::ValueObject> bindArgs;

    if (tableName == PhotoAlbumColumns::TABLE) {
        insertSql = "INSERT INTO " + tableName +
        " (album_id, album_type, album_subtype, album_name, count, date_modified, dirty)" +
        " VALUES (?, ?, ?, ?, ?, ?, ?)";

        bindArgs.push_back(NativeRdb::ValueObject(albumId));
        bindArgs.push_back(NativeRdb::ValueObject(albumType));
        bindArgs.push_back(NativeRdb::ValueObject(albumSubtype));
        bindArgs.push_back(NativeRdb::ValueObject("TestAlbum_ " + std::to_string(albumId)));
        bindArgs.push_back(NativeRdb::ValueObject(0));
        bindArgs.push_back(NativeRdb::ValueObject(0));
        bindArgs.push_back(NativeRdb::ValueObject(1));
    } else if (tableName == ANALYSIS_ALBUM_TABLE) {
        insertSql = "INSERT INTO " + tableName +
        " (album_id, album_type, album_subtype, album_name, count, date_modified)" +
        " VALUES (?, ?, ?, ?, ?, ?)";

        bindArgs.push_back(NativeRdb::ValueObject(albumId));
        bindArgs.push_back(NativeRdb::ValueObject(albumType));
        bindArgs.push_back(NativeRdb::ValueObject(albumSubtype));
        bindArgs.push_back(NativeRdb::ValueObject("TestAlbum_ " + std::to_string(albumId)));
        bindArgs.push_back(NativeRdb::ValueObject(0));
        bindArgs.push_back(NativeRdb::ValueObject(0));
    } else {
        MEDIA_WARN_LOG("Unknown table %{public}s, using minimal column set", tableName.c_str());
        insertSql = "INSERT INTO " + tableName + " (album_id, album_type, albumSubtype) VALUES (?, ?, ?)";
        bindArgs.push_back(NativeRdb::ValueObject(albumId));
        bindArgs.push_back(NativeRdb::ValueObject(albumType));
        bindArgs.push_back(NativeRdb::ValueObject(albumSubtype));
    }

    int32_t result = rdbStore->ExecuteSql(insertSql, bindArgs);
    ASSERT_EQ(result, NativeRdb::E_OK) << "Failed to insert test album data: albumId=" << albumId
                                       << ", tableName=" << tableName << ", albumType=" << albumType
                                       << ", albumSubtype=" << albumSubtype;

    MEDIA_INFO_LOG("Inserted album data: table%{public}s, albumId=%{public}d, type=%{public}d, subtype=%{public}d",
        tableName.c_str(), albumId, albumType, albumSubtype);
}

void MediaLibraryBackupCloneTest::VerifyAssetMapRestore(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    const std::unordered_map<int32_t, OHOS::Media::PhotoInfo>& photoInfoMap)
{
    if (!destRdb) {
        MEDIA_ERR_LOG("Destination RDB store is null for asset map verification");
        return;
    }

    std::string querySql = "SELECT * FROM " + TAB_OLD_PHOTOS;
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(destRdb, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query destination DB for asset map verification";

    int32_t rowCount = 0;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        rowCount++;

        int32_t fileIdIdx = -1;
        int32_t fileIdVal = -1;
        resultSet->GetColumnIndex(ASSET_MAP_COL_FILE_ID, fileIdIdx);
        ASSERT_NE(fileIdIdx, -1) << "Column " << ASSET_MAP_COL_FILE_ID << " not found in result set.";
        resultSet->GetInt(fileIdIdx, fileIdVal);

        // Verify that the file ID has been mapped correctly
        bool found = false;
        for (const auto& pair : photoInfoMap) {
            if (pair.second.fileIdNew == fileIdVal) {
                found = true;
                break;
            }
        }
        ASSERT_TRUE(found) << "Expected fileId " << fileIdVal << " not found in photoInfoMap mapping";
    }

    ASSERT_GT(rowCount, 0) << "No asset map records found in destination database";
    resultSet->Close();
}

static bool InsertIntoConfigInfo(const std::shared_ptr<NativeRdb::RdbStore> &rdbStore,
    ConfigInfoSceneId sceneId, const std::string& key, const std::string& value)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore, false, "rdbStore is null");
    std::string sqlStr = "INSERT INTO " + ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME +
        " (" + ConfigInfoColumn::MEDIA_CONFIG_INFO_SCENE_ID + ", " +
        ConfigInfoColumn::MEDIA_CONFIG_INFO_KEY + ", " +
        ConfigInfoColumn::MEDIA_CONFIG_INFO_VALUE + ") " +
        "VALUES (" + std::to_string(static_cast<int>(sceneId)) + ", '" + key + "', '" + value + "')" +
        " ON CONFLICT(" + ConfigInfoColumn::MEDIA_CONFIG_INFO_SCENE_ID + ", " +
        ConfigInfoColumn::MEDIA_CONFIG_INFO_KEY + ") DO UPDATE SET " +
        ConfigInfoColumn::MEDIA_CONFIG_INFO_VALUE + " = excluded." + ConfigInfoColumn::MEDIA_CONFIG_INFO_VALUE + ";";
    MEDIA_INFO_LOG("InsertIntoConfigInfo sql:%{public}s", sqlStr.c_str());
    std::vector<NativeRdb::ValueObject> args;
    CHECK_AND_RETURN_RET_LOG(rdbStore->ExecuteSql(sqlStr, args) == NativeRdb::E_OK, false,
        "fail to execute sq;, sql:%{public}s", sqlStr.c_str());
    return true;
}

static bool ClearTable(const std::shared_ptr<NativeRdb::RdbStore> &rdbStore, const std::string& tableName)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore, false, "rdbStore is null");
    std::string sqlStr = "DELETE FROM " + tableName;
    MEDIA_INFO_LOG("ClearTable sql: %{public}s", sqlStr.c_str());
    std::vector<NativeRdb::ValueObject> args;
    CHECK_AND_RETURN_RET_LOG(rdbStore->ExecuteSql(sqlStr, args) == NativeRdb::E_OK, false,
        "fail to execute sql:%{public}s", sqlStr.c_str());
    return true;
}

static bool UpdatePhotosSouthDeviceType(const std::shared_ptr<NativeRdb::RdbStore>& rdbStore,
    SouthDeviceType southDeviceType)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore, false, "rdbStore is null");
    std::string sqlStr = "UPDATE " + PhotoColumn::PHOTOS_TABLE + " SET " + PhotoColumn::PHOTO_SOUTH_DEVICE_TYPE +
        "=" + std::to_string(static_cast<int32_t>(southDeviceType)) + ";";
    MEDIA_INFO_LOG("UpdatePhotosSouthDeviceType sql:%{public}s", sqlStr.c_str());
    std::vector<NativeRdb::ValueObject> args;
    CHECK_AND_RETURN_RET_LOG(rdbStore->ExecuteSql(sqlStr, args) == NativeRdb::E_OK, false,
        "fail to execute sql:%{public}s", sqlStr.c_str());
    return true;
}

static bool UpdatePhotosOwnerAlbumIdAndPosition(const std::shared_ptr<NativeRdb::RdbStore>& rdbStore,
    const std::string& albumId)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore, false, "rdbStore is null");
    std::string sqlStr = "UPDATE Photos SET owner_album_id=" + albumId + ", position=2;";
    MEDIA_INFO_LOG("UpdatePhotosOwnerAlbumIdAndPosition sql:%{public}s", sqlStr.c_str());
    std::vector<NativeRdb::ValueObject> args;
    CHECK_AND_RETURN_RET_LOG(rdbStore->ExecuteSql(sqlStr, args) == NativeRdb::E_OK, false,
        "fail to execute sql:%{public}s", sqlStr.c_str());
    return true;
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_001");
    CloneRestoreConfigInfo expectedConfigInfo;
    restoreService->mediaRdb_ = nullptr;
    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_002");
    CloneRestoreConfigInfo expectedConfigInfo = {
        .deviceId = EMPTY_STR,
        .switchStatus = SwitchStatus::CLOUD,
        .isValid = true
    };

    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {});
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_003");
    CloneRestoreConfigInfo expectedConfigInfo;

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, PhotoColumn::PHOTOS_TABLE,
        PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_HDC));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_004");
    CloneRestoreConfigInfo expectedConfigInfo;

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, PhotoColumn::PHOTOS_TABLE,
        PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_INVALID_KEY, CONFIG_INFO_INVALID_VALUE));
    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_HDC));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_005");
    CloneRestoreConfigInfo expectedConfigInfo;

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, PhotoColumn::PHOTOS_TABLE,
        PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_PHOTO_SYNC_OPTION_KEY, CONFIG_INFO_INVALID_VALUE));
    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_HDC));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_006");
    CloneRestoreConfigInfo expectedConfigInfo;

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_PHOTO_SYNC_OPTION_KEY, CONFIG_INFO_INVALID_VALUE));
    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_HDC_DEVICE_ID_KEY, CONFIG_INFO_INVALID_VALUE));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_007");
    CloneRestoreConfigInfo expectedConfigInfo;

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_PHOTO_SYNC_OPTION_KEY, std::to_string(static_cast<int>(SwitchStatus::NONE))));
    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_HDC_DEVICE_ID_KEY, DEFAULT_DEVICE_ID));
    
    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_EQ(result.switchStatus, SwitchStatus::NONE);
    EXPECT_EQ(result.deviceId, DEFAULT_DEVICE_ID);
    EXPECT_TRUE(result.isValid);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_008, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_008");
    CloneRestoreConfigInfo expectedConfigInfo = {
        .deviceId = DEFAULT_DEVICE_ID,
        .isValid = true,
        .switchStatus = SwitchStatus::HDC
    };

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, PhotoColumn::PHOTOS_TABLE,
        PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_PHOTO_SYNC_OPTION_KEY, std::to_string(static_cast<int>(SwitchStatus::HDC))));
    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_HDC_DEVICE_ID_KEY, DEFAULT_DEVICE_ID));
    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_HDC));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_009, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_009");
    CloneRestoreConfigInfo expectedConfigInfo = {
        .deviceId = EMPTY_STR,
        .switchStatus = SwitchStatus::CLOUD,
        .isValid = true
    };

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, PhotoColumn::PHOTOS_TABLE,
        PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_CLOUD));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_010, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_010");
    CloneRestoreConfigInfo expectedConfigInfo = {
        .deviceId = EMPTY_STR,
        .switchStatus = SwitchStatus::CLOUD,
        .isValid = true
    };

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, PhotoColumn::PHOTOS_TABLE,
        PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_INVALID_KEY, CONFIG_INFO_INVALID_VALUE));
    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_CLOUD));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_clone_config_info_from_origin_db_test_011, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_clone_config_info_from_origin_db_test_011");
    CloneRestoreConfigInfo expectedConfigInfo = {
        .deviceId = EMPTY_STR,
        .switchStatus = SwitchStatus::CLOUD,
        .isValid = true
    };

    CloneSource cloneSource;
    std::vector<std::string> tableList = {ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, PhotoColumn::PHOTOS_TABLE,
        PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(InsertIntoConfigInfo(restoreService->mediaRdb_, ConfigInfoSceneId::CLONE_RESTORE,
        CONFIG_INFO_CLONE_PHOTO_SYNC_OPTION_KEY, CONFIG_INFO_INVALID_VALUE));
    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_CLOUD));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    CloneRestoreConfigInfo result = restoreService->GetCloneConfigInfoFromOriginDB();
    EXPECT_TRUE(expectedConfigInfo == result);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_check_south_device_type_match_switch_status_test_001,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_check_south_device_type_match_switch_status_test_001");
    restoreService->mediaRdb_ = nullptr;
    EXPECT_FALSE(restoreService->CheckSouthDeviceTypeMatchSwitchStatus(SwitchStatus::NONE));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_check_south_device_type_match_switch_status_test_002,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_check_south_device_type_match_switch_status_test_002");
    
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(ClearTable(restoreService->mediaRdb_, PhotoColumn::PHOTOS_TABLE));

    EXPECT_FALSE(restoreService->CheckSouthDeviceTypeMatchSwitchStatus(SwitchStatus::NONE));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_check_south_device_type_match_switch_status_test_003,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_check_south_device_type_match_switch_status_test_003");
    
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE, PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_HDC));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    EXPECT_FALSE(restoreService->CheckSouthDeviceTypeMatchSwitchStatus(SwitchStatus::CLOUD));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_check_south_device_type_match_switch_status_test_004,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_check_south_device_type_match_switch_status_test_004");
    
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE, PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_HDC));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    std::string sqlStr = "UPDATE " + PhotoColumn::PHOTOS_TABLE + " SET " + PhotoColumn::PHOTO_SOUTH_DEVICE_TYPE + "=" +
        std::to_string(static_cast<int>(SouthDeviceType::SOUTH_DEVICE_CLOUD)) +
        " WHERE " + MediaColumn::MEDIA_ID + "=1;";
    std::vector<NativeRdb::ValueObject> args;
    EXPECT_EQ(restoreService->mediaRdb_->ExecuteSql(sqlStr, args), NativeRdb::E_OK);

    EXPECT_FALSE(restoreService->CheckSouthDeviceTypeMatchSwitchStatus(SwitchStatus::HDC));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_check_south_device_type_match_switch_status_test_005,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_check_south_device_type_match_switch_status_test_005");
    
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE, PhotoAlbumColumns::TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaRdb_ = cloneSource.cloneStorePtr_;

    EXPECT_TRUE(UpdatePhotosSouthDeviceType(restoreService->mediaRdb_, SouthDeviceType::SOUTH_DEVICE_HDC));
    EXPECT_TRUE(UpdatePhotosOwnerAlbumIdAndPosition(restoreService->mediaRdb_, "11"));

    EXPECT_TRUE(restoreService->CheckSouthDeviceTypeMatchSwitchStatus(SwitchStatus::HDC));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_check_src_dst_switch_status_match_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_check_src_dst_switch_status_match_test_001");
    restoreService->srcCloneRestoreConfigInfo_ = {
        .deviceId = DEFAULT_DEVICE_ID,
        .isValid = false,
        .switchStatus = SwitchStatus::CLOSE,
    };
    restoreService->dstCloneRestoreConfigInfo_ = {
        .deviceId = DEFAULT_DEVICE_ID,
        .isValid = false,
        .switchStatus = SwitchStatus::CLOSE,
    };

    restoreService->CheckSrcDstSwitchStatusMatch();
    EXPECT_FALSE(restoreService->isSrcDstSwitchStatusMatch_);

    restoreService->srcCloneRestoreConfigInfo_.isValid = true;
    restoreService->CheckSrcDstSwitchStatusMatch();
    EXPECT_FALSE(restoreService->isSrcDstSwitchStatusMatch_);

    restoreService->dstCloneRestoreConfigInfo_.isValid = true;
    restoreService->CheckSrcDstSwitchStatusMatch();
    EXPECT_FALSE(restoreService->isSrcDstSwitchStatusMatch_);

    restoreService->srcCloneRestoreConfigInfo_.switchStatus = SwitchStatus::HDC;
    restoreService->CheckSrcDstSwitchStatusMatch();
    EXPECT_FALSE(restoreService->isSrcDstSwitchStatusMatch_);

    restoreService->dstCloneRestoreConfigInfo_.switchStatus = SwitchStatus::CLOUD;
    restoreService->CheckSrcDstSwitchStatusMatch();
    EXPECT_FALSE(restoreService->isSrcDstSwitchStatusMatch_);

    restoreService->dstCloneRestoreConfigInfo_.switchStatus = SwitchStatus::HDC;
    restoreService->CheckSrcDstSwitchStatusMatch();
    EXPECT_TRUE(restoreService->isSrcDstSwitchStatusMatch_);
}

static std::string GenerateBackupInfo(const std::string& key, const std::string& value)
{
    std::string backupInfo = "[{"
        "\"type\":	\"compatibility_info\","
 		"\"detail\":\"{\\\"" + key + "\\\": " + value + "}\""
        "},{\"type\": \"other\", \"detail\":\"\"}]";
    MEDIA_INFO_LOG("backupInfo: %{public}s", backupInfo.c_str());
    return backupInfo;
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_parse_dst_device_backup_info_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_parse_dst_device_backup_info_001");

    restoreService->restoreInfo_ = EMPTY_STR;
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->restoreInfo_ = "invalid json";
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->restoreInfo_ = GenerateBackupInfo("invalid_key", "abc");
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->restoreInfo_ = GenerateBackupInfo(BACKUP_DST_DEVICE_HDC_ENABLE_KEY, "\"invalid value\"");
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->restoreInfo_ = GenerateBackupInfo(BACKUP_DST_DEVICE_HDC_ENABLE_KEY, "true");
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_TRUE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->restoreInfo_ = GenerateBackupInfo(BACKUP_DST_DEVICE_HDC_ENABLE_KEY, "false");
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_preprocess_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_preprocess_001");

    restoreService->restoreInfo_ = GenerateBackupInfo(BACKUP_DST_DEVICE_HDC_ENABLE_KEY, "false");
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    restoreService->srcCloneRestoreConfigInfo_ = {
        .deviceId = DEFAULT_DEVICE_ID,
        .isValid = false,
        .switchStatus = SwitchStatus::HDC
    };

    EXPECT_TRUE(restoreService->BackupPreprocess());
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->mediaLibraryRdb_ = nullptr;
    EXPECT_FALSE(restoreService->BackupPreprocess());
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->srcCloneRestoreConfigInfo_.isValid = true;
    EXPECT_FALSE(restoreService->BackupPreprocess());
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->srcCloneRestoreConfigInfo_.switchStatus = SwitchStatus::CLOUD;
    EXPECT_FALSE(restoreService->BackupPreprocess());
    EXPECT_FALSE(restoreService->dstDeviceBackupInfo_.hdcEnabled);

    restoreService->restoreInfo_ = GenerateBackupInfo(BACKUP_DST_DEVICE_HDC_ENABLE_KEY, "true");
    EXPECT_FALSE(restoreService->BackupPreprocess());
    EXPECT_TRUE(restoreService->dstDeviceBackupInfo_.hdcEnabled);
    EXPECT_TRUE(restoreService->dirMappingList_.empty());

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_is_enough_free_space_for_backup_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_is_enough_free_space_for_backup_001");
    const int64_t threshold = 5LL * 1024 * 1024 * 1024;
    const int64_t dbSize = 100LL * 1024 * 1024;   // 100MB
    const int64_t walSize = 10LL * 1024 * 1024;   // 10MB
    // 剩余空间恰好等于阈值：增强路径视为空间不足，转入兼容流程。
    EXPECT_FALSE(restoreService->IsEnoughFreeSpaceForBackup(threshold + dbSize + walSize, dbSize, walSize));
    // 阈值 + 1 字节：通过检查，创建临时 DB
    EXPECT_TRUE(restoreService->IsEnoughFreeSpaceForBackup(threshold + dbSize + walSize + 1, dbSize, walSize));
    // DB 文件极大（>100GB）：int64 计算不溢出
    const int64_t hugeDb = 100LL * 1024 * 1024 * 1024 + 1;
    EXPECT_TRUE(restoreService->IsEnoughFreeSpaceForBackup(threshold + hugeDb + 1, hugeDb, 0));
    // GetFreeSize 调用失败（返回 -1）：视为空间不足，降级处理
    EXPECT_FALSE(restoreService->IsEnoughFreeSpaceForBackup(-1, dbSize, walSize));
    // WAL 文件不存在（walSize=0）时正常计算
    EXPECT_TRUE(restoreService->IsEnoughFreeSpaceForBackup(threshold + dbSize + 1, dbSize, 0));
}


HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_preprocess_invalidate_fail_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_preprocess_invalidate_fail_001");
    restoreService->restoreInfo_ = GenerateBackupInfo(BACKUP_DST_DEVICE_HDC_ENABLE_KEY, "false");
    restoreService->backupRestoreDir_ = "/data/test/backup";
    restoreService->dirMappingList_.clear();
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    // 删除 Photos 表，使临时库上的 InvalidateHdcCloudData（UPDATE Photos）失败
    ExecuteSqls(cloneSource.cloneStorePtr_, { "DROP TABLE Photos" });
    restoreService->mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    restoreService->srcCloneRestoreConfigInfo_ = {
        .deviceId = DEFAULT_DEVICE_ID,
        .isValid = false,
        .switchStatus = SwitchStatus::HDC
    };

    // 特定 HDC 条件直接进入兼容路径；标记失败后清理并返回 false。
    EXPECT_FALSE(restoreService->BackupPreprocess());
    EXPECT_TRUE(restoreService->dirMappingList_.empty());
    std::string tmpDir = "/data/test/backup/storage/media/local/files/.backup/backup/media_temp_rdb";
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(tmpDir));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    restoreService->backupRestoreDir_ = "";
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_preprocess_prepare_path_fail_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_preprocess_prepare_path_fail_001");
    restoreService->restoreInfo_ = GenerateBackupInfo(BACKUP_DST_DEVICE_HDC_ENABLE_KEY, "false");
    restoreService->backupRestoreDir_ = "/data/test/backup";
    restoreService->dirMappingList_.clear();
    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    restoreService->srcCloneRestoreConfigInfo_ = {
        .deviceId = DEFAULT_DEVICE_ID,
        .isValid = false,
        .switchStatus = SwitchStatus::HDC
    };

    // 在 tmpDir 位置放置同名普通文件。
    // PreparePath 在其父目录存在时直接返回 E_OK（不检查目标是否为目录），
    // 因此实际触发的是 Backup() 失败（ENOTDIR: 无法在普通文件路径下创建 DB 文件）。
    // 特定 HDC 条件直接进入兼容路径，无法在同名普通文件下创建 DB：返回 false。
    std::string tmpDir = "/data/test/backup/storage/media/local/files/.backup/backup/media_temp_rdb";
    EXPECT_EQ(BackupFileUtils::PreparePath(tmpDir + "/placeholder"), E_OK);
    MediaFileUtils::DeleteDir(tmpDir);
    std::ofstream file(tmpDir);
    EXPECT_TRUE(file.is_open());
    file.close();

    EXPECT_FALSE(restoreService->BackupPreprocess());
    EXPECT_TRUE(restoreService->dirMappingList_.empty());

    MediaFileUtils::DeleteFile(tmpDir);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    restoreService->backupRestoreDir_ = "";
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_is_table_exist_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_is_table_exist_001");
    auto rdbStore = g_rdbStore->GetRaw();
    EXPECT_TRUE(rdbStore != nullptr);

    bool ret = false;
    EXPECT_TRUE(BackupDatabaseUtils::isTableExist(rdbStore,
        ConfigInfoColumn::MEDIA_CONFIG_INFO_TABLE_NAME, ret));
    EXPECT_TRUE(ret);

    ret = false;
    EXPECT_FALSE(BackupDatabaseUtils::isTableExist(nullptr, "invalid_table_name", ret));
    EXPECT_FALSE(ret);

    ret = false;
    EXPECT_TRUE(BackupDatabaseUtils::isTableExist(rdbStore,
        "invalid_table_name", ret));
    EXPECT_FALSE(ret);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_invalidate_hdc_cloud_data_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_invalidate_hdc_cloud_data_001");

    restoreService->mediaLibraryRdb_ = nullptr;
    EXPECT_FALSE(restoreService->InvalidateHdcCloudData(restoreService->mediaLibraryRdb_));

    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    EXPECT_TRUE(restoreService->InvalidateHdcCloudData(restoreService->mediaLibraryRdb_));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Test interface: CloneRestore::MarkShareAssetsInvalid
 * Test content: null rdbStore returns false; valid rdbStore marks shared assets (position=INVALID, is_temp=1).
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_mark_share_assets_invalid_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_mark_share_assets_invalid_001");

    restoreService->mediaLibraryRdb_ = nullptr;
    EXPECT_FALSE(restoreService->MarkShareAssetsInvalid(restoreService->mediaLibraryRdb_));

    CloneSource cloneSource;
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    restoreService->mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    EXPECT_TRUE(restoreService->MarkShareAssetsInvalid(restoreService->mediaLibraryRdb_));

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_temp_db_backup_helpers_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_temp_db_backup_helpers_001");
    constexpr int64_t threshold = 5LL * 1024 * 1024 * 1024;
    constexpr int64_t dbSize = 100LL * 1024 * 1024;
    constexpr int64_t walSize = 10LL * 1024 * 1024;

    EXPECT_FALSE(restoreService->IsEnoughFreeSpaceForBackup(threshold + dbSize + walSize, dbSize, walSize));
    EXPECT_TRUE(restoreService->IsEnoughFreeSpaceForBackup(threshold + dbSize + walSize + 1, dbSize, walSize));

    std::string backupRestoreDir = restoreService->backupRestoreDir_;
    restoreService->backupRestoreDir_.clear();
    EXPECT_FALSE(restoreService->CleanupTempBackupDir());
    restoreService->backupRestoreDir_ = backupRestoreDir;

    EXPECT_TRUE(restoreService->ReportBackupDbPerf(dbSize, 1, true));
    EXPECT_FALSE(restoreService->ReportBackupDbPerf(-1, 1, false));
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_current_clone_config_info_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_current_clone_config_info_001");
    CloneRestoreConfigInfo expectedConfigInfo;
    auto config = restoreService->GetCurrentDeviceCloneConfigInfo();
    EXPECT_EQ(config.switchStatus, SwitchStatus::NONE);
    EXPECT_FALSE(config.isValid);
    EXPECT_TRUE(config.deviceId.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_get_hdc_device_id_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_get_hdc_device_id_001");
    std::string deviceId;
    bool ret = SettingsDataManager::GetHdcDeviceId(deviceId);
    EXPECT_FALSE(ret);
    EXPECT_TRUE(deviceId.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_deleteExistMapping_test_001, TestSize.Level2) {
    MEDIA_INFO_LOG("Start medialibrary_deleteExistMapping_test_001");
    ClassifyRestore classifyRestore;

    // Test case 1: Empty fileIds vector
    std::vector<int32_t> fileIds;
    classifyRestore.DeleteExistMapping(fileIds);

    // Test case 2: Non-empty fileIds vector, successful SQL execution
    fileIds = {1, 2, 3};
    classifyRestore.DeleteExistMapping(fileIds);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_processCategoryAlbum_test_001, TestSize.Level2) {
    MEDIA_INFO_LOG("Start medialibrary_processCategoryAlbum_test_001");
    ClassifyRestore classifyRestore;

    // Test case 1: Normal execution of ProcessCategoryAlbums
    classifyRestore.ProcessCategoryAlbums();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_parseSubLabel_test_001, TestSize.Level2) {
    MEDIA_INFO_LOG("Start medialibrary_parseSubLabel_test_001");
    ClassifyRestore classifyRestore;
    // Test case 1: Empty subLabel
    std::vector<int32_t> labels = classifyRestore.ParseSubLabel("");
    EXPECT_TRUE(labels.empty());

    // Test case 2: subLabel with no brackets
    labels = classifyRestore.ParseSubLabel("1, 2, 3");
    ASSERT_EQ(labels.size(), 3);
    EXPECT_EQ(labels[0], 1);
    EXPECT_EQ(labels[1], 2);
    EXPECT_EQ(labels[2], 3);

    // Test case 3: subLabel with brackets
    labels = classifyRestore.ParseSubLabel("[1, 2, 3]");
    ASSERT_EQ(labels.size(), 3);
    EXPECT_EQ(labels[0], 1);
    EXPECT_EQ(labels[1], 2);
    EXPECT_EQ(labels[2], 3);

    // Test case 4: subLabel with leading and trailing spaces
    labels = classifyRestore.ParseSubLabel(" 1, 2 , 3 ");
    ASSERT_EQ(labels.size(), 3);
    EXPECT_EQ(labels[0], 1);
    EXPECT_EQ(labels[1], 2);
    EXPECT_EQ(labels[2], 3);

    // Test case 5: subLabel with non-numeric content
    labels = classifyRestore.ParseSubLabel("1, two, 3");
    ASSERT_EQ(labels.size(), 2);
    EXPECT_EQ(labels[0], 1);
    EXPECT_EQ(labels[1], 3);

    // Test case 6: subLabel with only spaces and commas
    labels = classifyRestore.ParseSubLabel(" , , ");
    EXPECT_TRUE(labels.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_getAggregateTypes_test_001, TestSize.Level2) {
    MEDIA_INFO_LOG("Start medialibrary_getAggregateTypes_test_001");
    // Test case 1: labels are empty
    ClassifyRestore classifyRestore;
    std::unordered_set<int32_t> aggregates = classifyRestore.GetAggregateTypes({});
    EXPECT_TRUE(aggregates.empty());

    // Test case 2: labels are not empty, and the variable is in AGGREGATE_MAPPING_TABLE
    aggregates = classifyRestore.GetAggregateTypes({4});
    EXPECT_FALSE(aggregates.empty());
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_collectAlbumInfo_test_001, TestSize.Level2) {
    MEDIA_INFO_LOG("Start medialibrary_collectAlbumInfo_test_001");
    ClassifyRestore classifyRestore;
    // Test case 3: fileIdNew is greater than 0, categoryId is not INVALID_LABEL, and labels are not empty and non-valid
    classifyRestore.albumAssetMap_.clear();
    classifyRestore.CollectAlbumInfo(1, 1, {1, 2, 3});
    EXPECT_EQ(classifyRestore.albumAssetMap_.size(), 4);
    EXPECT_EQ(classifyRestore.albumAssetMap_["1"].size(), 1);
    EXPECT_EQ(classifyRestore.albumAssetMap_["2"].size(), 1);
    EXPECT_EQ(classifyRestore.albumAssetMap_["3"].size(), 1);

    // Test case 4: fileIdNew is greater than 0, categoryId is INVALID_LABEL, and labels are not empty but valid
    classifyRestore.albumAssetMap_.clear();
    classifyRestore.CollectAlbumInfo(1, -2, {4, 5, 6});
    EXPECT_EQ(classifyRestore.albumAssetMap_.size(), 4);
    EXPECT_EQ(classifyRestore.albumAssetMap_["4"].size(), 1);
    EXPECT_EQ(classifyRestore.albumAssetMap_["5"].size(), 1);
    EXPECT_EQ(classifyRestore.albumAssetMap_["6"].size(), 1);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_ensureClassifyAlbumId_test_001, TestSize.Level2) {
    MEDIA_INFO_LOG("Start medialibrary_ensureClassifyAlbumId_test_001");
    ClassifyRestore classifyRestore;
    CloneSource cloneSource;
    
    // Test case 1: albumName is not in the cache and mediaLibraryRdb_ is nullptr
    classifyRestore.albumIdCache_.clear();
    classifyRestore.mediaLibraryRdb_ = nullptr;
    int32_t albumId = classifyRestore.EnsureClassifyAlbumId("testAlbum");
    EXPECT_FALSE(albumId == 123);

    // Test case 2: albumName is in the cache and mediaLibraryRdb_ is nullptr
    classifyRestore.albumIdCache_.clear();
    classifyRestore.albumIdCache_["testAlbum"] = 123;
    classifyRestore.mediaLibraryRdb_ = nullptr;
    albumId = classifyRestore.EnsureClassifyAlbumId("testAlbum");
    EXPECT_EQ(albumId, 123);

    // Test case 3: albumName is not in the cache and mediaLibraryRdb_ is not nullptr
    classifyRestore.albumIdCache_.clear();
    classifyRestore.mediaLibraryRdb_ = g_rdbStore->GetRaw();
    albumId = classifyRestore.EnsureClassifyAlbumId("testAlbum");
    EXPECT_FALSE(albumId == 123);

    classifyRestore.albumIdCache_.clear();
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    classifyRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    albumId = classifyRestore.EnsureClassifyAlbumId("testAlbum");
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    EXPECT_FALSE(albumId == 123);

    // Test case 4: albumName is in the cache and mediaLibraryRdb_ is not nullptr
    classifyRestore.albumIdCache_.clear();
    classifyRestore.albumIdCache_["testAlbum"] = 123;
    albumId = classifyRestore.EnsureClassifyAlbumId("testAlbum");
    EXPECT_EQ(albumId, 123);
}

HWTEST_F(MediaLibraryBackupCloneTest, InsertAlbumMappings_Test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start InsertAlbumMappings_Test_001");
    ClassifyRestore classifyRestore;
 
    // Test case 1: value is empty
    std::vector<NativeRdb::ValuesBucket> emptyValues;
    classifyRestore.InsertAlbumMappings(emptyValues);
 
    // Test case 2: value is not empty
    NativeRdb::ValuesBucket someValues;
    std::vector<NativeRdb::ValuesBucket> Values{someValues};
    classifyRestore.InsertAlbumMappings(Values);
}
 
HWTEST_F(MediaLibraryBackupCloneTest, CreateOrUpdateCategoryAlbums_Test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start CreateOrUpdateCategoryAlbums_Test_001");
    ClassifyRestore classifyRestore;
 
    // Test case 1: albumAssetMap_ is empty
    classifyRestore.albumAssetMap_.clear();
    classifyRestore.CreateOrUpdateCategoryAlbums();
    
    // Test case 2: albumAssetMap_ is not empty, but all entries have empty asset lists
    classifyRestore.albumAssetMap_ = { { "category1", {} }, { "category2", {} } };
    classifyRestore.CreateOrUpdateCategoryAlbums();
    EXPECT_TRUE(classifyRestore.albumAssetMap_.empty());
 
    // Test case 3: albumAssetMap_ is not empty, and some entries have non-empty asset lists
    classifyRestore.albumIdCache_["category1"] = 1;
    classifyRestore.albumIdCache_["category2"] = -4;
    classifyRestore.albumAssetMap_ = { { "category1", { 1, 2, 3 } }, { "category2", { -4, -5 } } };
    classifyRestore.CreateOrUpdateCategoryAlbums();
    EXPECT_TRUE(classifyRestore.albumAssetMap_.empty());

    // Test case 4: albumAssetMap_ is not empty, and some entries have large asset lists
    std::unordered_set<int32_t> assetList;
    assetList.reserve(500);
    std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> dist(0, 1000);
    std::generate_n(std::inserter(assetList, assetList.end()), 500, [&]() {
        return dist(rng);
    });
    classifyRestore.albumAssetMap_ = { { "category1", assetList}, { "category2", assetList} };
    classifyRestore.CreateOrUpdateCategoryAlbums();
    EXPECT_TRUE(classifyRestore.albumAssetMap_.empty());
}
 
HWTEST_F(MediaLibraryBackupCloneTest, EnsureSpecialAlbums_Test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start EnsureSpecialAlbums_Test_001");
    ClassifyRestore classifyRestore;
 
    // Test case 1: Normal execution of EnsureSpecialAlbums
    classifyRestore.EnsureSpecialAlbums();
}
 
HWTEST_F(MediaLibraryBackupCloneTest, EnsureSelfieAlbum_Test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start EnsureSelfieAlbum_Test_001");
    ClassifyRestore classifyRestore;
    CloneSource cloneSource;
 
    // Test case 1: mediaLibraryRdb_ is nullptr
    classifyRestore.mediaLibraryRdb_ = nullptr;
    classifyRestore.EnsureSelfieAlbum();
    
    // Test case 2: mediaLibraryRdb_ is not nullptr
    classifyRestore.mediaLibraryRdb_ = g_rdbStore->GetRaw();
    classifyRestore.EnsureSelfieAlbum();
 
    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    classifyRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    classifyRestore.EnsureSelfieAlbum();
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, EnsureUserCommentAlbum_Test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start EnsureUserCommentAlbum_Test_001");
    ClassifyRestore classifyRestore;
    CloneSource cloneSource;

    // Test case 1: mediaLibraryRdb_ is nullptr
    classifyRestore.EnsureUserCommentAlbum();

    classifyRestore.mediaLibraryRdb_ = nullptr;
    classifyRestore.EnsureUserCommentAlbum();

    // Test case 2: mediaLibraryRdb_ is not nullptr
    classifyRestore.mediaLibraryRdb_ = g_rdbStore->GetRaw();
    classifyRestore.EnsureUserCommentAlbum();

    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    classifyRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    classifyRestore.EnsureUserCommentAlbum();
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_handle_ocr_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_handle_ocr_test_001");
    ClassifyRestore classifyRestore;
    CloneSource cloneSource;

    // Test case 1: unordered_map is not empty
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    classifyRestore.mediaLibraryRdb_ = g_rdbStore->GetRaw();

    // Test case 2: subLabelMap contains entries but none with PhotoLabel::ID_CARD
    std::unordered_map<int32_t, std::vector<int32_t>> subLabelMapWithoutIdCard = {
        {1, {10, 20}},
        {2, {30, 40}}
    };
    classifyRestore.HandleOcr(subLabelMapWithoutIdCard);

    // Test case 2: subLabelMap contains entries with PhotoLabel::ID_CARD
    std::unordered_map<int32_t, std::vector<int32_t>> subLabelMapWithIdCard = {
        {1, {static_cast<int32_t>(PhotoLabel::ID_CARD), 20}},
        {2, {30, static_cast<int32_t>(PhotoLabel::ID_CARD)}}
    };
    classifyRestore.HandleOcr(subLabelMapWithIdCard);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_handle_ocr_helper_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_handle_ocr_helper_test_001");
    ClassifyRestore classifyRestore_;
 
    // Test case 1: vector is not empty
    std::vector<int32_t> vec(100);
    CloneSource cloneSource;
    vector<string> tableList = { PhotoColumn::PHOTOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    classifyRestore_.mediaLibraryRdb_ = g_rdbStore->GetRaw();
    classifyRestore_.HandleOcrHelper(vec);
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_add_id_card_album_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_add_id_card_album_test_001");
    std::string query_sql = "SELECT count(1) AS count FROM AnalysisAlbum WHERE album_name 5004";
    std::unordered_set<int32_t> file_id_test_set;
    ClassifyRestore classifyRestore;
    CloneSource cloneSource;

    // Test case 1: mediaLibraryRdb_ is not nullptr
    classifyRestore.mediaLibraryRdb_ = g_rdbStore->GetRaw();
    classifyRestore.AddIdCardAlbum(OcrAggregateType::BACK_CARD, file_id_test_set);

    std::vector<std::string> tableList = {PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    classifyRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    classifyRestore.AddIdCardAlbum(OcrAggregateType::BACK_CARD, file_id_test_set);
    auto result = classifyRestore.mediaLibraryRdb_->QuerySql(query_sql);
    EXPECT_FALSE(GetInt32Val("count", result) > 0);
}

void TestBuildDbPathByUserIdAndDbName(int32_t userId, const std::string &dbName, const std::string &expectedDbPath)
{
    OthersCloneRestore othersClone(OTHERS_PHONE_CLONE_RESTORE, "", "");
    othersClone.userId_ = userId;
    std::string dbPath = othersClone.BuildDbPath(dbName);
    EXPECT_EQ(dbPath, expectedDbPath);
}

/*
 * Test interface: OthersCloneRestore::BuildDbPath
 * Test content: Test building database path for main user with photo_MediaInfo.db
 * Covered branches: UserId::MAIN, photo database path construction
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_BuildDbPath_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_BuildDbPath_001");
    TestBuildDbPathByUserIdAndDbName(OthersCloneRestore::UserId::MAIN, "photo_MediaInfo.db",
        "/storage/media/local/files/.backup/restore/storage/emulated/0/photo_MediaInfo.db");
    MEDIA_INFO_LOG("End medialibrary_backup_others_clone_BuildDbPath_001");
}

/*
 * Test interface: OthersCloneRestore::BuildDbPath
 * Test content: Test building database path for main user with photo_sd_MediaInfo.db (SD card)
 * Covered branches: UserId::MAIN, SD card database path construction
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_BuildDbPath_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_BuildDbPath_002");
    TestBuildDbPathByUserIdAndDbName(OthersCloneRestore::UserId::MAIN, "photo_sd_MediaInfo.db",
        "/storage/media/local/files/.backup/restore/photo_sd_MediaInfo.db");
    MEDIA_INFO_LOG("End medialibrary_backup_others_clone_BuildDbPath_002");
}

/*
 * Test interface: OthersCloneRestore::BuildDbPath
 * Test content: Test building database path for private user with video_sd_MediaInfo.db (SD card)
 * Covered branches: UserId::PRIVATE, SD card video database path construction
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_BuildDbPath_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_BuildDbPath_003");
    TestBuildDbPathByUserIdAndDbName(OthersCloneRestore::UserId::PRIVATE, "video_sd_MediaInfo.db",
        "/storage/media/local/files/.backup/restore/video_sd_MediaInfo.db");
    MEDIA_INFO_LOG("End medialibrary_backup_others_clone_BuildDbPath_003");
}

/*
 * Test interface: OthersCloneRestore::BuildDbPath
 * Test content: Test building database path for private user with video_MediaInfo.db
 * Covered branches: UserId::PRIVATE, video database path construction with emulated storage
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_others_clone_BuildDbPath_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_others_clone_BuildDbPath_004");
    TestBuildDbPathByUserIdAndDbName(OthersCloneRestore::UserId::PRIVATE, "video_MediaInfo.db",
        "/storage/media/local/files/.backup/restore/storage/emulated/10/video_MediaInfo.db");
    MEDIA_INFO_LOG("End medialibrary_backup_others_clone_BuildDbPath_004");
}

/*
 * Test interface: CloneRestore::UpdatePreStatusForSamePhotos
 * Test content: Verify package_name is NOT modified for same photos across restore.
 * Covered behavior: after FillPackageNameValues was removed, UpdatePreStatusForSamePhotos no
 * longer touches package_name; every row keeps the value already present in the target table.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_update_package_name_for_same_photos_test_001,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_update_package_name_for_same_photos_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});

    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    auto newRdbStore = cloneSource.cloneStorePtr_;

    newRdbStore->ExecuteSql("INSERT INTO Photos (file_id, package_name) VALUES (?, ?)", {1337, "package_name_1"});
    newRdbStore->ExecuteSql("INSERT INTO Photos (file_id, package_name) VALUES (?, ?)", {1338, "package_name_2"});
    newRdbStore->ExecuteSql("INSERT INTO Photos (file_id, package_name) VALUES (?, ?)", {1339, "package_name_3"});
    newRdbStore->ExecuteSql("INSERT INTO Photos (file_id, package_name) VALUES (?, ?)", {1340, "package_name_4"});
    newRdbStore->ExecuteSql("INSERT INTO Photos (file_id) VALUES (?)", {1341});
    newRdbStore->ExecuteSql("INSERT INTO Photos (file_id, package_name) VALUES (?, ?)", {1342, ""});

    vector<FileInfo> oldFiles = {
        { .isNew = true, .fileIdNew = 1337, .originalPackageName = "new_package_name_1" }, // Negative Case
        { .isNew = false, .fileIdNew = -1, .originalPackageName = "new_package_name_2" }, // Negative Case
        { .isNew = false, .fileIdNew = 1339, .originalPackageName = "" }, // Negative Case
        { .isNew = false, .fileIdNew = 1340, .originalPackageName = "new_package_name_4",
          .newPackageName = "package_name_4" }, // Negative Case
        { .isNew = false, .fileIdNew = 1341, .originalPackageName = "new_package_name_5" }, // Positive Case
        { .isNew = false, .fileIdNew = 1342, .originalPackageName = "new_package_name_6" }, // Positive Case
    };

    cloneRestore.UpdatePreStatusForSamePhotos(oldFiles);

    // UpdatePreStatusForSamePhotos no longer updates package_name, so every row must keep the
    // package_name that was already stored in the target table before the call.
    auto verifyPackageNameUnchanged = [&](int32_t fileId, const std::string &expected) {
        auto resultSet = newRdbStore->QuerySql("SELECT package_name FROM Photos WHERE file_id = ?", {fileId});
        ASSERT_NE(resultSet, nullptr);
        ASSERT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);

        string packageName;
        resultSet->GetString(0, packageName);
        EXPECT_EQ(packageName, expected);
        resultSet->Close();
    };

    verifyPackageNameUnchanged(1337, "package_name_1"); // isNew == true, skipped, value untouched
    verifyPackageNameUnchanged(1338, "package_name_2"); // fileIdNew <= 0, skipped, value untouched
    verifyPackageNameUnchanged(1339, "package_name_3"); // originalPackageName empty, value untouched
    verifyPackageNameUnchanged(1340, "package_name_4"); // newPackageName set, value untouched
    verifyPackageNameUnchanged(1341, ""); // inserted without package_name, untouched
    verifyPackageNameUnchanged(1342, ""); // inserted with empty package_name, untouched

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Helpers below verify the two refactored consolidating methods:
 *   UpdatePreStatusForSamePhotos      (merged from UpdateRiskStatusForSamePhotos +
 *                                      UpdatePackageNameForSamePhotos + PrevailUUIDForSamePhotos)
 *   UpdateMergedStatusForSamePhotos   (merged from UpdateMergedThumbnailStatusForSamePhotos +
 *                                      UpdatePositionForMergedCloudDuplicates)
 * Each case maps to a branch of the corresponding pre-refactor method.
 */
static int32_t QueryIntVal(const shared_ptr<NativeRdb::RdbStore> &rdb, const string &sql)
{
    auto rs = rdb->QuerySql(sql);
    if (rs == nullptr || rs->GoToFirstRow() != NativeRdb::E_OK) {
        return 0;
    }
    int32_t v = 0;
    rs->GetInt(0, v);
    rs->Close();
    return v;
}

static int64_t QueryLongVal(const shared_ptr<NativeRdb::RdbStore> &rdb, const string &sql)
{
    auto rs = rdb->QuerySql(sql);
    if (rs == nullptr || rs->GoToFirstRow() != NativeRdb::E_OK) {
        return -1;
    }
    int64_t v = 0;
    rs->GetLong(0, v);
    rs->Close();
    return v;
}

static string QueryStrVal(const shared_ptr<NativeRdb::RdbStore> &rdb, const string &sql)
{
    auto rs = rdb->QuerySql(sql);
    if (rs == nullptr || rs->GoToFirstRow() != NativeRdb::E_OK) {
        return "";
    }
    string v;
    rs->GetString(0, v);
    rs->Close();
    return v;
}

/*
 * Pre-refactor: UpdateRiskStatusForSamePhotos
 * Branch: invalid rows (fileIdNew <= 0 / isNew) are skipped, risk status untouched.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_skip_invalid_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_skip_invalid_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, photo_risk_status, is_critical) VALUES (2001, 0, 0);"),
        E_OK);

    FileInfo a; a.fileIdNew = -1; a.isNew = false;
    a.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS);
    FileInfo b; b.fileIdNew = 2001; b.isNew = true;
    b.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::REJECTED);
    std::vector<FileInfo> infos = {a, b};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryIntVal(db, "SELECT photo_risk_status FROM Photos WHERE file_id = 2001"), 0);
    EXPECT_EQ(QueryIntVal(db, "SELECT is_critical FROM Photos WHERE file_id = 2001"), 0);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdateRiskStatusForSamePhotos
 * Branch: source db has no risk column (canUpdateRisk == false) -> risk fields skipped, and the
 * consolidated UPDATE no longer applies package_name; only unique_id is still updated for the same row.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_src_no_risk_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_src_no_risk_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = nullptr; // no source risk column available
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql(
        "INSERT INTO Photos (file_id, photo_risk_status, is_critical, package_name, unique_id, media_type) "
        "VALUES (2002, 0, 0, '', '', " +
        std::to_string(MediaType::MEDIA_TYPE_IMAGE) + ");"), E_OK);

    FileInfo info;
    info.fileIdNew = 2002;
    info.isNew = false;
    info.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS);
    info.originalPackageName = "pkg.no.risk";
    info.uuid = "uuid.no.risk";
    info.fileType = MediaType::MEDIA_TYPE_IMAGE;
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryIntVal(db, "SELECT photo_risk_status FROM Photos WHERE file_id = 2002"), 0);
    EXPECT_EQ(QueryIntVal(db, "SELECT is_critical FROM Photos WHERE file_id = 2002"), 0);
    EXPECT_EQ(QueryStrVal(db, "SELECT package_name FROM Photos WHERE file_id = 2002"), "");
    EXPECT_EQ(QueryStrVal(db, "SELECT unique_id FROM Photos WHERE file_id = 2002"), "uuid.no.risk");
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdateRiskStatusForSamePhotos
 * Branch: photoRiskStatus == UNIDENTIFIED -> FillRiskStatusValues returns false and, with no other
 * fields to fill, the row is skipped entirely (no UPDATE issued).
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_risk_unidentified_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_risk_unidentified_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, photo_risk_status, is_critical) VALUES (2003, 0, 0);"),
        E_OK);

    FileInfo info;
    info.fileIdNew = 2003;
    info.isNew = false;
    info.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::UNIDENTIFIED);
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryIntVal(db, "SELECT photo_risk_status FROM Photos WHERE file_id = 2003"), 0);
    EXPECT_EQ(QueryIntVal(db, "SELECT is_critical FROM Photos WHERE file_id = 2003"), 0);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdateRiskStatusForSamePhotos
 * Branch: photoRiskStatus == SUSPICIOUS -> risk updated, is_critical = 1.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_risk_suspicious_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_risk_suspicious_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, photo_risk_status, is_critical) VALUES (2004, 0, 0);"),
        E_OK);

    FileInfo info;
    info.fileIdNew = 2004;
    info.isNew = false;
    info.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS);
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryIntVal(db, "SELECT photo_risk_status FROM Photos WHERE file_id = 2004"),
        static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS));
    EXPECT_EQ(QueryIntVal(db, "SELECT is_critical FROM Photos WHERE file_id = 2004"), 1);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdateRiskStatusForSamePhotos
 * Branch: photoRiskStatus == REJECTED -> risk updated, is_critical = 1.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_risk_rejected_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_risk_rejected_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, photo_risk_status, is_critical) VALUES (2005, 0, 0);"),
        E_OK);

    FileInfo info;
    info.fileIdNew = 2005;
    info.isNew = false;
    info.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::REJECTED);
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryIntVal(db, "SELECT photo_risk_status FROM Photos WHERE file_id = 2005"),
        static_cast<int32_t>(PhotoRiskStatus::REJECTED));
    EXPECT_EQ(QueryIntVal(db, "SELECT is_critical FROM Photos WHERE file_id = 2005"), 1);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdateRiskStatusForSamePhotos
 * Branch: non-critical risk status (e.g. APPROVED) -> risk updated, is_critical = 0.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_risk_non_critical_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_risk_non_critical_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, photo_risk_status, is_critical) VALUES (2006, 0, 1);"),
        E_OK);

    FileInfo info;
    info.fileIdNew = 2006;
    info.isNew = false;
    info.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::APPROVED);
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryIntVal(db, "SELECT photo_risk_status FROM Photos WHERE file_id = 2006"),
        static_cast<int32_t>(PhotoRiskStatus::APPROVED));
    EXPECT_EQ(QueryIntVal(db, "SELECT is_critical FROM Photos WHERE file_id = 2006"), 0);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: PrevailUUIDForSamePhotos
 * Branch: media_type is neither IMAGE nor VIDEO (and src has no risk column) -> unique_id not
 * written and package_name is no longer updated either, so no UPDATE is issued; both columns
 * keep the values already present in the target table.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_uuid_skip_audio_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_uuid_skip_audio_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = nullptr;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql(
        "INSERT INTO Photos (file_id, package_name, unique_id, media_type) VALUES (2007, '', NULL, " +
        std::to_string(MediaType::MEDIA_TYPE_AUDIO) + ");"), E_OK);

    FileInfo info;
    info.fileIdNew = 2007;
    info.isNew = false;
    info.fileType = MediaType::MEDIA_TYPE_AUDIO;
    info.originalPackageName = "pkg.audio";
    info.uuid = "uuid.audio";
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryStrVal(db, "SELECT package_name FROM Photos WHERE file_id = 2007"), "");
    EXPECT_EQ(QueryStrVal(db, "SELECT unique_id FROM Photos WHERE file_id = 2007"), "");
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: PrevailUUIDForSamePhotos
 * Branch: dest already has a valid unique_id -> not overwritten (guard moved from SQL WHERE to memory).
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_uuid_no_overwrite_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_uuid_no_overwrite_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = nullptr;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql(
        "INSERT INTO Photos (file_id, unique_id, media_type) VALUES (2008, 'existing.uuid', " +
        std::to_string(MediaType::MEDIA_TYPE_IMAGE) + ");"), E_OK);

    FileInfo info;
    info.fileIdNew = 2008;
    info.isNew = false;
    info.fileType = MediaType::MEDIA_TYPE_IMAGE;
    info.uuid = "incoming.uuid";
    info.newUniqueId = "existing.uuid"; // mirrors value queried from dest db
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryStrVal(db, "SELECT unique_id FROM Photos WHERE file_id = 2008"), "existing.uuid");
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: PrevailUUIDForSamePhotos
 * Branch: dest unique_id == "-1" (sentinel for invalid) -> overwritten with incoming uuid.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_uuid_minus1_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_uuid_minus1_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = nullptr;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql(
        "INSERT INTO Photos (file_id, unique_id, media_type) VALUES (2009, '-1', " +
        std::to_string(MediaType::MEDIA_TYPE_IMAGE) + ");"), E_OK);

    FileInfo info;
    info.fileIdNew = 2009;
    info.isNew = false;
    info.fileType = MediaType::MEDIA_TYPE_IMAGE;
    info.uuid = "fresh.uuid";
    info.newUniqueId = "-1"; // mirrors value queried from dest db
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryStrVal(db, "SELECT unique_id FROM Photos WHERE file_id = 2009"), "fresh.uuid");
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdateRiskStatusForSamePhotos + PrevailUUIDForSamePhotos
 * Branch: risk and unique_id fillers return true -> they are accumulated into a single
 * ValuesBucket and applied by one UPDATE statement (package_name is no longer part of this path).
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_pre_status_combined_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_pre_status_combined_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    cloneRestore.mediaRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql(
        "INSERT INTO Photos (file_id, photo_risk_status, is_critical, package_name, unique_id, media_type) "
        "VALUES (2011, 0, 0, '', '', " + std::to_string(MediaType::MEDIA_TYPE_IMAGE) + ");"), E_OK);

    FileInfo info;
    info.fileIdNew = 2011;
    info.isNew = false;
    info.photoRiskStatus = static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS);
    info.originalPackageName = "pkg.combined";
    info.uuid = "uuid.combined";
    info.fileType = MediaType::MEDIA_TYPE_IMAGE;
    info.newUniqueId = ""; // dest empty -> unique_id writable
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdatePreStatusForSamePhotos(infos);

    EXPECT_EQ(QueryIntVal(db, "SELECT photo_risk_status FROM Photos WHERE file_id = 2011"),
        static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS));
    EXPECT_EQ(QueryIntVal(db, "SELECT is_critical FROM Photos WHERE file_id = 2011"), 1);
    EXPECT_EQ(QueryStrVal(db, "SELECT package_name FROM Photos WHERE file_id = 2011"), "");
    EXPECT_EQ(QueryStrVal(db, "SELECT unique_id FROM Photos WHERE file_id = 2011"), "uuid.combined");
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdatePositionForMergedCloudDuplicates
 * Branch: invalid rows (fileIdNew <= 0 / isNew) and no merged thumbnail -> hasUpdate == false,
 * no UPDATE issued, position untouched.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_merged_status_skip_invalid_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_merged_status_skip_invalid_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, position) VALUES (2051, 2);"), E_OK);

    FileInfo a; a.fileIdNew = -1; a.isNew = false; a.needVisible = true;
    a.needUpdatePositionToLocalAndCloud = true;
    FileInfo b; b.fileIdNew = 2051; b.isNew = true; b.needVisible = true;
    b.needUpdatePositionToLocalAndCloud = true;
    std::vector<FileInfo> infos = {a, b};
    cloneRestore.UpdateMergedStatusForSamePhotos(infos, true);

    EXPECT_EQ(QueryIntVal(db, "SELECT position FROM Photos WHERE file_id = 2051"), 2);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdatePositionForMergedCloudDuplicates
 * Branch: !needVisible (or !needUpdatePositionToLocalAndCloud) -> FillMergedPhotoValues returns false.
 * With no merged thumbnail either, hasUpdate == false and position is not touched.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_merged_status_pos_skip_flags_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_merged_status_pos_skip_flags_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, position) VALUES (2052, 2);"), E_OK);

    FileInfo info;
    info.fileIdNew = 2052;
    info.isNew = false;
    info.needVisible = false; // blocks FillMergedPhotoValues and FillMergedThumbnailValues
    info.needUpdatePositionToLocalAndCloud = true;
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdateMergedStatusForSamePhotos(infos, true);

    EXPECT_EQ(QueryIntVal(db, "SELECT position FROM Photos WHERE file_id = 2052"), 2);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdatePositionForMergedCloudDuplicates (cloud path via UpdateMergedStatus(false))
 * Branch: updatePosition == false -> FillMergedPhotoValues is never called; with no merged thumbnail
 * the row is skipped and position stays as-is.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_merged_status_cloud_no_pos_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_merged_status_cloud_no_pos_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, position) VALUES (2053, 2);"), E_OK);

    FileInfo info;
    info.fileIdNew = 2053;
    info.isNew = false;
    info.needVisible = true;
    info.needUpdatePositionToLocalAndCloud = true;
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdateMergedStatusForSamePhotos(infos, false);

    EXPECT_EQ(QueryIntVal(db, "SELECT position FROM Photos WHERE file_id = 2053"), 2);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdatePositionForMergedCloudDuplicates
 * Branch: needVisible && needUpdatePositionToLocalAndCloud -> position set to LOCAL_AND_CLOUD,
 * composite_display_status written, and local_asset_size taken from newMediaSize when the pre-queried
 * effect mode is not IMAGE_ONLY (avoids the stat() syscall of the old CASE-WHEN SQL).
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_merged_status_pos_updated_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_merged_status_pos_updated_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    // dest `size` mirrors what BatchQueryPhoto would pre-query into newMediaSize, so the
    // pre-refactor `ELSE media_size` branch and the refactored `newMediaSize` branch agree.
    ASSERT_EQ(db->ExecuteSql(
        "INSERT INTO Photos (file_id, position, local_asset_size, composite_display_status, size) "
        "VALUES (2054, 2, 0, 0, 12345);"), E_OK);

    FileInfo info;
    info.fileIdNew = 2054;
    info.isNew = false;
    info.needVisible = true;
    info.needUpdatePositionToLocalAndCloud = true;
    info.compositeDisplayStatus = 7;
    info.newEffectMode = static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT); // not IMAGE_ONLY
    info.newMediaSize = 12345;
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdateMergedStatusForSamePhotos(infos, true);

    EXPECT_EQ(QueryIntVal(db, "SELECT position FROM Photos WHERE file_id = 2054"),
        static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    EXPECT_EQ(QueryIntVal(db, "SELECT composite_display_status FROM Photos WHERE file_id = 2054"), 7);
    EXPECT_EQ(QueryLongVal(db, "SELECT local_asset_size FROM Photos WHERE file_id = 2054"), 12345);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Pre-refactor: UpdateMergedThumbnailStatusForSamePhotos
 * Branch: hasMergedLcdThumbnail == true -> FillMergedThumbnailValues returns true, lcd_visit_time is
 * stamped and thumb_status resolved from (non-existent) thumbnail files -> NOT_ALL.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_merged_status_thumb_updated_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_merged_status_thumb_updated_test_001");
    CloneSource cloneSource;
    Init(cloneSource, TEST_BACKUP_DB_PATH, {PhotoColumn::PHOTOS_TABLE});
    CloneRestore cloneRestore;
    cloneRestore.mediaLibraryRdb_ = cloneSource.cloneStorePtr_;
    auto db = cloneSource.cloneStorePtr_;
    ASSERT_EQ(db->ExecuteSql("INSERT INTO Photos (file_id, thumb_status, lcd_visit_time) VALUES (2055, 0, 0);"),
        E_OK);

    FileInfo info;
    info.fileIdNew = 2055;
    info.isNew = false;
    info.needVisible = true;
    info.needUpdatePositionToLocalAndCloud = false; // isolate the thumbnail branch
    info.hasMergedLcdThumbnail = true;
    info.cloudPath = "/cloud/path/2055.jpg";
    std::vector<FileInfo> infos = {info};
    cloneRestore.UpdateMergedStatusForSamePhotos(infos, true);

    EXPECT_EQ(QueryIntVal(db, "SELECT thumb_status FROM Photos WHERE file_id = 2055"),
        RESTORE_THUMBNAIL_STATUS_NOT_ALL);
    EXPECT_EQ(QueryIntVal(db, "SELECT lcd_visit_time FROM Photos WHERE file_id = 2055"),
        RESTORE_LCD_VISIT_TIME_SUCCESS);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
}

/*
 * Test interface: MediaLibraryPhotoOperations::StorePhotoExtInfo
 * Branch: lcdUsingStatus == nullopt and no ext row exists -> insert a new row with thumb_astc /
 * thumbnail_size / editdata_size, lcd_using_status keeps its column default.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_store_photo_ext_nullopt_insert_test_001,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_store_photo_ext_nullopt_insert_test_001");
    auto db = g_rdbStore->GetRaw();
    ASSERT_NE(db, nullptr);
    ASSERT_EQ(db->ExecuteSql("DELETE FROM tab_photos_ext WHERE photo_id = 2056;"), E_OK);
    string cloudPath = MediaPathUtils::GetDir(MediaPathType::CLOUD_PHOTO, AdaptAccount::YES) + "2056.jpg";

    MediaLibraryPhotoOperations::StorePhotoExtInfo("2056", cloudPath, std::nullopt, 5);

    EXPECT_EQ(QueryIntVal(db, "SELECT COUNT(*) FROM tab_photos_ext WHERE photo_id = 2056"), 1);
    EXPECT_EQ(QueryIntVal(db, "SELECT thumb_astc FROM tab_photos_ext WHERE photo_id = 2056"), 5);
    EXPECT_EQ(QueryIntVal(db, "SELECT lcd_using_status FROM tab_photos_ext WHERE photo_id = 2056"), 0);
    EXPECT_EQ(QueryLongVal(db, "SELECT thumbnail_size FROM tab_photos_ext WHERE photo_id = 2056"), 0);
    EXPECT_EQ(QueryLongVal(db, "SELECT editdata_size FROM tab_photos_ext WHERE photo_id = 2056"), 0);
    ASSERT_EQ(db->ExecuteSql("DELETE FROM tab_photos_ext WHERE photo_id = 2056;"), E_OK);
}

/*
 * Test interface: MediaLibraryPhotoOperations::StorePhotoExtInfo
 * Branch: lcdUsingStatus == nullopt and ext row already exists -> upsert updates thumb_astc,
 * thumbnail_size and editdata_size, lcd_using_status is NOT overwritten.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_store_photo_ext_nullopt_update_test_002,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_store_photo_ext_nullopt_update_test_002");
    auto db = g_rdbStore->GetRaw();
    ASSERT_NE(db, nullptr);
    ASSERT_EQ(db->ExecuteSql("DELETE FROM tab_photos_ext WHERE photo_id = 2057;"), E_OK);
    ASSERT_EQ(db->ExecuteSql("INSERT INTO tab_photos_ext (photo_id, lcd_using_status, thumb_astc) "
        "VALUES (2057, 9, 1);"), E_OK);
    string cloudPath = MediaPathUtils::GetDir(MediaPathType::CLOUD_PHOTO, AdaptAccount::YES) + "2057.jpg";

    MediaLibraryPhotoOperations::StorePhotoExtInfo("2057", cloudPath, std::nullopt, 5);

    EXPECT_EQ(QueryIntVal(db, "SELECT lcd_using_status FROM tab_photos_ext WHERE photo_id = 2057"), 9);
    EXPECT_EQ(QueryIntVal(db, "SELECT thumb_astc FROM tab_photos_ext WHERE photo_id = 2057"), 5);
    ASSERT_EQ(db->ExecuteSql("DELETE FROM tab_photos_ext WHERE photo_id = 2057;"), E_OK);
}

/*
 * Test interface: MediaLibraryPhotoOperations::StorePhotoExtInfo
 * Branch: lcdUsingStatus has a value -> all five columns are written on upsert.
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_store_photo_ext_with_lcd_test_003,
    TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_store_photo_ext_with_lcd_test_003");
    auto db = g_rdbStore->GetRaw();
    ASSERT_NE(db, nullptr);
    ASSERT_EQ(db->ExecuteSql("DELETE FROM tab_photos_ext WHERE photo_id = 2058;"), E_OK);
    ASSERT_EQ(db->ExecuteSql("INSERT INTO tab_photos_ext (photo_id, lcd_using_status, thumb_astc) "
        "VALUES (2058, 9, 1);"), E_OK);
    string cloudPath = MediaPathUtils::GetDir(MediaPathType::CLOUD_PHOTO, AdaptAccount::YES) + "2058.jpg";

    MediaLibraryPhotoOperations::StorePhotoExtInfo("2058", cloudPath, 7, 3);

    EXPECT_EQ(QueryIntVal(db, "SELECT lcd_using_status FROM tab_photos_ext WHERE photo_id = 2058"), 7);
    EXPECT_EQ(QueryIntVal(db, "SELECT thumb_astc FROM tab_photos_ext WHERE photo_id = 2058"), 3);
    ASSERT_EQ(db->ExecuteSql("DELETE FROM tab_photos_ext WHERE photo_id = 2058;"), E_OK);
}

std::map<int32_t, std::vector<string>> CreateGroupPhotoMap()
{
    std::map<int32_t, std::vector<string>> Map;
    for (int32_t i = 1; i <= GROUP_PHOTO_COUNT; ++i) {
        std::vector<string> photos;
        int32_t photoCount = (i % 4) + 1;
        for (int32_t j = 1; j <= photoCount; ++j) {
            photos.push_back(std::to_string(i + j));
        }
        Map[i] = photos;
    }
    return Map;
}

static void VerifyGroupPhotoRestore(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    string expectAlbumName, string expectGroup_tag, string expectTag_id, int32_t expectCount)
{
    if (!destRdb) {
        MEDIA_ERR_LOG("Destination RDB store is null for verification");
        return;
    }

    std::string querySql = "SELECT * FROM " + ANALYSIS_ALBUM_TABLE + " WHERE album_name = "
        + "'" + expectAlbumName + "'";
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(destRdb, querySql);
    ASSERT_NE(resultSet, nullptr) << "Failed to query destination DB for video face verification";

    int32_t index = -1;
    string currentAlbumName;
    string currentGroup_tag;
    string currentTag_id;
    int32_t currentCount = -1;
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        resultSet->GetColumnIndex("album_name", index);
        resultSet->GetString(index, currentAlbumName);
        resultSet->GetColumnIndex("group_tag", index);
        resultSet->GetString(index, currentGroup_tag);
        resultSet->GetColumnIndex("tag_id", index);
        resultSet->GetString(index, currentTag_id);
        resultSet->GetColumnIndex("count", index);
        resultSet->GetInt(index, currentCount);
    }
    EXPECT_EQ(expectAlbumName, currentAlbumName);
    EXPECT_EQ(expectGroup_tag, currentGroup_tag);
    EXPECT_EQ(expectTag_id, currentTag_id);
    EXPECT_EQ(expectCount, currentCount);

    resultSet->Close();
}

/*
 * Test interface: CloneGroupPhotoAlbum::BatchInsertWithRetry
 * Test content: Test batch insert with retry for group photo album
 * Covered branches: Empty values vector, batch insert retry logic
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_group_photo_album_restore_test001, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_clone_group_photo_album_restore_test001 start");
    CloneSource cloneSource;
    std::shared_ptr<NativeRdb::RdbStore> mediaLibraryRdb = cloneSource.cloneStorePtr_;
    std::shared_ptr<NativeRdb::RdbStore> galleryRdb = g_rdbStore->GetRaw();
    int32_t sceneCode = 0;
    std::string taskId = std::to_string(1704067200);
    CloneGroupPhotoAlbum cloneGroupPhotoAlbum(sceneCode, taskId, mediaLibraryRdb, galleryRdb);
    std::map<int32_t, std::vector<string>> groupPhotoMap = CreateGroupPhotoMap();
    cloneGroupPhotoAlbum.InsertAnalysisPhotoMap(groupPhotoMap);
    cloneGroupPhotoAlbum.ModifyGroupVersion(groupPhotoMap);
    std::vector<NativeRdb::ValuesBucket> values;
    int64_t rowNum = 0;
    int32_t ret = cloneGroupPhotoAlbum.BatchInsertWithRetry(ANALYSIS_ALBUM_TABLE, values, rowNum);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    EXPECT_EQ(ret, 0);
}

void InitTestDatabases(std::shared_ptr<NativeRdb::RdbStore> &mediaLibraryRdb,
    std::shared_ptr<NativeRdb::RdbStore> &galleryRdb)
{
    ExecuteSqls(galleryRdb, { "DROP TABLE IF EXISTS merge_tag;" });
    std::string gallerySql = string("CREATE TABLE IF NOT EXISTS merge_tag ") +
    "(_id INTEGER, tag_id TEXT, group_tag TEXT, tag_name TEXT, user_operation INTEGER, rename_operation TEXT,"
        "is_hidden INTEGER);";
    ExecuteSqls(galleryRdb, { gallerySql });

    std::vector<std::string> mediaSqls = {
        "DROP TABLE IF EXISTS tab_analysis_image_face;",
        "DROP TABLE IF EXISTS tab_analysis_face_tag;",
        "DROP TABLE IF EXISTS AnalysisPhotoMap;",
        "DROP TABLE IF EXISTS AnalysisAlbum;",
        "DROP TABLE IF EXISTS " + PhotoColumn::PHOTOS_TABLE + ";",
        CREATE_TAB_IMAGE_FACE,
        CREATE_TAB_FACE_TAG,
        CREATE_ANALYSIS_ALBUM_MAP,
        CREATE_ANALYSIS_ALBUM_FOR_ONCREATE,
        PhotoUpgrade::CREATE_PHOTO_TABLE,
    };

    ExecuteSqls(mediaLibraryRdb, mediaSqls);
}

void PrepareTestData(std::shared_ptr<NativeRdb::RdbStore> &mediaLibraryRdb,
    std::shared_ptr<NativeRdb::RdbStore> &galleryRdb)
{
        std::vector<std::string> mergeTagInserts = {
            "INSERT INTO merge_tag (_id, tag_id, group_tag, tag_name, user_operation, rename_operation, is_hidden) "
            "VALUES (1, 'tag_zhangsan|tag_lisi', 'tag_zhangsan|tag_lisi', '张三和李四的合影', 0, '0', 0)",

            "INSERT INTO merge_tag (_id, tag_id, group_tag, tag_name, user_operation, rename_operation, is_hidden) "
            "VALUES (3, 'tag_zhangsan|tag_lisi|tag_wangwu', 'tag_zhangsan|tag_lisi|tag_wangwu', '家庭合影', 0, '1', 0)",

            "INSERT INTO merge_tag (_id, tag_id, group_tag, tag_name, user_operation, rename_operation, is_hidden) "
            "VALUES (4, 'tag_zhangsan', 'tag_zhangsan', '张三', 0, '0', 0)",
            "INSERT INTO merge_tag (_id, tag_id, group_tag, tag_name, user_operation, rename_operation, is_hidden) "
            "VALUES (5, 'tag_lisi', 'tag_lisi', '李四', 0, '0', 0)",
            "INSERT INTO merge_tag (_id, tag_id, group_tag, tag_name, user_operation, rename_operation, is_hidden) "
            "VALUES (6, 'tag_wangwu', 'tag_wangwu', '王五', 0, '0', 0)"
        };

        std::vector<std::string> faceTagInserts = {
            "INSERT INTO tab_analysis_face_tag (tag_id, tag_name) VALUES "
            "('tag_zhangsan', '张三')",
            "INSERT INTO tab_analysis_face_tag (tag_id, tag_name) VALUES "
            "('tag_lisi', '李四')",
            "INSERT INTO tab_analysis_face_tag (tag_id, tag_name) VALUES "
            "('tag_wangwu', '王五')"
        };

        std::vector<std::string> imageFaceInserts = {
            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1001, 'tag_zhangsan', 2)",
            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1001, 'tag_lisi', 2)",

            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1002, 'tag_zhangsan', 3)",
            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1002, 'tag_lisi', 3)",
            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1002, 'tag_wangwu', 3)",

            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1003, 'tag_zhangsan', 1)",

            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1004, 'tag_zhangsan', 5)",
            "INSERT INTO tab_analysis_image_face (file_id, tag_id, total_faces) VALUES (1004, 'tag_lisi', 5)"
        };

        std::vector<std::string> photosInserts = {
            "INSERT OR REPLACE INTO Photos (file_id, media_type) VALUES (1001, 1)",
            "INSERT OR REPLACE INTO Photos (file_id, media_type) VALUES (1002, 1)",
        };

    ExecuteSqls(galleryRdb, mergeTagInserts);
    ExecuteSqls(mediaLibraryRdb, faceTagInserts);
    ExecuteSqls(mediaLibraryRdb, imageFaceInserts);
    ExecuteSqls(mediaLibraryRdb, photosInserts);
}

/*
 * Test interface: CloneGroupPhotoAlbum::RestoreGroupPhotoAlbum
 * Test content: Test restoring group photo album with face tag merge
 * Covered branches: Multiple face tags merge, group photo album creation and verification
 */
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_group_photo_album_restore_test002, TestSize.Level2)
{
    MEDIA_INFO_LOG("medialibrary_backup_clone_group_photo_album_restore_test002 start");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_IMAGE_FACE_TABLE, VISION_FACE_TAG_TABLE, ANALYSIS_PHOTO_MAP_TABLE,
        ANALYSIS_ALBUM_TABLE, PhotoColumn::PHOTOS_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    std::shared_ptr<NativeRdb::RdbStore> mediaLibraryRdb = cloneSource.cloneStorePtr_;
    std::shared_ptr<NativeRdb::RdbStore> galleryRdb = g_rdbStore->GetRaw();
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");
    InitTestDatabases(mediaLibraryRdb, galleryRdb);
    PrepareTestData(mediaLibraryRdb, galleryRdb);
    int32_t sceneCode = 0;
    std::unordered_map<int32_t, PhotoInfo> photoInfoMap;
    PhotoInfo photoInfo;
    photoInfoMap[1] = photoInfo;
    std::string taskId = std::to_string(MediaFileUtils::UTCTimeSeconds());
    CloneGroupPhotoAlbum cloneGroupPhotoAlbum(sceneCode, taskId, mediaLibraryRdb, galleryRdb);
    cloneGroupPhotoAlbum.RestoreGroupPhotoAlbum(photoInfoMap);
    VerifyGroupPhotoRestore(mediaLibraryRdb, "张三和李四的合影", "tag_lisi,tag_zhangsan", "tag_lisi,tag_zhangsan", 1);
    VerifyGroupPhotoRestore(mediaLibraryRdb, "家庭合影", "tag_wangwu,tag_lisi,tag_zhangsan",
        "tag_wangwu,tag_lisi,tag_zhangsan", 1);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("medialibrary_backup_clone_group_photo_album_restore_test002 end");
}

static void VerifyWaterMarkRestore(const std::shared_ptr<NativeRdb::RdbStore>& destRdb,
    const WaterMarkExpectInfo& expectInfo)
{
    if (!destRdb) {
        MEDIA_ERR_LOG("Destination RDB store is null for watermark verification");
        return;
    }

    std::string querySql = "SELECT * FROM tab_analysis_watermark WHERE file_id = "
        + std::to_string(expectInfo.fileId);
    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(destRdb, querySql);

    ASSERT_NE(resultSet, nullptr) << "Failed to query destination DB file_id=" << expectInfo.fileId;

    int32_t currentFileId = -1;
    int32_t currentStatus = -1;
    int32_t currentType = -1;
    double currentValidRegionX = -1.0;
    double currentValidRegionY = -1.0;
    double currentValidRegionWidth = -1.0;
    double currentValidRegionHeight = -1.0;
    std::string currentAlgoVersion = "";

    bool hasRow = (resultSet->GoToNextRow() == NativeRdb::E_OK);
    ASSERT_TRUE(hasRow) << "No Watermark record found for file_id=" << expectInfo.fileId;

    int32_t colIndex = -1;
    resultSet->GetColumnIndex("file_id", colIndex);
    resultSet->GetInt(colIndex, currentFileId);

    resultSet->GetColumnIndex("status", colIndex);
    resultSet->GetInt(colIndex, currentStatus);

    resultSet->GetColumnIndex("type", colIndex);
    resultSet->GetInt(colIndex, currentType);

    resultSet->GetColumnIndex("valid_region_x", colIndex);
    resultSet->GetDouble(colIndex, currentValidRegionX);

    resultSet->GetColumnIndex("valid_region_y", colIndex);
    resultSet->GetDouble(colIndex, currentValidRegionY);

    resultSet->GetColumnIndex("valid_region_width", colIndex);
    resultSet->GetDouble(colIndex, currentValidRegionWidth);

    resultSet->GetColumnIndex("valid_region_height", colIndex);
    resultSet->GetDouble(colIndex, currentValidRegionHeight);

    resultSet->GetColumnIndex("algo_version", colIndex);
    resultSet->GetString(colIndex, currentAlgoVersion);

    double ESP = 0.000001;
    EXPECT_EQ(currentFileId, expectInfo.fileId);
    EXPECT_EQ(currentStatus, expectInfo.status);
    EXPECT_EQ(currentType, expectInfo.type);
    EXPECT_NEAR(currentValidRegionX, expectInfo.validRegionX, ESP);
    EXPECT_NEAR(currentValidRegionY, expectInfo.validRegionY, ESP);
    EXPECT_NEAR(currentValidRegionWidth, expectInfo.validRegionWidth, ESP);
    EXPECT_NEAR(currentValidRegionHeight, expectInfo.validRegionHeight, ESP);
    EXPECT_EQ(currentAlgoVersion, expectInfo.algoVersion);

    resultSet->Close();
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_water_mark_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_water_mark_test_001");
    CloneSource cloneSource;
    vector<string> tableList = {ANALYSIS_WATERMARK_TABLE, PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 101;
    int32_t newFileId = 11;
    photoInfoMap[sourceOldFileId] = { .fileIdNew = newFileId };

    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "DROP TABLE IF EXISTS tab_analysis_watermark;",
        CREATE_TAB_ANALYSIS_WATERMARK,
     });

    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "INSERT OR REPLACE INTO Photos (file_id) VALUES (101);",
        "INSERT OR REPLACE INTO tab_analysis_watermark (file_id, status, type, valid_region_x, "
        "valid_region_y, valid_region_width, valid_region_height, algo_version) "
        "VALUES (101, 1, 1, 10.5, 10.8, 10.0, 10.0, '2.0.0');",
    });

    MEDIA_INFO_LOG("Start executesql distance");

    ExecuteSqls(g_rdbStore->GetRaw(), {
        "INSERT OR REPLACE INTO tab_analysis_watermark (file_id, status, type, valid_region_x, "
        "valid_region_y, valid_region_width, valid_region_height, algo_version) "
        "VALUES (10, 1, 1, 10.5, 20.8, 50.0, 30.0, '1.0.0');",
        "INSERT OR REPLACE INTO tab_analysis_watermark (file_id, status, type, valid_region_x, "
        "valid_region_y, valid_region_width, valid_region_height, algo_version) "
        "VALUES (11, 2, 2, 20.5, 20.8, 20.0, 20.0, '1.0.0');",
    });

    WaterMarkClone WaterMarkClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap);
    bool cloneSuccess = WaterMarkClone.Clone();
    ASSERT_TRUE(cloneSuccess) << "WaterMarkClone::WaterMarkClone failed";
    WaterMarkExpectInfo expectInfo1{10, 1, 1, 10.5, 20.8, 50.0, 30.0, "1.0.0"};
    WaterMarkExpectInfo expectInfo2{11, 1, 1, 10.5, 10.8, 10.0, 10.0, "2.0.0"};
    VerifyWaterMarkRestore(g_rdbStore->GetRaw(), expectInfo1);
    VerifyWaterMarkRestore(g_rdbStore->GetRaw(), expectInfo2);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_water_mark_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_water_mark_test_002, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_water_mark_test_002");
    CloneSource cloneSource;
    vector<string> tableList = {ANALYSIS_WATERMARK_TABLE, PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 101;
    int32_t newFileId = 11;
    photoInfoMap[sourceOldFileId] = {};

    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "DROP TABLE IF EXISTS tab_analysis_watermark;",
        CREATE_TAB_ANALYSIS_WATERMARK,
     });

    WaterMarkClone WaterMarkClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap);
    bool cloneSuccess = WaterMarkClone.Clone();
    ASSERT_TRUE(cloneSuccess) << "WaterMarkClone::WaterMarkClone failed";
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_water_mark_test_002");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_water_mark_test_003, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_water_mark_test_003");
    CloneSource cloneSource;
    vector<string> tableList = {ANALYSIS_WATERMARK_TABLE, PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");

    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 101;
    int32_t newFileId = 11;
    photoInfoMap[sourceOldFileId] = { .fileIdNew = newFileId };

    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "DROP TABLE IF EXISTS tab_analysis_watermark;",
        CREATE_TAB_ANALYSIS_WATERMARK,
     });

    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "INSERT OR REPLACE INTO Photos (file_id) VALUES (101);",
        "INSERT OR REPLACE INTO tab_analysis_watermark (file_id, status, type, valid_region_x, "
        "valid_region_y, valid_region_width, valid_region_height, algo_version) "
        "VALUES (101, 1, 1, 10.5, 10.8, 10.0, 10.0, '2.0.0');",
    });

    WaterMarkClone WaterMarkClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap);
    std::string fileIdOldInClause1 = "(101)";
    std::string fileIdOldInClause2 = "(102)";
    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    bool cloneResult1 = WaterMarkClone.ShouldClone(fileIdOldInClause1, start);
    bool cloneResult2 = WaterMarkClone.ShouldClone(fileIdOldInClause2, start);
    ASSERT_TRUE(cloneResult1);
    ASSERT_FALSE(cloneResult2);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_water_mark_test_003");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_restore_water_mark_test_004, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_restore_water_mark_test_004");
    CloneSource cloneSource;
    vector<string> tableList = {ANALYSIS_WATERMARK_TABLE, PhotoColumn::PHOTOS_TABLE};
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    CHECK_AND_RETURN_LOG(g_rdbStore != nullptr, "Destination RDB store (g_rdbStore) is null");
    std::unordered_map<int32_t, OHOS::Media::PhotoInfo> photoInfoMap;
    int32_t sourceOldFileId = 101;
    int32_t targetNewFileId = 11;
    photoInfoMap[sourceOldFileId] = { .fileIdNew = targetNewFileId };
    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "DROP TABLE IF EXISTS tab_analysis_watermark;",
        CREATE_TAB_ANALYSIS_WATERMARK,
    });
    ExecuteSqls(cloneSource.cloneStorePtr_, {
        "INSERT OR REPLACE INTO Photos (file_id) VALUES (101);",
        "INSERT OR REPLACE INTO tab_analysis_watermark "
        "(file_id, status, type, valid_region_x, valid_region_y, valid_region_width, "
        "valid_region_height, algo_version) "
        "VALUES (101, 1, 1, 10.5, 10.8, 10.0, 10.0, '2.0.0');",
    });
    ExecuteSqls(g_rdbStore->GetRaw(), {
        "DROP TABLE IF EXISTS tab_analysis_watermark;",
        CREATE_TAB_ANALYSIS_WATERMARK,
    });
    ExecuteSqls(g_rdbStore->GetRaw(), {
        "INSERT OR REPLACE INTO tab_analysis_watermark "
        "(file_id, status, type, valid_region_x, valid_region_y, valid_region_width, "
        "valid_region_height, algo_version) "
        "VALUES (10, 1, 1, 10.5, 20.8, 50.0, 30.0, '1.0.0');",

        "INSERT OR REPLACE INTO tab_analysis_watermark "
        "(file_id, status, type, valid_region_x, valid_region_y, valid_region_width, "
        "valid_region_height, algo_version) "
        "VALUES (11, 2, 2, 20.5, 20.8, 20.0, 20.0, '1.0.0');",
    });
    WaterMarkClone waterMarkClone(cloneSource.cloneStorePtr_, g_rdbStore->GetRaw(), photoInfoMap);
    bool cloneSuccess = waterMarkClone.Clone();
    ASSERT_TRUE(cloneSuccess) << "WaterMarkClone::Clone failed for same file_id scenario";
    EXPECT_EQ(waterMarkClone.GetMigratedWaterCount(), 1);
    EXPECT_EQ(waterMarkClone.GetMigratedFileCount(), 1);
    EXPECT_GT(waterMarkClone.GetTotalTimeCost(), 0);
    WaterMarkExpectInfo expectInfoUnchanged{10, 1, 1, 10.5, 20.8, 50.0, 30.0, "1.0.0"};
    VerifyWaterMarkRestore(g_rdbStore->GetRaw(), expectInfoUnchanged);
    WaterMarkExpectInfo expectInfoReplaced{11, 1, 1, 10.5, 10.8, 10.0, 10.0, "2.0.0"};
    VerifyWaterMarkRestore(g_rdbStore->GetRaw(), expectInfoReplaced);
    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_restore_water_mark_test_004");
}

static std::string GenerateCloneBackupInfo(const std::string& type, const std::string& detail)
{
    std::string backupInfo = "[{\"type\": \"" + type + "\", \"detail\": \"" + detail + "\"}]";
    MEDIA_INFO_LOG("backupInfo: %{public}s", backupInfo.c_str());
    return backupInfo;
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_create_file_info_db_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_create_file_info_db_test_001");
    ClearData();
    
    restoreService->srcDevFileListCloneConfig_.ancoFileListClone = AncoFileListClone::ANCO_FILE_LIST_CLONE_NONE;
    restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone =
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_NONE;
    restoreService->sceneCode_ = CLONE_RESTORE_ID;
    restoreService->taskId_ = "test_task_001";
    
    restoreService->CreateCloneFileInfoDb();
    EXPECT_EQ(restoreService->errorCode_, RestoreError::SUCCESS);
    
    restoreService->srcDevFileListCloneConfig_.ancoFileListClone =
        AncoFileListClone::ANCO_FILE_LIST_CLONE_SUPPORTED;
    restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone =
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_NONE;
    restoreService->CreateCloneFileInfoDb();
    EXPECT_EQ(restoreService->errorCode_, RestoreError::SUCCESS);
    
    restoreService->srcDevFileListCloneConfig_.ancoFileListClone =
        AncoFileListClone::ANCO_FILE_LIST_CLONE_SUPPORTED;
    restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone =
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_SUPPORTED;
    restoreService->CreateCloneFileInfoDb();
    EXPECT_EQ(restoreService->errorCode_, RestoreError::SUCCESS);
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_create_file_info_db_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_create_file_info_db_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_create_file_info_db_test_002");
    ClearData();

    restoreService->srcDevFileListCloneConfig_.ancoFileListClone = AncoFileListClone::ANCO_FILE_LIST_CLONE_NONE;
    restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone =
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_SUPPORTED;
    restoreService->sceneCode_ = CLONE_RESTORE_ID;
    restoreService->taskId_ = "test_task_002";
    restoreService->CreateCloneFileInfoDb();
    EXPECT_EQ(restoreService->errorCode_, RestoreError::SUCCESS);

    MEDIA_INFO_LOG("End medialibrary_backup_clone_create_file_info_db_test_002");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_parse_clone_config_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_parse_clone_config_test_001");
    ClearData();
    
    restoreService->restoreInfo_ = EMPTY_STR;
    restoreService->ParseSrcDevFileListCloneConfig();
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.ancoFileListClone,
        AncoFileListClone::ANCO_FILE_LIST_CLONE_NONE);
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone,
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_NONE);
    
    restoreService->restoreInfo_ = "invalid json";
    restoreService->ParseSrcDevFileListCloneConfig();
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.ancoFileListClone,
        AncoFileListClone::ANCO_FILE_LIST_CLONE_NONE);
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone,
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_NONE);
    
    restoreService->restoreInfo_ = GenerateCloneBackupInfo(BACKUP_SRC_DEV_ANCO_FILE_LIST_CLONE_KEY, "invalid");
    restoreService->ParseSrcDevFileListCloneConfig();
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.ancoFileListClone,
        AncoFileListClone::ANCO_FILE_LIST_CLONE_NONE);
    
    restoreService->restoreInfo_ = GenerateCloneBackupInfo(BACKUP_SRC_DEV_ANCO_FILE_LIST_CLONE_KEY, "1");
    restoreService->ParseSrcDevFileListCloneConfig();
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.ancoFileListClone,
        AncoFileListClone::ANCO_FILE_LIST_CLONE_SUPPORTED);
    
    restoreService->restoreInfo_ = GenerateCloneBackupInfo(BACKUP_SRC_DEV_FILE_MANAGER_FILE_LIST_CLONE_KEY, "1");
    restoreService->ParseSrcDevFileListCloneConfig();
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone,
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_SUPPORTED);
    
    restoreService->restoreInfo_ = "[{\"type\": \"" + BACKUP_SRC_DEV_ANCO_FILE_LIST_CLONE_KEY +
        "\", \"detail\": \"1\"},{\"type\": \"" + BACKUP_SRC_DEV_FILE_MANAGER_FILE_LIST_CLONE_KEY +
        "\", \"detail\": \"1\"}]";
    restoreService->ParseSrcDevFileListCloneConfig();
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.ancoFileListClone,
        AncoFileListClone::ANCO_FILE_LIST_CLONE_SUPPORTED);
    EXPECT_EQ(restoreService->srcDevFileListCloneConfig_.fileManagerFileListClone,
        FileManagerFileListClone::FILE_MANAGER_FILE_LIST_CLONE_SUPPORTED);
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_parse_clone_config_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_lake_fail_count_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_lake_fail_count_test_001");
    ClearData();
    
    restoreService->migrateLakePhotoFailNumber_ = 5;
    restoreService->migrateLakeVideoFailNumber_ = 3;
    
    int32_t photoFailCount = static_cast<int32_t>(restoreService->migrateLakePhotoFailNumber_);
    int32_t videoFailCount = static_cast<int32_t>(restoreService->migrateLakeVideoFailNumber_);
    
    EXPECT_EQ(photoFailCount, 5);
    EXPECT_EQ(videoFailCount, 3);
    
    restoreService->migrateLakePhotoFailNumber_ = 0;
    restoreService->migrateLakeVideoFailNumber_ = 0;
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_lake_fail_count_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_lake_statistics_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_lake_statistics_test_001");
    ClearData();
    
    restoreService->migrateLakePhotoNumber_ = 100;
    restoreService->migrateLakeVideoNumber_ = 50;
    restoreService->migrateLakePhotoDuplicateNumber_ = 10;
    restoreService->migrateLakeVideoDuplicateNumber_ = 5;
    restoreService->migrateLakePhotoFailNumber_ = 3;
    restoreService->migrateLakeVideoFailNumber_ = 2;
    
    uint64_t totalSuccess = restoreService->migrateLakePhotoNumber_ + restoreService->migrateLakeVideoNumber_;
    uint64_t totalDuplicate = restoreService->migrateLakePhotoDuplicateNumber_ +
        restoreService->migrateLakeVideoDuplicateNumber_;
    uint64_t totalFail = restoreService->migrateLakePhotoFailNumber_ + restoreService->migrateLakeVideoFailNumber_;
    
    EXPECT_EQ(totalSuccess, 150);
    EXPECT_EQ(totalDuplicate, 15);
    EXPECT_EQ(totalFail, 5);
    
    restoreService->migrateLakePhotoNumber_ = 0;
    restoreService->migrateLakeVideoNumber_ = 0;
    restoreService->migrateLakePhotoDuplicateNumber_ = 0;
    restoreService->migrateLakeVideoDuplicateNumber_ = 0;
    restoreService->migrateLakePhotoFailNumber_ = 0;
    restoreService->migrateLakeVideoFailNumber_ = 0;
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_lake_statistics_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_failed_files_lake_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_failed_files_lake_test_001");
    ClearData();
    
    restoreService->failedFilesMap_.clear();
    restoreService->sceneCode_ = CLONE_RESTORE_ID;
    
    FileInfo fileInfo;
    fileInfo.fileSourceType = FileSourceType::MEDIA_HO_LAKE;
    fileInfo.storagePath = "/storage/emulated/0/Pictures/lake_test.jpg";
    fileInfo.oldPath = "/storage/emulated/0/Pictures/lake_test.jpg";
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    
    restoreService->UpdateFailedFileByFileType(static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE), fileInfo, E_ERR);
    
    auto failedFiles = restoreService->GetFailedFiles(STAT_TYPE_LAKE_PHOTO);
    EXPECT_EQ(failedFiles.size(), 1);
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_get_failed_files_lake_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_failed_files_lake_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_failed_files_lake_test_002");
    ClearData();
    
    restoreService->sceneCode_ = CLONE_RESTORE_ID;
    
    FileInfo fileInfo;
    fileInfo.fileSourceType = FileSourceType::MEDIA_HO_LAKE;
    fileInfo.oldPath = "/storage/emulated/0/Pictures/lake_test.mp4";
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO);
    
    restoreService->UpdateFailedFileByFileType(static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO), fileInfo, E_ERR);
    
    auto failedFiles = restoreService->GetFailedFiles(STAT_TYPE_LAKE_VIDEO);
    EXPECT_EQ(failedFiles.size(), 1);
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_get_failed_files_lake_test_002");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_sub_count_info_lake_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_sub_count_info_lake_test_001");
    ClearData();
    
    restoreService->migrateLakePhotoNumber_ = 100;
    restoreService->migrateLakePhotoDuplicateNumber_ = 10;
    
    FileInfo fileInfo;
    fileInfo.displayName = "test.jpg";
    FailedFileInfo failedFileInfo(CLONE_RESTORE_ID, fileInfo, RestoreError::ANCO_TRANSFER_FAILED);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_PHOTO].emplace("/test/path1.jpg", failedFileInfo);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_PHOTO].emplace("/test/path2.jpg", failedFileInfo);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_PHOTO].emplace("/test/path3.jpg", failedFileInfo);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_PHOTO].emplace("/test/path4.jpg", failedFileInfo);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_PHOTO].emplace("/test/path5.jpg", failedFileInfo);
    
    SubCountInfo info = restoreService->GetSubCountInfo(STAT_TYPE_LAKE_PHOTO);
    EXPECT_EQ(info.successCount, 100);
    EXPECT_EQ(info.duplicateCount, 10);
    EXPECT_EQ(info.failCount, 5);
    
    restoreService->migrateLakePhotoNumber_ = 0;
    restoreService->migrateLakePhotoDuplicateNumber_ = 0;
    restoreService->failedFilesMap_.clear();
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_get_sub_count_info_lake_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_get_sub_count_info_lake_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_get_sub_count_info_lake_test_002");
    ClearData();
    
    restoreService->migrateLakeVideoNumber_ = 50;
    restoreService->migrateLakeVideoDuplicateNumber_ = 5;
    
    FileInfo fileInfo;
    fileInfo.displayName = "test.mp4";
    FailedFileInfo failedFileInfo(CLONE_RESTORE_ID, fileInfo, RestoreError::ANCO_TRANSFER_FAILED);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_VIDEO].emplace("/test/path1.mp4", failedFileInfo);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_VIDEO].emplace("/test/path2.mp4", failedFileInfo);
    restoreService->failedFilesMap_[STAT_TYPE_LAKE_VIDEO].emplace("/test/path3.mp4", failedFileInfo);
    
    SubCountInfo info = restoreService->GetSubCountInfo(STAT_TYPE_LAKE_VIDEO);
    EXPECT_EQ(info.successCount, 50);
    EXPECT_EQ(info.duplicateCount, 5);
    EXPECT_EQ(info.failCount, 3);
    
    restoreService->migrateLakeVideoNumber_ = 0;
    restoreService->migrateLakeVideoDuplicateNumber_ = 0;
    restoreService->failedFilesMap_.clear();
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_get_sub_count_info_lake_test_002");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_photo_video_with_lake_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_photo_video_with_lake_test_001");
    ClearData();
    
    restoreService->migrateFileNumber_ = 200;
    restoreService->migrateVideoFileNumber_ = 30;
    restoreService->migrateLakePhotoNumber_ = 20;
    restoreService->migrateLakeVideoNumber_ = 10;
    restoreService->migratePhotoDuplicateNumber_ = 5;
    restoreService->migrateVideoDuplicateNumber_ = 3;
    
    SubCountInfo photoInfo = restoreService->GetSubCountInfo(STAT_TYPE_PHOTO);
    uint64_t expectedPhotoSuccess = 200 - 30;
    EXPECT_EQ(photoInfo.successCount, expectedPhotoSuccess);
    EXPECT_EQ(photoInfo.duplicateCount, 5);
    
    SubCountInfo videoInfo = restoreService->GetSubCountInfo(STAT_TYPE_VIDEO);
    uint64_t expectedVideoSuccess = 30;
    EXPECT_EQ(videoInfo.successCount, expectedVideoSuccess);
    EXPECT_EQ(videoInfo.duplicateCount, 3);
    
    restoreService->migrateFileNumber_ = 0;
    restoreService->migrateVideoFileNumber_ = 0;
    restoreService->migrateLakePhotoNumber_ = 0;
    restoreService->migrateLakeVideoNumber_ = 0;
    restoreService->migratePhotoDuplicateNumber_ = 0;
    restoreService->migrateVideoDuplicateNumber_ = 0;
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_photo_video_with_lake_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_update_failed_lake_photo_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_update_failed_lake_photo_test_001");
    ClearData();
    
    restoreService->failedFilesMap_.clear();
    restoreService->sceneCode_ = CLONE_RESTORE_ID;
    
    FileInfo fileInfo;
    fileInfo.fileSourceType = FileSourceType::MEDIA_HO_LAKE;
    fileInfo.storagePath = "/storage/emulated/0/Pictures/test.jpg";
    fileInfo.oldPath = "/storage/emulated/0/Pictures/test.jpg";
    fileInfo.displayName = "test.jpg";
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    
    restoreService->UpdateFailedFileByFileType(static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE), fileInfo,
        RestoreError::ANCO_TRANSFER_FAILED);
    
    auto failedFiles = restoreService->GetFailedFiles(STAT_TYPE_LAKE_PHOTO);
    EXPECT_EQ(failedFiles.size(), 1);
    EXPECT_NE(failedFiles.find("/storage/emulated/0/Pictures/test.jpg"), failedFiles.end());
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_update_failed_lake_photo_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_update_failed_lake_video_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_update_failed_lake_video_test_001");
    ClearData();
    
    restoreService->failedFilesMap_.clear();
    restoreService->sceneCode_ = CLONE_RESTORE_ID;
    
    FileInfo fileInfo;
    fileInfo.fileSourceType = FileSourceType::MEDIA_HO_LAKE;
    fileInfo.storagePath = "/storage/emulated/0/Pictures/test.mp4";
    fileInfo.oldPath = "/storage/emulated/0/Pictures/test.mp4";
    fileInfo.displayName = "test.mp4";
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO);
    
    restoreService->UpdateFailedFileByFileType(static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO), fileInfo,
        RestoreError::ANCO_TRANSFER_FAILED);
    
    auto failedFiles = restoreService->GetFailedFiles(STAT_TYPE_LAKE_VIDEO);
    EXPECT_EQ(failedFiles.size(), 1);
    EXPECT_NE(failedFiles.find("/storage/emulated/0/Pictures/test.mp4"), failedFiles.end());
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_update_failed_lake_video_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_lake_fail_info_content_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_lake_fail_info_content_test_001");
    ClearData();
    
    restoreService->failedFilesMap_.clear();
    restoreService->sceneCode_ = CLONE_RESTORE_ID;
    
    FileInfo fileInfo;
    fileInfo.fileSourceType = FileSourceType::MEDIA_HO_LAKE;
    fileInfo.storagePath = "/storage/emulated/0/Pictures/content_test.jpg";
    fileInfo.oldPath = "/storage/emulated/0/Pictures/content_test.jpg";
    fileInfo.displayName = "content_test.jpg";
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    
    restoreService->UpdateFailedFileByFileType(static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE), fileInfo,
        RestoreError::ANCO_TRANSFER_FAILED);
    
    auto failedFiles = restoreService->GetFailedFiles(STAT_TYPE_LAKE_PHOTO);
    EXPECT_EQ(failedFiles.size(), 1);
    
    auto it = failedFiles.find("/storage/emulated/0/Pictures/content_test.jpg");
    EXPECT_NE(it, failedFiles.end());
    EXPECT_EQ(it->second.displayName, "content_test.jpg");
    EXPECT_EQ(it->second.errorCode, std::to_string(RestoreError::ANCO_TRANSFER_FAILED));
    
    restoreService->failedFilesMap_.clear();
    MEDIA_INFO_LOG("End medialibrary_backup_clone_lake_fail_info_content_test_001");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_parse_file_transfer_config_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_parse_file_transfer_config_test_001");
    ClearData();
    
    restoreService->restoreInfo_ = EMPTY_STR;
    restoreService->ParseDstDevFileTransferConfig();
    EXPECT_EQ(restoreService->dstDevFileTransferConfig_.ancoFileTransfer,
        AncoFileTransfer::ANCO_FILE_TRANSFER_NONE);
    
    restoreService->restoreInfo_ = "invalid json";
    restoreService->ParseDstDevFileTransferConfig();
    EXPECT_EQ(restoreService->dstDevFileTransferConfig_.ancoFileTransfer,
        AncoFileTransfer::ANCO_FILE_TRANSFER_NONE);
    
    restoreService->restoreInfo_ = GenerateCloneBackupInfo(BACKUP_DST_DEV_ANCO_FILE_TRANSFER_KEY, "invalid");
    restoreService->ParseDstDevFileTransferConfig();
    EXPECT_EQ(restoreService->dstDevFileTransferConfig_.ancoFileTransfer,
        AncoFileTransfer::ANCO_FILE_TRANSFER_NONE);
    
    restoreService->restoreInfo_ = GenerateCloneBackupInfo(BACKUP_DST_DEV_ANCO_FILE_TRANSFER_KEY, "1");
    restoreService->ParseDstDevFileTransferConfig();
    EXPECT_EQ(restoreService->dstDevFileTransferConfig_.ancoFileTransfer,
        AncoFileTransfer::ANCO_FILE_TRANSFER_SUPPORTED);
    
    restoreService->restoreInfo_ = GenerateCloneBackupInfo(BACKUP_DST_DEV_ANCO_FILE_TRANSFER_KEY, "0");
    restoreService->ParseDstDevFileTransferConfig();
    EXPECT_EQ(restoreService->dstDevFileTransferConfig_.ancoFileTransfer,
        AncoFileTransfer::ANCO_FILE_TRANSFER_NONE);
    
    MEDIA_INFO_LOG("End medialibrary_backup_clone_parse_file_transfer_config_test_001");
}

static const std::string CREATE_TAB_ANALYSIS_OCR_FOR_TEST =
    "CREATE TABLE IF NOT EXISTS tab_analysis_ocr ("
    "id INTEGER PRIMARY KEY AUTOINCREMENT, "
    "file_id INT UNIQUE, "
    "ocr_text TEXT, "
    "ocr_version TEXT, "
    "ocr_text_msg TEXT, "
    "width INT, "
    "height INT, "
    "analysis_version TEXT)";

int32_t GetTotalFieldValue(const std::string &fieldName, int32_t fileId)
{
    std::string querySql = "SELECT " + fieldName + " FROM " + VISION_TOTAL_TABLE + " WHERE " + FILE_ID + " = " +
        std::to_string(fileId);
    auto resultSet = restoreService->mediaLibraryRdb_->QuerySql(querySql);
    if (resultSet == nullptr) {
        return -1;
    }
    int32_t value = -1;
    if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        int index = 0;
        (void)resultSet->GetColumnIndex(fieldName, index);
        resultSet->GetInt(index, value);
    }
    resultSet->Close();
    return value;
}


HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_backup_clone_total_multi_col_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_backup_clone_total_multi_col_001");
    CloneSource cloneSource;
    vector<string> tableList = { VISION_TOTAL_TABLE };
    Init(cloneSource, TEST_BACKUP_DB_PATH, tableList);
    cloneSource.cloneStorePtr_->ExecuteSql(CREATE_TAB_ANALYSIS_OCR_FOR_TEST);
    cloneSource.cloneStorePtr_->ExecuteSql(
        "INSERT INTO tab_analysis_ocr (file_id, ocr_text, analysis_version) VALUES (1, 'sched', '1.0')");
    cloneSource.cloneStorePtr_->ExecuteSql(
        "UPDATE " + VISION_TOTAL_TABLE + " SET " + OCR + " = 1, " + CLS_SCHED + " = 1, " + SHEET + " = 1 WHERE " +
        FILE_ID + " = 1");

    restoreService->mediaLibraryRdb_->ExecuteSql(CREATE_TAB_ANALYSIS_OCR_FOR_TEST);
    restoreService->mediaLibraryRdb_->ExecuteSql(
        "INSERT INTO " + VISION_TOTAL_TABLE + " (" + FILE_ID + ", " + OCR + ", " + CLS_SCHED + ", " + SHEET +
        ") VALUES (" + std::to_string(FILE_INFO_NEW_ID) + ", -1, -1, -1)");
    restoreService->mediaLibraryRdb_->ExecuteSql(
        "DELETE FROM tab_analysis_ocr WHERE " + FILE_ID + " = " + std::to_string(FILE_INFO_NEW_ID));

    std::shared_ptr<CloneRestoreAnalysisData> cloneAnalysisData = make_shared<CloneRestoreAnalysisData>();
    cloneAnalysisData->Init(CLONE_RESTORE_ID, TASK_ID, cloneSource.cloneStorePtr_, restoreService->mediaLibraryRdb_);
    std::unordered_map<int32_t, PhotoInfo> photoInfoMap;
    PhotoInfo photoInfo;
    photoInfo.fileIdNew = FILE_INFO_NEW_ID;
    photoInfoMap[1] = photoInfo;
    std::unordered_set<std::string> excludedColumns = {"id", "file_id"};

    cloneAnalysisData->CloneAnalysisData("tab_analysis_ocr", {"ocr", "cls_sched", "sheet"}, photoInfoMap,
        excludedColumns);

    EXPECT_EQ(GetTotalFieldValue(OCR, FILE_INFO_NEW_ID), 1);
    EXPECT_EQ(GetTotalFieldValue(CLS_SCHED, FILE_INFO_NEW_ID), 1);
    EXPECT_EQ(GetTotalFieldValue(SHEET, FILE_INFO_NEW_ID), 1);

    ClearCloneSource(cloneSource, TEST_BACKUP_DB_PATH);
    MEDIA_INFO_LOG("End medialibrary_backup_clone_total_multi_col_001");
}

static const std::string LAKE_TEST_DIR = "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/Pictures/LakeTest/";
static const std::string LAKE_TEST_DATA_DIR = "/storage/media/local/files/Photo/0/";
static const std::string LAKE_TEST_BACKUP_DIR = "/data/service/el2/100/backup_restore/storage/media/local/files/";

static void LakeCreateTestFile(const std::string &path)
{
    std::ofstream file(path);
    file << "test";
    file.close();
}

// Branch: has extension → insert (N) before ext
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_get_numbered_path_with_ext_001, TestSize.Level2)
{
    EXPECT_EQ(BackupFileUtils::GetNumberedStoragePath("/dir/IMG_001.jpg", 1), "/dir/IMG_001(1).jpg");
    EXPECT_EQ(BackupFileUtils::GetNumberedStoragePath("/dir/IMG_001", 1), "/dir/IMG_001(1)");
    EXPECT_EQ(BackupFileUtils::GetNumberedStoragePath("/dir/v2.0/IMG_001", 1), "/dir/v2.0/IMG_001(1)");
}

// Branch: no conflict → return original
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_target_no_conflict_004, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    std::string path = LAKE_TEST_DIR + "noconflict.jpg";
    EXPECT_EQ(BackupFileUtils::ResolveLakeTargetStoragePath(path), path);
}

// Branch: conflict found → return numbered path
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_target_conflict_found_005, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    std::string path = LAKE_TEST_DIR + "conflict.jpg";
    std::string path1 = LAKE_TEST_DIR + "conflict(1).jpg";
    LakeCreateTestFile(path);
    LakeCreateTestFile(path1);
    EXPECT_EQ(BackupFileUtils::ResolveLakeTargetStoragePath(path), LAKE_TEST_DIR + "conflict(2).jpg");
    MediaFileUtils::DeleteFile(path);
    MediaFileUtils::DeleteFile(path1);
}

// Branch: exhausted → return empty
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_target_exhausted_006, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    std::string path = LAKE_TEST_DIR + "exhaust.jpg";
    LakeCreateTestFile(path);
    for (int32_t i = 1; i <= 1000; i++) {
        LakeCreateTestFile(LAKE_TEST_DIR + "exhaust(" + to_string(i) + ").jpg");
    }
    EXPECT_TRUE(BackupFileUtils::ResolveLakeTargetStoragePath(path).empty());
    MediaFileUtils::DeleteFile(path);
    for (int32_t i = 1; i <= 1000; i++) {
        MediaFileUtils::DeleteFile(LAKE_TEST_DIR + "exhaust(" + to_string(i) + ").jpg");
    }
}

// Branch: non-hidden lake → needStoreAtStoragePath=true
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_handle_dup_non_hidden_007, TestSize.Level2)
{
    FileInfo fileInfo;
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    rowData.hidden = 0;
    rowData.dateTrashed = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_TRUE(fileInfo.needStoreAtStoragePath);
    EXPECT_EQ(fileInfo.dstStoragePath, rowData.storagePath);
}

// Branch: hidden → needStoreAtStoragePath=false
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_handle_dup_hidden_008, TestSize.Level2)
{
    FileInfo fileInfo;
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    rowData.hidden = 1;
    rowData.dateTrashed = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needStoreAtStoragePath);
}

// Branch: deleted → needStoreAtStoragePath=false
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_handle_dup_deleted_009, TestSize.Level2)
{
    FileInfo fileInfo;
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    rowData.hidden = 0;
    rowData.dateTrashed = 1234567890;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needStoreAtStoragePath);
}

// Branch: outside lake (no storagePath) → needStoreAtStoragePath=false
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_handle_dup_outside_010, TestSize.Level2)
{
    FileInfo fileInfo;
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "";
    rowData.hidden = 0;
    rowData.dateTrashed = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needStoreAtStoragePath);
}

// Branch: cross-lake (outside moving → inside lake) → skip
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_handle_dup_cross_outside_moving_011, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.subtype = static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
    fileInfo.fileSourceType = 0;
    fileInfo.storagePath = "";
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    rowData.subtype = 0;
    rowData.effectMode = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_TRUE(fileInfo.needMergeThumbnail);
}

// Branch: cross-lake (inside lake → outside moving) → skip
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_handle_dup_cross_inside_to_outside_012, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.subtype = 0;
    fileInfo.effectMode = 0;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "";
    rowData.subtype = static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needMove);
}

// Branch: same lake, non-cross → needMove stays true
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_handle_dup_same_lake_013, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.subtype = 0;
    fileInfo.effectMode = 0;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    rowData.subtype = 0;
    rowData.effectMode = 0;
    rowData.hidden = 0;
    rowData.dateTrashed = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_TRUE(fileInfo.needMove);
    EXPECT_TRUE(fileInfo.needStoreAtStoragePath);
}

// Branch: needStoreAtStoragePath=false → data path
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_local_data_path_014, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = false;
    fileInfo.cloudPath = "/storage/cloud/files/Photo/0/IMG.jpg";
    EXPECT_EQ(restoreService->ResolveLocalPath(fileInfo), "/storage/media/local/files/Photo/0/IMG.jpg");
}

// Branch: lake source → return directly (no conflict check)
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_local_lake_source_015, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    fileInfo.dstStoragePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    std::string result = restoreService->ResolveLocalPath(fileInfo);
    EXPECT_EQ(result, "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/Pictures/IMG.jpg");
}

// Branch: non-lake, no conflict → return original path, no rename
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_local_no_conflict_016, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.fileSourceType = 0;
    fileInfo.storagePath = "";
    fileInfo.dstStoragePath = LAKE_TEST_DIR + "resolve_nconflict.jpg";
    std::string result = restoreService->ResolveLocalPath(fileInfo);
    EXPECT_EQ(result, LAKE_TEST_DIR + "resolve_nconflict.jpg");
    EXPECT_FALSE(fileInfo.needRenameOnConflict);
}

// Branch: non-lake, conflict found → rename
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_local_conflict_rename_017, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    std::string path = LAKE_TEST_DIR + "resolve_conf.jpg";
    std::string path1 = LAKE_TEST_DIR + "resolve_conf(1).jpg";
    LakeCreateTestFile(path);
    LakeCreateTestFile(path1);
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.fileSourceType = 0;
    fileInfo.storagePath = "";
    fileInfo.dstStoragePath = path;
    std::string result = restoreService->ResolveLocalPath(fileInfo);
    EXPECT_EQ(result, LAKE_TEST_DIR + "resolve_conf(2).jpg");
    EXPECT_TRUE(fileInfo.needRenameOnConflict);
    EXPECT_EQ(fileInfo.dstStoragePath, LAKE_TEST_DIR + "resolve_conf(2).jpg");
    MediaFileUtils::DeleteFile(path);
    MediaFileUtils::DeleteFile(path1);
}

// Branch: non-lake, exhausted → return empty
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_resolve_local_exhausted_018, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    std::string path = LAKE_TEST_DIR + "resolve_exh.jpg";
    LakeCreateTestFile(path);
    for (int32_t i = 1; i <= 1000; i++) {
        LakeCreateTestFile(LAKE_TEST_DIR + "resolve_exh(" + to_string(i) + ").jpg");
    }
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.fileSourceType = 0;
    fileInfo.storagePath = "";
    fileInfo.dstStoragePath = path;
    EXPECT_TRUE(restoreService->ResolveLocalPath(fileInfo).empty());
    MediaFileUtils::DeleteFile(path);
    for (int32_t i = 1; i <= 1000; i++) {
        MediaFileUtils::DeleteFile(LAKE_TEST_DIR + "resolve_exh(" + to_string(i) + ").jpg");
    }
}

// Branch: new lake file → early return, only update time
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_move_pic_new_lake_019, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    FileInfo fileInfo;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = LAKE_TEST_DIR + "new_lake.jpg";
    fileInfo.filePath = LAKE_TEST_DIR + "new_lake.jpg";
    fileInfo.isNew = true;
    fileInfo.dateModified = 1000;
    LakeCreateTestFile(fileInfo.filePath);
    EXPECT_EQ(restoreService->MovePicture(fileInfo), E_OK);
    MediaFileUtils::DeleteFile(fileInfo.filePath);
}

// Branch: lake source already at dest → update time, no move
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_move_pic_already_at_dest_021, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    FileInfo fileInfo;
    fileInfo.isNew = false;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = LAKE_TEST_DIR + "atdest.jpg";
    fileInfo.filePath = LAKE_TEST_DIR + "atdest.jpg";
    fileInfo.dstStoragePath = LAKE_TEST_DIR + "atdest.jpg";
    fileInfo.dateModified = 1000;
    LakeCreateTestFile(fileInfo.filePath);
    EXPECT_EQ(restoreService->MovePicture(fileInfo), E_OK);
    MediaFileUtils::DeleteFile(fileInfo.filePath);
}

// Branch: MoveFile (deleteOriginalFile=true, standalone photo)
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_move_pic_move_file_022, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DATA_DIR);
    FileInfo fileInfo;
    fileInfo.isNew = false;
    fileInfo.isRelatedToPhotoMap = 0;
    fileInfo.needStoreAtStoragePath = false;
    fileInfo.cloudPath = "/storage/cloud/files/Photo/0/movefile.jpg";
    fileInfo.filePath = LAKE_TEST_BACKUP_DIR + "Photo/0/movefile.jpg";
    fileInfo.dateModified = 1000;
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_BACKUP_DIR + "Photo/0/");
    LakeCreateTestFile(fileInfo.filePath);
    EXPECT_EQ(restoreService->MovePicture(fileInfo), E_OK);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(LAKE_TEST_DATA_DIR + "movefile.jpg"));
    MediaFileUtils::DeleteFile(fileInfo.filePath);
    MediaFileUtils::DeleteFile(LAKE_TEST_DATA_DIR + "movefile.jpg");
}

// Branch: CopyFile (deleteOriginalFile=false, album photo)
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_move_pic_copy_file_023, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DATA_DIR);
    FileInfo fileInfo;
    fileInfo.isNew = false;
    fileInfo.isRelatedToPhotoMap = 1;
    fileInfo.needStoreAtStoragePath = false;
    fileInfo.cloudPath = "/storage/cloud/files/Photo/0/copyfile.jpg";
    fileInfo.filePath = LAKE_TEST_BACKUP_DIR + "Photo/0/copyfile.jpg";
    fileInfo.dateModified = 1000;
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_BACKUP_DIR + "Photo/0/");
    LakeCreateTestFile(fileInfo.filePath);
    EXPECT_EQ(restoreService->MovePicture(fileInfo), E_OK);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(LAKE_TEST_DATA_DIR + "copyfile.jpg"));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
    MediaFileUtils::DeleteFile(fileInfo.filePath);
    MediaFileUtils::DeleteFile(LAKE_TEST_DATA_DIR + "copyfile.jpg");
}

// Branch: no rename → set type=3 + storage_path only
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_fill_lake_no_rename_024, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.needRenameOnConflict = false;
    fileInfo.dstStoragePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    fileInfo.sourcePath = "/storage/emulated/0/Pictures/IMG.jpg";
    NativeRdb::ValuesBucket values;
    restoreService->FillLakeMergedValues(fileInfo, values);
    int32_t type = 0;
    std::string sp;
    MediaValuesBucketUtils::GetInt(values, PhotoColumn::PHOTO_FILE_SOURCE_TYPE, type);
    MediaValuesBucketUtils::GetString(values, PhotoColumn::PHOTO_STORAGE_PATH, sp);
    EXPECT_EQ(type, static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
    EXPECT_EQ(sp, "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/Pictures/IMG.jpg");
    NativeRdb::ValueObject dummy;
    EXPECT_FALSE(values.GetObject(MediaColumn::MEDIA_TITLE, dummy));
    EXPECT_FALSE(values.GetObject(MediaColumn::MEDIA_NAME, dummy));
    EXPECT_FALSE(values.GetObject(PhotoColumn::PHOTO_SOURCE_PATH, dummy));
}

// Branch: with rename → set type=3 + storage_path + title + display_name + source_path
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_fill_lake_with_rename_025, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.needRenameOnConflict = true;
    fileInfo.dstStoragePath = "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/Pictures/IMG(2).jpg";
    fileInfo.sourcePath = "/storage/emulated/0/Pictures/IMG.jpg";
    NativeRdb::ValuesBucket values;
    restoreService->FillLakeMergedValues(fileInfo, values);
    int32_t type = 0;
    std::string sp, dn, title, srcp;
    MediaValuesBucketUtils::GetInt(values, PhotoColumn::PHOTO_FILE_SOURCE_TYPE, type);
    MediaValuesBucketUtils::GetString(values, PhotoColumn::PHOTO_STORAGE_PATH, sp);
    MediaValuesBucketUtils::GetString(values, MediaColumn::MEDIA_NAME, dn);
    MediaValuesBucketUtils::GetString(values, MediaColumn::MEDIA_TITLE, title);
    MediaValuesBucketUtils::GetString(values, PhotoColumn::PHOTO_SOURCE_PATH, srcp);
    EXPECT_EQ(type, static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE));
    EXPECT_EQ(sp, "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/Pictures/IMG(2).jpg");
    EXPECT_EQ(dn, "IMG(2).jpg");
    EXPECT_EQ(title, "IMG(2)");
    EXPECT_EQ(srcp, "/storage/emulated/0/Pictures/IMG(2).jpg");
}

// Branch: rename with empty sourcePath → skip source_path
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_fill_lake_rename_empty_source_026, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.needRenameOnConflict = true;
    fileInfo.dstStoragePath = "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/Pictures/IMG(2).jpg";
    fileInfo.sourcePath = "";
    NativeRdb::ValuesBucket values;
    restoreService->FillLakeMergedValues(fileInfo, values);
    NativeRdb::ValueObject dummy;
    EXPECT_TRUE(values.GetObject(PhotoColumn::PHOTO_STORAGE_PATH, dummy));
    EXPECT_TRUE(values.GetObject(MediaColumn::MEDIA_NAME, dummy));
    EXPECT_FALSE(values.GetObject(PhotoColumn::PHOTO_SOURCE_PATH, dummy));
}

// Branch: precondition fail (fileIdNew=0) → return false
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_fill_merged_precondition_fail_027, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.fileIdNew = 0;
    fileInfo.isNew = false;
    fileInfo.needVisible = true;
    fileInfo.needUpdatePositionToLocalAndCloud = true;
    NativeRdb::ValuesBucket values;
    EXPECT_FALSE(restoreService->FillMergedPhotoValues(fileInfo, values));
    NativeRdb::ValueObject dummy;
    EXPECT_FALSE(values.GetObject(PhotoColumn::PHOTO_POSITION, dummy));
}

// Branch: needStoreAtStoragePath=true → FillLakeMergedValues called
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_fill_merged_store_true_028, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.fileIdNew = 1;
    fileInfo.isNew = false;
    fileInfo.needVisible = true;
    fileInfo.needUpdatePositionToLocalAndCloud = true;
    fileInfo.needStoreAtStoragePath = true;
    fileInfo.needRenameOnConflict = false;
    fileInfo.dstStoragePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    NativeRdb::ValuesBucket values;
    EXPECT_TRUE(restoreService->FillMergedPhotoValues(fileInfo, values));
    NativeRdb::ValueObject dummy;
    EXPECT_TRUE(values.GetObject(PhotoColumn::PHOTO_POSITION, dummy));
    EXPECT_TRUE(values.GetObject(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, dummy));
    EXPECT_TRUE(values.GetObject(PhotoColumn::PHOTO_STORAGE_PATH, dummy));
}

// Branch: needStoreAtStoragePath=false → no lake fields
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_fill_merged_store_false_029, TestSize.Level2)
{
    FileInfo fileInfo;
    fileInfo.fileIdNew = 1;
    fileInfo.isNew = false;
    fileInfo.needVisible = true;
    fileInfo.needUpdatePositionToLocalAndCloud = true;
    fileInfo.needStoreAtStoragePath = false;
    NativeRdb::ValuesBucket values;
    EXPECT_TRUE(restoreService->FillMergedPhotoValues(fileInfo, values));
    NativeRdb::ValueObject dummy;
    EXPECT_TRUE(values.GetObject(PhotoColumn::PHOTO_POSITION, dummy));
    EXPECT_FALSE(values.GetObject(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, dummy));
    EXPECT_FALSE(values.GetObject(PhotoColumn::PHOTO_STORAGE_PATH, dummy));
}

// Branch: cross-lake (inside lake static → outside moving) → delete source lake file
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_cross_lake_delete_source_030, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.subtype = 0;
    fileInfo.effectMode = 0;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = LAKE_TEST_DIR + "cross_del.jpg";
    fileInfo.filePath = LAKE_TEST_DIR + "cross_del.jpg";
    fileInfo.isStoragePathExistInDb = false;
    LakeCreateTestFile(fileInfo.filePath);
    ASSERT_TRUE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "";
    rowData.subtype = static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
    rowData.effectMode = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_FALSE(fileInfo.needStoreAtStoragePath);
    EXPECT_FALSE(fileInfo.needUpdatePositionToLocalAndCloud);
    EXPECT_TRUE(fileInfo.needMergeThumbnail);
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
}

// Branch: cross-lake but isStoragePathExistInDb=true → keep source lake file
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_cross_lake_keep_if_in_db_031, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.subtype = 0;
    fileInfo.effectMode = 0;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = LAKE_TEST_DIR + "cross_keep.jpg";
    fileInfo.filePath = LAKE_TEST_DIR + "cross_keep.jpg";
    fileInfo.isStoragePathExistInDb = true;
    LakeCreateTestFile(fileInfo.filePath);
    ASSERT_TRUE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "";
    rowData.subtype = static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
    rowData.effectMode = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
    MediaFileUtils::DeleteFile(fileInfo.filePath);
}

// Branch: cross-lake mismatch but source is non-lake → no deletion
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_cross_lake_non_lake_source_032, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_BACKUP_DIR + "Photo/0/");
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.subtype = static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
    fileInfo.effectMode = 0;
    fileInfo.fileSourceType = 0;
    fileInfo.storagePath = "";
    fileInfo.filePath = LAKE_TEST_BACKUP_DIR + "Photo/0/nondel.jpg";
    LakeCreateTestFile(fileInfo.filePath);
    ASSERT_TRUE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "/mnt/data/100/HO_MEDIA/Pictures/IMG.jpg";
    rowData.subtype = 0;
    rowData.effectMode = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
    MediaFileUtils::DeleteFile(fileInfo.filePath);
}

// Branch: needMove=false (IsSameAssetForCloudIdMove=false), no mismatch → delete source lake file
HWTEST_F(MediaLibraryBackupCloneTest, lake_clone_cross_lake_content_mismatch_033, TestSize.Level2)
{
    MediaPureFileUtils::CreateDirectory(LAKE_TEST_DIR);
    FileInfo fileInfo;
    fileInfo.needMove = false;
    fileInfo.subtype = 0;
    fileInfo.effectMode = 0;
    fileInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    fileInfo.storagePath = LAKE_TEST_DIR + "content_mismatch.jpg";
    fileInfo.filePath = LAKE_TEST_DIR + "content_mismatch.jpg";
    fileInfo.isStoragePathExistInDb = false;
    LakeCreateTestFile(fileInfo.filePath);
    ASSERT_TRUE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
    PhotosDao::PhotosRowData rowData;
    rowData.storagePath = "";
    rowData.subtype = 0;
    rowData.effectMode = 0;
    restoreService->HandleLakeDuplicateMigration(fileInfo, rowData);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(fileInfo.filePath));
}

static shared_ptr<NativeRdb::RdbStore> CreateDualCloneTestStore()
{
    MediaPureFileUtils::CreateDirectory(CONFIG_DB_DIRECTORY);
    std::string path = CONFIG_DB_DIRECTORY + "/photo_MediaInfo.db";
    NativeRdb::RdbStoreConfig config(path);
    CloneOpenCall helper;
    int errCode = 0;
    shared_ptr<NativeRdb::RdbStore> store = NativeRdb::RdbHelper::GetRdbStore(config, 1, helper, errCode);
    if (store == nullptr) {
        return nullptr;
    }
    store->ExecuteSql(PhotoUpgrade::CREATE_PHOTO_TABLE);
    return store;
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_CloudInheritWithLocal, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_CloudInheritWithLocal");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag) "
        "VALUES (1, 'test', 'photo1.jpg', 1000, 'cloud_001', " +
        to_string(static_cast<int32_t>(PhotoPositionType::CLOUD)) + ", 0)");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "cloud_001";
    fileInfo.localMediaId = 100;
    fileInfo.displayName = "photo1.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_FALSE(hasSame);
    EXPECT_TRUE(fileInfo.needMove);
    EXPECT_EQ(fileInfo.position, static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    EXPECT_TRUE(fileInfo.needUpdatePositionToLocalAndCloud);
    EXPECT_FALSE(fileInfo.needUpdate);
    EXPECT_FALSE(fileInfo.needMergeThumbnail);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_CloudInheritWithLocal");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_CloudInheritBothPureCloud, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_CloudInheritBothPureCloud");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag) "
        "VALUES (3, 'test', 'photo3.jpg', 1000, 'cloud_003', " +
        to_string(static_cast<int32_t>(PhotoPositionType::CLOUD)) + ", 0)");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "cloud_003";
    fileInfo.localMediaId = -1;
    fileInfo.displayName = "photo3.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_FALSE(hasSame);
    EXPECT_TRUE(fileInfo.needMergeThumbnail);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_FALSE(fileInfo.needUpdatePositionToLocalAndCloud);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_CloudInheritBothPureCloud");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_LocalTargetDrop, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_LocalTargetDrop");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag) "
        "VALUES (4, 'test', 'photo4.jpg', 1000, 'cloud_004', " +
        to_string(static_cast<int32_t>(PhotoPositionType::LOCAL)) + ", 0)");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "cloud_004";
    fileInfo.localMediaId = 100;
    fileInfo.displayName = "photo4.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_TRUE(hasSame);
    EXPECT_FALSE(fileInfo.needMove);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_LocalTargetDrop");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_CloudInheritVideo, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_CloudInheritVideo");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag) "
        "VALUES (5, 'test', 'video1.mp4', 2000, 'cloud_005', " +
        to_string(static_cast<int32_t>(PhotoPositionType::CLOUD)) + ", 0)");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "cloud_005";
    fileInfo.localMediaId = 100;
    fileInfo.displayName = "video1.mp4";
    fileInfo.fileSize = 2000;
    fileInfo.orientation = 90;
    fileInfo.fileType = MediaType::MEDIA_TYPE_VIDEO;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_FALSE(hasSame);
    // Video asset does not compare orientation in IsSameAssetForCloudIdMove
    EXPECT_TRUE(fileInfo.needMove);
    EXPECT_EQ(fileInfo.position, static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    EXPECT_TRUE(fileInfo.needUpdatePositionToLocalAndCloud);
    EXPECT_FALSE(fileInfo.needMergeThumbnail);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_CloudInheritVideo");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_LakeNonPureCloudDuplicate, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_LakeNonPureCloudDuplicate");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag, "
        "file_source_type, storage_path) VALUES (6, 'outer/path/lake1.jpg', 'lake1.jpg', 1000, 'lake_001', " +
        to_string(static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD)) + ", 0, " +
        to_string(static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE)) + ", 'inner/lake/path/lake1.jpg')");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "lake_001";
    fileInfo.localMediaId = 100;
    fileInfo.displayName = "lake1.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_TRUE(hasSame);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_FALSE(fileInfo.needUpdatePositionToLocalAndCloud);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_LakeNonPureCloudDuplicate");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_LakePositionCloudInherit, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_LakePositionCloudInherit");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    // Lake asset with position==CLOUD must still be routed to the lake branch, not the pure-cloud branch.
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag, "
        "file_source_type, storage_path) VALUES (8, 'outer/path/lake3.jpg', 'lake3.jpg', 1000, 'lake_003', " +
        to_string(static_cast<int32_t>(PhotoPositionType::CLOUD)) + ", 0, " +
        to_string(static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE)) + ", 'inner/lake/path/lake3.jpg')");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "lake_003";
    fileInfo.localMediaId = 100;
    fileInfo.displayName = "lake3.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_FALSE(hasSame);
    EXPECT_TRUE(fileInfo.needMove);
    EXPECT_EQ(fileInfo.position, static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    EXPECT_TRUE(fileInfo.needUpdatePositionToLocalAndCloud);
    EXPECT_EQ(fileInfo.dstStoragePath, "inner/lake/path/lake3.jpg");
    EXPECT_TRUE(fileInfo.needStoreAtStoragePath);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_LakePositionCloudInherit");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_LakePositionCloudStoragePathEmpty, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_LakePositionCloudStoragePathEmpty");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    // Lake file without a lake storage path falls back to the pure-cloud branch: no lake fields backfilled.
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag, "
        "file_source_type, storage_path) VALUES (8, 'outer/path/lake_empty.jpg', 'lake_empty.jpg', 1000, "
        "'lake_003', " +
        to_string(static_cast<int32_t>(PhotoPositionType::CLOUD)) + ", 0, " +
        to_string(static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE)) + ", '')");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "lake_003";
    fileInfo.localMediaId = 100;
    fileInfo.displayName = "lake_empty.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_FALSE(hasSame);
    EXPECT_TRUE(fileInfo.needMove);
    EXPECT_EQ(fileInfo.position, static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    EXPECT_TRUE(fileInfo.needUpdatePositionToLocalAndCloud);
    // Without a lake storage path the target is treated as a pure-cloud asset, so no lake fields carried.
    EXPECT_TRUE(fileInfo.dstStoragePath.empty());
    EXPECT_FALSE(fileInfo.needStoreAtStoragePath);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_LakePositionCloudStoragePathEmpty");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_LakePositionCloudHidden, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_LakePositionCloudHidden");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag, "
        "file_source_type, storage_path, hidden, date_trashed) VALUES (8, 'outer/path/lake_hidden.jpg', "
        "'lake_hidden.jpg', 1000, 'lake_003', " +
        to_string(static_cast<int32_t>(PhotoPositionType::CLOUD)) + ", 0, " +
        to_string(static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE)) + ", 'inner/lake/path/lake_hidden.jpg', 1, 0)");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "lake_003";
    fileInfo.localMediaId = 100;
    fileInfo.displayName = "lake_hidden.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_FALSE(hasSame);
    EXPECT_TRUE(fileInfo.needMove);
    EXPECT_EQ(fileInfo.position, static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD));
    EXPECT_TRUE(fileInfo.needUpdatePositionToLocalAndCloud);
    EXPECT_EQ(fileInfo.dstStoragePath, "inner/lake/path/lake_hidden.jpg");
    EXPECT_FALSE(fileInfo.needStoreAtStoragePath);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_LakePositionCloudHidden");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_LakePureCloudDuplicateCount, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_LakePureCloudDuplicateCount");
    auto store = CreateDualCloneTestStore();
    ASSERT_NE(store, nullptr);
    // Lake pure-cloud target without a local copy on source: inherit thumbnail and count the duplicate.
    store->ExecuteSql("INSERT INTO Photos (file_id, data, display_name, size, cloud_id, position, clean_flag, "
        "file_source_type, storage_path) VALUES (9, 'not_exist_path.jpg', 'lake_pure.jpg', 1000, 'lake_009', " +
        to_string(static_cast<int32_t>(PhotoPositionType::CLOUD)) + ", 0, " +
        to_string(static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE)) + ", 'inner/lake/path/lake_pure.jpg')");
    FileInfo fileInfo;
    fileInfo.cloudUniqueId = "lake_009";
    fileInfo.localMediaId = -1;
    fileInfo.displayName = "lake_pure.jpg";
    fileInfo.fileSize = 1000;
    fileInfo.orientation = 0;
    fileInfo.fileType = MediaType::MEDIA_TYPE_IMAGE;

    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    upgradeRestore->photosRestore_.OnStart(store, store);
    bool hasSame = upgradeRestore->HasSameFileForDualClone(fileInfo);
    EXPECT_FALSE(hasSame);
    EXPECT_TRUE(fileInfo.needMergeThumbnail);
    EXPECT_FALSE(fileInfo.needMove);
    EXPECT_FALSE(fileInfo.needUpdatePositionToLocalAndCloud);
    EXPECT_EQ(fileInfo.dstStoragePath, "inner/lake/path/lake_pure.jpg");
    EXPECT_TRUE(fileInfo.needStoreAtStoragePath);
    EXPECT_EQ(upgradeRestore->migratePhotoDuplicateNumber_, 1);
    EXPECT_EQ(upgradeRestore->migrateLakePhotoDuplicateNumber_, 0);

    store->ExecuteSql("DROP TABLE IF EXISTS Photos");
    MEDIA_INFO_LOG("End UpgradeRestore_LakePureCloudDuplicateCount");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_RestoreLcdAndThumbFromCloud_SourceThumbMissing, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_RestoreLcdAndThumbFromCloud_SourceThumbMissing");
    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    FileInfo fileInfo;
    bool retLcd = upgradeRestore->RestoreLcdAndThumbFromCloud(fileInfo, 1, DUAL_FRAME_CLONE_RESTORE_ID);
    EXPECT_FALSE(retLcd);
    bool retThm = upgradeRestore->RestoreLcdAndThumbFromCloud(fileInfo, 0, DUAL_FRAME_CLONE_RESTORE_ID);
    EXPECT_FALSE(retThm);
    fileInfo.localThumbPath = TEST_DIR_PATH;
    fileInfo.localBigThumbPath = TEST_DIR_PATH;
    retLcd = upgradeRestore->RestoreLcdAndThumbFromCloud(fileInfo, 1, DUAL_FRAME_CLONE_RESTORE_ID);
    EXPECT_FALSE(retLcd);
    MEDIA_INFO_LOG("End UpgradeRestore_RestoreLcdAndThumbFromCloud_SourceThumbMissing");
}

HWTEST_F(MediaLibraryBackupCloneTest, UpgradeRestore_MoveMigrateCloudFile_FailNotInterrupt, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start UpgradeRestore_MoveMigrateCloudFile_FailNotInterrupt");
    auto upgradeRestore = std::make_unique<UpgradeRestore>("", "", DUAL_FRAME_CLONE_RESTORE_ID, "");
    FileInfo fileInfo;
    fileInfo.needMove = true;
    fileInfo.needMergeThumbnail = true;
    fileInfo.cloudPath = TEST_DIR_PATH;
    fileInfo.cloudUniqueId = "cloud_006";
    fileInfo.localThumbPath = TEST_DIR_PATH;
    fileInfo.localBigThumbPath = TEST_DIR_PATH;
    std::vector<FileInfo> fileInfos = {fileInfo};
    int32_t fileMoveCount = 0;
    int32_t videoFileMoveCount = 0;
    int32_t sceneCode = DUAL_FRAME_CLONE_RESTORE_ID;
    upgradeRestore->MoveMigrateCloudFile(fileInfos, fileMoveCount, videoFileMoveCount, sceneCode);
    EXPECT_EQ(upgradeRestore->migrateFileNumber_, 0);
    MEDIA_INFO_LOG("End UpgradeRestore_MoveMigrateCloudFile_FailNotInterrupt");
}

HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_cleanup_temp_backup_dir_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_cleanup_temp_backup_dir_001");
    std::string origDir = restoreService->backupRestoreDir_;
    restoreService->backupRestoreDir_ = TEST_PATH;
 
    // Branch 1: temp backup dir does not exist, cleanup should succeed directly
    EXPECT_TRUE(restoreService->CleanupTempBackupDir());
 
    // Branch 2: temp backup dir exists, should be deleted and return true
    std::string tmpDir = std::string(TEST_PATH) + "/storage/media/local/files/.backup/backup/media_temp_rdb";
    ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(tmpDir));
    EXPECT_TRUE(MediaFileUtils::IsDirExists(tmpDir));
    EXPECT_TRUE(restoreService->CleanupTempBackupDir());
    EXPECT_FALSE(MediaFileUtils::IsDirExists(tmpDir));
 
    restoreService->backupRestoreDir_ = origDir;
}
 
HWTEST_F(MediaLibraryBackupCloneTest, medialibrary_parse_dst_device_backup_info_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("Start medialibrary_parse_dst_device_backup_info_002");
 
    restoreService->restoreInfo_ =
        R"([{"type": "compatibility_info", "detail": "{\"backupHdcEnable\": true, \"share\": true}"}])";
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_TRUE(restoreService->dstDeviceBackupInfo_.hdcEnabled);
    EXPECT_TRUE(restoreService->dstDeviceBackupInfo_.shareEnabled);
 
    restoreService->restoreInfo_ =
        R"([{"type": "compatibility_info", "detail": "{\"backupHdcEnable\": true, \"share\": false}"}])";
    restoreService->ParseDstDeviceBackupInfo();
    EXPECT_TRUE(restoreService->dstDeviceBackupInfo_.hdcEnabled);
    EXPECT_TRUE(restoreService->dstDeviceBackupInfo_.shareEnabled);
}
} // namespace Media
} // namespace OHOS
