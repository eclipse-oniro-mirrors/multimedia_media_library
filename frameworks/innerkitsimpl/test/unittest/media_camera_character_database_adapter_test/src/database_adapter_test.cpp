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

#define MLOG_TAG "DatabaseAdapterTest"

#include "database_adapter_test.h"

#include <memory>
#include <string>
#include <vector>

#include "database_adapter.h"
#include "media_column.h"
#include "medialibrary_command.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "rdb_predicates.h"
#include "result_set.h"
#include "values_bucket.h"

using namespace testing;
using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
constexpr int32_t TEST_PHOTO_ID = 1001;
constexpr int32_t TEST_PHOTO_ID_NOT_EXIST = 999999;
constexpr int64_t TEST_PENDING_STATE = 1;
constexpr int64_t TEST_UNPENDING_STATE = 0;
const std::string TEST_NOT_EXIST_TABLE = "database_adapter_not_exist_table";

std::shared_ptr<MediaLibraryRdbStore> g_rdbStore = nullptr;

int32_t InsertPhoto(int32_t fileId, int64_t pending)
{
    std::string sql = "INSERT OR REPLACE INTO " + PhotoColumn::PHOTOS_TABLE + " (" +
        MediaColumn::MEDIA_ID + ", " + MediaColumn::MEDIA_TIME_PENDING + ") VALUES (?, ?)";
    std::vector<NativeRdb::ValueObject> args = { static_cast<int64_t>(fileId), pending };
    return g_rdbStore->ExecuteSql(sql, args);
}

int64_t QueryPending(int32_t fileId)
{
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    auto resultSet = g_rdbStore->Query(predicates, { MediaColumn::MEDIA_TIME_PENDING });
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        return -1;
    }
    int64_t pending = -1;
    resultSet->GetLong(0, pending);
    resultSet->Close();
    return pending;
}

int32_t EnsureUnistore()
{
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_rdbStore == nullptr) {
        int32_t ret = MediaLibraryUnitTestUtils::InitUnistore();
        if (ret != E_OK) {
            return ret;
        }
        g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    }
    if (g_rdbStore == nullptr) {
        return E_ERR;
    }
    return MediaLibraryUnitTestUtils::CreateBasicTables(g_rdbStore) ? E_OK : E_ERR;
}

void FillUpdateCommand(MediaLibraryCommand &cmd, int32_t fileId)
{
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, TEST_UNPENDING_STATE);
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, fileId);
}
} // namespace

void DatabaseAdapterTest::SetUpTestCase(void)
{
    ASSERT_EQ(MediaLibraryUnitTestUtils::InitUnistore(), E_OK);
    ASSERT_EQ(EnsureUnistore(), E_OK);
}

void DatabaseAdapterTest::TearDownTestCase(void)
{
    MediaLibraryUnitTestUtils::StopUnistore();
    g_rdbStore = nullptr;
}

void DatabaseAdapterTest::SetUp()
{
    ASSERT_EQ(EnsureUnistore(), E_OK);
    ASSERT_NE(g_rdbStore, nullptr);
    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE);
}

void DatabaseAdapterTest::TearDown()
{
}

/**
 * 场景: unistore 未初始化时调用 Query
 * 预期: GetRdbStore 返回空指针，Query 返回 nullptr 且不崩溃
 */
HWTEST_F(DatabaseAdapterTest, Query_NullUnistore_ReturnsNull, TestSize.Level1)
{
    MediaLibraryUnitTestUtils::StopUnistore();
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY);

    auto resultSet = DatabaseAdapter::Query(cmd, { MediaColumn::MEDIA_ID });

    EXPECT_EQ(resultSet, nullptr);
    EXPECT_EQ(EnsureUnistore(), E_OK);
}

/**
 * 场景: unistore 正常且表中存在数据时调用 Query
 * 预期: 返回非空结果集，且能读到插入的照片 id
 */
HWTEST_F(DatabaseAdapterTest, Query_ExistingPhoto_ReturnsResultSet, TestSize.Level1)
{
    ASSERT_EQ(InsertPhoto(TEST_PHOTO_ID, TEST_PENDING_STATE), NativeRdb::E_OK);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY);
    cmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, TEST_PHOTO_ID);

    auto resultSet = DatabaseAdapter::Query(cmd, { MediaColumn::MEDIA_ID });

    ASSERT_NE(resultSet, nullptr);
    ASSERT_EQ(resultSet->GoToFirstRow(), NativeRdb::E_OK);
    int32_t fileId = -1;
    EXPECT_EQ(resultSet->GetInt(0, fileId), NativeRdb::E_OK);
    EXPECT_EQ(fileId, TEST_PHOTO_ID);
    resultSet->Close();
}

/**
 * 场景: unistore 未初始化时调用 Update
 * 预期: 返回 E_HAS_DB_ERROR
 */
HWTEST_F(DatabaseAdapterTest, Update_NullUnistore_ReturnsDbError, TestSize.Level1)
{
    MediaLibraryUnitTestUtils::StopUnistore();
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    FillUpdateCommand(cmd, TEST_PHOTO_ID);

    EXPECT_EQ(DatabaseAdapter::Update(cmd), E_HAS_DB_ERROR);
    EXPECT_EQ(EnsureUnistore(), E_OK);
}

/**
 * 场景: 更新已存在的照片行
 * 预期: 返回 E_OK，且数据库中的字段被真正更新
 */
HWTEST_F(DatabaseAdapterTest, Update_ExistingPhoto_ReturnsOk, TestSize.Level1)
{
    ASSERT_EQ(InsertPhoto(TEST_PHOTO_ID, TEST_PENDING_STATE), NativeRdb::E_OK);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    FillUpdateCommand(cmd, TEST_PHOTO_ID);

    EXPECT_EQ(DatabaseAdapter::Update(cmd), E_OK);
    EXPECT_EQ(QueryPending(TEST_PHOTO_ID), TEST_UNPENDING_STATE);
}

/**
 * 场景: 更新条件未命中任何行
 * 预期: changedRows 为 0，返回 E_HAS_DB_ERROR
 */
HWTEST_F(DatabaseAdapterTest, Update_NoMatchedRow_ReturnsDbError, TestSize.Level1)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    FillUpdateCommand(cmd, TEST_PHOTO_ID_NOT_EXIST);

    EXPECT_EQ(DatabaseAdapter::Update(cmd), E_HAS_DB_ERROR);
}

/**
 * 场景: 更新目标表不存在，底层 Update 返回失败
 * 预期: 返回 E_HAS_DB_ERROR
 */
HWTEST_F(DatabaseAdapterTest, Update_NotExistTable_ReturnsDbError, TestSize.Level1)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    cmd.SetTableName(TEST_NOT_EXIST_TABLE);
    FillUpdateCommand(cmd, TEST_PHOTO_ID);

    EXPECT_EQ(DatabaseAdapter::Update(cmd), E_HAS_DB_ERROR);
}

/**
 * 场景: unistore 未初始化时调用 UpdateInternal
 * 预期: 返回 E_DB_FAIL
 */
HWTEST_F(DatabaseAdapterTest, UpdateInternal_NullUnistore_ReturnsDbFail, TestSize.Level1)
{
    MediaLibraryUnitTestUtils::StopUnistore();
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, TEST_PHOTO_ID);
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, TEST_UNPENDING_STATE);

    EXPECT_EQ(DatabaseAdapter::UpdateInternal(predicates, values), E_DB_FAIL);
    EXPECT_EQ(EnsureUnistore(), E_OK);
}

/**
 * 场景: 按谓词更新已存在的照片行
 * 预期: 返回 E_OK，且数据库中的字段被真正更新
 */
HWTEST_F(DatabaseAdapterTest, UpdateInternal_ExistingPhoto_ReturnsOk, TestSize.Level1)
{
    ASSERT_EQ(InsertPhoto(TEST_PHOTO_ID, TEST_PENDING_STATE), NativeRdb::E_OK);
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, TEST_PHOTO_ID);
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, TEST_UNPENDING_STATE);

    EXPECT_EQ(DatabaseAdapter::UpdateInternal(predicates, values), E_OK);
    EXPECT_EQ(QueryPending(TEST_PHOTO_ID), TEST_UNPENDING_STATE);
}

/**
 * 场景: 按谓词更新未命中任何行
 * 预期: changedRows 为 0，返回 E_HAS_DB_ERROR
 */
HWTEST_F(DatabaseAdapterTest, UpdateInternal_NoMatchedRow_ReturnsDbError, TestSize.Level1)
{
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, TEST_PHOTO_ID_NOT_EXIST);
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, TEST_UNPENDING_STATE);

    EXPECT_EQ(DatabaseAdapter::UpdateInternal(predicates, values), E_HAS_DB_ERROR);
}

/**
 * 场景: 按谓词更新不存在的表，底层 Update 返回失败
 * 预期: 返回 E_HAS_DB_ERROR
 */
HWTEST_F(DatabaseAdapterTest, UpdateInternal_NotExistTable_ReturnsDbError, TestSize.Level1)
{
    NativeRdb::RdbPredicates predicates(TEST_NOT_EXIST_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, TEST_PHOTO_ID);
    NativeRdb::ValuesBucket values;
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, TEST_UNPENDING_STATE);

    EXPECT_EQ(DatabaseAdapter::UpdateInternal(predicates, values), E_HAS_DB_ERROR);
}
} // namespace Media
} // namespace OHOS
