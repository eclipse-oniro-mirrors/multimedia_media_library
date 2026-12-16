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
    EXPECT_FALSE(id.empty());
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
    EXPECT_FALSE(id.empty());
    EXPECT_FALSE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
    tc.FinishTask(id);
}

/**
 * @tc.name: CanStartTask_StartupRepairBlocksConsistencyCheck_001
 * @tc.desc: LAKE_STARTUP_REPAIR blocks CONSISTENCY_CHECK (cross-type conflict)
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_StartupRepairBlocksConsistencyCheck_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::LAKE_STARTUP_REPAIR);
    EXPECT_FALSE(id.empty());
    EXPECT_FALSE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
    tc.FinishTask(id);
}

/**
 * @tc.name: CanStartTask_LakeHideNotBlockedByStartupRepair_001
 * @tc.desc: LAKE_HIDE is not blocked by LAKE_STARTUP_REPAIR (hide runs concurrently with repair)
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, CanStartTask_LakeHideNotBlockedByStartupRepair_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto repairId = tc.StartTask(Task::TaskType::LAKE_STARTUP_REPAIR);
    // LAKE_HIDE is not a key of TASK_CONFLICTS -> always allowed
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::LAKE_HIDE));
    tc.FinishTask(repairId);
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
 * @tc.desc: TryStartTask succeeds when no conflict, returns non-empty taskId
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, TryStartTask_Success_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    Task::TaskId taskId;
    EXPECT_TRUE(tc.TryStartTask(Task::TaskType::CONSISTENCY_CHECK, taskId));
    EXPECT_FALSE(taskId.empty());
    tc.FinishTask(taskId);
}

/**
 * @tc.name: TryStartTask_BlockedByConflict_001
 * @tc.desc: TryStartTask fails when conflict exists, returns empty taskId
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, TryStartTask_BlockedByConflict_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto id = tc.StartTask(Task::TaskType::LAKE_HIDE);
    Task::TaskId taskId = "dummy";
    EXPECT_FALSE(tc.TryStartTask(Task::TaskType::CONSISTENCY_CHECK, taskId));
    EXPECT_TRUE(taskId.empty());
    tc.FinishTask(id);
}

// FinishTask

/**
 * @tc.name: FinishTask_Idempotent_001
 * @tc.desc: FinishTask with empty or unknown taskId is a no-op
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, FinishTask_Idempotent_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    tc.FinishTask("");
    tc.FinishTask("unknown-task-id");
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}

// GetActiveTaskIds

/**
 * @tc.name: GetActiveTaskIds_ReturnsOnlyMatchingType_001
 * @tc.desc: GetActiveTaskIds returns only tasks of the requested type
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, GetActiveTaskIds_ReturnsOnlyMatchingType_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    auto hideId = tc.StartTask(Task::TaskType::LAKE_HIDE);
    auto repairId = tc.StartTask(Task::TaskType::LAKE_STARTUP_REPAIR);
    auto hideIds = tc.GetActiveTaskIds(Task::TaskType::LAKE_HIDE);
    EXPECT_EQ(hideIds.size(), 1u);
    EXPECT_EQ(hideIds[0], hideId);
    auto repairIds = tc.GetActiveTaskIds(Task::TaskType::LAKE_STARTUP_REPAIR);
    EXPECT_EQ(repairIds.size(), 1u);
    EXPECT_EQ(repairIds[0], repairId);
    EXPECT_EQ(tc.GetActiveTaskIds(Task::TaskType::CONSISTENCY_CHECK).size(), 0u);
    tc.FinishTask(hideId);
    tc.FinishTask(repairId);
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
 * @tc.desc: Multiple TaskGuards: all release -> CanStartTask true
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

/**
 * @tc.name: TaskGuard_GetTaskId_001
 * @tc.desc: TaskGuard::GetTaskId returns a non-empty id registered as active
 * @tc.type: FUNC
 */
HWTEST_F(TaskCoordinatorTest, TaskGuard_GetTaskId_001, TestSize.Level1)
{
    auto& tc = Task::TaskCoordinator::GetInstance();
    Task::TaskId guardTaskId;
    {
        Task::TaskGuard guard(Task::TaskType::LAKE_HIDE);
        guardTaskId = guard.GetTaskId();
        EXPECT_FALSE(guardTaskId.empty());
        auto active = tc.GetActiveTaskIds(Task::TaskType::LAKE_HIDE);
        bool found = false;
        for (const auto& id : active) {
            if (id == guardTaskId) { found = true; break; }
        }
        EXPECT_TRUE(found);
    }
    // After scope exit, the guard's taskId is no longer active
    auto active = tc.GetActiveTaskIds(Task::TaskType::LAKE_HIDE);
    bool stillFound = false;
    for (const auto& id : active) {
        if (id == guardTaskId) { stillFound = true; break; }
    }
    EXPECT_FALSE(stillFound);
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
    EXPECT_FALSE(id.empty());
    // LAKE_HIDE/CLONE/LAKE_STARTUP_REPAIR are not keys of TASK_CONFLICTS
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::LAKE_HIDE));
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CLONE));
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::LAKE_STARTUP_REPAIR));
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
    EXPECT_FALSE(id.empty());
    // Backdate start time beyond the 72h timeout (private member, -fno-access-control)
    tc.tasks_[id].startTime -= EXPIRED_TIMEOUT;
    // Expired task is cleared, CONSISTENCY_CHECK is allowed and stays allowed
    EXPECT_TRUE(tc.CanStartTask(Task::TaskType::CONSISTENCY_CHECK));
}
} // namespace Media
} // namespace OHOS
