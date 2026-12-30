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

#include "background_generate_manager.h"

#include <pthread.h>

#include "background_generate_flows.h"
#include "media_column.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "thumbnail_image_framework_utils.h"

namespace OHOS {
namespace Media {
namespace {
constexpr const char *BG_PRODUCER_THREAD_NAME = "ThumbBgGen";
} // namespace

BackgroundGenerateManager::BackgroundGenerateManager() {}

BackgroundGenerateManager::~BackgroundGenerateManager()
{
    Stop();
}

void BackgroundGenerateManager::Init(std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    std::shared_ptr<ThumbRetryRecord> retryRecord)
{
    rdbStore_ = rdbStore;
    retryRecord_ = retryRecord;
}

int32_t BackgroundGenerateManager::Start()
{
    std::lock_guard<std::mutex> lk(startMtx_);
    if (running_.load()) {
        return E_OK; // already running: idempotent no-op
    }
    if (producerThread_.joinable()) {
        producerThread_.join(); // reclaim a previously-finished producer
    }
    running_.store(true);
    producerThread_ = std::thread(&BackgroundGenerateManager::ProducerRun, this);
    return E_OK;
}

void BackgroundGenerateManager::Stop()
{
    std::lock_guard<std::mutex> lk(startMtx_);
    running_.store(false);
    // Wake the producer in case it is blocked on a pair's CV; predicate
    // (!running) makes the wait return immediately so the producer can exit.
    {
        std::lock_guard<std::mutex> wl(*waitMtx_);
        waitCv_->notify_one();
    }
    if (producerThread_.joinable()) {
        producerThread_.join();
    }
}

void BackgroundGenerateManager::ProducerRun()
{
    pthread_setname_np(pthread_self(), BG_PRODUCER_THREAD_NAME);

    if (!running_.load()) {
        return;
    }
    ThumbRdbOpt opts = {
        .store = rdbStore_,
        .table = PhotoColumn::PHOTOS_TABLE,
    };
    // CreateAstcBackground already contains thumbnail creation for photos.
    if (ThumbnailImageFrameWorkUtils::IsSupportGenAstc()) {
        RunAstcFlow(opts, running_, waitMtx_, waitCv_);
    } else {
        RunThumbnailFlow(opts, running_, waitMtx_, waitCv_);
    }
    RunLcdFlow(opts, running_, waitMtx_, waitCv_);
    if (ThumbnailImageFrameWorkUtils::IsSupportGenAstc()) {
        RunAstc6x6SilentUpgradeFlow(opts, running_, waitMtx_, waitCv_);
        RunAstc6x6RetryFlow(opts, running_, waitMtx_, waitCv_);
    }
    RunRetryFlow(opts, running_, waitMtx_, waitCv_, retryRecord_);
    running_.store(false);
    MEDIA_INFO_LOG("BackgroundGenerateManager producer exit");
}
} // namespace Media
} // namespace OHOS
