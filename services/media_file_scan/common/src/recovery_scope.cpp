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
#define MLOG_TAG "RecoveryScope"

#include "recovery_scope.h"

#include <unordered_set>

#include "media_log.h"
#include "media_string_utils.h"
#include "operation_persistence.h"
#include "task_coordinator.h"

namespace OHOS::Media {
namespace {
std::unordered_set<int32_t> ToFileIdSet(const std::vector<std::string> &fileIds)
{
    std::unordered_set<int32_t> fileIdSet;
    for (const auto &fileId : fileIds) {
        int value = 0;
        CHECK_AND_CONTINUE(MediaStringUtils::ConvertToInt(fileId, value));
        fileIdSet.insert(value);
    }
    return fileIdSet;
}
} // namespace

std::vector<Task::TaskId> RecoveryScope::ComputeRecoveredTaskIds(
    const OperationPersistence::TaskFileIdsMap &persisted,
    const std::vector<Task::TaskId> &activeTaskIds)
{
    std::unordered_set<Task::TaskId> activeSet(activeTaskIds.begin(), activeTaskIds.end());
    std::vector<Task::TaskId> recovered;
    recovered.reserve(persisted.size());
    for (const auto &[taskId, fileIds] : persisted) {
        CHECK_AND_CONTINUE(activeSet.count(taskId) == 0);
        recovered.push_back(taskId);
    }
    return recovered;
}

RecoveryScope::RecoveryScope(const std::string &scene, Task::TaskType taskType)
    : scene_(scene), taskType_(taskType)
{
    persisted_ = OperationPersistence::LoadAll(scene_);
    auto activeTaskIds = Task::TaskCoordinator::GetInstance().GetActiveTaskIds(taskType_);
    recoveredTaskIds_ = ComputeRecoveredTaskIds(persisted_, activeTaskIds);
    MEDIA_INFO_LOG("RecoveryScope: scene=%{public}s, persisted=%{public}zu, active=%{public}zu, "
        "recovered=%{public}zu", scene_.c_str(), persisted_.size(), activeTaskIds.size(), recoveredTaskIds_.size());
}

std::vector<Task::TaskId> RecoveryScope::GetRecoveredTaskIds() const
{
    return recoveredTaskIds_;
}

std::vector<std::string> RecoveryScope::GetRecoveredFileIds() const
{
    std::unordered_set<Task::TaskId> recoveredSet(recoveredTaskIds_.begin(), recoveredTaskIds_.end());
    std::vector<std::string> fileIds;
    for (const auto &[taskId, ids] : persisted_) {
        CHECK_AND_CONTINUE(recoveredSet.count(taskId) > 0);
        fileIds.insert(fileIds.end(), ids.begin(), ids.end());
    }
    return fileIds;
}

std::unordered_set<int32_t> RecoveryScope::GetActiveFileIds() const
{
    auto activeTaskIds = Task::TaskCoordinator::GetInstance().GetActiveTaskIds(taskType_);
    std::unordered_set<Task::TaskId> activeSet(activeTaskIds.begin(), activeTaskIds.end());
    auto current = OperationPersistence::LoadAll(scene_);
    std::vector<std::string> activeFileIds;
    for (const auto &[taskId, ids] : current) {
        CHECK_AND_CONTINUE(activeSet.count(taskId) > 0);
        activeFileIds.insert(activeFileIds.end(), ids.begin(), ids.end());
    }
    return ToFileIdSet(activeFileIds);
}

void RecoveryScope::CleanupRecovered() const
{
    for (const auto &taskId : recoveredTaskIds_) {
        OperationPersistence::Remove(scene_, taskId);
    }
}
} // namespace OHOS::Media
