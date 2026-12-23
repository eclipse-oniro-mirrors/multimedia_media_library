/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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

#define MLOG_TAG "MediaAssetsControllerServiceTest"

#include "inner_get_result_set_from_db_test.h"

#include <string>
#include <vector>

#define private public
#define protected public
#include "media_assets_controller_service.h"
#undef private
#undef protected

#include "get_result_set_from_db_vo.h"
#include "user_define_ipc_client.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unittest_utils.h"
#include "medialibrary_unistore_manager.h"
#include "result_set_utils.h"
#include "media_file_uri.h"
#include "medialibrary_errno.h"

namespace OHOS::Media {
using namespace std;
using namespace testing::ext;
using namespace OHOS::NativeRdb;
using namespace IPC;

static shared_ptr<MediaLibraryRdbStore> g_rdbStore;
static constexpr int32_t SLEEP_SECONDS = 1;

static int32_t ClearTable(const string &table)
{
    RdbPredicates predicates(table);

    int32_t rows = 0;
    int32_t err = g_rdbStore->Delete(rows, predicates);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to clear album table, err: %{public}d", err);
        return E_HAS_DB_ERROR;
    }
    return E_OK;
}

void GetResultSetFromDbTest::SetUpTestCase(void)
{
    MediaLibraryUnitTestUtils::Init();
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start MediaLibraryPhotoOperationsTest failed, can not get g_rdbStore");
        exit(1);
    }
    ClearTable(PhotoColumn::PHOTOS_TABLE);
    MEDIA_INFO_LOG("SetUpTestCase");
}

void GetResultSetFromDbTest::TearDownTestCase(void)
{
    ClearTable(PhotoColumn::PHOTOS_TABLE);
    MEDIA_INFO_LOG("TearDownTestCase");
    std::this_thread::sleep_for(std::chrono::seconds(SLEEP_SECONDS));
}

void GetResultSetFromDbTest::SetUp()
{
    MEDIA_INFO_LOG("SetUp");
}

void GetResultSetFromDbTest::TearDown(void)
{
    MEDIA_INFO_LOG("TearDown");
}

static const string SQL_INSERT_PHOTO = "INSERT INTO " + PhotoColumn::PHOTOS_TABLE + "(" +
    MediaColumn::MEDIA_FILE_PATH + ", " + MediaColumn::MEDIA_SIZE + ", " + MediaColumn::MEDIA_TITLE + ", " +
    MediaColumn::MEDIA_NAME + ", " + MediaColumn::MEDIA_TYPE + ", " + MediaColumn::MEDIA_OWNER_PACKAGE + ", " +
    MediaColumn::MEDIA_PACKAGE_NAME + ", " + MediaColumn::MEDIA_DATE_ADDED + ", "  +
    MediaColumn::MEDIA_DATE_MODIFIED + ", " + MediaColumn::MEDIA_DATE_TAKEN + ", " +
    MediaColumn::MEDIA_DURATION + ", " + MediaColumn::MEDIA_IS_FAV + ", " + MediaColumn::MEDIA_HIDDEN +", " +
    PhotoColumn::PHOTO_HEIGHT + ", " + PhotoColumn::PHOTO_WIDTH + ", " + PhotoColumn::PHOTO_EDIT_TIME + ", " +
    PhotoColumn::PHOTO_SUBTYPE + ", " + PhotoColumn::PHOTO_SHOOTING_MODE + ")";

static void InsertMovingAssetIntoPhotosTable(const string& data, const string& title)
{
    // data, size, title, display_name, media_type,
    // owner_package, package_name, date_added, date_modified, date_taken, duration, is_favorite, hidden
    // height, width, edit_time, subtype, shooting_mode
    g_rdbStore->ExecuteSql(SQL_INSERT_PHOTO + "VALUES ('" + data + "', 175258, '" + title + "', '" +
        title + ".jpg', 1, 'com.ohos.camera', '相机', 1748423617814, 1748424146785, 1748423617706, " +
        "0, 0, 0, 1280, 960, 0, 3, '1' )"); // cam, pic, subtype = 3(PhotoSubType::MOVING_PHOTO)
}

static shared_ptr<NativeRdb::ResultSet> QueryAsset(const string& displayName, const vector<string>& columns)
{
    RdbPredicates rdbPredicates(PhotoColumn::PHOTOS_TABLE);
    rdbPredicates.EqualTo(MediaColumn::MEDIA_NAME, displayName);
    auto resultSet = MediaLibraryRdbStore::Query(rdbPredicates, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get file asset");
        return nullptr;
    }
    return resultSet;
}

static std::shared_ptr<DataShare::DataShareResultSet> GetResultSetFromDb(string columnName, const string &value,
    vector<string> &columns)
{
    GetResultSetFromDbReqBody reqBody;
    reqBody.columnName = columnName;
    reqBody.value = value;
    reqBody.columns = columns;

    MessageParcel data;
    if (reqBody.Marshalling(data) != true) {
        MEDIA_ERR_LOG("reqBody.Marshalling failed");
        return nullptr;
    }

    MessageParcel reply;
    auto service = make_shared<MediaAssetsControllerService>();
    service->GetResultSetFromDb(data, reply);

    IPC::MediaRespVo<GetResultSetFromDbRespBody> resp;
    if (resp.Unmarshalling(reply) != true) {
        MEDIA_ERR_LOG("resp.Unmarshalling failed");
        return nullptr;
    }

    return resp.GetBody().resultSet;
}

static int32_t GetResultSetFromDbErrCode(string columnName, const string &value, vector<string> &columns)
{
    GetResultSetFromDbReqBody reqBody;
    reqBody.columnName = columnName;
    reqBody.value = value;
    reqBody.columns = columns;

    MessageParcel data;
    if (reqBody.Marshalling(data) != true) {
        MEDIA_ERR_LOG("reqBody.Marshalling failed");
        return E_FAIL;
    }

    MessageParcel reply;
    auto service = make_shared<MediaAssetsControllerService>();
    service->GetResultSetFromDb(data, reply);

    IPC::MediaRespVo<GetResultSetFromDbRespBody> resp;
    if (resp.Unmarshalling(reply) != true) {
        MEDIA_ERR_LOG("resp.Unmarshalling failed");
        return E_FAIL;
    }
    return resp.GetErrCode();
}

HWTEST_F(GetResultSetFromDbTest, GetResultSetFromDbTest_Test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start GetResultSetFromDbTest_Test_001");
    // Accept path: a whitelisted column proceeds to the DB query and returns a non-null result set.
    string columnName = "file_id";
    string value = "1";
    vector<string> columns;
    std::shared_ptr<DataShare::DataShareResultSet> ptr = GetResultSetFromDb(columnName, value, columns);
    EXPECT_NE(ptr, nullptr);

    // Rejection path: non-whitelisted column names are blocked by the where-clause gate.
    string columnName2 = "MEDIA_DATA_DB_URI";
    string value2 = "test";
    int32_t errCode = GetResultSetFromDbErrCode(columnName2, value2, columns);
    EXPECT_EQ(errCode, E_INVALID_VALUES);

    string columnName3 = "file_id_test";
    string value3 = "test";
    errCode = GetResultSetFromDbErrCode(columnName3, value3, columns);
    EXPECT_EQ(errCode, E_INVALID_VALUES);
    MEDIA_INFO_LOG("end GetResultSetFromDbTest_Test_001");
}

HWTEST_F(GetResultSetFromDbTest, GetResultSetFromDbTest_Test_002, TestSize.Level0)
{
    MEDIA_INFO_LOG("Start GetResultSetFromDbTest_Test_002");
    MessageParcel data;
    MessageParcel reply;
    auto service = make_shared<MediaAssetsControllerService>();
    service->GetResultSetFromDb(data, reply);

    IPC::MediaRespVo<GetResultSetFromDbRespBody> resp;
    ASSERT_EQ(resp.Unmarshalling(reply), true);
    ASSERT_LT(resp.GetErrCode(), 0);
    MEDIA_INFO_LOG("end GetResultSetFromDbTest_Test_002");
}

HWTEST_F(GetResultSetFromDbTest, GetResultSetFromDbTest_Test_003, TestSize.Level0)
{
    // CVE-1 (trash bypass): columnName = "date_trashed > 0 OR 1" makes the hardcoded
    // is_trash filter ineffective and returns trashed assets. The where-clause gate must
    // reject it with E_INVALID_VALUES.
    MEDIA_INFO_LOG("Start GetResultSetFromDbTest_Test_003");
    string columnName = "date_trashed > 0 OR 1";
    string value = "0";
    vector<string> columns;
    int32_t errCode = GetResultSetFromDbErrCode(columnName, value, columns);
    EXPECT_EQ(errCode, E_INVALID_VALUES);
    MEDIA_INFO_LOG("end GetResultSetFromDbTest_Test_003");
}

HWTEST_F(GetResultSetFromDbTest, GetResultSetFromDbTest_Test_004, TestSize.Level0)
{
    // CVE-2 (boolean blind SQL injection): columnName embeds a subquery against
    // sqlite_master, allowing arbitrary subqueries in the WHERE clause. The where-clause
    // gate must reject it with E_INVALID_VALUES.
    MEDIA_INFO_LOG("Start GetResultSetFromDbTest_Test_004");
    string columnName = "file_id < 0 OR (SELECT count(*) FROM sqlite_master) > 0 OR 1";
    string value = "1";
    vector<string> columns;
    int32_t errCode = GetResultSetFromDbErrCode(columnName, value, columns);
    EXPECT_EQ(errCode, E_INVALID_VALUES);
    MEDIA_INFO_LOG("end GetResultSetFromDbTest_Test_004");
}
}  // namespace OHOS::Media