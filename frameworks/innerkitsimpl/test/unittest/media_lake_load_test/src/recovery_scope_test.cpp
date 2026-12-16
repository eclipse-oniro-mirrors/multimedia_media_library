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

#define MLOG_TAG "RecoveryScopeTest"

#include "recovery_scope_test.h"

#include "operation_persistence.h"
#include "recovery_scope.h"
#include "task_coordinator.h"

namespace OHOS {
namespace Media {
using namespace testing::ext;

void RecoveryScopeTest::SetUpTestCase() {}
void RecoveryScopeTest::TearDownTestCase() {}
void RecoveryScopeTest::SetUp() {}
void RecoveryScopeTest::TearDown() {}

// ComputeRecoveredTaskIds is a private static method; -fno-access-control
// (set in BUILD.gn cflags) enables direct calls. Pure, no I/O.

/**
 * @tc.name: ComputeRecoveredTaskIds_Empty_001
 * @tc.desc: empty persisted and active -> empty recovered
 * @tc.type: FUNC
 */
HWTEST_F(RecoveryScopeTest, ComputeRecoveredTaskIds_Empty_001, TestSize.Level1)
{
    OperationPersistence::TaskFileIdsMap persisted;
    std::vector<Task::TaskId> active;
    auto recovered = RecoveryScope::ComputeRecoveredTaskIds(persisted, active);
    EXPECT_TRUE(recovered.empty());
}

/**
 * @tc.name: ComputeRecoveredTaskIds_NoneActive_001
 * @tc.desc: all persisted tasks recovered when none active
 * @tc.type: FUNC
 */
HWTEST_F(RecoveryScopeTest, ComputeRecoveredTaskIds_NoneActive_001, TestSize.Level1)
{
    OperationPersistence::TaskFileIdsMap persisted = {{"t1", {"1", "2"}}, {"t2", {"3"}}};
    std::vector<Task::TaskId> active;
    auto recovered = RecoveryScope::ComputeRecoveredTaskIds(persisted, active);
    EXPECT_EQ(recovered.size(), 2u);
}

/**
 * @tc.name: ComputeRecoveredTaskIds_OneActive_001
 * @tc.desc: active task excluded from recovered
 * @tc.type: FUNC
 */
HWTEST_F(RecoveryScopeTest, ComputeRecoveredTaskIds_OneActive_001, TestSize.Level1)
{
    OperationPersistence::TaskFileIdsMap persisted = {{"t1", {"1", "2"}}, {"t2", {"3"}}};
    std::vector<Task::TaskId> active = {"t1"};
    auto recovered = RecoveryScope::ComputeRecoveredTaskIds(persisted, active);
    ASSERT_EQ(recovered.size(), 1u);
    EXPECT_EQ(recovered[0], "t2");
}

/**
 * @tc.name: ComputeRecoveredTaskIds_AllActive_001
 * @tc.desc: all persisted tasks active -> none recovered
 * @tc.type: FUNC
 */
HWTEST_F(RecoveryScopeTest, ComputeRecoveredTaskIds_AllActive_001, TestSize.Level1)
{
    OperationPersistence::TaskFileIdsMap persisted = {{"t1", {"1"}}, {"t2", {"2"}}};
    std::vector<Task::TaskId> active = {"t1", "t2"};
    auto recovered = RecoveryScope::ComputeRecoveredTaskIds(persisted, active);
    EXPECT_TRUE(recovered.empty());
}

/**
 * @tc.name: ComputeRecoveredTaskIds_ActiveNotInPersisted_001
 * @tc.desc: an active task not in the persisted map does not affect recovered
 * @tc.type: FUNC
 */
HWTEST_F(RecoveryScopeTest, ComputeRecoveredTaskIds_ActiveNotInPersisted_001, TestSize.Level1)
{
    OperationPersistence::TaskFileIdsMap persisted = {{"t1", {"1"}}};
    std::vector<Task::TaskId> active = {"unknown"};
    auto recovered = RecoveryScope::ComputeRecoveredTaskIds(persisted, active);
    ASSERT_EQ(recovered.size(), 1u);
    EXPECT_EQ(recovered[0], "t1");
}
} // namespace Media
} // namespace OHOS
