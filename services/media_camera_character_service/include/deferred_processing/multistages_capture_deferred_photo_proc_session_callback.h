/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#ifndef MULTISTAGES_CAPTURE_DEFERRED_PHOTO_PROC_SESSION_CALLBACK_H
#define MULTISTAGES_CAPTURE_DEFERRED_PHOTO_PROC_SESSION_CALLBACK_H

#ifdef ABILITY_CAMERA_SUPPORT
#include <memory>
#include <mutex>
#include <string>
#include <sstream>

#include "camera_character_types.h"
#include "camera_mapper.h"
#include "deferred_photo_proc_session.h"
#include "result_set_utils.h"
#include "medialibrary_command.h"
#include "user_define_notify_info.h"
#include "file_asset.h"

namespace OHOS {
namespace Media {
using namespace Notification;
class Picture;
#define EXPORT __attribute__ ((visibility ("default")))
using ProcessDoneHandler = std::function<void(bool, const std::string &)>;

struct PictureExtraInfo {
    std::string imageId;
    uint32_t cloudImageEnhanceFlag;
    int32_t modifyType;
    uint32_t captureEnhancementFlag;
    PictureExtraInfo() : imageId(""), cloudImageEnhanceFlag(0), modifyType(0), captureEnhancementFlag(0)
    {}
    PictureExtraInfo(
        std::string imageId, uint32_t cloudImageEnhanceFlag, int32_t modifyType, uint32_t captureEnhancementFlag)
        : imageId(imageId), cloudImageEnhanceFlag(cloudImageEnhanceFlag), modifyType(modifyType),
          captureEnhancementFlag(captureEnhancementFlag)
    {}
};

class MultiStagesCaptureDeferredPhotoProcSessionCallback : public CameraStandard::IDeferredPhotoProcSessionCallback {
public:
    EXPORT MultiStagesCaptureDeferredPhotoProcSessionCallback();
    EXPORT ~MultiStagesCaptureDeferredPhotoProcSessionCallback();

    void OnProcessImageDone(const std::string &imageId, const uint8_t *addr, const long bytes,
        uint32_t cloudImageEnhanceFlag) override;
    EXPORT void OnProcessImageDone(const std::string &imageId, std::shared_ptr<CameraStandard::PictureIntf> pictureIntf,
        const DpsMetadata &metadata) override;
    EXPORT void OnProcessImageDone(const std::string &imageId, const std::vector<CameraStandard::ImageFd> &imageFds,
        std::shared_ptr<CameraStandard::PictureIntf> lcdImage, const DpsMetadata& metadata) override;
    void OnDeliveryLowQualityLcd(const std::string &imageId,
        std::shared_ptr<CameraStandard::PictureIntf> picture) override;
    void OnDeliveryLowQualityImage(const std::string &imageId,
        std::shared_ptr<CameraStandard::PictureIntf> picture, const DpsMetadata& metadata) override;
    EXPORT void OnError(const std::string &imageId, const CameraStandard::DpsErrorCode error,
        const DpsMetadata &metadata) override;
    void OnStateChanged(const CameraStandard::DpsStatusCode state) override;

    void SetProcessImageDoneCallback(const ProcessDoneHandler &func);

    // 端侧AI增强
    void OnImageEnhancementProcessingProgress(const std::string &imageId, float progress) override;

private:
    OnProcessImageWrapper ConvertOnProcessParam(const uint8_t *addr, const long bytes, uint32_t cloudImageEnhanceFlag);

    // YUV
    OnProcessImageWrapper ConvertOnProcessParam(std::shared_ptr<CameraStandard::PictureIntf> pictureIntf,
        const DpsMetadata &metadata);
    OnProcessImageWrapper ConvertOnProcessParam(const std::vector<CameraStandard::ImageFd>& imageFds,
        std::shared_ptr<CameraStandard::PictureIntf> lcdImage, const DpsMetadata& metadata);

    void OnProcessInternal(const std::string &imageId, const OnProcessImageWrapper &param, CameraPipelineType type);
    void OnProcessEnhancementInternal(const std::string &imageId, const OnProcessImageWrapper &param,
        CameraPipelineType type);
    
    EXPORT void OnErrorProcessInternal(const string &imageId, const CameraStandard::DpsErrorCode error);
    EXPORT void OnErrorEnhancementInternal(const string &imageId, const CameraStandard::DpsErrorCode error);

    EXPORT void HandleForNullData(const std::string &imageId, std::shared_ptr<Media::Picture> picture);
    EXPORT void HandleForIsTemp(const std::shared_ptr<FileAsset> &fileAsset, std::shared_ptr<Media::Picture> &picture,
        const MediaDpsMetadata &metadata);
    EXPORT void HandleOnProcessImageDone(const string &imageId, const uint8_t *addr,
        const long bytes, uint32_t cloudImageEnhanceFlag);
    void HandleOnProcessImageDone(
        const std::string &imageId, std::shared_ptr<CameraStandard::PictureIntf> pictureIntf,
        const DpsMetadata &metadata);
    EXPORT int32_t UpdatePhotoQuality(const int32_t &fileId);
    EXPORT void UpdatePhotoQuality(const int32_t &fileId, NativeRdb::ValuesBucket &updateValues);
    EXPORT void UpdateCEAvailable(const int32_t &fileId, uint32_t cloudImageEnhanceFlag,
        NativeRdb::ValuesBucket &updateValues, int32_t modifyType = 0);
    EXPORT void GetCommandByImageId(const std::string &imageId, MediaLibraryCommand &cmd);
    EXPORT void UpdateHighQualityPictureInfo(const int32_t &fileId, uint32_t cloudImageEnhanceFlag,
         int32_t modifyType = 0,  uint32_t captureEnhancementFlag = 0);
    EXPORT void NotifyIfTempFile(const std::shared_ptr<FileAsset> &fileAsset, bool isError = false);
    EXPORT void ProcessAndSaveHighQualityImage(const std::shared_ptr<FileAsset> &fileAsset,
        std::shared_ptr<Media::Picture> picture, const MediaDpsMetadata &metadata);
    void CallProcessImageDone(bool success, const std::string &photoId);
    EXPORT void UpdateMultiShotValues(const int32_t &fileId, uint32_t captureEnhancementFlag,
        NativeRdb::ValuesBucket &updateValues);

private:
    ProcessDoneHandler processDoneCallback_;
    // 保护 processDoneCallback_ 的并发写↔读: 初始化线程 Set 写 std::function 与 DpsSession
    // 回调线程 Call 读+调用并发时, 会命中 functor 替换中间态甚至已析构的旧 functor (UAF)。
    // 该锁为叶子锁, 不与 DpsSession/Manager 内部锁嵌套 (回调在锁外执行)。
    std::mutex callbackMutex_;
};
} // namespace Media
} // namespace OHOS
#endif
#endif  // MULTISTAGES_CAPTURE_DEFERRED_PHOTO_PROC_SESSION_CALLBACK_H