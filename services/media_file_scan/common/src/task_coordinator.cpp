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
#include "task_coordinator.h"

#include <cinttypes>

#include "media_log.h"
#include "media_time_utils.h"

namespace OHOS::Media::Task {
namespace {
const std::map<TaskType, std::set<TaskType>> TASK_CONFLICTS = {
    {TaskType::CONSISTENCY_CHECK, {
        TaskType::CONSISTENCY_CHECK,
        TaskType::LAKE_HIDE,
        TaskType::CLONE,
    }},
};

const std::map<TaskType, int64_t> TASK_TIMEOUTS = {
    {TaskType::LAKE_HIDE, 72 * 60 * 60 * 1000},
};
}

TaskCoordinator& TaskCoordinator::GetInstance()
{
    static TaskCoordinator instance;
    return instance;
}

TaskId TaskCoordinator::StartTask(TaskType type)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return StartTaskLocked(type);
}

TaskId TaskCoordinator::StartTaskLocked(TaskType type)
{
    TaskId taskId = ++nextTaskId_;
    tasks_.emplace(taskId, TaskInfo {type, MediaTimeUtils::UTCTimeMilliSeconds()});
    MEDIA_INFO_LOG("StartTask type: %{public}d, taskId: %{public}" PRIu64, static_cast<int32_t>(type), taskId);
    return taskId;
}

void TaskCoordinator::FinishTask(TaskId taskId)
{
    if (taskId == 0) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    tasks_.erase(taskId);
    MEDIA_INFO_LOG("FinishTask taskId: %{public}" PRIu64, taskId);
}

bool TaskCoordinator::CanStartTask(TaskType type)
{
    std::lock_guard<std::mutex> lock(mutex_);
    ClearExpiredTasksLocked();
    return CanStartTaskLocked(type);
}

bool TaskCoordinator::CanStartTaskLocked(TaskType type)
{
    auto it = TASK_CONFLICTS.find(type);
    if (it == TASK_CONFLICTS.end()) {
        return true;
    }
    for (const auto& [taskId, info] : tasks_) {
        if (it->second.count(info.type) > 0) {
            MEDIA_DEBUG_LOG("CanStartTask blocked, type: %{public}d, blocking type: %{public}d, taskId: "
                "%{public}" PRIu64, static_cast<int32_t>(type), static_cast<int32_t>(info.type), taskId);
            return false;
        }
    }
    return true;
}

bool TaskCoordinator::TryStartTask(TaskType type, TaskId& taskId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    ClearExpiredTasksLocked();
    if (!CanStartTaskLocked(type)) {
        taskId = 0;
        return false;
    }
    taskId = StartTaskLocked(type);
    return true;
}

void TaskCoordinator::ClearExpiredTasksLocked()
{
    int64_t now = MediaTimeUtils::UTCTimeMilliSeconds();
    for (auto it = tasks_.begin(); it != tasks_.end();) {
        const auto& info = it->second;
        auto config = TASK_TIMEOUTS.find(info.type);
        if (config != TASK_TIMEOUTS.end() && now - info.startTime >= config->second) {
            MEDIA_WARN_LOG("ClearExpiredTasks taskId: %{public}" PRIu64 ", type: %{public}d, duration: "
                "%{public}" PRId64 ", threshold: %{public}" PRId64,
                it->first, static_cast<int32_t>(info.type), now - info.startTime, config->second);
            it = tasks_.erase(it);
        } else {
            ++it;
        }
    }
}

TaskGuard::TaskGuard(TaskType type)
    : taskId_(TaskCoordinator::GetInstance().StartTask(type))
{
}

TaskGuard::~TaskGuard()
{
    TaskCoordinator::GetInstance().FinishTask(taskId_);
}
} // namespace OHOS::Media::Task
