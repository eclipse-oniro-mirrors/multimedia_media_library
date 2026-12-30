/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#define MLOG_TAG "Media_Cloud_Service"

#include "cloud_media_enhance_service.h"

#include <fcntl.h>
#include <string>
#include <vector>

#include "cloud_media_operation_code.h"
#include "media_file_utils.h"
#include "media_itypes_utils.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "parameters.h"
#include "result_set_utils.h"
#include "multistages_photo_capture_manager.h"
#include "userfilemgr_uri.h"
#include "request_policy.h"
#include "preferences.h"
#include "preferences_helper.h"
#include "thumbnail_const.h"
#include "thumbnail_file_utils.h"

namespace OHOS::Media::CloudSync {
const int32_t SUBMIT_TIMEOUT_SECONDS = 5;
const int32_t FORCE_THUMB_MAX_COUNT = 2500;
const int64_t FORCE_THUMB_MIN_FREE_SIZE = 5LL * 1024 * 1024 * 1024; // 5G
const std::string FORCE_THUMB_GENERATE_CONFIG = "/data/storage/el2/base/preferences/cloud_sync_prepare_data.xml";
const std::string FORCE_THUMB_GENERATE_FLAG = "force_thumb_generate_flag";
const std::string FORCE_THUMB_GENERATE_COUNT = "force_thumb_generate_count";
#ifdef ABILITY_CAMERA_SUPPORT
const int32_t SUBMIT_MAX = 10;
#endif
// LCOV_EXCL_START
int32_t CloudMediaEnhanceService::GetCloudSyncUnPreparedData(CloudSyncPrepareDataType type, int32_t &result)
{
    MEDIA_INFO_LOG("GetCloudSyncUnPreparedData begin, type: %{public}d", static_cast<int32_t>(type));
    if (type == CloudSyncPrepareDataType::ASSET_MULTISTATE_INCOMPLETE) {
        int32_t ret = this->enhanceDao_.GetCloudSyncUnPreparedDataCount(result);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to GetCloudSyncUnPreparedData.");
        return ret;
    } else if (type == CloudSyncPrepareDataType::ASSET_THUMBNAIL_MISSING) {
        if (ThumbnailFileUtils::CheckRemainSpaceMeetCondition(THUMBNAIL_FREE_SIZE_LIMIT_5)) {
            MEDIA_INFO_LOG("Storage space above 5%%, return 0");
            result = 0;
            return E_OK;
        }
        if (MediaFileUtils::GetFreeSize() < FORCE_THUMB_MIN_FREE_SIZE) {
            MEDIA_INFO_LOG("Free space below 5G, return 0");
            result = 0;
            return E_OK;
        }
        int32_t errCode = 0;
        auto prefs = NativePreferences::PreferencesHelper::GetPreferences(FORCE_THUMB_GENERATE_CONFIG, errCode);
        if (prefs != nullptr && prefs->GetInt(FORCE_THUMB_GENERATE_FLAG, 0) == 1) {
            int32_t count = prefs->GetInt(FORCE_THUMB_GENERATE_COUNT, 0);
            if (count < FORCE_THUMB_MAX_COUNT) {
                MEDIA_INFO_LOG("Force generation still in progress, return 0");
                result = 0;
                return E_OK;
            }
        }
        int32_t ret = photosDao_.GetThumbnailMissingCount(result);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to GetThumbnailMissingCount.");
        return ret;
    }
    MEDIA_ERR_LOG("Invalid CloudSyncPrepareDataType: %{public}d", static_cast<int32_t>(type));
    return E_ERR;
}

int32_t CloudMediaEnhanceService::SubmitCloudSyncPreparedDataTask(CloudSyncPrepareDataType type)
{
    MEDIA_INFO_LOG("SubmitCloudSyncPreparedDataTask begin, type: %{public}d", static_cast<int32_t>(type));
    if (type == CloudSyncPrepareDataType::ASSET_THUMBNAIL_MISSING) {
        int32_t errCode = 0;
        auto prefs = NativePreferences::PreferencesHelper::GetPreferences(FORCE_THUMB_GENERATE_CONFIG, errCode);
        CHECK_AND_RETURN_RET_LOG(prefs != nullptr, E_ERR, "Failed to get preferences, errCode: %{public}d", errCode);
        if (!prefs->HasKey(FORCE_THUMB_GENERATE_COUNT)) {
            prefs->PutInt(FORCE_THUMB_GENERATE_COUNT, 0);
        }
        prefs->PutInt(FORCE_THUMB_GENERATE_FLAG, 1);
        prefs->FlushSync();
        MEDIA_INFO_LOG("SubmitCloudSyncPreparedDataTask set force generate flag");
        return E_OK;
    }
    CHECK_AND_RETURN_RET_LOG(type == CloudSyncPrepareDataType::ASSET_MULTISTATE_INCOMPLETE, E_ERR,
                             "Invalid CloudSyncPrepareDataType: %{public}d", static_cast<int32_t>(type));
    // check-then-set 必须原子完成，防止并发调用双提交
    bool expected = false;
    if (!submitRunning_.compare_exchange_strong(expected, true)) {
        MEDIA_WARN_LOG("SubmitCloudSyncPreparedDataTask reject new task, a task is already running ");
        return E_ERR;
    }

#ifdef ABILITY_CAMERA_SUPPORT
    if (nullptr == executor_) {
        executor_ = std::make_unique<OHOS::ThreadPool>("SubmitPreparedDataTaskExecutor");
        if (executor_ == nullptr) {
            submitRunning_.store(false);
            MEDIA_ERR_LOG("Failed to Make Executor.");
            return E_ERR;
        }
        executor_->SetMaxTaskNum(1);
        executor_->Start(1);

        MultiStagesPhotoCaptureManager::GetInstance().SetProcessImageDoneCallback(
            [this](bool success, const std::string &photoId) {
                std::lock_guard<std::mutex> lock(mtx_);
                if (photoId.empty() || photoId != submitPhotoId_) {
                    return;
                }
                callbackDone_.store(true);
                cv_.notify_one();
                MEDIA_INFO_LOG("ProcessImageDoneCallback photoId = %{public}s", photoId.c_str());
                submitCount_++;
                if (!success || submitCount_ >= SUBMIT_MAX) {
                    StopSubmitLocked();
                    return;
                }
                SubmitNextCloudSyncPreparedDataTask();
            }
        );
    }

    SubmitNextCloudSyncPreparedDataTask();
#endif

    return E_OK;
}

void CloudMediaEnhanceService::SubmitNextCloudSyncPreparedDataTask()
{
    executor_->AddTask([this]() {
        auto [fileId, photoId] = this->enhanceDao_.GetNextUnPreparedData();
        MEDIA_INFO_LOG("GetNextUnPreparedData FileId = %{public}s, PhotoId = %{public}s",
            fileId.c_str(), photoId.c_str());
        {
            // submitPhotoId_ 与相机回调线程共享，读改写须持锁；锁内仅做判定与赋值
            std::lock_guard<std::mutex> lock(mtx_);
            if (fileId.empty() || submitPhotoId_ == photoId) {
                StopSubmitLocked();
                return;
            }
            submitPhotoId_ = photoId;
        }

        const std::string highQualityMode = std::to_string(static_cast<int32_t>(RequestPolicy::HIGH_QUALITY_MODE));
        vector<std::string> columns { fileId, highQualityMode };
        std::string uriStr = CONST_PAH_PROCESS_IMAGE;
        MediaFileUtils::UriAppendKeyValue(uriStr, "api_version", std::to_string(MEDIA_API_VERSION_V10));
        Uri uri(uriStr);
        MediaLibraryCommand cmd(uri);
        MultiStagesPhotoCaptureManager::GetInstance().HandleMultiStagesOperation(cmd, columns);
        callbackDone_.store(false);

        SubmitTaskTimeoutCheck();
    });
}

void CloudMediaEnhanceService::SubmitTaskTimeoutCheck()
{
    std::unique_lock<std::mutex> lock(mtx_);
    auto timeout = std::chrono::system_clock::now() + std::chrono::seconds(SUBMIT_TIMEOUT_SECONDS);
    while (!callbackDone_.load()) {
        if (cv_.wait_until(lock, timeout) == std::cv_status::timeout) {
            MEDIA_WARN_LOG("Submit task timeout !");
            lock.unlock();
            StopSubmit();
            return;
        }
    }
    MEDIA_INFO_LOG("Submit timeout check end");
}

void CloudMediaEnhanceService::StopSubmit()
{
    std::lock_guard<std::mutex> lock(mtx_);
    StopSubmitLocked();
}

void CloudMediaEnhanceService::StopSubmitLocked()
{
    MEDIA_INFO_LOG("SubmitCloudSyncPreparedDataTask StopSubmit, submitCount = %{public}d", submitCount_);
    submitCount_ = 0;
    submitPhotoId_.clear();
    submitRunning_.store(false);
}
// LCOV_EXCL_STOP
}  // namespace OHOS::Media::CloudSync