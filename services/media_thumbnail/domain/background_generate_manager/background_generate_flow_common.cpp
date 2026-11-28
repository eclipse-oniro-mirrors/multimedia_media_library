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

#define MLOG_TAG "Thumbnail"

#include "background_generate_flow_common.h"

#include "ithumbnail_helper.h"
#include "media_log.h"
#include "thumbnail_double_upgrade_config_manager.h"

namespace OHOS {
namespace Media {
ThumbnailGenerateExecute MakeGuardedExecutor(ThumbnailGenerateExecute inner,
    std::shared_ptr<std::atomic<int>> counter,
    std::shared_ptr<std::mutex> waitMtx,
    std::shared_ptr<std::condition_variable> waitCv)
{
    return [inner, counter, waitMtx, waitCv](std::shared_ptr<ThumbnailTaskData> &data) {
        struct CompletionGuard {
            std::shared_ptr<std::atomic<int>> counter;
            std::shared_ptr<std::mutex> waitMtx;
            std::shared_ptr<std::condition_variable> waitCv;
            ~CompletionGuard()
            {
                if (counter != nullptr && counter->fetch_sub(1) == 1) {
                    std::lock_guard<std::mutex> lk(*waitMtx);
                    waitCv->notify_one();
                }
            }
        } guard{counter, waitMtx, waitCv};
        inner(data);
    };
}

void SubmitPairAndAwait(BatchSyncCtx &ctx, std::vector<ThumbnailData> &infos,
    size_t start, size_t count)
{
    auto counter = std::make_shared<std::atomic<int>>(static_cast<int>(count));
    ThumbnailGenerateExecute guarded = MakeGuardedExecutor(ctx.executor, counter, ctx.waitMtx, ctx.waitCv);
    for (size_t k = 0; k < count; k++) {
        ctx.opts.row = infos[start + k].id;
        IThumbnailHelper::AddThumbnailGenerateTask(guarded, ctx.opts, infos[start + k],
            ThumbnailTaskType::BACKGROUND, ThumbnailTaskPriority::MID);
    }
    std::unique_lock<std::mutex> lk(*ctx.waitMtx);
    ctx.waitCv->wait(lk, [&ctx, counter]() { return counter->load() == 0 || !ctx.running.load(); });
}

int32_t ResolveFreeSpaceLimit(bool isCloudSyncOn)
{
    return ThumbnailDoubleUpgradeConfigManager::GetInstance().GetCurrentSpaceThreshold(isCloudSyncOn);
}
} // namespace Media
} // namespace OHOS
