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

#define MLOG_TAG "OperationPersistenceTest"

#include "operation_persistence_test.h"

#include "operation_persistence.h"

namespace OHOS {
namespace Media {
using namespace testing::ext;

void OperationPersistenceTest::SetUpTestCase() {}
void OperationPersistenceTest::TearDownTestCase() {}
void OperationPersistenceTest::SetUp() {}
void OperationPersistenceTest::TearDown() {}

// Serialize/Deserialize are private static; -fno-access-control enables direct calls.

/**
 * @tc.name: Serialize_RoundTrip_001
 * @tc.desc: serialize then deserialize preserves the map
 * @tc.type: FUNC
 */
HWTEST_F(OperationPersistenceTest, Serialize_RoundTrip_001, TestSize.Level1)
{
    OperationPersistence::TaskFileIdsMap map = {{"t1", {"1", "2"}}, {"t2", {"3"}}};
    auto str = OperationPersistence::Serialize(map);
    EXPECT_FALSE(str.empty());
    EXPECT_EQ(str.front(), '{');
    auto parsed = OperationPersistence::Deserialize(str);
    EXPECT_EQ(parsed.size(), 2u);
    std::vector<std::string> expectedT1 = {"1", "2"};
    std::vector<std::string> expectedT2 = {"3"};
    EXPECT_EQ(parsed["t1"], expectedT1);
    EXPECT_EQ(parsed["t2"], expectedT2);
}

/**
 * @tc.name: Deserialize_Empty_001
 * @tc.desc: empty string yields an empty map
 * @tc.type: FUNC
 */
HWTEST_F(OperationPersistenceTest, Deserialize_Empty_001, TestSize.Level1)
{
    auto parsed = OperationPersistence::Deserialize("");
    EXPECT_TRUE(parsed.empty());
}

/**
 * @tc.name: Deserialize_InvalidJson_001
 * @tc.desc: a string starting with '{' that is not valid JSON yields an empty map
 * @tc.type: FUNC
 */
HWTEST_F(OperationPersistenceTest, Deserialize_InvalidJson_001, TestSize.Level1)
{
    auto parsed = OperationPersistence::Deserialize("{not valid json");
    EXPECT_TRUE(parsed.empty());
}

/**
 * @tc.name: Serialize_Empty_001
 * @tc.desc: serializing an empty map yields "{}"
 * @tc.type: FUNC
 */
HWTEST_F(OperationPersistenceTest, Serialize_Empty_001, TestSize.Level1)
{
    OperationPersistence::TaskFileIdsMap map;
    auto str = OperationPersistence::Serialize(map);
    EXPECT_EQ(str, "{}");
}
} // namespace Media
} // namespace OHOS
