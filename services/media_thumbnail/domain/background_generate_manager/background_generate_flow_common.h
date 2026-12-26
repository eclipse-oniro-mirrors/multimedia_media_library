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
#include <functional>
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

// ===== 各后台流共用的叶子级构件 =====

// 入口守卫：rdbStore 初始化检查
bool CheckRdbStoreInit(const ThumbRdbOpt &opts);

// 入口/批间空间预检：剩余空间不满足返回 false
bool CheckFlowSpaceCondition(int32_t limitPercent, const char *flowName);

// 任务级空间守卫：阈值在任务执行时经 DoubleUpgradeConfigManager 解析（配置可运行中变更）
ThumbnailGenerateExecute MakeSpaceGuardedExecutor(const char *taskName, bool isCloudSyncOn,
    ThumbnailGenerateExecute inner);

// 任务级空间守卫：固定阈值（如 astc 6*6 重编码的 THUMBNAIL_FREE_SIZE_LIMIT_2）
ThumbnailGenerateExecute MakeFixedLimitSpaceGuardedExecutor(const char *taskName, int32_t limitPercent,
    ThumbnailGenerateExecute inner);

// 成对提交整批任务并等待完成；返回最后一条已提交记录的索引（开区间），
// 0 表示未提交任何记录即被中断
size_t SubmitBatchInPairs(BatchSyncCtx &ctx, std::vector<ThumbnailData> &items,
    void (*prepare)(ThumbnailData &, ThumbRdbOpt &));

// ===== 状态收缩型批循环骨架 =====

// 状态收缩型后台流规格：待处理集合随状态写入自然收缩（无需游标），逐批查询 + 成对提交
struct BatchFlowSpec {
    const char *flowName = nullptr;              // 日志前缀
    ThumbnailGenerateExecute executor = nullptr; // 单任务执行器（应已含空间守卫）
    void (*prepareItem)(ThumbnailData &item, ThumbRdbOpt &opts) = nullptr;
    bool (*queryBatch)(ThumbRdbOpt &opts, std::vector<ThumbnailData> &infos, int32_t &err) = nullptr;
    // 空间阈值解析（入口预检/批间复查共用）：cloud-sync 流捕获 isCloudSyncOn 实时解析双档
    // 阈值，固定阈值流返回常量；与任务级守卫的口径一致
    std::function<int32_t()> resolveSpaceLimit = nullptr;
};

// 入口守卫（store）+ 批循环（每批开始前确认空间、查询→成对提交）完整骨架
void RunBatchGenerateFlow(const BatchFlowSpec &spec, ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv);
} // namespace Media
} // namespace OHOS

#endif  // SERVICES_MEDIA_THUMBNAIL_DOMAIN_BACKGROUND_GENERATE_MANAGER_FLOW_COMMON_H_
