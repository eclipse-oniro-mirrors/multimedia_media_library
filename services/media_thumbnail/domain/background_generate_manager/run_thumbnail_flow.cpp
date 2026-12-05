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
#include "dfx_utils.h"
#include "ithumbnail_helper.h"
#include "media_log.h"
#include "thumbnail_double_upgrade_config_manager.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_source_loading.h"
#include "thumbnail_utils.h"

namespace OHOS {
namespace Media {
namespace {
ThumbnailGenerateExecute MakeThumbExecutor(bool isCloudSyncOn)
{
    return [isCloudSyncOn](std::shared_ptr<ThumbnailTaskData> &data) {
        CHECK_AND_RETURN_LOG(data != nullptr, "CreateThumbnailBackgroundTask data is null");
        auto &thumbnailData = data->thumbnailData_;
        const auto freeSpacePercentLimit =
            ThumbnailDoubleUpgradeConfigManager::GetInstance().GetCurrentSpaceThreshold(isCloudSyncOn);
        CHECK_AND_RETURN_LOG(ThumbnailFileUtils::CheckRemainSpaceMeetCondition(freeSpacePercentLimit),
            "CreateThumbnailBackgroundTask free size is not enough, id:%{public}s, path:%{public}s, limit:%{public}d",
            thumbnailData.id.c_str(), DfxUtils::GetSafePath(thumbnailData.path).c_str(), freeSpacePercentLimit);
        IThumbnailHelper::CreateThumbnail(data);
    };
}

void PrepareThumbItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::NO_THUMB_AND_GEN_IT_BACKGROUND;
    item.loaderOpts.loadingStates = item.isLocalFile ? SourceLoader::LOCAL_SOURCE_LOADING_STATES :
        SourceLoader::CLOUD_SOURCE_LOADING_STATES;
    opts.row = item.id;
}
} // namespace

void RunThumbnailFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv)
{
    if (opts.store == nullptr) {
        MEDIA_ERR_LOG("rdbStore is not init");
        return;
    }
    const auto isCloudSyncOn = CloudSyncUtils::IsCloudSyncSwitchOn();
    int32_t freeSpacePercentLimit = ResolveFreeSpaceLimit(isCloudSyncOn);
    if (!ThumbnailFileUtils::CheckRemainSpaceMeetCondition(freeSpacePercentLimit)) {
        MEDIA_ERR_LOG("RunThumbnailFlow free size is not enough, limit %{public}d", freeSpacePercentLimit);
        return;
    }
    ThumbnailGenerateExecute executor = MakeThumbExecutor(isCloudSyncOn);
    BatchSyncCtx ctx{running, waitMtx, waitCv, executor, opts};
    int32_t loopCount = 0;
    while (running.load()) {
        std::vector<ThumbnailData> infos;
        int32_t err = 0;
        if (!ThumbnailUtils::QueryNoThumbnailInfos(opts, infos, err, THUMBNAIL_QUERY_BATCH)) {
            MEDIA_ERR_LOG("RunThumbnailFlow QueryNoThumbnailInfos failed %{private}d", err);
            return;
        }
        if (infos.empty()) {
            MEDIA_DEBUG_LOG("RunThumbnailFlow no need generate thumbnail");
            return;
        }
        loopCount++;
        if (loopCount > static_cast<int32_t>(THUMBNAIL_GENERATE_MAX_COUNT / THUMBNAIL_QUERY_BATCH)) {
            MEDIA_INFO_LOG("RunThumbnailFlow loop count exceeded limit, stop generating");
            return;
        }
        MEDIA_INFO_LOG("RunThumbnailFlow batch size: %{public}d", static_cast<int>(infos.size()));
        for (size_t i = 0; i < infos.size() && running.load(); i += BG_SUBMIT_PAIR_COUNT) {
            PrepareThumbItem(infos[i], opts);
            size_t count = 1;
            if (i + 1 < infos.size()) {
                PrepareThumbItem(infos[i + 1], opts);
                count = BG_SUBMIT_PAIR_COUNT;
            }
            SubmitPairAndAwait(ctx, infos, i, count);
        }
    }
}
} // namespace Media
} // namespace OHOS
