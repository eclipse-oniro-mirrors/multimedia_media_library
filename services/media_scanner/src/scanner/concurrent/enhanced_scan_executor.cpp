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

#define MLOG_TAG "EnhancedScanExecutor"

#include "enhanced_scan_executor.h"

#include "media_log.h"
#include "medialibrary_errno.h"
#include "scan_strategy_manager.h"

namespace OHOS {
namespace Media {

EnhancedScanExecutor::EnhancedScanExecutor()
{
    deduplicator_ = std::make_shared<ScanTaskDeduplicator>();
}

EnhancedScanExecutor::~EnhancedScanExecutor()
{
    Stop();
    MEDIA_INFO_LOG("EnhancedScanExecutor destroyed");
}

ScanSubmitResult EnhancedScanExecutor::Submit(const std::shared_ptr<ScanTaskContext>& task)
{
    if (task == nullptr || deduplicator_ == nullptr) {
        MEDIA_ERR_LOG("Submit: invalid state");
        return ScanSubmitResult::REJECTED;
    }

    // bug54: running_ 的 check(!running_) 与置位(running_=true)分离，与 Stop 的置位交错时可
    // 覆盖 Stop 状态并复位 stopFlag_，复活已关停的执行器。compare_exchange 将条件置位合并为
    // 单条原子指令：仅当确实从未运行态转出时才复位 stopFlag_，与 Stop 的 CAS 在全序上互斥。
    bool expected = false;
    if (running_.compare_exchange_strong(expected, true)) {
        stopFlag_.store(false, std::memory_order_relaxed);
    }

    ScanSubmitResult result = deduplicator_->SubmitTask(task);
    if (result == ScanSubmitResult::EXECUTING && task->config.GetExecutionMode() == ScanExecutionMode::ASYNC) {
        std::lock_guard<std::mutex> lock(queueMutex_);
        globalTaskQueue_.push(task);
    }

    MEDIA_INFO_LOG("result %{public}d, globalTask count: %{public}zu, config %{public}s",
        static_cast<int32_t>(result), globalTaskQueue_.size(), task->config.ToString().c_str());

    return result;
}

void EnhancedScanExecutor::StartSync(const std::shared_ptr<ScanTaskContext>& task)
{
    if (task == nullptr) {
        MEDIA_ERR_LOG("StartSync: task is nullptr");
        return;
    }

    ExecuteTask(task);
    HandleTaskCompletion(task);

    MEDIA_INFO_LOG("completed (fileId %{public}d)", task->config.GetDefaultScanInfo().GetFileId());
}

void EnhancedScanExecutor::StartAsync()
{
    // bug54: 与 Submit 同构的 check-then-set 竞态：StartAsync 可与 Stop 并发交错，原实现在
    // check 通过后由 Stop 置 running_=false，本线程再回写 running_=true + stopFlag_=false，
    // 复活已关停的执行器。compare_exchange 原子化条件置位，与 Stop 的 CAS 互斥。
    bool expected = false;
    if (running_.compare_exchange_strong(expected, true)) {
        stopFlag_.store(false, std::memory_order_relaxed);
    }

    std::lock_guard<std::mutex> lock(queueMutex_);

    if (activeThreadCount_.load() < MAX_THREAD_COUNT && !globalTaskQueue_.empty()) {
        auto self = shared_from_this();
        std::thread([self] {
            self->WorkerThread();
        }).detach();
        activeThreadCount_++;
    }

    MEDIA_INFO_LOG("EnhancedScanExecutor started (active %{public}zu)", activeThreadCount_.load());
}

void EnhancedScanExecutor::Stop()
{
    // bug54: 原实现 check(!running_)/置 stopFlag_/置 running_=false 三步分离，与 Submit/StartAsync
    // 的 check-then-set 交错时可被后者的 running_=true + stopFlag_=false 覆盖，复活已关停的执行器。
    // 改为先 CAS 占用"运行态转出权"（失败说明本就不在运行态，直接早退），成功后再拉停止位：
    // Stop 的 CAS 与 Submit/StartAsync 的 CAS 在 running_ 上全序互斥，拉高 stopFlag_ 后不可能再被
    // 并发 Submit/StartAsync 复位。
    bool expected = true;
    if (!running_.compare_exchange_strong(expected, false)) {
        MEDIA_WARN_LOG("Stop: executor not running");
        return;
    }

    stopFlag_.store(true, std::memory_order_relaxed);
    ClearAllTasks();

    {
        std::unique_lock<std::mutex> lock(queueMutex_);
        threadCv_.wait(lock, [this] { return activeThreadCount_.load() == 0; });
    }

    MEDIA_INFO_LOG("EnhancedScanExecutor stopped");
}

void EnhancedScanExecutor::ClearAllTasks()
{
    {
        std::lock_guard<std::mutex> lock(queueMutex_);

        while (!globalTaskQueue_.empty()) {
            auto task = globalTaskQueue_.front();
            globalTaskQueue_.pop();

            if (task != nullptr && task->config.GetCallback() != nullptr) {
                task->config.GetCallback()->OnScanFinished(
                    E_STOP, "", task->config.GetDefaultScanInfo().GetFilePath()
                );
            }
        }
    }

    if (deduplicator_) {
        deduplicator_->ClearAllWaitingQueues();
    }

    MEDIA_INFO_LOG("cleared all tasks");
}

void EnhancedScanExecutor::WaitForSyncScanCompletion(int32_t fileId)
{
    if (deduplicator_ != nullptr) {
        deduplicator_->WaitForSyncScanCompletion(fileId);
    }
}

void EnhancedScanExecutor::ExecuteTask(const std::shared_ptr<ScanTaskContext>& task)
{
    if (task == nullptr) {
        MEDIA_ERR_LOG("ExecuteTask: task is nullptr");
        return;
    }

    MEDIA_INFO_LOG("start (fileId %{public}d, path %{private}s)",
        task->config.GetDefaultScanInfo().GetFileId(), task->config.GetDefaultScanInfo().GetFilePath().c_str());

    auto strategy = ScanStrategyManager::GetInstance().SelectStrategy(task->config.GetStrategyType());
    if (strategy == nullptr) {
        MEDIA_ERR_LOG("ExecuteTask: strategy not found: %{public}d",
            static_cast<int>(task->config.GetStrategyType()));

        if (task->config.GetCallback()) {
            task->config.GetCallback()->OnScanFinished(E_ERR, "", task->config.GetDefaultScanInfo().GetFilePath());
        }
        return;
    }

    strategy->Scan(task);

    MEDIA_INFO_LOG("completed (fileId %{public}d)", task->config.GetDefaultScanInfo().GetFileId());
}

void EnhancedScanExecutor::HandleTaskCompletion(const std::shared_ptr<ScanTaskContext>& task)
{
    if (task == nullptr || deduplicator_ == nullptr) {
        MEDIA_ERR_LOG("HandleTaskCompletion: invalid state");
        return;
    }

    // Batch tasks never went through deduplicator, skip cleanup
    if (task->IsCustomRestoreScan()) {
        MEDIA_INFO_LOG("batch task completed, globalTask count: %{public}zu",
            globalTaskQueue_.size());
        return;
    }

    int32_t fileId = task->config.GetDefaultScanInfo().GetFileId();

    deduplicator_->UnmarkAsScanning(task);

    if (ExecuteSyncPendingTask(fileId)) {
        return;
    }

    ScheduleNextAsyncTask(task);
    MEDIA_INFO_LOG("globalTask count: %{public}zu, activeThreadCount: %{public}zu.",
        globalTaskQueue_.size(), activeThreadCount_.load());
}

bool EnhancedScanExecutor::ExecuteSyncPendingTask(int32_t fileId)
{
    auto syncPendingTask = deduplicator_->GetSyncPendingTask(fileId);
    if (syncPendingTask == nullptr) {
        return false;
    }

    auto self = shared_from_this();
    std::thread([self, syncPendingTask, fileId] {
        self->ExecuteTask(syncPendingTask);
        self->deduplicator_->NotifySyncTaskCompleted(fileId);
    }).detach();

    MEDIA_INFO_LOG("sync task started (fileId %{public}d)", fileId);
    return true;
}

void EnhancedScanExecutor::ScheduleNextAsyncTask(const std::shared_ptr<ScanTaskContext>& task)
{
    auto nextTask = deduplicator_->GetNextWaitingTask(task);
    if (nextTask == nullptr) {
        MEDIA_INFO_LOG("no waiting task for fileId %{public}d", task->config.GetDefaultScanInfo().GetFileId());
        return;
    }

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        globalTaskQueue_.push(nextTask);
    }
    
    if (task->config.GetExecutionMode() == ScanExecutionMode::SYNC) {
        StartAsync();
    }
}

void EnhancedScanExecutor::NotifyThreadExited()
{
    std::lock_guard<std::mutex> lock(queueMutex_);
    threadCv_.notify_all();
}

void EnhancedScanExecutor::WorkerThread()
{
    MEDIA_DEBUG_LOG("WorkerThread: started");

    while (!stopFlag_) {
        std::shared_ptr<ScanTaskContext> task;
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if (globalTaskQueue_.empty() || stopFlag_) {
                break;
            }
            task = GetNextTask();
        }

        ExecuteTask(task);
        HandleTaskCompletion(task);
    }

    activeThreadCount_--;
    NotifyThreadExited();
    MEDIA_INFO_LOG("WorkerThread exiting, activeThread: %{public}zu, globalTask: %{public}zu.",
        activeThreadCount_.load(), globalTaskQueue_.size());
}

std::shared_ptr<ScanTaskContext> EnhancedScanExecutor::GetNextTask()
{
    if (globalTaskQueue_.empty()) {
        return nullptr;
    }

    auto task = globalTaskQueue_.front();
    globalTaskQueue_.pop();

    return task;
}

} // namespace Media
} // namespace OHOS