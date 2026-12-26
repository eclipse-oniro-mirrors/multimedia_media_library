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

#include "background_generate_flows.h"
#include "background_generate_flow_common.h"

#include "media_log.h"
#include "thumbnail_const.h"
#include "thumbnail_generate_helper.h"
#include "thumbnail_utils.h"

namespace OHOS {
namespace Media {
// 6*6 重编码为替换写（旧 4*4 删除，净效应释放空间），空间阈值放宽至剩余 2%；
// 空间不足时直接跳过：不写失败状态，记录保持待升级（1），下轮空间恢复后自动重试
ThumbnailGenerateExecute MakeAstc6x6SilentUpgradeExecutor()
{
    return MakeFixedLimitSpaceGuardedExecutor("SilentUpgradeAstcBackgroundTask", THUMBNAIL_FREE_SIZE_LIMIT_2,
        [](std::shared_ptr<ThumbnailTaskData> &data) {
            ThumbnailGenerateHelper::SilentUpgradeAstcTask(data);
        });
}

namespace {
void PrepareAstc6x6SilentUpgradeItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::ASTC_SILENT_UPGRADE_BACKGROUND;
    opts.row = item.id;
}

bool QueryAstc6x6PendingBatch(ThumbRdbOpt &opts, std::vector<ThumbnailData> &infos, int32_t &err)
{
    return ThumbnailUtils::QueryAstc6x6UpgradeInfos(opts, infos, err, THUMBNAIL_QUERY_BATCH);
}
} // namespace

// 后台 astc 6*6 静默升级流：逐批处理 tab_photos_ext 中 thumb_astc 为 1（4*4 已生成）的记录，
// 仅重编码日视图 astc 纹理文件（不发精准通知），结果写回 thumb_astc（成功 2；失败 -1 由
// RunAstc6x6RetryFlow 每轮单趟重试；空间不足不写状态保持 1 由下一轮重试）。
// 待升级集合随状态写入自然收缩，无需游标。
void RunAstc6x6SilentUpgradeFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv)
{
    BatchFlowSpec spec;
    spec.flowName = "RunAstc6x6SilentUpgradeFlow";
    spec.executor = MakeAstc6x6SilentUpgradeExecutor();
    spec.prepareItem = PrepareAstc6x6SilentUpgradeItem;
    spec.queryBatch = QueryAstc6x6PendingBatch;
    spec.resolveSpaceLimit = []() { return THUMBNAIL_FREE_SIZE_LIMIT_2; };
    RunBatchGenerateFlow(spec, opts, running, waitMtx, waitCv);
}
} // namespace Media
} // namespace OHOS
