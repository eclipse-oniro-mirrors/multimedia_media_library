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

#ifndef SERVICES_MEDIA_THUMBNAIL_DOMAIN_BACKGROUND_GENERATE_MANAGER_FLOW_COMMON_H_
#define SERVICES_MEDIA_THUMBNAIL_DOMAIN_BACKGROUND_GENERATE_MANAGER_FLOW_COMMON_H_

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>

#include "thumbnail_data.h"
#include "thumbnail_generate_worker.h"

namespace OHOS {
namespace Media {
// 仅供 background_generate_manager 各后台流使用的共享调度基础设施，勿在模块外引用
constexpr int64_t THUMBNAIL_GENERATE_MAX_COUNT = 10000000;
constexpr uint32_t THUMBNAIL_QUERY_BATCH = 1000;
constexpr size_t BG_SUBMIT_PAIR_COUNT = 2;

struct BatchSyncCtx {
    std::atomic<bool> &running;
    std::shared_ptr<std::mutex> waitMtx;
    std::shared_ptr<std::condition_variable> waitCv;
    const ThumbnailGenerateExecute &executor;
    ThumbRdbOpt &opts;
};

// Wraps an executor so that, no matter how the inner executor ends (early return
// included), the pair counter is decremented and the producer is notified when
// the last task of the pair completes. counter/waitMtx/waitCv are shared_ptr so
// the wrapped task can safely outlive the manager/producer (no UAF).
ThumbnailGenerateExecute MakeGuardedExecutor(ThumbnailGenerateExecute inner,
    std::shared_ptr<std::atomic<int>> counter,
    std::shared_ptr<std::mutex> waitMtx,
    std::shared_ptr<std::condition_variable> waitCv);

// Submits `count` (1 or 2) tasks sharing one counter at BACKGROUND/MID, then blocks
// until all of them complete (counter==0) or the producer is interrupted (!running).
// On interrupt the already-submitted tasks remain in the pool and finish there
// (MID is not cleared by InterruptBgworker); the producer simply stops feeding.
void SubmitPairAndAwait(BatchSyncCtx &ctx, std::vector<ThumbnailData> &infos,
    size_t start, size_t count);

int32_t ResolveFreeSpaceLimit(bool isCloudSyncOn);
} // namespace Media
} // namespace OHOS

#endif  // SERVICES_MEDIA_THUMBNAIL_DOMAIN_BACKGROUND_GENERATE_MANAGER_FLOW_COMMON_H_
