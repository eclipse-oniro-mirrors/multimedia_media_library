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

#ifndef SERVICES_MEDIA_THUMBNAIL_DOMAIN_BACKGROUND_GENERATE_MANAGER_FLOWS_H_
#define SERVICES_MEDIA_THUMBNAIL_DOMAIN_BACKGROUND_GENERATE_MANAGER_FLOWS_H_

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>

#include "thumbnail_data.h"
#include "thumbnail_generate_worker.h"

namespace OHOS {
namespace Media {
class ThumbRetryRecord;

// 后台生成流入口，仅供 background_generate_manager 的 ProducerRun 编排调用
void RunThumbnailFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv);

void RunAstcFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv);

void RunLcdFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv);

// 后台 astc 6*6 静默升级流：处理 thumb_astc = 1（4*4 已生成）的记录
void RunAstc6x6SilentUpgradeFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv);

// 后台 astc 6*6 失败重试流：单趟游标重试 thumb_astc = -1（6*6 失败）且 4*4 就绪的记录
void RunAstc6x6RetryFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv);

// astc 6*6 两个后台流（静默升级/失败重试）共用的单任务执行器：
// 6*6 重编码任务 + 空间不足跳过（不写状态，保持原 thumb_astc 值）
ThumbnailGenerateExecute MakeAstc6x6SilentUpgradeExecutor();

// 后台重试流：消费 ThumbRetryRecord 中的失败记录，任务真正执行一次后无论成败清理；
// 空间不足跳过不清理（记录保留由下一轮重试），批间空间复查不足时提前结束
void RunRetryFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv,
    const std::shared_ptr<ThumbRetryRecord> &retryRecord);
} // namespace Media
} // namespace OHOS

#endif  // SERVICES_MEDIA_THUMBNAIL_DOMAIN_BACKGROUND_GENERATE_MANAGER_FLOWS_H_
