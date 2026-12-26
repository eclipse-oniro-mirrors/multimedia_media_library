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

#include "dfx_utils.h"
#include "ithumbnail_helper.h"
#include "media_log.h"
#include "thumbnail_double_upgrade_config_manager.h"
#include "thumbnail_file_utils.h"
// LCOV_EXCL_START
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

bool CheckRdbStoreInit(const ThumbRdbOpt &opts)
{
    CHECK_AND_RETURN_RET_LOG(opts.store != nullptr, false, "rdbStore is not init");
    return true;
}

bool CheckFlowSpaceCondition(int32_t limitPercent, const char *flowName)
{
    if (!ThumbnailFileUtils::CheckRemainSpaceMeetCondition(limitPercent)) {
        MEDIA_ERR_LOG("%{public}s free size is not enough, limit %{public}d", flowName, limitPercent);
        return false;
    }
    return true;
}

namespace {
// 统一的任务级空间守卫：任务执行时解析阈值，空间不足时跳过任务（不写任何状态）
void RunSpaceGuardedTask(const char *taskName, const std::function<int32_t()> &resolveLimit,
    const ThumbnailGenerateExecute &inner, std::shared_ptr<ThumbnailTaskData> &data)
{
    CHECK_AND_RETURN_LOG(data != nullptr, "%{public}s data is null", taskName);
    auto &thumbnailData = data->thumbnailData_;
    const int32_t limitPercent = resolveLimit();
    CHECK_AND_RETURN_LOG(ThumbnailFileUtils::CheckRemainSpaceMeetCondition(limitPercent),
        "%{public}s free size is not enough, id:%{public}s, path:%{public}s, limit:%{public}d",
        taskName, thumbnailData.id.c_str(), DfxUtils::GetSafePath(thumbnailData.path).c_str(), limitPercent);
    inner(data);
}
} // namespace

ThumbnailGenerateExecute MakeSpaceGuardedExecutor(const char *taskName, bool isCloudSyncOn,
    ThumbnailGenerateExecute inner)
{
    return [taskName, isCloudSyncOn, inner](std::shared_ptr<ThumbnailTaskData> &data) {
        RunSpaceGuardedTask(taskName, [isCloudSyncOn]() {
            return ThumbnailDoubleUpgradeConfigManager::GetInstance().GetCurrentSpaceThreshold(isCloudSyncOn);
        }, inner, data);
    };
}

ThumbnailGenerateExecute MakeFixedLimitSpaceGuardedExecutor(const char *taskName, int32_t limitPercent,
    ThumbnailGenerateExecute inner)
{
    return [taskName, limitPercent, inner](std::shared_ptr<ThumbnailTaskData> &data) {
        RunSpaceGuardedTask(taskName, [limitPercent]() { return limitPercent; }, inner, data);
    };
}

size_t SubmitBatchInPairs(BatchSyncCtx &ctx, std::vector<ThumbnailData> &items,
    void (*prepare)(ThumbnailData &, ThumbRdbOpt &))
{
    size_t lastSubmitted = 0;
    for (size_t i = 0; i < items.size() && ctx.running.load(); i += BG_SUBMIT_PAIR_COUNT) {
        prepare(items[i], ctx.opts);
        size_t count = 1;
        if (i + 1 < items.size()) {
            prepare(items[i + 1], ctx.opts);
            count = BG_SUBMIT_PAIR_COUNT;
        }
        SubmitPairAndAwait(ctx, items, i, count);
        lastSubmitted = i + count;
    }
    return lastSubmitted;
}

void RunBatchGenerateFlow(const BatchFlowSpec &spec, ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv)
{
    if (!CheckRdbStoreInit(opts)) {
        return;
    }
    MEDIA_INFO_LOG("%{public}s start, space limit: %{public}d", spec.flowName, spec.resolveSpaceLimit());
    BatchSyncCtx ctx{running, waitMtx, waitCv, spec.executor, opts};
    int32_t loopCount = 0;
    while (running.load()) {
        if (!CheckFlowSpaceCondition(spec.resolveSpaceLimit(), spec.flowName)) {
            return;
        }
        std::vector<ThumbnailData> infos;
        int32_t err = 0;
        if (!spec.queryBatch(opts, infos, err)) {
            MEDIA_ERR_LOG("%{public}s query batch failed %{public}d", spec.flowName, err);
            return;
        }
        if (infos.empty()) {
            MEDIA_INFO_LOG("%{public}s no need generate", spec.flowName);
            return;
        }
        loopCount++;
        if (loopCount > static_cast<int32_t>(THUMBNAIL_GENERATE_MAX_COUNT / THUMBNAIL_QUERY_BATCH)) {
            MEDIA_ERR_LOG("%{public}s loop count exceeded limit, stop generating", spec.flowName);
            return;
        }
        MEDIA_INFO_LOG("%{public}s batch size: %{public}d", spec.flowName, static_cast<int>(infos.size()));
        SubmitBatchInPairs(ctx, infos, spec.prepareItem);
    }
}
} // namespace Media
} // namespace OHOS
// LCOV_EXCL_STOP