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
#include "thumbnail_generate_helper.h"
#include "thumbnail_source_loading.h"
#include "thumbnail_utils.h"

namespace OHOS {
namespace Media {
namespace {
ThumbnailGenerateExecute MakeLcdExecutor(bool isCloudSyncOn)
{
    return [isCloudSyncOn](std::shared_ptr<ThumbnailTaskData> &data) {
        CHECK_AND_RETURN_LOG(data != nullptr, "CreateLcdBackgroundTask data is null");
        auto &thumbnailData = data->thumbnailData_;
        const auto freeSpacePercentLimit =
            ThumbnailDoubleUpgradeConfigManager::GetInstance().GetCurrentSpaceThreshold(isCloudSyncOn);
        CHECK_AND_RETURN_LOG(ThumbnailFileUtils::CheckRemainSpaceMeetCondition(freeSpacePercentLimit),
            "CreateLcdBackgroundTask free size is not enough, id:%{public}s, path:%{public}s size: %{public}d",
            thumbnailData.id.c_str(), DfxUtils::GetSafePath(thumbnailData.path).c_str(), freeSpacePercentLimit);
        IThumbnailHelper::CreateLcd(data);
    };
}

void PrepareLcdItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::NO_LCD_AND_GEN_IT_BACKGROUND;
    item.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    opts.row = item.id;
}

void FilterLcdItems(ThumbRdbOpt &opts, std::vector<ThumbnailData> &infos,
    std::vector<ThumbnailData> &needGen, std::atomic<bool> &running)
{
    int32_t err = 0;
    for (auto &item : infos) {
        if (!running.load()) {
            return;
        }
        opts.row = item.id;
        if (!ThumbnailGenerateHelper::NeedGenerateLocalLcd(item)) {
            MEDIA_INFO_LOG("RunLcdFlow skip, lcd exists: %{public}s",
                DfxUtils::GetSafePath(item.path).c_str());
            ThumbnailUtils::UpdateLcdReadyStatus(opts, item, err, LcdReady::GENERATE_LCD_COMPLETED);
        } else {
            needGen.push_back(item);
        }
    }
}
} // namespace

void RunLcdFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv)
{
    if (opts.store == nullptr) {
        MEDIA_ERR_LOG("rdbStore is not init");
        return;
    }
    const auto isCloudSyncOn = CloudSyncUtils::IsCloudSyncSwitchOn();
    int32_t freeSpacePercentLimit = ResolveFreeSpaceLimit(isCloudSyncOn);
    if (!ThumbnailFileUtils::CheckRemainSpaceMeetCondition(freeSpacePercentLimit)) {
        MEDIA_ERR_LOG("RunLcdFlow free size is not enough, limit %{public}d", freeSpacePercentLimit);
        return;
    }
    ThumbnailGenerateExecute executor = MakeLcdExecutor(isCloudSyncOn);
    BatchSyncCtx ctx{running, waitMtx, waitCv, executor, opts};
    int32_t loopCount = 0;
    while (running.load()) {
        std::vector<ThumbnailData> infos;
        int32_t err = 0;
        if (!ThumbnailUtils::QueryNoLcdInfos(opts, infos, err, THUMBNAIL_QUERY_BATCH)) {
            MEDIA_ERR_LOG("RunLcdFlow QueryNoLcdInfos failed %{private}d", err);
            return;
        }
        if (infos.empty()) {
            MEDIA_INFO_LOG("RunLcdFlow no need create Lcd");
            return;
        }
        loopCount++;
        if (loopCount > static_cast<int32_t>(THUMBNAIL_GENERATE_MAX_COUNT / THUMBNAIL_QUERY_BATCH)) {
            MEDIA_INFO_LOG("RunLcdFlow loop count exceeded limit, stop generating");
            return;
        }
        MEDIA_INFO_LOG("RunLcdFlow batch size: %{public}d", static_cast<int>(infos.size()));
        std::vector<ThumbnailData> needGen;
        FilterLcdItems(opts, infos, needGen, running);
        for (size_t i = 0; i < needGen.size() && running.load(); i += BG_SUBMIT_PAIR_COUNT) {
            PrepareLcdItem(needGen[i], opts);
            size_t count = 1;
            if (i + 1 < needGen.size()) {
                PrepareLcdItem(needGen[i + 1], opts);
                count = BG_SUBMIT_PAIR_COUNT;
            }
            SubmitPairAndAwait(ctx, needGen, i, count);
        }
    }
}
} // namespace Media
} // namespace OHOS
