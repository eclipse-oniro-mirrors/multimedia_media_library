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
#ifndef TASK_COORDINATOR_H
#define TASK_COORDINATOR_H

#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace OHOS::Media::Task {

enum class TaskType {
    CONSISTENCY_CHECK,
    LAKE_HIDE,
    CLONE,
    LAKE_STARTUP_REPAIR,
};

// UUID string identifying a task across process restarts.
using TaskId = std::string;

struct TaskInfo {
    TaskType type;
    int64_t startTime;
};

class TaskCoordinator {
public:
    static TaskCoordinator& GetInstance();
    TaskId StartTask(TaskType type);
    void FinishTask(TaskId taskId);
    bool CanStartTask(TaskType type);
    bool TryStartTask(TaskType type, TaskId& taskId);
    std::vector<TaskId> GetActiveTaskIds(TaskType type);

private:
    TaskCoordinator() = default;
    TaskCoordinator(const TaskCoordinator&) = delete;
    TaskCoordinator& operator=(const TaskCoordinator&) = delete;

    TaskId StartTaskLocked(TaskType type);
    bool CanStartTaskLocked(TaskType type);
    void ClearExpiredTasksLocked();

    std::mutex mutex_;
    std::unordered_map<TaskId, TaskInfo> tasks_;
};

class TaskGuard {
public:
    explicit TaskGuard(TaskType type);
    ~TaskGuard();
    TaskGuard(const TaskGuard&) = delete;
    TaskGuard& operator=(const TaskGuard&) = delete;
    TaskGuard(TaskGuard&&) = delete;
    TaskGuard& operator=(TaskGuard&&) = delete;

    TaskId GetTaskId() const;

private:
    TaskId taskId_;
};
} // namespace OHOS::Media::Task
#endif // TASK_COORDINATOR_H
