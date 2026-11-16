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
 
#define MLOG_TAG "MediaAlbumsControllerServiceTest"
 
#include "get_highlight_album_info_test.h"
 
#include <set>
#include <string>
#include <utility>
#include <vector>
 
#define private public
#define protected public
#include "datashare_result_set.h"
#include "media_albums_controller_service.h"
#include "media_assets_service.h"
#include "rdb_utils.h"
#include "media_analysis_data_controller_service.h"
#undef private
#undef protected
 
#include "user_define_ipc_client.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unittest_utils.h"
#include "medialibrary_unistore_manager.h"
#include "result_set_utils.h"
#include "get_highlight_album_info_vo.h"
#include "get_highlight_albums_vo.h"
#include "media_file_utils.h"
#include "query_result_vo.h"
#include "photo_album_column.h"
#include "story_album_column.h"
#include "story_cover_info_column.h"
#include "story_db_sqls.h"
#include "vision_album_column.h"
#include "vision_db_sqls_more.h"
 
namespace OHOS::Media {
using namespace std;
using namespace testing::ext;
using namespace OHOS::NativeRdb;
 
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
 
void GetHightlightAlbumInfoTest::SetUpTestCase(void)
{
    MediaLibraryUnitTestUtils::Init();
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start GetHightlightAlbumInfoTest failed, can not get g_rdbStore");
        exit(1);
    }
    ASSERT_TRUE(MediaLibraryUnitTestUtils::CreateTestTables(g_rdbStore, {
        CREATE_ANALYSIS_ALBUM_FOR_ONCREATE,
        CREATE_HIGHLIGHT_ALBUM_TABLE,
        CREATE_HIGHLIGHT_COVER_INFO_TABLE,
    }));
    MEDIA_INFO_LOG("SetUpTestCase");
}
 
void GetHightlightAlbumInfoTest::TearDownTestCase(void)
{
    MEDIA_INFO_LOG("TearDownTestCase");
    std::this_thread::sleep_for(std::chrono::seconds(SLEEP_SECONDS));
}
 
void GetHightlightAlbumInfoTest::SetUp()
{
    MEDIA_INFO_LOG("SetUp");
}
 
void GetHightlightAlbumInfoTest::TearDown(void)
{
    MEDIA_INFO_LOG("TearDown");
}
 
HWTEST_F(GetHightlightAlbumInfoTest, GetHightlightAlbumInfoTest_Test_001, TestSize.Level0)
{
    GetHighlightAlbumReqBody reqBody;
    reqBody.highlightAlbumInfoType = PLAY_INFO;
    MessageParcel data;
    MessageParcel reply;
    reqBody.Marshalling(data);

    auto service = make_shared<AnalysisData::MediaAnalysisDataControllerService>();
    service->GetHighlightAlbumInfo(data, reply);
    IPC::MediaRespVo<QueryResultRespBody> resp;
    bool isValid = resp.Unmarshalling(reply);
    ASSERT_EQ(isValid, true);
    EXPECT_EQ(resp.GetErrCode(), E_ERR);
    EXPECT_EQ(resp.GetBody().resultSet, nullptr);
}
 
HWTEST_F(GetHightlightAlbumInfoTest, ParseHighlightAlbumUri_AcceptsPositiveDecimalId, TestSize.Level0)
{
    const string &prefix = PhotoAlbumColumns::ANALYSIS_ALBUM_URI_PREFIX;
    const vector<pair<string, int32_t>> cases = {
        {prefix + "1", 1},
        {prefix + "2147483647", INT32_MAX},
        {prefix + "007", 7},
    };
    for (const auto &[uri, expected] : cases) {
        int32_t albumId = 0;
        EXPECT_TRUE(MediaFileUtils::ParseHighlightAlbumUri(uri, albumId)) << uri;
        EXPECT_EQ(albumId, expected) << uri;
    }
}

HWTEST_F(GetHightlightAlbumInfoTest, ParseHighlightAlbumUri_RejectsMalformedUri, TestSize.Level0)
{
    const string &prefix = PhotoAlbumColumns::ANALYSIS_ALBUM_URI_PREFIX;
    string withNul = prefix + "1";
    withNul.push_back('\0');
    withNul += "2";
    const vector<string> cases = {
        "", prefix, prefix.substr(0, prefix.size() - 1) + "1", "file://media/Album/1",
        "FILE://media/AnalysisAlbum/1", " " + prefix + "1", prefix + "0", prefix + "00",
        prefix + "-1", prefix + "+1", prefix + "1.0", prefix + "1e2", prefix + "0x1", prefix + " 1",
        prefix + "1 ", prefix + "1/2", prefix + "1/", prefix + "1?a=b", prefix + "1#x",
        prefix + "2147483648", prefix + "99999999999999999999", withNul,
    };
    for (const auto &uri : cases) {
        int32_t albumId = 0;
        EXPECT_FALSE(MediaFileUtils::ParseHighlightAlbumUri(uri, albumId)) << uri;
    }
}

static void ExpectTypedCoverValues(NativeRdb::ResultSet &result, const string &largeText)
{
    constexpr int32_t COVER_COLUMN_INDEX = 2;
    constexpr int32_t BLOB_COLUMN_INDEX = 3;
    constexpr int32_t NULL_COLUMN_INDEX = 4;
    constexpr double EXPECTED_DOUBLE_VALUE = 1.5;
    ValueObject value;
    ASSERT_EQ(result.Get(0, value), NativeRdb::E_OK);
    EXPECT_EQ(get<int64_t>(value.value), 4294967296LL);
    ASSERT_EQ(result.Get(1, value), NativeRdb::E_OK);
    EXPECT_DOUBLE_EQ(get<double>(value.value), EXPECTED_DOUBLE_VALUE);
    ASSERT_EQ(result.Get(COVER_COLUMN_INDEX, value), NativeRdb::E_OK);
    EXPECT_EQ(get<string>(value.value), "cover");
    ASSERT_EQ(result.Get(BLOB_COLUMN_INDEX, value), NativeRdb::E_OK);
    EXPECT_EQ(get<vector<uint8_t>>(value.value), (vector<uint8_t> {0x00, 0x41, 0xFF}));
    ASSERT_EQ(result.Get(NULL_COLUMN_INDEX, value), NativeRdb::E_OK);
    EXPECT_EQ(value.GetType(), ValueObject::TYPE_NULL);
    RowEntity entity;
    ASSERT_EQ(result.GetRow(entity), NativeRdb::E_OK);
    EXPECT_EQ(get<string>(entity.Get().at("field_5").value), largeText);
    EXPECT_TRUE(get<bool>(entity.Get().at("field_6").value));
}

HWTEST_F(GetHightlightAlbumInfoTest, BatchCoverIpcRebuildsTypedResultSet, TestSize.Level0)
{
    const string largeText(40 * 1024, 'a');
    vector<string> columnNames = {"album_id", "ratio", "background", "foreground", "wordart"};
    for (size_t column = columnNames.size(); column < GetHighlightAlbumsRespBody::COVER_COLUMN_COUNT; ++column) {
        columnNames.push_back("field_" + to_string(column));
    }
    HighlightCoverRow row = {
        ValueObject(int64_t {4294967296LL}), ValueObject(1.5), ValueObject(string("cover")),
        ValueObject(vector<uint8_t> {0x00, 0x41, 0xFF}), ValueObject(), ValueObject(largeText), ValueObject(true),
    };
    row.resize(columnNames.size());
    GetHighlightAlbumsRespBody serverResponse;
    ASSERT_TRUE(serverResponse.SetColumns(columnNames));
    ASSERT_TRUE(serverResponse.AppendRow(row));

    GetHighlightAlbumsRespBody clientResponse;
    {
        MessageParcel reply;
        ASSERT_TRUE(serverResponse.Marshalling(reply));
        EXPECT_TRUE(reply.ContainFileDescriptors());
        ASSERT_TRUE(clientResponse.Unmarshalling(reply));
    }

    shared_ptr<NativeRdb::ResultSet> result;
    ASSERT_EQ(clientResponse.CreateResultSet(E_OK, result), E_OK);
    ASSERT_NE(result, nullptr);
    vector<string> columns;
    ASSERT_EQ(result->GetAllColumnNames(columns), NativeRdb::E_OK);
    ASSERT_EQ(columns.size(), 40);
    EXPECT_EQ(columns[0], "album_id");
    EXPECT_EQ(columns[1], "ratio");
    EXPECT_EQ(columns[39], "field_39");
    int rowIndex = 0;
    ASSERT_EQ(result->GetRowIndex(rowIndex), NativeRdb::E_OK);
    EXPECT_EQ(rowIndex, -1);
    ASSERT_EQ(result->GoToNextRow(), NativeRdb::E_OK);

    ASSERT_NO_FATAL_FAILURE(ExpectTypedCoverValues(*result, largeText));
    EXPECT_NE(result->GoToNextRow(), NativeRdb::E_OK);
    EXPECT_EQ(result->Close(), NativeRdb::E_OK);
    EXPECT_TRUE(result->IsClosed());
}

HWTEST_F(GetHightlightAlbumInfoTest, BatchCoverIpcReturnsColumnsForEmptyRequest, TestSize.Level0)
{
    GetHighlightAlbumsReqBody request;
    request.infoType = COVER_INFO;
    MessageParcel data;
    MessageParcel reply;
    ASSERT_TRUE(request.Marshalling(data));

    AnalysisData::MediaAnalysisDataControllerService service;
    ASSERT_EQ(service.GetHighlightAlbumInfos(data, reply), E_OK);
    IPC::MediaRespVo<GetHighlightAlbumsRespBody> response;
    ASSERT_TRUE(response.Unmarshalling(reply));
    ASSERT_EQ(response.GetErrCode(), E_OK);
    auto replyData = response.GetBody();
    shared_ptr<NativeRdb::ResultSet> result;
    ASSERT_EQ(replyData.CreateResultSet(E_OK, result), E_OK);
    ASSERT_NE(result, nullptr);
    int count = -1;
    ASSERT_EQ(result->GetRowCount(count), NativeRdb::E_OK);
    EXPECT_EQ(count, 0);
    vector<string> columns;
    ASSERT_EQ(result->GetAllColumnNames(columns), NativeRdb::E_OK);
    ASSERT_EQ(columns.size(), 40);
    EXPECT_EQ(columns.front(), "album_id");
    EXPECT_EQ(columns.back(), "use_subtitle");
    EXPECT_NE(result->GoToNextRow(), NativeRdb::E_OK);
}

HWTEST_F(GetHightlightAlbumInfoTest, BatchCoverIpcRejectsInvalidRequest, TestSize.Level0)
{
    AnalysisData::MediaAnalysisDataControllerService service;
    GetHighlightAlbumsReqBody request;
    request.infoType = PLAY_INFO;
    request.albumIds = {1};
    MessageParcel data;
    MessageParcel reply;
    ASSERT_TRUE(request.Marshalling(data));
    EXPECT_EQ(service.GetHighlightAlbumInfos(data, reply), E_INVALID_PARAM);

    request.infoType = COVER_INFO;
    request.albumIds = {0};
    MessageParcel invalidIdData;
    MessageParcel invalidIdReply;
    ASSERT_TRUE(request.Marshalling(invalidIdData));
    EXPECT_EQ(service.GetHighlightAlbumInfos(invalidIdData, invalidIdReply), E_INVALID_PARAM);
}

int32_t BatchHighlightAlbumInfosTest::InsertAlbumWithCovers(PhotoAlbumSubType subtype,
    const ValueObject &highlightStatus, const vector<string> &ratios)
{
    const string analysisSql = "INSERT INTO " + ANALYSIS_ALBUM_TABLE + " (album_subtype) VALUES (?)";
    const int32_t albumId =
        MediaLibraryRdbStore::ExecuteForLastInsertedRowId(analysisSql, {static_cast<int32_t>(subtype)});
    if (albumId <= 0) {
        return albumId;
    }
    albumIds_.push_back(albumId);

    const string highlightSql = "INSERT INTO " + HIGHLIGHT_ALBUM_TABLE +
        " (album_id, cluster_type, cluster_sub_type, cluster_condition, highlight_version, highlight_status)"
        " VALUES (?, 'TYPE_DBSCAN', 'Old_AOI_0', '[]', 2, ?)";
    const int32_t highlightId =
        MediaLibraryRdbStore::ExecuteForLastInsertedRowId(highlightSql, {albumId, highlightStatus});
    if (highlightId <= 0) {
        return highlightId;
    }
    highlightIds_.push_back(highlightId);

    string coverSql = "INSERT INTO " + HIGHLIGHT_COVER_INFO_TABLE + " (album_id, ratio, status) VALUES (?, ?, 1)";
    for (const auto &ratio : ratios) {
        if (g_rdbStore->ExecuteSql(coverSql, {highlightId, ratio}) != NativeRdb::E_OK) {
            return E_ERR;
        }
    }
    return albumId;
}

void BatchHighlightAlbumInfosTest::TearDown()
{
    for (int32_t highlightId : highlightIds_) {
        DeleteTestRows(HIGHLIGHT_COVER_INFO_TABLE, "album_id", highlightId);
        DeleteTestRows(HIGHLIGHT_ALBUM_TABLE, "id", highlightId);
    }
    for (int32_t albumId : albumIds_) {
        DeleteTestRows(ANALYSIS_ALBUM_TABLE, "album_id", albumId);
    }
    GetHightlightAlbumInfoTest::TearDown();
}

void BatchHighlightAlbumInfosTest::DeleteTestRows(const string &table, const string &column, int32_t id)
{
    RdbPredicates predicates(table);
    predicates.EqualTo(column, id);
    int32_t deletedRows = 0;
    EXPECT_EQ(g_rdbStore->Delete(deletedRows, predicates), NativeRdb::E_OK);
}

HWTEST_F(BatchHighlightAlbumInfosTest, ReturnsMatchingCoverRowsFromDatabase, TestSize.Level0)
{
    const int32_t firstAlbum = InsertAlbumWithCovers(PhotoAlbumSubType::HIGHLIGHT, ValueObject(), {"1:1", "16:9"});
    ASSERT_GT(firstAlbum, 0);
    const int32_t secondAlbum = InsertAlbumWithCovers(PhotoAlbumSubType::HIGHLIGHT, ValueObject(0), {"9:16"});
    ASSERT_GT(secondAlbum, 0);
    const int32_t deletedAlbum = InsertAlbumWithCovers(PhotoAlbumSubType::HIGHLIGHT, ValueObject(-3), {"1:1"});
    ASSERT_GT(deletedAlbum, 0);
    const int32_t suggestedAlbum = InsertAlbumWithCovers(
        PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS, ValueObject(0), {"1:1"});
    ASSERT_GT(suggestedAlbum, 0);

    GetHighlightAlbumsReqBody request;
    request.infoType = COVER_INFO;
    request.albumIds = {firstAlbum, secondAlbum, firstAlbum, deletedAlbum, suggestedAlbum};
    MessageParcel data;
    MessageParcel reply;
    ASSERT_TRUE(request.Marshalling(data));

    AnalysisData::MediaAnalysisDataControllerService controller;
    ASSERT_EQ(controller.GetHighlightAlbumInfos(data, reply), E_OK);
    IPC::MediaRespVo<GetHighlightAlbumsRespBody> response;
    ASSERT_TRUE(response.Unmarshalling(reply));
    ASSERT_EQ(response.GetErrCode(), E_OK);
    shared_ptr<NativeRdb::ResultSet> result;
    ASSERT_EQ(response.GetBody().CreateResultSet(E_OK, result), E_OK);
    ASSERT_NE(result, nullptr);

    const set<pair<int32_t, string>> expected = {
        {firstAlbum, "1:1"}, {firstAlbum, "16:9"}, {secondAlbum, "9:16"}, {deletedAlbum, "1:1"}, {suggestedAlbum, "1:1"}
    };
    int32_t rowCount = 0;
    ASSERT_EQ(result->GetRowCount(rowCount), NativeRdb::E_OK);
    ASSERT_EQ(rowCount, static_cast<int32_t>(expected.size()));

    int32_t ratioIndex = -1;
    int32_t statusIndex = -1;
    ASSERT_EQ(result->GetColumnIndex("ratio", ratioIndex), NativeRdb::E_OK);
    ASSERT_EQ(result->GetColumnIndex("status", statusIndex), NativeRdb::E_OK);
    set<pair<int32_t, string>> actual;
    for (int32_t row = 0; row < rowCount; ++row) {
        ASSERT_EQ(result->GoToNextRow(), NativeRdb::E_OK);
        int32_t albumId = 0;
        int32_t coverStatus = 0;
        string ratio;
        ASSERT_EQ(result->GetInt(0, albumId), NativeRdb::E_OK);
        ASSERT_EQ(result->GetString(ratioIndex, ratio), NativeRdb::E_OK);
        ASSERT_EQ(result->GetInt(statusIndex, coverStatus), NativeRdb::E_OK);
        EXPECT_EQ(coverStatus, 1);
        actual.emplace(albumId, ratio);
    }
    EXPECT_EQ(actual, expected);
    EXPECT_EQ(result->GoToNextRow(), NativeRdb::E_ROW_OUT_RANGE);
    EXPECT_EQ(result->Close(), NativeRdb::E_OK);
}
}  // namespace OHOS::Media