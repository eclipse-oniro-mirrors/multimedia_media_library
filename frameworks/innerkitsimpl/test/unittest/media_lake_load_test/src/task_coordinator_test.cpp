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

#define MLOG_TAG "TaskCoordinatorTest"

#include "task_coordinator_test.h"

#include "task_coordinator.h"

namespace OHOS {
namespace Media {
using namespace testing::ext;

void TaskCoordinatorTest::SetUpTestCase() {}
void TaskCoordinatorTest::TearDownTestCase() {}
void TaskCoordinatorTest::SetUp() {}
void TaskCoordinatorTest::TearDown() {}

// CanStartTask

/**
 * @tc.name: CanStartTask_NoTasks_True_001
 * @tc.desc: CanStartTask returns true when no tasks registered
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_NoTasks_True_001, TestSize.Level1)
{
    EXPECT_TRUE(Task::TaskCoordinator::GetInstance().CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}

/**
 * @tc.name: CanStartTask_SelfConflict_False_001
 * @tc.desc: CanStartTask returns false after same type task started
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_SelfConflict_False_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::CONSISTENCY_CHECK);
    EXPECT_FALSE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
    tc.FinishTask(id);
}

/**
 * @tc.name: CanStartTask_CrossConflict_False_001
 * @tc.desc: LAKE_HIDE blocks CONSISTENCY_CHECK (cross-type conflict)
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_CrossConflict_False_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::LAKE_HIDE);
    EXPECT_FALSE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
    tc.FinishTask(id);
}

/**
 * @tc.name: CanStartTask_AfterFinish_True_001
 * @tc.desc: CanStartTask returns true after task finished
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_AfterFinish_True_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::LAKE_HIDE);
    tc.FinishTask(id);
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}

// TryStartTask

/**
 * @tc.name: TryStartTask_Success_001
 * @tc.desc: TryStartTask succeeds when no conflict, returns non-zero taskId
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, TryStartTask_Success_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    Task::TaskId taskId = 0;
    EXPECT_TRUE(tc.TryStartTask(Task::TaskType::CONSISTENCY_CHECK, taskId));
    EXPECT_NE(taskId, 0);
    tc.FinishTask(taskId);
}

/**
 * @tc.name: TryStartTask_BlockedByConflict_001
 * @tc.desc: TryStartTask fails when conflict exists, returns taskId=0
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, TryStartTask_BlockedByConflict_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::LAKE_HIDE);
    Task::TaskId taskId = 999;
    EXPECT_FALSE(tc.TryStartTask(Task::TaskType::CONSISTENCY_CHECK, taskId));
    EXPECT_EQ(taskId, 0);
    tc.FinishTask(id);
}

// FinishTask

/**
 * @tc.name: FinishTask_Idempotent_001
 * @tc.desc: FinishTask with id=0 or unknown id is a no-op
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, FinishTask_Idempotent_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    tc.FinishTask(0);
    tc.FinishTask(99999);
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}

// TaskGuard

/**
 * @tc.name: TaskGuard_Raii_001
 * @tc.desc: TaskGuard registers on construct, releases on destruct
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, TaskGuard_Raii_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
    {
        Task::TaskGuard guard(Task::TaskType::LAKE_HIDE);
        EXPECT_FALSE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
    }
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}

/**
 * @tc.name: TaskGuard_Multiple_001
 * @tc.desc: Multiple TaskGuards: all release → CanStartTask true
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, TaskGuard_Multiple_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    {
        Task::TaskGuard g1(Task::TaskType::LAKE_HIDE);
        {
            Task::TaskGuard g2(Task::TaskType::LAKE_HIDE);
            EXPECT_FALSE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
        }
        EXPECT_FALSE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
    }
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}

// Non-conflict type (not a key of TASK_CONFLICTS)

/**
 * @tc.name: CanStartTask_NonConflictType_True_001
 * @tc.desc: types not registered in TASK_CONFLICTS always return true, even with tasks running
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_NonConflictType_True_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::CONSISTENCY_CHECK);
    EXPECT_NE(id, 0);
    // LAKE_HIDE/CLONE are not keys of TASK_CONFLICTS
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::LAKE_HIDE));
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CLONE));
    tc.FinishTask(id);
}

// ClearExpiredTasksLocked

/**
 * @tc.name: CanStartTask_ExpiredLakeHideTaskCleared_001
 * @tc.desc: LAKE_HIDE task older than timeout is cleared before conflict check
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_ExpiredLakeHideTaskCleared_001, TestSize.Level1)
{
    constexpr int64_t EXPIRED_TIMEOUT = 120 * 60 * 60 * 1000;
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::LAKE_HIDE);
    EXPECT_NE(id, 0);
    // Backdate start time beyond the 2h timeout (private member, -fno-access-control)
    tc.tasks_[id].startTime -= EXPIRED_TIMEOUT;
    // Expired task is cleared, CONSISTENCY_CHECK is allowed and stays allowed
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}
} // namespace Media
} // namespace OHOS
