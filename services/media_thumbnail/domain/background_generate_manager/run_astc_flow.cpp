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

#include "cloud_sync_utils.h"
#include "media_log.h"
#include "thumbnail_generate_helper.h"
#include "thumbnail_utils.h"

namespace OHOS {
namespace Media {
namespace {
void PrepareAstcItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::NO_THUMB_AND_GEN_IT_BACKGROUND;
    ThumbnailUtils::RecordStartGenerateStats(item.stats, GenerateScene::BACKGROUND,
        LoadSourceType::LOCAL_PHOTO);
    opts.row = item.id;
}

bool QueryAstcBatch(ThumbRdbOpt &opts, std::vector<ThumbnailData> &infos, int32_t &err)
{
    return ThumbnailUtils::QueryNoAstcInfos(opts, infos, err, THUMBNAIL_QUERY_BATCH);
}
} // namespace

void RunAstcFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv)
{
    if (!CheckRdbStoreInit(opts)) {
        return;
    }
    ThumbnailGenerateHelper::CheckMonthAndYearKvStoreValid(opts);
    const bool isCloudSyncOn = CloudSyncUtils::IsCloudSyncSwitchOn();
    BatchFlowSpec spec;
    spec.flowName = "RunAstcFlow";
    spec.executor = MakeSpaceGuardedExecutor("CreateAstcBackgroundTask", isCloudSyncOn,
        [](std::shared_ptr<ThumbnailTaskData> &data) {
            ThumbnailGenerateHelper::CreateAstcBackgroundTask(data);
        });
    spec.prepareItem = PrepareAstcItem;
    spec.queryBatch = QueryAstcBatch;
    spec.resolveSpaceLimit = [isCloudSyncOn]() { return ResolveFreeSpaceLimit(isCloudSyncOn); };
    RunBatchGenerateFlow(spec, opts, running, waitMtx, waitCv);
}
} // namespace Media
} // namespace OHOS
