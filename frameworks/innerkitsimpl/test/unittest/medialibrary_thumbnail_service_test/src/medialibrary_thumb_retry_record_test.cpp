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

#include "medialibrary_thumb_retry_record_test.h"

#include <cstdlib>
#include <memory>

#include "preferences.h"
#include "preferences_errno.h"
#include "preferences_helper.h"
#include "thumb_retry_record.h"

using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
constexpr const char *TEST_PREF_FILE = "/data/test/medialibrary_thumb_retry_record_test.xml";
} // namespace

void MedialibraryThumbRetryRecordTest::SetUpTestCase(void) {}

void MedialibraryThumbRetryRecordTest::TearDownTestCase(void) {}

void MedialibraryThumbRetryRecordTest::SetUp(void)
{
    int32_t ret = OHOS:NativePreferences::PreferencesHelper::DeletePreferences(TEST_PREF_FILE);
    if (ret != NativePreferences::E_OK) {
        GTEST_LOG_(WARNING) << "DeletePreferences failed, ret" << ret;
    }
}

void MedialibraryThumbRetryRecordTest::TearDown(void) {}

HWTEST_F(MedialibraryThumbRetryRecordTest, Record_test_001, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    EXPECT_EQ(record.Size(), 0);
    record.Record("1", RetryType::THUMB);
    EXPECT_EQ(record.Size(), 1);
    auto records = record.GetRecords(0);
    EXPECT_EQ(records.size(), 1);
    EXPECT_EQ(records[0].id, "1");
    EXPECT_EQ(records[0].type, RetryType::THUMB);
    EXPECT_GT(records[0].enqueueMs, 0);
}

HWTEST_F(MedialibraryThumbRetryRecordTest, Record_test_002, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    record.Record("1", RetryType::THUMB);
    record.Record("1", RetryType::THUMB);
    EXPECT_EQ(record.Size(), 1);
}

HWTEST_F(MedialibraryThumbRetryRecordTest, Record_test_003, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    record.Record("", RetryType::THUMB);
    record.Record("abc", RetryType::THUMB);
    EXPECT_EQ(record.Size(), 0);
}

HWTEST_F(MedialibraryThumbRetryRecordTest, Record_test_004, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    record.Record("1", RetryType::THUMB);
    record.Record("1", RetryType::LCD);
    record.Record("2", RetryType::LCD);
    EXPECT_EQ(record.Size(), 3);
    auto records = record.GetRecords(0);
    EXPECT_EQ(records.size(), 3);
    // GetRecords 顺序：先 thumb 后 lcd，各自按 id 字典序
    EXPECT_EQ(records[0].id, "1");
    EXPECT_EQ(records[0].type, RetryType::THUMB);
    EXPECT_EQ(records[1].id, "1");
    EXPECT_EQ(records[1].type, RetryType::LCD);
    EXPECT_EQ(records[2].id, "2");
    EXPECT_EQ(records[2].type, RetryType::LCD);
}

HWTEST_F(MedialibraryThumbRetryRecordTest, GetRecords_test_001, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    record.Record("1", RetryType::THUMB);
    record.Record("2", RetryType::THUMB);
    record.Record("3", RetryType::THUMB);
    auto records = record.GetRecords(2);
    EXPECT_EQ(records.size(), 2);
}

HWTEST_F(MedialibraryThumbRetryRecordTest, Remove_test_001, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    record.Record("1", RetryType::THUMB);
    record.Remove("1", RetryType::THUMB);
    EXPECT_EQ(record.Size(), 0);
    auto records = record.GetRecords(0);
    EXPECT_TRUE(records.empty());
}

HWTEST_F(MedialibraryThumbRetryRecordTest, Remove_test_002, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    record.Record("1", RetryType::THUMB);
    record.Record("1", RetryType::LCD);
    record.Remove("1", RetryType::THUMB);
    EXPECT_EQ(record.Size(), 1);
    auto records = record.GetRecords(0);
    EXPECT_EQ(records[0].type, RetryType::LCD);
}

HWTEST_F(MedialibraryThumbRetryRecordTest, Remove_test_003, TestSize.Level1)
{
    ThumbRetryRecord record(TEST_PREF_FILE);
    record.Remove("not_exist", RetryType::THUMB);
    EXPECT_EQ(record.Size(), 0);
}

// 持久化的是裸 id 列表（不含时间戳），重启加载后按加载时刻重新起算等待时长
HWTEST_F(MedialibraryThumbRetryRecordTest, Persist_test_001, TestSize.Level1)
{
    {
        ThumbRetryRecord record(TEST_PREF_FILE);
        record.Record("1", RetryType::THUMB);
        record.Record("2", RetryType::LCD);
    }
    ThumbRetryRecord reload(TEST_PREF_FILE);
    EXPECT_EQ(reload.Size(), 2);
    auto records = reload.GetRecords(0);
    EXPECT_EQ(records.size(), 2);
    EXPECT_EQ(records[0].id, "1");
    EXPECT_EQ(records[0].type, RetryType::THUMB);
    EXPECT_EQ(records[1].id, "2");
    EXPECT_EQ(records[1].type, RetryType::LCD);
    // 入队时间不持久化，恢复后为加载时刻
    EXPECT_GT(records[0].enqueueMs, 0);
}

HWTEST_F(MedialibraryThumbRetryRecordTest, Persist_test_002, TestSize.Level1)
{
    {
        ThumbRetryRecord record(TEST_PREF_FILE);
        record.Record("1", RetryType::THUMB);
        record.Record("2", RetryType::LCD);
        record.Remove("1", RetryType::THUMB);
    }
    ThumbRetryRecord reload(TEST_PREF_FILE);
    EXPECT_EQ(reload.Size(), 1);
    auto records = reload.GetRecords(0);
    EXPECT_EQ(records[0].id, "2");
    EXPECT_EQ(records[0].type, RetryType::LCD);
}

// 持久化内容被篡改/损坏时应防御性跳过畸形条目（非数字、空段），不影响合法条目
HWTEST_F(MedialibraryThumbRetryRecordTest, Persist_test_003, TestSize.Level1)
{
    int32_t errCode = 0;
    auto preferences = OHOS::NativePreferences::PreferencesHelper::GetPreferences(TEST_PREF_FILE, errCode);
    ASSERT_NE(preferences, nullptr);
    ASSERT_EQ(preferences->PutString("retry_thumb", "abc,12x,77,,8x9"), NativePreferences::E_OK);
    ASSERT_EQ(preferences->PutString("retry_lcd", "42,3f,"), NativePreferences::E_OK);
    ASSERT_EQ(preferences->FlushSync(), NativePreferences::E_OK);

    ThumbRetryRecord reload(TEST_PREF_FILE);
    EXPECT_EQ(reload.Size(), 2);
    auto records = reload.GetRecords(0);
    ASSERT_EQ(records.size(), 2);
    EXPECT_EQ(records[0].id, "77");
    EXPECT_EQ(records[0].type, RetryType::THUMB);
    EXPECT_EQ(records[1].id, "42");
    EXPECT_EQ(records[1].type, RetryType::LCD);
}
} // namespace Media
} // namespace OHOS
