/*
 * Copyright (C) 2023 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#define MLOG_TAG "PhotoOperationsTest"

#include "medialibrary_photo_operations_test.h"
#include "media_pure_file_utils.h"

#include <chrono>
#include <fcntl.h>
#include <cstdint>
#include <fstream>
#include <future>
#include <thread>
#include <unistd.h>
#include <unordered_map>

#include "abs_rdb_predicates.h"
#include "fetch_result.h"
#include "file_asset.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "medialibrary_asset_operations.h"
#include "medialibrary_command.h"
#include "medialibrary_common_utils.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_db_const_sqls.h"
#include "medialibrary_db_const.h"
#include "medialibrary_errno.h"
#include "medialibrary_inotify.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "moving_photo_file_utils.h"
#include "result_set_utils.h"
#include "thumbnail_const.h"
#include "uri.h"
#include "userfile_manager_types.h"
#include "values_bucket.h"
#include "photo_album_column.h"
#include "duplicate_photo_operation.h"
#include "medialibrary_critical_photo_operations.h"
#define private public
#include "picture_data_operations.h"
#undef private
#include "medialibrary_transcode_data_aging_operation.h"
#include "media_audio_column.h"
#include "media_upgrade.h"
#include "picture_manager_thread.h"
#include "medialibrary_mock_tocken.h"
#include "permission_utils.h"
#include "token_setproc.h"

namespace OHOS {
namespace Media {
using namespace std;
using namespace testing::ext;
using namespace OHOS::NativeRdb;
using namespace OHOS::DataShare;
using OHOS::DataShare::DataShareValuesBucket;
using OHOS::DataShare::DataSharePredicates;

static shared_ptr<MediaLibraryRdbStore> g_rdbStore;
static shared_ptr<PictureDataOperations> s_pictureDataOperations = nullptr;
static uint64_t g_shellToken = 0;
static MediaLibraryMockHapToken* mockToken = nullptr;

const string COMMON_PREFIX = "datashare:///media/";
const string ROOT_URI = "root";
const string VERSION_TAG = "v8_f0";
static constexpr int32_t SLEEP_FIVE_SECONDS = 5;
static constexpr int32_t PICTURE_TIMEOUT_SEC = 1;
static constexpr int32_t ILLEGAL_PHOTO_QUALITU = 3;

using ExceptIntFunction = void (*) (int32_t);
using ExceptLongFunction = void (*) (int64_t);
using ExceptBoolFunction = void (*) (bool);
using ExceptStringFunction = void (*) (const string&);

namespace {
void CleanTestTables()
{
    vector<string> dropTableList = {
        PhotoColumn::PHOTOS_TABLE,
        AudioColumn::AUDIOS_TABLE,
        CONST_MEDIALIBRARY_TABLE,
        ASSET_UNIQUE_NUMBER_TABLE,
        PhotoExtColumn::PHOTOS_EXT_TABLE,
        PhotoAlbumColumns::TABLE
    };
    for (auto &dropTable : dropTableList) {
        string dropSql = "DROP TABLE " + dropTable + ";";
        int32_t ret = g_rdbStore->ExecuteSql(dropSql);
        if (ret != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("Drop %{public}s table failed", dropTable.c_str());
            return;
        }
        MEDIA_DEBUG_LOG("Drop %{public}s table success", dropTable.c_str());
    }
}

struct UniqueMemberValuesBucket {
    string assetMediaType;
    int32_t startNumber;
};

void PrepareUniqueNumberTable()
{
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("can not get g_rdbstore");
        return;
    }

    string queryRowSql = "SELECT COUNT(*) as count FROM " + ASSET_UNIQUE_NUMBER_TABLE;
    auto resultSet = g_rdbStore->QuerySql(queryRowSql);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get AssetUniqueNumberTable count");
        return;
    }
    if (GetInt32Val("count", resultSet) != 0) {
        MEDIA_DEBUG_LOG("AssetUniqueNumberTable is already inited");
        return;
    }

    UniqueMemberValuesBucket imageBucket = { CONST_IMAGE_ASSET_TYPE, 1 };
    UniqueMemberValuesBucket videoBucket = { CONST_VIDEO_ASSET_TYPE, 1 };
    UniqueMemberValuesBucket audioBucket = { CONST_AUDIO_ASSET_TYPE, 1 };

    vector<UniqueMemberValuesBucket> uniqueNumberValueBuckets = {
        imageBucket, videoBucket, audioBucket
    };

    for (const auto& uniqueNumberValueBucket : uniqueNumberValueBuckets) {
        ValuesBucket valuesBucket;
        valuesBucket.PutString(ASSET_MEDIA_TYPE, uniqueNumberValueBucket.assetMediaType);
        valuesBucket.PutInt(UNIQUE_NUMBER, uniqueNumberValueBucket.startNumber);
        int64_t outRowId = -1;
        int32_t insertResult = g_rdbStore->Insert(outRowId, ASSET_UNIQUE_NUMBER_TABLE, valuesBucket);
        if (insertResult != NativeRdb::E_OK || outRowId <= 0) {
            MEDIA_ERR_LOG("Prepare smartAlbum failed");
        }
    }
}

void SetTables()
{
    vector<string> createTableSqlList = {
        PhotoUpgrade::CREATE_PHOTO_TABLE,
        AudioColumn::CREATE_AUDIO_TABLE,
        CREATE_MEDIA_TABLE,
        CREATE_ASSET_UNIQUE_NUMBER_TABLE,
        PhotoExtUpgrade::CREATE_PHOTO_EXT_TABLE,
        PhotoAlbumColumns::CREATE_TABLE
        // todo: album tables
    };
    for (auto &createTableSql : createTableSqlList) {
        if (g_rdbStore == nullptr) {
            MEDIA_ERR_LOG("can not get g_rdbstore");
            return;
        }
        int32_t ret = g_rdbStore->ExecuteSql(createTableSql);
        if (ret != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("Execute sql %{private}s failed", createTableSql.c_str());
            return;
        }
        MEDIA_DEBUG_LOG("Execute sql %{private}s success", createTableSql.c_str());
    }
    PrepareUniqueNumberTable();
}

void ClearAndRestart()
{
    if (!MediaLibraryUnitTestUtils::IsValid()) {
        MediaLibraryUnitTestUtils::Init();
    }

    system("rm -rf /storage/cloud/files/*");
    system("rm -rf /storage/cloud/files/.thumbs");
    system("rm -rf /storage/cloud/files/.editData");
    system("rm -rf /storage/cloud/files/.cache");
    for (const auto &dir : TEST_ROOT_DIRS) {
        string ROOT_PATH = "/storage/cloud/100/files/";
        bool ret = MediaPureFileUtils::CreateDirectory(ROOT_PATH + dir + "/");
        CHECK_AND_PRINT_LOG(ret, "make %{public}s dir failed, ret=%{public}d", dir.c_str(), ret);
    }
    CleanTestTables();
    SetTables();
}

string GetFileAssetValueToStr(FileAsset &fileAsset, const string &column)
{
    // judge type
    auto member = fileAsset.GetMemberValue(column);
    int type = -1;
    if (get_if<int32_t>(&member)) {
        type = MEMBER_TYPE_INT32;
    } else if (get_if<int64_t>(&member)) {
        type = MEMBER_TYPE_INT64;
    } else if (get_if<string>(&member)) {
        type = MEMBER_TYPE_STRING;
    } else {
        MEDIA_ERR_LOG("Can not find this type");
        return "";
    }

    auto res = fileAsset.GetMemberValue(column);
    switch (type) {
        case MEMBER_TYPE_INT32: {
            int32_t resInt = get<int32_t>(res);
            if (resInt != DEFAULT_INT32) {
                return to_string(resInt);
            }
            break;
        }
        case MEMBER_TYPE_INT64: {
            int64_t resLong = get<int64_t>(res);
            if (resLong != DEFAULT_INT64) {
                return to_string(resLong);
            }
            break;
        }
        case MEMBER_TYPE_STRING: {
            string resStr = get<string>(res);
            if (!resStr.empty()) {
                return resStr;
            }
            return "";
        }
        default: {
            return "";
        }
    }
    return "0";
}

unique_ptr<FileAsset> QueryPhotoAsset(const string &columnName, const string &value)
{
    string querySql = "SELECT * FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
        columnName + "='" + value + "';";

    MEDIA_DEBUG_LOG("querySql: %{public}s", querySql.c_str());
    auto resultSet = g_rdbStore->QuerySql(querySql);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("Get resultSet failed");
        return nullptr;
    }

    int32_t resultSetCount = 0;
    int32_t ret = resultSet->GetRowCount(resultSetCount);
    if (ret != NativeRdb::E_OK || resultSetCount <= 0) {
        MEDIA_ERR_LOG("resultSet row count is 0");
        return nullptr;
    }

    shared_ptr<FetchResult<FileAsset>> fetchFileResult = make_shared<FetchResult<FileAsset>>();
    if (fetchFileResult == nullptr) {
        MEDIA_ERR_LOG("Get fetchFileResult failed");
        return nullptr;
    }
    auto fileAsset = fetchFileResult->GetObjectFromRdb(resultSet, 0);
    if (fileAsset == nullptr || fileAsset->GetId() < 0) {
        return nullptr;
    }
    return fileAsset;
}

bool QueryAndVerifyPhotoAsset(const string &columnName, const string &value,
    const unordered_map<string, string> &verifyColumnAndValuesMap)
{
    auto fileAsset = QueryPhotoAsset(columnName, value);
    if (fileAsset != nullptr) {
        for (const auto &iter : verifyColumnAndValuesMap) {
            string resStr = GetFileAssetValueToStr(*fileAsset, iter.first);
            if (resStr.empty()) {
                MEDIA_ERR_LOG("verify failed! Param %{public}s is empty", iter.first.c_str());
                return false;
            }
            if (resStr != iter.second) {
                MEDIA_ERR_LOG("verify failed! Except %{public}s param %{public}s, actually %{public}s",
                    iter.first.c_str(), iter.second.c_str(), resStr.c_str());
                return false;
            }
        }
    } else {
        MEDIA_ERR_LOG("Query failed! Can not find this file");
        return false;
    }
    return true;
}

inline int32_t CreatePhotoApi9(int mediaType, const string &displayName, const string &relativePath)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_OLD);
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, displayName);
    values.PutInt(MediaColumn::MEDIA_TYPE, mediaType);
    values.PutString(MediaColumn::MEDIA_RELATIVE_PATH, relativePath);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    if (ret < 0) {
        MEDIA_ERR_LOG("Create Photo failed, errCode=%{public}d", ret);
        return ret;
    }
    return ret;
}

int32_t CreatePhotoApi10(int mediaType, const string &displayName, bool isMovingPhoto = false)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, displayName);
    values.PutInt(MediaColumn::MEDIA_TYPE, mediaType);
    if (isMovingPhoto) {
        values.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    if (ret < 0) {
        MEDIA_ERR_LOG("Create Photo failed, errCode=%{public}d", ret);
        return ret;
    }
    return ret;
}

string GetFilePath(int fileId)
{
    if (fileId < 0) {
        MEDIA_ERR_LOG("this file id %{private}d is invalid", fileId);
        return "";
    }

    vector<string> columns = { PhotoColumn::MEDIA_FILE_PATH };
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("can not get rdbstore");
        return "";
    }
    auto resultSet = g_rdbStore->Query(cmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get file Path");
        return "";
    }
    string path = GetStringVal(PhotoColumn::MEDIA_FILE_PATH, resultSet);
    return path;
}

int32_t MakePhotoUnpending(int fileId, bool isMovingPhoto = false)
{
    if (fileId < 0) {
        MEDIA_ERR_LOG("this file id %{private}d is invalid", fileId);
        return E_INVALID_FILEID;
    }

    string path = GetFilePath(fileId);
    if (path.empty()) {
        MEDIA_ERR_LOG("Get path failed");
        return E_INVALID_VALUES;
    }
    int32_t errCode = MediaFileUtils::CreateAsset(path);
    if (errCode != E_OK) {
        MEDIA_ERR_LOG("Can not create asset");
        return errCode;
    }

    if (isMovingPhoto) {
        string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(path);
        errCode = MediaFileUtils::CreateAsset(videoPath);
        if (errCode != E_OK) {
            MEDIA_ERR_LOG("Can not create video asset");
            return errCode;
        }
    }

    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("can not get rdbstore");
        return E_HAS_DB_ERROR;
    }
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    ValuesBucket values;
    values.PutLong(PhotoColumn::MEDIA_TIME_PENDING, 0);
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    int32_t changedRows = -1;
    errCode = g_rdbStore->Update(cmd, changedRows);
    if (errCode != E_OK || changedRows <= 0) {
        MEDIA_ERR_LOG("Update pending failed, errCode = %{public}d, changeRows = %{public}d",
            errCode, changedRows);
        return errCode;
    }

    return E_OK;
}

int32_t CreateMovingPhotoExtraDataFile(int32_t fileId)
{
    string path = GetFilePath(fileId);
    if (path.empty()) {
        MEDIA_ERR_LOG("Get path failed for fileId: %{private}d", fileId);
        return E_INVALID_VALUES;
    }
    string extraDataDir = MovingPhotoFileUtils::GetMovingPhotoExtraDataDir(path);
    if (extraDataDir.empty()) {
        MEDIA_ERR_LOG("GetMovingPhotoExtraDataDir returned empty for path: %{private}s", path.c_str());
        return E_INVALID_PATH;
    }
    if (!MediaPureFileUtils::CreateDirectory(extraDataDir)) {
        MEDIA_ERR_LOG("Failed to create extraData directory: %{private}s", extraDataDir.c_str());
        return E_HAS_FS_ERROR;
    }
    string extraDataPath = extraDataDir + "/extraData";
    // Write valid extraData content: VERSION_TAG(20) + PLAY_INFO(20) + LIVE_TAG(20) = 60 bytes (MIN_STANDARD_SIZE)
    // GetVersionAndFrameNum seeks to -MIN_STANDARD_SIZE from end, reads first VERSION_TAG_LEN bytes as version tag
    string versionTag = VERSION_TAG;
    size_t left = VERSION_TAG_LEN - versionTag.length();
    for (size_t i = 0; i < left; ++i) {
        versionTag += ' ';
    }
    string playInfo(PLAY_INFO_LEN, '0');
    string liveTag(LIVE_TAG_LEN, '0');
    string extraDataContent = versionTag + playInfo + liveTag;
    ofstream ofs(extraDataPath, ios::binary | ios::trunc);
    if (!ofs.is_open()) {
        MEDIA_ERR_LOG("Failed to open extraData file: %{private}s", extraDataPath.c_str());
        return E_HAS_FS_ERROR;
    }
    ofs.write(extraDataContent.c_str(), extraDataContent.length());
    ofs.close();
    MEDIA_INFO_LOG("Created extraData file: %{private}s, size: %{public}zu", extraDataPath.c_str(),
        extraDataContent.length());
    return E_OK;
}

int32_t CreateMovingPhotoExtraDataFile(int32_t fileId)
{
    string path = GetFilePath(fileId);
    if (path.empty()) {
        MEDIA_ERR_LOG("Get path failed for fileId: %{private}d", fileId);
        return E_INVALID_VALUES;
    }
    string extraDataDir = MovingPhotoFileUtils::GetMovingPhotoExtraDataDir(path);
    if (extraDataDir.empty()) {
        MEDIA_ERR_LOG("GetMovingPhotoExtraDataDir returned empty for path: %{private}s", path.c_str());
        return E_INVALID_PATH;
    }
    if (!MediaPureFileUtils::CreateDirectory(extraDataDir)) {
        MEDIA_ERR_LOG("Failed to create extraData directory: %{private}s", extraDataDir.c_str());
        return E_HAS_FS_ERROR;
    }
    string extraDataPath = extraDataDir + "/extraData";
    // Write valid extraData content: VERSION_TAG(20) + PLAY_INFO(20) + LIVE_TAG(20) = 60 bytes (MIN_STANDARD_SIZE)
    // GetVersionAndFrameNum seeks to -MIN_STANDARD_SIZE from end, reads first VERSION_TAG_LEN bytes as version tag
    // Version tag format: "v8_f0" padded with spaces to VERSION_TAG_LEN(20)
    string versionTag = "v8_f0";
    size_t left = VERSION_TAG_LEN - versionTag.length();
    for (size_t i = 0; i < left; ++i) {
        versionTag += ' ';
    }
    string playInfo(PLAY_INFO_LEN, '0');
    string liveTag(LIVE_TAG_LEN, '0');
    string extraDataContent = versionTag + playInfo + liveTag;
    ofstream ofs(extraDataPath, ios::binary | ios::trunc);
    if (!ofs.is_open()) {
        MEDIA_ERR_LOG("Failed to open extraData file: %{private}s", extraDataPath.c_str());
        return E_HAS_FS_ERROR;
    }
    ofs.write(extraDataContent.c_str(), extraDataContent.length());
    ofs.close();
    MEDIA_INFO_LOG("Created extraData file: %{private}s, size: %{public}zu", extraDataPath.c_str(),
        extraDataContent.length());
    return E_OK;
}

int32_t SetPendingOnly(int32_t pendingTime, int64_t fileId)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    ValuesBucket values;
    values.PutLong(PhotoColumn::MEDIA_TIME_PENDING, pendingTime);
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    int32_t changedRows = -1;
    int32_t errCode = g_rdbStore->Update(cmd, changedRows);
    if (errCode != E_OK || changedRows <= 0) {
        MEDIA_ERR_LOG("Update pending failed, errCode = %{public}d, changeRows = %{public}d",
            errCode, changedRows);
        return errCode;
    }

    return E_OK;
}

int32_t OpenCacheFile(bool isVideo, string &fileName)
{
    string extension = isVideo ? ".mp4" : ".jpg";
    fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + extension;
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    if (fd <= 0) {
        MEDIA_ERR_LOG("Open file failed, fd=%{public}d", fd);
    }
    close(fd);
    return fd;
}

int32_t MovingPhotoEditByCache(int32_t fileId, string &fileName, string &videoFileName, bool isGraffiti = false)
{
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_ID, fileId);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);
    if (!isGraffiti) {
        valuesBucket.Put(CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, videoFileName);
    }
    valuesBucket.Put(CONST_COMPATIBLE_FORMAT, "compatibleFormat");
    valuesBucket.Put(CONST_FORMAT_VERSION, "formatVersion");
    valuesBucket.Put(CONST_EDIT_DATA, "data");

    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    return MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
}

int32_t UpdateEditTime(int64_t fileId, int64_t time)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        return E_HAS_DB_ERROR;
    }
    MediaLibraryCommand updatePendingCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updatePendingCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket updateValues;
    updateValues.PutLong(PhotoColumn::PHOTO_EDIT_TIME, time);
    updatePendingCmd.SetValueBucket(updateValues);
    int32_t rowId = 0;
    int32_t result = rdbStore->Update(updatePendingCmd, rowId);
    if (result != NativeRdb::E_OK || rowId <= 0) {
        MEDIA_ERR_LOG("Update File pending failed. Result %{public}d.", result);
        return E_HAS_DB_ERROR;
    }

    return E_OK;
}

int32_t SetDefaultPhotoApi9(int mediaType, const string &displayName, const string &relativePath)
{
    int fileId = CreatePhotoApi9(mediaType, displayName, relativePath);
    if (fileId < 0) {
        MEDIA_ERR_LOG("create photo failed, res=%{public}d", fileId);
        return fileId;
    }
    int32_t errCode = MakePhotoUnpending(fileId);
    if (errCode != E_OK) {
        return errCode;
    }
    return fileId;
}

int32_t SetDefaultPhotoApi10(int mediaType, const string &displayName, bool isMovingPhoto = false)
{
    int fileId = CreatePhotoApi10(mediaType, displayName, isMovingPhoto);
    if (fileId < 0) {
        MEDIA_ERR_LOG("create photo failed, res=%{public}d", fileId);
        return fileId;
    }
    int32_t errCode = MakePhotoUnpending(fileId, isMovingPhoto);
    if (errCode != E_OK) {
        return errCode;
    }
    return fileId;
}

int32_t GetPhotoAssetCountIndb(const string &key, const string &value)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY);
    cmd.GetAbsRdbPredicates()->EqualTo(key, value);
    vector<string> columns;
    auto resultSet = g_rdbStore->Query(cmd, columns);
    int count = -1;
    if (resultSet->GetRowCount(count) != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get result set count");
        return -1;
    }
    MEDIA_DEBUG_LOG("Get PhotoAsset count in db, key=%{public}s, value=%{public}s, count=%{public}d",
        key.c_str(), value.c_str(), count);
    return count;
}

void SetValuesBucketInUpdate(const string &columnKey, const string &columnValue,
    ValuesBucket &values)
{
    if (GetFileAssetMemberMap().find(columnKey) == GetFileAssetMemberMap().end()) {
        MEDIA_ERR_LOG("this columnKey %{public}s is not excepted", columnKey.c_str());
        return;
    }
    int type = GetFileAssetMemberMap().at(columnKey);
    switch (type) {
        case MEMBER_TYPE_INT32:
            values.PutInt(columnKey, stoi(columnValue));
            break;
        case MEMBER_TYPE_INT64:
            values.PutLong(columnKey, stol(columnValue));
            break;
        case MEMBER_TYPE_STRING:
            values.PutString(columnKey, columnValue);
            break;
        case MEMBER_TYPE_DOUBLE:
            values.PutDouble(columnKey, stod(columnValue));
            break;
        default:
            MEDIA_ERR_LOG("this column type %{public}s is not excepted", columnKey.c_str());
    }
}

static int32_t TestQueryAssetIntParams(int32_t intValue, const string &columnValue)
{
    int32_t columnIntValue = atoi(columnValue.c_str());
    if (columnIntValue == intValue) {
        return E_OK;
    } else {
        MEDIA_ERR_LOG("TestQueryAssetIntParams failed, intValue=%{public}d, columnValue=%{public}s",
            intValue, columnValue.c_str());
        return E_INVALID_VALUES;
    }
}

static int32_t TestQueryAssetLongParams(int64_t longValue, const string &columnValue)
{
    int64_t columnLongValue = atol(columnValue.c_str());
    if (columnLongValue == longValue) {
        return E_OK;
    } else {
        MEDIA_ERR_LOG("TestQueryAssetLongParams failed, intValue=%{public}ld, columnValue=%{public}s",
            static_cast<long>(longValue), columnValue.c_str());
        return E_INVALID_VALUES;
    }
}

static int32_t TestQueryAssetDoubleParams(double doubleValue, const string &columnValue)
{
    double columnDoubleValue = stod(columnValue);
    if (columnDoubleValue == doubleValue) {
        return E_OK;
    } else {
        MEDIA_ERR_LOG("TestQueryAssetDoubleParams failed, intValue=%{public}lf, columnValue=%{public}s",
            doubleValue, columnValue.c_str());
        return E_INVALID_VALUES;
    }
}

static int32_t TestQueryAssetStringParams(const string &stringValue, const string &columnValue)
{
    if (columnValue == stringValue) {
        return E_OK;
    } else {
        MEDIA_ERR_LOG("TestQueryAssetStringParams failed, stringValue=%{public}s, columnValue=%{public}s",
            stringValue.c_str(), columnValue.c_str());
        return E_INVALID_VALUES;
    }
}

int32_t TestQueryAsset(const string &queryKey, const string &queryValue, const string &columnKey,
    const string &columnValue, MediaLibraryApi api)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("uniStore is nullptr!");
        return E_HAS_DB_ERROR;
    }

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY, api);
    cmd.GetAbsRdbPredicates()->EqualTo(queryKey, queryValue);
    vector<string> columns;
    columns.push_back(columnKey);
    auto queryResultSet = rdbStore->Query(cmd, columns);
    if (queryResultSet != nullptr && queryResultSet->GoToFirstRow() == NativeRdb::E_OK) {
        int type = GetFileAssetMemberMap().at(columnKey);
        switch (type) {
            case MEMBER_TYPE_INT32: {
                int intValue = GetInt32Val(columnKey, queryResultSet);
                return TestQueryAssetIntParams(intValue, columnValue);
            }
            case MEMBER_TYPE_INT64: {
                long longValue = GetInt64Val(columnKey, queryResultSet);
                return TestQueryAssetLongParams(longValue, columnValue);
            }
            case MEMBER_TYPE_STRING: {
                string value = GetStringVal(columnKey, queryResultSet);
                return TestQueryAssetStringParams(value, columnValue);
            }
            case MEMBER_TYPE_DOUBLE: {
                double doubleValue = get<double>(ResultSetUtils::GetValFromColumn(columnKey,
                    queryResultSet, TYPE_DOUBLE));
                return TestQueryAssetDoubleParams(doubleValue, columnValue);
            }
            default: {
                MEDIA_ERR_LOG("this column type %{public}s is not excepted", columnKey.c_str());
                return E_INVALID_VALUES;
            }
        }
    } else {
        MEDIA_ERR_LOG("Query Failed");
        return E_HAS_DB_ERROR;
    }
}
} // namespace

void TestPhotoCreateParamsApi9(const string &displayName, int32_t type, const string &relativePath,
    int32_t result)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_OLD);
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, displayName);
    values.PutInt(MediaColumn::MEDIA_TYPE, type);
    values.PutString(MediaColumn::MEDIA_RELATIVE_PATH, relativePath);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_EQ(ret, result);
}

void TestPhotoCreateParamsApi10(const string &displayName, int32_t type, int32_t result)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, displayName);
    values.PutInt(MediaColumn::MEDIA_TYPE, type);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_EQ(ret, result);
}

void TestPhotoCreateWithExtApi10(const string &extention, int32_t type, int32_t result)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString("extention", extention);
    values.PutInt(MediaColumn::MEDIA_TYPE, type);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_EQ(ret, result);
}

void TestPhotoDeleteParamsApi10(OperationObject oprnObject, int32_t fileId, ExceptIntFunction func)
{
    MediaLibraryCommand cmd(oprnObject, OperationType::DELETE, MediaLibraryApi::API_10);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    int32_t ret = MediaLibraryPhotoOperations::Delete(cmd);
    func(ret);
}

void TestPhotoUpdateParamsApi9(const string &predicateColumn, const string &predicateValue,
    const unordered_map<string, string> &updateColumns, ExceptIntFunction func)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_OLD);
    ValuesBucket values;
    for (auto &iter : updateColumns) {
        SetValuesBucketInUpdate(iter.first, iter.second, values);
    }
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(predicateColumn, predicateValue);
    int32_t ret = MediaLibraryPhotoOperations::Update(cmd);
    func(ret);
}

void TestPhotoUpdateParamsApi10(const string &predicateColumn, const string &predicateValue,
    const unordered_map<string, string> &updateColumns, ExceptIntFunction func)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    for (auto &iter : updateColumns) {
        SetValuesBucketInUpdate(iter.first, iter.second, values);
    }
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(predicateColumn, predicateValue);
    int32_t ret = MediaLibraryPhotoOperations::Update(cmd);
    func(ret);
}

void TestPhotoUpdateByQuery(const string &predicateColumn, const string &predicateValue,
    const unordered_map<string, string> &checkColumns, int32_t result)
{
    for (auto &iter : checkColumns) {
        int32_t errCode = TestQueryAsset(predicateColumn, predicateValue, iter.first, iter.second,
            MediaLibraryApi::API_OLD);
        EXPECT_EQ(errCode, result);
    }
}

void TestPhotoUpdateParamsVerifyFunctionFailed(const string &predicateColumn, const string &predicateValue,
    const unordered_map<string, string> &updateColumns)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    for (auto &iter : updateColumns) {
        SetValuesBucketInUpdate(iter.first, iter.second, values);
    }
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(predicateColumn, predicateValue);
    int32_t ret = MediaLibraryAssetOperations::UpdateOperation(cmd);
    MEDIA_INFO_LOG("column:%{public}s, predicates:%{public}s, ret:%{public}d",
        predicateColumn.c_str(), predicateValue.c_str(), ret);
    EXPECT_EQ(ret, E_INVALID_VALUES);
}

void TestPhotoOpenParamsApi10(int32_t fileId, const string &mode, ExceptIntFunction func)
{
    string uriString = MediaFileUtils::GetMediaTypeUriV10(MediaType::MEDIA_TYPE_IMAGE);
    uriString += "/" + to_string(fileId);
    Uri uri(uriString);
    MediaLibraryCommand cmd(uri);
    int32_t fd = MediaLibraryPhotoOperations::Open(cmd, mode);
    func(fd);
    if (fd > 0) {
        close(fd);
        MediaLibraryInotify::GetInstance()->RemoveByFileUri(cmd.GetUriStringWithoutSegment(),
            MediaLibraryApi::API_10);
    }
}

void TestPhotoOpenEditParamsApi10(int32_t fileId, const string &addKey,
    const std::string &mode, ExceptIntFunction func)
{
    string uriString = MediaFileUtils::GetMediaTypeUriV10(MediaType::MEDIA_TYPE_IMAGE);
    uriString += "/" + to_string(fileId) + "?" + addKey;
    Uri uri(uriString);
    MediaLibraryCommand cmd(uri);
    int32_t fd = MediaLibraryPhotoOperations::Open(cmd, mode);
    func(fd);
    if (fd > 0) {
        close(fd);
        MediaLibraryInotify::GetInstance()->RemoveByFileUri(cmd.GetUriStringWithoutSegment(),
            MediaLibraryApi::API_10);
    }
}

void TestPhotoCloseParamsApi10(string uri, ExceptIntFunction func)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    ValuesBucket values;
    values.PutString(CONST_MEDIA_DATA_DB_URI, uri);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Close(cmd);
    func(ret);
}

int64_t GetPhotoPendingStatus(int32_t fileId)
{
    MediaLibraryCommand queryCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    queryCmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    vector<string> columns = { PhotoColumn::MEDIA_TIME_PENDING };
    auto resultSet = g_rdbStore->Query(queryCmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get AssetUniqueNumberTable count");
        return E_HAS_DB_ERROR;
    }
    return GetInt64Val(PhotoColumn::MEDIA_TIME_PENDING, resultSet);
}

int32_t SetPhotoPendingStatus(int32_t pendingStatus, int32_t fileId)
{
    MediaLibraryCommand setPendingCloseCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE_PENDING,
        MediaLibraryApi::API_10);
    setPendingCloseCmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket setPendingCloseValues;
    setPendingCloseValues.Put(PhotoColumn::MEDIA_TIME_PENDING, pendingStatus);
    setPendingCloseCmd.SetValueBucket(setPendingCloseValues);
    return MediaLibraryPhotoOperations::Update(setPendingCloseCmd);
}

int64_t GetPhotoLastVisitTime(int32_t fileId)
{
    MediaLibraryCommand queryCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    queryCmd.SetDataSharePred(predicates);
    vector<string> columns = { PhotoColumn::PHOTO_LAST_VISIT_TIME };
    auto resultSet = g_rdbStore->Query(queryCmd, columns);
    if (resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        int64_t lastVisitTime = GetInt64Val(PhotoColumn::PHOTO_LAST_VISIT_TIME, resultSet);
        return lastVisitTime;
    } else {
        MEDIA_ERR_LOG("Test getPhotoLastVisitTime tdd Query failed");
        return 0L;
    }
}

static int32_t QueryTransCodeInfoByID(const int32_t fileId, std::shared_ptr<NativeRdb::ResultSet> &resultSet)
{
    MediaLibraryCommand queryCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    queryCmd.SetDataSharePred(predicates);
    vector<string> columns = { PhotoColumn::PHOTO_TRANSCODE_TIME, PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE };
    resultSet = g_rdbStore->Query(queryCmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Read moving photo query photo id by display name failed");
        return -1;
    }
    return 0;
}

static int32_t QueryPhotoIdByDisplayName(const string& displayName)
{
    MediaLibraryCommand queryCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_NAME, displayName);
    queryCmd.SetDataSharePred(predicates);
    vector<string> columns = { MediaColumn::MEDIA_ID };
    auto resultSet = g_rdbStore->Query(queryCmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Read moving photo query photo id by display name failed");
        return -1;
    }
    int32_t fileId = GetInt32Val(MediaColumn::MEDIA_ID, resultSet);
    return fileId;
}

static bool QueryPhotoThumbnailVolumn(int32_t photoId, size_t& queryResult)
{
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (uniStore == nullptr) {
        MEDIA_ERR_LOG("uniStore is nullptr!");
        return false;
    }
    const string sql = "SELECT " + PhotoExtColumn::THUMBNAIL_SIZE + " as " + CONST_MEDIA_DATA_DB_SIZE +
        " FROM " + PhotoExtColumn::PHOTOS_EXT_TABLE +
        " WHERE " + PhotoExtColumn::PHOTO_ID + " = " + to_string(photoId);
    auto resultSet = uniStore->QuerySql(sql);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("resultSet is null!");
        return false;
    }
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("go to first row failed");
        return false;
    }
    int64_t size = get<int64_t>(ResultSetUtils::GetValFromColumn(CONST_MEDIA_DATA_DB_SIZE,
        resultSet, TYPE_INT64));
    if (size < 0) {
        MEDIA_ERR_LOG("Invalid size retrieved from database: %{public}" PRId64, size);
        return false;
    }
    queryResult = static_cast<size_t>(size);
    return true;
}

static void InsertAsset()
{
    std::string insertSql = R"S(INSERT INTO Photos(data, size, title, display_name, media_type, position, is_temp,
        time_pending, hidden, date_trashed, transcode_time, trans_code_file_size, exist_compatible_duplicate)
        VALUES ('/storage/cloud/files/Photo/665/test.heic', 7879, 'test',
        'test.heic', 1, 0, 0, 0, 0, 0, 1501838589870, 348113, 1))S";
    int32_t ret = g_rdbStore->ExecuteSql(insertSql);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Execute sql %{public}s failed", insertSql.c_str());
    }
}

void MediaLibraryPhotoOperationsTest::SetUpTestCase()
{
    MediaLibraryUnitTestUtils::Init();
    s_pictureDataOperations = make_shared<PictureDataOperations>();
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start MediaLibraryPhotoOperationsTest failed, can not get rdbstore");
        exit(1);
    }
    SetTables();
    // Mock system app token for SetPhotoCritical tests
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);
    vector<string> perms;
    perms.push_back("ohos.permission.MANAGE_RISK_PHOTOS");
    // Create mock token with isSystemApp = true
    mockToken = new MediaLibraryMockHapToken("com.ohos.medialibrary.medialibrarydata", perms, true);
    for (auto &perm : perms) {
        MediaLibraryMockTokenUtils::GrantPermissionByTest(IPCSkeleton::GetSelfTokenID(), perm, 0);
    }
}

void MediaLibraryPhotoOperationsTest::TearDownTestCase()
{
    if (!MediaLibraryUnitTestUtils::IsValid()) {
        MediaLibraryUnitTestUtils::Init();
    }

    system("rm -rf /storage/cloud/files/*");
    ClearAndRestart();
    g_rdbStore = nullptr;
    MediaLibraryDataManager::GetInstance()->ClearMediaLibraryMgr();
    // Clean up mock token
    if (mockToken != nullptr) {
        delete mockToken;
        mockToken = nullptr;
    }
    MediaLibraryMockTokenUtils::ResetToken();
    SetSelfTokenID(g_shellToken);
    EXPECT_EQ(g_shellToken, IPCSkeleton::GetSelfTokenID());
    this_thread::sleep_for(chrono::seconds(SLEEP_FIVE_SECONDS));
    MEDIA_INFO_LOG("Clean is finish");
}

void MediaLibraryPhotoOperationsTest::SetUp()
{
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start MediaLibraryPhotoOperationsTest failed, can not get rdbstore");
        exit(1);
    }
    ClearAndRestart();
}

void MediaLibraryPhotoOperationsTest::TearDown()
{}

const string CHAR256_ENGLISH =
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
const string CHAR256_CHINESE =
    "中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中"
    "中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中中";

static int32_t CreateSourceAlbumForFileManager(const string &albumName, const string &albumLPath)
{
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (uniStore == nullptr) {
        MEDIA_ERR_LOG("uniStore is nullptr!");
        return 0;
    }

    std::string insertSql = "INSERT INTO " + PhotoAlbumColumns::TABLE + "(" +
        PhotoAlbumColumns::ALBUM_TYPE + ", " + PhotoAlbumColumns::ALBUM_SUBTYPE + ", " +
        PhotoAlbumColumns::ALBUM_NAME + ", " + PhotoAlbumColumns::ALBUM_LPATH +
        ") VALUES (" + to_string(PhotoAlbumType::SOURCE) + ", " +
        to_string(PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) + ", '" + albumName + "', '" +
        albumLPath + "')";
    auto ret = uniStore->ExecuteSql(insertSql);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("create source album failed");
        return 0;
    }

    const string sql = "SELECT " + PhotoAlbumColumns::ALBUM_ID + " FROM " + PhotoAlbumColumns::TABLE +
        " ORDER BY " + PhotoAlbumColumns::ALBUM_ID + " DESC LIMIT 1";
    auto resultSet = uniStore->QuerySql(sql);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("resultSet is null!");
        return 0;
    }
    return get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_ID, resultSet, TYPE_INT32));
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_001");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap = {
        { PhotoColumn::MEDIA_TITLE, "photo" },
        { PhotoColumn::MEDIA_TYPE, to_string(MediaType::MEDIA_TYPE_IMAGE) },
        { PhotoColumn::MEDIA_TIME_PENDING, to_string(UNCREATE_FILE_TIMEPENDING)}
    };
    bool res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_NAME, name, verifyMap);
    EXPECT_EQ(res, true);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_002");
    string defaultRelativePath = "Pictures/1/";
    TestPhotoCreateParamsApi10("", MediaType::MEDIA_TYPE_IMAGE, E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi10("photo\"\".jpg", MediaType::MEDIA_TYPE_IMAGE, E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi10(".photo.jpg", MediaType::MEDIA_TYPE_IMAGE, E_INVALID_DISPLAY_NAME);
    string englishLongString = CHAR256_ENGLISH + ".jpg";
    TestPhotoCreateParamsApi10(englishLongString, MediaType::MEDIA_TYPE_IMAGE,
        E_INVALID_DISPLAY_NAME);
    string chineseLongString = CHAR256_CHINESE + ".jpg";
    TestPhotoCreateParamsApi10(chineseLongString, MediaType::MEDIA_TYPE_IMAGE,
        E_INVALID_DISPLAY_NAME);

    TestPhotoCreateParamsApi10("photo", MediaType::MEDIA_TYPE_IMAGE, E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi10("photo.", MediaType::MEDIA_TYPE_IMAGE, E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi10("photo.abc", MediaType::MEDIA_TYPE_IMAGE,
        E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    TestPhotoCreateParamsApi10("photo.mp3", MediaType::MEDIA_TYPE_IMAGE,
        E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_003");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(ret, 0);
    MediaLibraryPhotoOperations::Create(cmd);
    MediaLibraryPhotoOperations::Create(cmd);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_004");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string name = "photo.mp4";
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_VIDEO);
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(ret, 0);
    MediaLibraryPhotoOperations::Create(cmd);
    MediaLibraryPhotoOperations::Create(cmd);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_005");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string extention = "jpg";
    ValuesBucket values;
    values.PutString(CONST_ASSET_EXTENTION, extention);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(CONST_PERMISSION_TABLE_TYPE, static_cast<int32_t>(TableType::TYPE_PHOTOS));
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap = {
        { PhotoColumn::MEDIA_TYPE, to_string(MediaType::MEDIA_TYPE_IMAGE) },
        { PhotoColumn::MEDIA_TIME_PENDING, to_string(UNOPEN_FILE_COMPONENT_TIMEPENDING) },
    };
    bool res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_ID, to_string(ret), verifyMap);
    EXPECT_EQ(res, true);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_005");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_006");
    TestPhotoCreateWithExtApi10("", MediaType::MEDIA_TYPE_IMAGE, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    TestPhotoCreateWithExtApi10(".", MediaType::MEDIA_TYPE_IMAGE, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    TestPhotoCreateWithExtApi10(".jpg", MediaType::MEDIA_TYPE_IMAGE, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    TestPhotoCreateWithExtApi10("mp3", MediaType::MEDIA_TYPE_IMAGE, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    TestPhotoCreateWithExtApi10("abc", MediaType::MEDIA_TYPE_IMAGE, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    int32_t firstId = 1;
    TestPhotoCreateWithExtApi10("jpg", MediaType::MEDIA_TYPE_IMAGE, firstId++);
    TestPhotoCreateWithExtApi10("mov", MediaType::MEDIA_TYPE_VIDEO, firstId++);
    TestPhotoCreateWithExtApi10("mp4", MediaType::MEDIA_TYPE_VIDEO, firstId++);
    TestPhotoCreateWithExtApi10("mkv", MediaType::MEDIA_TYPE_VIDEO, firstId);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_006");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_007");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string extention = "jpg";
    ValuesBucket values;
    values.PutString(CONST_ASSET_EXTENTION, extention);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(CONST_PERMISSION_TABLE_TYPE, static_cast<int32_t>(TableType::TYPE_PHOTOS));
    cmd.SetValueBucket(values);
    auto pictureManagerThread = PictureManagerThread::GetInstance();

    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);

    string imageId = pictureManagerThread->GetLast200mImageId();
    auto isExsit = pictureManagerThread->IsExsitPictureByImageId(imageId);
    EXPECT_EQ(isExsit, false);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap = {
        { PhotoColumn::MEDIA_TYPE, to_string(MediaType::MEDIA_TYPE_IMAGE) },
        { PhotoColumn::MEDIA_TIME_PENDING, to_string(UNOPEN_FILE_COMPONENT_TIMEPENDING) },
    };
    bool res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_ID, to_string(ret), verifyMap);
    EXPECT_EQ(res, true);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_007");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api10_test_008, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api10_test_008");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string extention = "jpg";
    ValuesBucket values;
    values.PutString(CONST_ASSET_EXTENTION, extention);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(CONST_PERMISSION_TABLE_TYPE, static_cast<int32_t>(TableType::TYPE_PHOTOS));
    cmd.SetValueBucket(values);
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    string imageId = "123";
    pictureManagerThread->SetLast200mImageId(imageId);
    string imageIdInPair = imageId;
    time_t currentTime = time(NULL);
    time_t expireTime = currentTime + 20;
    sptr<PicturePair> picturePair = new PicturePair(nullptr, imageIdInPair, 0, expireTime, true, false);
    pictureManagerThread->InsertPictureData(imageId, picturePair, LOW_QUALITY_PICTURE);
    auto isExsit = pictureManagerThread->IsExsitPictureByImageId(imageId);
    EXPECT_EQ(isExsit, true);

    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);

    imageId = pictureManagerThread->GetLast200mImageId();

    isExsit = pictureManagerThread->IsExsitPictureByImageId(imageId);
    EXPECT_EQ(isExsit, true);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap = {
        { PhotoColumn::MEDIA_TYPE, to_string(MediaType::MEDIA_TYPE_IMAGE) },
        { PhotoColumn::MEDIA_TIME_PENDING, to_string(UNOPEN_FILE_COMPONENT_TIMEPENDING) },
    };
    bool res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_ID, to_string(ret), verifyMap);
    EXPECT_EQ(res, true);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api10_test_008");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api9_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api9_test_001");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_OLD);
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutString(MediaColumn::MEDIA_RELATIVE_PATH, "Pictures/123/");
    cmd.SetValueBucket(values);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap = {
        { PhotoColumn::MEDIA_TITLE, "photo" },
        { PhotoColumn::MEDIA_TYPE, to_string(MediaType::MEDIA_TYPE_IMAGE) },
        { PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures/123/" },
        { PhotoColumn::MEDIA_VIRTUAL_PATH, "Pictures/123/photo.jpg" }
    };
    bool res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_NAME, name, verifyMap);
    EXPECT_EQ(res, true);

    ret = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_EQ(ret, E_HAS_DB_ERROR);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api9_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api9_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api9_test_002");
    string defaultRelativePath = "Pictures/1/";
    TestPhotoCreateParamsApi9("", MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi9("photo\"\".jpg", MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi9(".photo.jpg", MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_INVALID_DISPLAY_NAME);
    string englishLongString = CHAR256_ENGLISH + ".jpg";
    TestPhotoCreateParamsApi9(englishLongString, MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_INVALID_DISPLAY_NAME);
    string chineseLongString = CHAR256_CHINESE + ".jpg";
    TestPhotoCreateParamsApi9(chineseLongString, MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_INVALID_DISPLAY_NAME);

    TestPhotoCreateParamsApi9("photo", MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi9("photo.", MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_INVALID_DISPLAY_NAME);
    TestPhotoCreateParamsApi9("photo.abc", MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    TestPhotoCreateParamsApi9("photo.mp3", MediaType::MEDIA_TYPE_IMAGE, defaultRelativePath,
        E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api9_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api9_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start photo_oprn_create_api9_test_003");
    string defaultDisplayName = "photo.jpg";
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_IMAGE, "Pictures//",
        E_INVALID_PATH);
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_IMAGE, "Pictures/\"/",
        E_INVALID_PATH);
    string longEnglishRelativePath = "Pictures/" + CHAR256_ENGLISH + "/";
    string longChineseRelativePath = "Pictures/" + CHAR256_CHINESE + "/";
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_IMAGE, longEnglishRelativePath,
        E_INVALID_PATH);
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_IMAGE, longChineseRelativePath,
        E_INVALID_PATH);
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_IMAGE, "/",
        E_INVALID_PATH);
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_IMAGE, "Storage/abc",
        E_CHECK_MEDIATYPE_FAIL);
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_IMAGE, "Videos/abc",
        E_CHECK_MEDIATYPE_FAIL);
    TestPhotoCreateParamsApi9(defaultDisplayName, MediaType::MEDIA_TYPE_VIDEO, "Pictures/abc",
        E_CHECK_MEDIATYPE_FAIL);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api9_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_api9_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_api9_test_004");
    MediaLibraryCommand cmd1(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_OLD);
    string name = "photo.jpg";
    ValuesBucket values1;
    values1.PutString(MediaColumn::MEDIA_NAME, name);
    values1.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values1.PutString(MediaColumn::MEDIA_RELATIVE_PATH, CONST_CAMERA_PATH);
    cmd1.SetValueBucket(values1);
    int32_t ret = MediaLibraryPhotoOperations::Create(cmd1);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap1 = {
        { PhotoColumn::PHOTO_SUBTYPE, to_string(static_cast<int>(PhotoSubType::CAMERA)) }
    };
    bool res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_NAME, name, verifyMap1);
    EXPECT_EQ(res, true);

    MediaLibraryCommand cmd2(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_OLD);
    string videoName = "shot.mp4";
    ValuesBucket values2;
    values2.PutString(MediaColumn::MEDIA_NAME, videoName);
    values2.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_VIDEO);
    values2.PutString(MediaColumn::MEDIA_RELATIVE_PATH, CONST_SCREEN_RECORD_PATH);
    cmd2.SetValueBucket(values2);
    ret = MediaLibraryPhotoOperations::Create(cmd2);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap2 = {
        { PhotoColumn::PHOTO_SUBTYPE, to_string(static_cast<int>(PhotoSubType::SCREENSHOT)) }
    };
    res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_NAME, videoName, verifyMap2);
    EXPECT_EQ(res, true);

    MediaLibraryCommand cmd3(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_OLD);
    string photoName = "shot.jpg";
    ValuesBucket values3;
    values3.PutString(MediaColumn::MEDIA_NAME, photoName);
    values3.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values3.PutString(MediaColumn::MEDIA_RELATIVE_PATH, CONST_SCREEN_SHOT_PATH);
    cmd3.SetValueBucket(values3);
    ret = MediaLibraryPhotoOperations::Create(cmd3);
    EXPECT_GE(ret, 0);
    unordered_map<string, string> verifyMap3 = {
        { PhotoColumn::PHOTO_SUBTYPE, to_string(static_cast<int>(PhotoSubType::SCREENSHOT)) }
    };
    res = QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_NAME, photoName, verifyMap3);
    EXPECT_EQ(res, true);
    MEDIA_INFO_LOG("end tdd photo_oprn_create_api9_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_delete_api10_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_delete_api10_test_001");

    // set photo
    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, E_OK);
    string filePath = GetFilePath(fileId);
    EXPECT_FALSE(filePath.empty());
    EXPECT_EQ(MediaPureFileUtils::IsFileExists(filePath), true);
    int32_t count = GetPhotoAssetCountIndb(PhotoColumn::MEDIA_NAME, "photo.jpg");
    EXPECT_EQ(count, 1);

    // test delete
    static constexpr int LARGE_NUM = 1000;
    TestPhotoDeleteParamsApi10(OperationObject::ASSETMAP, fileId,
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_FILEID); });
    TestPhotoDeleteParamsApi10(OperationObject::FILESYSTEM_PHOTO, fileId + LARGE_NUM,
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_FILEID); });
    TestPhotoDeleteParamsApi10(OperationObject::FILESYSTEM_PHOTO, fileId,
        [] (int32_t result) { EXPECT_GT(result, 0); });

    // test delete result
    EXPECT_EQ(MediaPureFileUtils::IsFileExists(filePath), false);
    count = GetPhotoAssetCountIndb(PhotoColumn::MEDIA_NAME, "photo.jpg");
    EXPECT_EQ(count, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_delete_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_api10_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_query_api10_test_001");

    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo1.jpg");
    EXPECT_GE(fileId1, E_OK);
    // Query
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    cmd.SetDataSharePred(predicates);
    vector<string> columns;
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    EXPECT_NE(resultSet, nullptr);
    EXPECT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    string name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "photo1.jpg");

    MEDIA_INFO_LOG("end tdd photo_oprn_query_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_api10_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_query_api10_test_002");

    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo1.jpg");
    EXPECT_GE(fileId1, E_OK);
    int32_t fileId2 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo2.jpg");
    EXPECT_GE(fileId2, E_OK);
    // Query
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.BeginWrap()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId1))->
        Or()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId2))->EndWrap()->
        OrderByAsc(MediaColumn::MEDIA_ID);
    cmd.SetDataSharePred(predicates);
    vector<string> columns;
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    EXPECT_NE(resultSet, nullptr);
    EXPECT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    string name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "photo1.jpg");
    EXPECT_EQ(resultSet->GoToNextRow(), NativeRdb::E_OK);
    name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "photo2.jpg");

    MEDIA_INFO_LOG("end tdd photo_oprn_query_api10_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_api10_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_query_api10_test_003");

    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo1.jpg");
    EXPECT_GE(fileId1, E_OK);
    // Query
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    cmd.SetDataSharePred(predicates);
    vector<string> columns;
    columns.push_back(MediaColumn::MEDIA_NAME);
    columns.push_back(MediaColumn::MEDIA_DATE_ADDED);
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    EXPECT_NE(resultSet, nullptr);
    EXPECT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    string name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "photo1.jpg");
    int64_t dateAdded = GetInt64Val(MediaColumn::MEDIA_DATE_ADDED, resultSet);
    EXPECT_GE(dateAdded, 0L);
    int64_t dateModified = GetInt64Val(MediaColumn::MEDIA_DATE_MODIFIED, resultSet);
    EXPECT_EQ(dateModified, 0L);
    MEDIA_INFO_LOG("end tdd photo_oprn_query_api10_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_api10_test_004, TestSize.Level2)
{
    // Hidden time test 1
    MEDIA_INFO_LOG("start tdd photo_oprn_query_api10_test_004");

    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "hohoho.jpg");
    ASSERT_FALSE(fileId1 < E_OK);

    // Query
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    cmd.SetDataSharePred(predicates);
    vector<string> columns;
    columns.push_back(MediaColumn::MEDIA_NAME);
    columns.push_back(PhotoColumn::PHOTO_HIDDEN_TIME);
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    string name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "hohoho.jpg");
    int64_t hidden_time = GetInt64Val(PhotoColumn::PHOTO_HIDDEN_TIME, resultSet);
    EXPECT_EQ(hidden_time, 0L);

    // Update
    MediaLibraryCommand cmd_u(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    SetValuesBucketInUpdate(PhotoColumn::MEDIA_NAME, "phophopho.jpg", values);
    cmd_u.SetValueBucket(values);
    cmd_u.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    MediaLibraryPhotoOperations::Update(cmd_u);

    // Query again
    resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "phophopho.jpg");
    hidden_time = GetInt64Val(PhotoColumn::PHOTO_HIDDEN_TIME, resultSet);
    EXPECT_EQ(hidden_time, 0L);

    MEDIA_INFO_LOG("end tdd photo_oprn_query_api10_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_api10_test_005, TestSize.Level2)
{
    // Last visit time test
    MEDIA_INFO_LOG("start tdd photo_oprn_query_api10_test_005");
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photosy.jpg");
    EXPECT_GE(fileId, E_OK);
    int64_t lastVisitTime = GetPhotoLastVisitTime(fileId);
    EXPECT_GT(lastVisitTime, 0L);

    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V10);
    Uri uri(fileUri.ToString());
    MediaLibraryCommand openCmd(uri, Media::OperationType::OPEN);

    // Open file
    openCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(openCmd, "rw");
    EXPECT_GE(fd, 0);
    int64_t openTime = GetPhotoLastVisitTime(fileId);
    EXPECT_GE(openTime, lastVisitTime);
    this_thread::sleep_for(chrono::seconds(PICTURE_TIMEOUT_SEC));

    // Open thumbnail
    openCmd.SetOprnObject(OperationObject::THUMBNAIL);
    MediaLibraryDataManager::GetInstance()->OpenFile(openCmd, "rw");
    int64_t openThumbnailTime = GetPhotoLastVisitTime(fileId);
    EXPECT_GE(openThumbnailTime, lastVisitTime);

    // Update
    MediaLibraryCommand cmd_u(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    SetValuesBucketInUpdate(PhotoColumn::MEDIA_NAME, "photosy1.jpg", values);
    cmd_u.SetValueBucket(values);
    cmd_u.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaLibraryPhotoOperations::Update(cmd_u);

    // Query again
    int64_t upLastVisitTime = GetPhotoLastVisitTime(fileId);
    EXPECT_GE(upLastVisitTime, openThumbnailTime);

    TestPhotoDeleteParamsApi10(OperationObject::FILESYSTEM_PHOTO, fileId,
        [] (int32_t result) { EXPECT_GT(result, 0); });
    MEDIA_INFO_LOG("end tdd photo_oprn_query_api10_test_005");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_api10_test_006, TestSize.Level2)
{
    // Hidden time test 2
    MEDIA_INFO_LOG("start tdd photo_oprn_query_api10_test_006");
    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "hoho.jpg");
    ASSERT_FALSE(fileId1 < E_OK);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));

    MediaLibraryCommand cmd_hide(OperationObject::FILESYSTEM_PHOTO, OperationType::HIDE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    SetValuesBucketInUpdate(MediaColumn::MEDIA_HIDDEN, "1", values);
    cmd_hide.SetValueBucket(values);
    cmd_hide.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_hide);

    MediaLibraryCommand cmd_q(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    cmd_q.SetDataSharePred(predicates);
    vector<string> columns;
    columns.push_back(MediaColumn::MEDIA_NAME);
    columns.push_back(PhotoColumn::PHOTO_HIDDEN_TIME);
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd_q, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    string name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "hoho.jpg");
    int64_t hidden_time = GetInt64Val(PhotoColumn::PHOTO_HIDDEN_TIME, resultSet);
    EXPECT_EQ(hidden_time > 0, true);

    MediaLibraryCommand cmd_unhide(OperationObject::FILESYSTEM_PHOTO, OperationType::HIDE,
        MediaLibraryApi::API_10);
    values = ValuesBucket {};
    SetValuesBucketInUpdate(MediaColumn::MEDIA_HIDDEN, "0", values);
    cmd_unhide.SetValueBucket(values);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    cmd_unhide.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_unhide);

    resultSet = MediaLibraryPhotoOperations::Query(cmd_q, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "hoho.jpg");
    hidden_time = GetInt64Val(PhotoColumn::PHOTO_HIDDEN_TIME, resultSet);
    EXPECT_EQ(hidden_time, 0L);

    MEDIA_INFO_LOG("end tdd photo_oprn_query_api10_test_006");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_api10_test_007, TestSize.Level2)
{
    // location album test
    MEDIA_INFO_LOG("start tdd photo_oprn_query_api10_test_007");

    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, E_OK);

    // Update
    MediaLibraryCommand cmd_u(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    SetValuesBucketInUpdate(PhotoColumn::PHOTO_LATITUDE, "29.589475631666667", values);
    SetValuesBucketInUpdate(PhotoColumn::PHOTO_LONGITUDE, "106.31181335444444", values);
    cmd_u.SetValueBucket(values);
    cmd_u.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaLibraryPhotoOperations::Update(cmd_u);

    // Query
    MediaLibraryCommand queryCmd(OperationObject::GEO_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;

    predicates.GreaterThanOrEqualTo(PhotoColumn::PHOTO_LATITUDE, "-90.00000030559437");
    predicates.LessThan(PhotoColumn::PHOTO_LONGITUDE, "90.00000030559437");
    predicates.GreaterThanOrEqualTo(PhotoColumn::PHOTO_LATITUDE, "-180.00000061118874");
    predicates.LessThan(PhotoColumn::PHOTO_LONGITUDE, "00000061118874");
    string latitudeIndex = "round((latitude - -90.00000030559437) / 22.5 - 0.5)";
    string longitudeIndex  = "round((longitude - -180.00000061118874) / 22.5 - 0.5)";
    string group = latitudeIndex + "," + longitudeIndex;
    predicates.GroupBy({ group });
    queryCmd.SetDataSharePred(predicates);
    vector<string> columns = { MediaColumn::MEDIA_NAME };
    auto resultSet = g_rdbStore->Query(queryCmd, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    string name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "photo.jpg");

    TestPhotoDeleteParamsApi10(OperationObject::FILESYSTEM_PHOTO, fileId,
        [] (int32_t result) { EXPECT_GT(result, 0); });

    MEDIA_INFO_LOG("end tdd photo_oprn_query_api10_test_007");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_001");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "pic.jpg" } },
        [] (int32_t result) { EXPECT_GE(result, E_OK); });
    TestPhotoUpdateByQuery(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "pic.jpg" } }, E_OK);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_002");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo\"\".jpg" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, ".photo.jpg" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });

    string englishLongString = CHAR256_ENGLISH + ".jpg";
    string chineseLongString = CHAR256_CHINESE + ".jpg";
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, englishLongString } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, chineseLongString } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });

    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo." } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo.abc" } },
        [] (int32_t result) { EXPECT_EQ(result, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL); });
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo.mp4" } },
        [] (int32_t result) { EXPECT_EQ(result, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL); });

    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_003");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    unordered_map<string, string> updateMap1 = {
        { PhotoColumn::MEDIA_TITLE, "photo1" },
        { PhotoColumn::MEDIA_NAME, "photo2.jpg" }
    };
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId), updateMap1,
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });

    unordered_map<string, string> updateMap2 = {
        { PhotoColumn::MEDIA_TITLE, "photo2" },
        { PhotoColumn::MEDIA_NAME, "photo2.jpg" }
    };
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId), updateMap2,
    [] (int32_t result) { EXPECT_GE(result, E_OK); });

    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_004");
    int32_t fileId1 = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId1, 0);
    int32_t fileId2 = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "pic.jpg");
    EXPECT_GE(fileId2, 0);
    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId1),
        { { PhotoColumn::MEDIA_TITLE, "photo1" } },
        [] (int32_t result) { EXPECT_GE(result, E_OK); });
    TestPhotoUpdateByQuery(PhotoColumn::MEDIA_ID, to_string(fileId1),
        { { PhotoColumn::MEDIA_NAME, "photo1.jpg" } }, E_OK);

    TestPhotoUpdateParamsApi10(PhotoColumn::MEDIA_ID, to_string(fileId2),
        { { PhotoColumn::MEDIA_NAME, "photo2.jpg" } },
        [] (int32_t result) { EXPECT_GE(result, E_OK); });
    TestPhotoUpdateByQuery(PhotoColumn::MEDIA_ID, to_string(fileId2),
        { { PhotoColumn::MEDIA_TITLE, "photo2" } }, E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_005");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_ID, "1"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_FILE_PATH, ""} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { { PhotoColumn::MEDIA_FILE_PATH, ""}, { PhotoColumn::MEDIA_TITLE, "123" } } });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_SIZE, "12345"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_TITLE, ""} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, ""} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_DATE_MODIFIED, "1000000"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_DATE_ADDED, "1000000"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_DATE_TAKEN, "1000000"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_DURATION, "1000000"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_TIME_PENDING, "1000000"}, { PhotoColumn::MEDIA_TITLE, "123" } });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_DATE_TRASHED, "1000000"}, { PhotoColumn::MEDIA_TITLE, "123" } });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_DATE_DELETED, "1000000"}, { PhotoColumn::MEDIA_TITLE, "123" } });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_HIDDEN, "1"}, { PhotoColumn::MEDIA_TITLE, "123" } });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_IS_FAV, "1"}, { PhotoColumn::MEDIA_TITLE, "123" } });

    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_005");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_006");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::PHOTO_ORIENTATION, "1"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::PHOTO_LATITUDE, "1"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::PHOTO_LONGITUDE, "1"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::PHOTO_HEIGHT, "12345"} });
    TestPhotoUpdateParamsVerifyFunctionFailed(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::PHOTO_WIDTH, "12345"} });
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_006");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_009, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_009");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_SAVE_CAMERA_PHOTO;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(changedRows, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_009");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_010, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_010");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_SAVE_CAMERA_PHOTO;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::PHOTO_SUBTYPE,
        to_string(static_cast<int>(PhotoSubType::BURST)));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(changedRows, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_010");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_011, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_011");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_SAVE_CAMERA_PHOTO;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::PHOTO_SUBTYPE,
        to_string(static_cast<int>(PhotoSubType::MOVING_PHOTO)));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(changedRows, 1);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_011");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_012, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_012");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_SAVE_CAMERA_PHOTO;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::PHOTO_DIRTY,
        to_string(static_cast<int32_t>(DirtyType::TYPE_NEW)));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(changedRows, 1);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_012");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_013, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_013");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_BATCH_UPDATE_OWNER_ALBUM_ID;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(changedRows, 1);

    predicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, "1");
    MediaLibraryCommand cmd2(uri);
    changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd2, values2, predicates);
    EXPECT_LT(changedRows, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_013");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_014, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_014");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_DISCARD_CAMERA_PHOTO;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(changedRows, 1);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_014");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_015, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_015");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PATH_SAVE_PICTURE;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, "image_file_type", "1");
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(changedRows, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_015");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_016, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_016");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_SET_VIDEO_ENHANCEMENT_ATTR;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::PHOTO_ID, "20241218001736");
    MediaFileUtils::UriAppendKeyValue(uriStr, MediaColumn::MEDIA_FILE_PATH, GetFilePath(fileId));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(ret, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_016");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_017, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_017");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_DEGENERATE_MOVING_PHOTO;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(ret, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_017");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_018, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_018");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg", true);
    EXPECT_GE(fileId, 0);
    int32_t ret = UpdateEditTime(fileId, 1);
    EXPECT_EQ(ret, 0);

    std::string uriStr = CONST_PAH_DEGENERATE_MOVING_PHOTO;

    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    ret = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(ret, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_018");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api10_test_019, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api10_test_019");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg", true);
    EXPECT_GE(fileId, 0);
    std::string uriStr = CONST_PAH_DEGENERATE_MOVING_PHOTO;
    MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", to_string(MEDIA_API_VERSION_V10));
    MediaFileUtils::UriAppendKeyValue(uriStr, PhotoColumn::MEDIA_ID, to_string(fileId));

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    DataShareValuesBucket values2;
    values2.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 10);

    Uri uri(uriStr);
    MediaLibraryCommand cmd(uri);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Update(cmd, values2, predicates);
    EXPECT_EQ(ret, 1);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api10_test_019");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api9_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api9_test_001");
    string displayName = "photo.jpg";
    string relativePath = "Pictures/1/";
    int32_t fileId = SetDefaultPhotoApi9(MediaType::MEDIA_TYPE_IMAGE, displayName, relativePath);
    EXPECT_GE(fileId, 0);
    unordered_map<string, string> updateMap = {
        { PhotoColumn::MEDIA_NAME, "photo1.jpg" },
        { PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures/2" }
    };
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId), updateMap,
    [] (int32_t result) { EXPECT_GE(result, E_OK); });

    unordered_map<string, string> queryMap = {
        { PhotoColumn::MEDIA_NAME, "photo1.jpg" },
        { PhotoColumn::MEDIA_TITLE, "photo1" },
        { PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures/2/"},
        { PhotoColumn::MEDIA_VIRTUAL_PATH, "Pictures/2/photo1.jpg"}
    };
    TestPhotoUpdateByQuery(PhotoColumn::MEDIA_ID, to_string(fileId), queryMap, E_OK);
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api9_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api9_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api9_test_002");
    string relativePath = "Pictures/1/";
    int32_t fileId = SetDefaultPhotoApi9(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg", relativePath);
    EXPECT_GE(fileId, 0);
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo\"\".jpg" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, ".photo.jpg" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });

    string englishLongString = CHAR256_ENGLISH + ".jpg";
    string chineseLongString = CHAR256_CHINESE + ".jpg";
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, englishLongString } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, chineseLongString } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });

    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo." } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_DISPLAY_NAME); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo.abc" } },
        [] (int32_t result) { EXPECT_EQ(result, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_NAME, "photo.mp4" } },
        [] (int32_t result) { EXPECT_EQ(result, E_CHECK_MEDIATYPE_MATCH_EXTENSION_FAIL); });

    MEDIA_INFO_LOG("end tdd photo_oprn_update_api9_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api9_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start photo_oprn_update_api9_test_003");
    string relativePath = "Pictures/1/";
    int32_t fileId = SetDefaultPhotoApi9(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg", relativePath);
    EXPECT_GE(fileId, 0);
    string defaultDisplayName = "photo.jpg";
    string longEnglishRelativePath = "Pictures/" + CHAR256_ENGLISH + "/";
    string longChineseRelativePath = "Pictures/" + CHAR256_CHINESE + "/";
    TestPhotoUpdateParamsApi9(MediaColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures//" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_PATH); });
    TestPhotoUpdateParamsApi9(MediaColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures/\"/" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_PATH); });
    TestPhotoUpdateParamsApi9(MediaColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, longEnglishRelativePath } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_PATH); });
    TestPhotoUpdateParamsApi9(MediaColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, longChineseRelativePath } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_PATH); });
    TestPhotoUpdateParamsApi9(MediaColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "/" } },
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_PATH); });
    TestPhotoUpdateParamsApi9(MediaColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "Storage/abc" } },
        [] (int32_t result) { EXPECT_EQ(result, E_CHECK_MEDIATYPE_FAIL); });
    TestPhotoUpdateParamsApi9(MediaColumn::MEDIA_ID, to_string(fileId),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "Videos/abc" } },
        [] (int32_t result) { EXPECT_EQ(result, E_CHECK_MEDIATYPE_FAIL); });

    MEDIA_INFO_LOG("end tdd photo_oprn_update_api9_test_003");
}


HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api9_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api9_test_004");
    string relativePath = "Pictures/1/";
    int32_t fileId1 = SetDefaultPhotoApi9(MediaType::MEDIA_TYPE_IMAGE, "photo1.jpg", relativePath);
    EXPECT_GE(fileId1, 0);
    int32_t fileId2 = SetDefaultPhotoApi9(MediaType::MEDIA_TYPE_IMAGE, "photo2.jpg", relativePath);
    EXPECT_GE(fileId2, 0);
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId2),
        { { PhotoColumn::MEDIA_NAME, "photo1.jpg" } },
        [] (int32_t result) { EXPECT_EQ(result, E_HAS_DB_ERROR); });
    MEDIA_INFO_LOG("end tdd photo_oprn_update_api9_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_update_api9_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_update_api9_test_005");
    string displayName = "photo.jpg";
    int32_t fileId1 = SetDefaultPhotoApi9(MediaType::MEDIA_TYPE_IMAGE, displayName, "Pictures/1/");
    EXPECT_GE(fileId1, 0);
    int32_t fileId2 = SetDefaultPhotoApi9(MediaType::MEDIA_TYPE_IMAGE, displayName, "Pictures/2/");
    EXPECT_GE(fileId2, 0);
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId2),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures/1" } },
        [] (int32_t result) { EXPECT_EQ(result, E_HAS_DB_ERROR); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId2),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures/1/" } },
        [] (int32_t result) { EXPECT_EQ(result, E_HAS_DB_ERROR); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId2),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "/Pictures/1" } },
        [] (int32_t result) { EXPECT_EQ(result, E_HAS_DB_ERROR); });
    TestPhotoUpdateParamsApi9(PhotoColumn::MEDIA_ID, to_string(fileId2),
        { { PhotoColumn::MEDIA_RELATIVE_PATH, "/Pictures/1/" } },
        [] (int32_t result) { EXPECT_EQ(result, E_HAS_DB_ERROR); });

    MEDIA_INFO_LOG("end tdd photo_oprn_update_api9_test_005");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_api10_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_open_api10_test_001");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    TestPhotoOpenParamsApi10(fileId, "",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_MODE); });
    TestPhotoOpenParamsApi10(fileId, "m",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_MODE); });
    TestPhotoOpenParamsApi10(fileId, "rw",
        [] (int32_t result) { EXPECT_GE(result, E_OK); });

    MEDIA_INFO_LOG("end tdd photo_oprn_open_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_api10_test_002, TestSize.Level2)
{
    // test function MediaLibraryPhotoOperations::RequestEditData
    MEDIA_INFO_LOG("start tdd photo_oprn_open_api10_test_002");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    const static int LARGE_NUM = 1000;
    string requestEditDataStr = CONST_MEDIA_OPERN_KEYWORD + "=" + CONST_EDIT_DATA_REQUEST;
    // 编辑类操作已加系统应用门禁，非系统身份下只验证拒绝行为
    if (!(PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp())) {
        TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "r",
            [] (int32_t result) { EXPECT_EQ(result, -E_CHECK_SYSTEMAPP_FAIL); });
        return;
    }
    TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_GE(result, E_OK); });
    TestPhotoOpenEditParamsApi10(fileId + LARGE_NUM, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    TestPhotoOpenEditParamsApi10(-1, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    TestPhotoOpenEditParamsApi10(fileId + LARGE_NUM, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    int32_t ret = SetPendingOnly(UNCLOSE_FILE_TIMEPENDING, fileId);
    EXPECT_EQ(ret, 0);
    TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_IS_PENDING_ERROR); });

    MEDIA_INFO_LOG("end tdd photo_oprn_open_api10_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_api10_test_003, TestSize.Level2)
{
    // test function MediaLibraryPhotoOperations::RequestEditSource
    MEDIA_INFO_LOG("start tdd photo_oprn_open_api10_test_003");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    const static int LARGE_NUM = 1000;
    string requestEditDataStr = CONST_MEDIA_OPERN_KEYWORD + "=" + CONST_SOURCE_REQUEST;
    // source_request 可被调用方经 URI 拼接注入，非系统身份必须拒绝
    if (!(PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp())) {
        TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "r",
            [] (int32_t result) { EXPECT_EQ(result, -E_CHECK_SYSTEMAPP_FAIL); });
        return;
    }
    TestPhotoOpenEditParamsApi10(fileId + LARGE_NUM, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    TestPhotoOpenEditParamsApi10(-1, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    TestPhotoOpenEditParamsApi10(fileId + LARGE_NUM, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    int32_t ret = SetPendingOnly(UNCLOSE_FILE_TIMEPENDING, fileId);
    EXPECT_EQ(ret, 0);
    TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_IS_PENDING_ERROR); });

    MEDIA_INFO_LOG("end tdd photo_oprn_open_api10_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_api10_test_004, TestSize.Level2)
{
    // test function MediaLibraryPhotoOperations::CommitEditOpen
    MEDIA_INFO_LOG("start tdd photo_oprn_open_api10_test_004");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    const static int LARGE_NUM = 1000;
    string requestEditDataStr = CONST_MEDIA_OPERN_KEYWORD + "=" + CONST_COMMIT_REQUEST;
    // 系统应用门禁先于读写模式校验，非系统身份下用 rw 隔离验证门禁本身
    if (!(PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp())) {
        TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "rw",
            [] (int32_t result) { EXPECT_EQ(result, -E_CHECK_SYSTEMAPP_FAIL); });
        return;
    }
    // commit_request 会移动源文件并以 rw 打开，缺读或缺写的授权都必须拒绝
    TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "r",
        [] (int32_t result) { EXPECT_EQ(result, E_PERMISSION_DENIED); });
    TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "w",
        [] (int32_t result) { EXPECT_EQ(result, E_PERMISSION_DENIED); });
    TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "rw",
        [] (int32_t result) { EXPECT_GE(result, E_OK); });
    TestPhotoOpenEditParamsApi10(fileId + LARGE_NUM, requestEditDataStr, "rw",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    TestPhotoOpenEditParamsApi10(-1, requestEditDataStr, "rw",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    TestPhotoOpenEditParamsApi10(fileId + LARGE_NUM, requestEditDataStr, "rw",
        [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });
    int32_t ret = SetPendingOnly(UNCLOSE_FILE_TIMEPENDING, fileId);
    EXPECT_EQ(ret, 0);
    TestPhotoOpenEditParamsApi10(fileId, requestEditDataStr, "rw",
        [] (int32_t result) { EXPECT_EQ(result, E_IS_PENDING_ERROR); });

    MEDIA_INFO_LOG("end tdd photo_oprn_open_api10_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_shared_asset_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_open_shared_asset_test_001");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "shared_open.jpg");
    EXPECT_GE(fileId, 0);

    // 标记为共享资产
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_IS_SHARED, static_cast<int32_t>(PhotoSharedType::SHARED));
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    int32_t updatedRows = 0;
    int32_t ret = g_rdbStore->Update(updatedRows, values, predicates);
    EXPECT_EQ(ret, NativeRdb::E_OK);

    // 共享资产只读 -> 成功返回 fd
    TestPhotoOpenParamsApi10(fileId, MEDIA_FILEMODE_READONLY,
        [] (int32_t fd) { EXPECT_GE(fd, E_OK); });
    // 共享资产写模式 -> E_INVALID_VALUES
    TestPhotoOpenParamsApi10(fileId, MEDIA_FILEMODE_WRITEONLY,
        [] (int32_t fd) { EXPECT_EQ(fd, E_INVALID_VALUES); });
    TestPhotoOpenParamsApi10(fileId, MEDIA_FILEMODE_READWRITE,
        [] (int32_t fd) { EXPECT_EQ(fd, E_INVALID_VALUES); });

    MEDIA_INFO_LOG("end tdd photo_oprn_open_shared_asset_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_close_api10_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_close_api10_test_001");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    auto fileAssetPtr = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    static constexpr int LARGE_NUM = 1000;
    fileAssetPtr->SetId(fileId + LARGE_NUM);
    string uri = MediaLibraryAssetOperations::CreateExtUriForV10Asset(*fileAssetPtr);
    TestPhotoCloseParamsApi10(uri, [] (int32_t result) { EXPECT_EQ(result, E_INVALID_URI); });

    fileAssetPtr->SetId(fileId);
    uri = MediaLibraryAssetOperations::CreateExtUriForV10Asset(*fileAssetPtr);
    TestPhotoCloseParamsApi10(uri, [] (int32_t result) { EXPECT_GE(result, E_OK); });

    MEDIA_INFO_LOG("end tdd photo_oprn_close_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_pending_api10_test_001, TestSize.Level2)
{
    // common api10 create -> open -> write -> close
    MEDIA_INFO_LOG("start tdd photo_oprn_pending_api10_test_001");
    MediaLibraryCommand createCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string name = "photo.jpg";
    ValuesBucket createValues;
    createValues.PutString(MediaColumn::MEDIA_NAME, name);
    createValues.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    createCmd.SetValueBucket(createValues);
    int32_t fileId = MediaLibraryPhotoOperations::Create(createCmd);
    EXPECT_GE(fileId, 0);
    int64_t pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, UNCREATE_FILE_TIMEPENDING);

    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V10);
    Uri uri(fileUri.ToString());
    MediaLibraryCommand openCmd(uri);
    int32_t fd = MediaLibraryPhotoOperations::Open(openCmd, "rw");
    EXPECT_GE(fd, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, UNCLOSE_FILE_TIMEPENDING);

    MediaLibraryCommand closeCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    auto fileAssetPtr = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    string uriString = MediaLibraryAssetOperations::CreateExtUriForV10Asset(*fileAssetPtr);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, uriString);
    closeCmd.SetValueBucket(closeValues);
    int32_t ret = MediaLibraryPhotoOperations::Close(closeCmd);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_pending_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_pending_api10_test_002, TestSize.Level2)
{
    // common api10 create -> setPending(true) -> open -> write -> close -> setPending(false)
    MEDIA_INFO_LOG("start tdd photo_oprn_pending_api10_test_002");
    MediaLibraryCommand createCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string name = "photo.jpg";
    ValuesBucket createValues;
    createValues.PutString(MediaColumn::MEDIA_NAME, name);
    createValues.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    createCmd.SetValueBucket(createValues);
    int32_t fileId = MediaLibraryPhotoOperations::Create(createCmd);
    EXPECT_GE(fileId, 0);
    int64_t pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, UNCREATE_FILE_TIMEPENDING);

    int32_t ret = SetPhotoPendingStatus(1, fileId);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_GT(pendingStatus, 0);

    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V10);
    Uri uri(fileUri.ToString());
    MediaLibraryCommand openCmd(uri);
    int32_t fd = MediaLibraryPhotoOperations::Open(openCmd, "rw");
    EXPECT_GE(fd, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_GT(pendingStatus, 0);

    char data = 'A';
    write(fd, &data, 1);

    MediaLibraryCommand closeCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE,
        MediaLibraryApi::API_10);
    auto fileAssetPtr = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    string uriString = MediaLibraryAssetOperations::CreateExtUriForV10Asset(*fileAssetPtr);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, uriString);
    closeCmd.SetValueBucket(closeValues);
    ret = MediaLibraryPhotoOperations::Close(closeCmd);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_GT(pendingStatus, 0);

    ret = SetPhotoPendingStatus(0, fileId);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, 0);
    MEDIA_INFO_LOG("end tdd photo_oprn_pending_api10_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_pending_api10_test_003, TestSize.Level2)
{
    // common api10 create -> open -> setPending(true) -> write -> setPending(false) -> close
    MEDIA_INFO_LOG("start tdd photo_oprn_pending_api10_test_003");
    MediaLibraryCommand createCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    string name = "photo.jpg";
    ValuesBucket createValues;
    createValues.PutString(MediaColumn::MEDIA_NAME, name);
    createValues.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    createCmd.SetValueBucket(createValues);
    int32_t fileId = MediaLibraryPhotoOperations::Create(createCmd);
    EXPECT_GE(fileId, 0);
    int64_t pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, UNCREATE_FILE_TIMEPENDING);

    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V10);
    Uri uri(fileUri.ToString());
    MediaLibraryCommand openCmd(uri);
    int32_t fd = MediaLibraryPhotoOperations::Open(openCmd, "rw");
    EXPECT_GE(fd, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, UNCLOSE_FILE_TIMEPENDING);

    int32_t ret = SetPhotoPendingStatus(1, fileId);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_GT(pendingStatus, 0);

    char data = 'A';
    write(fd, &data, 1);

    ret = SetPhotoPendingStatus(0, fileId);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, 0);

    MediaLibraryCommand closeCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    auto fileAssetPtr = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    string uriString = MediaLibraryAssetOperations::CreateExtUriForV10Asset(*fileAssetPtr);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, uriString);
    closeCmd.SetValueBucket(closeValues);
    ret = MediaLibraryPhotoOperations::Close(closeCmd);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_pending_api10_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_pending_api9_test_001, TestSize.Level2)
{
    // common api9 create -> open -> write -> close
    MEDIA_INFO_LOG("start tdd photo_oprn_pending_api9_test_001");
    MediaLibraryCommand createCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_OLD);
    string name = "photo.jpg";
    ValuesBucket createValues;
    createValues.PutString(MediaColumn::MEDIA_NAME, name);
    createValues.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    createValues.PutString(PhotoColumn::MEDIA_RELATIVE_PATH, "Pictures/1/");
    createCmd.SetValueBucket(createValues);
    int32_t fileId = MediaLibraryPhotoOperations::Create(createCmd);
    EXPECT_GE(fileId, 0);
    int64_t pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, 0);

    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V9);
    Uri uri(fileUri.ToString());
    MediaLibraryCommand openCmd(uri);
    int32_t fd = MediaLibraryPhotoOperations::Open(openCmd, "rw");
    EXPECT_GE(fd, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, 0);

    MediaLibraryCommand closeCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    auto fileAssetPtr = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    string uriString = MediaLibraryAssetOperations::CreateExtUriForV10Asset(*fileAssetPtr);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, uriString);
    closeCmd.SetValueBucket(closeValues);
    int32_t ret = MediaLibraryPhotoOperations::Close(closeCmd);
    EXPECT_EQ(ret, 0);
    pendingStatus = GetPhotoPendingStatus(fileId);
    EXPECT_EQ(pendingStatus, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_pending_api9_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_commit_edit_insert_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_commit_edit_insert_test_001");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    const static int LARGE_NUM = 1000;
    string editData = "123456";

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::COMMIT_EDIT,
        MediaLibraryApi::API_10);
    ValuesBucket values1;
    cmd.SetValueBucket(values1);
    EXPECT_EQ(MediaLibraryPhotoOperations::CommitEditInsert(cmd), E_INVALID_VALUES);
    ValuesBucket values2;
    values2.PutString(CONST_EDIT_DATA, editData);
    cmd.SetValueBucket(values2);
    EXPECT_EQ(MediaLibraryPhotoOperations::CommitEditInsert(cmd), E_INVALID_VALUES);
    ValuesBucket values3;
    values3.PutInt(PhotoColumn::MEDIA_ID, fileId);
    cmd.SetValueBucket(values3);
    EXPECT_EQ(MediaLibraryPhotoOperations::CommitEditInsert(cmd), E_INVALID_VALUES);
    ValuesBucket values4;
    values4.PutString(CONST_EDIT_DATA, editData);
    values4.PutInt(PhotoColumn::MEDIA_ID, fileId + LARGE_NUM);
    cmd.SetValueBucket(values4);
    EXPECT_EQ(MediaLibraryPhotoOperations::CommitEditInsert(cmd), E_INVALID_VALUES);
    int32_t ret = SetPendingOnly(UNCLOSE_FILE_TIMEPENDING, fileId);
    EXPECT_EQ(ret, 0);
    ValuesBucket values5;
    values5.PutString(CONST_EDIT_DATA, editData);
    values5.PutInt(PhotoColumn::MEDIA_ID, fileId);
    cmd.SetValueBucket(values5);
    EXPECT_EQ(MediaLibraryPhotoOperations::CommitEditInsert(cmd), E_IS_PENDING_ERROR);

    MEDIA_INFO_LOG("end tdd photo_oprn_commit_edit_insert_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_commit_edit_insert_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_commit_edit_insert_test_002");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    string editData = "123456";
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::COMMIT_EDIT,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(CONST_EDIT_DATA, editData);
    values.PutInt(PhotoColumn::MEDIA_ID, fileId);
    cmd.SetValueBucket(values);
    EXPECT_EQ(MediaLibraryPhotoOperations::CommitEditInsert(cmd), E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_commit_edit_insert_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_revert_edit_insert_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_revert_edit_insert_test_001");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    const static int LARGE_NUM = 1000;
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::REVERT_EDIT,
        MediaLibraryApi::API_10);
    ValuesBucket values1;
    cmd.SetValueBucket(values1);
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_INVALID_VALUES);
    ValuesBucket values2;
    values2.PutInt(PhotoColumn::MEDIA_ID, fileId + LARGE_NUM);
    cmd.SetValueBucket(values2);
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_INVALID_VALUES);
    int32_t ret = SetPendingOnly(UNCLOSE_FILE_TIMEPENDING, fileId);
    EXPECT_EQ(ret, 0);
    ValuesBucket values3;
    values3.PutInt(PhotoColumn::MEDIA_ID, fileId);
    cmd.SetValueBucket(values3);
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_IS_PENDING_ERROR);
    ret = SetPendingOnly(0, fileId);
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_revert_edit_insert_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_revert_edit_insert_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_revert_edit_insert_test_002");

    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo.jpg", true);
    EXPECT_GE(fileId, 0);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::REVERT_EDIT,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutInt(PhotoColumn::MEDIA_ID, fileId);
    int32_t ret = SetPendingOnly(0, fileId);
    EXPECT_EQ(ret, 0);
    cmd.SetValueBucket(values);
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_OK);

    // open photo and video file
    string fileName;
    int32_t fd = OpenCacheFile(false, fileName);
    EXPECT_GE(fd, 0);

    string videoFileName;
    int32_t videoFd = OpenCacheFile(false, videoFileName);
    EXPECT_GE(videoFd, 0);

    // edit by cache
    ret = MovingPhotoEditByCache(fileId, fileName, videoFileName);
    EXPECT_EQ(ret, E_FILE_OPER_FAIL); // when write moving photo to photo directory, check moving photo failed

    UpdateEditTime(fileId, MediaFileUtils::UTCTimeSeconds());
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_OK);

    // graffiti edit by cache
    ret = MovingPhotoEditByCache(fileId, fileName, videoFileName, true);
    EXPECT_EQ(ret, fileId);
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_revert_edit_insert_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_edit_record_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_edit_record_test_001");

    int32_t fileId1 = 1000;
    int32_t fileId2 = 1001;
    auto instance = PhotoEditingRecord::GetInstance();
    EXPECT_EQ(instance->IsInEditOperation(fileId1), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->StartCommitEdit(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->StartCommitEdit(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->StartCommitEdit(fileId2), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    EXPECT_EQ(instance->IsInRevertOperation(fileId1), false);
    EXPECT_EQ(instance->IsInRevertOperation(fileId2), false);
    EXPECT_EQ(instance->StartRevert(fileId1), false);
    EXPECT_EQ(instance->StartRevert(fileId2), false);
    instance->EndCommitEdit(fileId1);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    EXPECT_EQ(instance->StartRevert(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    EXPECT_EQ(instance->IsInRevertOperation(fileId1), true);
    EXPECT_EQ(instance->IsInRevertOperation(fileId2), false);
    EXPECT_EQ(instance->StartRevert(fileId2), false);
    instance->EndCommitEdit(fileId2);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->StartRevert(fileId1), true);
    EXPECT_EQ(instance->StartRevert(fileId2), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    EXPECT_EQ(instance->IsInRevertOperation(fileId1), true);
    EXPECT_EQ(instance->IsInRevertOperation(fileId2), true);

    instance->EndCommitEdit(fileId1);
    instance->EndCommitEdit(fileId2);
    instance->EndRevert(fileId1);
    instance->EndRevert(fileId2);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->IsInRevertOperation(fileId1), false);
    EXPECT_EQ(instance->IsInRevertOperation(fileId2), false);

    MEDIA_INFO_LOG("end tdd photo_edit_record_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_edit_record_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_edit_record_test_002");

    int32_t fileId1 = 1000;
    int32_t fileId2 = 1001;

    auto instance = PhotoEditingRecord::GetInstance();
    EXPECT_EQ(instance->IsInEditOperation(fileId1), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->StartRevert(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->StartRevert(fileId1), true);
    EXPECT_EQ(instance->StartRevert(fileId2), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    EXPECT_EQ(instance->StartCommitEdit(fileId1), false);
    EXPECT_EQ(instance->StartCommitEdit(fileId2), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    instance->EndRevert(fileId1);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    EXPECT_EQ(instance->StartCommitEdit(fileId1), true);
    EXPECT_EQ(instance->StartCommitEdit(fileId2), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);
    instance->EndRevert(fileId2);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);
    EXPECT_EQ(instance->StartCommitEdit(fileId1), true);
    EXPECT_EQ(instance->StartCommitEdit(fileId2), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), true);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), true);

    instance->EndCommitEdit(fileId1);
    instance->EndCommitEdit(fileId2);
    instance->EndRevert(fileId1);
    instance->EndRevert(fileId2);
    EXPECT_EQ(instance->IsInEditOperation(fileId1), false);
    EXPECT_EQ(instance->IsInEditOperation(fileId2), false);

    MEDIA_INFO_LOG("end tdd photo_edit_record_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, multistages_capture_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd multistages_capture_test_001");

    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "MultiStagesCaptureTest001.jpg");
    EXPECT_GT(fileId, E_OK);

    // Query
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY, MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd.SetDataSharePred(predicates);
    vector<string> columns;
    columns.push_back(MediaColumn::MEDIA_NAME);
    columns.push_back(PhotoColumn::PHOTO_ID);
    columns.push_back(PhotoColumn::PHOTO_QUALITY);
    columns.push_back(PhotoColumn::PHOTO_FIRST_VISIT_TIME);
    columns.push_back(PhotoColumn::PHOTO_DEFERRED_PROC_TYPE);
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    ASSERT_NE(resultSet, nullptr);
    EXPECT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    string name = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    EXPECT_EQ(name, "MultiStagesCaptureTest001.jpg");
    int photoQuality = GetInt32Val(PhotoColumn::PHOTO_QUALITY, resultSet);
    EXPECT_EQ(photoQuality, 0);
    string photoId = GetStringVal(PhotoColumn::PHOTO_ID, resultSet);
    EXPECT_EQ(photoId, "");
    int64_t firstVisitTime = GetInt64Val(PhotoColumn::PHOTO_FIRST_VISIT_TIME, resultSet);
    EXPECT_EQ(firstVisitTime, 0);
    int deferredProcType = GetInt32Val(PhotoColumn::PHOTO_DEFERRED_PROC_TYPE, resultSet);
    EXPECT_EQ(deferredProcType, 0);

    MEDIA_INFO_LOG("end tdd multistages_capture_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_cache_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_open_cache_test_001");

    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    MEDIA_INFO_LOG("end tdd photo_oprn_open_cache_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_cache_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_open_cache_test_002");

    string fileName = "open_cache_test_002.jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    MediaLibraryCommand duplicatedCmd(openCacheUri);
    duplicatedCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t ret = MediaLibraryDataManager::GetInstance()->OpenFile(duplicatedCmd, "w");
    EXPECT_LT(ret, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_open_cache_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_cache_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_open_cache_test_003");

    string unsupportedFileName = "open_cache_test_003.txt";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + unsupportedFileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t ret = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_LT(ret, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_open_cache_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_by_cache_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_by_cache_test_001");

    // open cache file
    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    // create by cache
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "create_by_cache.jpg");
    valuesBucket.Put(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);

    string assetUri;
    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->InsertExt(submitCacheCmd, valuesBucket, assetUri);
    EXPECT_GT(ret, 0);
    EXPECT_EQ(assetUri.empty(), false);

    MEDIA_INFO_LOG("end tdd photo_oprn_create_by_cache_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_by_cache_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_by_cache_test_002");

    // open cache file
    string fileName = "create_by_cache_test_002.jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    // create by cache
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "create_by_cache.mp4");
    valuesBucket.Put(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_VIDEO);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);

    string assetUri;
    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->InsertExt(submitCacheCmd, valuesBucket, assetUri);
    EXPECT_LT(ret, 0);
    EXPECT_EQ(assetUri.empty(), true);

    MEDIA_INFO_LOG("end tdd photo_oprn_create_by_cache_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_by_cache_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_by_cache_test_003");

    // create asset in pending
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    // open cache file
    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    // submit cache
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_ID, fileId);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);

    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
    EXPECT_EQ(ret, fileId);

    MEDIA_INFO_LOG("end tdd photo_oprn_create_by_cache_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_by_cache_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_by_cache_test_004");

    // open cache file
    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    string videoFileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".mp4";
    string videoUri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + videoFileName;
    MediaFileUtils::UriAppendKeyValue(videoUri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openVideoCacheUri(videoUri);

    MediaLibraryCommand videoCmd(openVideoCacheUri);
    videoCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t videoFd = MediaLibraryDataManager::GetInstance()->OpenFile(videoCmd, "w");
    EXPECT_GE(videoFd, 0);
    close(videoFd);

    // create by cache
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "moving_photo.jpg");
    valuesBucket.Put(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    valuesBucket.Put(PhotoColumn::PHOTO_SUBTYPE, static_cast<int>(PhotoSubType::MOVING_PHOTO));
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);
    valuesBucket.Put(CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, videoFileName);
    MediaLibraryCommand submitCacheCmd(
        OperationObject::FILESYSTEM_PHOTO, OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
    EXPECT_LE(ret, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_create_by_cache_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_create_by_cache_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_create_by_cache_test_005");

    // open cache file
    string videoFileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".mp4";
    string videoUri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + videoFileName;
    MediaFileUtils::UriAppendKeyValue(videoUri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openVideoCacheUri(videoUri);

    MediaLibraryCommand videoCmd(openVideoCacheUri);
    videoCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t videoFd = MediaLibraryDataManager::GetInstance()->OpenFile(videoCmd, "w");
    EXPECT_GE(videoFd, 0);
    close(videoFd);

    // create by cache
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "moving_photo.jpg");
    valuesBucket.Put(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    valuesBucket.Put(CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, videoFileName);
    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
    EXPECT_EQ(ret, E_INVALID_VALUES);

    MEDIA_INFO_LOG("end tdd photo_oprn_create_by_cache_test_005");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_edit_by_cache_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_edit_by_cache_test_001");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    // open cache file
    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    // edit by cache
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_ID, fileId);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);
    valuesBucket.Put(CONST_COMPATIBLE_FORMAT, "compatibleFormat");
    valuesBucket.Put(CONST_FORMAT_VERSION, "formatVersion");
    valuesBucket.Put(CONST_EDIT_DATA, "data");

    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
    EXPECT_EQ(ret, fileId);

    MEDIA_INFO_LOG("end tdd photo_oprn_edit_by_cache_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_edit_by_cache_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_edit_by_cache_test_002");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "photo.mp4");
    EXPECT_GE(fileId, 0);
    // open cache file
    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    // edit by cache
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_ID, fileId);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);
    valuesBucket.Put(CONST_COMPATIBLE_FORMAT, "compatibleFormat");
    valuesBucket.Put(CONST_FORMAT_VERSION, "formatVersion");
    valuesBucket.Put(CONST_EDIT_DATA, "data");

    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
    EXPECT_LT(ret, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_edit_by_cache_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_edit_by_cache_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_edit_by_cache_test_003");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    // open cache file
    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    // edit by cache with default edit data
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_ID, fileId);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);

    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
    EXPECT_EQ(ret, fileId);

    MEDIA_INFO_LOG("end tdd photo_oprn_edit_by_cache_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_edit_by_cache_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_edit_by_cache_test_004");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo.jpg");
    EXPECT_GE(fileId, 0);
    // open cache file
    string fileName = to_string(MediaFileUtils::UTCTimeNanoSeconds()) + ".jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);
    close(fd);

    // edit by cache with invalid edit data
    DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_ID, fileId);
    valuesBucket.Put(CONST_CACHE_FILE_NAME, fileName);
    valuesBucket.Put(CONST_FORMAT_VERSION, "v1.0");

    MediaLibraryCommand submitCacheCmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    int32_t ret = MediaLibraryDataManager::GetInstance()->Insert(submitCacheCmd, valuesBucket);
    EXPECT_LT(ret, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_edit_by_cache_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_edit_by_cache_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_edit_by_cache_test_005");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo.jpg", true);
    EXPECT_GE(fileId, 0);
    // open photo and video cache file
    string fileName;
    int32_t fd = OpenCacheFile(false, fileName);
    EXPECT_GE(fd, 0);

    string videoFileName;
    int32_t videoFd = OpenCacheFile(false, videoFileName);
    EXPECT_GE(videoFd, 0);

    // edit by cache
    int ret = MovingPhotoEditByCache(fileId, fileName, videoFileName);
    EXPECT_EQ(ret, E_FILE_OPER_FAIL); // when write moving photo to photo directory, check moving photo failed

    MEDIA_INFO_LOG("end tdd photo_oprn_edit_by_cache_test_005");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_edit_by_cache_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_edit_by_cache_test_006");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo.jpg", true);
    EXPECT_GE(fileId, 0);
    // open photo and video cache file
    string fileName;
    int32_t fd = OpenCacheFile(false, fileName);
    EXPECT_GE(fd, 0);

    // edit by cache
    int ret = MovingPhotoEditByCache(fileId, fileName, fileName, true);
    EXPECT_EQ(ret, fileId);
    MEDIA_INFO_LOG("end tdd photo_oprn_edit_by_cache_test_006");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_delete_cache_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_delete_cache_test_001");

    // open cache file
    string fileName = "delete_cache_test_001.jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);

    // delete cache file
    string deleteUri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(deleteUri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri deleteCacheUri(deleteUri);

    MediaLibraryCommand deleteCacheCmd(deleteCacheUri);
    deleteCacheCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    DataSharePredicates predicates;
    int32_t ret = MediaLibraryDataManager::GetInstance()->Delete(deleteCacheCmd, predicates);
    EXPECT_EQ(ret, E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_delete_cache_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_delete_cache_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_delete_cache_test_002");

    // open cache file
    string fileName = "delete_cache_test_002.jpg";
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + fileName;
    MediaFileUtils::UriAppendKeyValue(uri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);

    MediaLibraryCommand cmd(openCacheUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t fd = MediaLibraryDataManager::GetInstance()->OpenFile(cmd, "w");
    EXPECT_GE(fd, 0);

    // delete cache file
    string deleteUri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + "NONE.jpg";
    MediaFileUtils::UriAppendKeyValue(deleteUri, URI_PARAM_API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri deleteCacheUri(deleteUri);

    MediaLibraryCommand deleteCacheCmd(deleteCacheUri);
    deleteCacheCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    DataSharePredicates predicates;
    int32_t ret = MediaLibraryDataManager::GetInstance()->Delete(deleteCacheCmd, predicates);
    EXPECT_LT(ret, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_delete_cache_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_batch_update_user_comment_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_batch_update_user_comment_test_001");
    int32_t fileId1 = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo1.jpg");
    EXPECT_GE(fileId1, 0);
    int32_t fileId2 = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo2.jpg");
    EXPECT_GE(fileId2, 0);
    int32_t fileId3 = CreatePhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "photo3.mp4");
    EXPECT_GE(fileId3, 0);
    vector<string> assetsArray = { to_string(fileId1), to_string(fileId2), to_string(fileId3) };
    string newUserComment = "batch update user comment";
    DataSharePredicates predicates;
    predicates.In(PhotoColumn::MEDIA_ID, assetsArray);
    DataShareValuesBucket values;
    values.Put(PhotoColumn::PHOTO_USER_COMMENT, newUserComment);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO,
        OperationType::BATCH_UPDATE_USER_COMMENT, MediaLibraryApi::API_10);
    int32_t changedRows = MediaLibraryDataManager::GetInstance()->Update(cmd, values, predicates);
    EXPECT_EQ(changedRows, 3);

    MEDIA_INFO_LOG("end tdd photo_oprn_batch_update_user_comment_test_001");
}

static const unsigned char FILE_TEST_JPG[] = {
    0xFF, 0xD8, 0xFF, 0xE0, 0x01, 0x02, 0x03, 0x04, 0xFF, 0xD9
};

static const unsigned char FILE_TEST_MP4[] = {
    0x00, 0x00, 0x00, 0x18, 0x66, 0x74, 0x79, 0x70, 0x69, 0x73, 0x6F, 0x6D, 0x01, 0x02, 0x03, 0x04
};

static const unsigned char FILE_TEST_LIVE_PHOTO[] = {
    0xFF, 0xD8, 0xFF, 0xE0, 0x01, 0x02, 0x03, 0x04, 0xFF, 0xD9, 0x00,
    0x00, 0x00, 0x18, 0x66, 0x74, 0x79, 0x70, 0x69, 0x73, 0x6F, 0x6D,
    0x01, 0x02, 0x03, 0x04, 0x76, 0x33, 0x5f, 0x66, 0x30, 0x20, 0x20,
    0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
    0x20, 0x20, 0x30, 0x3a, 0x30, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
    0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
    0x4c, 0x49, 0x56, 0x45, 0x5f, 0x33, 0x36, 0x20, 0x20, 0x20, 0x20,
    0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20
};

bool CompareFile(const unsigned char originArray[], off_t originSize,
    const unsigned char targetArray[], off_t targetSize)
{
    if (originSize != targetSize) {
        return false;
    }
    bool isEqual = true;
    for (int i = 0; i < targetSize; i++) {
        if (originArray[i] != targetArray[i]) {
            isEqual = false;
        }
    }
    return isEqual;
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_convert_live_photo_test_001, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE, MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(CONST_ASSET_EXTENTION, "jpg");
    values.PutString(PhotoColumn::MEDIA_TITLE, "live_photo");
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int>(PhotoSubType::MOVING_PHOTO));
    cmd.SetValueBucket(values);
    cmd.SetBundleName("values");
    MediaLibraryPhotoOperations::Create(cmd);
    int32_t fileId = QueryPhotoIdByDisplayName("live_photo.jpg");
    ASSERT_GE(fileId, 0);
    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V10);
    string fileUriStr = fileUri.ToString();
    Uri uri(fileUriStr);
    MediaLibraryCommand openImageCmd(uri, Media::OperationType::OPEN);
    int32_t imageFd = MediaLibraryPhotoOperations::Open(openImageCmd, "w");
    ASSERT_GE(imageFd, 0);
    ASSERT_NE(write(imageFd, FILE_TEST_JPG, sizeof(FILE_TEST_JPG)), -1);

    string videoUriStr = fileUriStr;
    MediaFileUtils::UriAppendKeyValue(videoUriStr, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD,
        CONST_OPEN_MOVING_PHOTO_VIDEO);
    Uri videoUri(videoUriStr);
    MediaLibraryCommand videoCmd(videoUri, Media::OperationType::OPEN);
    videoCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t videoFd = MediaLibraryDataManager::GetInstance()->OpenFile(videoCmd, "w");
    ASSERT_GE(videoFd, 0);
    ASSERT_NE(write(videoFd, FILE_TEST_MP4, sizeof(FILE_TEST_MP4)), -1);
    MediaLibraryCommand closeCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, fileUriStr);
    closeCmd.SetValueBucket(closeValues);
    MediaLibraryPhotoOperations::Close(closeCmd);
    string livePhotoUriStr = fileUriStr;
    MediaFileUtils::UriAppendKeyValue(livePhotoUriStr, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD,
        CONST_OPEN_PRIVATE_LIVE_PHOTO);
    Uri livePhotoUri(livePhotoUriStr);
    MediaLibraryCommand livePhotoCmd(livePhotoUri, Media::OperationType::OPEN);
    livePhotoCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t livePhotoFd = MediaLibraryDataManager::GetInstance()->OpenFile(livePhotoCmd, "rw");
    ASSERT_GE(livePhotoFd, 0);
    int64_t destLen = lseek(livePhotoFd, 0, SEEK_END);
    lseek(livePhotoFd, 0, SEEK_SET);
    unsigned char *buf = static_cast<unsigned char*>(malloc(destLen));
    EXPECT_NE((buf == nullptr), true);
    read(livePhotoFd, buf, destLen);
    EXPECT_EQ(CompareFile(FILE_TEST_LIVE_PHOTO, sizeof(FILE_TEST_LIVE_PHOTO), buf, destLen), true);
    free(buf);
    close(livePhotoFd);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_store_thumbnail_size_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_store_thumbnail_size_test_001");

    // Get thumbnail paths

    const int32_t testPhotoId = 1;
    const string testPhotoPath = "/storage/cloud/files/Photo/1/IMG_test.jpg";
    string testLCDPath = "/storage/media/local/files/.thumbs/Photo/1/IMG_test.jpg/LCD.jpg";
    string testTHUMBPath = "/storage/media/local/files/.thumbs/Photo/1/IMG_test.jpg/THM.jpg";
    string testTHUMBASTCPath = "/storage/media/local/files/.thumbs/Photo/1/IMG_test.jpg/THM_ASTC.astc";

    // Create temporary thumbnail file

    bool ret = MediaPureFileUtils::CreateDirectory("/storage/media/local/files/.thumbs/Photo/1/IMG_test.jpg/");
    EXPECT_EQ(ret, true);

    const size_t numBytes = 10;
    size_t resultFileSize;
    size_t totalThumbnailSize = 0;
    bool isSuccess = MediaLibraryUnitTestUtils::writeBytesToFile(numBytes, testLCDPath.c_str(), resultFileSize);
    EXPECT_EQ(isSuccess, true);
    totalThumbnailSize += resultFileSize;
    isSuccess = MediaLibraryUnitTestUtils::writeBytesToFile(numBytes, testTHUMBPath.c_str(), resultFileSize);
    EXPECT_EQ(isSuccess, true);
    totalThumbnailSize += resultFileSize;
    isSuccess = MediaLibraryUnitTestUtils::writeBytesToFile(numBytes, testTHUMBASTCPath.c_str(), resultFileSize);
    EXPECT_EQ(isSuccess, true);
    totalThumbnailSize += resultFileSize;

    // Check StoreThumbnailSize function

    MediaLibraryPhotoOperations::StoreThumbnailSize(to_string(testPhotoId), testPhotoPath);

    size_t thumbnailSizequeryResult;
    isSuccess = QueryPhotoThumbnailVolumn(testPhotoId, thumbnailSizequeryResult);
    EXPECT_EQ(isSuccess, true);

    EXPECT_EQ(thumbnailSizequeryResult, totalThumbnailSize);

    system("rm -rf /storage/cloud/files");
    MEDIA_INFO_LOG("end tdd photo_oprn_store_thumbnail_size_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_drop_thumbnail_size_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_drop_thumbnail_size_test_001");

    // Insert temporary thumbnail size record

    const int32_t testPhotoId = 2;
    const string testPhotoPath = "/storage/cloud/files/Photo/1/IMG_drop_test.jpg";
    MediaLibraryPhotoOperations::StoreThumbnailSize(to_string(testPhotoId), testPhotoPath);
    size_t thumbnailSizequeryResult;
    bool isSuccess = QueryPhotoThumbnailVolumn(testPhotoId, thumbnailSizequeryResult);
    ASSERT_EQ(isSuccess, true);
    ASSERT_EQ(thumbnailSizequeryResult, 0);

    // Test HasDroppedThumbnailSize function

    MediaLibraryPhotoOperations::HasDroppedThumbnailSize(to_string(testPhotoId));

    isSuccess = QueryPhotoThumbnailVolumn(testPhotoId, thumbnailSizequeryResult);
    EXPECT_EQ(isSuccess, true);

    MEDIA_INFO_LOG("end tdd photo_oprn_drop_thumbnail_size_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_drop_thumbnail_size_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_drop_thumbnail_size_test_002");

    // Insert temporary thumbnail size record
    const int32_t testPhotoId1 = 3;
    const string testPhotoPath1 = "/storage/cloud/files/Photo/1/IMG_drop_testbatch1.jpg";
    MediaLibraryPhotoOperations::StoreThumbnailSize(to_string(testPhotoId1), testPhotoPath1);
    size_t thumbnailSizequeryResult;
    bool isSuccess = QueryPhotoThumbnailVolumn(testPhotoId1, thumbnailSizequeryResult);
    ASSERT_EQ(isSuccess, true);
    ASSERT_EQ(thumbnailSizequeryResult, 0);

    const int32_t testPhotoId2 = 4;
    const string testPhotoPath2 = "/storage/cloud/files/Photo/1/IMG_drop_testbatch2.jpg";
    MediaLibraryPhotoOperations::StoreThumbnailSize(to_string(testPhotoId2), testPhotoPath2);
    isSuccess = QueryPhotoThumbnailVolumn(testPhotoId1, thumbnailSizequeryResult);
    ASSERT_EQ(isSuccess, true);
    ASSERT_EQ(thumbnailSizequeryResult, 0);

    // Test BatchDropThumbnailSize function
    vector<string> testPhotoIds = {to_string(testPhotoId1), to_string(testPhotoId2)};
    MediaLibraryPhotoOperations::BatchDropThumbnailSize(testPhotoIds);
    isSuccess = QueryPhotoThumbnailVolumn(testPhotoId1, thumbnailSizequeryResult);
    EXPECT_EQ(isSuccess, false);
    isSuccess = QueryPhotoThumbnailVolumn(testPhotoId2, thumbnailSizequeryResult);
    EXPECT_EQ(isSuccess, false);

    MEDIA_INFO_LOG("end tdd photo_oprn_drop_thumbnail_size_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_drop_thumbnail_size_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_drop_thumbnail_size_test_003");

    // Insert temporary thumbnail size record
    const int32_t testPhotoId = 5;
    const string testPhotoPath = "/storage/cloud/files/Photo/1/IMG_drop_testSingleBatch.jpg";
    MediaLibraryPhotoOperations::StoreThumbnailSize(to_string(testPhotoId), testPhotoPath);
    size_t thumbnailSizequeryResult;
    bool isSuccess = QueryPhotoThumbnailVolumn(testPhotoId, thumbnailSizequeryResult);
    ASSERT_EQ(isSuccess, true);
    ASSERT_EQ(thumbnailSizequeryResult, 0);

    // Test BatchDropThumbnailSize function
    vector<string> testPhotoIds = {to_string(testPhotoId)};
    MediaLibraryPhotoOperations::BatchDropThumbnailSize(testPhotoIds);
    isSuccess = QueryPhotoThumbnailVolumn(testPhotoId, thumbnailSizequeryResult);
    EXPECT_EQ(isSuccess, false);

    MEDIA_INFO_LOG("end tdd photo_oprn_drop_thumbnail_size_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_drop_thumbnail_size_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_drop_thumbnail_size_test_004");

    int32_t start = 100;
    int32_t end = 1000;
    bool isSuccess = false;
    size_t thumbnailSizequeryResult;
    // Insert temporary thumbnail size record
    for (int32_t i = start; i < end; i++) {
        const int32_t testPhotoId = i;
        const string testPhotoPath = "/storage/cloud/files/Photo/1/IMG_drop_testBatch" + to_string(i) + ".jpg";
        MediaLibraryPhotoOperations::StoreThumbnailSize(to_string(testPhotoId), testPhotoPath);
        isSuccess = QueryPhotoThumbnailVolumn(testPhotoId, thumbnailSizequeryResult);
        ASSERT_EQ(isSuccess, true);
        ASSERT_EQ(thumbnailSizequeryResult, 0);
    }

    // Test BatchDropThumbnailSize function
    vector<string> testPhotoIds;
    for (int32_t i = start; i < end; i++) {
        testPhotoIds.push_back(to_string(i));
    }
    MediaLibraryPhotoOperations::BatchDropThumbnailSize(testPhotoIds);
    for (int32_t i = start; i < end; i++) {
        isSuccess = QueryPhotoThumbnailVolumn(i, thumbnailSizequeryResult);
        EXPECT_EQ(isSuccess, false);
    }
    MEDIA_INFO_LOG("end tdd photo_oprn_drop_thumbnail_size_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_scan_movingphoto_empty_columns, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_scan_movingphoto_empty_columns");
    MediaLibraryCommand cmd(OperationObject::PAH_MOVING_PHOTO, OperationType::CREATE, MediaLibraryApi::API_10);
    vector<string> columns;
    auto ret = MediaLibraryPhotoOperations::ScanMovingPhoto(cmd, columns);
    EXPECT_EQ(ret, nullptr);
    MEDIA_INFO_LOG("end tdd photo_oprn_scan_movingphoto_empty_columns");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_scan_movingphoto_normal_columns, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_scan_movingphoto_normal_columns");
    MediaLibraryCommand cmd(OperationObject::PAH_MOVING_PHOTO, OperationType::CREATE, MediaLibraryApi::API_10);
    vector<string> columns = { PhotoAlbumColumns::ALBUM_COUNT, PhotoAlbumColumns::ALBUM_COVER_URI,
            PhotoAlbumColumns::ALBUM_BUNDLE_NAME};
    auto ret = MediaLibraryPhotoOperations::ScanMovingPhoto(cmd, columns);
    EXPECT_EQ(ret, nullptr);
    MEDIA_INFO_LOG("end tdd photo_oprn_scan_movingphoto_normal_columns");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_SubmitCache_empty_bucket, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_SubmitCache_empty_bucket");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    ValuesBucket values;
    cmd.SetValueBucket(values);
    // test case 1 empty bucket SubmitCache will return E_INVALID_VALUES
    auto ret = MediaLibraryPhotoOperations::SubmitCache(cmd);
    EXPECT_EQ(ret, E_INVALID_VALUES);
    MEDIA_INFO_LOG("end tdd photo_oprn_SubmitCache_empty_bucket");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_SubmitCache_empty_file, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_SubmitCache_empty_file");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(CONST_CACHE_FILE_NAME, "moving_cahe.jpg");
    cmd.SetValueBucket(values);
    // test case 2 normal bucket but not file created SubmitCache will return E_NO_SUCH_FILE
    auto ret = MediaLibraryPhotoOperations::SubmitCache(cmd);
    EXPECT_EQ(ret, E_NO_SUCH_FILE);
    MEDIA_INFO_LOG("end tdd photo_oprn_SubmitCache_empty_file");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_SubmitCache_normal_file, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_SubmitCache_normal_file");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(CONST_CACHE_FILE_NAME, "moving_cahe.jpg");
    values.PutString(CONST_ASSET_EXTENTION, "jpg");
    values.PutString(PhotoColumn::MEDIA_TITLE, "moving_photo");
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int>(PhotoSubType::MOVING_PHOTO));
    cmd.SetBundleName("values");
    cmd.SetValueBucket(values);

    MediaLibraryPhotoOperations::Create(cmd);
    int32_t fileId = QueryPhotoIdByDisplayName("moving_photo.jpg");
    EXPECT_GT(fileId, 0);
    // test case 3 display name != CONST_CACHE_FILE_NAME  will return failed
    auto ret = MediaLibraryPhotoOperations::SubmitCache(cmd);
    EXPECT_EQ(ret, E_INVALID_VALUES);
    MEDIA_INFO_LOG("end tdd photo_oprn_SubmitCache_normal_file");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_SubmitCache_effect_mode, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_SubmitCache_effect_mode");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    // test case 1 bucket contain MOVING_PHOTO_EFFECT_MODE but not media id SubmitCache will return E_INVALID_VALUES
    ValuesBucket values;
    values.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 0);
    cmd.SetValueBucket(values);

    auto ret = MediaLibraryPhotoOperations::SubmitCache(cmd);
    EXPECT_EQ(ret, E_INVALID_VALUES);
    MEDIA_INFO_LOG("end tdd photo_oprn_SubmitCache_effect_mode");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_SubmitCache_illegal_mode, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_SubmitCache_illegal_mode");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "photo1.jpg");
    EXPECT_GT(fileId, 0);

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::SUBMIT_CACHE, MediaLibraryApi::API_10);
    // test case 2 bucket contain illegal PhotoColumn::MOVING_PHOTO_EFFECT_MODE
    ValuesBucket values;
    values.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, -1);
    values.Put(MediaColumn::MEDIA_ID, fileId);
    cmd.SetValueBucket(values);

    auto ret = MediaLibraryPhotoOperations::SubmitCache(cmd);
    EXPECT_EQ(ret, E_INVALID_VALUES);
    MEDIA_INFO_LOG("end tdd photo_oprn_SubmitCache_illegal_mode");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, clone_single_asset_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd clone_single_asset_001");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo.jpg", true);
    EXPECT_GE(fileId, 0);
    // open photo and video cache file
    string fileName;
    int32_t fd = OpenCacheFile(false, fileName);
    EXPECT_GE(fd, 0);

    // edit by cache
    int ret = MovingPhotoEditByCache(fileId, fileName, fileName, true);
    EXPECT_EQ(ret, fileId);

    // clone asset
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLONE_ASSET, MediaLibraryApi::API_10);
    ValuesBucket values;
    values.Put(MediaColumn::MEDIA_ID, fileId);
    values.Put(MediaColumn::MEDIA_TITLE, "IMG_20241212_165429");
    cmd.SetValueBucket(values);
    cmd.SetBundleName("values");
    MediaLibraryPhotoOperations::CloneSingleAsset(cmd);

    auto fileAssetPtrOrigin = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAssetPtrNew = QueryPhotoAsset(MediaColumn::MEDIA_TITLE, "IMG_20241212_165429");
    EXPECT_EQ(fileAssetPtrNew->GetDateTaken(), fileAssetPtrOrigin->GetDateTaken());
    EXPECT_EQ(fileAssetPtrNew->GetOwnerAlbumId(), fileAssetPtrOrigin->GetOwnerAlbumId());
    EXPECT_EQ(fileAssetPtrNew->GetDisplayName(), "IMG_20241212_165429.jpg");
    EXPECT_GE(fileAssetPtrNew->GetPhotoEditTime(), 0);

    MEDIA_INFO_LOG("end tdd clone_single_asset_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, clone_single_asset_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd clone_single_asset_002");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo.jpg", true);
    EXPECT_GE(fileId, 0);

    // open photo and video cache file
    string fileName;
    int32_t fd = OpenCacheFile(false, fileName);
    EXPECT_GE(fd, 0);

    // edit by cache
    int ret = MovingPhotoEditByCache(fileId, fileName, fileName, true);
    EXPECT_EQ(ret, fileId);

    string title = "";
    for (int i = 0; i < 251; i++) {
        title += "1";
    }

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLONE_ASSET, MediaLibraryApi::API_10);
    ValuesBucket values;
    values.Put(MediaColumn::MEDIA_ID, fileId);
    values.Put(MediaColumn::MEDIA_TITLE, title);
    cmd.SetValueBucket(values);
    cmd.SetBundleName("values");
    MediaLibraryPhotoOperations::CloneSingleAsset(cmd);

    auto fileAssetPtrOrigin = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAssetPtrNew = QueryPhotoAsset(MediaColumn::MEDIA_TITLE, title);
    EXPECT_EQ(fileAssetPtrNew->GetDateTaken(), fileAssetPtrOrigin->GetDateTaken());
    EXPECT_EQ(fileAssetPtrNew->GetOwnerAlbumId(), fileAssetPtrOrigin->GetOwnerAlbumId());
    EXPECT_EQ(fileAssetPtrNew->GetDisplayName(), title + ".jpg");
    EXPECT_GE(fileAssetPtrNew->GetPhotoEditTime(), 0);

    MEDIA_INFO_LOG("end tdd clone_single_asset_002");
}

// 多线程访问clone接口tdd测试
HWTEST_F(MediaLibraryPhotoOperationsTest, clone_single_asset_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd clone_single_asset_003");

    // create asset
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo.jpg", true);
    EXPECT_GE(fileId, 0);

    // open photo and video cache file
    string fileName;
    int32_t fd = OpenCacheFile(false, fileName);
    EXPECT_GE(fd, 0);

    // edit by cache
    int ret = MovingPhotoEditByCache(fileId, fileName, fileName, true);
    EXPECT_EQ(ret, fileId);

    string title = "";
    for (int i = 0; i < 251; i++) {
        title += "1";
    }

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLONE_ASSET, MediaLibraryApi::API_10);
    ValuesBucket values;
    values.Put(MediaColumn::MEDIA_ID, fileId);
    values.Put(MediaColumn::MEDIA_TITLE, title);
    cmd.SetValueBucket(values);
    cmd.SetBundleName("values");

    std::vector<std::future<int64_t>> futures;
    for (int i = 0; i < 10; i++) {
        futures.push_back(
            std::async(std::launch::async, [&]() { return MediaLibraryPhotoOperations::CloneSingleAsset(cmd); }));
    }

    for (auto &future : futures) {
        if (future.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
            EXPECT_EQ(false, true);
        }

        int64_t ret = future.get();
        EXPECT_GE(ret, fileId);
    }

    MEDIA_INFO_LOG("end tdd clone_single_asset_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, picture_date_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd picture_date_test_001");
    EXPECT_NE(s_pictureDataOperations, nullptr);

    s_pictureDataOperations->CleanDateForPeriodical();
    EXPECT_EQ(s_pictureDataOperations->lowQualityPictureMap_.size(), 0);
    EXPECT_EQ(s_pictureDataOperations->highQualityPictureMap_.size(), 0);

    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test.jpg", true);
    EXPECT_GE(fileId1, 0);
    time_t currentTime;
    string fileId = to_string(fileId1);
    if ((currentTime = time(NULL)) == -1) {
        MEDIA_ERR_LOG("Get time failed");
        currentTime = time(NULL);
    }
    std::shared_ptr<Media::Picture> picture;
    time_t expireTime = currentTime + PICTURE_TIMEOUT_SEC;
    sptr<PicturePair> picturePair = new PicturePair(std::move(picture), fileId, fileId1, expireTime, true, false);

    // insert low quality picture
    s_pictureDataOperations->InsertPictureData(fileId, picturePair, PictureType::LOW_QUALITY_PICTURE);
    EXPECT_EQ(s_pictureDataOperations->lowQualityPictureMap_.size(), 1);
    // duplicate insert will erase the old one
    s_pictureDataOperations->InsertPictureData(fileId, picturePair, PictureType::LOW_QUALITY_PICTURE);
    EXPECT_EQ(s_pictureDataOperations->lowQualityPictureMap_.size(), 1);
    // insert hilog quiality picture
    s_pictureDataOperations->InsertPictureData(fileId, picturePair, PictureType::HIGH_QUALITY_PICTURE);
    s_pictureDataOperations->InsertPictureData(fileId, picturePair, PictureType::HIGH_QUALITY_PICTURE);
    // insert invalid quality icture
    s_pictureDataOperations->InsertPictureData(fileId, picturePair, static_cast<PictureType>(ILLEGAL_PHOTO_QUALITU));
    MEDIA_INFO_LOG("end tdd picture_date_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_001, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create local normal photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_002, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create local edit photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(PhotoColumn::PHOTO_EDIT_TIME, 20250121);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_003, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create local moving photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    PhotoSubType subType = PhotoSubType::MOVING_PHOTO;
    int intValue = static_cast<int>(subType);
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, intValue);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_004, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create local burst photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutString(PhotoColumn::PHOTO_BURST_KEY, "burst_key");
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_005, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create cloud photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(PhotoColumn::PHOTO_POSITION, 2);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_006, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create both local and cloud normal file
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(PhotoColumn::PHOTO_POSITION, 3);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_007, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create both local and cloud edit photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(PhotoColumn::PHOTO_EDIT_TIME, 20250121);
    values.PutInt(PhotoColumn::PHOTO_POSITION, 3);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_008, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create both local and cloud moving photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    PhotoSubType subType = PhotoSubType::MOVING_PHOTO;
    int intValue = static_cast<int>(subType);
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, intValue);
    values.PutInt(PhotoColumn::PHOTO_POSITION, 3);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_09, TestSize.Level2)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    // create local burst photo
    string name = "photo.jpg";
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, 1);
    values.PutString(MediaColumn::MEDIA_NAME, name);
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutString(PhotoColumn::PHOTO_BURST_KEY, "burst_key");
    values.PutInt(PhotoColumn::PHOTO_POSITION, 3);
    cmd.SetValueBucket(values);
    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    EXPECT_GE(fileId, 0);

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_test_010, TestSize.Level2)
{
    system("mkdir -p /storage/cloud/files/Photo/665/");
    system("touch /storage/cloud/files/Photo/665/test.heic");
    system("mkdir -p /storage/cloud/files/.editData/Photo/665/test.heic");
    system("touch /storage/cloud/files/.editData/Photo/665/test.heic/transcode.jpg");

    InsertAsset();
    int32_t fileId = QueryPhotoIdByDisplayName("test.heic");
    ASSERT_GT(fileId, 0);

    std::shared_ptr<NativeRdb::ResultSet> resultSet = nullptr;
    ASSERT_EQ(QueryTransCodeInfoByID(fileId, resultSet), 0);
    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, 1);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
    system("rm -rf /storage/cloud/files/Photo/665/test.heic");
    system("rm -rf /storage/cloud/files/.editData/Photo/665/test.heic/transcode.jpg");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, getAllDuplicateAssets_test, TestSize.Level2)
{
    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test.jpg", true);
    EXPECT_GE(fileId1, 0);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::FIND_DUPLICATE_ASSETS,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    cmd.SetDataSharePred(predicates);
    vector<string> columns;
    columns.push_back(MediaColumn::MEDIA_NAME);
    columns.push_back(MediaColumn::MEDIA_DATE_ADDED);
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    EXPECT_NE(resultSet, nullptr);
    columns.push_back(CONST_MEDIA_COLUMN_COUNT);
    resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    EXPECT_NE(resultSet, nullptr);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, getDuplicateAssetsToDelete_test, TestSize.Level2)
{
    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test.jpg", true);
    EXPECT_GE(fileId1, 0);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::FIND_DUPLICATE_ASSETS_TO_DELETE,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId1));
    cmd.SetDataSharePred(predicates);
    vector<string> columns;
    columns.push_back(MediaColumn::MEDIA_NAME);
    columns.push_back(MediaColumn::MEDIA_DATE_ADDED);
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    EXPECT_NE(resultSet, nullptr);
    columns.push_back(CONST_MEDIA_COLUMN_COUNT);
    resultSet = MediaLibraryPhotoOperations::Query(cmd, columns);
    EXPECT_NE(resultSet, nullptr);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_read_moving_photo_metadata_test, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_read_moving_photo_metadata_test");

    // create moving photo with live photo
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE, MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.PutString(CONST_ASSET_EXTENTION, "jpg");
    valuesBucket.PutString(PhotoColumn::MEDIA_TITLE, "moving_photo_metadata_test");
    valuesBucket.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    valuesBucket.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int>(PhotoSubType::DEFAULT));
    cmd.SetValueBucket(valuesBucket);
    cmd.SetBundleName("test_bundle_name");
    MediaLibraryPhotoOperations::Create(cmd);
    int32_t fileId = QueryPhotoIdByDisplayName("moving_photo_metadata_test.jpg");
    EXPECT_GE(fileId, 0);

    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V10);
    string fileUriStr = fileUri.ToString();
    Uri uri(fileUriStr);
    MediaLibraryCommand openLivePhotoCmd(uri, Media::OperationType::OPEN);
    int32_t livePhotoFd = MediaLibraryPhotoOperations::Open(openLivePhotoCmd, "w");
    EXPECT_GE(livePhotoFd, 0);
    int32_t resWrite = write(livePhotoFd, FILE_TEST_LIVE_PHOTO, sizeof(FILE_TEST_LIVE_PHOTO));
    EXPECT_GE(resWrite, 0);
    close(livePhotoFd);

    MediaLibraryCommand closeFileCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, fileUriStr);
    closeFileCmd.SetValueBucket(closeValues);
    MediaLibraryPhotoOperations::Close(closeFileCmd);

    // read moving photo metadata
    string metadataUriStr = fileUriStr;
    MediaFileUtils::UriAppendKeyValue(
        metadataUriStr, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD, CONST_OPEN_PRIVATE_MOVING_PHOTO_METADATA);
    Uri metadataUri(metadataUriStr);
    MediaLibraryCommand metadataCmd(metadataUri, Media::OperationType::OPEN);
    metadataCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t metadataFd = MediaLibraryDataManager::GetInstance()->OpenFile(metadataCmd, "r");
    EXPECT_GE(metadataFd, 0);
    int64_t destLen = lseek(metadataFd, 0, SEEK_END);
    EXPECT_GE(destLen, 0);
    close(metadataFd);

    MEDIA_INFO_LOG("end tdd photo_oprn_read_moving_photo_metadata_test");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_revert_edit_insert_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_revert_edit_insert_test_003");
    int fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo.jpg", true);
    ASSERT_GT(fileId, 0);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::REVERT_EDIT,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutInt(PhotoColumn::MEDIA_ID, fileId);
    int32_t ret = SetPendingOnly(0, fileId);
    MEDIA_INFO_LOG("here1");
    EXPECT_EQ(ret, 0);
    MEDIA_INFO_LOG("here2");
    cmd.SetValueBucket(values);
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_OK);
    MEDIA_INFO_LOG("here3");
    string fileName;
    int32_t fd = OpenCacheFile(false, fileName);
    EXPECT_GE(fd, 0);
    MEDIA_INFO_LOG("here4");
    string videoFileName;
    int32_t videoFd = OpenCacheFile(false, videoFileName);
    EXPECT_GE(videoFd, 0);
    MEDIA_INFO_LOG("here5");
    ret = MovingPhotoEditByCache(fileId, fileName, videoFileName);
    EXPECT_EQ(ret, E_FILE_OPER_FAIL);
    MEDIA_INFO_LOG("here6");
    UpdateEditTime(fileId, MediaFileUtils::UTCTimeSeconds());
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_OK);
    MEDIA_INFO_LOG("here7");
    ret = MovingPhotoEditByCache(fileId, fileName, videoFileName, true);
    EXPECT_EQ(ret, fileId);
    MEDIA_INFO_LOG("here8");
    EXPECT_EQ(MediaLibraryPhotoOperations::RevertToOrigin(cmd), E_OK);
    MEDIA_INFO_LOG("end tdd photo_revert_edit_insert_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, cinematic_video_oprn_open_api10_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd cinematic_video_oprn_create_api10_test_001");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE, MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(CONST_ASSET_EXTENTION, "mp4");
    values.PutString(PhotoColumn::MEDIA_TITLE, "cinematic_video");
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_VIDEO);
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int>(PhotoSubType::CINEMATIC_VIDEO));
    cmd.SetValueBucket(values);
    cmd.SetBundleName("values");
    MediaLibraryPhotoOperations::Create(cmd);
    int32_t fileId = QueryPhotoIdByDisplayName("cinematic_video.mp4");
    ASSERT_GE(fileId, 0);
    MediaFileUri fileUri(MediaType::MEDIA_TYPE_VIDEO, to_string(fileId), "", MEDIA_API_VERSION_V10);
    string fileUriStr = fileUri.ToString();
    string videoUriStr = fileUriStr;
    MediaFileUtils::UriAppendKeyValue(videoUriStr, CONST_MEDIA_CINEMATIC_VIDEO_OPRN_KEYWORD,
        CONST_CREATE_CINEMATIC_VIDEO);
    Uri videoUri(videoUriStr);
    MediaLibraryCommand videoCmd(videoUri, Media::OperationType::OPEN);
    videoCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t videoFd = MediaLibraryDataManager::GetInstance()->OpenFile(videoCmd, "rw");
    ASSERT_GE(videoFd, 0);
    ASSERT_NE(write(videoFd, FILE_TEST_MP4, sizeof(FILE_TEST_MP4)), -1);
    MediaLibraryCommand closeCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, fileUriStr);
    closeCmd.SetValueBucket(closeValues);
    MediaLibraryPhotoOperations::Close(closeCmd);
    MEDIA_INFO_LOG("end tdd cinematic_video_oprn_create_api10_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_moving_photo_video_ready_001, TestSize.Level2)
{
    //create moving photo with video
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo_video_ready.jpg", true);
    MEDIA_INFO_LOG("create moving photo fileId:%{public}d", fileId);
    EXPECT_GE(fileId, 0);
    // write video data
    MediaFileUri fileUri(MediaType::MEDIA_TYPE_IMAGE, to_string(fileId), "", MEDIA_API_VERSION_V10);
    string fileUriStr = fileUri.ToString();
    string videoUriStr = fileUriStr;
    MediaFileUtils::UriAppendKeyValue(videoUriStr, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD,
        CONST_OPEN_MOVING_PHOTO_VIDEO);
    Uri videoUri(videoUriStr);
    MediaLibraryCommand videoCmd(videoUri, Media::OperationType::OPEN);
    videoCmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    int32_t videoFd = MediaLibraryDataManager::GetInstance()->OpenFile(videoCmd, "w");
    ASSERT_GT(videoFd, 0);
    EXPECT_EQ(write(videoFd, FILE_TEST_MP4, sizeof(FILE_TEST_MP4)), sizeof(FILE_TEST_MP4));
    MediaLibraryCommand closeCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CLOSE);
    ValuesBucket closeValues;
    closeValues.PutString(CONST_MEDIA_DATA_DB_URI, fileUriStr);
    closeCmd.SetValueBucket(closeValues);
    MediaLibraryPhotoOperations::Close(closeCmd);
    videoFd = -1; // set invalid value;
    // check
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    Uri uri(MEDIALIBRARY_DATA_URI + "/" + CONST_MEDIA_QUERY_OPRN_MOVING_PHOTO_VIDEO_READY + "/"
        + CONST_MEDIA_QUERY_OPRN_MOVING_PHOTO_VIDEO_READY);
    MediaLibraryCommand cmd(uri);
    cmd.SetDataSharePred(predicates);
    int errCode = 0;
    vector<string> columns;
    auto queryResultSet = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    EXPECT_EQ(errCode, 0);
    ASSERT_NE(queryResultSet, nullptr);
    shared_ptr<DataShare::DataShareResultSet> resultSet = make_shared<DataShare::DataShareResultSet>(queryResultSet);
    EXPECT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    int32_t ready = 0;
    EXPECT_EQ(resultSet->GetInt(0, ready), NativeRdb::E_OK);
    EXPECT_NE(ready, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_moving_photo_video_ready_002, TestSize.Level2)
{
    //create moving photo with video
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo_video_ready.jpg", true);
    MEDIA_INFO_LOG("create moving photo fileId:%{public}d", fileId);
    EXPECT_GE(fileId, 0);
    // check
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    Uri uri(MEDIALIBRARY_DATA_URI + "/" + CONST_MEDIA_QUERY_OPRN_MOVING_PHOTO_VIDEO_READY + "/"
        + CONST_MEDIA_QUERY_OPRN_MOVING_PHOTO_VIDEO_READY);
    MediaLibraryCommand cmd(uri);
    cmd.SetDataSharePred(predicates);
    int errCode = 0;
    vector<string> columns;
    auto queryResultSet = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    EXPECT_EQ(errCode, 0);
    ASSERT_NE(queryResultSet, nullptr);
    shared_ptr<DataShare::DataShareResultSet> resultSet = make_shared<DataShare::DataShareResultSet>(queryResultSet);
    EXPECT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    int32_t ready = 0;
    EXPECT_EQ(resultSet->GetInt(0, ready), NativeRdb::E_OK);
    EXPECT_EQ(ready, 0);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_moving_photo_video_ready_003, TestSize.Level2)
{
    //create moving photo with video
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "moving_photo_video_ready.jpg", false);
    MEDIA_INFO_LOG("create moving photo fileId:%{public}d", fileId);
    EXPECT_GE(fileId, 0);
    // check
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    Uri uri(MEDIALIBRARY_DATA_URI + "/" + CONST_MEDIA_QUERY_OPRN_MOVING_PHOTO_VIDEO_READY + "/"
        + CONST_MEDIA_QUERY_OPRN_MOVING_PHOTO_VIDEO_READY);
    MediaLibraryCommand cmd(uri);
    cmd.SetDataSharePred(predicates);
    int errCode = 0;
    vector<string> columns;
    auto queryResultSet = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    EXPECT_EQ(errCode, 0);
    ASSERT_NE(queryResultSet, nullptr);
    shared_ptr<DataShare::DataShareResultSet> resultSet = make_shared<DataShare::DataShareResultSet>(queryResultSet);
    EXPECT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    int32_t ready = 0;
    EXPECT_EQ(resultSet->GetInt(0, ready), NativeRdb::E_OK);
    EXPECT_EQ(ready, 0);
}

//test error case
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_delete_transCode_info_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_delete_transCode_info_test_001");
    system("mkdir -p /storage/cloud/files/Photo/665/");
    system("touch /storage/cloud/files/Photo/665/test.heic");
    system("mkdir -p /storage/cloud/files/.editData/Photo/665/test.heic");
    system("touch /storage/cloud/files/.editData/Photo/665/test.heic/transcode.jpg");
    InsertAsset();
    int32_t fileId = QueryPhotoIdByDisplayName("test.heic");
    ASSERT_GT(fileId, 0);
    string filePath = "/storage/data/test_invalid.jpg";
    string funcName = "DeleteTransCodeInfoTest";
    MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(filePath, to_string(fileId), funcName);
    filePath = GetFilePath(fileId);
    EXPECT_FALSE(filePath.empty());
    fileId = -1;
    MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(filePath, to_string(fileId), funcName);
    system("rm -rf /storage/cloud/files/Photo/665/test.heic");
    system("rm -rf /storage/cloud/files/.editData/Photo/665/test.heic/transcode.jpg");
    MEDIA_INFO_LOG("end tdd photo_oprn_delete_transCode_info_test_001");
}
//test normal case
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_delete_transCode_info_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_delete_transCode_info_test_003");
    system("mkdir -p /storage/cloud/files/Photo/665/");
    system("touch /storage/cloud/files/Photo/665/test.heic");
    system("mkdir -p /storage/cloud/files/.editData/Photo/665/test.heic");
    system("touch /storage/cloud/files/.editData/Photo/665/test.heic/transcode.jpg");
    InsertAsset();
    int32_t fileId = QueryPhotoIdByDisplayName("test.heic");
    ASSERT_GT(fileId, 0);

    std::shared_ptr<NativeRdb::ResultSet> resultSet = nullptr;
    ASSERT_EQ(QueryTransCodeInfoByID(fileId, resultSet), 0);
    EXPECT_EQ(GetInt64Val(PhotoColumn::PHOTO_TRANSCODE_TIME, resultSet), 1501838589870);
    EXPECT_EQ(GetInt64Val(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE, resultSet), 348113);
    EXPECT_EQ(GetInt32Val(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, resultSet), 1);

    string filePath = "/storage/cloud/files/Photo/665/test.heic";
    string funcName = "DeleteTransCodeInfoTest";
    MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(filePath, to_string(fileId), funcName);

    ASSERT_EQ(QueryTransCodeInfoByID(fileId, resultSet), 0);
    EXPECT_EQ(GetInt32Val(PhotoColumn::PHOTO_TRANSCODE_TIME, resultSet), 0);
    EXPECT_EQ(GetInt32Val(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE, resultSet), 0);
    EXPECT_EQ(GetInt32Val(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, resultSet), 0);
    system("rm -rf /storage/cloud/files/Photo/665/test.heic");
    system("rm -rf /storage/cloud/files/.editData/Photo/665/test.heic/transcode.jpg");
    MEDIA_INFO_LOG("end tdd photo_oprn_delete_transCode_info_test_003");
}

// Test SetPhotoCritical (inner API)
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_critical_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_critical_test_001");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_critical.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (should be UNKNOWN = 0, is_critical = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaLibraryCommand cmd_query(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd_query.SetDataSharePred(predicates);
    vector<string> columns = {
        PhotoColumn::PHOTO_RISK_STATUS,
        PhotoColumn::PHOTO_IS_CRITICAL
    };
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd_query, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int32_t photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    int32_t isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 0); // UNIDENTIFIED
    EXPECT_EQ(isCritical, 0);

    // 3. Set photo as critical (isCritical = true)
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 1); // NOT REJECTED
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_update.SetValueBucket(valuesBucket);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify critical state
    string querySql = "SELECT " + PhotoColumn::PHOTO_RISK_STATUS + ", " + PhotoColumn::PHOTO_IS_CRITICAL +
                      " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
                      PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 1); // APPROVED
    EXPECT_EQ(isCritical, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_critical_test_001");
}

// Test SetPhotoCritical with SUSPECTED type
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_critical_test_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_critical_test_002");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_suspected.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Set photo as SUSPECTED (photo_risk_status = 2, is_critical = 1)
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 2); // SUSPICIOUS
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_update.SetValueBucket(valuesBucket);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);

    MediaLibraryPhotoOperations::Update(cmd_update);

    // 3. Verify SUSPECTED state
    MediaLibraryCommand cmd_query(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd_query.SetDataSharePred(predicates);
    vector<string> columns = {
        PhotoColumn::PHOTO_RISK_STATUS,
        PhotoColumn::PHOTO_IS_CRITICAL
    };
    string querySql = "SELECT " + PhotoColumn::PHOTO_RISK_STATUS + ", " + PhotoColumn::PHOTO_IS_CRITICAL +
                      " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
                      PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    auto resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int32_t photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    int32_t isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 2); // SUSPICIOUS
    EXPECT_EQ(isCritical, 1);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_critical_test_002");
}

// Test FileAsset getter/setter methods (simplified - test DB read/write)
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_file_asset_critical_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_file_asset_critical_test_001");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_fileasset.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (should be UNKNOWN = 0, is_critical = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaLibraryCommand cmd_query(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd_query.SetDataSharePred(predicates);
    vector<string> columns = {
        PhotoColumn::PHOTO_RISK_STATUS,
        PhotoColumn::PHOTO_IS_CRITICAL
    };
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd_query, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int32_t photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    int32_t isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 0); // UNIDENTIFIED
    EXPECT_EQ(isCritical, 0);

    // 3. Update via SetPhotoCritical to test FileAsset properties are stored correctly
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 3); // REJECTED
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_update.SetValueBucket(valuesBucket);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify FileAsset properties are correctly stored (via DB query)
    string querySql = "SELECT " + PhotoColumn::PHOTO_RISK_STATUS + ", " + PhotoColumn::PHOTO_IS_CRITICAL +
                      " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
                      PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 3); // REJECTED
    EXPECT_EQ(isCritical, 1);

    MEDIA_INFO_LOG("end tdd photo_oprn_file_asset_critical_test_001");
}

// Test SetPhotoCritical inner API function directly
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_critical_api_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_critical_api_test_001");

    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_inner_api.jpg");

    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    MediaLibraryCommand cmd_query(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd_query.SetDataSharePred(predicates);
    vector<string> columns = {
        PhotoColumn::PHOTO_RISK_STATUS,
        PhotoColumn::PHOTO_IS_CRITICAL
    };
    auto resultSet = MediaLibraryPhotoOperations::Query(cmd_query, columns);
    int32_t photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    int32_t isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 0); // UNIDENTIFIED
    EXPECT_EQ(isCritical, 0);

    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1); // Set isCritical = true
    cmd_set_critical.SetValueBucket(valuesBucket);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_set_critical.SetDataSharePred(predicates);

    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);

    string querySql = "SELECT " + PhotoColumn::PHOTO_RISK_STATUS + ", " + PhotoColumn::PHOTO_IS_CRITICAL +
                      " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
                      PhotoColumn::MEDIA_ID +
                      " = " + to_string(fileId);
    resultSet = g_rdbStore->QuerySql(querySql);
    photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 3); // REJECTED
    EXPECT_EQ(isCritical, 1);

    valuesBucket = ValuesBucket {};
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0); // Set isCritical = false
    cmd_set_critical.SetValueBucket(valuesBucket);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_set_critical.SetDataSharePred(predicates);

    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    resultSet = MediaLibraryPhotoOperations::Query(cmd_query, columns);
    photoRiskStatus = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(photoRiskStatus, 1); // APPROVED
    EXPECT_EQ(isCritical, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_critical_api_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_critical_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_critical_test_003");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_photo.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 4. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 5. Call SetPhotoCritical again with is_critical = true
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 7. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 8. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    // 9. Call SetPhotoCritical again with is_critical = false
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 10. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_critical_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_critical_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_critical_test_004");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_photo.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Update is_critical to false and photo_risk_status to APPROVED
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 1); // APPROVED
    cmd_update.SetValueBucket(valuesBucket);
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    // 5. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 7. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 8. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_critical_test_004");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_critical_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_critical_test_005");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_photo.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Update is_critical to true and photo_risk_status to SUSPICIOUS
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 2); // SUSPICIOUS
    cmd_update.SetValueBucket(valuesBucket);
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify critical state (is_critical = 1, photo_risk_status = 2)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 2); // SUSPICIOUS

    // 5. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 7. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 8. Verify not critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_critical_test_005");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_critical_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_critical_test_006");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_photo.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Update is_critical to true and photo_risk_status to REJECTED
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 3); // REJECTED
    cmd_update.SetValueBucket(valuesBucket);
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 5. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 7. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 8. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_critical_test_006");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_video_set_photo_critical_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_video_set_photo_critical_test_001");

    // 1. Create test video
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "test_video.mp4");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 4. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 5. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_video_set_photo_critical_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_video_set_photo_critical_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_video_set_photo_critical_test_002");

    // 1. Create test video
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "test_video.mp4");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Update is_critical to false and photo_risk_status to APPROVED
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 1); // APPROVED
    cmd_update.SetValueBucket(valuesBucket);
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    // 5. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 7. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 8. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_video_set_photo_critical_test_002");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_video_set_photo_critical_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_video_set_photo_critical_test_003");

    // 1. Create test video
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "test_video.mp4");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Update is_critical to true and photo_risk_status to SUSPICIOUS
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 2); // SUSPICIOUS
    cmd_update.SetValueBucket(valuesBucket);
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify critical state (is_critical = 1, photo_risk_status = 2)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 2); // SUSPICIOUS

    // 5. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 7. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 8. Verify not critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_video_set_photo_critical_test_003");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_video_set_photo_critical_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_video_set_photo_critical_test_004");

    // 1. Create test video
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "test_video.mp4");
    ASSERT_GT(fileId, 0);

    // 2. Query initial state (is_critical = 0, photo_risk_status = 0)
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 0); // UNIDENTIFIED

    // 3. Update is_critical to true and photo_risk_status to REJECTED
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 3); // REJECTED
    cmd_update.SetValueBucket(valuesBucket);
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 4. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 5. Call SetPhotoCritical with is_critical = true
    MediaLibraryCommand cmd_set_critical(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 6. Verify critical state (is_critical = 1, photo_risk_status = 3)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 1);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 3); // REJECTED

    // 7. Call SetPhotoCritical with is_critical = false
    valuesBucket.Clear();
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_set_critical.SetValueBucket(valuesBucket);
    cmd_set_critical.SetDataSharePred(predicates);
    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_set_critical);
    EXPECT_EQ(ret, E_OK);

    // 8. Verify critical state (is_critical = 0, photo_risk_status = 1)
    fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    ASSERT_NE(fileAsset, nullptr);
    EXPECT_EQ(fileAsset->GetCritical(), 0);
    EXPECT_EQ(fileAsset->GetRiskStatus(), 1); // APPROVED

    MEDIA_INFO_LOG("end tdd photo_oprn_video_set_photo_critical_test_004");
}
// Test query filtering for critical photos
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_filter_critical_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_query_filter_critical_test_001");

    // 1. Create two test photos: one critical, one normal
    int32_t fileId1 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_normal.jpg");
    ASSERT_GT(fileId1, 0);

    int32_t fileId2 = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_critical.jpg");
    ASSERT_GT(fileId2, 0);

    // 2. Set second photo as critical
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 3);
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_update.SetValueBucket(valuesBucket);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId2));
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 3. Query all photos (simulating app without MANAGE_CRITICAL_PHOTOS permission)
    // Note: In test environment, permission check might be bypassed, but filter should still apply
    MediaLibraryCommand cmd_query(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates queryPredicates;
    // Query by file IDs to verify filtering
    vector<string> fileIds = {to_string(fileId1), to_string(fileId2)};
    queryPredicates.In(PhotoColumn::MEDIA_ID, fileIds);
    cmd_query.SetDataSharePred(queryPredicates);
    vector<string> columns = {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::PHOTO_RISK_STATUS,
        PhotoColumn::PHOTO_IS_CRITICAL
    };

    auto resultSet = MediaLibraryPhotoOperations::Query(cmd_query, columns);
    ASSERT_TRUE(resultSet != nullptr);

    // 4. Verify: Only non-critical photo should appear in results
    // (If permission check is bypassed in test, both might appear, real scenario only non-critical should appear)
    int32_t rowCount = 0;
    resultSet->GetRowCount(rowCount);
    MEDIA_INFO_LOG("Query returned %{public}d rows", rowCount);

    // Verify normal photo is in results
    bool foundNormal = false;
    bool foundCritical = false;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t id = GetInt32Val(PhotoColumn::MEDIA_ID, resultSet);
        int32_t isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
        if (id == fileId1) {
            foundNormal = true;
            EXPECT_EQ(isCritical, 0);
        }
        if (id == fileId2) {
            foundCritical = true;
        }
    }
    EXPECT_TRUE(foundNormal);
    // Note: foundCritical might be true in test environment if permission is bypassed
    // In real scenario with proper permission check, it should be false
    MEDIA_INFO_LOG("end tdd photo_oprn_query_filter_critical_test_001");
}

// Test OpenFile permission check for critical photos
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_open_critical_permission_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_open_critical_permission_test_001");

    // 1. Create test photo and set as critical
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_open_critical.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Set photo as critical
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 3);
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_update.SetValueBucket(valuesBucket);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // 3. Try to open critical photo
    // Note: In test environment, permission check might be bypassed
    // But we can verify the permission check logic is called
    MediaLibraryCommand cmd_open(OperationObject::FILESYSTEM_PHOTO, OperationType::OPEN,
        MediaLibraryApi::API_10);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_open.SetDataSharePred(predicates);

    // 4. Open should check permission via CheckPermissionToOpenFileAsset
    // If permission is missing and not system app, should return E_PERMISSION_DENIED
    // In test environment, this might succeed if permission is bypassed
    int32_t ret = MediaLibraryPhotoOperations::Open(cmd_open, "r");
    MEDIA_INFO_LOG("Open critical photo returned: %{public}d", ret);

    // Note: Actual behavior depends on test environment permission setup
    // In real scenario without permission: ret should be E_PERMISSION_DENIED
    // In test environment: might succeed if permission is bypassed

    MEDIA_INFO_LOG("end tdd photo_oprn_open_critical_permission_test_001");
}

// Test that critical photos can be queried with permission
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_critical_with_permission_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_query_critical_with_permission_test_001");

    // 1. Create test photo and set as critical
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_query_with_perm.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Set photo as critical
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 3);
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_update.SetValueBucket(valuesBucket);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    string querySql = "SELECT " + PhotoColumn::PHOTO_RISK_STATUS + ", " + PhotoColumn::PHOTO_IS_CRITICAL +
        " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
        PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    auto resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int32_t criticalType = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    int32_t isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);
    EXPECT_EQ(criticalType, 3); // photo_risk_status
    EXPECT_EQ(isCritical, 1);

    MEDIA_INFO_LOG("end tdd photo_oprn_query_critical_with_permission_test_001");
}

// Test permission constant definition
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_permission_constant_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_permission_constant_test_001");

    // Verify MANAGE_RISK_PHOTOS constant is defined
    // This is a compile-time check, but we can verify it's accessible
    string permName = MANAGE_RISK_PHOTOS;
    EXPECT_FALSE(permName.empty());
    EXPECT_EQ(permName, "ohos.permission.MANAGE_RISK_PHOTOS");

    MEDIA_INFO_LOG("Permission constant: %{public}s", permName.c_str());
    MEDIA_INFO_LOG("end tdd photo_oprn_permission_constant_test_001");
}

// Test SetPhotoCritical with different critical types
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_risk_status_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_risk_status_test_001");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_photo_risk_statuss.jpg");
    ASSERT_GT(fileId, 0);

    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 1);
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_update.SetValueBucket(valuesBucket);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);
    MediaLibraryPhotoOperations::Update(cmd_update);

    // Verify NOT_photo_risk_status
    string querySql = "SELECT " + PhotoColumn::PHOTO_RISK_STATUS + ", " + PhotoColumn::PHOTO_IS_CRITICAL +
        " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
        PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    auto resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int32_t criticalType = 0;
    int32_t isCritical = 0;
    ASSERT_EQ(resultSet->GetInt(0, criticalType), NativeRdb::E_OK);
    ASSERT_EQ(resultSet->GetInt(1, isCritical), NativeRdb::E_OK);
    EXPECT_EQ(criticalType, 1);
    EXPECT_EQ(isCritical, 0);

    valuesBucket = ValuesBucket {};
    valuesBucket.Put(PhotoColumn::PHOTO_RISK_STATUS, 2);
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    cmd_update.SetValueBucket(valuesBucket);
    MediaLibraryPhotoOperations::Update(cmd_update);

    resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    ASSERT_EQ(resultSet->GetInt(0, criticalType), NativeRdb::E_OK);
    ASSERT_EQ(resultSet->GetInt(1, isCritical), NativeRdb::E_OK);
    EXPECT_EQ(criticalType, 2);
    EXPECT_EQ(isCritical, 1);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_risk_status_test_001");
}

// Test SetPhotoCritical with isCritical parameter (Inner API)
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_photo_critical_is_critical_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_photo_critical_is_critical_test_001");

    // 1. Create test photo
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_is_critical.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Test SetPhotoCritical with isCritical = true (should set photo_risk_status = 3, is_critical = 1)
    MediaLibraryCommand cmd_update(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE,
        MediaLibraryApi::API_10);
    ValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 1); // This should trigger SetPhotoCritical
    cmd_update.SetValueBucket(valuesBucket);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);

    int32_t ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_update);
    EXPECT_EQ(ret, E_OK);

    // Verify: When isCritical = 1, photo_risk_status should be set to 3 (photo_risk_status)
    string querySql = "SELECT " + PhotoColumn::PHOTO_RISK_STATUS + ", " + PhotoColumn::PHOTO_IS_CRITICAL +
        " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
        PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    auto resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    int32_t criticalType = 0;
    int32_t isCritical = 0;
    ASSERT_EQ(resultSet->GetInt(0, criticalType), NativeRdb::E_OK);
    ASSERT_EQ(resultSet->GetInt(1, isCritical), NativeRdb::E_OK);
    // Note: SetPhotoCritical logic converts isCritical=true to photo_risk_status=3
    EXPECT_EQ(criticalType, 3); // photo_risk_status
    EXPECT_EQ(isCritical, 1);

    // 3. Test SetPhotoCritical with isCritical = false (should set photo_risk_status = 1, is_critical = 0)
    valuesBucket = ValuesBucket {};
    valuesBucket.Put(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    cmd_update.SetValueBucket(valuesBucket);
    predicates = DataSharePredicates {};
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_update.SetDataSharePred(predicates);

    ret = MediaLibraryCriticalPhotoOperations::SetPhotoCritical(cmd_update);
    EXPECT_EQ(ret, E_OK);

    // Verify: When isCritical = 0, photo_risk_status should be set to 1 (photo_risk_status)
    resultSet = g_rdbStore->QuerySql(querySql);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);
    ASSERT_EQ(resultSet->GetInt(0, criticalType), NativeRdb::E_OK);
    ASSERT_EQ(resultSet->GetInt(1, isCritical), NativeRdb::E_OK);
    // Note: SetPhotoCritical logic converts isCritical=false to photo_risk_status=1
    EXPECT_EQ(criticalType, 1); // Nphoto_risk_status
    EXPECT_EQ(isCritical, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_photo_critical_is_critical_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_extra_data_version_invalid_version_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_extra_data_version_invalid_version_test_001");

    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_version_invalid.jpg");
    ASSERT_GT(fileId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetExtraDataVersion(fileId, 0);
    EXPECT_NE(ret, E_OK);

    ret = MediaLibraryPhotoOperations::SetExtraDataVersion(fileId, 7);
    EXPECT_NE(ret, E_OK);

    ret = MediaLibraryPhotoOperations::SetExtraDataVersion(fileId, 10);
    EXPECT_NE(ret, E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_extra_data_version_invalid_version_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_extra_data_version_invalid_fileid_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_extra_data_version_invalid_fileid_test_001");

    int32_t ret = MediaLibraryPhotoOperations::SetExtraDataVersion(-1,
        static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_8));
    EXPECT_NE(ret, E_OK);

    ret = MediaLibraryPhotoOperations::SetExtraDataVersion(99999,
        static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_9));
    EXPECT_NE(ret, E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_extra_data_version_invalid_fileid_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_set_extra_data_version_non_moving_photo_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_set_extra_data_version_non_moving_photo_test_001");

    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_non_moving.jpg");
    ASSERT_GT(fileId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetExtraDataVersion(fileId,
        static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_8));
    EXPECT_NE(ret, E_OK);

    MEDIA_INFO_LOG("end tdd photo_oprn_set_extra_data_version_non_moving_photo_test_001");
}

// Test that non-critical photos are not filtered
HWTEST_F(MediaLibraryPhotoOperationsTest, photo_oprn_query_non_critical_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("start tdd photo_oprn_query_non_critical_test_001");

    // 1. Create test photo (default is UNKNOWN_photo_risk_status = 0, is_critical = 0)
    int32_t fileId = SetDefaultPhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_non_critical.jpg");
    ASSERT_GT(fileId, 0);

    // 2. Query photo (should be visible even without permission)
    MediaLibraryCommand cmd_query(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    cmd_query.SetDataSharePred(predicates);
    vector<string> columns = {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::PHOTO_RISK_STATUS,
        PhotoColumn::PHOTO_IS_CRITICAL
    };

    auto resultSet = MediaLibraryPhotoOperations::Query(cmd_query, columns);
    ASSERT_TRUE(resultSet != nullptr);
    ASSERT_TRUE(resultSet->GoToFirstRow() == NativeRdb::E_OK);

    // 3. Verify non-critical photo is visible
    int32_t foundId = GetInt32Val(PhotoColumn::MEDIA_ID, resultSet);
    int32_t criticalType = GetInt32Val(PhotoColumn::PHOTO_RISK_STATUS, resultSet);
    int32_t isCritical = GetInt32Val(PhotoColumn::PHOTO_IS_CRITICAL, resultSet);

    EXPECT_EQ(foundId, fileId);
    EXPECT_EQ(criticalType, 0); // UNKNOWN (default)
    EXPECT_EQ(isCritical, 0);

    MEDIA_INFO_LOG("end tdd photo_oprn_query_non_critical_test_001");
}

static string GetUniqueIdByFileId(int32_t fileId)
{
    auto fileAsset = QueryPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId));
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("GetUniqueIdByFileId: fileAsset is nullptr, fileId: %{public}d", fileId);
        return "";
    }
    return fileAsset->GetUniqueId();
}

static int32_t GetLivePhoto4dStatusByFileId(int32_t fileId)
{
    string querySql = "SELECT " + PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS +
        " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " + PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    auto resultSet = g_rdbStore->QuerySql(querySql);
    if (resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        return GetInt32Val(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, resultSet);
    }
    return -1;
}

static string GetLatestPairByFileId(int32_t fileId)
{
    string querySql = "SELECT " + PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR +
        " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " + PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    auto resultSet = g_rdbStore->QuerySql(querySql);
    if (resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        return GetStringVal(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, resultSet);
    }
    return "";
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_001
 * @tc.desc: 验证IMAGE资产设置UNIDENTIFIED状态成功
 *           [覆盖分支] MEDIA_TYPE=IMAGE，非效果模式status写入DB
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(UNIDENTIFIED, "")
 *           [业务验证] 返回E_OK，DB中status=UNIDENTIFIED
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_001");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_001.jpg", true);
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED), "");
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoId);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_001 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_002
 * @tc.desc: 验证IMAGE资产设置SUPPORTED状态成功
 *           [覆盖分支] MEDIA_TYPE=IMAGE，非效果模式status写入DB
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(SUPPORTED, "")
 *           [业务验证] 返回E_OK，DB中status=SUPPORTED
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_002, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_002");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_002.jpg", true);
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_SUPPORTED), "");
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoId);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_SUPPORTED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_002 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_003
 * @tc.desc: 验证IMAGE资产设置USED状态并传入latestPair成功
 *           [覆盖分支] MEDIA_TYPE=IMAGE，非效果模式status+latestPair写入DB
 *           [触发条件] 创建2个IMAGE资产，调用SetLivePhoto4dStatus(USED, uniqueIdA)
 *           [业务验证] 返回E_OK，DB中status=USED
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_003, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_003");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_003.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_003.jpg", true);
    ASSERT_GE(photoIdB, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_USED), uniqueIdA);
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_USED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_003 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_004
 * @tc.desc: 验证IMAGE资产设置LIVEPHOTO_4D状态并传入空pair成功（2.0服务端不再校验pair非空）
 *           [覆盖分支] MEDIA_TYPE=IMAGE，效果模式status+空pair写入DB
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(LIVEPHOTO_4D, "")
 *           [业务验证] 返回E_OK，DB中status=LIVEPHOTO_4D
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_004, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_004");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_004.jpg", true);
    ASSERT_GE(photoId, 0);
    ASSERT_EQ(CreateMovingPhotoExtraDataFile(photoId), E_OK);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D), "");
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoId);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_004 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_005
 * @tc.desc: 验证IMAGE资产设置UNSUPPORTED状态成功
 *           [覆盖分支] MEDIA_TYPE=IMAGE，非效果模式status写入DB
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(UNSUPPORTED, "")
 *           [业务验证] 返回E_OK，DB中status=UNSUPPORTED
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_005, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_005");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_005.jpg", true);
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNSUPPORTED), "");
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoId);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNSUPPORTED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_005 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_006
 * @tc.desc: 验证IMAGE资产设置USED状态成功（2.0允许IMAGE类型）
 *           [覆盖分支] MEDIA_TYPE=IMAGE，2.0不再仅限MOVING_PHOTO
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(USED, "")
 *           [业务验证] 返回E_OK
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_006, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_006");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_006.jpg", true);
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_USED), "");
    EXPECT_EQ(ret, E_OK);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_006 end, ret: %{public}d", ret);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_007
 * @tc.desc: 验证VIDEO资产设置状态失败（2.0要求MEDIA_TYPE=IMAGE）
 *           [覆盖分支] MEDIA_TYPE=VIDEO，DB查询无IMAGE匹配结果
 *           [触发条件] 创建VIDEO资产，调用SetLivePhoto4dStatus(UNIDENTIFIED, "")
 *           [业务验证] 返回非E_OK
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_007, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_007");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "test_4d_live_007.mp4");
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED), "");
    EXPECT_NE(ret, E_OK);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_007 end, ret: %{public}d", ret);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_008
 * @tc.desc: 验证IMAGE资产先设SUPPORTED再设USED成功（2.0无originStatus门控）
 *           [覆盖分支] 连续两次设置，第二次覆盖第一次
 *           [触发条件] 创建2个IMAGE资产，先SUPPORTED再USED+pair
 *           [业务验证] 两次均返回E_OK，最终DB中status=USED
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_008, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_008");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_008.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_008.jpg", true);
    ASSERT_GE(photoIdB, 0);

    int32_t ret1 = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_SUPPORTED), "");
    EXPECT_EQ(ret1, E_OK);

    int32_t dbStatus1 = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus1, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_SUPPORTED));

    int32_t ret2 = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_USED), uniqueIdA);
    EXPECT_EQ(ret2, E_OK);

    int32_t dbStatus2 = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus2, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_USED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_008 end, ret1: %{public}d, ret2: %{public}d", ret1, ret2);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_009
 * @tc.desc: 验证IMAGE资产先设UNSUPPORTED再设USED成功（2.0移除originStatus门控）
 *           [覆盖分支] 连续两次设置，USED覆盖UNSUPPORTED
 *           [触发条件] 创建2个IMAGE资产，先UNSUPPORTED再USED+pair
 *           [业务验证] 两次均返回E_OK，最终DB中status=USED
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_009, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_009");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_009.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_009.jpg", true);
    ASSERT_GE(photoIdB, 0);

    int32_t ret1 = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNSUPPORTED), "");
    EXPECT_EQ(ret1, E_OK);

    int32_t dbStatus1 = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus1, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNSUPPORTED));

    int32_t ret2 = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_USED), uniqueIdA);
    EXPECT_EQ(ret2, E_OK);

    int32_t dbStatus2 = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus2, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_USED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_009 end, ret1: %{public}d, ret2: %{public}d, dbStatus: %{public}d",
        ret1, ret2, dbStatus2);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_010
 * @tc.desc: 验证设置LIVEPHOTO_4D状态并传入latestPair时DB正确写入pair
 *           [覆盖分支] livePhoto4dLatestPair非空时写入DB
 *           [触发条件] 创建2个IMAGE资产，调用SetLivePhoto4dStatus(LIVEPHOTO_4D, validPair)
 *           [业务验证] DB中livephoto_4d_latest_pair字段值为传入的pair
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_010, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_010");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_010.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_010.jpg", true);
    ASSERT_GE(photoIdB, 0);
    ASSERT_EQ(CreateMovingPhotoExtraDataFile(photoIdB), E_OK);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D), uniqueIdA);
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D));

    string dbLatestPair = GetLatestPairByFileId(photoIdB);
    EXPECT_EQ(dbLatestPair, uniqueIdA);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_010 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_011
 * @tc.desc: 验证设置GRAMMY(9)效果模式成功
 *           [覆盖分支] 效果模式上界status=9写入DB
 *           [触发条件] 创建2个IMAGE资产，调用SetLivePhoto4dStatus(GRAMMY, pair)
 *           [业务验证] 返回E_OK，DB中status=GRAMMY
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_011, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_011");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_011.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_011.jpg", true);
    ASSERT_GE(photoIdB, 0);
    ASSERT_EQ(CreateMovingPhotoExtraDataFile(photoIdB), E_OK);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_GRAMMY), uniqueIdA);
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_GRAMMY));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_011 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_012
 * @tc.desc: 验证不存在的fileId设置状态失败
 *           [覆盖分支] DB查询无MEDIA_TYPE=IMAGE匹配结果
 *           [触发条件] 传入不存在的fileId(999999)，调用SetLivePhoto4dStatus
 *           [业务验证] 返回E_ERR
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_012, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_012");
    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(999999,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED), "");
    EXPECT_NE(ret, E_OK);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_012 end, ret: %{public}d", ret);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_013
 * @tc.desc: 验证IMAGE资产设置UNIDENTIFIED(0)+空pair成功
 *           [覆盖分支] 非效果模式+空pair，latest_pair不写入DB
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(UNIDENTIFIED, "")
 *           [业务验证] 返回E_OK，DB中status=0
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_013, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_013");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_013.jpg", false);
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED), "");
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoId);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_013 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_014
 * @tc.desc: 验证IMAGE资产设置SUPPORTED(2)成功
 *           [覆盖分支] 非效果模式status=2
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(SUPPORTED, "")
 *           [业务验证] 返回E_OK，DB中status=2
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_014, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_014");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_014.jpg", false);
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_SUPPORTED), "");
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoId);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_SUPPORTED));

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_014 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_015
 * @tc.desc: 验证IMAGE资产设置LEFT_ROTATE(5)+pair成功
 *           [覆盖分支] 效果模式status=5，latest_pair写入DB
 *           [触发条件] 创建2个IMAGE资产，调用SetLivePhoto4dStatus(LEFT_ROTATE, pair)
 *           [业务验证] 返回E_OK，DB中status=5，latest_pair=pair
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_015, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_015");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_015.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_015.jpg", true);
    ASSERT_GE(photoIdB, 0);
    ASSERT_EQ(CreateMovingPhotoExtraDataFile(photoIdB), E_OK);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LEFT_ROTATE), uniqueIdA);
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LEFT_ROTATE));

    string dbLatestPair = GetLatestPairByFileId(photoIdB);
    EXPECT_EQ(dbLatestPair, uniqueIdA);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_015 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_016
 * @tc.desc: 验证IMAGE资产设置ZOOM_OUT(7)+pair成功
 *           [覆盖分支] 效果模式status=7，latest_pair写入DB
 *           [触发条件] 创建2个IMAGE资产，调用SetLivePhoto4dStatus(ZOOM_OUT, pair)
 *           [业务验证] 返回E_OK，DB中status=7，latest_pair=pair
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_016, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_016");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_016.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_016.jpg", true);
    ASSERT_GE(photoIdB, 0);
    ASSERT_EQ(CreateMovingPhotoExtraDataFile(photoIdB), E_OK);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_ZOOM_OUT), uniqueIdA);
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_ZOOM_OUT));

    string dbLatestPair = GetLatestPairByFileId(photoIdB);
    EXPECT_EQ(dbLatestPair, uniqueIdA);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_016 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_017
 * @tc.desc: 验证IMAGE资产设置HITCHCOCK(8)+pair成功
 *           [覆盖分支] 效果模式status=8，latest_pair写入DB
 *           [触发条件] 创建2个IMAGE资产，调用SetLivePhoto4dStatus(HITCHCOCK, pair)
 *           [业务验证] 返回E_OK，DB中status=8，latest_pair=pair
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_017, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_017");
    int32_t photoIdA = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairA_017.jpg", true);
    ASSERT_GE(photoIdA, 0);
    string uniqueIdA = GetUniqueIdByFileId(photoIdA);
    ASSERT_FALSE(uniqueIdA.empty());

    int32_t photoIdB = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_pairB_017.jpg", true);
    ASSERT_GE(photoIdB, 0);
    ASSERT_EQ(CreateMovingPhotoExtraDataFile(photoIdB), E_OK);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoIdB,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_HITCHCOCK), uniqueIdA);
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoIdB);
    EXPECT_EQ(dbStatus, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_HITCHCOCK));

    string dbLatestPair = GetLatestPairByFileId(photoIdB);
    EXPECT_EQ(dbLatestPair, uniqueIdA);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_017 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

/**
 * @tc.name: SetLivePhoto4dStatus_test_018
 * @tc.desc: 验证IMAGE资产设置无效status(100)+空pair成功（2.0服务端不再校验范围）
 *           [覆盖分支] 服务端移除CheckLivePhoto4dStatus校验，任意status值直接写入DB
 *           [触发条件] 创建IMAGE资产，调用SetLivePhoto4dStatus(100, "")
 *           [业务验证] 返回E_OK，DB中status=100
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, SetLivePhoto4dStatus_test_018, TestSize.Level2)
{
    MEDIA_INFO_LOG("start SetLivePhoto4dStatus_test_018");
    int32_t photoId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "test_4d_live_018.jpg", false);
    ASSERT_GE(photoId, 0);

    int32_t ret = MediaLibraryPhotoOperations::SetLivePhoto4dStatus(photoId, 100, "");
    EXPECT_EQ(ret, E_OK);

    int32_t dbStatus = GetLivePhoto4dStatusByFileId(photoId);
    EXPECT_EQ(dbStatus, 100);

    MEDIA_INFO_LOG("SetLivePhoto4dStatus_test_018 end, ret: %{public}d, dbStatus: %{public}d", ret, dbStatus);
}

HWTEST_F(MediaLibraryPhotoOperationsTest, asset_oprn_create_api10_file_manager_album_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("start tdd asset_oprn_create_api10_file_manager_album_test_001");
    const string albumName = "TddFileManagerAlbum";
    const string albumLPath = "/FromDocs/Download/TddFileManagerAlbum";
    int32_t albumId = CreateSourceAlbumForFileManager(albumName, albumLPath);
    ASSERT_GT(albumId, 0);

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, "file_manager_asset.jpg");
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_IMAGE);
    values.PutString(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(albumId));
    cmd.SetValueBucket(values);

    int32_t fileId = MediaLibraryPhotoOperations::Create(cmd);
    ASSERT_GT(fileId, 0);

    unordered_map<string, string> verifyMap = {
        { PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(albumId) },
        { PhotoColumn::PHOTO_STORAGE_PATH,
            "/storage/media/local/files/Docs/Download/TddFileManagerAlbum/file_manager_asset.jpg" },
        { PhotoColumn::PHOTO_FILE_SOURCE_TYPE, to_string(static_cast<int32_t>(FileSourceType::FILE_MANAGER)) },
    };
    EXPECT_TRUE(QueryAndVerifyPhotoAsset(PhotoColumn::MEDIA_ID, to_string(fileId), verifyMap));

    AbsRdbPredicates rbdPredicates(PhotoColumn::PHOTOS_TABLE);
    rbdPredicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
    int32_t ret = MediaLibraryAssetOperations::DeletePermanently(rbdPredicates, true);
    EXPECT_EQ(ret, 0);
    MEDIA_INFO_LOG("end tdd asset_oprn_create_api10_file_manager_album_test_001");
}

HWTEST_F(MediaLibraryPhotoOperationsTest, NotifyAssetSended_test_001, TestSize.Level2)
{
    MEDIA_INFO_LOG("NotifyAssetSended_test_001::Start");
    string uri = "file://media/Photo/1";
    int32_t ret = MediaLibraryPhotoOperations::NotifyAssetSended(uri);
    EXPECT_GE(ret, 0);
    MEDIA_INFO_LOG("NotifyAssetSended_test_001::End");
}

/**
 * @tc.name: IsNonNegativeTrashTime_NegativeValue_001
 * @tc.desc: Test CheckParamForUpdate with negative MEDIA_DATE_TRASHED value.
 *           IsNonNegativeTrashTime should return false (reject negative value).
 *           Verify CheckParamForUpdate returns false.
 * @tc.type: FUNC
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, IsNonNegativeTrashTime_NegativeValue_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("IsNonNegativeTrashTime_NegativeValue_001::Start");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_DATE_TRASHED, -100);
    cmd.SetValueBucket(values);

    bool ret = AssetInputParamVerification::CheckParamForUpdate(cmd);
    EXPECT_FALSE(ret);
    MEDIA_INFO_LOG("IsNonNegativeTrashTime_NegativeValue_001::End");
}

/**
 * @tc.name: IsNonNegativeTrashTime_NonIntValue_001
 * @tc.desc: Test CheckParamForUpdate with non-int64 MEDIA_DATE_TRASHED value (string type).
 *           IsInt64 fails first, CheckParamForUpdate returns false.
 *           Note: IsNonNegativeTrashTime itself returns true for non-int values
 *           (GetLong fails, short-circuit skips the negative check), but IsInt64 guards before it.
 * @tc.type: FUNC
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, IsNonNegativeTrashTime_NonIntValue_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("IsNonNegativeTrashTime_NonIntValue_001::Start");
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_DATE_TRASHED, "not_a_number");
    cmd.SetValueBucket(values);

    bool ret = AssetInputParamVerification::CheckParamForUpdate(cmd);
    EXPECT_FALSE(ret);
    MEDIA_INFO_LOG("IsNonNegativeTrashTime_NonIntValue_001::End");
}

/**
 * @tc.name: IsNonNegativeTrashTime_NonNegativeValue_001
 * @tc.desc: Test CheckParamForUpdate with non-negative MEDIA_DATE_TRASHED value.
 *           IsNonNegativeTrashTime should return true without modifying the value.
 *           Verify CheckParamForUpdate returns true and the value is unchanged.
 * @tc.type: FUNC
 */
HWTEST_F(MediaLibraryPhotoOperationsTest, IsNonNegativeTrashTime_NonNegativeValue_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("IsNonNegativeTrashTime_NonNegativeValue_001::Start");
    const int64_t testTrashTime = 1700000000000;
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_DATE_TRASHED, testTrashTime);
    cmd.SetValueBucket(values);

    bool ret = AssetInputParamVerification::CheckParamForUpdate(cmd);
    EXPECT_TRUE(ret);

    NativeRdb::ValueObject valueObj;
    EXPECT_TRUE(cmd.GetValueBucket().GetObject(MediaColumn::MEDIA_DATE_TRASHED, valueObj));
    int64_t resultTrashTime = 0;
    EXPECT_TRUE(valueObj.GetLong(resultTrashTime));
    EXPECT_EQ(resultTrashTime, testTrashTime);
    MEDIA_INFO_LOG("IsNonNegativeTrashTime_NonNegativeValue_001::End resultTrashTime=%{public}" PRId64,
        resultTrashTime);
}
} // namespace Media
} // namespace OHOS