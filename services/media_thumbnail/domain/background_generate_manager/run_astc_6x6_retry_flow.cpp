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

#include <cinttypes>

#include "background_generate_flows.h"
#include "background_generate_flow_common.h"

#include "media_log.h"
#include "thumbnail_const.h"
#include "thumbnail_utils.h"

namespace OHOS {
namespace Media {
namespace {
void PrepareAstc6x6RetryItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::RETRY_ASTC_6X6_BACKGROUND;
    opts.row = item.id;
}
} // namespace

// 后台 astc 6*6 失败重试流：单趟游标遍历 thumb_astc = -1（6*6 失败）且 Photos.thumbnail_ready
// 为时间戳（4*4 就绪）的记录，重试 6*6 重编码。游标保证本趟内每条记录至多重试一次（再失败
// 写回 -1 也不会被重复查出），趟终自然退出；下轮 flow 从头再来（成功者已出队）。
// 空间不足不写状态（-1 保持），下轮重试。
void RunAstc6x6RetryFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv)
{
    if (!CheckRdbStoreInit(opts)) {
        return;
    }
    MEDIA_INFO_LOG("RunAstc6x6RetryFlow start, space limit: %{public}d", THUMBNAIL_FREE_SIZE_LIMIT_2);
    ThumbnailGenerateExecute executor = MakeAstc6x6SilentUpgradeExecutor();
    BatchSyncCtx ctx{running, waitMtx, waitCv, executor, opts};
    int64_t cursor = 0;
    while (running.load()) {
        if (!CheckFlowSpaceCondition(THUMBNAIL_FREE_SIZE_LIMIT_2, "RunAstc6x6RetryFlow")) {
            return;
        }
        std::vector<ThumbnailData> infos;
        int32_t err = 0;
        int64_t lastFileId = cursor;
        if (!ThumbnailUtils::QueryAstc6x6RetryInfos(opts, infos, err, THUMBNAIL_QUERY_BATCH, cursor,
            lastFileId)) {
            MEDIA_ERR_LOG("RunAstc6x6RetryFlow QueryAstc6x6RetryInfos failed %{public}d", err);
            return;
        }
        if (lastFileId == cursor) {
            MEDIA_INFO_LOG("RunAstc6x6RetryFlow no failed astc to retry");
            return;
        }
        MEDIA_INFO_LOG("RunAstc6x6RetryFlow batch size: %{public}d, cursor: %{public}" PRId64,
            static_cast<int>(infos.size()), cursor);
        SubmitBatchInPairs(ctx, infos, PrepareAstc6x6RetryItem);
        // 推进游标：本批最大 photo_id（含被 Photos 侧过滤掉的记录），未处理的不重查
        cursor = lastFileId;
    }
}
} // namespace Media
} // namespace OHOS
