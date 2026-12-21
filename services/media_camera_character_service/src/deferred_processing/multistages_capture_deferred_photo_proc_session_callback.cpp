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

#define MLOG_TAG "MultiStagesCaptureDeferredPhotoProcSessionCallback"

#include "multistages_capture_deferred_photo_proc_session_callback.h"

#include <sstream>
#include <sys/mman.h>

#include "camera_asset_pipeline.h"
#include "camera_character_types.h"
#include "database_adapter.h"
#include "file_utils.h"
#include "local_enhancement_manager.h"
#include "media_exif.h"
#include "media_file_utils.h"
#include "media_file_uri.h"
#include "media_log.h"
#include "media_uri_utils.h"
#include "medialibrary_asset_operations.h"
#include "multistages_capture_dao.h"
#include "medialibrary_errno.h"
#include "medialibrary_notify.h"
#include "medialibrary_object_utils.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_tracer.h"
#include "multistages_camera_capture_manager.h"
#include "multistages_capture_manager.h"
#include "multistages_capture_dfx_result.h"
#include "multistages_capture_dfx_total_time.h"
#include "multistages_capture_dfx_save_camera_photo.h"
#include "multistages_capture_notify.h"
#include "multistages_capture_notify_info.h"
#include "multistages_capture_request_task_manager.h"
#include "multistages_moving_photo_capture_manager.h"
#include "medialibrary_notify_new.h"
#include "result_set_utils.h"
#include "media_change_effect.h"
#include "exif_metadata.h"
#include "picture_adapter.h"
#include "dfx_manager.h"
#include "dps_metadata_info.h"
#include "high_quality_scan_file_callback.h"
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
#include "enhancement_manager.h"
#endif
#include "refresh_business_name.h"

using namespace std;
using namespace OHOS::CameraStandard;
using namespace OHOS::Media::Notification;

constexpr int32_t ORIENTATION_0 = 1;
constexpr int32_t ORIENTATION_90 = 6;
constexpr int32_t ORIENTATION_180 = 3;
constexpr int32_t ORIENTATION_270 = 8;
constexpr uint32_t MANUAL_ENHANCEMENT = 1;
constexpr uint32_t AUTO_ENHANCEMENT = 1 << 1;
constexpr uint32_t MULTISHOT_CLOUD_OFFSET = 1;
constexpr const char* CLOUD_FLAG = "cloudImageEnhanceFlag";
constexpr const char* CPATURE_FLAG = "captureEnhancementFlag";
constexpr const char* EDIT_DATA_FLAG = "editData";
constexpr uint32_t MOVINGPHOTO_VIDEO_ENHANCEMENT = 1 << 2;
static constexpr int32_t BOTH = 2;

static const std::unordered_map<int, int> ORIENTATION_MAP = {
    {0, ORIENTATION_0},
    {90, ORIENTATION_90},
    {180, ORIENTATION_180},
    {270, ORIENTATION_270}
};

const std::string HIGH_TEMPERATURE = "high_temperature";

namespace OHOS {
namespace Media {
static const std::unordered_map<DpsErrorCode, MediaDpsErrorCode> ERROR_CODE_MAP = {
    { ERROR_IMAGE_PROC_INVALID_PHOTO_ID,    MediaDpsErrorCode::MEDIA_ERROR_IMAGE_PROC_INVALID_PHOTO_ID },
    { ERROR_IMAGE_PROC_FAILED,              MediaDpsErrorCode::MEDIA_ERROR_IMAGE_PROC_FAILED },
    { ERROR_IMAGE_PROC_TIMEOUT,             MediaDpsErrorCode::MEDIA_ERROR_IMAGE_PROC_TIMEOUT },
    { ERROR_IMAGE_PROC_ABNORMAL,            MediaDpsErrorCode::MEDIA_ERROR_IMAGE_PROC_ABNORMAL },
    { ERROR_IMAGE_PROC_INTERRUPTED,         MediaDpsErrorCode::MEDIA_ERROR_IMAGE_PROC_INTERRUPTED },
    { ERROR_IMAGE_PROC_MODEL_UNAVAILABLE,   MediaDpsErrorCode::MEDIA_ERROR_IMAGE_PROC_MODEL_UNAVAILABLE },
    { ERROR_IMAGE_PROC_RESOURCE_REMOVED,    MediaDpsErrorCode::MEDIA_ERROR_IMAGE_PROC_RESOURCE_REMOVED },
};

MultiStagesCaptureDeferredPhotoProcSessionCallback::MultiStagesCaptureDeferredPhotoProcSessionCallback()
{}

MultiStagesCaptureDeferredPhotoProcSessionCallback::~MultiStagesCaptureDeferredPhotoProcSessionCallback()
{}

static MediaDpsMetadata ConvertDpsMetadata(const DpsMetadata &metadata, bool needDfx)
{
    MediaDpsMetadata mediaMetadata;
    mediaMetadata.isReady = true;
    metadata.Get(CLOUD_FLAG, mediaMetadata.cloudImageEnhanceFlag);
    metadata.Get(CPATURE_FLAG, mediaMetadata.captureEnhancementFlag);
    metadata.Get(EDIT_DATA_FLAG, mediaMetadata.editData);

    metadata.Get(DEFERRED_IMAGE_PROCESS_TYPE_KEY, mediaMetadata.imageProcessType);
    metadata.Get(DPS_LOCAL_IMAGE_ENHANCE_FLAG_KEY, mediaMetadata.localEnhancementAbilityFlag);

    if (needDfx) {
        DfxManager::GetInstance()->HandleMultishotInfoMultishotNum(mediaMetadata.captureEnhancementFlag);
    }
    MEDIA_INFO_LOG("ConvertDpsMetadata: %{public}s.", mediaMetadata.ToString().c_str());
    return mediaMetadata;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::NotifyIfTempFile(
    const std::shared_ptr<FileAsset> &fileAsset, bool isError)
{
    CHECK_AND_RETURN_LOG(fileAsset != nullptr, "resultSet is nullptr");
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_LOG(watch != nullptr, "get instance notify failed NotifyIfTempFile abortion");

    string extrUri = MediaFileUtils::GetExtraUri(fileAsset->GetDisplayName(), fileAsset->GetPath());
    auto notifyUri = MediaFileUtils::GetUriByExtrConditions(CONST_ML_FILE_URI_PREFIX +
        MediaFileUri::GetMediaTypeUri(fileAsset->GetMediaType(), MEDIA_API_VERSION_V10) + "/",
        to_string(fileAsset->GetId()), extrUri);
    notifyUri = MediaFileUtils::GetUriWithoutDisplayname(notifyUri);
    if (isError) {
        notifyUri += HIGH_TEMPERATURE;
    }
    MEDIA_DEBUG_LOG("MultistagesCapture notify: %{public}s", notifyUri.c_str());
    watch->Notify(notifyUri, NOTIFY_UPDATE);
}

int32_t MultiStagesCaptureDeferredPhotoProcSessionCallback::UpdatePhotoQuality(const int32_t &fileId)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdatePhotoQuality " + std::to_string(fileId));
    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    NativeRdb::ValuesBucket updateValues;
    updateValues.PutInt(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
    updateCmd.SetValueBucket(updateValues);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, fileId);
    int32_t updatePhotoQualityResult = DatabaseAdapter::Update(updateCmd);
    return updatePhotoQualityResult;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::UpdatePhotoQuality(const int32_t &fileId,
    NativeRdb::ValuesBucket &updateValues)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdatePhotoQuality " + std::to_string(fileId));
    updateValues.PutInt(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
}

static void CheckMovingPhotoFlag(uint32_t cloudImageEnhanceFlag, NativeRdb::ValuesBucket &updateValues)
{
    MEDIA_INFO_LOG("start CheckMovingPhotoFlag cloudImageEnhanceFlag: %{public}d", cloudImageEnhanceFlag);
    if (cloudImageEnhanceFlag & MOVINGPHOTO_VIDEO_ENHANCEMENT) {
        updateValues.PutInt(PhotoColumn::PHOTO_CE_AVAILABLE,
            static_cast<int32_t>(CloudEnhancementAvailableType::NOT_SUPPORT));
        updateValues.PutInt(PhotoColumn::PHOTO_MOVINGPHOTO_ENHANCEMENT_TYPE, BOTH);
    }
    return;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::UpdateCEAvailable(const int32_t& fileId,
    uint32_t cloudImageEnhanceFlag, NativeRdb::ValuesBucket &updateValues, int32_t modifyType)
{
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} fileId: %{public}d, modify type is %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__, fileId, modifyType);

    int32_t ceAvailable = static_cast<int32_t>(CloudEnhancementAvailableType::SUPPORT);
    if (modifyType == static_cast<int32_t>(FirstStageModifyType::EDITED)) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} fileId: %{public}d edited",
            MLOG_TAG, __FUNCTION__, __LINE__, fileId);
        ceAvailable = static_cast<int32_t>(CloudEnhancementAvailableType::EDIT);
    } else if (modifyType == static_cast<int32_t>(FirstStageModifyType::TRASHED)) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} fileId: %{public}d trashed",
            MLOG_TAG, __FUNCTION__, __LINE__, fileId);
        ceAvailable = static_cast<int32_t>(CloudEnhancementAvailableType::TRASH);
    }

    if (cloudImageEnhanceFlag & AUTO_ENHANCEMENT) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} fileId: %{public}d is AUTO_ENHANCEMENT",
            MLOG_TAG, __FUNCTION__, __LINE__, fileId);
        updateValues.PutInt(PhotoColumn::PHOTO_IS_AUTO, static_cast<int32_t>(CloudEnhancementIsAutoType::AUTO));
        updateValues.PutInt(PhotoColumn::PHOTO_CE_AVAILABLE, ceAvailable);
        CheckMovingPhotoFlag(cloudImageEnhanceFlag, updateValues);
    } else if (cloudImageEnhanceFlag & MANUAL_ENHANCEMENT) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} fileId: %{public}d is MANUAL_ENHANCEMENT",
            MLOG_TAG, __FUNCTION__, __LINE__, fileId);
        updateValues.PutInt(PhotoColumn::PHOTO_CE_AVAILABLE, ceAvailable);
        CheckMovingPhotoFlag(cloudImageEnhanceFlag, updateValues);
    } else {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} fileId: %{public}d doesn't support enhancement",
            MLOG_TAG, __FUNCTION__, __LINE__, fileId);
        updateValues.PutInt(PhotoColumn::PHOTO_CE_AVAILABLE,
            static_cast<int32_t>(CloudEnhancementAvailableType::NOT_SUPPORT));
    }
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::UpdateMultiShotValues(
    const int32_t& fileId, uint32_t captureEnhancementFlag, NativeRdb::ValuesBucket &updateValues)
{
    // 更新一拍多得字段值
    updateValues.PutInt(PhotoColumn::SUPPORTED_DEFERRED_EFFECTS, captureEnhancementFlag);
    int32_t deferredEffectStatus =  (captureEnhancementFlag >= static_cast<uint32_t>(DeferredEffects::BLUR)
        && captureEnhancementFlag <= static_cast<uint32_t>(DeferredEffects::BLUR_SNAP_REMOTE))
        ? static_cast<int32_t>(DeferredEffectsStatus::ASSET_SUPPORT)
        : static_cast<int32_t>(DeferredEffectsStatus::ASSET_NOT_SUPPORT);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "UpdateMultiShotValues deferredEffectStatus is %{public}d, "
        "captureEnhancementFlag is %{public}u",
        MLOG_TAG, __FUNCTION__, __LINE__,
        deferredEffectStatus, captureEnhancementFlag);
    updateValues.PutInt(PhotoColumn::DEFERRED_EFFECT_STATUS, deferredEffectStatus);
}

static MediaDpsErrorCode ConvertDpsErrorCode(const DpsErrorCode errorCode)
{
    if (ERROR_CODE_MAP.find(errorCode) == ERROR_CODE_MAP.end()) {
        MEDIA_ERR_LOG("errorCode is not in map, %{public}d.", static_cast<int32_t>(errorCode));
        return MediaDpsErrorCode::UNDEFINED;
    }
    return ERROR_CODE_MAP.at(errorCode);
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnErrorProcessInternal(
    const string &imageId, const DpsErrorCode error)
{
    auto errorCode = ConvertDpsErrorCode(error);
    CameraPipelineType type = CameraPipelineType::UNDEFINED;
    auto pipeline = MultistagesCameraCaptureManager::GetInstance().GetPipelineByPhotoId(imageId, type);
    if (pipeline == nullptr) {
        MEDIA_ERR_LOG("pipeline is nullptr, photoId: %{public}s, pipelineType: %{public}d.",
            imageId.c_str(), static_cast<int32_t>(type));
        return;
    }
    bool isMovingPhoto = false;
    bool ret = pipeline->OnProcessImageError(errorCode, isMovingPhoto);
    if (error != ERROR_SESSION_SYNC_NEEDED && ret) {
        int32_t mediaType = isMovingPhoto ? static_cast<int32_t>(MultiStagesCaptureMediaType::MOVING_PHOTO_IMAGE)
                                          : static_cast<int32_t>(MultiStagesCaptureMediaType::IMAGE);
        MultiStagesCaptureDfxResult::Report(imageId, static_cast<int32_t>(error), mediaType);
    }

    if (error == ERROR_IMAGE_PROC_INVALID_PHOTO_ID || error == ERROR_IMAGE_PROC_FAILED ||
        error == ERROR_IMAGE_PROC_RESOURCE_REMOVED) {
        size_t count = MultistagesCameraCaptureManager::GetInstance().DeletePipelineWithPhotoId(imageId, false);
        MEDIA_INFO_LOG("DeletePipelineWithPhotoId count: %{public}zu.", count);
    }
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnErrorEnhancementInternal(
    const string &imageId, const DpsErrorCode error)
{
    auto errorCode = ConvertDpsErrorCode(error);
    CameraPipelineType type = CameraPipelineType::UNDEFINED;
    auto pipeline = LocalEnhancementManager::GetInstance().GetLocalEnhancementPipeline(imageId, type);
    if (pipeline == nullptr) {
        MEDIA_ERR_LOG("pipeline is nullptr, photoId: %{public}s, pipelineType: %{public}d.",
            imageId.c_str(), static_cast<int32_t>(type));
        LocalEnhancementManager::GetInstance().RemoveEnhancementProgress(imageId);
        return;
    }
    bool ret = pipeline->OnEnhancementImageError(errorCode);
    LocalEnhancementManager::GetInstance().RemoveEnhancementProgress(imageId);

    if (error == ERROR_IMAGE_PROC_INVALID_PHOTO_ID || error == ERROR_IMAGE_PROC_FAILED ||
        error == ERROR_IMAGE_PROC_RESOURCE_REMOVED) {
        size_t count = LocalEnhancementManager::GetInstance().DeleteLocalEnhancementPipeline(imageId);
        MEDIA_INFO_LOG("DeleteLocalEnhancement photoid: %{public}s, count: %{public}zu", imageId.c_str(), count);
    }
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnError(const string &imageId, const DpsErrorCode error,
    const DpsMetadata &metadata)
{
    MediaLibraryTracer tracer;
    tracer.Start("OnError " + imageId);
    HILOG_COMM_ERROR("%{public}s:{%{public}s:%{public}d} error %{public}d, photoid: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, static_cast<int32_t>(error), imageId.c_str());
    
    if (error == ERROR_SESSION_SYNC_NEEDED) {
        MultiStagesPhotoCaptureManager::GetInstance().SyncWithDeferredProcSession();
    } else {
        MediaDpsMetadata mediaMetadata = ConvertDpsMetadata(metadata, false);
        auto errorCode = ConvertDpsErrorCode(error);
        switch (mediaMetadata.imageProcessType) {
            case ImageProcessType::DPS_STAGE_TWO: {
                OnErrorProcessInternal(imageId, error);
                break;
            }
            case ImageProcessType::DPS_LOCAL_IMAGE_ENHANCEMENT: {
                OnErrorEnhancementInternal(imageId, error);
                break;
            }
            default: {
                MEDIA_ERR_LOG("invalid process, %{public}d.", mediaMetadata.imageProcessType);
                break;
            }
        }
    }

    CallProcessImageDone(false, imageId);
    MultiStagesPhotoCaptureManager::GetInstance().NotifyProcessImage();
}

static void HandleOrientation(const std::shared_ptr<FileAsset> &fileAsset, std::shared_ptr<Media::Picture> picture)
{
    if (fileAsset == nullptr || picture == nullptr) {
        MEDIA_ERR_LOG("fileAsset or picture is nullptr.");
        return;
    }
    int32_t orientation = fileAsset->GetOrientation();
    if (orientation != 0) {
        auto metadata = picture->GetExifMetadata();
        CHECK_AND_RETURN_LOG(metadata != nullptr, "metadata is null");
        auto imageSourceOrientation = ORIENTATION_MAP.find(orientation);
        CHECK_AND_RETURN_LOG(imageSourceOrientation != ORIENTATION_MAP.end(),
            "imageSourceOrientation value is invalid.");
        metadata->SetValue(PHOTO_DATA_IMAGE_ORIENTATION, std::to_string(imageSourceOrientation->second));
    }
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::ProcessAndSaveHighQualityImage(
    const std::shared_ptr<FileAsset> &fileAsset, std::shared_ptr<Media::Picture> picture,
    const MediaDpsMetadata &metadata)
{
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("fileAsset is nullptr");
        return;
    }
    HandleOrientation(fileAsset, picture);

    bool isMovingPhoto = (fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    int32_t mediaType = isMovingPhoto ? static_cast<int32_t>(MultiStagesCaptureMediaType::MOVING_PHOTO_IMAGE) :
        static_cast<int32_t>(MultiStagesCaptureMediaType::IMAGE);
    // 裸picture落盘处理
    std::shared_ptr<Media::Picture> resultPicture = nullptr;
    bool isTakeEffect = false;
    int ret = MediaLibraryPhotoOperations::ProcessMultistagesPhotoForPicture(
        fileAsset, picture, resultPicture, isTakeEffect);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("Save high quality image failed. ret: %{public}d, errno: %{public}d", ret, errno);
        MultiStagesCaptureDfxResult::Report(fileAsset->GetPhotoId(),
            static_cast<int32_t>(MultiStagesCaptureResultErrCode::SAVE_IMAGE_FAIL), mediaType);
    }

    // 效果模式切换不改 modifyType 规格, 仅由落盘层按 effectMode 决定只替换 source
    bool isEdited = fileAsset->GetPhotoEditTime() > 0;
    bool isTrashed = fileAsset->GetIsTrash() > 0;
    int32_t modifyType = isEdited ? static_cast<int32_t>(FirstStageModifyType::EDITED) :
        (isTrashed ? static_cast<int32_t>(FirstStageModifyType::TRASHED) :
            static_cast<int32_t>(FirstStageModifyType::NOT_MODIFIED));
    UpdateHighQualityPictureInfo(
        fileAsset->GetId(), metadata.cloudImageEnhanceFlag, modifyType, metadata.captureEnhancementFlag);

    MediaLibraryObjectUtils::ScanFileAsync(
        fileAsset->GetPath(), to_string(fileAsset->GetId()), MediaLibraryApi::API_10, isMovingPhoto, resultPicture,
        HighQualityScanFileCallback::Create(fileAsset->GetId()));
    MultistagesCaptureNotify::NotifyOnProcess(fileAsset, MultistagesCaptureNotifyType::ON_PROCESS_IMAGE_DONE);
    NotifyIfTempFile(fileAsset);     // 不能删除，ani等接口尚未适配

    MultiStagesCaptureDfxTotalTime::GetInstance().Report(fileAsset->GetPhotoId(), mediaType);
    MultiStagesCaptureDfxResult::Report(fileAsset->GetPhotoId(),
        static_cast<int32_t>(MultiStagesCaptureResultErrCode::SUCCESS), mediaType);
    if (isMovingPhoto) {
        MultiStagesMovingPhotoCaptureManager::AddVideoFromMovingPhoto(fileAsset->GetId());
    }
}

std::shared_ptr<Media::Picture> GetPictureFromPictureIntf(std::shared_ptr<CameraStandard::PictureIntf> pictureIntf)
{
    if (pictureIntf == nullptr) {
        return nullptr;
    }
    auto pictureAdapter = reinterpret_cast<CameraStandard::PictureAdapter*>(pictureIntf.get());
    if (pictureAdapter == nullptr) {
        return nullptr;
    }
    return pictureAdapter->GetPicture();
}

// LCOV_EXCL_START
void MultiStagesCaptureDeferredPhotoProcSessionCallback::HandleForNullData(const std::string &imageId,
    std::shared_ptr<Media::Picture> picture)
{
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} result set is empty.", MLOG_TAG, __FUNCTION__, __LINE__);
    // 高质量图先上来，直接保存
    if (picture != nullptr) {
        MultiStagesPhotoCaptureManager::GetInstance().DealHighQualityPicture(imageId, 0, std::move(picture));
    }
    MultiStagesCaptureDfxTotalTime::GetInstance().RemoveStartTime(imageId);

    // When subType query failed, default mediaType is Image
    MultiStagesCaptureDfxResult::Report(imageId, static_cast<int32_t>(MultiStagesCaptureResultErrCode::SQL_ERR),
        static_cast<int32_t>(MultiStagesCaptureMediaType::IMAGE));
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::HandleForIsTemp(
    const std::shared_ptr<FileAsset> &fileAsset, std::shared_ptr<Media::Picture> &picture,
    const MediaDpsMetadata &metadata)
{
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture, this picture is temp.",
        MLOG_TAG, __FUNCTION__, __LINE__);
    MultiStagesPhotoCaptureManager::GetInstance().DealHighQualityPicture(fileAsset->GetPhotoId(), fileAsset->GetId(),
        std::move(picture));

    bool isEdited = fileAsset->GetPhotoEditTime() > 0;
    bool isTrashed = fileAsset->GetIsTrash() > 0;
    int32_t modifyType = isEdited ? static_cast<int32_t>(FirstStageModifyType::EDITED) :
        (isTrashed ? static_cast<int32_t>(FirstStageModifyType::TRASHED) :
            static_cast<int32_t>(FirstStageModifyType::NOT_MODIFIED));
    UpdateHighQualityPictureInfo(fileAsset->GetId(), metadata.cloudImageEnhanceFlag, modifyType);
    MultiStagesCaptureDao().UpdatePhotoDirtyNew(fileAsset->GetId());
    MultistagesCaptureNotify::NotifyOnProcess(fileAsset, MultistagesCaptureNotifyType::YUV_READY);
    NotifyIfTempFile(fileAsset);
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::HandleOnProcessImageDone(
    const std::string &imageId, std::shared_ptr<CameraStandard::PictureIntf> pictureIntf, const DpsMetadata &metadata)
{
    MediaLibraryTracer tracer;
    tracer.Start("OnProcessImageDone with PictureIntf " + imageId);
    auto mediaMetadata = ConvertDpsMetadata(metadata, true);
    std::shared_ptr<Media::Picture> picture = GetPictureFromPictureIntf(pictureIntf);
    if (picture == nullptr || picture->GetMainPixel() == nullptr) {
        HILOG_COMM_ERROR("%{public}s:{%{public}s:%{public}d} MultistagesCapture picture is null",
            MLOG_TAG, __FUNCTION__, __LINE__);
        return;
    }
    // 1. 分段式拍照已经处理完成，保存全质量图
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "OnProcessImageDone MultistagesCapture yuv photoid: %{public}s,  metadata: %{public}s ",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str(), mediaMetadata.ToString().c_str());
    
    const std::vector<std::string> columns = { MediaColumn::MEDIA_ID, MediaColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_TYPE, MediaColumn::MEDIA_NAME, MediaColumn::MEDIA_MIME_TYPE,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::PHOTO_IS_TEMP, PhotoColumn::PHOTO_ID,
        PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::PHOTO_ORIENTATION, MediaColumn::MEDIA_DATE_TRASHED,
        PhotoColumn::MOVING_PHOTO_EFFECT_MODE };
    tracer.Start("Query");
    auto fileAsset = MultiStagesCaptureDao().QueryDataByPhotoId(imageId, columns);
    tracer.Finish();
    if (fileAsset == nullptr) {
        HandleForNullData(imageId, picture);
        return;
    }

    // 2. 如果没有调用SaveCameraPhoto, 则优先缓存picture
    if (fileAsset->GetPhotoIsTemp()) {
        HandleForIsTemp(fileAsset, picture, mediaMetadata);
        return;
    }

    // 3. 高质量图正常落盘、落库
    tracer.Start("ProcessAndSaveHighQualityImage");
    ProcessAndSaveHighQualityImage(fileAsset, picture, mediaMetadata);
    tracer.Finish();

    CallProcessImageDone(true, imageId);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "MultistagesCapture yuv success photoid: %{public}s, fileid: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str(), fileAsset->GetId());
}
// LCOV_EXCL_STOP

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnProcessImageDone(
    const std::string &imageId, std::shared_ptr<CameraStandard::PictureIntf> pictureIntf, const DpsMetadata &metadata)
{
    MediaLibraryTracer tracer;
    tracer.Start("OnProcessImageDone with yuv " + imageId);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture yuv photoid: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str());

    // 参数转化
    OnProcessImageWrapper param = ConvertOnProcessParam(pictureIntf, metadata);

    switch (param.metadata.imageProcessType) {
        case ImageProcessType::DPS_STAGE_TWO: {
            OnProcessInternal(imageId, param, CameraPipelineType::YUV);
            MultiStagesPhotoCaptureManager::GetInstance().NotifyProcessImage(); // 无论执行结果, 都需要通知
            break;
        }
        case ImageProcessType::DPS_LOCAL_IMAGE_ENHANCEMENT: {
            OnProcessEnhancementInternal(imageId, param, CameraPipelineType::YUV);
            break;
        }
        default: {
            MEDIA_ERR_LOG("invalid process, %{public}d.", param.metadata.imageProcessType);
            break;
        }
    }
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnProcessInternal(const std::string &imageId,
    const OnProcessImageWrapper &param, CameraPipelineType type)
{
    CHECK_AND_RETURN_LOG(MultiStagesCaptureRequestTaskManager::IsPhotoInProcess(imageId),
        "this photo was delete or err photoId: %{public}s", imageId.c_str());
    // 1.执行
    auto pipeline = MultistagesCameraCaptureManager::GetInstance().GetPipelineByPhotoIdWithExpected(
        imageId, type);
    if (pipeline == nullptr) {
        MEDIA_ERR_LOG("failed, photoId: %{public}s.", imageId.c_str());
        return;
    }
    int32_t ret = pipeline->OnProcessImageDone(param);
    //无论成功失败: 删除raw图
    MultiStagesPhotoCaptureManager::GetInstance().RemoveImage(imageId, false);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("failed execute pipeline->OnProcessImageDone.");
        return;
    }

    // 2.清理pipeline
    size_t count = MultistagesCameraCaptureManager::GetInstance().DeletePipelineWithPhotoId(imageId, false);
    CallProcessImageDone(true, imageId);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} success yuv photoid: %{public}s, count: %{public}zu",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str(), count);
}

OnProcessImageWrapper MultiStagesCaptureDeferredPhotoProcSessionCallback::ConvertOnProcessParam(
    std::shared_ptr<CameraStandard::PictureIntf> pictureIntf, const DpsMetadata &metadata)
{
    MediaLibraryTracer tracer;
    tracer.Start("ConvertOnProcessParam");

    // 获取yuv
    OnProcessParamForYuv yuv;
    std::shared_ptr<Media::Picture> picture = GetPictureFromPictureIntf(pictureIntf);
    if (picture == nullptr || picture->GetMainPixel() == nullptr) {
        MEDIA_ERR_LOG("picture or main pixel is nullptr.");
    }
    yuv.picture = std::move(picture);

    OnProcessImageWrapper wrapper;

    wrapper.yuv = yuv;
    wrapper.metadata = ConvertDpsMetadata(metadata, true);
    MEDIA_INFO_LOG("ConvertOnProcessParam success, metadata: %{public}s", wrapper.metadata.ToString().c_str());
    return wrapper;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::GetCommandByImageId(const std::string &imageId,
    MediaLibraryCommand &cmd)
{
    size_t slashIndex = imageId.rfind("/");
    string where = "";
    vector<string> whereArgs;
    if (slashIndex != string::npos) {
        string fileId = MediaFileUtils::GetIdFromUri(imageId);
        where = PhotoColumn::MEDIA_ID + " = ? ";
        whereArgs = { fileId };
    }
    cmd.GetAbsRdbPredicates()->SetWhereClause(where);
    cmd.GetAbsRdbPredicates()->SetWhereArgs(whereArgs);
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::UpdateHighQualityPictureInfo(const int32_t &fileId,
    uint32_t cloudImageEnhanceFlag, int32_t modifyType, uint32_t captureEnhancementFlag)
{
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "UpdateHighQualityPictureInfo enter, fileId: %{public}d, "
        "cloudImageEnhanceFlag: %{public}u, modifyType: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__,
        fileId, cloudImageEnhanceFlag, modifyType);
    NativeRdb::ValuesBucket updateValues;
    // 2. 更新数据库 photoQuality 到高质量
    UpdatePhotoQuality(fileId, updateValues);
    // 3. update cloud enhancement avaiable
    if (cloudImageEnhanceFlag) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} UpdateHighQualityPictureInfo UpdateCEAvailable enter",
            MLOG_TAG, __FUNCTION__, __LINE__);
        UpdateCEAvailable(fileId, cloudImageEnhanceFlag, updateValues, modifyType);
    }
    if (captureEnhancementFlag) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} UpdateHighQualityPictureInfo UpdateMultiShotValues enter",
            MLOG_TAG, __FUNCTION__, __LINE__);
        UpdateMultiShotValues(fileId, captureEnhancementFlag, updateValues);
    }
    CHECK_AND_RETURN_LOG(!updateValues.IsEmpty(), "UpdateHighQualityPictureInfo failed, updateValues is null");
    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updateCmd.SetValueBucket(updateValues);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, fileId);
    int32_t updatePhotoResult = DatabaseAdapter::Update(updateCmd);
    CHECK_AND_RETURN_LOG(updatePhotoResult >= 0, "UpdateHighQualityPictureInfo fail, fileId: %{public}d", fileId);
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnDeliveryLowQualityImage(const std::string &imageId,
    std::shared_ptr<CameraStandard::PictureIntf> pictureIntf, const DpsMetadata& metadata)
{
    std::shared_ptr<Media::Picture> picture = GetPictureFromPictureIntf(pictureIntf);
    if (picture == nullptr || picture->GetMainPixel() == nullptr) {
        HILOG_COMM_ERROR("%{public}s:{%{public}s:%{public}d} MultistagesCapture picture is null",
            MLOG_TAG, __FUNCTION__, __LINE__);
        return;
    }
    MediaDpsMetadata mediaMetadata = ConvertDpsMetadata(metadata, false);

    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture uri: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str());
    MediaLibraryTracer tracer;
    tracer.Start("OnDeliveryLowQualityImage " + imageId);

    // 1.从缓存中获取对象
    int32_t fileId = MediaUriUtils::GetFileId(imageId);
    auto pipeline = MultistagesCameraCaptureManager::GetInstance().GetPipelineByFileIdWithExpected(
        fileId, CameraPipelineType::YUV);
    if (pipeline == nullptr) {
        MEDIA_ERR_LOG("failed, fileId: %{public}d, imageId: %{public}s, expectedType: %{public}d.",
            fileId, imageId.c_str(), static_cast<int32_t>(CameraPipelineType::YUV));
        return;
    }

    // 2.存入缓存
    pipeline->OnDelivery(picture, mediaMetadata);
}

int32_t GetModifyType(std::shared_ptr<FileAsset> fileAsset)
{
    bool isEdited = fileAsset->GetPhotoEditTime() > 0;
    bool isTrashed = fileAsset->GetIsTrash() > 0;
    int32_t modifyType = isEdited ? static_cast<int32_t>(FirstStageModifyType::EDITED) :
        (isTrashed ? static_cast<int32_t>(FirstStageModifyType::TRASHED) :
            static_cast<int32_t>(FirstStageModifyType::NOT_MODIFIED));
    return modifyType;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::HandleOnProcessImageDone(
    const string &imageId, const uint8_t *addr, const long bytes, uint32_t cloudImageEnhanceFlag)
{
    CHECK_AND_RETURN_LOG((addr != nullptr) && (bytes != 0), "addr is nullptr or bytes(%{public}ld) is 0", bytes);
    CHECK_AND_RETURN_LOG(MultiStagesCaptureRequestTaskManager::IsPhotoInProcess(imageId),
        "this photo was delete or err photoId: %{public}s", imageId.c_str());
    MediaLibraryTracer tracer;
    tracer.Start("OnProcessImageDone with addr " + imageId);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "photoid: %{public}s, bytes: %{public}ld, cloudImageEnhanceFlag: %{public}u enter",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str(), bytes, cloudImageEnhanceFlag);
    const std::vector<std::string> columns = { MediaColumn::MEDIA_ID, MediaColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_TYPE, MediaColumn::MEDIA_NAME, MediaColumn::MEDIA_MIME_TYPE,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::PHOTO_IS_TEMP, PhotoColumn::PHOTO_ID,
        PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::PHOTO_ORIENTATION, MediaColumn::MEDIA_DATE_TRASHED };
    tracer.Start("Query");
    auto fileAsset = MultiStagesCaptureDao().QueryDataByPhotoId(imageId, columns);
    tracer.Finish();
    if (fileAsset == nullptr) {
        HandleForNullData(imageId, nullptr);
        return;
    }
    int32_t modifyType = GetModifyType(fileAsset);
    bool isMovingPhoto = (fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    int32_t mediaType = isMovingPhoto ? static_cast<int32_t>(MultiStagesCaptureMediaType::MOVING_PHOTO_IMAGE) :
        static_cast<int32_t>(MultiStagesCaptureMediaType::IMAGE);
    int ret = MediaLibraryPhotoOperations::ProcessMultistagesPhoto(fileAsset, addr, bytes);
    if (ret != E_OK) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
            "Save high quality image failed. ret: %{public}d, errno: %{public}d",
            MLOG_TAG, __FUNCTION__, __LINE__, ret, errno);
        MultiStagesCaptureDfxResult::Report(imageId,
            static_cast<int32_t>(MultiStagesCaptureResultErrCode::SAVE_IMAGE_FAIL), mediaType);
    }
    UpdateHighQualityPictureInfo(fileAsset->GetId(), cloudImageEnhanceFlag, modifyType);
    MediaLibraryObjectUtils::ScanFileAsync(fileAsset->GetPath(), to_string(fileAsset->GetId()),
        MediaLibraryApi::API_10, isMovingPhoto, nullptr, HighQualityScanFileCallback::Create(fileAsset->GetId()));
    MultistagesCaptureNotify::NotifyOnProcess(fileAsset, MultistagesCaptureNotifyType::ON_PROCESS_IMAGE_DONE);
    NotifyIfTempFile(fileAsset);
    MultiStagesCaptureDfxTotalTime::GetInstance().Report(imageId, mediaType);
    MultiStagesCaptureDfxResult::Report(imageId,
        static_cast<int32_t>(MultiStagesCaptureResultErrCode::SUCCESS), mediaType);
    MultiStagesPhotoCaptureManager::GetInstance().RemoveImage(imageId, false);
    if (isMovingPhoto) {
        MultiStagesMovingPhotoCaptureManager::AddVideoFromMovingPhoto(fileAsset->GetId());
        MEDIA_INFO_LOG("AddVideoFromMovingPhoto finish");
    }
    CallProcessImageDone(true, imageId);
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnProcessImageDone(const string &imageId, const uint8_t *addr,
    const long bytes, uint32_t cloudImageEnhanceFlag)
{
    MediaLibraryTracer tracer;
    tracer.Start("OnProcessImageDone with image " + imageId);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture Image photoid: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str());

    // 参数转化
    OnProcessImageWrapper param = ConvertOnProcessParam(addr, bytes, cloudImageEnhanceFlag);

    switch (param.metadata.imageProcessType) {
        case ImageProcessType::DPS_STAGE_TWO: {
            OnProcessInternal(imageId, param, CameraPipelineType::IMAGE);
            MultiStagesPhotoCaptureManager::GetInstance().NotifyProcessImage(); // 无论执行结果, 都需要通知
            break;
        }
        default: {
            MEDIA_ERR_LOG("invalid process, %{public}d.", param.metadata.imageProcessType);
            break;
        }
    }
}

// LCOV_EXCL_START
OnProcessImageWrapper MultiStagesCaptureDeferredPhotoProcSessionCallback::ConvertOnProcessParam(
    const uint8_t *addr, const long bytes, uint32_t cloudImageEnhanceFlag)
{
    MediaLibraryTracer tracer;
    tracer.Start("ConvertOnProcessParam");
    if (addr == nullptr || bytes <= 0) {
        MEDIA_ERR_LOG("addr is nullptr or bytes is zero.");
    }

    // image
    ImageFileMapper fileMapper = {
        .addr = (void*)addr,
        .bytes = static_cast<int64_t>(bytes),
    };
    OnProcessParamForImage image;
    image.file = fileMapper;

    // metadata
    MediaDpsMetadata mediaMetadata;
    mediaMetadata.cloudImageEnhanceFlag = cloudImageEnhanceFlag;

    OnProcessImageWrapper wrapper;
    wrapper.image = image;
    wrapper.metadata = mediaMetadata;
    MEDIA_INFO_LOG("ConvertOnProcessParam success, metadata: %{public}s", wrapper.metadata.ToString().c_str());
    return wrapper;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnStateChanged(const DpsStatusCode state)
{
    MEDIA_DEBUG_LOG("OnStateChanged, status: %{public}d", state);
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    EnhancementManager::GetInstance().HandleStateChangedOperation(state == DpsStatusCode::SESSION_STATE_IDLE);
#endif
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::SetProcessImageDoneCallback(const ProcessDoneHandler &func)
{
    // 竞态场景: 初始化线程写 std::function (析构旧 functor/切换 manager 指针) 与 DpsSession
    // 回调线程读+调用并发时, 命中中间态或已析构的 functor 即 UAF, 必须持锁互斥。
    std::lock_guard<std::mutex> lock(callbackMutex_);
    processDoneCallback_ = func;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::CallProcessImageDone(bool success, const std::string &photoId)
{
    // 竞态场景: 锁内拷贝到局部副本, 锁外调用。避免持锁执行回调导致回调链重入
    // SetProcessImageDoneCallback/CallProcessImageDone 时自死锁。
    ProcessDoneHandler localCallback;
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        localCallback = processDoneCallback_;
    }
    if (localCallback != nullptr) {
        localCallback(success, photoId);
    }
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnDeliveryLowQualityLcd(const std::string &imageId,
    std::shared_ptr<CameraStandard::PictureIntf> picture)
{
    std::shared_ptr<Media::Picture> lcdPicture = GetPictureFromPictureIntf(picture);
    if (lcdPicture == nullptr || lcdPicture->GetMainPixel() == nullptr) {
        HILOG_COMM_ERROR("%{public}s:{%{public}s:%{public}d} MultistagesCapture picture is null",
            MLOG_TAG, __FUNCTION__, __LINE__);
        return;
    }

    MediaDpsMetadata mediaMetadata;

    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture uri: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str());
    MediaLibraryTracer tracer;
    tracer.Start("OnDeliveryLowQualityLCD " + imageId);

    // 1.从缓存中获取对象
    int32_t fileId = MediaUriUtils::GetFileId(imageId);
    auto pipeline = MultistagesCameraCaptureManager::GetInstance().GetPipelineByFileIdWithExpected(
        fileId, CameraPipelineType::NEW_IMAGE);
    if (pipeline == nullptr) {
        MEDIA_ERR_LOG("failed, fileId: %{public}d, imageId: %{public}s, expectedType: %{public}d.",
            fileId, imageId.c_str(), static_cast<int32_t>(CameraPipelineType::NEW_IMAGE));
        return;
    }

    // 2.存入缓存
    pipeline->OnDelivery(lcdPicture, mediaMetadata);
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnProcessImageDone(const std::string &imageId,
    const std::vector<CameraStandard::ImageFd> &imageFds, std::shared_ptr<CameraStandard::PictureIntf> lcdImage,
    const DpsMetadata& metadata)
{
    MediaLibraryTracer tracer;
    tracer.Start("OnProcessImageDone with newImage " + imageId);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture newImage photoid: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str());

    // 参数转化
    OnProcessImageWrapper param = ConvertOnProcessParam(imageFds, lcdImage, metadata);

    switch (param.metadata.imageProcessType) {
        case ImageProcessType::DPS_STAGE_TWO: {
            OnProcessInternal(imageId, param, CameraPipelineType::NEW_IMAGE);
            MultiStagesPhotoCaptureManager::GetInstance().NotifyProcessImage(); // 无论执行结果, 都需要通知
            break;
        }
        case ImageProcessType::DPS_LOCAL_IMAGE_ENHANCEMENT: {
            OnProcessEnhancementInternal(imageId, param, CameraPipelineType::NEW_IMAGE);
            break;
        }
        default: {
            MEDIA_ERR_LOG("invalid process, %{public}d.", param.metadata.imageProcessType);
            break;
        }
    }
}

static bool convertImageFileMapper(const CameraStandard::ImageFd& imageFd,
    std::string& imageType, ImageFileMapper& imageFileMapper)
{
    CHECK_AND_RETURN_RET_LOG(imageFd.addr != nullptr && imageFd.bytes != 0, false, "bytes is zero.");
    imageFileMapper.addr = reinterpret_cast<void*>(imageFd.addr);
    imageFileMapper.bytes = imageFd.bytes;

    // 解析类型
    if (imageFd.imageType == ImageType::EFFECTIVE_IMAGE) {
        imageType = IMAGE_FILE_EDITED_TYPE;
    } else if (imageFd.imageType == ImageType::ORIGINAL_IMAGE) {
        imageType = IMAGE_FILE_SOURCE_TYPE;
    }
    MEDIA_INFO_LOG("convertImageFileMapper imageType: %{public}s, bytes: %{public}d.",
        imageType.c_str(), imageFd.bytes);
    return true;
}

OnProcessImageWrapper MultiStagesCaptureDeferredPhotoProcSessionCallback::ConvertOnProcessParam(
    const std::vector<CameraStandard::ImageFd>& imageFds, std::shared_ptr<CameraStandard::PictureIntf> lcdImage,
    const DpsMetadata& metadata)
{
    MediaLibraryTracer tracer;
    tracer.Start("ConvertOnProcessParam");

    OnProcessParamForNewImage newImage;
    // 获取fd
    for (const auto& imageFd : imageFds) {
        std::string imageType;
        ImageFileMapper imageFileMapper;
        if (!convertImageFileMapper(imageFd, imageType, imageFileMapper)) {
            MEDIA_ERR_LOG("failed to get imageFileMapper.");
        }
        newImage.files.insert(std::make_pair(imageType, imageFileMapper));
    }
    // lcd 的yuv对象
    std::shared_ptr<Media::Picture> lcdPicture = GetPictureFromPictureIntf(lcdImage);
    newImage.lcdImage = std::move(lcdPicture);

    OnProcessImageWrapper wrapper;
    wrapper.newImage = newImage;
    wrapper.metadata = ConvertDpsMetadata(metadata, true);
    MEDIA_INFO_LOG("ConvertOnProcessParam success, newImage: %{public}s, metadata: %{public}s",
        wrapper.newImage.ToString().c_str(), wrapper.metadata.ToString().c_str());
    return wrapper;
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnProcessEnhancementInternal(const std::string &imageId,
    const OnProcessImageWrapper &param, CameraPipelineType type)
{
    MEDIA_INFO_LOG("OnProcessEnhancementInternal photoid: %{public}s", imageId.c_str());

    // 1.执行
    auto pipeline = LocalEnhancementManager::GetInstance().GetLocalEnhancementPipelineWithExpected(
        imageId, type);
    if (pipeline == nullptr) {
        MEDIA_ERR_LOG("failed, photoId: %{public}s.", imageId.c_str());
        return;
    }
    int32_t ret = pipeline->OnProcessImageEnhancementDone(param);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("failed execute pipeline->OnProcessImageDone.");
        return;
    }

    // 2.清理pipeline
    size_t count = LocalEnhancementManager::GetInstance().DeleteLocalEnhancementPipeline(imageId);
    MEDIA_INFO_LOG("success photoid: %{public}s, count: %{public}zu", imageId.c_str(), count);
}

void MultiStagesCaptureDeferredPhotoProcSessionCallback::OnImageEnhancementProcessingProgress(
    const std::string &imageId, float progress)
{
    MEDIA_INFO_LOG("OnImageEnhancementProcessingProgress begin, imageId: %{public}s, progress: %{public}f.",
        imageId.c_str(), progress);

    CameraPipelineType type = CameraPipelineType::UNDEFINED;
    auto pipeline = LocalEnhancementManager::GetInstance().GetLocalEnhancementPipeline(imageId, type);
    if (pipeline == nullptr) {
        MEDIA_ERR_LOG("Pipeline not found for imageId: %{public}s", imageId.c_str());
        return;
    }

    int32_t fileId = pipeline->GetAssetInfo().GetFileId();
    int32_t progressValue = static_cast<int32_t>(progress);
    LocalEnhancementManager::GetInstance().SetEnhancementProgress(fileId, progressValue);
}
// LCOV_EXCL_STOP
} // namespace Media
} // namespace OHOS