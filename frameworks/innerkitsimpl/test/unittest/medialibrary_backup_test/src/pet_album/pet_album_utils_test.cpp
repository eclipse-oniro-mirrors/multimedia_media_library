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

#define MLOG_TAG "PetAlbumUtilsTest"

#include "pet_album/pet_album_utils_test.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "abs_shared_result_set.h"
#include "backup_const.h"
#include "backup_const_column.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "pet_album_utils.h"
#include "rdb_store.h"
#include "vision_column.h"

using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
constexpr int32_t INVALID_CALL_INDEX = -1;

struct FakeRow {
    std::map<std::string, int32_t> intValues;
    std::map<std::string, std::string> stringValues;
};

class FakeResultSet final : public NativeRdb::AbsSharedResultSet {
public:
    FakeResultSet(std::vector<std::string> columnNames, std::vector<FakeRow> rows)
        : columnNames_(std::move(columnNames)), rows_(std::move(rows))
    {
        for (size_t index = 0; index < columnNames_.size(); ++index) {
            columnIndexes_[columnNames_[index]] = static_cast<int>(index);
        }
    }

    ~FakeResultSet() override = default;

    int GetColumnIndex(const std::string &columnName, int &columnIndex) override
    {
        if (failColumnIndex_) {
            return NativeRdb::E_ERROR;
        }
        auto it = columnIndexes_.find(columnName);
        if (it == columnIndexes_.end()) {
            return NativeRdb::E_ERROR;
        }
        columnIndex = it->second;
        return NativeRdb::E_OK;
    }

    int GoToNextRow() override
    {
        if (cursor_ + 1 >= static_cast<int>(rows_.size())) {
            return NativeRdb::E_ERROR;
        }
        ++cursor_;
        return NativeRdb::E_OK;
    }

    int GetInt(int columnIndex, int &value) override
    {
        if (columnIndex < 0 || columnIndex >= static_cast<int>(columnNames_.size())) {
            return NativeRdb::E_ERROR;
        }
        if (cursor_ < 0 || cursor_ >= static_cast<int>(rows_.size())) {
            return NativeRdb::E_ERROR;
        }
        const auto &row = rows_[cursor_];
        auto it = row.intValues.find(columnNames_[columnIndex]);
        if (it == row.intValues.end()) {
            return NativeRdb::E_ERROR;
        }
        value = it->second;
        return NativeRdb::E_OK;
    }

    int GetString(int columnIndex, std::string &value) override
    {
        if (columnIndex < 0 || columnIndex >= static_cast<int>(columnNames_.size())) {
            return NativeRdb::E_ERROR;
        }
        if (cursor_ < 0 || cursor_ >= static_cast<int>(rows_.size())) {
            return NativeRdb::E_ERROR;
        }
        const auto &row = rows_[cursor_];
        auto it = row.stringValues.find(columnNames_[columnIndex]);
        if (it == row.stringValues.end()) {
            return NativeRdb::E_ERROR;
        }
        value = it->second;
        return NativeRdb::E_OK;
    }

    int GetRowCount(int &count) override
    {
        count = static_cast<int>(rows_.size());
        return NativeRdb::E_OK;
    }

    int Close() override
    {
        closed_ = true;
        return NativeRdb::E_OK;
    }

    bool IsClosed() const override
    {
        return closed_;
    }

    void SetFailColumnIndex(bool fail)
    {
        failColumnIndex_ = fail;
    }

private:
    std::vector<std::string> columnNames_;
    std::vector<FakeRow> rows_;
    std::map<std::string, int> columnIndexes_;
    int cursor_ = -1;
    bool failColumnIndex_ = false;
    bool closed_ = false;
};

class FakeRdbStore final : public NativeRdb::RdbStore {
public:
    using QueryHandler = std::function<std::shared_ptr<NativeRdb::AbsSharedResultSet>(const std::string &sql)>;

    int GetVersion(int &version) override
    {
        version = 0;
        return NativeRdb::E_OK;
    }

    int SetVersion(int version) override
    {
        return NativeRdb::E_OK;
    }

    int ExecuteSql(const std::string &sql, const Values &args = {}) override
    {
        (void)args;
        executedSqls_.push_back(sql);
        int32_t callIndex = static_cast<int32_t>(executedSqls_.size()) - 1;
        if (failExecuteSqlCallIndex_ == callIndex) {
            return NativeRdb::E_ERROR;
        }
        return executeSqlResult_;
    }

    std::shared_ptr<NativeRdb::AbsSharedResultSet> QuerySql(const std::string &sql, const Values &args = {}) override
    {
        (void)args;
        queriedSqls_.push_back(sql);
        if (queryHandler_ == nullptr) {
            return nullptr;
        }
        return queryHandler_(sql);
    }

    int Update(int &changedRows, const Row &row, const NativeRdb::AbsRdbPredicates &predicates) override
    {
        (void)row;
        (void)predicates;
        changedRows = updateChangedRows_;
        return updateResult_;
    }

    void SetExecuteSqlResult(int32_t result)
    {
        executeSqlResult_ = result;
    }

    void SetFailExecuteSqlCallIndex(int32_t index)
    {
        failExecuteSqlCallIndex_ = index;
    }

    void SetUpdateResult(int32_t result, int32_t changedRows)
    {
        updateResult_ = result;
        updateChangedRows_ = changedRows;
    }

    void SetQueryHandler(QueryHandler handler)
    {
        queryHandler_ = std::move(handler);
    }

    const std::vector<std::string> &GetExecutedSqls() const
    {
        return executedSqls_;
    }

    const std::vector<std::string> &GetQueriedSqls() const
    {
        return queriedSqls_;
    }

private:
    int32_t executeSqlResult_ = NativeRdb::E_OK;
    int32_t failExecuteSqlCallIndex_ = INVALID_CALL_INDEX;
    int32_t updateResult_ = NativeRdb::E_OK;
    int32_t updateChangedRows_ = 1;
    QueryHandler queryHandler_;
    std::vector<std::string> executedSqls_;
    std::vector<std::string> queriedSqls_;
};

std::shared_ptr<FakeResultSet> MakeAlbumIdResultSet(const std::vector<int32_t> &albumIds)
{
    std::vector<FakeRow> rows;
    for (int32_t albumId : albumIds) {
        FakeRow row;
        row.intValues[ANALYSIS_COL_ALBUM_ID] = albumId;
        rows.push_back(row);
    }
    return std::make_shared<FakeResultSet>(std::vector<std::string>{ANALYSIS_COL_ALBUM_ID}, rows);
}

std::shared_ptr<FakeResultSet> MakeTableExistResultSet(bool exist)
{
    std::vector<FakeRow> rows;
    if (exist) {
        rows.emplace_back();
    }
    return std::make_shared<FakeResultSet>(std::vector<std::string>{PRAGMA_TABLE_NAME}, rows);
}

std::shared_ptr<FakeResultSet> MakeColumnInfoResultSet(const std::vector<std::string> &columns)
{
    std::vector<FakeRow> rows;
    for (const auto &column : columns) {
        FakeRow row;
        row.stringValues[PRAGMA_TABLE_NAME] = column;
        row.stringValues[PRAGMA_TABLE_TYPE] = "INTEGER";
        rows.push_back(row);
    }
    return std::make_shared<FakeResultSet>(
        std::vector<std::string>{PRAGMA_TABLE_NAME, PRAGMA_TABLE_TYPE}, rows);
}
} // namespace

void PetAlbumUtilsTest::SetUpTestCase(void) {}

void PetAlbumUtilsTest::TearDownTestCase(void) {}

void PetAlbumUtilsTest::SetUp(void) {}

void PetAlbumUtilsTest::TearDown(void) {}

/**
 * 场景: DeleteExistingAlbumData 入参 rdbStore 为空
 * 预期: 直接返回 E_ERR
 */
HWTEST_F(PetAlbumUtilsTest, DeleteExistingAlbumData_NullStore_ReturnsErr, TestSize.Level0)
{
    int32_t ret = PetAlbumUtils::DeleteExistingAlbumData(nullptr);
    EXPECT_EQ(ret, E_ERR);
}

/**
 * 场景: DeleteExistingAlbumData 正常删除
 * 预期: 所有 SQL 执行成功，返回 E_OK
 */
HWTEST_F(PetAlbumUtilsTest, DeleteExistingAlbumData_ValidStore_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetExecuteSqlResult(NativeRdb::E_OK);
    store->SetUpdateResult(NativeRdb::E_OK, 1);

    int32_t ret = PetAlbumUtils::DeleteExistingAlbumData(store);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 4);
}

/**
 * 场景: DeletePetAlbumData 删除 photo map 失败
 * 预期: 返回失败码并终止后续删除
 */
HWTEST_F(PetAlbumUtilsTest, DeletePetAlbumData_DeleteMapFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetFailExecuteSqlCallIndex(0);

    int32_t ret = PetAlbumUtils::DeletePetAlbumData(store);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 1);
}

/**
 * 场景: DeletePetAlbumData 删除相册失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, DeletePetAlbumData_DeleteAlbumsFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetFailExecuteSqlCallIndex(1);

    int32_t ret = PetAlbumUtils::DeletePetAlbumData(store);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 2);
}

/**
 * 场景: DeletePetAlbumData 删除 pet tag 失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, DeletePetAlbumData_DeleteTagFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetFailExecuteSqlCallIndex(2);

    int32_t ret = PetAlbumUtils::DeletePetAlbumData(store);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 3);
}

/**
 * 场景: DeletePetAlbumData 更新 total pet 状态失败
 * 预期: 返回 E_FAIL
 */
HWTEST_F(PetAlbumUtilsTest, DeletePetAlbumData_UpdateTotalFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetUpdateResult(E_FAIL, 1);

    int32_t ret = PetAlbumUtils::DeletePetAlbumData(store);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * 场景: DeletePetAlbumData 删除 pet face 失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, DeletePetAlbumData_DeleteFaceFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetFailExecuteSqlCallIndex(3);

    int32_t ret = PetAlbumUtils::DeletePetAlbumData(store);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 4);
}

/**
 * 场景: DeletePetAlbumData 全部成功
 * 预期: 返回 E_OK，执行 4 条删除 SQL
 */
HWTEST_F(PetAlbumUtilsTest, DeletePetAlbumData_AllSuccess_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetUpdateResult(NativeRdb::E_OK, 1);

    int32_t ret = PetAlbumUtils::DeletePetAlbumData(store);
    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(store->GetExecutedSqls().size(), 4);
    EXPECT_NE(store->GetExecutedSqls()[2].find(VISION_PET_TAG_TABLE), std::string::npos);
}

/**
 * 场景: UpdateAnalysisTotalPetStatus 更新返回失败
 * 预期: 返回 E_FAIL
 */
HWTEST_F(PetAlbumUtilsTest, UpdateAnalysisTotalPetStatus_UpdateFails_ReturnsFail, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetUpdateResult(E_FAIL, 1);

    int32_t ret = PetAlbumUtils::UpdateAnalysisTotalPetStatus(store);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * 场景: UpdateAnalysisTotalPetStatus 更新成功但影响行数为负
 * 预期: 返回 E_FAIL
 */
HWTEST_F(PetAlbumUtilsTest, UpdateAnalysisTotalPetStatus_NegativeRows_ReturnsFail, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetUpdateResult(NativeRdb::E_OK, -1);

    int32_t ret = PetAlbumUtils::UpdateAnalysisTotalPetStatus(store);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * 场景: UpdateAnalysisTotalPetStatus 更新成功
 * 预期: 返回 E_OK
 */
HWTEST_F(PetAlbumUtilsTest, UpdateAnalysisTotalPetStatus_Success_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetUpdateResult(NativeRdb::E_OK, 2);

    int32_t ret = PetAlbumUtils::UpdateAnalysisTotalPetStatus(store);
    EXPECT_EQ(ret, E_OK);
}

/**
 * 场景: GetAlbumIdsByType 入参 rdbStore 为空
 * 预期: 返回 E_ERR 且输出列表被清空
 */
HWTEST_F(PetAlbumUtilsTest, GetAlbumIdsByType_NullStore_ReturnsErr, TestSize.Level0)
{
    std::vector<std::string> albumIds = {"stale"};
    int32_t ret = PetAlbumUtils::GetAlbumIdsByType(nullptr, SMART, PET, albumIds);
    EXPECT_EQ(ret, E_ERR);
    EXPECT_TRUE(albumIds.empty());
}

/**
 * 场景: GetAlbumIdsByType 查询返回空结果集
 * 预期: 返回 E_FAIL
 */
HWTEST_F(PetAlbumUtilsTest, GetAlbumIdsByType_QueryReturnsNull_ReturnsFail, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return nullptr;
    });

    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::GetAlbumIdsByType(store, SMART, PET, albumIds);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_TRUE(albumIds.empty());
}

/**
 * 场景: GetAlbumIdsByType 查询到多条相册
 * 预期: 返回 E_OK 且 albumIds 内容正确
 */
HWTEST_F(PetAlbumUtilsTest, GetAlbumIdsByType_HasRows_ReturnsIds, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({11, 22});
    });

    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::GetAlbumIdsByType(store, SMART, PET, albumIds);
    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(albumIds.size(), 2);
    EXPECT_EQ(albumIds[0], "11");
    EXPECT_EQ(albumIds[1], "22");
}

/**
 * 场景: GetAlbumIdsByType 查询结果缺少 album_id 列
 * 预期: 返回 E_ERR
 */
HWTEST_F(PetAlbumUtilsTest, GetAlbumIdsByType_ColumnIndexFails_ReturnsErr, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        auto resultSet = MakeAlbumIdResultSet({11});
        resultSet->SetFailColumnIndex(true);
        return resultSet;
    });

    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::GetAlbumIdsByType(store, SMART, PET, albumIds);
    EXPECT_EQ(ret, E_ERR);
    EXPECT_TRUE(albumIds.empty());
}

/**
 * 场景: GetAlbumIdsByType 查询结果为空
 * 预期: 返回 E_OK 且 albumIds 为空
 */
HWTEST_F(PetAlbumUtilsTest, GetAlbumIdsByType_EmptyResult_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({});
    });

    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::GetAlbumIdsByType(store, SMART, PET, albumIds);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(albumIds.empty());
}

/**
 * 场景: CollectPetRelatedAlbumIds 入参 rdbStore 为空
 * 预期: 返回 E_ERR
 */
HWTEST_F(PetAlbumUtilsTest, CollectPetRelatedAlbumIds_NullStore_ReturnsErr, TestSize.Level0)
{
    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::CollectPetRelatedAlbumIds(nullptr, albumIds);
    EXPECT_EQ(ret, E_ERR);
}

/**
 * 场景: CollectPetRelatedAlbumIds 查询返回空结果集
 * 预期: 返回 E_HAS_DB_ERROR
 */
HWTEST_F(PetAlbumUtilsTest, CollectPetRelatedAlbumIds_QueryReturnsNull_ReturnsDbError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return nullptr;
    });

    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::CollectPetRelatedAlbumIds(store, albumIds);
    EXPECT_EQ(ret, E_HAS_DB_ERROR);
}

/**
 * 场景: CollectPetRelatedAlbumIds 查询到宠物相关相册
 * 预期: 返回 E_OK 且收集到相册 ID
 */
HWTEST_F(PetAlbumUtilsTest, CollectPetRelatedAlbumIds_HasRows_ReturnsIds, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({101, 102, 103});
    });

    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::CollectPetRelatedAlbumIds(store, albumIds);
    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(albumIds.size(), 3);
    EXPECT_EQ(albumIds[0], "101");
    EXPECT_EQ(albumIds[2], "103");
}

/**
 * 场景: CollectPetRelatedAlbumIds 查询结果为空
 * 预期: 返回 E_OK 且列表为空
 */
HWTEST_F(PetAlbumUtilsTest, CollectPetRelatedAlbumIds_EmptyResult_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({});
    });

    std::vector<std::string> albumIds;
    int32_t ret = PetAlbumUtils::CollectPetRelatedAlbumIds(store, albumIds);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(albumIds.empty());
}

/**
 * 场景: StripPetData 入参 rdbStore 为空
 * 预期: 返回 E_ERR
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_NullStore_ReturnsErr, TestSize.Level0)
{
    int32_t ret = PetAlbumUtils::StripPetData(nullptr, true);
    EXPECT_EQ(ret, E_ERR);
}

/**
 * 场景: StripPetData 收集相册失败
 * 预期: 返回收集失败的错误码
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_CollectFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return nullptr;
    });

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_EQ(ret, E_HAS_DB_ERROR);
}

/**
 * 场景: StripPetData 无宠物相册且不清理分析数据
 * 预期: 返回 E_OK 且不执行删除 SQL
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_NoAlbumsSkipAnalysis_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({});
    });

    int32_t ret = PetAlbumUtils::StripPetData(store, false);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(store->GetExecutedSqls().empty());
}

/**
 * 场景: StripPetData 无宠物相册且相关表不存在
 * 预期: 返回 E_OK
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_NoAlbumsNoTables_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeTableExistResultSet(false);
    });

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(store->GetExecutedSqls().empty());
}

/**
 * 场景: StripPetData 存在宠物相册但不清理分析数据
 * 预期: 返回 E_OK 且删除 map 与 album
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_HasAlbumsSkipAnalysis_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({201, 202});
    });

    int32_t ret = PetAlbumUtils::StripPetData(store, false);
    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(store->GetExecutedSqls().size(), 2);
    EXPECT_NE(store->GetExecutedSqls()[0].find(ANALYSIS_PHOTO_MAP_TABLE), std::string::npos);
    EXPECT_NE(store->GetExecutedSqls()[1].find(ANALYSIS_ALBUM_TABLE), std::string::npos);
}

/**
 * 场景: StripPetData 删除 photo map 失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_DeleteMapFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({201});
    });
    store->SetFailExecuteSqlCallIndex(0);

    int32_t ret = PetAlbumUtils::StripPetData(store, false);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 1);
}

/**
 * 场景: StripPetData 删除相册失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_DeleteAlbumsFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        return MakeAlbumIdResultSet({201});
    });
    store->SetFailExecuteSqlCallIndex(1);

    int32_t ret = PetAlbumUtils::StripPetData(store, false);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 2);
}

/**
 * 场景: StripPetData 清理分析数据时删除 pet tag 失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_DeleteTagFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &sql) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        if (sql.find(VISION_PET_TAG_TABLE) != std::string::npos) {
            return MakeTableExistResultSet(true);
        }
        return MakeAlbumIdResultSet({});
    });
    store->SetFailExecuteSqlCallIndex(0);

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(store->GetExecutedSqls().size(), 1);
}

/**
 * 场景: StripPetData 清理分析数据时 pet tag 表存在但 pet face 表不存在
 * 预期: 返回 E_OK 且仅删除 tag
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_TagExistsFaceAbsent_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &sql) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        if (sql.find(VISION_PET_TAG_TABLE) != std::string::npos) {
            return MakeTableExistResultSet(true);
        }
        if (sql.find(VISION_PET_FACE_TABLE) != std::string::npos) {
            return MakeTableExistResultSet(false);
        }
        return MakeAlbumIdResultSet({});
    });

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(store->GetExecutedSqls().size(), 1);
    EXPECT_NE(store->GetExecutedSqls()[0].find(VISION_PET_TAG_TABLE), std::string::npos);
}

/**
 * 场景: StripPetData 清理分析数据时 total 表无 pet 列，跳过状态更新
 * 预期: 返回 E_OK 且删除 face 数据
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_FaceExistsNoPetColumn_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &sql) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        if (sql.find("sqlite_master") != std::string::npos) {
            return MakeTableExistResultSet(sql.find(VISION_PET_FACE_TABLE) != std::string::npos);
        }
        if (sql.find("pragma_table_info") != std::string::npos) {
            return MakeColumnInfoResultSet({"status"});
        }
        return MakeAlbumIdResultSet({});
    });

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(store->GetExecutedSqls().size(), 1);
    EXPECT_NE(store->GetExecutedSqls()[0].find(VISION_PET_FACE_TABLE), std::string::npos);
}

/**
 * 场景: StripPetData 清理分析数据时更新 total pet 状态失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_UpdateTotalFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &sql) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        if (sql.find("sqlite_master") != std::string::npos) {
            return MakeTableExistResultSet(sql.find(VISION_PET_FACE_TABLE) != std::string::npos);
        }
        if (sql.find("pragma_table_info") != std::string::npos) {
            return MakeColumnInfoResultSet({"pet", "status"});
        }
        return MakeAlbumIdResultSet({});
    });
    store->SetUpdateResult(E_FAIL, 1);

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * 场景: StripPetData 清理分析数据时删除 face 失败
 * 预期: 返回失败码
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_DeleteFaceFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &sql) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        if (sql.find("sqlite_master") != std::string::npos) {
            return MakeTableExistResultSet(sql.find(VISION_PET_FACE_TABLE) != std::string::npos);
        }
        if (sql.find("pragma_table_info") != std::string::npos) {
            return MakeColumnInfoResultSet({"status"});
        }
        return MakeAlbumIdResultSet({});
    });
    store->SetFailExecuteSqlCallIndex(0);

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_EQ(ret, NativeRdb::E_ERROR);
}

/**
 * 场景: StripPetData 清理分析数据完整成功
 * 预期: 返回 E_OK 且删除 tag、更新 total、删除 face
 */
HWTEST_F(PetAlbumUtilsTest, StripPetData_FullCleanSuccess_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetQueryHandler([](const std::string &sql) -> std::shared_ptr<NativeRdb::AbsSharedResultSet> {
        if (sql.find("sqlite_master") != std::string::npos) {
            return MakeTableExistResultSet(true);
        }
        if (sql.find("pragma_table_info") != std::string::npos) {
            return MakeColumnInfoResultSet({"pet", "status"});
        }
        return MakeAlbumIdResultSet({});
    });
    store->SetUpdateResult(NativeRdb::E_OK, 1);

    int32_t ret = PetAlbumUtils::StripPetData(store, true);
    EXPECT_EQ(ret, E_OK);
    ASSERT_EQ(store->GetExecutedSqls().size(), 2);
    EXPECT_NE(store->GetExecutedSqls()[0].find(VISION_PET_TAG_TABLE), std::string::npos);
    EXPECT_NE(store->GetExecutedSqls()[1].find(VISION_PET_FACE_TABLE), std::string::npos);
}

/**
 * 场景: ExecuteSQLSafe 执行 SQL 失败
 * 预期: 返回底层错误码
 */
HWTEST_F(PetAlbumUtilsTest, ExecuteSQLSafe_ExecuteFails_ReturnsError, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();
    store->SetFailExecuteSqlCallIndex(0);

    int32_t ret = PetAlbumUtils::ExecuteSQLSafe(store, "DELETE FROM test");
    EXPECT_NE(ret, E_OK);
    ASSERT_EQ(store->GetExecutedSqls().size(), 1);
    EXPECT_EQ(store->GetExecutedSqls()[0], "DELETE FROM test");
}

/**
 * 场景: ExecuteSQLSafe 执行 SQL 成功
 * 预期: 返回 E_OK
 */
HWTEST_F(PetAlbumUtilsTest, ExecuteSQLSafe_Success_ReturnsOk, TestSize.Level0)
{
    auto store = std::make_shared<FakeRdbStore>();

    int32_t ret = PetAlbumUtils::ExecuteSQLSafe(store, "DELETE FROM test");
    EXPECT_EQ(ret, E_OK);
}

} // namespace Media
} // namespace OHOS
