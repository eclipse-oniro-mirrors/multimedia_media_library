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

#include "cloud_media_download_service.h"

#include "background_cloud_batch_selected_file_processor.h"
#include "cover_position_parser.h"
#include "duration_parser.h"
#include "directory_ex.h"
#include "parameters.h"
#include "media_log.h"
#include "media_file_utils.h"
#include "media_pure_file_utils.h"
#include "media_path_utils.h"
#include "moving_photo_file_utils.h"
#include "cloud_media_file_utils.h"
#include "cloud_media_attachment_utils.h"
#include "cloud_media_sync_utils.h"
#include "cloud_sync_notify_handler.h"
#include "thumbnail_const.h"
#include "thumbnail_service.h"
#include "cloud_media_asset_manager.h"
#include "cloud_media_asset_types.h"
#include "cloud_media_dfx_service.h"
#include "cloud_media_scan_service.h"
#include "dfx_const.h"
#include "exif_rotate_utils.h"
#include "media_gallery_sync_notify.h"
#include "dfx_utils.h"
#include "photo_video_mode_operation.h"
#include "metadata_extractor.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_photo_operations.h"
#include "result_set_utils.h"
#include "media_edit_utils.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include "file_scan_utils.h"
#endif
#include "photo_attachment_dto.h"
#include "userfile_manager_types.h"
#include "lcd_aging_dao.h"
#include "lcd_aging_utils.h"
#include "lcd_aging_manager.h"
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
#include "media_file_access_utils.h"
#endif

// LCOV_EXCL_START
namespace OHOS::Media::CloudSync {
using ChangeType = AAFwk::ChangeInfo::ChangeType;

int64_t CloudMediaDownloadService::lcdNumberCache_ = 0;
int32_t CloudMediaDownloadService::queryCount_ = 0;
int64_t CloudMediaDownloadService::lastCallTime_ = 0;

int32_t CloudMediaDownloadService::GetDownloadThmNum(const int32_t type, int32_t &totalNum)
{
    return this->dao_.GetDownloadThmNum(type, totalNum);
}

int32_t CloudMediaDownloadService::GetDownloadThms(
    const DownloadThumbnailQueryDto &queryDto, std::vector<PhotosDto> &photosDtos)
{
    std::vector<PhotosPo> photosPos;
    int32_t ret = this->dao_.GetDownloadThms(queryDto, photosPos);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "GetDownloadThms failed, ret:%{public}d", ret);
    photosDtos = this->processor_.GetPhotosDto(photosPos);
    return ret;
}

int32_t CloudMediaDownloadService::GetDownloadThmsShare(
    const DownloadThumbnailQueryDto &queryDto, std::vector<PhotosDto> &photosDtos)
{
    std::vector<PhotosPo> photosPos;
    int32_t ret = this->dao_.GetDownloadThmsShare(queryDto, photosPos);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "GetDownloadThms failed, ret:%{public}d", ret);
    photosDtos = this->processor_.GetPhotosDto(photosPos);
    return ret;
}

std::vector<PhotosDto> CloudMediaDownloadService::GetDownloadThmsByUri(
    const std::vector<int32_t> &fileIds, const int32_t type)
{
    MEDIA_INFO_LOG("enter CloudMediaDownloadService::GetDownloadThmsByUri type:%{public}d", type);
    std::vector<PhotosDto> photosDtoVec;
    std::vector<PhotosPo> photosPos;
    int32_t ret = this->dao_.GetDownloadAsset(fileIds, photosPos);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, photosDtoVec, "GetDownloadAsset failed, ret:%{public}d", ret);
    std::vector<DownloadAssetData> downloadAssetDataVec;
    this->processor_.GetDownloadAssetData(photosPos, downloadAssetDataVec);
    MEDIA_INFO_LOG("GetDownloadThmsByUri size of downloadAssetDataVec: %{public}zu", downloadAssetDataVec.size());
    CHECK_AND_RETURN_RET_LOG(
        !downloadAssetDataVec.empty(), photosDtoVec, "GetDownloadThmsByUri Failed to get downloadAssetDataVec.");
    for (const auto &downloadAssetData : downloadAssetDataVec) {
        std::string filePath;
        std::string fileName;
        CHECK_AND_RETURN_RET_LOG(
            CloudMediaFileUtils::GetParentPathAndFilename(downloadAssetData.path, filePath, fileName),
            photosDtoVec,
            "GetDownloadThmsByUri failed to GetParentPathAndFilename");
        PhotosDto photosDto;
        photosDto.fileId = downloadAssetData.fileId;
        photosDto.cloudId = downloadAssetData.cloudId;
        photosDto.data = filePath;
        photosDto.mediaType = downloadAssetData.mediaType;
        photosDto.size = downloadAssetData.fileSize;
        photosDto.path = downloadAssetData.path;
        photosDto.modifiedTime = downloadAssetData.editTime;
        photosDto.fileName = fileName;
        photosDto.originalCloudId = downloadAssetData.originalCloudId;
        photosDto.shareAlbumOwner = downloadAssetData.shareAlbumOwner;
        int32_t retThm = E_OK;
        int32_t retLcd = E_OK;
        if (static_cast<uint32_t>(type) & TYPE_THM_MASK) {
            retThm = CloudMediaAttachmentUtils::GetThumbnail("thumbnail", downloadAssetData, photosDto);
            CHECK_AND_PRINT_LOG(retThm == E_OK, "GetDownloadThmsByUri GetAttachment thm fail");
        }
        if (static_cast<uint32_t>(type) & TYPE_LCD_MASK) {
            retLcd = CloudMediaAttachmentUtils::GetLcdThumbnail("lcd", downloadAssetData, photosDto);
            CHECK_AND_PRINT_LOG(retLcd == E_OK, "GetDownloadThmsByUri GetAttachment lcd fail");
        }
        if ((retThm != E_OK) && (retLcd != E_OK)) {
            continue;
        }
        MEDIA_DEBUG_LOG("GetDownloadThmsByUri Photo: %{public}s", photosDto.ToString().c_str());
        photosDtoVec.push_back(photosDto);
    }
    return photosDtoVec;
}

int32_t CloudMediaDownloadService::OnDownloadThm(
    const std::vector<std::string> &thmVector, std::vector<MediaOperateResultDto> &result)
{
    CHECK_AND_RETURN_RET_LOG(!thmVector.empty(), E_OK, "thmVector is empty");
    MEDIA_INFO_LOG("size of thmVector is %{public}zu", thmVector.size());
    int32_t ret = this->dao_.UpdateDownloadThm(thmVector);
    CHECK_AND_PRINT_LOG(ret == E_OK, "Failed to UpdateDownloadThms.");
    if (ret == E_OK && !thmVector.empty()) {
        CloudMediaDfxService::UpdateAttachmentStat(INDEX_THUMB_SUCCESS, thmVector.size());
    }
    int32_t out = this->dao_.UpdateLcdFileSize(thmVector);
    CHECK_AND_PRINT_LOG(out == E_OK, "Failed to UpdateLcdFileSize, out: %{public}d", out);
    for (auto &thm : thmVector) {  // collect results
        MediaOperateResultDto mediaResult;
        mediaResult.cloudId = thm;
        mediaResult.errorCode = ret;
        result.emplace_back(mediaResult);
    }
    return ret;
}

int32_t CloudMediaDownloadService::OnDownloadLcd(
    const std::vector<std::string> &lcdVector, std::vector<MediaOperateResultDto> &result)
{
    CHECK_AND_RETURN_RET_LOG(!lcdVector.empty(), E_OK, "lcdVector is empty");
    MEDIA_INFO_LOG("size of lcdVector is %{public}zu", lcdVector.size());
    int32_t ret = this->dao_.UpdateDownloadLcd(lcdVector);
    CHECK_AND_PRINT_LOG(ret == E_OK, "Failed to UpdateDownloadLcd.");
    if (ret == E_OK && !lcdVector.empty()) {
        CloudMediaDfxService::UpdateAttachmentStat(INDEX_LCD_SUCCESS, lcdVector.size());
    }
    int32_t out = this->dao_.UpdateLcdFileSizeAndLcdSize(lcdVector);
    CHECK_AND_PRINT_LOG(out == E_OK, "Failed to UpdateLcdFileSizeAndLcdSize, out: %{public}d", out);
    for (auto &thm : lcdVector) {  // collect results
        MediaOperateResultDto mediaResult;
        mediaResult.cloudId = thm;
        mediaResult.errorCode = ret;
        result.emplace_back(mediaResult);
    }
    return ret;
}

int32_t CloudMediaDownloadService::OnDownloadThmAndLcd(
    const std::vector<std::string> &bothVector, std::vector<MediaOperateResultDto> &result)
{
    CHECK_AND_RETURN_RET_LOG(!bothVector.empty(), E_OK, "bothVector is empty");
    MEDIA_INFO_LOG("size of bothVector is %{public}zu", bothVector.size());
    int32_t ret = this->dao_.UpdateDownloadThmAndLcd(bothVector);
    CHECK_AND_PRINT_LOG(ret == E_OK, "Failed to UpdateDownloadThmAndLcd.");
    if (ret == E_OK && !bothVector.empty()) {
        CloudMediaDfxService::UpdateAttachmentStat(INDEX_THUMB_SUCCESS, bothVector.size());
        CloudMediaDfxService::UpdateAttachmentStat(INDEX_LCD_SUCCESS, bothVector.size());
    }
    int32_t out = this->dao_.UpdateLcdFileSizeAndLcdSize(bothVector);
    CHECK_AND_PRINT_LOG(out == E_OK, "Failed to UpdateLcdFileSizeAndLcdSize, out: %{public}d", out);
    for (auto &thm : bothVector) {  // collect results
        MediaOperateResultDto mediaResult;
        mediaResult.cloudId = thm;
        mediaResult.errorCode = ret;
        result.emplace_back(mediaResult);
    }
    return ret;
}

void CloudMediaDownloadService::NotifyDownloadLcdOrThm(const std::vector<std::string> &cloudIds,
    const std::string &notifyUri)
{
    std::vector<std::string> fileIds;
    this->dao_.GetFileIdFromCloudId(cloudIds, fileIds);
    MEDIA_INFO_LOG("size of fileIds is %{public}zu", fileIds.size());
    for (auto &fileId : fileIds) {
        std::string uri = notifyUri + fileId;
        MediaGallerySyncNotify::GetInstance().TryNotify(uri, ChangeType::INSERT, "");
    }
    MediaGallerySyncNotify::GetInstance().FinalNotify();
}

bool CloudMediaDownloadService::IsCloudInsertTaskPriorityHigh()
{
    int32_t cloudSyncStatus = static_cast<int32_t>(system::GetParameter(CLOUDSYNC_STATUS_KEY, "0").at(0) - '0');
    MEDIA_INFO_LOG("cloudSyncStatus: %{public}d", cloudSyncStatus);
    return cloudSyncStatus == CloudSyncStatus::FIRST_FIVE_HUNDRED ||
           cloudSyncStatus == CloudSyncStatus::INCREMENT_DOWNLOAD;
}

int32_t CloudMediaDownloadService::OnDownloadThms(
    const std::unordered_map<std::string, int32_t> &downloadThumbnailMap,
    std::vector<MediaOperateResultDto> &result, const int32_t sceneCode)
{
    MEDIA_INFO_LOG("enter CloudMediaDownloadService::OnDownloadThms");
    std::vector<std::string> thmVector;
    std::vector<std::string> lcdVector;
    std::vector<std::string> bothVector;
    std::vector<std::string> astcVector;
    std::vector<std::string> notifyVector;
    MEDIA_INFO_LOG("size of downloadThumbnailMap is %{public}zu", downloadThumbnailMap.size());
    for (auto &pair : downloadThumbnailMap) {
        //(key,value) => key : cloudId, value : 001-> thm, 010 -> lcd, 011 -> thm and lcd, 100 -> astc(端云不会下载astc)
        if (pair.second == TYPE_THM) {
            thmVector.emplace_back(pair.first);
        } else if (pair.second == TYPE_LCD) {
            lcdVector.emplace_back(pair.first);
        } else if (pair.second == TYPE_THM_AND_LCD) {
            bothVector.emplace_back(pair.first);
        }
    }

    int32_t ret = E_ERR;
    ret = this->OnDownloadThm(thmVector, result);
    ret = this->OnDownloadLcd(lcdVector, result);
    if (ret == E_OK) {
        astcVector.insert(astcVector.end(), lcdVector.begin(), lcdVector.end());
    }
    ret = this->OnDownloadThmAndLcd(bothVector, result);
    if (ret == E_OK) {
        astcVector.insert(astcVector.end(), bothVector.begin(), bothVector.end());
    }
    MEDIA_INFO_LOG("size of astcVector is %{public}zu, sceneCode:%{public}d", astcVector.size(), sceneCode);
    HandleDownloadThms(downloadThumbnailMap);
    CHECK_AND_RETURN_RET(sceneCode == 0, E_OK);
    //Only sceneCode is Default(0) can notify ASC task.
    this->NotifyDownloadLcdOrThm(astcVector, PhotoColumn::PHOTO_CLOUD_URI_PREFIX);
    this->NotifyDownloadLcdOrThm(thmVector, PhotoColumn::PHOTO_THM_DOWNLOAD_URI_PREFIX);
    return E_OK;
}

std::vector<PhotosDto> CloudMediaDownloadService::GetDownloadAsset(const std::vector<int32_t> &fileIds)
{
    MEDIA_INFO_LOG("enter CloudMediaDownloadService::GetDownloadAsset");
    std::vector<PhotosDto> photosDtoVec;
    std::vector<PhotosPo> photosPos;
    int32_t ret = this->dao_.GetDownloadAsset(fileIds, photosPos);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, photosDtoVec, "GetDownloadAsset failed, ret:%{public}d", ret);
    std::vector<DownloadAssetData> downloadAssetDataVec;
    this->processor_.GetDownloadAssetData(photosPos, downloadAssetDataVec);
    MEDIA_INFO_LOG("GetDownloadAsset size of downloadAssetDataVec: %{public}zu", downloadAssetDataVec.size());
    CHECK_AND_RETURN_RET_LOG(
        !downloadAssetDataVec.empty(), photosDtoVec, "GetDownloadAsset Failed to get downloadAssetDataVec.");
    for (const auto &downloadAssetData : downloadAssetDataVec) {
        std::string filePath;
        std::string fileName;
        CHECK_AND_RETURN_RET_LOG(
            CloudMediaFileUtils::GetParentPathAndFilename(downloadAssetData.path, filePath, fileName),
            photosDtoVec,
            "GetDownloadAsset failed to GetParentPathAndFilename");
        PhotosDto photosDto;
        photosDto.fileId = downloadAssetData.fileId;
        photosDto.cloudId = downloadAssetData.cloudId;
        photosDto.data = filePath;
        photosDto.mediaType = downloadAssetData.mediaType;
        photosDto.size = downloadAssetData.fileSize;
        photosDto.path = downloadAssetData.path;
        photosDto.modifiedTime = downloadAssetData.editTime;
        photosDto.fileName = fileName;
        photosDto.originalCloudId = downloadAssetData.originalCloudId;
        photosDto.hidden = downloadAssetData.hidden;
        photosDto.dateTrashed = downloadAssetData.dateTrashed;
        photosDto.fileSourceType = downloadAssetData.fileSourceType;
        photosDto.storagePath = downloadAssetData.storagePath;
        photosDto.shareAlbumOwner = downloadAssetData.shareAlbumOwner;

        CHECK_AND_RETURN_RET_LOG(
            CloudMediaAttachmentUtils::GetAttachment("content", downloadAssetData, photosDto) == E_OK,
            photosDtoVec,
            "failed to GetAttachment");
        MEDIA_DEBUG_LOG("GetDownloadAsset Photo: %{public}s", photosDto.ToString().c_str());

        photosDtoVec.push_back(photosDto);
    }
    return photosDtoVec;
}

int32_t CloudMediaDownloadService::GetOnDownloadAssetData(const PhotosPo &photosPo, OnDownloadAssetData &assetData)
{
    assetData.err = E_OK;
    assetData.errorMsg = "";
    bool isMovingPhoto = CloudMediaSyncUtils::IsMovingPhoto(photosPo);
    bool isGraffiti = CloudMediaSyncUtils::IsGraffiti(photosPo);
    bool isLivePhoto = CloudMediaSyncUtils::IsLivePhoto(photosPo);
    bool isInvalidCover = photosPo.coverPosition.value_or(0) == 0 && photosPo.isRectificationCover.value_or(0) == 0;
    bool isInvalidDuration = photosPo.duration.value_or(0) == 0;
    const std::string cloudId = photosPo.cloudId.value_or("");
    MEDIA_INFO_LOG("GetOnDownloadAssetData, "
        "cloudId: %{public}s, isMovingPhoto: %{public}d, isGraffiti: %{public}d, isLivePhoto: %{public}d",
        cloudId.c_str(), isMovingPhoto, isGraffiti, isLivePhoto);
    assetData.fixFileType = assetData.lakeInfo.fileSourceType == 0 && isMovingPhoto && !isGraffiti && !isLivePhoto;
    assetData.needSliceContent = (isMovingPhoto && !isGraffiti) && isLivePhoto;
    assetData.needParseCover = isMovingPhoto && isInvalidCover;
    assetData.needSliceRaw = isMovingPhoto;
    assetData.path = photosPo.data.value_or("");
    assetData.localPath = MediaPathUtils::ConvertCloudPathToLocalPath(assetData.path);
    assetData.dateModified = photosPo.dateModified.value_or(0);
    std::string extraUri = MediaFileUtils::GetExtraUri(photosPo.displayName.value_or(""), photosPo.data.value_or(""));
    assetData.fileUri = MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX,
                                                               std::to_string(photosPo.fileId.value_or(0)), extraUri);
    assetData.needScanShootingMode = (photosPo.shootingModeTag.has_value() && photosPo.shootingModeTag->empty()) ||
        (photosPo.frontCamera.has_value() && photosPo.frontCamera->empty());
    assetData.needScanSubtype = (photosPo.subtype.value_or(0) == 0);
    assetData.needScanHdrMode = photosPo.hdrMode.value_or(0) == 0 || photosPo.editTime.value_or(0) > 0 ||
        photosPo.movingPhotoEffectMode.value_or(0) > 0;
    this->FindRealLocalPath(assetData.fileInfo.filePath, assetData);
    assetData.needParseDuration = isInvalidDuration &&
        photosPo.subtype.value_or(0) == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
    assetData.cloudId = photosPo.cloudId.value_or("");
    return E_OK;
}

void CloudMediaDownloadService::UnlinkAsset(OnDownloadAssetData &assetData)
{
    int32_t ret = unlink(assetData.localPath.c_str());
    CHECK_AND_RETURN_LOG(
        ret != E_OK, "unlink %{public}s succeeded", MediaPathUtils::DesensitizePath(assetData.localPath).c_str());
    assetData.err = errno;  // err always -1, use errno.
    assetData.errorMsg = "unlink failed";
    MEDIA_WARN_LOG("unlink %{public}s failed", MediaPathUtils::DesensitizePath(assetData.localPath).c_str());
}

static bool IsLakeFile(const OnDownloadAssetData &assetData)
{
    return assetData.lakeInfo.fileSourceType == static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE) ||
           !assetData.lakeInfo.storagePath.empty();
}

int32_t CloudMediaDownloadService::SliceAssetFile(const std::string &originalFile, const std::string &path,
    const std::string &videoPath, const std::string &extraDataPath)
{
    MEDIA_INFO_LOG("SliceAssetFile");
    if (access(originalFile.c_str(), F_OK) != F_OK) {
        MEDIA_ERR_LOG("SliceAssetFile Not exist %{public}s", originalFile.c_str());
        return E_NO_SUCH_FILE;
    }
    std::string temp = originalFile + ".slicetemp";
    if (rename(originalFile.c_str(), temp.c_str()) == 0) {
        MEDIA_INFO_LOG("SliceAssetFile originalFile:%{public}s, path:%{public}s, videoPath:%{public}s, "
                       "extraDataPath:%{public}s, temp:%{public}s",
            originalFile.c_str(),
            path.c_str(),
            videoPath.c_str(),
            extraDataPath.c_str(),
            temp.c_str());
        if (MovingPhotoFileUtils::ConvertToMovingPhoto(temp, path, videoPath, extraDataPath) != 0) {
            MEDIA_INFO_LOG("SliceAssetFile convert to moving photo fail %{public}s", originalFile.c_str());
            if (unlink(temp.c_str()) != 0) {
                MEDIA_WARN_LOG("SliceAssetFile convert failed delete temp");
            }
            return E_NO_SUCH_FILE;
        }
        if (unlink(temp.c_str()) != 0) {
            MEDIA_WARN_LOG("SliceAssetFile convert success delete temp");
        }
    } else {
        MEDIA_ERR_LOG("SliceAssetFile rename failed path:%{public}s, to temp:%{public}s", path.c_str(), temp.c_str());
        return E_NO_SUCH_FILE;
    }
    return E_OK;
}

int32_t CloudMediaDownloadService::SliceAsset(OnDownloadAssetData &assetData, const PhotosPo &photo)
{
    if (assetData.needSliceRaw) { // the original files.
        std::string rawFilePath = MediaEditUtils::GetEditDataSourcePath(assetData.path);
        bool isLivePhoto = MovingPhotoFileUtils::IsLivePhoto(rawFilePath);
        if (isLivePhoto) {
            std::string sourceImage = CloudMediaSyncUtils::GetSourceMovingPhotoImagePath(assetData.path);
            std::string sourceVideo = CloudMediaSyncUtils::GetSourceMovingPhotoVideoPath(assetData.path);
            int32_t ret = SliceAssetFile(rawFilePath, sourceImage, sourceVideo, "");
            CHECK_AND_PRINT_LOG(ret == E_OK,
                "SliceRawFile Failed. rawFilePath: %{public}s, sourceImage: %{public}s, sourceVideo: %{public}s",
                rawFilePath.c_str(), sourceImage.c_str(), sourceVideo.c_str());
            CHECK_AND_EXECUTE(ret != E_OK, assetData.editedFileInfo = AssetFileNode(sourceImage, sourceVideo));
        } else {
            MEDIA_WARN_LOG("OnDownloadAsset need slice raw, but file is not live photo");
        }
    }
    int ret = E_OK;
    if (assetData.needSliceContent) { // the latest files.
        bool isGraffiti = CloudMediaSyncUtils::IsGraffiti(photo);
        // pattern: /storage/cloud/files/Photo/${bucketId}/${fileName}.${suffix}
        std::string videoPath = CloudMediaSyncUtils::GetMovingPhotoVideoPath(assetData.path);
        std::string extraDir = CloudMediaSyncUtils::GetMovingPhotoExtraDataDir(assetData.path);
        std::string extraDataPath = isGraffiti ? "" : CloudMediaSyncUtils::GetMovingPhotoExtraDataPath(assetData.path);
        if (!ForceCreateDirectory(extraDir)) {
            MEDIA_ERR_LOG("HandleAssetFile %{public}s error %{public}d", extraDir.c_str(), errno);
            return E_NO_SUCH_FILE;
        }
        ret = SliceAssetFile(assetData.localPath, assetData.localPath, videoPath, extraDataPath);
        if (ret == E_OK && assetData.needParseCover) {
            MEDIA_DEBUG_LOG("cover position is invalid, parse cover position from file");
            CoverPositionParser::GetInstance().AddTask(assetData.path, assetData.fileUri);
        }
        if (ret == E_OK && assetData.needParseDuration) {
            MEDIA_DEBUG_LOG("duration is invalid, parse duration from file");
            DurationParser::GetInstance().AddTask(assetData.path, assetData.fileUri);
        }
        CHECK_AND_EXECUTE(ret != E_OK, assetData.fileInfo = AssetFileNode(assetData.localPath, videoPath));
    }
    // for cloud enhancement composite photo
    CloudMediaSyncUtils::SyncDealWithCompositePhoto(assetData.path, photo.fileId.value_or(0));
    MEDIA_INFO_LOG("SliceAsset, assetData: %{public}s", assetData.ToString().c_str());
    return ret;
}

std::string CloudMediaDownloadService::GetDisplayName(const PhotosPo &photosPo)
{
    std::string photoDisplayName = "";
    if (photosPo.displayName.has_value()) {
        photoDisplayName = photosPo.displayName.value();
        MEDIA_INFO_LOG("CloudMediaDownloadService::GetDisplayName photoDisplayName=%{public}s",
                       photoDisplayName.c_str());
    } else {
        MEDIA_INFO_LOG("no CloudMediaDownloadService::GetDisplayName photoDisplayName");
    }
    return photoDisplayName;
}
 
int32_t CloudMediaDownloadService::GetFileId(const PhotosPo &photosPo)
{
    MEDIA_INFO_LOG("CloudMediaDownloadService::GetFileId start");
    int32_t photoFileId = 0;
    if (photosPo.displayName.has_value()) {
        photoFileId = photosPo.fileId.value();
        MEDIA_INFO_LOG("CloudMediaDownloadService::GetFileId photoFileId=%{public}d", photoFileId);
    } else {
        MEDIA_INFO_LOG("no CloudMediaDownloadService::GetFileId photoFileId");
    }
    return photoFileId;
}
 
void CloudMediaDownloadService::UpdateVideoMode(std::vector<PhotosPo> &photosPoVec)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "RdbStore is null!");
    std::vector<std::string> logFileIds;
    for (const auto &photosPo : photosPoVec) {
        int32_t mediaTypePhoto = photosPo.mediaType.value_or(0);
        if (mediaTypePhoto != static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO)) {
            MEDIA_INFO_LOG("photosPo is not video");
            continue;
        }
        int32_t fileId = GetFileId(photosPo);
        std::string queryVideoSql = "SELECT video_mode FROM Photos WHERE file_id = " + std::to_string(fileId);
        auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr, "RdbStore is null!");
        std::shared_ptr<NativeRdb::ResultSet> resultSet = rdbStore->QuerySql(queryVideoSql);
        CHECK_AND_RETURN_LOG(resultSet != nullptr, "resultSet is null");
        bool isValid = resultSet->GoToFirstRow() == NativeRdb::E_OK;
        CHECK_AND_EXECUTE(isValid, resultSet->Close());
        CHECK_AND_RETURN_LOG(isValid, "failed to get row");
        int32_t videoMode = GetInt32Val(PhotoColumn::PHOTO_VIDEO_MODE, resultSet);
        resultSet->Close();
        CHECK_AND_CONTINUE_INFO_LOG(videoMode == static_cast<int32_t>(VideoMode::DEFAULT), "photosPo has scannered");
        string logVideoPath = photosPo.data.value_or("");
        unique_ptr<Metadata> videoModeData = make_unique<Metadata>();
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
        string realPath = MediaFileAccessUtils::GetAssetRealPath(logVideoPath);
        string absVideoPath;
        if (!PathToRealPath(realPath, absVideoPath)) {
            MEDIA_ERR_LOG(
                "file is not real path, file path: %{public}s", MediaPathUtils::DesensitizePath(realPath).c_str());
            continue;
        }
        videoModeData->SetFilePath(realPath);
#else
        videoModeData->SetFilePath(logVideoPath);
#endif
        int32_t err = MetadataExtractor::ExtractAVMetadata(videoModeData);
        CHECK_AND_CONTINUE_INFO_LOG(err == E_OK, "Failed to extract metadata for photosPo: %{public}s",
            DfxUtils::GetSafePath(logVideoPath).c_str());
        int32_t videoModeUpdate = videoModeData->GetVideoMode();
        MEDIA_INFO_LOG("photosPo videoMode=%{public}d", videoModeUpdate);
        if (videoModeUpdate == static_cast<int32_t>(VideoMode::LOG_VIDEO)) {
            logFileIds.push_back(std::to_string(fileId));
        }
        auto ret = PhotoVideoModeOperation::BatchUpdatePhotosVideoMode(rdbStore, logFileIds);
        CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK, "Failed to UpdatePhotosVideoMode, ret: %{public}d", ret);
    }
}

void CloudMediaDownloadService::HandlePhoto(const ORM::PhotosPo &photo, OnDownloadAssetData &assetData)
{
    int32_t ret = SliceAsset(assetData, photo);
    if (ret != E_OK) {
        MEDIA_INFO_LOG(
            "HandlePhoto Failed to Slice %{public}s", MediaPathUtils::DesensitizePath(assetData.localPath).c_str());
        assetData.errorMsg = "Slice Moving File Failed";
        assetData.err = ret;
        return;
    }
    CloudMediaScanService::ScanResult scanResult;
    this->scanService_.ScanDownloadedFile(photo, scanResult);
    this->scanService_.ScanDownloadedFile(assetData.path, scanResult);
    ret = this->dao_.UpdateDownloadAsset(assetData, scanResult);
    CalEditDataSizeInHandlePhoto(photo);
    if (scanResult.scanSuccess) {
        CloudMediaScanService().UpdateAndNotifyShootingModeAlbumIfNeeded(scanResult);
    }

    if (ret != E_OK) {
        MEDIA_INFO_LOG(
            "Failed to Handle HandlePhoto %{public}s", MediaPathUtils::DesensitizePath(assetData.localPath).c_str());
        assetData.errorMsg = "UpdateDownloadAsset failed";
        assetData.err = ret;
        this->UnlinkAsset(assetData);
        return;
    }
    this->ResetAssetModifyTime(assetData);
    ret = FixDownloadAssetExifRotate(photo, scanResult);
    if (ret != E_OK) {
        MEDIA_INFO_LOG("HandlePhoto Failed to fix exif rotate %{public}s",
            MediaPathUtils::DesensitizePath(assetData.localPath).c_str());
        assetData.errorMsg = "Fix Exif Rotate Failed";
        assetData.err = ret;
        return;
    }
    CHECK_AND_RETURN_LOG(assetData.localPhotosPoOp.has_value(), "localPhotosPoOp has no value");
    PhotosPo photoInfo = assetData.localPhotosPoOp.value();
    std::string cloudPath = photoInfo.data.value_or("");
    CloudMediaSyncUtils::RemoveTransCodePath(cloudPath);
    // 子弹时间兜底转码文件不上云：下载资产时清理本地 3 份兜底文件
    CloudMediaSyncUtils::RemoveLivePhoto4dTranscodeFiles(cloudPath);
    ret = this->dao_.UpdateTransCodeInfo(assetData.path);
    if (ret != E_OK) {
        assetData.errorMsg = "[OnDownloadAsset] UpdateTransCodeInfo failed";
        assetData.err = ret;
        return;
    }
    MEDIA_INFO_LOG("[OnDownloadAsset] Delete transCode file Success!");
}
#ifdef MEDIALIBRARY_FEATURE_CLOUD_DOWNLOAD
void CloudMediaDownloadService::UpdateBatchDownloadTask(const ORM::PhotosPo &photo)
{
    int32_t fileId = photo.fileId.value_or(-1);
    CHECK_AND_RETURN(fileId != -1);
    MEDIA_INFO_LOG("Successfully download asset[%{public}d] by single task, need to handle batch task.", fileId);
    BackgroundCloudBatchSelectedFileProcessor::UpdateDBStatusInfoForSingleDownloadCompletely(fileId);
}
#endif
void CloudMediaDownloadService::CalEditDataSizeInHandlePhoto(const ORM::PhotosPo &photo)
{
    int32_t fileId = photo.fileId.value_or(0);
    int32_t ret = MediaLibraryPhotoOperations::CalSingleEditDataSize(to_string(fileId));
    if (ret != E_OK) {
        MEDIA_ERR_LOG("CalSingleEditDataSize failed for ID: %{public}d (ret code: %{public}d)", fileId, ret);
    }
}

int32_t CloudMediaDownloadService::FixDownloadAssetExifRotate(
    const ORM::PhotosPo &photo, const CloudMediaScanService::ScanResult &scanResult)
{
    CHECK_AND_RETURN_RET(
        scanResult.exifRotate != photo.exifRotate.value_or(0), CheckRegenerateThumbnail(photo, scanResult.exifRotate));

    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> photoRefresh =
        std::make_shared<AccurateRefresh::AssetAccurateRefresh>();
    CHECK_AND_RETURN_RET_LOG(
        photoRefresh != nullptr, E_RDB_STORE_NULL, "FixDownloadAssetExifRotate Failed to get rdbStore.");

    int32_t oldExifRotate = photo.exifRotate.value_or(0);
    int32_t fileId = photo.fileId.value_or(0);
    int32_t ret;
    MEDIA_INFO_LOG("Need FixDownloadAssetExifRotate, id:%{public}d, mediaType:%{public}d, oldExifRotate:%{public}d, "
                   "newExifRotate:%{public}d",
        fileId,
        scanResult.mediaType,
        oldExifRotate,
        scanResult.exifRotate);
    if (CloudMediaSyncUtils::CanUpdateExifRotateOnly(scanResult.mediaType, oldExifRotate, scanResult.exifRotate)) {
        ret = this->dao_.UpdateDownloadAssetExifRotateFix(
            photoRefresh, fileId, scanResult.exifRotate, DirtyTypes::TYPE_MDIRTY, false);
        CHECK_AND_RETURN_RET(ret == E_OK, ret);
        photoRefresh->Notify();
        return E_OK;
    }

    DirtyTypes dirtyType;
    if (scanResult.mediaType == static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE)) {
        dirtyType = DirtyTypes::TYPE_MDIRTY;
    } else {
        dirtyType = DirtyTypes::TYPE_FDIRTY;
    }
    ret = this->dao_.UpdateDownloadAssetExifRotateFix(photoRefresh, fileId, scanResult.exifRotate, dirtyType, true);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);

    auto thumbnailService = ThumbnailService::GetInstance();
    thumbnailService->DeleteThumbnailDirAndAstc(std::to_string(fileId),
        PhotoColumn::PHOTOS_TABLE,
        photo.data.value_or(""),
        std::to_string(photo.dateTaken.value_or(0)));
    photoRefresh->Notify();
    return thumbnailService->FixThumbnailExifRotateAfterDownloadAsset(std::to_string(fileId));
}

void CloudMediaDownloadService::ResetAssetModifyTime(OnDownloadAssetData &assetData)
{
    int32_t err = this->ResetAssetModifyTime(assetData.fileInfo, assetData.dateModified);
    CHECK_AND_RETURN_INFO_LOG(err != E_OK,
        "ResetAssetModifyTime succeed, fileInfo: %{public}s, dateModified: %{public}s",
        assetData.fileInfo.ToString().c_str(),
        std::to_string(assetData.dateModified).c_str());
    assetData.err = err;
    assetData.errorMsg = "Update ModifyTime failed";
    MEDIA_ERR_LOG("ResetAssetModifyTime failed, fileInfo: %{public}s, dateModified: %{public}s",
        assetData.fileInfo.ToString().c_str(),
        std::to_string(assetData.dateModified).c_str());
}

int32_t CloudMediaDownloadService::FindRealLocalPath(std::string &realPath, const OnDownloadAssetData &assetData)
{
    bool isValid = !assetData.localPath.empty();
    CHECK_AND_RETURN_RET(isValid, E_DATA);
    // pattern: /storage/media/local/files/Photo/${bucketId}/${fileName}.${suffix}
    realPath = assetData.localPath;
    bool isLakeFile = IsLakeFile(assetData);
    CHECK_AND_RETURN_RET(isLakeFile, E_OK);
    isValid = !assetData.lakeInfo.storagePath.empty();
    CHECK_AND_RETURN_RET_LOG(isValid, E_DATA, "lake file storage path is empty");
    realPath = assetData.lakeInfo.storagePath;
    return E_OK;
}

int32_t CloudMediaDownloadService::ResetAssetModifyTime(const AssetFileNode &fileNode, int64_t localMtimeInMsec)
{
    bool isValid = !fileNode.filePath.empty();
    CHECK_AND_RETURN_RET(isValid, E_DATA);
    int32_t ret = MediaFileUtils::UpdateModifyTimeInMsec(fileNode.filePath, localMtimeInMsec);
    bool isContinue = ret == E_OK && !fileNode.liveVideoPath.empty();
    CHECK_AND_RETURN_RET(isContinue, ret);
    return MediaFileUtils::UpdateModifyTimeInMsec(fileNode.liveVideoPath, localMtimeInMsec);
}

int32_t CloudMediaDownloadService::CheckRegenerateThumbnail(const ORM::PhotosPo &photo, const int32_t exifRotate)
{
    CHECK_AND_RETURN_RET(ExifRotateUtils::IsExifRotateWithFlip(exifRotate), E_OK);
    int32_t fileId = photo.fileId.value_or(0);
    MEDIA_INFO_LOG("Need regenerate thumbnail, id:%{public}d, exifRotate:%{public}d", fileId, exifRotate);
    auto thumbnailService = ThumbnailService::GetInstance();
    return thumbnailService->FixThumbnailExifRotateAfterDownloadAsset(std::to_string(fileId), false);
}

int32_t CloudMediaDownloadService::CleanAttachment(
    const std::vector<std::string> &cloudIdList, int64_t &attachmentSize)
{
    bool isValid = !cloudIdList.empty();
    CHECK_AND_RETURN_RET_LOG(isValid, E_ERR, "cloudId is empty");
    std::vector<PhotosPo> photoInfos;
    int32_t ret = this->commonDao_.QueryLocalByCloudId(cloudIdList, {}, photoInfos);
    isValid = !photoInfos.empty();
    CHECK_AND_RETURN_RET_LOG(isValid, E_RDB, "No query data. cloudId size: %{public}d",
                             static_cast<int32_t>(cloudIdList.size()));
    std::vector<PhotoAttachmentDto> attachmentPathList;
    ret = this->FindAttachments(photoInfos, attachmentPathList);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "FindAttachments Failed to clean, ret: %{public}d", ret);
    ret = this->CleanAttachments(attachmentPathList, attachmentSize);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CleanAttachments Failed to clean, ret: %{public}d", ret);
    return E_OK;
}

int32_t CloudMediaDownloadService::FindAttachments(
    const std::vector<PhotosPo> &photoInfos, std::vector<PhotoAttachmentDto> &attachmentList)
{
    for (const auto& photo : photoInfos) {
        int32_t fileId = photo.fileId.value_or(0);
        std::string cloudFilePath = photo.data.value_or("");
        int32_t position = photo.position.value_or(1);
        CHECK_AND_CONTINUE(
            fileId > 0 && !cloudFilePath.empty() && position != static_cast<int32_t>(PhotoPositionType::LOCAL));
        PhotoAttachmentDto attachmentDto;
        attachmentDto.fileId = fileId;
        attachmentDto.cloudPath = cloudFilePath;
        std::string metaPath;
        if (MovingPhotoFileUtils::IsMovingPhoto(photo.subtype.value_or(0), photo.movingPhotoEffectMode.value_or(0),
                                                photo.originalSubtype.value_or(0))) {
            MovingPhotoFileUtils::FindMovingPhotoAttachments(cloudFilePath, attachmentDto.attachments);
        } else {
            MediaFileUtils::FindNormalPhotoAttachments(cloudFilePath, attachmentDto.attachments);
        }
        int32_t ret = PhotoFileUtils::GetMetaPathFromOrignalPath(cloudFilePath, metaPath);
        if (ret == E_OK) {
            attachmentDto.attachments.emplace_back(metaPath);
        }
        CHECK_AND_CONTINUE(!attachmentDto.attachments.empty());
        attachmentList.emplace_back(attachmentDto);
    }
    return E_OK;
}

int32_t CloudMediaDownloadService::CleanAttachments(
    std::vector<PhotoAttachmentDto> &attachmentList, int64_t &attachmentSize)
{
    for (auto &attachmentDto : attachmentList) {
        int64_t allfileSize = 0;
        for (const auto &cloudPath : attachmentDto.attachments) {
            std::string localPath = MediaPathUtils::ConvertCloudPathToLocalPath(cloudPath);
            CHECK_AND_CONTINUE(MediaPureFileUtils::IsFileExists(localPath));
            size_t fileSize = 0;
            MediaFileUtils::GetFileSize(localPath, fileSize);
            CHECK_AND_CONTINUE(MediaFileUtils::DeleteFile(localPath));
            allfileSize += static_cast<int64_t>(fileSize);
            // should audit int log file.
            attachmentDto.deletedAttachments.emplace_back(localPath);
        }
        attachmentDto.attachmentSize = allfileSize;
        attachmentSize += allfileSize;
        MediaLibraryPhotoOperations::StoreThumbnailAndEditSize(std::to_string(attachmentDto.fileId),
                                                               attachmentDto.cloudPath);
        MEDIA_INFO_LOG("attachmentDto: %{public}s", attachmentDto.ToString().c_str());
    }
    return E_OK;
}

void CloudMediaDownloadService::NotifyCoverContentChange(const std::vector<std::string> &fileIds)
{
    CHECK_AND_RETURN_LOG(!fileIds.empty(), "fileIds is empty");
    AccurateRefresh::AlbumAccurateRefresh albumRefresh;
    albumRefresh.IsCoverContentChange(fileIds);
}

int32_t CloudMediaDownloadService::GetDownloadNumberOfLcd(int64_t &lcdNumber)
{
    constexpr int32_t QUERY_INTERVAL = 9;
    constexpr int32_t LCD_DECREMENT_VALUE = 200;
    constexpr int64_t CALL_TIME_INTERVAL = 30 * 60 * 1000;
    auto currentTime = MediaFileUtils::UTCTimeMilliSeconds();
    bool needQuery = false;
    if (lcdNumberCache_ <= LCD_DECREMENT_VALUE) {
        needQuery = true;
    } else if (queryCount_ >= QUERY_INTERVAL) {
        needQuery = true;
    } else if (lastCallTime_ > 0 && (currentTime - lastCallTime_) >= CALL_TIME_INTERVAL) {
        needQuery = true;
    }
    lastCallTime_ = currentTime;
    int32_t ret = E_ERR;
    if (needQuery) {
        queryCount_ = 0;
        ret = this->UpdateLcdNumberCache();
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "Failed to UpdateLcdNumberCache, ret: %{public}d", ret);
    } else {
        queryCount_++;
        lcdNumberCache_ = lcdNumberCache_ - LCD_DECREMENT_VALUE;
        if (lcdNumberCache_ <= 0) {
            ret = this->UpdateLcdNumberCache();
            CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "Failed to UpdateLcdNumberCache, ret: %{public}d", ret);
        }
    }
    MEDIA_INFO_LOG("queryCount_: %{public}d, lcdNumberCache_: %{public}" PRId64, queryCount_, lcdNumberCache_);
    CHECK_AND_EXECUTE(lcdNumberCache_ > 0, lcdNumberCache_ = 0);
    lcdNumber = lcdNumberCache_;
    return E_OK;
}

int32_t CloudMediaDownloadService::UpdateLcdNumberCache()
{
    int64_t lcdThresholdNumber = LcdAgingUtils::GetScaleThresholdOfLcd();
    CHECK_AND_RETURN_RET_LOG(lcdThresholdNumber > 0, E_ERR, "Failed to GetScaleThresholdOfLcd");

    int64_t lcdCurrentNumber = -1;
    int32_t ret = LcdAgingDao().GetCurrentNumberOfLcd(lcdCurrentNumber);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "Failed to GetCurrentNumberOfLcd, ret: %{public}d", ret);

    this->lcdNumberCache_ = lcdThresholdNumber - lcdCurrentNumber;
    MEDIA_INFO_LOG("query from db, lcdCurrentNumber: %{public}" PRId64 ", lcdThresholdNumber: %{public}" PRId64,
        lcdCurrentNumber, lcdThresholdNumber);
    return E_OK;
}

int32_t CloudMediaDownloadService::GetFullSyncDownloadInfo(std::map<std::string, int64_t> &flagsInfo)
{
    int32_t ret = E_OK;
    if (flagsInfo.empty() || flagsInfo.find(DOWNLOAD_LCD) != flagsInfo.end()) {
        bool isActiveLcdAging = LcdAgingManager::GetInstance().GetIsActiveLcdAging();
        int64_t lcdNumber = -1;
        if (isActiveLcdAging) {
            ret = GetDownloadNumberOfLcd(lcdNumber);
            CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "Failed to GetDownloadNumberOfLcd, ret: %{public}d", ret);
        } else {
            lcdNumberCache_ = 0;
            lcdNumber = LcdAgingUtils::GetScaleThresholdOfLcd();
        }
        flagsInfo[DOWNLOAD_LCD] = lcdNumber;
    }
    return ret;
}

/**
 * @param downloadedFileInfos: unordered_map, key=cloudId, value=downloadedFileInfo.
 */
int32_t CloudMediaDownloadService::OnDownloadAsset(
    const std::unordered_map<std::string, AdditionFileInfo> &downloadedFileInfos,
    std::vector<MediaOperateResultDto> &result)
{
    MEDIA_INFO_LOG("OnDownloadAsset (unified), size: %{public}zu", downloadedFileInfos.size());
    std::vector<PhotosPo> photosPoVec;
    std::vector<std::string> cloudIds;
    for (const auto& downloadedFileInfo : downloadedFileInfos) {
        cloudIds.push_back(downloadedFileInfo.first);
    }
    int32_t ret = this->dao_.QueryDownloadAssetByCloudIds(cloudIds, photosPoVec);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "QueryDownloadAssetByCloudIds failed, ret:%{public}d", ret);
    CHECK_AND_RETURN_RET_LOG(photosPoVec.size() == downloadedFileInfos.size(),
        E_CLOUDSYNC_INVAL_ARG,
        "QueryDownloadAssetByCloudIds failed, downloadedFileInfos size:%{public}zu, photosPoVec size:%{public}zu",
        downloadedFileInfos.size(),
        photosPoVec.size());
    UpdateVideoMode(photosPoVec);
    OnDownloadAssetData assetData;
    std::string cloudId;
    for (const auto &photosPo : photosPoVec) {
        cloudId = photosPo.cloudId.value_or("");
        assetData.localPhotosPoOp = photosPo;
        assetData.lakeInfo = CloudMediaSyncUtils::GetMapValue(downloadedFileInfos, cloudId);
        this->GetOnDownloadAssetData(photosPo, assetData);
        MEDIA_DEBUG_LOG("OnDownloadAsset, photosPo: %{public}s, assetData: %{public}s",
            photosPo.ToString().c_str(),
            assetData.ToString().c_str());
        HandlePhoto(photosPo, assetData);
#ifdef MEDIALIBRARY_FEATURE_CLOUD_DOWNLOAD
        UpdateBatchDownloadTask(photosPo);
#endif
        MediaOperateResultDto mediaResult;
        mediaResult.cloudId = cloudId;
        mediaResult.errorCode = assetData.err;
        mediaResult.errorMsg = assetData.errorMsg;
        result.emplace_back(mediaResult);
    }
    return E_OK;
}

void CloudMediaDownloadService::HandleDownloadThms(const std::unordered_map<std::string, int32_t> &downloadThumbnailMap)
{
    std::vector<std::string> cloudIds;
    for (const auto &pair : downloadThumbnailMap) {
        cloudIds.emplace_back(pair.first);
    }
    CHECK_AND_RETURN_LOG(!cloudIds.empty(), "cloudIds is empty");
    std::vector<std::string> queryColums = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::PHOTO_CLOUD_ID };
    std::vector<PhotosPo> photoInfoList;
    int32_t ret = this->commonDao_.QueryLocalByCloudId(cloudIds, queryColums, photoInfoList);
    CHECK_AND_RETURN_LOG(ret == E_OK, "QueryLocalByCloudId failed, ret: %{public}d", ret);
    std::vector<DownloadThumbInfo> downloadThumbInfos;
    std::vector<std::string> fileIds;
    for (const auto &photoInfo : photoInfoList) {
        DownloadThumbInfo downloadThumbInfo;
        CHECK_AND_CONTINUE(photoInfo.fileId.has_value());
        downloadThumbInfo.fileId = std::to_string(photoInfo.fileId.value());
        fileIds.emplace_back(downloadThumbInfo.fileId);
        downloadThumbInfo.path = photoInfo.data.value_or("");
        auto it = downloadThumbnailMap.find(photoInfo.cloudId.value_or(""));
        CHECK_AND_CONTINUE_ERR_LOG(it != downloadThumbnailMap.end(),
            "invalid cloudId: %{public}s", photoInfo.cloudId.value_or("").c_str());
        downloadThumbInfo.isDownloadLcd = (it->second == TYPE_LCD || it->second == TYPE_THM_AND_LCD);
        downloadThumbInfos.push_back(downloadThumbInfo);
    }

    NotifyCoverContentChange(fileIds);
    MediaLibraryPhotoOperations::StoreThumbnailInfoAsync(downloadThumbInfos);
}
}  // namespace OHOS::Media::CloudSync
// LCOV_EXCL_STOP