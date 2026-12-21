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

#define MLOG_TAG "KvStoreSwapOperatorTest"

#include "kvstore_swap_operator_test.h"

#include "backup_const.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_pure_file_utils.h"
#include "medialibrary_errno.h"
#include "reverse_clone_restore/kvstore_swap_operator.h"
#include "reverse_clone_restore_marker.h"
#include "settings_data_manager.h"

#include "datashare_errno.h"
#include "datashare_helper.h"
#include "datashare_result_set.h"
#include "datashare_values_bucket.h"

#include <gtest/hwext/gtest-ext.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <system_error>
#include <variant>
#include <vector>

using namespace testing::ext;

namespace {
const std::string KVDB_CLOSE_STATUS_KEY = "media_reverse_backup_close_kvdb";
std::mutex g_kvdbStatusSeqMutex;
std::vector<std::string> g_kvdbStatusSequence;

void SetKvdbStatusSequence(const std::vector<std::string> &sequence)
{
    std::lock_guard<std::mutex> lock(g_kvdbStatusSeqMutex);
    g_kvdbStatusSequence = sequence;
}

void ClearKvdbStatusSequence()
{
    std::lock_guard<std::mutex> lock(g_kvdbStatusSeqMutex);
    g_kvdbStatusSequence.clear();
}
}

namespace OHOS {
namespace DataShare {
namespace {
std::mutex g_settingsDataMutex;
std::map<std::string, std::string> g_settingsData;
} // namespace

static std::string GetKeyFromUri(const Uri &uri)
{
    const std::string marker = "key=";
    std::string uriStr = uri.ToString();
    size_t pos = uriStr.find(marker);
    if (pos == std::string::npos) {
        return "";
    }
    return uriStr.substr(pos + marker.size());
}

static std::string ValueToString(const DataShareValueObject::Type &type)
{
    auto str = std::get_if<std::string>(&type);
    return str != nullptr ? *str : "";
}

class MockDataShareResultSet : public DataShareResultSet {
public:
    explicit MockDataShareResultSet(const std::string &key) : key_(key) {}
    int GetColumnCount(int &count) override
    {
        count = 1;
        return E_OK;
    }
    int GetColumnIndex(const std::string &columnName, int &columnIndex) override
    {
        if (columnName == "value") {
            columnIndex = 0;
            return E_OK;
        }
        return E_ERROR;
    }
    int GetColumnName(int columnIndex, std::string &columnName) override
    {
        columnName = "value";
        return E_OK;
    }
    int GetRowIndex(int &position) const override
    {
        position = 0;
        return E_OK;
    }
    int GoTo(int offset) override
    {
        return E_OK;
    }
    int GoToFirstRow() override
    {
        return E_OK;
    }
    int GoToLastRow() override
    {
        return E_OK;
    }
    int GoToNextRow() override
    {
        return E_OK;
    }
    int GoToPreviousRow() override
    {
        return E_OK;
    }
    int IsAtFirstRow(bool &result) const override
    {
        result = true;
        return E_OK;
    }
    int IsAtLastRow(bool &result) override
    {
        result = false;
        return E_OK;
    }
    int IsStarted(bool &result) const override
    {
        result = true;
        return E_OK;
    }
    int IsEnded(bool &result) override
    {
        result = false;
        return E_OK;
    }
    bool IsClosed() const override
    {
        return false;
    }
    int GetString(int columnIndex, std::string &value) override
    {
        if (columnIndex != 0) {
            return E_ERROR;
        }
        if (key_ == KVDB_CLOSE_STATUS_KEY) {
            std::lock_guard<std::mutex> seqLock(g_kvdbStatusSeqMutex);
            if (!g_kvdbStatusSequence.empty()) {
                value = g_kvdbStatusSequence.front();
                if (g_kvdbStatusSequence.size() > 1) {
                    g_kvdbStatusSequence.erase(g_kvdbStatusSequence.begin());
                }
                return E_OK;
            }
        }
        std::lock_guard<std::mutex> lock(g_settingsDataMutex);
        auto it = g_settingsData.find(key_);
        value = it != g_settingsData.end() ? it->second : "";
        return E_OK;
    }
    int GetRowCount(int &count) override
    {
        std::lock_guard<std::mutex> lock(g_settingsDataMutex);
        count = g_settingsData.count(key_) > 0 ? 1 : 0;
        return E_OK;
    }
    int Close() override
    {
        return E_OK;
    }

private:
    std::string key_;
};

class MockDataShareHelper : public DataShareHelper {
public:
    bool Release() override
    {
        return true;
    }
    std::vector<std::string> GetFileTypes(Uri &uri, const std::string &mimeTypeFilter) override
    {
        return {};
    }
    int OpenFile(Uri &uri, const std::string &mode) override
    {
        return -1;
    }
    int OpenFileWithErrCode(Uri &uri, const std::string &mode, int32_t &errCode) override
    {
        errCode = E_ERROR;
        return -1;
    }
    int OpenRawFile(Uri &uri, const std::string &mode) override
    {
        return -1;
    }
    int Insert(Uri &uri, const DataShareValuesBucket &value) override
    {
        return -1;
    }
    int InsertExt(Uri &uri, const DataShareValuesBucket &value, std::string &result) override
    {
        return -1;
    }
    int Update(Uri &uri, const DataSharePredicates &predicates, const DataShareValuesBucket &value) override
    {
        return -1;
    }
    int BatchUpdate(const UpdateOperations &operations, std::vector<BatchUpdateResult> &results) override
    {
        return -1;
    }
    int Delete(Uri &uri, const DataSharePredicates &predicates) override
    {
        return -1;
    }
    std::shared_ptr<DataShareResultSet> Query(Uri &uri, const DataSharePredicates &predicates,
        std::vector<std::string> &columns, DatashareBusinessError *businessError = nullptr) override
    {
        return std::make_shared<MockDataShareResultSet>(GetKeyFromUri(uri));
    }
    std::string GetType(Uri &uri) override
    {
        return "";
    }
    int BatchInsert(Uri &uri, const std::vector<DataShareValuesBucket> &values) override
    {
        return -1;
    }
    int ExecuteBatch(const std::vector<OperationStatement> &statements, ExecResultSet &result) override
    {
        return -1;
    }
    int RegisterObserver(const Uri &uri, const sptr<AAFwk::IDataAbilityObserver> &dataObserver) override
    {
        return -1;
    }
    int UnregisterObserver(const Uri &uri, const sptr<AAFwk::IDataAbilityObserver> &dataObserver) override
    {
        return -1;
    }
    void NotifyChange(const Uri &uri) override
    {
    }
    int RegisterObserverExtProvider(const Uri &uri, std::shared_ptr<DataShareObserver> dataObserver,
        bool isDesendants) override
    {
        return -1;
    }
    int UnregisterObserverExtProvider(const Uri &uri, std::shared_ptr<DataShareObserver> dataObserver) override
    {
        return -1;
    }
    void NotifyChangeExtProvider(const DataShareObserver::ChangeInfo &changeInfo) override
    {
    }
    Uri NormalizeUri(Uri &uri) override
    {
        return uri;
    }
    Uri DenormalizeUri(Uri &uri) override
    {
        return uri;
    }
    int AddQueryTemplate(const std::string &uri, int64_t subscriberId, Template &tpl) override
    {
        return -1;
    }
    int DelQueryTemplate(const std::string &uri, int64_t subscriberId) override
    {
        return -1;
    }
    std::vector<OperationResult> Publish(const Data &data, const std::string &bundleName) override
    {
        return {};
    }
    Data GetPublishedData(const std::string &bundleName, int &resultCode) override
    {
        resultCode = E_ERROR;
        return {};
    }
    std::vector<OperationResult> SubscribeRdbData(const std::vector<std::string> &uris, const TemplateId &templateId,
        const std::function<void(const RdbChangeNode &changeNode)> &callback) override
    {
        return {};
    }
    std::vector<OperationResult> UnsubscribeRdbData(
        const std::vector<std::string> &uris, const TemplateId &templateId) override
    {
        return {};
    }
    std::vector<OperationResult> EnableRdbSubs(
        const std::vector<std::string> &uris, const TemplateId &templateId) override
    {
        return {};
    }
    std::vector<OperationResult> DisableRdbSubs(
        const std::vector<std::string> &uris, const TemplateId &templateId) override
    {
        return {};
    }
    std::vector<OperationResult> SubscribePublishedData(const std::vector<std::string> &uris, int64_t subscriberId,
        const std::function<void(const PublishedDataChangeNode &)> &callback) override
    {
        return {};
    }
    std::vector<OperationResult> UnsubscribePublishedData(
        const std::vector<std::string> &uris, int64_t subscriberId) override
    {
        return {};
    }
    std::vector<OperationResult> EnablePubSubs(const std::vector<std::string> &uris, int64_t subscriberId) override
    {
        return {};
    }
    std::vector<OperationResult> DisablePubSubs(const std::vector<std::string> &uris, int64_t subscriberId) override
    {
        return {};
    }
    std::pair<int32_t, int32_t> InsertEx(Uri &uri, const DataShareValuesBucket &value) override
    {
        std::lock_guard<std::mutex> lock(g_settingsDataMutex);
        g_settingsData[GetKeyFromUri(uri)] = ValueToString(value.valuesMap.at("VALUE"));
        return { E_OK, 1 };
    }
    std::pair<int32_t, int32_t> UpdateEx(Uri &uri, const DataSharePredicates &predicates,
        const DataShareValuesBucket &value) override
    {
        std::lock_guard<std::mutex> lock(g_settingsDataMutex);
        g_settingsData[GetKeyFromUri(uri)] = ValueToString(value.valuesMap.at("VALUE"));
        return { E_OK, 1 };
    }
};

int DataShareAbsResultSet::GetColumnCount(int &count)
{
    count = 1;
    return E_OK;
}
int DataShareAbsResultSet::GetColumnIndex(const std::string &columnName, int &columnIndex)
{
    if (columnName == "value") {
        columnIndex = 0;
        return E_OK;
    }
    return E_ERROR;
}
int DataShareAbsResultSet::GetColumnName(int columnIndex, std::string &columnName)
{
    columnName = "value";
    return E_OK;
}
int DataShareAbsResultSet::GetRowIndex(int &position) const
{
    position = 0;
    return E_OK;
}
int DataShareAbsResultSet::GoTo(int offset)
{
    return E_OK;
}
int DataShareAbsResultSet::GoToFirstRow()
{
    return E_OK;
}
int DataShareAbsResultSet::GoToLastRow()
{
    return E_OK;
}
int DataShareAbsResultSet::GoToNextRow()
{
    return E_OK;
}
int DataShareAbsResultSet::GoToPreviousRow()
{
    return E_OK;
}
int DataShareAbsResultSet::IsAtFirstRow(bool &result) const
{
    result = true;
    return E_OK;
}
int DataShareAbsResultSet::IsAtLastRow(bool &result)
{
    result = false;
    return E_OK;
}
int DataShareAbsResultSet::IsStarted(bool &result) const
{
    result = true;
    return E_OK;
}
int DataShareAbsResultSet::IsEnded(bool &result)
{
    result = false;
    return E_OK;
}
bool DataShareAbsResultSet::IsClosed() const
{
    return false;
}

std::shared_ptr<DataShareHelper> DataShareHelper::Creator(const std::string &strUri, const CreateOptions &options,
    const std::string &bundleName, const int waitTime, bool isSystem)
{
    return std::make_shared<MockDataShareHelper>();
}
} // namespace DataShare
} // namespace OHOS

namespace OHOS {
namespace Media {

static const std::string TEST_KVDB_ROOT = "/data/test/kvdb_swap_ut";
static const std::string TEST_BACKUP_ROOT = TEST_KVDB_ROOT + "/backup";
static const std::string TEST_OLD_ROOT = TEST_KVDB_ROOT + "/old";
static const std::string TEST_NEW_ROOT = TEST_KVDB_ROOT + "/new";
static const std::string TEST_TEMP_ROOT = TEST_KVDB_ROOT + "/temp";
static constexpr size_t KVDB_PAIR_COUNT = 2;
static constexpr int INVALID_SWAP_STEP = 99;
static const std::string HASH_A = "hashA";
static const std::string HASH_B = "hashB";
static const std::string OLD_YEAR_HASH = "5f796bfa83fcd52d" "829a2304cb7194119a6e6e84b8efdde115b26fbd424b8541";
static const std::string NEW_YEAR_HASH = "d1fceec62f61bcc5d3b48e9b01c80384ba4ab9c91eb68b13a573ccea03803e43";
static const std::string OLD_MONTH_HASH = "1bd52423fd08d9b97e0c93366e3f9747b17e5dc321a3f0e328273cbd3dca611a";
static const std::string NEW_MONTH_HASH = "3ddb6fb8b2fcb38d2f431e86bfb806dab771637860d6e86bb9430fa15df04248";

static const std::string PROD_NEW_KVDB_DIR = MEDIA_KVDB_DIR + "/kvdb";
static const std::string PROD_TEMP_ROOT_DIR = REVERSE_KVDB_TEMP_DIR;
static const std::string PROD_TEMP_KVDB_DIR = REVERSE_KVDB_TEMP_DIR + "/kvdb";
static const std::string PROD_KVDB_MARKER_PATH = PROD_NEW_KVDB_DIR + "/kvdb_reverse_restore_marker.xml";
static void RemoveTree(const std::string &path)
{
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
}

void KvStoreSwapOperatorTest::SetUpTestCase()
{
    ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(TEST_KVDB_ROOT));
}

void KvStoreSwapOperatorTest::TearDownTestCase()
{
    RemoveTree(TEST_KVDB_ROOT);
}

void KvStoreSwapOperatorTest::SetUp()
{
    ASSERT_EQ(MEDIA_KVDB_DIR, TEST_KVDB_ROOT + "/database");
    ASSERT_EQ(REVERSE_KVDB_TEMP_DIR, MEDIA_KVDB_DIR + "/media_kvdb_temp");
    ASSERT_EQ(ReverseCloneRestoreMarker::GetMarkerPath(ReverseCloneMarkerType::KVDB), PROD_KVDB_MARKER_PATH);
    RemoveTree(TEST_KVDB_ROOT);
    ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(PROD_NEW_KVDB_DIR));
    ClearKvdbStatusSequence();
    ASSERT_EQ(SettingsDataManager::SetKvDbCloseStatus("0"), E_OK);
}

void KvStoreSwapOperatorTest::TearDown()
{
    ClearKvdbStatusSequence();
    std::error_code ec;
    if (PROD_KVDB_MARKER_PATH == TEST_KVDB_ROOT + "/database/kvdb/kvdb_reverse_restore_marker.xml" &&
        ReverseCloneRestoreMarker::GetMarkerPath(ReverseCloneMarkerType::KVDB) == PROD_KVDB_MARKER_PATH &&
        std::filesystem::is_regular_file(PROD_KVDB_MARKER_PATH, ec)) {
        EXPECT_TRUE(ReverseCloneRestoreMarker::Delete(ReverseCloneMarkerType::KVDB));
    }
    RemoveTree(TEST_KVDB_ROOT);
    SettingsDataManager::SetKvDbCloseStatus("0");
}

static void CreateFileAt(const std::string &path)
{
    size_t lastSlash = path.find_last_of('/');
    if (lastSlash != std::string::npos) {
        ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(path.substr(0, lastSlash)));
    }
    std::ofstream file(path);
    ASSERT_TRUE(file.is_open());
    file << "test";
    ASSERT_TRUE(file.good());
}

static void CreateSingleVer(const std::string &base, const std::string &hash)
{
    CreateFileAt(base + "/" + hash + "/single_ver/main/gen_natural_store.db");
}

static bool FileExists(const std::string &base, const std::string &hash)
{
    return MediaPureFileUtils::IsFileExists(base + "/" + hash + "/single_ver/main/gen_natural_store.db");
}

static void CreateHashDir(const std::string &base, const std::string &hash)
{
    ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(base + "/" + hash));
}

static void SetTestBaseDirs(KvStoreSwapOperator &op)
{
    op.oldBaseDir_ = TEST_OLD_ROOT + "/kvdb";
    op.newBaseDir_ = TEST_NEW_ROOT + "/kvdb";
    op.tempBaseDir_ = TEST_TEMP_ROOT + "/kvdb";
}

static bool PathExists(const std::string &path)
{
    return MediaPureFileUtils::IsFileExists(path);
}

static bool SimulateSwapOnTestDirs(KvStoreSwapOperator &op)
{
    SetTestBaseDirs(op);
    CreateSingleVer(op.oldBaseDir_, OLD_YEAR_HASH);
    CreateSingleVer(op.oldBaseDir_, OLD_MONTH_HASH);
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateSingleVer(op.newBaseDir_, NEW_MONTH_HASH);
    return op.MatchHashDirectories() && op.RenameNewKvDbToTemp() && op.MoveOldKvDbToMaster();
}

HWTEST_F(KvStoreSwapOperatorTest, CleanupTempDir_NotExist_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    EXPECT_TRUE(op.CleanupTempDir());
}

HWTEST_F(KvStoreSwapOperatorTest, Swap_OldDirsEmpty_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(TEST_BACKUP_ROOT));
}

HWTEST_F(KvStoreSwapOperatorTest, Swap_NewDirsEmpty_001, TestSize.Level1)
{
    CreateHashDir(TEST_BACKUP_ROOT + CLONE_KVDB_BACKUP_DIR + "/kvdb", HASH_A);
    CreateHashDir(TEST_BACKUP_ROOT + CLONE_KVDB_BACKUP_DIR + "/kvdb", HASH_B);
    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(TEST_BACKUP_ROOT));
}

HWTEST_F(KvStoreSwapOperatorTest, Swap_NoMatch_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    CreateHashDir(op.oldBaseDir_, HASH_A);
    CreateHashDir(op.oldBaseDir_, HASH_B);
    CreateHashDir(op.newBaseDir_, "hashC");
    CreateHashDir(op.newBaseDir_, "hashD");
    EXPECT_FALSE(op.MatchHashDirectories());
    EXPECT_TRUE(op.hashPairs_.empty());
}

HWTEST_F(KvStoreSwapOperatorTest, Swap_AllSuccess_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    ASSERT_TRUE(SimulateSwapOnTestDirs(op));

    ASSERT_EQ(SettingsDataManager::SetKvDbCloseStatus("1"), E_OK);
    EXPECT_TRUE(op.NotifyMainProcessReopen());
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
    EXPECT_FALSE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
}

HWTEST_F(KvStoreSwapOperatorTest, Rollback_FromNone_Empty_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_.clear();
    EXPECT_TRUE(op.RestoreKvDbToInitialPosition());
}

HWTEST_F(KvStoreSwapOperatorTest, Rollback_AfterSwap_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    ASSERT_TRUE(SimulateSwapOnTestDirs(op));

    EXPECT_FALSE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));

    EXPECT_TRUE(op.RestoreKvDbToInitialPosition());
    EXPECT_TRUE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_FALSE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
}

HWTEST_F(KvStoreSwapOperatorTest, Probe_SettingsDataStub_001, TestSize.Level1)
{
    int32_t ret = SettingsDataManager::SetKvDbCloseStatus("0");
    EXPECT_EQ(ret, E_OK) << "settingsdata stub write failed";

    std::string value;
    ret = SettingsDataManager::GetKvDbCloseStatus(value);
    EXPECT_EQ(ret, E_OK) << "settingsdata stub read failed";
    EXPECT_EQ(value, "0");

    ret = SettingsDataManager::SetKvDbCloseStatus("1");
    EXPECT_EQ(ret, E_OK);
    ret = SettingsDataManager::GetKvDbCloseStatus(value);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(value, "1");
    SettingsDataManager::SetKvDbCloseStatus("0");
}

HWTEST_F(KvStoreSwapOperatorTest, Probe_SwapWithSettingsDataStub_001, TestSize.Level1)
{
    ASSERT_EQ(SettingsDataManager::SetKvDbCloseStatus("0"), E_OK);
    KvStoreSwapOperator op;
    EXPECT_TRUE(op.NotifyMainProcessClose());

    ASSERT_EQ(SettingsDataManager::SetKvDbCloseStatus("1"), E_OK);
    EXPECT_TRUE(op.NotifyMainProcessReopen());
}

HWTEST_F(KvStoreSwapOperatorTest, MatchHashDirectories_EmptyOld_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    CreateHashDir(op.newBaseDir_, HASH_A);
    EXPECT_FALSE(op.MatchHashDirectories());
}

HWTEST_F(KvStoreSwapOperatorTest, MatchHashDirectories_EmptyNew_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    CreateHashDir(op.oldBaseDir_, HASH_A);
    EXPECT_FALSE(op.MatchHashDirectories());
}

HWTEST_F(KvStoreSwapOperatorTest, MatchHashDirectories_EqualSet_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    CreateHashDir(op.oldBaseDir_, HASH_A);
    CreateHashDir(op.oldBaseDir_, HASH_B);
    CreateHashDir(op.newBaseDir_, HASH_A);
    CreateHashDir(op.newBaseDir_, HASH_B);
    EXPECT_TRUE(op.MatchHashDirectories());
    EXPECT_EQ(op.hashPairs_.size(), KVDB_PAIR_COUNT);
}

HWTEST_F(KvStoreSwapOperatorTest, MatchHashDirectories_KnownHashes_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    CreateHashDir(op.oldBaseDir_, OLD_YEAR_HASH);
    CreateHashDir(op.oldBaseDir_, OLD_MONTH_HASH);
    CreateHashDir(op.newBaseDir_, NEW_YEAR_HASH);
    CreateHashDir(op.newBaseDir_, NEW_MONTH_HASH);
    EXPECT_TRUE(op.MatchHashDirectories());
    EXPECT_EQ(op.hashPairs_.size(), KVDB_PAIR_COUNT);
}

HWTEST_F(KvStoreSwapOperatorTest, MatchHashDirectories_SizeMismatch_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    CreateHashDir(op.oldBaseDir_, HASH_A);
    CreateHashDir(op.newBaseDir_, "hashC");
    EXPECT_FALSE(op.MatchHashDirectories());
}

HWTEST_F(KvStoreSwapOperatorTest, MatchHashDirectories_PartialKnownHashes_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    CreateHashDir(op.oldBaseDir_, OLD_YEAR_HASH);
    CreateHashDir(op.newBaseDir_, NEW_YEAR_HASH);
    EXPECT_FALSE(op.MatchHashDirectories());
    EXPECT_TRUE(op.hashPairs_.empty());
}

HWTEST_F(KvStoreSwapOperatorTest, MoveKvDbDirectory_SrcMissing_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    std::string src = TEST_KVDB_ROOT + "/missing";
    std::string dst = TEST_KVDB_ROOT + "/dst/single_ver";
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(src));
    EXPECT_FALSE(op.MoveKvDbDirectory(src, dst));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(dst));
}

HWTEST_F(KvStoreSwapOperatorTest, MoveKvDbDirectory_DstParentCreateFail_001, TestSize.Level1)
{
    std::string blocked = TEST_KVDB_ROOT + "/blocked";
    CreateFileAt(blocked);
    std::string src = TEST_KVDB_ROOT + "/src/single_ver";
    CreateFileAt(src + "/main/gen_natural_store.db");

    KvStoreSwapOperator op;
    EXPECT_FALSE(op.MoveKvDbDirectory(src, blocked + "/child/single_ver"));
}

HWTEST_F(KvStoreSwapOperatorTest, MoveKvDbDirectory_CopyFallback_001, TestSize.Level1)
{
    std::string src = TEST_KVDB_ROOT + "/src/single_ver";
    std::string dst = TEST_KVDB_ROOT + "/dst/single_ver";
    CreateFileAt(src + "/main/gen_natural_store.db");
    CreateFileAt(dst + "/main/old.db");

    KvStoreSwapOperator op;
    EXPECT_TRUE(op.MoveKvDbDirectory(src, dst));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(src));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(dst + "/main/gen_natural_store.db"));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(dst + "/main/old.db"));
}

HWTEST_F(KvStoreSwapOperatorTest, RenameNewKvDbToTemp_MoveFail_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };

    EXPECT_FALSE(op.RenameNewKvDbToTemp());
}

HWTEST_F(KvStoreSwapOperatorTest, RenameNewKvDbToTemp_CreateTempFail_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateFileAt(op.tempBaseDir_);

    EXPECT_FALSE(op.RenameNewKvDbToTemp());
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
}

HWTEST_F(KvStoreSwapOperatorTest, MoveOldKvDbToMaster_MoveFail_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };

    EXPECT_FALSE(op.MoveOldKvDbToMaster());
}

HWTEST_F(KvStoreSwapOperatorTest, RestoreKvDbFromTempToMaster_MoveBack_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateSingleVer(op.tempBaseDir_, OLD_YEAR_HASH);

    EXPECT_TRUE(op.RestoreKvDbFromTempToMaster());
    EXPECT_TRUE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_FALSE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
}

HWTEST_F(KvStoreSwapOperatorTest, RestoreKvDbFromTempToMaster_Fail_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };

    EXPECT_FALSE(op.RestoreKvDbFromTempToMaster());
}

HWTEST_F(KvStoreSwapOperatorTest, RestoreKvDbToInitialPosition_Fail_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };

    EXPECT_FALSE(op.RestoreKvDbToInitialPosition());
}

HWTEST_F(KvStoreSwapOperatorTest, MatchHashDirectories_EqualSetSwapped_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    // Directory enumeration order is unspecified. Pass the reversed list explicitly.
    ASSERT_TRUE(op.MatchHashDirectoriesByEqualSet({ HASH_A, HASH_B }, { HASH_B, HASH_A }));
    ASSERT_EQ(op.hashPairs_.size(), KVDB_PAIR_COUNT);
    EXPECT_EQ(op.hashPairs_[0].oldHash, op.hashPairs_[0].newHash);
    EXPECT_EQ(op.hashPairs_[1].oldHash, op.hashPairs_[1].newHash);
}

HWTEST_F(KvStoreSwapOperatorTest, RestoreKvDbFromTempToMaster_MoveBackFail_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateSingleVer(op.tempBaseDir_, OLD_YEAR_HASH);
    CreateFileAt(op.oldBaseDir_ + "/" + OLD_YEAR_HASH);

    EXPECT_FALSE(op.RestoreKvDbFromTempToMaster());
    EXPECT_TRUE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
}

HWTEST_F(KvStoreSwapOperatorTest, RestoreKvDbToInitialPosition_PartialFail_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);

    EXPECT_FALSE(op.RestoreKvDbToInitialPosition());
    EXPECT_TRUE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
    EXPECT_FALSE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_FALSE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
}

HWTEST_F(KvStoreSwapOperatorTest, Rollback_FromMoveOldToMaster_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateSingleVer(op.tempBaseDir_, OLD_YEAR_HASH);
    ASSERT_EQ(SettingsDataManager::SetKvDbCloseStatus("1"), E_OK);
    op.failedStep_ = KvStoreSwapStep::MOVE_OLD_TO_MASTER;

    EXPECT_TRUE(op.Rollback());
    EXPECT_TRUE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_FALSE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
}

HWTEST_F(KvStoreSwapOperatorTest, Rollback_FromNotifyMainReopen_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateSingleVer(op.tempBaseDir_, OLD_YEAR_HASH);
    ASSERT_EQ(SettingsDataManager::SetKvDbCloseStatus("1"), E_OK);
    op.failedStep_ = KvStoreSwapStep::NOTIFY_MAIN_REOPEN;

    EXPECT_TRUE(op.Rollback());
    // Reopening the main process does not trigger a second move of the isolated stores.
    EXPECT_FALSE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
}

HWTEST_F(KvStoreSwapOperatorTest, Rollback_FromNone_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateSingleVer(op.tempBaseDir_, OLD_YEAR_HASH);
    op.failedStep_ = KvStoreSwapStep::NONE;

    EXPECT_TRUE(op.Rollback());
    EXPECT_TRUE(FileExists(op.oldBaseDir_, OLD_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_FALSE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
}

HWTEST_F(KvStoreSwapOperatorTest, Rollback_DefaultInvalidStep_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    SetTestBaseDirs(op);
    op.hashPairs_ = { { OLD_YEAR_HASH, NEW_YEAR_HASH } };
    CreateSingleVer(op.newBaseDir_, NEW_YEAR_HASH);
    CreateSingleVer(op.tempBaseDir_, OLD_YEAR_HASH);
    ASSERT_EQ(SettingsDataManager::SetKvDbCloseStatus("1"), E_OK);
    op.failedStep_ = static_cast<KvStoreSwapStep>(INVALID_SWAP_STEP);

    EXPECT_TRUE(op.Rollback());
    EXPECT_TRUE(FileExists(op.newBaseDir_, NEW_YEAR_HASH));
    EXPECT_TRUE(FileExists(op.tempBaseDir_, OLD_YEAR_HASH));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
}

static std::string BackupKvdbBase()
{
    return TEST_BACKUP_ROOT + CLONE_KVDB_BACKUP_DIR + "/kvdb";
}

HWTEST_F(KvStoreSwapOperatorTest, Swap_MatchHashDirsFail_NoMatch_001, TestSize.Level1)
{
    CreateHashDir(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH);
    CreateHashDir(PROD_NEW_KVDB_DIR, NEW_MONTH_HASH);
    CreateHashDir(BackupKvdbBase(), HASH_A);
    CreateHashDir(BackupKvdbBase(), HASH_B);

    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(TEST_BACKUP_ROOT));
    EXPECT_TRUE(op.hashPairs_.empty());
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
    EXPECT_EQ(op.oldBaseDir_, BackupKvdbBase());
    EXPECT_EQ(op.newBaseDir_, MEDIA_KVDB_DIR + "/kvdb");
    EXPECT_EQ(op.tempBaseDir_, REVERSE_KVDB_TEMP_DIR + "/kvdb");
}

HWTEST_F(KvStoreSwapOperatorTest, Swap_MatchHashDirsFail_PartialOld_001, TestSize.Level1)
{
    CreateHashDir(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH);
    CreateHashDir(PROD_NEW_KVDB_DIR, NEW_MONTH_HASH);
    CreateHashDir(BackupKvdbBase(), OLD_YEAR_HASH);

    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(TEST_BACKUP_ROOT));
    EXPECT_TRUE(op.hashPairs_.empty());
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
}

HWTEST_F(KvStoreSwapOperatorTest, Swap_MatchHashDirsFail_OldEmpty_NoSideEffect_001, TestSize.Level1)
{
    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(TEST_BACKUP_ROOT));
    EXPECT_TRUE(op.hashPairs_.empty());
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
}

static void CreateFileWithContent(const std::string &path, const std::string &content)
{
    size_t lastSlash = path.find_last_of('/');
    if (lastSlash != std::string::npos) {
        ASSERT_TRUE(MediaPureFileUtils::CreateDirectory(path.substr(0, lastSlash)));
    }
    std::ofstream file(path);
    ASSERT_TRUE(file.is_open());
    file << content;
    ASSERT_TRUE(file.good());
}

static void CreateSingleVerWithContent(const std::string &base, const std::string &hash, const std::string &content)
{
    CreateFileWithContent(base + "/" + hash + "/single_ver/main/gen_natural_store.db", content);
}

static std::string ReadSingleVerContent(const std::string &base, const std::string &hash)
{
    std::string path = base + "/" + hash + "/single_ver/main/gen_natural_store.db";
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return "";
    }
    std::string content;
    std::getline(ifs, content);
    return content;
}

static std::string ProdOldKvdbBase(const std::string &backupRestorePath)
{
    return backupRestorePath + CLONE_KVDB_BACKUP_DIR + "/kvdb";
}

static void SetupProdSwapDirs(const std::string &backupRestorePath)
{
    std::string oldBase = ProdOldKvdbBase(backupRestorePath);
    CreateSingleVerWithContent(oldBase, OLD_YEAR_HASH, "old_year");
    CreateSingleVerWithContent(oldBase, OLD_MONTH_HASH, "old_month");
    CreateSingleVerWithContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH, "new_year");
    CreateSingleVerWithContent(PROD_NEW_KVDB_DIR, NEW_MONTH_HASH, "new_month");
}

static void SetupProdSwapDirsOldEmpty(const std::string &backupRestorePath)
{
    std::string oldBase = ProdOldKvdbBase(backupRestorePath);
    CreateHashDir(oldBase, OLD_YEAR_HASH);
    CreateHashDir(oldBase, OLD_MONTH_HASH);
    CreateSingleVerWithContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH, "new_year");
    CreateSingleVerWithContent(PROD_NEW_KVDB_DIR, NEW_MONTH_HASH, "new_month");
}

class KvStoreSwapOperatorProdDirTest : public KvStoreSwapOperatorTest {
};

HWTEST_F(KvStoreSwapOperatorProdDirTest, Swap_ProdDirs_Success_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    SetupProdSwapDirs(backupRoot);
    SetKvdbStatusSequence({ "0", "1" });

    KvStoreSwapOperator op;
    EXPECT_TRUE(op.Swap(backupRoot));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);

    std::string oldBase = ProdOldKvdbBase(backupRoot);
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "old_year");
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_MONTH_HASH), "old_month");
    EXPECT_EQ(ReadSingleVerContent(PROD_TEMP_KVDB_DIR, OLD_YEAR_HASH), "new_year");
    EXPECT_EQ(ReadSingleVerContent(PROD_TEMP_KVDB_DIR, OLD_MONTH_HASH), "new_month");
    EXPECT_FALSE(PathExists(oldBase + "/" + OLD_YEAR_HASH + "/single_ver"));
    EXPECT_FALSE(PathExists(oldBase + "/" + OLD_MONTH_HASH + "/single_ver"));
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, Swap_ProdDirs_RenameNewToTempFail_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    SetupProdSwapDirs(backupRoot);
    CreateFileWithContent(PROD_TEMP_KVDB_DIR, "block");
    SetKvdbStatusSequence({ "0", "1" });

    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(backupRoot));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));

    std::string oldBase = ProdOldKvdbBase(backupRoot);
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "new_year");
    EXPECT_EQ(ReadSingleVerContent(oldBase, OLD_YEAR_HASH), "old_year");
    EXPECT_FALSE(PathExists(PROD_TEMP_KVDB_DIR));
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, Swap_ProdDirs_MoveOldToMasterFail_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    SetupProdSwapDirsOldEmpty(backupRoot);
    SetKvdbStatusSequence({ "0", "1" });

    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(backupRoot));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));

    std::string oldBase = ProdOldKvdbBase(backupRoot);
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "new_year");
    EXPECT_FALSE(PathExists(oldBase + "/" + OLD_YEAR_HASH + "/single_ver"));
    EXPECT_FALSE(PathExists(PROD_TEMP_KVDB_DIR));
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, Swap_ProdDirs_WriteMarkerFail_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    SetupProdSwapDirs(backupRoot);
    MediaPureFileUtils::CreateDirectory(PROD_KVDB_MARKER_PATH);
    CreateFileWithContent(PROD_KVDB_MARKER_PATH + "/blocker", "block");
    SetKvdbStatusSequence({ "0", "1" });

    KvStoreSwapOperator op;
    EXPECT_FALSE(op.Swap(backupRoot));
    EXPECT_EQ(op.failedStep_, KvStoreSwapStep::NONE);

    std::string oldBase = ProdOldKvdbBase(backupRoot);
    EXPECT_EQ(ReadSingleVerContent(oldBase, OLD_YEAR_HASH), "old_year");
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "new_year");
    EXPECT_FALSE(PathExists(PROD_TEMP_KVDB_DIR));
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH + "/blocker"));
}

static std::string ProdNewSingleVer(const std::string &hash)
{
    return PROD_NEW_KVDB_DIR + "/" + hash + "/single_ver";
}

static std::string ProdTempSingleVer(const std::string &hash)
{
    return PROD_TEMP_KVDB_DIR + "/" + hash + "/single_ver";
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, RestoreOriginalPositions_Success_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    SetupProdSwapDirs(backupRoot);
    SetKvdbStatusSequence({ "0", "1" });

    KvStoreSwapOperator op;
    ASSERT_TRUE(op.Swap(backupRoot));
    EXPECT_TRUE(op.RestoreOriginalPositions());

    EXPECT_EQ(ReadSingleVerContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH), "old_year");
    EXPECT_EQ(ReadSingleVerContent(ProdOldKvdbBase(backupRoot), OLD_MONTH_HASH), "old_month");
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "new_year");
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_MONTH_HASH), "new_month");
    EXPECT_FALSE(PathExists(PROD_TEMP_ROOT_DIR));
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
    EXPECT_EQ(op.oldBaseDir_, ProdOldKvdbBase(backupRoot));
    EXPECT_EQ(op.newBaseDir_, PROD_NEW_KVDB_DIR);
    EXPECT_EQ(op.tempBaseDir_, PROD_TEMP_KVDB_DIR);
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, RestoreOriginalPositions_RestoreFail_StillFinalizes_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    SetupProdSwapDirs(backupRoot);
    SetKvdbStatusSequence({ "0", "1" });

    KvStoreSwapOperator op;
    ASSERT_TRUE(op.Swap(backupRoot));
    RemoveTree(ProdTempSingleVer(OLD_YEAR_HASH));
    ASSERT_FALSE(PathExists(ProdTempSingleVer(OLD_YEAR_HASH)));
    EXPECT_FALSE(op.RestoreOriginalPositions());

    EXPECT_EQ(ReadSingleVerContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH), "old_year");
    EXPECT_FALSE(PathExists(ProdNewSingleVer(NEW_YEAR_HASH)));
    EXPECT_FALSE(PathExists(PROD_TEMP_ROOT_DIR));
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, RestoreOriginalPositionsForResume_TempMissing_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    CreateSingleVerWithContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH, "master_old");
    CreateSingleVerWithContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH, "old_year");
    ASSERT_TRUE(ReverseCloneRestoreMarker::Recreate(ReverseCloneMarkerType::KVDB));

    KvStoreSwapOperator op;
    EXPECT_TRUE(op.RestoreOriginalPositionsForResume(backupRoot));

    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "master_old");
    EXPECT_EQ(ReadSingleVerContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH), "old_year");
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
    EXPECT_FALSE(PathExists(PROD_TEMP_ROOT_DIR));
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, RestoreOriginalPositionsForResume_OldExists_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    CreateSingleVerWithContent(PROD_TEMP_KVDB_DIR, OLD_YEAR_HASH, "new_year");
    CreateSingleVerWithContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH, "old_year");
    CreateSingleVerWithContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH, "master_old");
    ASSERT_TRUE(ReverseCloneRestoreMarker::Recreate(ReverseCloneMarkerType::KVDB));

    KvStoreSwapOperator op;
    EXPECT_TRUE(op.RestoreOriginalPositionsForResume(backupRoot));

    // Both master and old already exist. A leftover temp store must not replace the master.
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "master_old");
    EXPECT_EQ(ReadSingleVerContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH), "old_year");
    EXPECT_FALSE(PathExists(ProdTempSingleVer(OLD_YEAR_HASH)));
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
    EXPECT_FALSE(PathExists(PROD_TEMP_ROOT_DIR));
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, RestoreOriginalPositionsForResume_OldMissing_001, TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    CreateSingleVerWithContent(PROD_TEMP_KVDB_DIR, OLD_YEAR_HASH, "new_year");
    CreateSingleVerWithContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH, "master_old");
    ASSERT_TRUE(ReverseCloneRestoreMarker::Recreate(ReverseCloneMarkerType::KVDB));

    KvStoreSwapOperator op;
    EXPECT_TRUE(op.RestoreOriginalPositionsForResume(backupRoot));

    EXPECT_EQ(ReadSingleVerContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH), "master_old");
    EXPECT_EQ(ReadSingleVerContent(PROD_NEW_KVDB_DIR, NEW_YEAR_HASH), "new_year");
    EXPECT_FALSE(PathExists(ProdTempSingleVer(OLD_YEAR_HASH)));
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
    EXPECT_FALSE(PathExists(PROD_TEMP_ROOT_DIR));
}

HWTEST_F(KvStoreSwapOperatorProdDirTest, RestoreOriginalPositionsForResume_MoveTempToMasterFail_001,
    TestSize.Level1)
{
    std::string backupRoot = TEST_BACKUP_ROOT;
    RemoveTree(backupRoot);
    CreateSingleVerWithContent(PROD_TEMP_KVDB_DIR, OLD_YEAR_HASH, "new_year");
    CreateSingleVerWithContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH, "old_year");
    CreateFileWithContent(PROD_NEW_KVDB_DIR + "/" + NEW_YEAR_HASH, "block");
    ASSERT_TRUE(ReverseCloneRestoreMarker::Recreate(ReverseCloneMarkerType::KVDB));

    KvStoreSwapOperator op;
    EXPECT_FALSE(op.RestoreOriginalPositionsForResume(backupRoot));

    EXPECT_EQ(ReadSingleVerContent(ProdOldKvdbBase(backupRoot), OLD_YEAR_HASH), "old_year");
    EXPECT_TRUE(PathExists(PROD_KVDB_MARKER_PATH));
    EXPECT_FALSE(PathExists(PROD_TEMP_ROOT_DIR));
}
} // namespace Media
} // namespace OHOS
