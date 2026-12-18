/*
 * Copyright (C) 2022-2024 Huawei Device Co., Ltd.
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

#ifndef FRAMEWORKS_SERVICES_THUMBNAIL_SERVICE_INCLUDE_ITHUMBNAIL_HELPER_H_
#define FRAMEWORKS_SERVICES_THUMBNAIL_SERVICE_INCLUDE_ITHUMBNAIL_HELPER_H_

#include <functional>
#include <map>
#include <memory>
#include <shared_mutex>

#include "ability_connect_callback_stub.h"
#include "fa_ability_context.h"
#include "datashare_proxy.h"
#include "datashare_values_bucket.h"
#include "result_set_bridge.h"
#include "thumbnail_const.h"
#include "thumbnail_generate_worker.h"
#include "thumbnail_utils.h"
#include "pixel_map.h"

namespace OHOS {
namespace Media {

class ThumbnailHelperEncoder;
class ThumbnailEncoderContract;
class ThumbRetryRecord;
enum WaitStatus {
    INSERT,
    WAIT_SUCCESS,
    WAIT_CONTINUE,
    WAIT_FAILED,
    TIMEOUT,
};

enum CloudLoadType {
    NONE,
    CLOUD_READ_THUMB,
    CLOUD_READ_LCD,
    CLOUD_DOWNLOAD,
};

enum CloudReadStatus {
    START,
    SUCCESS,
    FAIL,
};

class ThumbnailSyncStatus {
public:
    bool CheckSavedFileMap(const std::string &id, ThumbnailType type, const std::string &dateModified);
    EXPORT bool UpdateSavedFileMap(const std::string &id, ThumbnailType type, const std::string &dateModified);
    std::condition_variable cond_;
    std::mutex mtx_;
    bool isSyncComplete_{false};
    bool isCreateThumbnailSuccess_{false};
    std::string latestDateModified_{"0"};
    std::map<std::string, std::string> latestSavedFileMap_;
    std::atomic<CloudReadStatus> CloudLoadThumbnailStatus_{START};
    std::atomic<CloudReadStatus> CloudLoadLcdStatus_{START};
    std::atomic<CloudLoadType> cloudLoadType_{NONE};
};

using ThumbnailMap = std::map<std::string, std::shared_ptr<ThumbnailSyncStatus>>;

// 生成结果处置策略：DoCreate* 只负责生成机制（取源/解码/存文件）并报告结果，
// 落库/通知/入重试队列等动作由注入的策略决定。默认策略等价于历史行为。
struct GenPolicy {
    std::function<void(ThumbRdbOpt &opts, ThumbnailData &data)> onSuccess;
    std::function<void(ThumbRdbOpt &opts, ThumbnailData &data)> onFailure;
};
class ThumbnailWait {
public:
    EXPORT ThumbnailWait(bool release);
    EXPORT ~ThumbnailWait();

    WaitStatus InsertAndWait(const std::string &id, ThumbnailType type, const std::string &dateModified,
        const std::string &timeStamp);
    WaitStatus CloudInsertAndWait(const std::string &id, CloudLoadType cloudLoadType);
    void CheckAndWait(const std::string &id, bool isLcd, const std::string &timeStamp = "");
    void UpdateThumbnailMap();
    void UpdateCloudLoadThumbnailMap(CloudLoadType cloudLoadType, bool isLoadSuccess);

    EXPORT bool TrySaveCurrentPixelMap(ThumbnailData &data, ThumbnailType type);
    EXPORT bool TrySaveCurrentPicture(ThumbnailData &data, const bool isSourceEx, const std::string &tempOutputPath);

private:
    void Notify();
    std::string id_;
    std::string dateModified_;
    bool needRelease_{false};
    bool hasGenerateThumbnail_{true};
    static ThumbnailMap thumbnailMap_;
    static std::shared_mutex mutex_;
};

class IThumbnailHelper {
public:
    IThumbnailHelper() = default;
    virtual ~IThumbnailHelper() = default;
    EXPORT static void CreateLcdAndThumbnail(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static bool DoCreateLcdAndThumbnail(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static void CreateLcd(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static void CreateThumbnail(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static void CreateAstc(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static void CreateAstcEx(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static void AddThumbnailGenerateTask(ThumbnailGenerateExecute executor,
        const ThumbnailTaskType &taskType, const ThumbnailTaskPriority &priority);
    EXPORT static void AddThumbnailGenerateTask(ThumbnailGenerateExecute executor, ThumbRdbOpt &opts,
        ThumbnailData &thumbData, const ThumbnailTaskType &taskType, const ThumbnailTaskPriority &priority,
        std::shared_ptr<ExecuteParamBuilder> param = nullptr);
    EXPORT static std::unique_ptr<PixelMap> GetPixelMap(const std::vector<uint8_t> &image, Size &size);
    // 注入重试记录组件，失败入队点在默认策略内部读取当前值（延迟绑定，注入先后不限）
    EXPORT static bool SetRetryRecord(const std::shared_ptr<ThumbRetryRecord> &record);
    EXPORT static std::shared_ptr<ThumbRetryRecord> GetRetryRecord();
    // thumb 默认策略：成功 CacheThumbnailState(true)，失败 CacheThumbnailState(false) 并入重试队列
    EXPORT static const GenPolicy &DefaultThumbPolicy();
    // lcd 默认策略：失败写 GENERATE_LCD_FAILED 并入重试队列；成功态由生成流程内部回写
    EXPORT static const GenPolicy &DefaultLcdPolicy();
    EXPORT static bool DoCreateLcd(ThumbRdbOpt &opts, ThumbnailData &data,
        const GenPolicy &policy = DefaultLcdPolicy());
    EXPORT static bool DoCreateThumbnail(ThumbRdbOpt &opts, ThumbnailData &data,
        const GenPolicy &policy = DefaultThumbPolicy());
    EXPORT static bool DoCreateAstcEx(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool DoCreateAstcMthAndYear(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool DoRotateThumbnail(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool DoRotateThumbnailEx(ThumbRdbOpt &opts, ThumbnailData &data, int32_t fd, ThumbnailType thumbType);
    EXPORT static bool IsPureCloudImage(ThumbRdbOpt &opts);
    EXPORT static void DeleteMonthAndYearAstc(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static void UpdateAstcDateTaken(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static bool CacheThumbnailState(const ThumbRdbOpt &opts, ThumbnailData &data, const bool isSuccess);
    EXPORT static void UpdateHighlightDbState(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static void CreateAstcOnlyWithThm(std::shared_ptr<ThumbnailTaskData> &data);
    EXPORT static bool DoSilentUpgradeAstc(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool SetEncoder(const std::shared_ptr<ThumbnailEncoderContract> &encoder);
private:
    static std::shared_ptr<ThumbnailHelperEncoder> encoder_;
    static std::shared_ptr<ThumbRetryRecord> retryRecord_;
    EXPORT static bool EncodeDayViewAstc6x6(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool TrySavePixelMap(ThumbnailData &data, ThumbnailType type);
    EXPORT static bool TrySavePicture(ThumbnailData &data, const bool isSourceEx, const std::string &tempOutputPath);
    EXPORT static bool SaveLcdPixelMapSource(ThumbRdbOpt &opts, ThumbnailData &data, const bool isSourceEx);
    EXPORT static bool SaveLcdPictureSource(ThumbRdbOpt &opts, ThumbnailData &data, const bool isSourceEx);
    EXPORT static bool GenThumbnailEx(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool TryLoadSource(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool GenMonthAndYearAstc(std::shared_ptr<PixelMap> pixelMap, ThumbnailData &data);
    EXPORT static bool CacheSuccessState(const ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool CacheFailState(const ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static int32_t CacheThumbDbState(const ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static int32_t CacheDirtyState(const ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool IsCreateThumbnailSuccess(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool IsCreateThumbnailExSuccess(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool IsCreateLcdSuccess(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool IsCreateLcdExSuccess(ThumbRdbOpt &opts, ThumbnailData &data);
    EXPORT static bool StorePicture(ThumbnailData &data,
        const std::shared_ptr<Picture>& picture, const bool isSourceEx);
    EXPORT static Size GetLcdDesiredSize(const ThumbnailData& data, const bool isSourceEx);
    // sizeLimit unit: Byte
    EXPORT static bool StorePictureLowQuality(ThumbnailData &data,
        const std::shared_ptr<Picture>& picture, const bool isSourceEx, const size_t sizeLimit);
    EXPORT static bool StoreLcdPixelMapLowQuality(ThumbnailData& data,
        const std::shared_ptr<PixelMap>& pixelMap, const bool isSourceEx, const size_t sizeLimit);
};
} // namespace Media
} // namespace OHOS

#endif  // FRAMEWORKS_SERVICES_THUMBNAIL_SERVICE_INCLUDE_ITHUMBNAIL_HELPER_H_
