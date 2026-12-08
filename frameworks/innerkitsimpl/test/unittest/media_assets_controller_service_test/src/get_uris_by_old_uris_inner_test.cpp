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

#define MLOG_TAG "GetUrisByOldUrisInnerTest"

#include "get_uris_by_old_uris_inner_test.h"

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "get_uris_by_old_uris_inner_vo.h"
#include "media_assets_controller_service.h"
#include "media_column.h"
#include "media_log.h"
#include "media_old_photos_column.h"
#include "media_resp_vo.h"
#include "medialibrary_errno.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "message_parcel.h"
#include "values_bucket.h"

namespace OHOS::Media {
using namespace std;
using namespace testing::ext;
using namespace OHOS::NativeRdb;

static shared_ptr<MediaLibraryRdbStore> g_oldUrisRdbStore;

static constexpr int64_t TEST_OLD_URI_PHOTO_SIZE = 175258;
static constexpr int64_t TEST_OLD_URI_DATE_ADDED = 1501924205218;

static void ClearOldUriTables()
{
    if (g_oldUrisRdbStore == nullptr) {
        return;
    }
    (void)g_oldUrisRdbStore->ExecuteSql("DELETE FROM " + TabOldPhotosColumn::OLD_PHOTOS_TABLE);
    (void)g_oldUrisRdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE);
}

static int32_t InsertOldUriPhotoRecord(const std::string &displayName, const std::string &data)
{
    NativeRdb::ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_FILE_PATH, data);
    values.PutLong(MediaColumn::MEDIA_SIZE, TEST_OLD_URI_PHOTO_SIZE);
    values.PutString(MediaColumn::MEDIA_NAME, displayName);
    values.PutInt(MediaColumn::MEDIA_TYPE, 1);
    values.PutLong(MediaColumn::MEDIA_DATE_ADDED, TEST_OLD_URI_DATE_ADDED);

    int64_t outRowId = -1;
    int32_t ret = g_oldUrisRdbStore->Insert(outRowId, PhotoColumn::PHOTOS_TABLE, values);
    if (ret != NativeRdb::E_OK || outRowId <= 0) {
        MEDIA_ERR_LOG("InsertOldUriPhotoRecord failed, ret=%{public}d, outRowId=%{public}lld",
            ret, static_cast<long long>(outRowId));
        return -1;
    }
    return static_cast<int32_t>(outRowId);
}

static bool InsertOldUriMapping(int32_t newFileId, const std::string &data,
    int32_t oldFileId, const std::string &oldData)
{
    NativeRdb::ValuesBucket values;
    values.PutInt(TabOldPhotosColumn::MEDIA_ID, newFileId);
    values.PutString(TabOldPhotosColumn::MEDIA_FILE_PATH, data);
    values.PutInt(TabOldPhotosColumn::MEDIA_OLD_ID, oldFileId);
    values.PutString(TabOldPhotosColumn::MEDIA_OLD_FILE_PATH, oldData);

    int64_t outRowId = -1;
    int32_t ret = g_oldUrisRdbStore->Insert(outRowId, TabOldPhotosColumn::OLD_PHOTOS_TABLE, values);
    if (ret != NativeRdb::E_OK || outRowId <= 0) {
        MEDIA_ERR_LOG("InsertOldUriMapping failed, ret=%{public}d, outRowId=%{public}lld",
            ret, static_cast<long long>(outRowId));
        return false;
    }
    return true;
}

void GetUrisByOldUrisInnerTest::SetUpTestCase(void)
{
    MediaLibraryUnitTestUtils::Init();
    g_oldUrisRdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_oldUrisRdbStore == nullptr) {
        MEDIA_ERR_LOG("SetUpTestCase failed, can not get g_oldUrisRdbStore");
        exit(1);
    }
    ClearOldUriTables();
    MEDIA_INFO_LOG("SetUpTestCase");
}

void GetUrisByOldUrisInnerTest::TearDownTestCase(void)
{
    ClearOldUriTables();
    g_oldUrisRdbStore.reset();
    MEDIA_INFO_LOG("TearDownTestCase");
    std::this_thread::sleep_for(std::chrono::seconds(1));
}

void GetUrisByOldUrisInnerTest::SetUp()
{
    ClearOldUriTables();
}

void GetUrisByOldUrisInnerTest::TearDown()
{
    ClearOldUriTables();
}

// In-process dispatch through MediaAssetsControllerService, same pattern as
// GetClonedAssetUrisInnerTest: reqBody -> MessageParcel -> controller ->
// MediaAssetsService singleton (real DB, no mock).
static int32_t CallGetUrisByOldUris(const std::vector<std::string> &uris,
    GetUrisByOldUrisInnerRespBody &respBody)
{
    MessageParcel data;
    MessageParcel reply;
    GetUrisByOldUrisInnerReqBody reqBody;
    reqBody.uris = uris;
    if (!reqBody.Marshalling(data)) {
        return E_FAIL;
    }

    MediaAssetsControllerService service;
    int32_t ret = service.GetUrisByOldUrisInner(data, reply);
    if (ret != E_OK) {
        return ret;
    }

    IPC::MediaRespVo<GetUrisByOldUrisInnerRespBody> resp;
    if (!resp.Unmarshalling(reply)) {
        return E_FAIL;
    }
    respBody = resp.GetBody();
    return resp.GetErrCode();
}

// Guard for the SELECT column-qualifier fix in MediaAssetsService::GetUrisByOldUrisInner:
// Photos and tab_old_photos both own file_id/data columns, so bare column names make
// the join query fail with "ambiguous column name" and the caller gets an empty
// old-uri->new-uri mapping. Every mapping case below asserts E_OK plus per-column
// values, which fails if the SELECT columns regress to bare names.
HWTEST_F(GetUrisByOldUrisInnerTest, GetUrisByOldUrisInner_OldIdUri_ReturnsQualifiedColumnMapping,
    TestSize.Level0)
{
    const std::string displayName = "old_uri_guard.jpg";
    const std::string photoData = "/storage/cloud/files/Photo/1/" + displayName;
    int32_t newFileId = InsertOldUriPhotoRecord(displayName, photoData);
    ASSERT_GT(newFileId, 0);
    int32_t oldFileId = newFileId + 810000;
    const std::string oldData = "/storage/emulated/legacy/Photo/" + std::to_string(oldFileId) + ".jpg";
    ASSERT_TRUE(InsertOldUriMapping(newFileId, photoData, oldFileId, oldData));

    GetUrisByOldUrisInnerRespBody respBody;
    int32_t ret = CallGetUrisByOldUris(
        { "file://media/Photo/" + std::to_string(oldFileId) + "/" + std::to_string(oldFileId) }, respBody);

    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(respBody.fileIds.size(), 1U);
    ASSERT_EQ(respBody.datas.size(), 1U);
    ASSERT_EQ(respBody.displayNames.size(), 1U);
    ASSERT_EQ(respBody.oldFileIds.size(), 1U);
    ASSERT_EQ(respBody.oldDatas.size(), 1U);
    EXPECT_EQ(respBody.fileIds[0], newFileId);
    EXPECT_STREQ(respBody.datas[0].c_str(), photoData.c_str());
    EXPECT_STREQ(respBody.displayNames[0].c_str(), displayName.c_str());
    EXPECT_EQ(respBody.oldFileIds[0], oldFileId);
    EXPECT_STREQ(respBody.oldDatas[0].c_str(), oldData.c_str());
}

HWTEST_F(GetUrisByOldUrisInnerTest, GetUrisByOldUrisInner_DigitOldId_ReturnsQualifiedColumnMapping,
    TestSize.Level0)
{
    const std::string displayName = "old_uri_digit.jpg";
    const std::string photoData = "/storage/cloud/files/Photo/1/" + displayName;
    int32_t newFileId = InsertOldUriPhotoRecord(displayName, photoData);
    ASSERT_GT(newFileId, 0);
    int32_t oldFileId = newFileId + 820000;
    const std::string oldData = "legacy_data_" + std::to_string(oldFileId);
    ASSERT_TRUE(InsertOldUriMapping(newFileId, photoData, oldFileId, oldData));

    GetUrisByOldUrisInnerRespBody respBody;
    int32_t ret = CallGetUrisByOldUris({ std::to_string(oldFileId) }, respBody);

    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(respBody.fileIds.size(), 1U);
    ASSERT_EQ(respBody.datas.size(), 1U);
    ASSERT_EQ(respBody.displayNames.size(), 1U);
    ASSERT_EQ(respBody.oldFileIds.size(), 1U);
    ASSERT_EQ(respBody.oldDatas.size(), 1U);
    EXPECT_EQ(respBody.fileIds[0], newFileId);
    EXPECT_EQ(respBody.oldFileIds[0], oldFileId);
    EXPECT_STREQ(respBody.datas[0].c_str(), photoData.c_str());
    EXPECT_STREQ(respBody.displayNames[0].c_str(), displayName.c_str());
    EXPECT_STREQ(respBody.oldDatas[0].c_str(), oldData.c_str());
}

HWTEST_F(GetUrisByOldUrisInnerTest, GetUrisByOldUrisInner_OldPathUri_ReturnsQualifiedColumnMapping,
    TestSize.Level0)
{
    const std::string displayName = "old_uri_path.jpg";
    const std::string photoData = "/storage/cloud/files/Photo/1/" + displayName;
    int32_t newFileId = InsertOldUriPhotoRecord(displayName, photoData);
    ASSERT_GT(newFileId, 0);
    int32_t oldFileId = newFileId + 830000;
    const std::string oldData = "/storage/emulated/legacy/Photo/" + std::to_string(oldFileId) + ".jpg";
    ASSERT_TRUE(InsertOldUriMapping(newFileId, photoData, oldFileId, oldData));

    GetUrisByOldUrisInnerRespBody respBody;
    int32_t ret = CallGetUrisByOldUris({ oldData }, respBody);

    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(respBody.fileIds.size(), 1U);
    ASSERT_EQ(respBody.datas.size(), 1U);
    ASSERT_EQ(respBody.displayNames.size(), 1U);
    ASSERT_EQ(respBody.oldFileIds.size(), 1U);
    ASSERT_EQ(respBody.oldDatas.size(), 1U);
    EXPECT_EQ(respBody.fileIds[0], newFileId);
    EXPECT_EQ(respBody.oldFileIds[0], oldFileId);
    EXPECT_STREQ(respBody.datas[0].c_str(), photoData.c_str());
    EXPECT_STREQ(respBody.displayNames[0].c_str(), displayName.c_str());
    EXPECT_STREQ(respBody.oldDatas[0].c_str(), oldData.c_str());
}

HWTEST_F(GetUrisByOldUrisInnerTest, GetUrisByOldUrisInner_TwoMappings_ReturnsAllColumnsAligned,
    TestSize.Level0)
{
    const std::string displayName1 = "old_uri_pair_1.jpg";
    const std::string photoData1 = "/storage/cloud/files/Photo/1/" + displayName1;
    int32_t newFileId1 = InsertOldUriPhotoRecord(displayName1, photoData1);
    ASSERT_GT(newFileId1, 0);
    int32_t oldFileId1 = newFileId1 + 840000;
    const std::string oldData1 = "legacy_old_data_" + std::to_string(oldFileId1);
    ASSERT_TRUE(InsertOldUriMapping(newFileId1, photoData1, oldFileId1, oldData1));

    const std::string displayName2 = "old_uri_pair_2.jpg";
    const std::string photoData2 = "/storage/cloud/files/Photo/1/" + displayName2;
    int32_t newFileId2 = InsertOldUriPhotoRecord(displayName2, photoData2);
    ASSERT_GT(newFileId2, 0);
    int32_t oldFileId2 = newFileId2 + 850000;
    const std::string oldData2 = "legacy_old_data_" + std::to_string(oldFileId2);
    ASSERT_TRUE(InsertOldUriMapping(newFileId2, photoData2, oldFileId2, oldData2));

    GetUrisByOldUrisInnerRespBody respBody;
    int32_t ret = CallGetUrisByOldUris(
        { "file://media/Photo/" + std::to_string(oldFileId1) + "/" + std::to_string(oldFileId1),
          "file://media/Photo/" + std::to_string(oldFileId2) + "/" + std::to_string(oldFileId2) },
        respBody);

    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(respBody.fileIds.size(), 2U);
    ASSERT_EQ(respBody.datas.size(), 2U);
    ASSERT_EQ(respBody.displayNames.size(), 2U);
    ASSERT_EQ(respBody.oldFileIds.size(), 2U);
    ASSERT_EQ(respBody.oldDatas.size(), 2U);
    // Row order is not guaranteed by the OR predicate, locate rows by oldFileId.
    size_t idx1 = (respBody.oldFileIds[0] == oldFileId1) ? 0 : 1;
    size_t idx2 = (idx1 == 0) ? 1 : 0;
    EXPECT_EQ(respBody.fileIds[idx1], newFileId1);
    EXPECT_STREQ(respBody.datas[idx1].c_str(), photoData1.c_str());
    EXPECT_STREQ(respBody.displayNames[idx1].c_str(), displayName1.c_str());
    EXPECT_STREQ(respBody.oldDatas[idx1].c_str(), oldData1.c_str());
    EXPECT_EQ(respBody.fileIds[idx2], newFileId2);
    EXPECT_STREQ(respBody.datas[idx2].c_str(), photoData2.c_str());
    EXPECT_STREQ(respBody.displayNames[idx2].c_str(), displayName2.c_str());
    EXPECT_STREQ(respBody.oldDatas[idx2].c_str(), oldData2.c_str());
}

HWTEST_F(GetUrisByOldUrisInnerTest, GetUrisByOldUrisInner_NoMatch_ReturnsEmptyMapping,
    TestSize.Level1)
{
    const std::string displayName = "old_uri_nomatch.jpg";
    const std::string photoData = "/storage/cloud/files/Photo/1/" + displayName;
    // Only a Photos row exists; no tab_old_photos mapping, query must succeed with no rows.
    int32_t newFileId = InsertOldUriPhotoRecord(displayName, photoData);
    ASSERT_GT(newFileId, 0);
    int32_t absentOldFileId = newFileId + 860000;

    GetUrisByOldUrisInnerRespBody respBody;
    int32_t ret = CallGetUrisByOldUris(
        { "file://media/Photo/" + std::to_string(absentOldFileId) + "/" +
            std::to_string(absentOldFileId) }, respBody);

    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(respBody.fileIds.size(), 0U);
    EXPECT_EQ(respBody.datas.size(), 0U);
    EXPECT_EQ(respBody.displayNames.size(), 0U);
    EXPECT_EQ(respBody.oldFileIds.size(), 0U);
    EXPECT_EQ(respBody.oldDatas.size(), 0U);
}

HWTEST_F(GetUrisByOldUrisInnerTest, GetUrisByOldUrisInner_InvalidUris_ReturnsErr,
    TestSize.Level1)
{
    // Matches no uri form in BuildPredicates: no "//media", no "/storage/emulated", not digits-only.
    GetUrisByOldUrisInnerRespBody respBody;
    int32_t ret = CallGetUrisByOldUris({ "not-a-valid-old-uri" }, respBody);
    EXPECT_EQ(ret, E_ERR);
    EXPECT_EQ(respBody.fileIds.size(), 0U);
    EXPECT_EQ(respBody.oldFileIds.size(), 0U);
}
} // namespace OHOS::Media
