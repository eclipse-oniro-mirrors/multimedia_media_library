/*
 * Copyright (C) 2021 Huawei Device Co., Ltd.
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

#include "media_scan_executor.h"
#include <thread>

namespace OHOS {
namespace Media {
int32_t MediaScanExecutor::Commit(std::unique_ptr<MediaScannerObj> scanner)
{
    std::lock_guard<std::mutex> lock(queueMutex_);
    queue_.push(move(scanner));
    if (activeThread_ < MAX_THREAD) {
        thread(&MediaScanExecutor::HandleScanExecution, this).detach();
        activeThread_++;
    }
    return 0;
}

void MediaScanExecutor::HandleScanExecution()
{
    std::string name("HandleScanExecution");
    pthread_setname_np(pthread_self(), name.c_str());
    std::unique_ptr<MediaScannerObj> scanner;
    while (true) {
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if (queue_.empty()) {
                activeThread_--;
                break;
            }

            scanner = std::move(queue_.front());
            queue_.pop();
        }

        scanner->SetStopFlag(stopFlag_);
        (void)scanner->Scan();
    }
}

/* bug31: 原 shared_ptr<bool> 裸写/裸读构成数据竞争（依赖生命周期的口头假设不成立），
 * 现 stopFlag_ 指向 atomic<bool>，Start/Stop 的写与 WalkFileTree 的读原子可见 */
void MediaScanExecutor::Start()
{
    stopFlag_->store(false, std::memory_order_relaxed);
}

void MediaScanExecutor::Stop()
{
    stopFlag_->store(true, std::memory_order_relaxed);

    /* wait for async scan theads to stop */
    std::this_thread::sleep_for(std::chrono::milliseconds(sleepTime_));

    /* clear all tasks in the queue */
    std::lock_guard<std::mutex> lock(queueMutex_);
    std::queue<std::unique_ptr<MediaScannerObj>> emptyQueue;
    queue_.swap(emptyQueue);
}
} // namespace Media
} // namespace OHOS
