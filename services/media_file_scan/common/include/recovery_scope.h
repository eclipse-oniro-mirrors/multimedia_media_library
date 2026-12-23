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
#ifndef RECOVERY_SCOPE_H
#define RECOVERY_SCOPE_H

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include "operation_persistence.h"
#include "task_coordinator.h"

namespace OHOS::Media {
/*
 * Computes the recovery scope for a batch operation's restart repair: the
 * file IDs of interrupted (persisted, not-active) tasks and the file IDs of
 * currently-active tasks.
 */
class RecoveryScope {
public:
    RecoveryScope(const std::string &scene, Task::TaskType taskType);

    std::vector<Task::TaskId> GetRecoveredTaskIds() const;
    std::vector<std::string> GetRecoveredFileIds() const;
    std::unordered_set<int32_t> GetActiveFileIds() const;
    void CleanupRecovered() const;

private:
    static std::vector<Task::TaskId> ComputeRecoveredTaskIds(
        const OperationPersistence::TaskFileIdsMap &persisted,
        const std::vector<Task::TaskId> &activeTaskIds);

    std::string scene_;
    Task::TaskType taskType_;
    OperationPersistence::TaskFileIdsMap persisted_;
    std::vector<Task::TaskId> recoveredTaskIds_;
};
} // namespace OHOS::Media
#endif // RECOVERY_SCOPE_H
