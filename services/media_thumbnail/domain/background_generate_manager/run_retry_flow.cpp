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

#include "cloud_sync_utils.h"
#include "dfx_utils.h"
#include "ithumbnail_helper.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "thumb_retry_record.h"
#include "thumbnail_const.h"
#include "thumbnail_double_upgrade_config_manager.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_generation_post_process.h"
#include "thumbnail_source_loading.h"
#include "thumbnail_utils.h"

namespace OHOS {
namespace Media {
namespace {
// 重试策略：落库行为与默认策略一致，但失败不回写队列（防死循环），记录清理由任务侧守卫负责
GenPolicy MakeRetryThumbPolicy()
{
    GenPolicy policy;
    policy.onSuccess = [](ThumbRdbOpt &opts, ThumbnailData &data) {
        IThumbnailHelper::CacheThumbnailState(opts, data, true);
    };
    policy.onFailure = [](ThumbRdbOpt &opts, ThumbnailData &data) {
        IThumbnailHelper::CacheThumbnailState(opts, data, false);
    };
    return policy;
}

GenPolicy MakeRetryLcdPolicy()
{
    GenPolicy policy;
    policy.onSuccess = [](ThumbRdbOpt &, ThumbnailData &) {};
    policy.onFailure = [](ThumbRdbOpt &, ThumbnailData &data) {
        data.rdbUpdateCache.PutLong(PhotoColumn::PHOTO_LCD_VISIT_TIME,
            static_cast<int64_t>(LcdReady::GENERATE_LCD_FAILED));
    };
    return policy;
}

// 无论任务从哪个出口结束（含空间不足提前返回），都清理对应重试记录，保证每条记录只重试一次
struct RetryRecordCleaner {
    std::shared_ptr<ThumbRetryRecord> record;
    std::string id;
    RetryType type;
    ~RetryRecordCleaner()
    {
        if (record != nullptr) {
            record->Remove(id, type);
        }
    }
};

ThumbnailGenerateExecute MakeRetryThumbExecutor(std::shared_ptr<ThumbRetryRecord> record, bool isCloudSyncOn)
{
    return [record, isCloudSyncOn](std::shared_ptr<ThumbnailTaskData> &data) {
        CHECK_AND_RETURN_LOG(data != nullptr, "RetryThumbTask data is null");
        auto &thumbnailData = data->thumbnailData_;
        RetryRecordCleaner cleaner{record, thumbnailData.id, RetryType::THUMB};
        const auto freeSpacePercentLimit =
            ThumbnailDoubleUpgradeConfigManager::GetInstance().GetCurrentSpaceThreshold(isCloudSyncOn);
        CHECK_AND_RETURN_LOG(ThumbnailFileUtils::CheckRemainSpaceMeetCondition(freeSpacePercentLimit),
            "RetryThumbTask free size is not enough, id:%{public}s, path:%{public}s, limit:%{public}d",
            thumbnailData.id.c_str(), DfxUtils::GetSafePath(thumbnailData.path).c_str(), freeSpacePercentLimit);
        GenPolicy policy = MakeRetryThumbPolicy();
        IThumbnailHelper::DoCreateThumbnail(data->opts_, thumbnailData, policy);
        int32_t err = ThumbnailGenerationPostProcess::PostProcess(thumbnailData, data->opts_);
        CHECK_AND_PRINT_LOG(err == E_OK, "PostProcess failed, err %{public}d", err);
    };
}

ThumbnailGenerateExecute MakeRetryLcdExecutor(std::shared_ptr<ThumbRetryRecord> record, bool isCloudSyncOn)
{
    return [record, isCloudSyncOn](std::shared_ptr<ThumbnailTaskData> &data) {
        CHECK_AND_RETURN_LOG(data != nullptr, "RetryLcdTask data is null");
        auto &thumbnailData = data->thumbnailData_;
        RetryRecordCleaner cleaner{record, thumbnailData.id, RetryType::LCD};
        const auto freeSpacePercentLimit =
            ThumbnailDoubleUpgradeConfigManager::GetInstance().GetCurrentSpaceThreshold(isCloudSyncOn);
        CHECK_AND_RETURN_LOG(ThumbnailFileUtils::CheckRemainSpaceMeetCondition(freeSpacePercentLimit),
            "RetryLcdTask free size is not enough, id:%{public}s, path:%{public}s, limit:%{public}d",
            thumbnailData.id.c_str(), DfxUtils::GetSafePath(thumbnailData.path).c_str(), freeSpacePercentLimit);
        GenPolicy policy = MakeRetryLcdPolicy();
        IThumbnailHelper::DoCreateLcd(data->opts_, thumbnailData, policy);
        int32_t err = ThumbnailGenerationPostProcess::PostProcess(thumbnailData, data->opts_);
        CHECK_AND_PRINT_LOG(err == E_OK, "PostProcess failed, err %{public}d", err);
    };
}

void PrepareRetryThumbItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::RETRY_GEN_THUMB_BACKGROUND;
    item.loaderOpts.loadingStates = item.isLocalFile ? SourceLoader::LOCAL_SOURCE_LOADING_STATES :
        SourceLoader::CLOUD_SOURCE_LOADING_STATES;
    opts.row = item.id;
}

void PrepareRetryLcdItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::RETRY_GEN_LCD_BACKGROUND;
    item.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    opts.row = item.id;
}

// 返回本批取到的记录数；查询不到的记录（资产已删/查询失败）直接清理；消费时打印积压时长
size_t SplitRetryItems(ThumbRdbOpt &opts, const std::shared_ptr<ThumbRetryRecord> &retryRecord,
    std::atomic<bool> &running, std::vector<ThumbnailData> &thumbItems, std::vector<ThumbnailData> &lcdItems)
{
    auto records = retryRecord->GetRecords(THUMBNAIL_QUERY_BATCH);
    for (const auto &record : records) {
        if (!running.load()) {
            break;
        }
        ThumbnailData item;
        int32_t err = E_OK;
        if (!ThumbnailUtils::QueryThumbnailDataFromFileId(opts, record.id, item, err)) {
            MEDIA_INFO_LOG("RunRetryFlow asset is gone, remove record, id: %{public}s", record.id.c_str());
            retryRecord->Remove(record.id, record.type);
            continue;
        }
        MEDIA_INFO_LOG("RunRetryFlow retry item, id: %{public}s, type: %{public}d, pendingMs: %{public}" PRId64,
            record.id.c_str(), static_cast<int32_t>(record.type),
            MediaFileUtils::UTCTimeMilliSeconds() - record.enqueueMs);
        if (record.type == RetryType::THUMB) {
            thumbItems.push_back(std::move(item));
        } else {
            lcdItems.push_back(std::move(item));
        }
    }
    return records.size();
}

void SubmitRetryItems(BatchSyncCtx &ctx, std::vector<ThumbnailData> &items,
    void (*prepare)(ThumbnailData &, ThumbRdbOpt &), std::atomic<bool> &running)
{
    for (size_t i = 0; i < items.size() && running.load(); i += BG_SUBMIT_PAIR_COUNT) {
        prepare(items[i], ctx.opts);
        size_t count = 1;
        if (i + 1 < items.size()) {
            prepare(items[i + 1], ctx.opts);
            count = BG_SUBMIT_PAIR_COUNT;
        }
        SubmitPairAndAwait(ctx, items, i, count);
    }
}
} // namespace

void RunRetryFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv,
    const std::shared_ptr<ThumbRetryRecord> &retryRecord)
{
    if (opts.store == nullptr) {
        MEDIA_ERR_LOG("rdbStore is not init");
        return;
    }
    CHECK_AND_RETURN_LOG(retryRecord != nullptr, "RunRetryFlow retryRecord is not init");
    const auto isCloudSyncOn = CloudSyncUtils::IsCloudSyncSwitchOn();
    int32_t freeSpacePercentLimit = ResolveFreeSpaceLimit(isCloudSyncOn);
    if (!ThumbnailFileUtils::CheckRemainSpaceMeetCondition(freeSpacePercentLimit)) {
        MEDIA_INFO_LOG("RunRetryFlow free size is not enough, limit %{public}d, wait next start",
            freeSpacePercentLimit);
        return;
    }
    ThumbnailGenerateExecute thumbExecutor = MakeRetryThumbExecutor(retryRecord, isCloudSyncOn);
    ThumbnailGenerateExecute lcdExecutor = MakeRetryLcdExecutor(retryRecord, isCloudSyncOn);
    int32_t loopCount = 0;
    while (running.load()) {
        std::vector<ThumbnailData> thumbItems;
        std::vector<ThumbnailData> lcdItems;
        size_t fetched = SplitRetryItems(opts, retryRecord, running, thumbItems, lcdItems);
        if (fetched == 0) {
            MEDIA_INFO_LOG("RunRetryFlow no retry record");
            return;
        }
        loopCount++;
        if (loopCount > static_cast<int32_t>(THUMBNAIL_GENERATE_MAX_COUNT / THUMBNAIL_QUERY_BATCH)) {
            MEDIA_INFO_LOG("RunRetryFlow loop count exceeded limit, stop retrying");
            return;
        }
        if (thumbItems.empty() && lcdItems.empty()) {
            // 本批记录全部为已删除资产，继续取下一批
            continue;
        }
        MEDIA_INFO_LOG("RunRetryFlow batch size: thumb %{public}d, lcd %{public}d",
            static_cast<int>(thumbItems.size()), static_cast<int>(lcdItems.size()));
        BatchSyncCtx thumbCtx{running, waitMtx, waitCv, thumbExecutor, opts};
        SubmitRetryItems(thumbCtx, thumbItems, PrepareRetryThumbItem, running);
        BatchSyncCtx lcdCtx{running, waitMtx, waitCv, lcdExecutor, opts};
        SubmitRetryItems(lcdCtx, lcdItems, PrepareRetryLcdItem, running);
    }
}
} // namespace Media
} // namespace OHOS
