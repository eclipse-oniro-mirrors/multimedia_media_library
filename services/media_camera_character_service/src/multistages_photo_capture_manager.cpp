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

#define MLOG_TAG "MultiStagesPhotoCaptureManager"

#include "multistages_capture_manager.h"

#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
#include "cloud_enhancement_dfx_get_count.h"
#endif
#include "database_adapter.h"
#include "image_packer.h"
#include "exif_utils.h"
#include "local_enhancement_manager.h"
#include "medialibrary_asset_operations.h"
#include "medialibrary_bundle_manager.h"
#include "medialibrary_command.h"
#include "medialibrary_data_manager_utils.h"
#include "medialibrary_errno.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_type_const.h"
#include "medialibrary_tracer.h"
#include "media_file_uri.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#include "media_log.h"
#include "media_string_utils.h"
#include "medialibrary_formmap_operations.h"
#include "picture_manager_thread.h"
#include "multistages_camera_capture_manager.h"
#include "multistages_capture_dao.h"
#include "multistages_capture_dfx_first_visit.h"
#include "multistages_capture_dfx_request_policy.h"
#include "multistages_capture_dfx_total_time.h"
#include "multistages_capture_dfx_trigger_ratio.h"
#include "multistages_capture_request_task_manager.h"
#include "request_policy.h"
#include "result_set_utils.h"
#include "userfile_manager_types.h"
#include "userfilemgr_uri.h"
#include "medialibrary_transcode_data_aging_operation.h"
#include "media_edit_utils.h"

using namespace std;
#ifdef ABILITY_CAMERA_SUPPORT
using namespace OHOS::CameraStandard;
#endif
// LCOV_EXCL_START
namespace OHOS {
namespace Media {
const int32_t SAVE_PICTURE_TIMEOUT_SEC = 20;
constexpr int32_t HIGH_PIXEL_SIDE = 12 * 1024;
MultiStagesPhotoCaptureManager::MultiStagesPhotoCaptureManager()
{
    deferredProcSession_ = make_shared<DeferredPhotoProcessingAdapter>();
}

MultiStagesPhotoCaptureManager::~MultiStagesPhotoCaptureManager() {}

MultiStagesPhotoCaptureManager& MultiStagesPhotoCaptureManager::GetInstance()
{
    static MultiStagesPhotoCaptureManager instance;
    return instance;
}

bool MultiStagesPhotoCaptureManager::Init()
{
    SyncWithDeferredProcSessionInternal();
    return true;
}

void MultiStagesPhotoCaptureManager::CancelRequestAndRemoveImage(const vector<string> &columns)
{
    CHECK_AND_RETURN_LOG(columns.size() >= 1, "invalid param");
    int32_t fileId = 0;
    CHECK_AND_RETURN_LOG(MediaStringUtils::ConvertToInt(columns[0], fileId), "file id is invalid");
    string photoId = MultiStagesCaptureRequestTaskManager::GetProcessingPhotoId(fileId);
    MEDIA_INFO_LOG("fileId: %{public}d, photoId: %{public}s", fileId, photoId.c_str());
    CancelProcessRequest(photoId);
    RemoveImage(photoId, false);
}

shared_ptr<OHOS::NativeRdb::ResultSet> MultiStagesPhotoCaptureManager::HandleMultiStagesOperation(
    MediaLibraryCommand &cmd, const vector<string> &columns)
{
    switch (cmd.GetOprnType()) {
        case OperationType::PROCESS_IMAGE: {
            CHECK_AND_RETURN_RET_LOG(columns.size() >= 2, nullptr, "columns size is invalid"); // 2: id and mode
            string fileIdStr = columns[0]; // 0 indicates file id
            string deliveryModeStr = columns[1]; // 1 indicates delivery mode
            CHECK_AND_RETURN_RET_LOG(MediaLibraryDataManagerUtils::IsNumber(fileIdStr), nullptr, "file id is invalid");
            CHECK_AND_RETURN_RET_LOG(MediaLibraryDataManagerUtils::IsNumber(deliveryModeStr),
                nullptr, "delivery mode is invalid");
            int fileId = 0;
            int deliveryMode = 0;
            CHECK_AND_RETURN_RET_LOG(MediaStringUtils::ConvertToInt(fileIdStr, fileId), nullptr, "file id is invalid");
            CHECK_AND_RETURN_RET_LOG(MediaStringUtils::ConvertToInt(deliveryModeStr, deliveryMode),
                nullptr, "delivery mode is invalid");
            ProcessImage(fileId, deliveryMode);
            MultiStagesCaptureDfxTriggerRatio::GetInstance().SetTrigger(MultiStagesCaptureTriggerType::THIRD_PART);
            break;
        }
        case OperationType::ADD_IMAGE: {
            AddImage(cmd);
            break;
        }
        case OperationType::SET_LOCATION: {
            UpdateLocation(cmd.GetValueBucket(), false);
            break;
        }
        case OperationType::CANCEL_PROCESS_IMAGE: {
            CHECK_AND_RETURN_RET_LOG(columns.size() >= 1, nullptr, "columns size is invalid");
            string photoId = columns[0]; // 0 indicates photo id
            MEDIA_INFO_LOG("cancel request photoId: %{public}s", photoId.c_str());
            CancelProcessRequest(photoId);
            break;
        }
        case OperationType::REMOVE_MSC_TASK: {
            CancelRequestAndRemoveImage(columns);
            break;
        }
        case OperationType::ADD_LOWQUALITY_IMAGE: {
            MEDIA_DEBUG_LOG("save low quality Image");
            SaveLowQualityImageInfo(cmd);
            break;
        }
        default:
            break;
    }
    return nullptr;
}

void MultiStagesPhotoCaptureManager::SaveLowQualityImageInfo(MediaLibraryCommand &cmd)
{
    auto values = cmd.GetValueBucket();
    string photoId = "";
    ValueObject valueObject;
    if (values.GetObject(PhotoColumn::PHOTO_ID, valueObject)) {
        valueObject.GetString(photoId);
    }
    int32_t deferredProcType = -1;
    if (values.GetObject(PhotoColumn::PHOTO_DEFERRED_PROC_TYPE, valueObject)) {
        valueObject.GetInt(deferredProcType);
    }
    int32_t fileId = 0;
    if (values.GetObject(MediaColumn::MEDIA_ID, valueObject)) {
        valueObject.GetInt(fileId);
    }
}

// 低质量入缓存
void MultiStagesPhotoCaptureManager::DealLowQualityPicture(const std::string &imageId,
    int32_t fileId, std::shared_ptr<Media::Picture> picture, bool isEdited)
{
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    CHECK_AND_RETURN_LOG(pictureManagerThread != nullptr, "pictureManagerThread not init yet");
    CHECK_AND_RETURN_LOG(!pictureManagerThread->IsExsitPictureByImageId(imageId),
        "current photo already in the cache");

    // 将低质量图存入缓存
    time_t currentTime;
    if ((currentTime = time(NULL)) == -1) {
        MEDIA_ERR_LOG("Get time is error");
        currentTime = time(NULL);
    }
    time_t expireTime = currentTime + SAVE_PICTURE_TIMEOUT_SEC;
    std::string imageIdInPair = imageId;
    auto pixelMap = picture->GetMainPixel();
    CHECK_AND_RETURN_LOG(pixelMap != nullptr, "pixelMap is nullptr");
    int32_t height = pixelMap->GetHeight();
    int32_t width = pixelMap->GetWidth();
    if (height >= HIGH_PIXEL_SIDE && width >= HIGH_PIXEL_SIDE) {
        pictureManagerThread->SetLast200mImageId(imageId);
    }
    sptr<PicturePair> picturePair = new PicturePair(std::move(picture), imageIdInPair, fileId,
        expireTime, true, false);
    // 存低质量裸picture
    pictureManagerThread->InsertPictureData(imageId, picturePair, LOW_QUALITY_PICTURE);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture photoid: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, imageId.c_str());
}

bool MultiStagesPhotoCaptureManager::IsHighQualityPhotoExist(const std::string &uri)
{
    string filePath = MediaFileUri::GetPathFromUri(uri, true);
    string filePathTemp = filePath + ".high";
    return MediaPureFileUtils::IsFileExists(filePathTemp) || MediaPureFileUtils::IsFileExists(filePath);
}

void MultiStagesPhotoCaptureManager::SaveLowQualityPicture(const std::string &imageId)
{
    MEDIA_INFO_LOG("photoid: %{public}s", imageId.c_str());
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    CHECK_AND_RETURN_LOG(pictureManagerThread != nullptr, "pictureManagerThread not init yet");
    pictureManagerThread->SaveLowQualityPicture(imageId);
}

// 高质量编辑图片存20S
void MultiStagesPhotoCaptureManager::DealHighQualityPicture(const std::string &imageId,
    int32_t fileId, std::shared_ptr<Media::Picture> picture, bool isEdited, bool isTakeEffect)
{
    MEDIA_INFO_LOG("photoid: %{public}s", imageId.c_str());
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    CHECK_AND_RETURN_LOG(pictureManagerThread != nullptr, "pictureManagerThread not init yet");
    // 将低质量图存入缓存
    time_t currentTime;
    if ((currentTime = time(NULL)) == -1) {
        MEDIA_ERR_LOG("Get time is error");
        currentTime = time(NULL);
    }
    time_t expireTime = currentTime + SAVE_PICTURE_TIMEOUT_SEC;
    std::string imageIdInPair = imageId;
    sptr<PicturePair> picturePair= new PicturePair(std::move(picture), imageIdInPair, fileId,
        expireTime, true, isEdited);
    picturePair->SetTakeEffect(isTakeEffect);
    pictureManagerThread->InsertPictureData(imageId, picturePair, HIGH_QUALITY_PICTURE);
}

int32_t MultiStagesPhotoCaptureManager::UpdateDbInfo(MediaLibraryCommand &cmd)
{
    MediaLibraryCommand cmdLocal (OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    auto values = cmd.GetValueBucket();
    ValueObject valueObject;
    int32_t photoQuality = static_cast<int32_t>(MultiStagesPhotoQuality::LOW);
    if (values.GetObject(PhotoColumn::PHOTO_QUALITY, valueObject)) {
        valueObject.GetInt(photoQuality);
    }
    if (photoQuality == static_cast<int32_t>(MultiStagesPhotoQuality::LOW)) {
        values.PutInt(CONST_MEDIA_DATA_DB_DIRTY, -1); // prevent uploading low-quality photo
    }
    cmdLocal.SetValueBucket(values);
    cmdLocal.GetAbsRdbPredicates()->SetWhereClause(cmd.GetAbsRdbPredicates()->GetWhereClause());
    cmdLocal.GetAbsRdbPredicates()->SetWhereArgs(cmd.GetAbsRdbPredicates()->GetWhereArgs());
    auto result = DatabaseAdapter::Update(cmdLocal);
    if (result != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("update failed");
    }
    return result;
}

static std::string QueryPathByFileId(const int32_t &fileId)
{
    MediaLibraryCommand queryCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY);
    std::string where = MediaColumn::MEDIA_ID + " = " + to_string(fileId);
    queryCmd.GetAbsRdbPredicates()->SetWhereClause(where);
    
    std::vector<std::string> columns { MediaColumn::MEDIA_FILE_PATH };
    auto resultSet = DatabaseAdapter::Query(queryCmd, columns);
    bool cond = (resultSet == nullptr || resultSet->GoToFirstRow() != 0);
    CHECK_AND_RETURN_RET_LOG(!cond, "", "result set is empty");

    std::string path = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
    return path;
}

static int32_t WriteGpsInfoAndUpdateDb(const std::string &path, const int32_t &fileId, const double longitude,
    const double latitude)
{
    MediaLibraryTracer tracer;
    tracer.Start("WriteGpsInfoAndUpdateDb, path");
    auto ret = ExifUtils::WriteGpsExifInfo(path, longitude, latitude);
    tracer.Finish();
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "write gps info fail");

    std::string originPath = MediaEditUtils::GetEditDataSourcePath(path);
    if (MediaPureFileUtils::IsFileExists(originPath)) {
        // write gps info if this photo was edited.
        tracer.Start("WriteGpsInfoAndUpdateDb, originPath");
        auto ret = ExifUtils::WriteGpsExifInfo(originPath, longitude, latitude);
        tracer.Finish();
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "write origin file gps info fail");
    }

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, fileId);

    ValuesBucket updateValues;
    updateValues.PutDouble(PhotoColumn::PHOTO_LATITUDE, latitude);
    updateValues.PutDouble(PhotoColumn::PHOTO_LONGITUDE, longitude);
    cmd.SetValueBucket(updateValues);

    auto result = DatabaseAdapter::Update(cmd);
    CHECK_AND_RETURN_RET_LOG(result == NativeRdb::E_OK, E_ERR, "update fail fileId: %{public}d", fileId);
    TransCodeExifInfo transCodeExifInfo;
    transCodeExifInfo.latitude = latitude;
    transCodeExifInfo.longitude = longitude;
    MediaLibraryTranscodeDataAgingOperation::ModifyTransCodeFileExif(ExifType::EXIF_GPS,
        path, transCodeExifInfo, __func__);
    return E_OK;
}

void MultiStagesPhotoCaptureManager::UpdateLocation(const NativeRdb::ValuesBucket &values, bool isWriteGpsAdvanced,
    const std::string &path, const int32_t &id)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateLocation");
    MEDIA_INFO_LOG("UpdateLocation begin, isWriteGpsAdvanced: %{public}d, path: %{public}s, fileId: %{public}d",
        isWriteGpsAdvanced, MediaPathUtils::DesensitizePath(path).c_str(), id);
    ValueObject valueObject;
    double longitude = 0;
    if (values.GetObject(PhotoColumn::PHOTO_LONGITUDE, valueObject)) {
        valueObject.GetDouble(longitude);
    }
    double latitude = 0;
    if (values.GetObject(PhotoColumn::PHOTO_LATITUDE, valueObject)) {
        valueObject.GetDouble(latitude);
    }

    std::string filePath;
    int32_t fileId = 0;
    if (isWriteGpsAdvanced) {
        filePath = path;
        fileId = id;
    } else {
        if (values.GetObject(MediaColumn::MEDIA_ID, valueObject)) {
            valueObject.GetInt(fileId);
        }
        filePath = QueryPathByFileId(fileId);
    }
    CHECK_AND_RETURN_LOG((!filePath.empty() && fileId > 0), "UpdateLocation invalid value!");
    WriteGpsInfoAndUpdateDb(filePath, fileId, longitude, latitude);
    MEDIA_INFO_LOG("UpdateLocation success");
}

void MultiStagesPhotoCaptureManager::AddImageInternal(int32_t fileId, const string &photoId, int32_t deferredProcType,
    bool discardable, const std::string &packageName)
{
    MEDIA_INFO_LOG("AddImageInternal, file_id: %{public}d, photoId: %{public}s, deferredProcType: %{public}d, "
        "discardable: %{public}d, packageName: %{public}s",
        fileId, photoId.c_str(), deferredProcType, discardable, packageName.c_str());
    MultiStagesCaptureRequestTaskManager::AddPhotoInProgress(fileId, photoId, discardable);

    CameraPipelineType type = CameraPipelineType::UNDEFINED;
    auto pipeline = MultistagesCameraCaptureManager::GetInstance().GetPipelineByFileId(fileId, type);
    int32_t compressionQuality = -1;
    if (pipeline != nullptr) {
        pipeline->SetActiveType(CameraInfoActiveType::SecondStage);
        compressionQuality = pipeline->GetCompressionQuality();
        MEDIA_INFO_LOG("compressionQuality: %{public}d", compressionQuality);
    }

#ifdef ABILITY_CAMERA_SUPPORT
    DpsMetadata metadata;
    metadata.Set(CameraStandard::DEFERRED_PROCESSING_TYPE_KEY, deferredProcType);
    metadata.Set(CameraStandard::DPS_PHOTO_COMPRESSION_QUALITY_KEY, compressionQuality);
    metadata.Set(CameraStandard::DEFERRED_IMAGE_PROCESS_TYPE_KEY, ImageProcessType::DPS_STAGE_TWO);
    deferredProcSession_->AddImage(photoId, metadata, discardable, packageName);
#endif
}

void MultiStagesPhotoCaptureManager::AddImage(int32_t fileId, const string &photoId, int32_t deferredProcType,
    const std::string &packageName)
{
    if (photoId.empty()) {
        MEDIA_ERR_LOG("photo is empty");
        return;
    }

    // called when camera low quality photo saved, isTrashed must be false.
    AddImageInternal(fileId, photoId, deferredProcType, false, packageName);
}

void MultiStagesPhotoCaptureManager::AddImage(AddImageDto &dto)
{
    MEDIA_INFO_LOG("Calling AddImage");
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    if (pictureManagerThread == nullptr) {
        return;
    }
    if (dto.photoQuality == static_cast<int32_t>(MultiStagesPhotoQuality::FULL)) {
        UpdatePictureQualityByFileId(dto.fileId);
        return;
    }
    AddImage(dto.fileId, dto.photoId, dto.deferredProcType, dto.packageName);
    MultiStagesCaptureDfxTotalTime::GetInstance().AddStartTime(dto.photoId);
    MultiStagesCaptureDfxTriggerRatio::GetInstance().SetTrigger(MultiStagesCaptureTriggerType::AUTO);
}

void MultiStagesPhotoCaptureManager::AddImage(MediaLibraryCommand &cmd)
{
    MEDIA_DEBUG_LOG("calling addImage");
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    if (pictureManagerThread == nullptr) {
        return;
    }
    auto values = cmd.GetValueBucket();
    ValueObject valueObject;
    int32_t photoQuality = static_cast<int32_t>(MultiStagesPhotoQuality::LOW);
    if (values.GetObject(PhotoColumn::PHOTO_QUALITY, valueObject)) {
        valueObject.GetInt(photoQuality);
    }

    string photoId = "";
    if (values.GetObject(PhotoColumn::PHOTO_ID, valueObject)) {
        valueObject.GetString(photoId);
    }
    if (photoQuality == static_cast<int32_t>(MultiStagesPhotoQuality::FULL)) {
        pictureManagerThread->SavePictureWithImageId(photoId);
        UpdatePictureQuality(photoId);
        return;
    }
    int32_t deferredProcType = -1;
    if (values.GetObject(PhotoColumn::PHOTO_DEFERRED_PROC_TYPE, valueObject)) {
        valueObject.GetInt(deferredProcType);
    }
    int32_t fileId = 0;
    if (values.GetObject(MediaColumn::MEDIA_ID, valueObject)) {
        valueObject.GetInt(fileId);
    }

    AddImage(fileId, photoId, deferredProcType);
    MultiStagesCaptureDfxTotalTime::GetInstance().AddStartTime(photoId);
    MultiStagesCaptureDfxTriggerRatio::GetInstance().SetTrigger(MultiStagesCaptureTriggerType::AUTO);
    if (CONST_OPRN_ADD_LOWQUALITY_IMAGE == cmd.GetQuerySetParam("save_picture")) {
        MEDIA_DEBUG_LOG("save last low quality Image");
        SaveLowQualityImageInfo(cmd);
    }
}

int32_t MultiStagesPhotoCaptureManager::UpdatePictureQuality(const std::string &photoId)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdatePictureQuality " + photoId);
    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    NativeRdb::ValuesBucket updateValues;
    updateValues.PutInt(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
    updateCmd.SetValueBucket(updateValues);
    updateCmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::PHOTO_ID, photoId);
    int32_t updatePhotoQualityResult = DatabaseAdapter::Update(updateCmd);
 
    updateCmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::PHOTO_IS_TEMP, false);
    updateCmd.GetAbsRdbPredicates()->NotEqualTo(PhotoColumn::PHOTO_SUBTYPE,
        to_string(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)));
    NativeRdb::ValuesBucket updateValuesDirty;
    updateValuesDirty.PutInt(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
    updateCmd.SetValueBucket(updateValuesDirty);
    auto isDirtyResult = DatabaseAdapter::Update(updateCmd);
    CHECK_AND_PRINT_LOG(isDirtyResult >= 0, "update dirty flag fail, photoId: %{public}s", photoId.c_str());
    return updatePhotoQualityResult;
}

int32_t MultiStagesPhotoCaptureManager::UpdatePictureQualityByFileId(int32_t fileId)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdatePictureQuality " + std::to_string(fileId));
    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    NativeRdb::ValuesBucket updateValues;
    updateValues.PutInt(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
    updateCmd.SetValueBucket(updateValues);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, fileId);
    int32_t updatePhotoQualityResult = DatabaseAdapter::Update(updateCmd);
 
    updateCmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::PHOTO_IS_TEMP, false);
    updateCmd.GetAbsRdbPredicates()->NotEqualTo(PhotoColumn::PHOTO_SUBTYPE,
        to_string(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)));
    NativeRdb::ValuesBucket updateValuesDirty;
    updateValuesDirty.PutInt(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
    updateCmd.SetValueBucket(updateValuesDirty);
    auto isDirtyResult = DatabaseAdapter::Update(updateCmd);
    CHECK_AND_PRINT_LOG(isDirtyResult >= 0, "update dirty flag fail, photoId: %{public}d", fileId);
    return updatePhotoQualityResult;
}

void MultiStagesPhotoCaptureManager::RecoverOnProcessTask(const std::shared_ptr<FileAsset> &fileAsset)
{
    // 恢复二阶段任务
    MultistagesCameraCaptureManager::GetInstance().RecoverForSessionSync(*fileAsset, true);

    int32_t fileId = fileAsset->GetId();
    std::string photoId = fileAsset->GetPhotoId();
    bool isTrashed = (fileAsset->GetIsTrash()) > 0;
    std::string packageName = fileAsset->GetOwnerPackage();
    int32_t deferredProcType = fileAsset->GetDeferredProcType();
    AddImageInternal(fileId, photoId, deferredProcType, isTrashed, packageName);
}

void MultiStagesPhotoCaptureManager::RecoverOnProcessEnhancemnetTask(const std::shared_ptr<FileAsset> &fileAsset)
{
    int32_t fileId = fileAsset->GetId();
    std::string photoId = fileAsset->GetPhotoId();
    int32_t localEnhancementAbility = fileAsset->GetLocalEnhancementAbility();
    int32_t localEnhancementStatus = fileAsset->GetLocalEnhancementStatus();
    if (localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::SUCCESS) ||
        localEnhancementAbility == static_cast<int32_t>(LocalEnhancementAbilityType::NOT_SUPPORT)) {
        MEDIA_INFO_LOG("no need localEnhancement, file_id: %{public}d, photoId: %{public}s.", fileId, photoId.c_str());
        return;
    }

    CameraAssetInfo assetInfo(*fileAsset);
    LocalEnhancementManager::GetInstance().InsertLocalEnhancementData(CameraPipelineType::NEW_IMAGE, assetInfo);

    if (localEnhancementAbility == static_cast<int32_t>(LocalEnhancementAbilityType::SUPPORT_MANUAL_AUTO) &&
        localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::IDEL)) {
        AddImageEnhancement(assetInfo);
        MultiStagesCaptureDao::UpdateLocalEnhancementInfo(fileId,
            static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_AUTO), false, false);
    }

    if (localEnhancementAbility == static_cast<int32_t>(LocalEnhancementAbilityType::SUPPORT_MANUAL_AUTO) &&
        localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_AUTO)) {
        AddImageEnhancement(assetInfo);
    }

    if (localEnhancementAbility == static_cast<int32_t>(LocalEnhancementAbilityType::SUPPORT_MANUAL_AUTO) &&
        localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_MANUAL)) {
        AddImageEnhancement(assetInfo);
        ProcessImageEnhancement(fileId);
    }

    if (localEnhancementAbility == static_cast<int32_t>(LocalEnhancementAbilityType::SUPPORT_MANUAL) &&
        localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_MANUAL)) {
        ProcessImageEnhancement(fileId);
    }
}

void MultiStagesPhotoCaptureManager::SyncWithDeferredProcSessionInternal()
{
    MEDIA_INFO_LOG("enter");
    // 进程重启场景，媒体库需要和延时子服务同步
    auto fileAssets = MultiStagesCaptureDao::QueryForSessionSyncImage();
    CHECK_AND_RETURN_LOG(!fileAssets.empty(), "fileAssets is empty");

    MediaLibraryTracer tracer;
    tracer.Start("MultiStagesPhotoCaptureManager::SyncWithDeferredProcSession");

    deferredProcSession_->BeginSynchronize();
    for (auto fileAsset : fileAssets) {
        if (fileAsset == nullptr) {
            continue;
        }

        if (fileAsset->GetLocalEnhancementAbility() == static_cast<int32_t>(LocalEnhancementAbilityType::NOT_SUPPORT)) {
            RecoverOnProcessTask(fileAsset);
        } else {
            RecoverOnProcessEnhancemnetTask(fileAsset);
        }
    }
    deferredProcSession_->EndSynchronize();
    MEDIA_INFO_LOG("exit");
}

static void SyncWithDeferredPhotoProcSessionAsync(AsyncTaskData *data)
{
    MultiStagesPhotoCaptureManager::GetInstance().SyncWithDeferredProcSessionInternal();
}

void MultiStagesPhotoCaptureManager::SyncWithDeferredProcSession()
{
    shared_ptr<MediaLibraryAsyncWorker> asyncWorker = MediaLibraryAsyncWorker::GetInstance();
    CHECK_AND_RETURN_LOG(asyncWorker != nullptr, "can not get async worker");
    shared_ptr<MediaLibraryAsyncTask> asyncTask =
        make_shared<MediaLibraryAsyncTask>(SyncWithDeferredPhotoProcSessionAsync, nullptr);
    CHECK_AND_RETURN_LOG(asyncTask != nullptr, "SyncWithDeferredProcSession create task fail");
    MEDIA_INFO_LOG("SyncWithDeferredProcSession add task success");
    asyncWorker->AddTask(asyncTask, false);
}

#ifdef ABILITY_CAMERA_SUPPORT
void MultiStagesPhotoCaptureManager::SetProcessImageDoneCallback(const ProcessDoneHandler &func)
{
    if (deferredProcSession_ != nullptr) {
        deferredProcSession_->SetProcessImageDoneCallback(func);
    }
}
#endif

bool MultiStagesPhotoCaptureManager::CancelProcessRequest(const string &photoId)
{
    CHECK_AND_RETURN_RET_LOG(MultiStagesCaptureRequestTaskManager::IsPhotoInProcess(photoId), false,
        "photoId is empty or not in process");
    std::string callerBundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    int32_t currentRequestCount = MultiStagesCaptureRequestTaskManager::UpdatePhotoInProcessRequestCount(
        photoId, RequestType::CANCEL_REQUEST, callerBundleName);
    if (currentRequestCount > 0) {
        MEDIA_WARN_LOG("not cancel request because request count(%{public}d) greater than 0", currentRequestCount);
        return false;
    }
    auto isCancelSucc = deferredProcSession_->CancelProcessImage(photoId);
    LocalEnhancementManager::GetInstance().RemoveEnhancementProgress(photoId);
    MEDIA_INFO_LOG("cancel request isCancelSucc: %{public}d", isCancelSucc);
    return true;
}

void MultiStagesPhotoCaptureManager::RemoveImage(const string &photoId, bool isRestorable)
{
    if (!MultiStagesCaptureRequestTaskManager::IsPhotoInProcess(photoId)) {
        // In order to ensure image can be completely deleted, do not return here, only record the log.
        MEDIA_ERR_LOG("photoId is empty or not in process ");
    }

    MultiStagesCaptureRequestTaskManager::RemovePhotoInProgress(photoId, isRestorable);
#ifdef ABILITY_CAMERA_SUPPORT
    DpsMetadata metadata;
    metadata.Set(CameraStandard::DEFERRED_IMAGE_PROCESS_TYPE_KEY, ImageProcessType::DPS_STAGE_TWO);
    deferredProcSession_->RemoveImage(photoId, metadata, isRestorable);
#endif
}

void MultiStagesPhotoCaptureManager::RestoreImage(const string &photoId)
{
    CHECK_AND_PRINT_LOG(!photoId.empty(), "photoId is empty");
    MultiStagesCaptureRequestTaskManager::UpdatePhotoInProgress(photoId);
    deferredProcSession_->RestoreImage(photoId);
}

void MultiStagesPhotoCaptureManager::ProcessImage(int fileId, int deliveryMode)
{
    string photoId = MultiStagesCaptureRequestTaskManager::GetProcessingPhotoId(fileId) ;
    CHECK_AND_RETURN_LOG(photoId.size() != 0, "processimage image id is invalid, fileId:"
        " %{public}d", fileId);

    string callerBundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    MultiStagesCaptureDfxTriggerRatio::GetInstance().SetTrigger(MultiStagesCaptureTriggerType::THIRD_PART);
    MultiStagesCaptureDfxFirstVisit::GetInstance().Report(photoId, fileId);
    int32_t currentRequestCount = MultiStagesCaptureRequestTaskManager::UpdatePhotoInProcessRequestCount(
        photoId, RequestType::REQUEST, callerBundleName);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "processimage, pkg name: %{public}s, photoid %{public}s, mode: %{public}d, count: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__,
        callerBundleName.c_str(), photoId.c_str(), deliveryMode, currentRequestCount);
    if ((deliveryMode == static_cast<int32_t>(RequestPolicy::HIGH_QUALITY_MODE) ||
        deliveryMode == static_cast<int32_t>(RequestPolicy::BALANCE_MODE)) &&
        currentRequestCount <= 1) {
#ifdef ABILITY_CAMERA_SUPPORT
    DpsMetadata metadata;
    metadata.Set(CameraStandard::DEFERRED_IMAGE_PROCESS_TYPE_KEY, ImageProcessType::DPS_STAGE_TWO);
    deferredProcSession_->ProcessImage(callerBundleName, photoId, metadata);
#endif
    }
}

bool MultiStagesPhotoCaptureManager::IsPhotoDeleted(const std::string &photoId)
{
    if (!MultiStagesCaptureRequestTaskManager::IsPhotoInProcess(photoId)) {
        return false;
    }

    return true;
}

void MultiStagesPhotoCaptureManager::NotifyProcessImage()
{
    MEDIA_INFO_LOG("NotifyProcessImage enter.");
    CHECK_AND_RETURN_LOG(deferredProcSession_ != nullptr, "deferredProcSession is nullptr.");
    deferredProcSession_->NotifyProcessImage();
}

void MultiStagesPhotoCaptureManager::AddImageEnhancement(const CameraAssetInfo &assetInfo)
{
#ifdef ABILITY_CAMERA_SUPPORT
    DpsMetadata metadata;
    metadata.Set(CameraStandard::DEFERRED_IMAGE_PROCESS_TYPE_KEY, ImageProcessType::DPS_LOCAL_IMAGE_ENHANCEMENT);
    deferredProcSession_->AddImage(assetInfo.GetPhotoId(), metadata, false, assetInfo.GetBundleName());
#endif

#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    CloudEnhancementGetCount::GetInstance().AddStartTime(assetInfo.GetPhotoId());
#endif
    MEDIA_INFO_LOG("AddImageEnhancement, photoId: %{public}s", assetInfo.GetPhotoId().c_str());
}

void MultiStagesPhotoCaptureManager::RemoveImageEnhancement(const std::string &photoId, bool isRestorable)
{
    MEDIA_INFO_LOG("RemoveImageEnhancement, photoId: %{public}s, isRestorable: %{public}d",
        photoId.c_str(), isRestorable);
    if (!LocalEnhancementManager::GetInstance().IsPhotoInProcessEnhancementByPhotoId(photoId)) {
        MEDIA_ERR_LOG("photoId is empty or not in local enhancement.");
        return;
    }
#ifdef ABILITY_CAMERA_SUPPORT
    DpsMetadata metadata;
    metadata.Set(CameraStandard::DEFERRED_IMAGE_PROCESS_TYPE_KEY, ImageProcessType::DPS_LOCAL_IMAGE_ENHANCEMENT);
    deferredProcSession_->RemoveImage(photoId, metadata, isRestorable);
#endif
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    CloudEnhancementGetCount::GetInstance().RemoveStartTime(photoId);
#endif
}

void MultiStagesPhotoCaptureManager::RestoreImageEnhancement(const std::string &photoId)
{
    MEDIA_INFO_LOG("RestoreImageEnhancement, photoId: %{public}s", photoId.c_str());
    deferredProcSession_->RestoreImage(photoId);
}

void MultiStagesPhotoCaptureManager::ProcessImageEnhancement(int32_t fileId)
{
    auto pipeline = LocalEnhancementManager::GetInstance().GetLocalEnhancementPipeline(fileId);
    CHECK_AND_RETURN_LOG(pipeline != nullptr, "image is not in Enhancement process, fileId: %{public}d", fileId);
    pipeline->SetLocalEnhancementType(LocalEnhancementType::MANUAL);

    CameraAssetInfo assetInfo = pipeline->GetAssetInfo();
    string callerBundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();

#ifdef ABILITY_CAMERA_SUPPORT
    DpsMetadata metadata;
    metadata.Set(CameraStandard::DEFERRED_IMAGE_PROCESS_TYPE_KEY, ImageProcessType::DPS_LOCAL_IMAGE_ENHANCEMENT);
    deferredProcSession_->ProcessImage(callerBundleName, assetInfo.GetPhotoId(), metadata);
#endif

#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    CloudEnhancementGetCount::GetInstance().AddStartTime(assetInfo.GetPhotoId());
#endif
    MEDIA_INFO_LOG("ProcessImageEnhancement, photoId: %{public}s", assetInfo.GetPhotoId().c_str());
}

bool MultiStagesPhotoCaptureManager::CancelProcessImageEnhancement(const std::string &photoId)
{
    CHECK_AND_RETURN_RET_LOG(
        LocalEnhancementManager::GetInstance().IsPhotoInProcessEnhancementByPhotoId(photoId), false,
        "photoId is not in process, photoId: %{public}s.", photoId.c_str());

    auto isCancelSucc = deferredProcSession_->CancelProcessImage(photoId);
    MEDIA_INFO_LOG("CancelProcessImageEnhancement isCancelSucc: %{public}d", isCancelSucc);
    return true;
}
} // namespace Media
} // namespace OHOS
// LCOV_EXCL_STOP