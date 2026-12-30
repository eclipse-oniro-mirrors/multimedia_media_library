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

#define MLOG_TAG "MultiStagesVideoCaptureManager"

#include "multistages_video_capture_manager.h"

#include <fcntl.h>
#include <string>

#include "preferences.h"
#include "preferences_helper.h"

#include "asset_accurate_refresh.h"
#include "database_adapter.h"
#include "dfx_utils.h"
#include "dfx_manager.h"
#include "directory_ex.h"
#include "userfilemgr_uri.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_path_utils.h"
#include "media_uid_utils.h"
#include "media_pure_file_utils.h"
#include "medialibrary_async_worker.h"
#include "medialibrary_command.h"
#include "medialibrary_errno.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_tracer.h"
#include "medialibrary_type_const.h"
#include "moving_photo_file_utils.h"
#include "multistages_capture_dfx_total_time.h"
#include "multistages_capture_request_task_manager.h"
#include "medialibrary_bundle_manager.h"
#include "refresh_business_name.h"
#include "result_set_utils.h"
#include "request_policy.h"
#include "medialibrary_asset_operations.h"
#include "multistages_capture_dfx_capture_times.h"
#include "scan_config_builder.h"

using namespace std;
#ifdef ABILITY_CAMERA_SUPPORT
using namespace OHOS::CameraStandard;
#endif

using namespace OHOS::NativeRdb;
namespace OHOS {
namespace Media {
const int32_t MULTISTAGES_OPERATION_CMD_SIZE = 2;
std::map<std::string, VideoInfo> MultiStagesVideoCaptureManager::videoInfoMap_ = {};
const std::string SUPPORT_LUMINANCE_TRANSFER_XML = "/data/storage/el2/base/preferences/support_luminance_transfer.xml";
const std::string SUPPORT_LUMINANCE_TRANSFER_KEY = PhotoColumn::SUPPORT_LUMINANCE_TRANSFER;
constexpr int32_t LUMINANCE_TRANSFER_LOCKED = 1;

int32_t MultiStagesVideoCaptureManager::GetSupportLuminanceTransfer()
{
    return supportLuminanceTransfer_;
}

void MultiStagesVideoCaptureManager::SetSupportLuminanceTransfer(int32_t supportLuminanceTransfer)
{
    if (supportLuminanceTransfer_ == LUMINANCE_TRANSFER_LOCKED) {
        MEDIA_INFO_LOG("SupportLuminanceTransfer already locked at 1, ignore: %{public}d", supportLuminanceTransfer);
        return;
    }
    supportLuminanceTransfer_ = supportLuminanceTransfer;
    SaveSupportLuminanceTransferToXml(supportLuminanceTransfer);
}

void MultiStagesVideoCaptureManager::SaveSupportLuminanceTransferToXml(int32_t supportLuminanceTransfer)
{
    int32_t errCode = E_OK;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(SUPPORT_LUMINANCE_TRANSFER_XML, true), errCode);
    if (prefs == nullptr) {
        MEDIA_ERR_LOG("SaveSupportLuminanceTransferToXml get preferences failed, errCode: %{public}d", errCode);
        return;
    }
    prefs->PutInt(SUPPORT_LUMINANCE_TRANSFER_KEY, supportLuminanceTransfer);
    prefs->FlushSync();
    MEDIA_DEBUG_LOG("SaveSupportLuminanceTransferToXml supportLuminanceTransfer: %{public}d", supportLuminanceTransfer);
}

void MultiStagesVideoCaptureManager::LoadSupportLuminanceTransferFromXml()
{
    int32_t errCode = E_OK;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(SUPPORT_LUMINANCE_TRANSFER_XML, true), errCode);
    if (prefs == nullptr) {
        MEDIA_ERR_LOG("LoadSupportLuminanceTransferFromXml get preferences failed, errCode: %{public}d", errCode);
        return;
    }
    supportLuminanceTransfer_ = prefs->GetInt(SUPPORT_LUMINANCE_TRANSFER_KEY, 0);
    MEDIA_DEBUG_LOG("LoadSupportLuminanceTransferFromXml supportLuminanceTransfer: %{public}d",
        supportLuminanceTransfer_);
}

MultiStagesVideoCaptureManager::MultiStagesVideoCaptureManager()
{
    deferredProcSession_ = make_shared<DeferredVideoProcessingAdapter>();
}

MultiStagesVideoCaptureManager::~MultiStagesVideoCaptureManager() {}

MultiStagesVideoCaptureManager& MultiStagesVideoCaptureManager::GetInstance()
{
    static MultiStagesVideoCaptureManager instance;
    return instance;
}

void MultiStagesVideoCaptureManager::AddVideoInfo(const std::string &videoId, VideoInfo &videoInfo)
{
    std::lock_guard<std::mutex> lock(mutex_);
    MEDIA_INFO_LOG("Begin AddVideoInfo, videoId: %{public}s", videoId.c_str());
    videoInfoMap_[videoId] = videoInfo;
}

void MultiStagesVideoCaptureManager::RemoveVideoInfo(const std::string &videoId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    MEDIA_INFO_LOG("Begin RemoveVideoInfo, videoId: %{public}s", videoId.c_str());
    auto iter = videoInfoMap_.find(videoId);
    if (iter != videoInfoMap_.end()) {
        MEDIA_INFO_LOG("Remove videoInfo success");
        videoInfoMap_.erase(iter);
    }
}

void MultiStagesVideoCaptureManager::GetVideoInfo(const std::string &videoId, VideoInfo &videoInfo)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto iter = videoInfoMap_.find(videoId);
    if (iter != videoInfoMap_.end()) {
        videoInfo = iter->second;
    }
}

static std::string ConvertFileId2VideoId(const int32_t fileId)
{
    std::vector<std::string> fileAssetColumns = {PhotoColumn::MEDIA_ID, PhotoColumn::PHOTO_ID};
    shared_ptr<FileAsset> fileAsset = MediaLibraryAssetOperations::GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(fileId), OperationObject::FILESYSTEM_PHOTO, fileAssetColumns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, "", "fileAsset is null");
    return fileAsset->GetPhotoId();
}

shared_ptr<OHOS::NativeRdb::ResultSet> MultiStagesVideoCaptureManager::HandleMultiStagesOperation(
    MediaLibraryCommand &cmd, const std::vector<std::string> &columns)
{
    switch (cmd.GetOprnType()) {
        case OperationType::CANCEL_PROCESS_VIDEO: {
            CHECK_AND_RETURN_RET_LOG(columns.size() >= 1, nullptr, "columns is empty");
            int32_t fileId = ToInt32(columns[0]); // 0 indicates file id
            MEDIA_INFO_LOG("cancel request fileId: %{public}d", fileId);
            std::string videoId = ConvertFileId2VideoId(fileId);
            CHECK_AND_RETURN_RET_LOG(!videoId.empty(), nullptr, "video id is empty.");
            CancelProcessRequest(videoId);
            break;
        }
        default:
            break;
    }
    return nullptr;
}

void MultiStagesVideoCaptureManager::AddSingleVideo(const std::string &videoId,
    VideoInfo &videoInfo, bool isMovingPhoto)
{
    videoInfo.videoPath = isMovingPhoto ?
        MovingPhotoFileUtils::GetMovingPhotoVideoPath(videoInfo.filePath) : videoInfo.filePath;
    MEDIA_INFO_LOG("AddSingleVideo videoPath = %{private}s, supportLuminanceTransfer: %{public}d",
        videoInfo.videoPath.c_str(), supportLuminanceTransfer_);
    std::string physicalPathToFileDir = PHYSICAL_PATH_PREFIX + std::to_string(MediaUidUtils::GetUserIdByUid(getuid())) +
        PHYSICAL_PATH_SUFFIX;
    size_t indexPrefixEnd = videoInfo.videoPath.rfind('/');
    size_t indexSubfixStart = videoInfo.videoPath.rfind('.');
    CHECK_AND_RETURN_LOG(indexSubfixStart != std::string::npos && indexPrefixEnd != std::string::npos,
        "Failed to parse the path %{private}s", videoInfo.filePath.c_str());
    std::string fileNamePrefix = videoInfo.videoPath.substr(indexPrefixEnd, indexSubfixStart - indexPrefixEnd); // /Vid
    std::string fileNameSubfix = videoInfo.videoPath.substr(indexSubfixStart); // .mp4
    CHECK_AND_RETURN_LOG(videoInfo.videoPath.substr(0, ROOT_MEDIA_DIR.length()) == ROOT_MEDIA_DIR,
        "Invalid video path %{private}s does not begin with ROOT_MEDIA_DIR", videoInfo.videoPath.c_str());
    std::string srcPhysicalPath = physicalPathToFileDir + videoInfo.videoPath.substr(ROOT_MEDIA_DIR.length());
    std::string sharedTemp1PhysicalPath = physicalPathToFileDir + MEDIA_CAMERA_CACHE_TMP_DIR +
        fileNamePrefix + "_tmp1" + fileNameSubfix;
    std::string sharedTemp2PhysicalPath = physicalPathToFileDir + MEDIA_CAMERA_CACHE_TMP_DIR +
        fileNamePrefix + "_tmp2" + fileNameSubfix;
    std::string sharedTemp1CloudView = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES +
        fileNamePrefix + "_tmp1" + fileNameSubfix;
    std::string sharedTemp2CloudView = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES +
        fileNamePrefix + "_tmp2" + fileNameSubfix;
    MediaFileUtils::CreateFile(sharedTemp1CloudView);
    MediaFileUtils::CreateFile(sharedTemp2CloudView);
    std::string editDirOriginPath = physicalPathToFileDir + MEDIA_EDITDATA_DIR_REAL_PATH +
        videoInfo.filePath.substr(ROOT_MEDIA_DIR.length()) + "/source.mp4";
    std::vector<std::string> srcPath = {editDirOriginPath, srcPhysicalPath};
    if (isMovingPhoto) {
        CHECK_AND_RETURN_LOG(videoInfo.filePath.size() > ROOT_MEDIA_DIR.length() &&
            videoInfo.filePath.substr(0, ROOT_MEDIA_DIR.length()) == ROOT_MEDIA_DIR,
            "Invalid moving photo image path %{private}s does not begin with ROOT_MEDIA_DIR",
            videoInfo.filePath.c_str());
        std::string srcImagePhysicalPath = physicalPathToFileDir + videoInfo.filePath.substr(ROOT_MEDIA_DIR.length());
        std::string editDirOriginImagePath = physicalPathToFileDir + MEDIA_EDITDATA_DIR_REAL_PATH +
            videoInfo.filePath.substr(ROOT_MEDIA_DIR.length()) + "/source." +
            MediaPathUtils::GetExtension(videoInfo.filePath);
        std::vector<std::string> srcImagePaths = { editDirOriginImagePath, srcImagePhysicalPath };
#ifdef ABILITY_CAMERA_SUPPORT
        CameraStandard::DpsMetadata metadata;
        metadata.Set(CameraStandard::SUPPORT_LUMINANCE_TRANSFER, supportLuminanceTransfer_);
        std::vector<std::string> tempPaths = { sharedTemp1PhysicalPath, sharedTemp2PhysicalPath };
        deferredProcSession_->AddVideo(videoId, srcPath, srcImagePaths, tempPaths, metadata);
#endif
    } else {
        deferredProcSession_->AddVideo(videoId, srcPath, sharedTemp1PhysicalPath, sharedTemp2PhysicalPath);
    }
    MultiStagesCaptureDfxTotalTime::GetInstance().AddStartTime(videoId);
}

void MultiStagesVideoCaptureManager::AddDoubleVideo(const std::string &videoId,
    VideoInfo &videoInfo, bool isMovingPhoto)
{
    videoInfo.videoPath = videoInfo.filePath;
    CHECK_AND_RETURN_LOG(videoInfo.videoPath.size() >= MEDIA_EDIT_DATA_DIR.size(),
        "videoPath is too short, video Path: %{private}s", videoInfo.videoPath.c_str());
    CHECK_AND_RETURN_LOG(videoInfo.videoPath.substr(0, ROOT_MEDIA_DIR.length()) == ROOT_MEDIA_DIR,
        "Invalid video path %{private}s does not begin with ROOT_MEDIA_DIR", videoInfo.videoPath.c_str());
    // 原始视频
    if (isMovingPhoto) {
        videoInfo.videoPath = MovingPhotoFileUtils::GetMovingPhotoVideoPath(videoInfo.filePath);
    }
    MEDIA_INFO_LOG("AddDoubleVideo videoPath = %{private}s", videoInfo.videoPath.c_str());
    std::string physicalPathToFileDir = PHYSICAL_PATH_PREFIX + std::to_string(MediaUidUtils::GetUserIdByUid(getuid())) +
        PHYSICAL_PATH_SUFFIX;
    size_t indexPrefixEnd = videoInfo.videoPath.rfind('/');
    size_t indexSubfixStart = videoInfo.videoPath.rfind('.');
    CHECK_AND_RETURN_LOG(indexSubfixStart != std::string::npos && indexPrefixEnd != std::string::npos,
        "Failed to parse the path %{private}s", videoInfo.filePath.c_str());
    std::string fileNamePrefix = videoInfo.videoPath.substr(indexPrefixEnd, indexSubfixStart - indexPrefixEnd); // /Vid
    std::string fileNameSubfix = videoInfo.videoPath.substr(indexSubfixStart); // .mp4
    std::string srcPhysicalPath = physicalPathToFileDir + videoInfo.videoPath.substr(ROOT_MEDIA_DIR.length());
    std::string sharedTemp1PhysicalPath = physicalPathToFileDir + MEDIA_CAMERA_CACHE_TMP_DIR +
        fileNamePrefix + "_tmp1" + fileNameSubfix;
    std::string sharedTemp2PhysicalPath = physicalPathToFileDir + MEDIA_CAMERA_CACHE_TMP_DIR +
        fileNamePrefix + "_tmp2" + fileNameSubfix;
    std::string sharedTemp1CloudView = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES +
        fileNamePrefix + "_tmp1" + fileNameSubfix;
    std::string sharedTemp2CloudView = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES +
        fileNamePrefix + "_tmp2" + fileNameSubfix;
    MediaFileUtils::CreateFile(sharedTemp1CloudView);
    MediaFileUtils::CreateFile(sharedTemp2CloudView);
    std::string moviePathRealPath = physicalPathToFileDir + MEDIA_EDITDATA_DIR_REAL_PATH +
        videoInfo.filePath.substr(ROOT_MEDIA_DIR.length()) + "/source.mp4";
    std::vector<std::string> srcPath = {srcPhysicalPath};
    deferredProcSession_->AddVideo(videoId, srcPath, sharedTemp1PhysicalPath, sharedTemp2PhysicalPath,
        moviePathRealPath);
    MultiStagesCaptureDfxTotalTime::GetInstance().AddStartTime(videoId);
    DfxManager::GetInstance()->HandleCinematicVideoAddStartTime(CinematicWaitType::PROCESS_CINEMATIC, videoId);
    DfxManager::GetInstance()->HandleCinematicVideoAddStartTime(CinematicWaitType::CANCEL_CINEMATIC, videoId);
}

void MultiStagesVideoCaptureManager::AddVideoInternal(const std::string &videoId,
    VideoInfo &videoInfo, bool isTrashed, bool isMovingPhoto)
{
    MEDIA_INFO_LOG("AddVideoInternal, file path: %{private}s", videoInfo.videoPath.c_str());
    if (!MediaPureFileUtils::IsFileExists(ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES)) {
        if (!MediaPureFileUtils::CreateDirectory(
            ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES)) {
            MEDIA_ERR_LOG("Create camera cache temp directory failed");
            return;
        }
    }
    if (!MediaPureFileUtils::IsFileExists(ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_ENHANCE_DIR_VALUES)) {
        if (!MediaPureFileUtils::CreateDirectory(ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR +
                CAMERA_CACHE_ENHANCE_DIR_VALUES)) {
            MEDIA_ERR_LOG("Create camera cache enhanced directory failed");
            return;
        }
    }
    MultiStagesCaptureRequestTaskManager::AddPhotoInProgress(videoInfo.fileId, videoId, isTrashed);
#ifdef ABILITY_CAMERA_SUPPORT
    MEDIA_INFO_LOG("AddVideoInternal videoPath = %{public}s", videoInfo.videoPath.c_str());
    AddVideoInfo(videoId, videoInfo);
    switch (videoInfo.videoCount) {
        case VideoCount::SINGLE:
            AddSingleVideo(videoId, videoInfo, isMovingPhoto);
            break;
        case VideoCount::DOUBLE:
            AddDoubleVideo(videoId, videoInfo, isMovingPhoto);
            break;
        default:
            MEDIA_ERR_LOG("videoCount is invalid, videoCount.");
            break;
    }
#endif
}

void MultiStagesVideoCaptureManager::AddVideo(const std::string &videoId,
    const std::string &fileId, VideoInfo &videoInfo)
{
    if (videoId.empty()) {
        MEDIA_ERR_LOG("videoId is empty");
        return;
    }

    if (fileId.empty()) {
        MEDIA_ERR_LOG("fileId is empty");
        return;
    }

    if (videoInfo.filePath.empty()) {
        MEDIA_ERR_LOG("filePath is empty");
        return;
    }

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    string where = string(CONST_MEDIA_DATA_DB_ID) + " = ? ";
    vector<string> whereArgs { fileId };
    cmd.GetAbsRdbPredicates()->SetWhereClause(where);
    cmd.GetAbsRdbPredicates()->SetWhereArgs(whereArgs);
    NativeRdb::ValuesBucket values;
    values.PutString(CONST_MEDIA_DATA_DB_PHOTO_ID, videoId);
    values.PutInt(CONST_MEDIA_DATA_DB_PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    cmd.SetValueBucket(values);

    auto result = DatabaseAdapter::Update(cmd);
    if (result != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("AddVideo update fail fileId: %{public}s", fileId.c_str());
        return;
    }
    MEDIA_INFO_LOG("AddVideo update success fileId: %{public}s", fileId.c_str());

    AddVideoInternal(videoId, videoInfo, false);
}

void MultiStagesVideoCaptureManager::AddVideo(const AddProcessVideoDto &dto)
{
    MEDIA_INFO_LOG("calling addVideo, fileId: %{public}d, photoId: %{public}s.", dto.fileId, dto.photoId.c_str());
    if (dto.photoId.empty() || dto.fileId == -1) {
        MEDIA_ERR_LOG("videoId is empty");
        return;
    }

    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    std::string where = MediaColumn::MEDIA_ID + " = ? ";
    std::vector<std::string> whereArgs { to_string(dto.fileId) };
    updateCmd.GetAbsRdbPredicates()->SetWhereClause(where);
    updateCmd.GetAbsRdbPredicates()->SetWhereArgs(whereArgs);

    NativeRdb::ValuesBucket updateValues;
    if (dto.photoId != to_string(0)) {
        updateValues.PutString(PhotoColumn::PHOTO_ID, dto.photoId);
    }
    updateValues.PutInt(PhotoColumn::PHOTO_QUALITY, dto.photoQuality);
    updateCmd.SetValueBucket(updateValues);
    auto result = DatabaseAdapter::Update(updateCmd);

    if (dto.VideoEnhancementType == 0) {
        MEDIA_WARN_LOG("videoEnhancementType not support DeferredProcVideo");
        return;
    }
    vector<std::string> fileAssetColumns = { PhotoColumn::MEDIA_FILE_PATH };
    shared_ptr<FileAsset> fileAsset = MediaLibraryAssetOperations::GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(dto.fileId), OperationObject::FILESYSTEM_PHOTO, fileAssetColumns);
    CHECK_AND_RETURN_LOG(fileAsset != nullptr, "fileAsset is nullptr.");
    std::string filePath = fileAsset->GetFilePath();
    VideoInfo videoInfo = {
        .fileId = dto.fileId,
        .videoCount = static_cast<VideoCount>(dto.videoCount),
        .filePath = filePath,
    };
    AddVideoInternal(dto.photoId, videoInfo, false);
}

bool MultiStagesVideoCaptureManager::Init()
{
    SyncWithDeferredVideoProcSessionInternal();
    return true;
}

void MultiStagesVideoCaptureManager::SyncWithDeferredVideoProcSessionInternal()
{
    MEDIA_INFO_LOG("SyncWithDeferredVideoProcSessionInternal enter");
    LoadSupportLuminanceTransferFromXml();

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY);
    string where = string(CONST_MEDIA_DATA_DB_PHOTO_ID) + " IS NOT NULL AND " +
        "((" + CONST_MEDIA_DATA_DB_PHOTO_QUALITY + " > 0 AND (" + CONST_MEDIA_DATA_DB_MEDIA_TYPE + " = " +
        to_string(static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO)) + ") OR (" +
        CONST_MEDIA_DATA_DB_PHOTO_QUALITY + " = 0 AND " + CONST_MEDIA_DATA_DB_STAGE_VIDEO_TASK_STATUS + " IN (" +
        to_string(static_cast<int32_t>(StageVideoTaskStatus::STAGE_TASK_TO_DELIVER)) + ", " +
        to_string(static_cast<int32_t>(StageVideoTaskStatus::STAGE_TASK_DELIVERED)) + "))))";
    cmd.GetAbsRdbPredicates()->SetWhereClause(where);
    vector<string> columns { CONST_MEDIA_DATA_DB_ID, CONST_MEDIA_DATA_DB_PHOTO_ID, CONST_MEDIA_DATA_DB_FILE_PATH,
                            CONST_MEDIA_DATA_DB_DATE_TRASHED, CONST_MEDIA_DATA_DB_STAGE_VIDEO_TASK_STATUS };

    auto resultSet = DatabaseAdapter::Query(cmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != 0) {
        MEDIA_ERR_LOG("result set is empty");
        return;
    }

    deferredProcSession_->BeginSynchronize();
    do {
        std::string videoId = GetStringVal(CONST_MEDIA_DATA_DB_PHOTO_ID, resultSet);
        std::string filePath = GetStringVal(CONST_MEDIA_DATA_DB_FILE_PATH, resultSet);
        bool isMovingPhoto = GetInt32Val(CONST_MEDIA_DATA_DB_STAGE_VIDEO_TASK_STATUS, resultSet) > 0;
        int32_t videoSubType = QuerySubType(videoId);
        bool isCinematicVideo = (videoSubType == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO) ||
            videoSubType == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO_V2));
        bool isTrashed = GetInt64Val(CONST_MEDIA_DATA_DB_DATE_TRASHED, resultSet) > 0;
        int32_t fileId = GetInt32Val(CONST_MEDIA_DATA_DB_ID, resultSet);
        VideoInfo videoInfo = {fileId, isCinematicVideo ? VideoCount::DOUBLE : VideoCount::SINGLE,
            filePath, "", ""};
        GetVideoInfo(videoId, videoInfo);
        MEDIA_INFO_LOG("videoId: %{public}s, filePath: %{public}s, fileId: %{public}d",
            videoId.c_str(), filePath.c_str(), fileId);
        AddVideoInternal(videoId, videoInfo, isTrashed, isMovingPhoto);

        if (isTrashed) {
            RemoveVideo(videoId, true);
        }
    } while (!resultSet->GoToNextRow());

    deferredProcSession_->EndSynchronize();
    MEDIA_INFO_LOG("SyncWithDeferredVideoProcSessionInternal exit");
}

static void SyncWithDeferredVideoProcSessionAsync(AsyncTaskData *data)
{
    MultiStagesVideoCaptureManager::GetInstance().SyncWithDeferredVideoProcSessionInternal();
}

void MultiStagesVideoCaptureManager::SyncWithDeferredVideoProcSession()
{
    shared_ptr<MediaLibraryAsyncWorker> asyncWorker = MediaLibraryAsyncWorker::GetInstance();
    if (asyncWorker == nullptr) {
        MEDIA_INFO_LOG("can not get async worker");
        return;
    }

    shared_ptr<MediaLibraryAsyncTask> asyncTask =
        make_shared<MediaLibraryAsyncTask>(SyncWithDeferredVideoProcSessionAsync, nullptr);
    if (asyncTask == nullptr) {
        MEDIA_ERR_LOG("SyncWithDeferredVideoProcSession create task fail");
        return;
    }
    MEDIA_INFO_LOG("SyncWithDeferredVideoProcSession add task success");
    asyncWorker->AddTask(asyncTask, false);
}

void MultiStagesVideoCaptureManager::RemoveVideo(const std::string &videoId, const bool restorable)
{
    MEDIA_INFO_LOG("RemoveVideo videoId = %{public}s, restorable = %{public}s",
        videoId.c_str(), restorable ? "true" : "false");
    MultiStagesCaptureRequestTaskManager::RemovePhotoInProgress(videoId, restorable);
    deferredProcSession_->RemoveVideo(videoId, restorable);
    if (restorable) {
        return;
    }

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY);
    string where = PhotoColumn::PHOTO_ID + " = ? ";
    vector<string> whereArgs { videoId };
    cmd.GetAbsRdbPredicates()->SetWhereClause(where);
    cmd.GetAbsRdbPredicates()->SetWhereArgs(whereArgs);
    vector<string> columns { MediaColumn::MEDIA_FILE_PATH, PhotoColumn::PHOTO_SUBTYPE };
    auto resultSet = DatabaseAdapter::Query(cmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_INFO_LOG("result set is empty");
        return;
    }

    string data = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
    if (GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet) ==
        static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
        data = MovingPhotoFileUtils::GetMovingPhotoVideoPath(data);
    }
}

void MultiStagesVideoCaptureManager::RemoveVideo(const std::string &videoId, const std::string &mediaFilePath,
    const int32_t &photoSubType, const bool restorable)
{
    MEDIA_INFO_LOG("RemoveVideo videoId = %{public}s, restorable = %{public}s",
        videoId.c_str(), restorable ? "true" : "false");

    deferredProcSession_->RemoveVideo(videoId, restorable);
    if (restorable) {
        return;
    }
    string data = mediaFilePath;
    if (photoSubType == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
        data = MovingPhotoFileUtils::GetMovingPhotoVideoPath(data);
    }
}

void MultiStagesVideoCaptureManager::RestoreVideo(const std::string &videoId)
{
    deferredProcSession_->RestoreVideo(videoId);
}

static int32_t UpdateIsTempAndDirty(int32_t fileId, int32_t subType)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);

    ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_IS_TEMP, false);
    int32_t updateRows = -1;
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::SAVE_CAMERA_PHOTO_BUSSINESS_NAME);
    values.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));

    updateRows = assetRefresh.UpdateWithDateTime(values, predicates);
    CHECK_AND_RETURN_RET_LOG(updateRows >= 0, E_ERR, "update temp flag fail.");
    assetRefresh.RefreshAlbum(static_cast<NotifyAlbumType>(SYS_ALBUM | USER_ALBUM | SOURCE_ALBUM));
    assetRefresh.Notify();
    return updateRows;
}

void MultiStagesVideoCaptureManager::ProcessVideo(const ProcessVideoDto &dto)
{
    MEDIA_INFO_LOG("Begin ProcessVideo");
    std::string videoId = MultiStagesCaptureRequestTaskManager::GetProcessingPhotoId(dto.fileId);
    if (videoId.empty() || videoId != dto.photoId) {
        MEDIA_ERR_LOG("ProcessVideo videoId is invalid, fileId: %{public}d, photoId: %{public}s, videoId: %{public}s",
            dto.fileId, dto.photoId.c_str(), videoId.c_str());
        return;
    }

    std::string callerBundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    int32_t currentRequestCount = MultiStagesCaptureRequestTaskManager::UpdatePhotoInProcessRequestCount(
        videoId, RequestType::REQUEST, callerBundleName);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "ProcessVideo, pkg name: %{public}s, videoId %{public}s, mode: %{public}d, count: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__,
        callerBundleName.c_str(), videoId.c_str(), dto.deliveryMode, currentRequestCount);
    if (dto.deliveryMode == static_cast<int32_t>(RequestPolicy::HIGH_QUALITY_MODE) && currentRequestCount <= 1) {
        deferredProcSession_->ProcessVideo(callerBundleName, videoId);
        InsertCinematicProgress(dto.photoId, dto.requestId, 0);
    }
}

static int32_t UpdateIsTempAndDirty(const SaveCameraPhotoDto &dto, int32_t subType)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, dto.fileId);
    ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_IS_TEMP, false);
    if (dto.supportedWatermarkType != INT32_MIN) {
        values.Put(PhotoColumn::SUPPORTED_WATERMARK_TYPE, dto.supportedWatermarkType);
    }
    if (dto.cameraShotKey != "NotSet") {
        values.Put(PhotoColumn::CAMERA_SHOT_KEY, dto.cameraShotKey);
    }
    int32_t updateRows = 0;
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::SAVE_CAMERA_PHOTO_BUSSINESS_NAME);
    if (subType == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO) ||
        subType == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO_V2)) {
        updateRows = assetRefresh.UpdateWithDateTime(values, predicates);
        CHECK_AND_RETURN_RET_LOG(updateRows >= 0, E_ERR, "update temp flag fail.");
        predicates.EqualTo(PhotoColumn::PHOTO_QUALITY, to_string(static_cast<int32_t>(MultiStagesPhotoQuality::FULL)));
        ValuesBucket valuesBucketDirty;
        valuesBucketDirty.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
        int32_t updateDirtyRows = MediaLibraryRdbStore::UpdateWithDateTime(valuesBucketDirty, predicates);
    } else {
        values.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
        updateRows = assetRefresh.UpdateWithDateTime(values, predicates);
        CHECK_AND_RETURN_RET_LOG(updateRows >= 0, E_ERR, "update temp flag fail.");
    }

    assetRefresh.RefreshAlbum(static_cast<NotifyAlbumType>(SYS_ALBUM | USER_ALBUM | SOURCE_ALBUM));
    assetRefresh.Notify();
    return updateRows;
}

int32_t MultiStagesVideoCaptureManager::SaveCameraVideo(const SaveCameraPhotoDto &dto)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::SaveCameraVideo");
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture, start save fileId: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__, dto.fileId);

    std::vector<std::string> fileAssetColumns = { MediaColumn::MEDIA_FILE_PATH, PhotoColumn::PHOTO_SUBTYPE };
    shared_ptr<FileAsset> fileAsset = MediaLibraryAssetOperations::GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(dto.fileId), OperationObject::FILESYSTEM_PHOTO, fileAssetColumns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_ERR, "fileAsset is nullptr.");
    int32_t ret = UpdateIsTempAndDirty(dto, fileAsset->GetPhotoSubType());
    CHECK_AND_RETURN_RET_LOG(!(fileAsset->GetPath().empty()), E_ERR, "path is empty.");

    DefaultScanInfo scanInfo;
    scanInfo.SetIsMovingPhoto(false);
    scanInfo.SetFilePath(fileAsset->GetPath());
    scanInfo.SetFileId(dto.fileId);
    ScanConfig config = ScanConfigBuilder()
        .UseCameraShotPreset(ScanQuality::DEFAULT)
        .SetNeedGenerateThumbnail(true)
        .SetDefaultScanInfo(scanInfo)
        .Build();
    MediaLibraryAssetOperations::ScanFile(config);

    MultiStagesCaptureDfxCaptureTimes::GetInstance().AddCaptureTimes(CaptureMessageType::CAPTURE_VIDEO_TIMES_SUCCESS);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "MultistagesCapture Success, fileId: %{public}d, ret: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__, dto.fileId, ret);
    return ret;
}

void MultiStagesVideoCaptureManager::CancelProcessRequest(const string &videoId)
{
    CHECK_AND_RETURN_LOG(MultiStagesCaptureRequestTaskManager::IsPhotoInProcess(videoId),
        "videoId is empty or not in process");
    std::string callerBundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    int32_t currentRequestCount = MultiStagesCaptureRequestTaskManager::UpdatePhotoInProcessRequestCount(
        videoId, RequestType::CANCEL_REQUEST, callerBundleName);
    if (currentRequestCount > 0) {
        MEDIA_WARN_LOG("not cancel request because request count(%{public}d) greater than 0", currentRequestCount);
        return;
    }
    DfxManager::GetInstance()->HandleCinematicVideoAddEndTime(CinematicWaitType::CANCEL_CINEMATIC, videoId);
    deferredProcSession_->CancelProcessVideo(videoId);
}

int32_t MultiStagesVideoCaptureManager::QuerySubType(const string &photoId)
{
    NativeRdb::AbsRdbPredicates predicatesNew(PhotoColumn::PHOTOS_TABLE);
    string where = PhotoColumn::PHOTO_ID + " = ? ";
    vector<string> whereArgs { photoId };
    predicatesNew.SetWhereClause(where);
    predicatesNew.SetWhereArgs(whereArgs);
    vector<string> columns { PhotoColumn::PHOTO_SUBTYPE };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicatesNew, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Result set is empty, photoId: %{public}s", photoId.c_str());
        return static_cast<int32_t>(PhotoSubType::CAMERA);
    }

    return GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet);
}

void MultiStagesVideoCaptureManager::InsertCinematicProgress(const std::string &videoId, const std::string &requestId,
    double progress)
{
    std::lock_guard<std::mutex> lock(progressMutex_);
    MEDIA_INFO_LOG("InsertCinematicProgress map size: %{public}zu.", cinematicProgressMap_.size());
    cinematicProgressMap_[videoId] = std::make_pair(requestId, progress);
}

void MultiStagesVideoCaptureManager::InsertCinematicProgress(const std::string &videoId, double progress)
{
    std::lock_guard<std::mutex> lock(progressMutex_);
    MEDIA_INFO_LOG("InsertCinematicProgress map size: %{public}zu.", cinematicProgressMap_.size());
    cinematicProgressMap_[videoId].second = progress;
}

int32_t MultiStagesVideoCaptureManager::ClearCinematicProgressMap(const std::string &videoId)
{
    std::lock_guard<std::mutex> lock(progressMutex_);
    auto iter = cinematicProgressMap_.find(videoId);
    if (iter == cinematicProgressMap_.end()) {
        MEDIA_ERR_LOG("faid to ClearCinematicProgressMap, cause videoId is empty.");
        return E_ERR;
    }
    cinematicProgressMap_.erase(iter);
    MEDIA_INFO_LOG("ClearCinematicProgressMap map size: %{public}zu.", cinematicProgressMap_.size());
    return E_OK;
}

int32_t MultiStagesVideoCaptureManager::GetProgressCallback(GetProgressCallbackRespBody &respbody)
{
    std::lock_guard<std::mutex> lock(progressMutex_);
    auto it = cinematicProgressMap_.begin();
    auto endIt = cinematicProgressMap_.end();
    while (it != endIt) {
        // respbody.progressMap[requestId] = progress
        MEDIA_INFO_LOG("cinematicProgressMap_ videoId: %{public}s, requestId: %{public}s, progress: %{public}f.",
            it->first.c_str(), it->second.first.c_str(), it->second.second);
        respbody.progressMap[it->second.first] = it->second.second;
        it++;
    }
    return E_OK;
}

int32_t MultiStagesVideoCaptureManager::ToInt32(const std::string &str)
{
    char *end = nullptr;
    long number = std::strtol(str.c_str(), &end, 10);
    if (*end != '\0') {
        MEDIA_ERR_LOG("ToInt32 failed, has invalid char. str: %{public}s", str.c_str());
        return 0;
    } else if (number < INT_MIN || number > INT_MAX) {
        MEDIA_ERR_LOG("ToInt32 failed, number overflow. str: %{public}s", str.c_str());
        return 0;
    }
    return static_cast<int32_t>(number);
}
} // Media
} // OHOS