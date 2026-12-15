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

#define MLOG_TAG "Media_Service"

#include "media_assets_delete_service.h"

#include <uuid/uuid.h>
#include "media_log.h"
#include "medialibrary_type_const.h"
#include "medialibrary_db_const.h"
#include "medialibrary_album_fusion_utils.h"
#include "photos_po_writer.h"
#include "photo_file_operation.h"
#include "media_assets_service.h"
#include "media_assets_utils.h"
#include "medialibrary_asset_operations.h"
#include "lake_file_operations.h"
#include "dfx_utils.h"
#include "medialibrary_notify.h"
#include "medialibrary_photo_operations.h"
#include "thumbnail_service.h"
#include "medialibrary_transcode_data_aging_operation.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include "lake_file_operations.h"
#include "file_scan_utils.h"
#endif
#include "file_manager_asset_operations.h"
#include "media_library_error_code.h"

namespace OHOS::Media::Common {
int32_t MediaAssetsDeleteService::DeleteLocalAssets(const std::vector<std::string> &fileIds)
{
    std::unordered_map<std::string, std::string> unusedTargetUriMap;
    return this->DeleteLocalAssetsInternal(fileIds, unusedTargetUriMap);
}

int32_t MediaAssetsDeleteService::DeleteLocalAssetsAndGetUris(const std::vector<std::string> &fileIds,
    std::vector<AssetUriResult> &results)
{
    std::unordered_map<std::string, std::string> targetUriMap;
    int32_t ret = this->DeleteLocalAssetsInternal(fileIds, targetUriMap);
    bool isSuccess = ret >= 0;
    results.clear();
    results.reserve(fileIds.size());
    for (const auto &fileId : fileIds) {
        AssetUriResult result;
        result.originalFileId = fileId;
        result.resultUri = "";
        result.isSuccess = false;
        auto it = targetUriMap.find(fileId);
        if (isSuccess && it != targetUriMap.end() && !it->second.empty()) {
            result.resultUri = it->second;
            result.isSuccess = true;
        }
        results.emplace_back(std::move(result));
    }
    MEDIA_INFO_LOG("DeleteLocalAssetsAndGetUris completed, fileIds: %{public}zu, results: %{public}zu, "
        "ret: %{public}d, isSuccess: %{public}d", fileIds.size(), results.size(), ret, static_cast<int32_t>(isSuccess));
    return E_OK;
}

int32_t MediaAssetsDeleteService::DeleteLocalAssetsInternal(const std::vector<std::string> &fileIds,
    std::unordered_map<std::string, std::string> &targetUriMap)
{
    // Ensure the process is single-threaded.
    std::lock_guard<std::mutex> lock(this->deleteAssetsMutex_);
    // Find assets info.
    std::vector<PhotosPo> photosList;
    int32_t ret = this->mediaAssetsDao_.QueryAssets(fileIds, photosList);
    CHECK_AND_RETURN_RET_LOG(
        ret == E_OK, ret, "QueryAssets fail, ret: %{public}d, fileIds: %{public}zu", ret, fileIds.size());
    // Aggreate all the target fileIds.
    std::vector<std::string> targetFileIds;
    // Handle the LOCAL_AND_CLOUD assets, provide the LOCAL copy.
    ret = this->BatchCopyAndMoveLocalAssetToTrash(photosList, targetFileIds, targetUriMap);
    CHECK_AND_RETURN_RET_LOG(
        !targetFileIds.empty(), E_OK, "No need to handle, all are CLOUD. fileIds: %{public}zu", fileIds.size());
    // Move the assets to trash.
    ret = MediaAssetsService::GetInstance().TrashPhotos(targetFileIds);
    MEDIA_INFO_LOG("DeleteLocalAssetsInternal completed, ret: %{public}d, fileIds size: %{public}zu, "
        "photosList: %{public}zu, targetFileIds: %{public}zu", ret, fileIds.size(), photosList.size(),
        targetFileIds.size());
    return ret;
}

int32_t MediaAssetsDeleteService::BatchCopyAndMoveLocalAssetToTrash(const std::vector<PhotosPo> &photosList,
    std::vector<std::string> &targetFileIds, std::unordered_map<std::string, std::string> &targetUriMap)
{
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> photoRefresh =
        std::make_shared<AccurateRefresh::AssetAccurateRefresh>();
    CHECK_AND_RETURN_RET_LOG(
        photoRefresh != nullptr, E_RDB_STORE_NULL, "BatchCopyAndMoveLocalAssetToTrash Failed to get photoRefresh.");
    int32_t ret = E_OK;
    bool isValid = false;
    std::optional<PhotosPo> targetPhotoInfoOp;
    bool isCoverAsset = false;
    // Record the target uri of each original fileId, so that the result can be aligned with the input assets.
    auto appendTargetUri = [&targetFileIds, &targetUriMap](const PhotosPo &photoInfo, const std::string &targetUri) {
        targetFileIds.emplace_back(targetUri);
        targetUriMap[std::to_string(photoInfo.fileId.value_or(-1))] = targetUri;
    };
    for (const PhotosPo &photoInfo : photosList) {
        // Only process cover asset.
        isCoverAsset = photoInfo.burstCoverLevel.value_or(1) == 1;
        CHECK_AND_CONTINUE_INFO_LOG(isCoverAsset,
            "Skip member asset. fileId: %{public}d, position: %{public}d, cloudId: %{public}s, burstKey: %{public}s",
            photoInfo.fileId.value_or(-1),
            photoInfo.position.value_or(-1),
            photoInfo.cloudId.value_or("").c_str(),
            photoInfo.burstKey.value_or("").c_str());
        // Fdirty asset should move to trash directly.
        isValid = photoInfo.dirty.value_or(0) != static_cast<int32_t>(DirtyType::TYPE_FDIRTY);
        CHECK_AND_EXECUTE(isValid, appendTargetUri(photoInfo, photoInfo.BuildFileUri()));
        CHECK_AND_CONTINUE_INFO_LOG(isValid,
            "Delete directly. fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
            photoInfo.fileId.value_or(-1),
            photoInfo.position.value_or(-1),
            photoInfo.cloudId.value_or("").c_str());
        targetPhotoInfoOp.reset();
        // Only handle the LOCAL_AND_CLOUD assets.
        ret = this->DeleteLocalAssetSingle(photoInfo, targetPhotoInfoOp, photoRefresh);
        isValid = ret == E_OK && targetPhotoInfoOp.has_value();
        CHECK_AND_EXECUTE(!isValid, appendTargetUri(photoInfo, targetPhotoInfoOp.value().BuildFileUri()));
        // Handle the LOCAL assets, ignore the CLOUD assets.
        isValid = photoInfo.position.value_or(1) == static_cast<int32_t>(PhotoPositionType::LOCAL);
        CHECK_AND_EXECUTE(!isValid, appendTargetUri(photoInfo, photoInfo.BuildFileUri()));
    }
    photoRefresh->RefreshAlbumNoDateModified(static_cast<NotifyAlbumType>(
        NotifyAlbumType::SYS_ALBUM | NotifyAlbumType::USER_ALBUM | NotifyAlbumType::SOURCE_ALBUM));
    photoRefresh->Notify();
    return E_OK;
}

int32_t MediaAssetsDeleteService::CopyAndMoveFileManagerLocalAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    bool isValid = photoInfo.ShouldHandleAsFileManager();
    isValid = isValid && photoInfo.dateTrashed.value_or(0) == 0;
    CHECK_AND_RETURN_RET(isValid, E_INVALID_MODE);
    PhotosPo targetPhotoInfo;
    int32_t opRet = this->CreateLocalAssetWithFileManager(photoInfo, targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(opRet == E_OK, opRet, "CreateLocalAssetWithFileManager fail, ret: %{public}d", opRet);
    MEDIA_INFO_LOG("CopyAndMoveFileManagerLocalAssetToTrash completed, create asset ret: %{public}d, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, cloudId: %{public}s",
        opRet,
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    targetPhotoInfoOp = targetPhotoInfo;
    return E_OK;
}

int32_t MediaAssetsDeleteService::CopyAndMoveLocalAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    CHECK_AND_RETURN_RET_LOG(
        photoRefresh != nullptr, E_RDB_STORE_NULL, "CopyAndMoveLocalAssetToTrash Failed to get photoRefresh.");
    bool isValid = photoInfo.position.value_or(1) == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD);
    CHECK_AND_RETURN_RET_LOG(isValid,
        E_OK,
        "No need to handle, not LOCAL_AND_CLOUD. fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str());
    bool isLocalDirty = photoInfo.dirty.value_or(0) == static_cast<int32_t>(DirtyType::TYPE_FDIRTY);
    CHECK_AND_RETURN_RET_LOG(!isLocalDirty,
        E_OK,
        "Can not handle, file-modified. "
        "fileId: %{public}d, position: %{public}d, dirty: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.dirty.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    const std::vector<DeleteFuncHandle> deleteFuncs = {
        &MediaAssetsDeleteService::CopyAndMoveMediaLocalAssetToTrash,
        &MediaAssetsDeleteService::CopyAndMoveLakeLocalAssetToTrash,
        &MediaAssetsDeleteService::CopyAndMoveFileManagerLocalAssetToTrash,
    };
    int32_t ret = E_INVALID_MODE;
    for (auto deleteFunc : deleteFuncs) {  // Chain of responsibility.
        ret = (this->*(deleteFunc))(photoInfo, targetPhotoInfoOp, photoRefresh);
        CHECK_AND_BREAK(ret != E_OK);
    }
    MEDIA_INFO_LOG("CopyAndMoveLocalAssetToTrash completed, ret: %{public}d, "
        "fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
        ret,
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str());
    return ret;
}

int32_t MediaAssetsDeleteService::EraseCloudInfo(PhotosPo &photoInfo)
{
    photoInfo.cloudId.reset();
    photoInfo.dirty = static_cast<int32_t>(DirtyType::TYPE_NEW);
    photoInfo.position = static_cast<int32_t>(PhotoPositionType::LOCAL);
    photoInfo.cloudVersion.reset();
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetFileId(PhotosPo &photoInfo)
{
    photoInfo.fileId.reset();
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetVirtualPath(PhotosPo &photoInfo)
{
    // Photos.virtual_path is deprecated and not used any more.
    // Keep the null field value to avoid the unique constraint of (virtual_path).
    photoInfo.virtualPath.reset();
    return E_OK;
}

int32_t MediaAssetsDeleteService::SetDateTrashed(PhotosPo &photoInfo, int64_t dateTrashed)
{
    photoInfo.dateTrashed = dateTrashed;
    return E_OK;
}

int32_t MediaAssetsDeleteService::SetPosition(PhotosPo &photoInfo, int32_t position)
{
    photoInfo.position = position;
    return E_OK;
}

int32_t MediaAssetsDeleteService::SetFilePath(PhotosPo &photoInfo, const std::string &filePath)
{
    photoInfo.data = filePath;
    return E_OK;
}

int32_t MediaAssetsDeleteService::SetFileId(PhotosPo &photoInfo, const int32_t fileId)
{
    photoInfo.fileId = fileId;
    return E_OK;
}

int32_t MediaAssetsDeleteService::ClearCloudInfo(PhotosPo &photoInfo)
{
    photoInfo.cloudId.reset();
    photoInfo.dirty = static_cast<int32_t>(DirtyType::TYPE_NEW);
    photoInfo.position = static_cast<int32_t>(PhotoPositionType::LOCAL);
    // south_device_type will be set to SOUTH_DEVICE_NULL by default.
    photoInfo.cloudVersion.reset();
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetNullableFields(PhotosPo &photoInfo)
{
    bool conn = photoInfo.burstKey.has_value() && photoInfo.burstKey.value().empty();
    CHECK_AND_EXECUTE(!conn, photoInfo.burstKey.reset());
    conn = photoInfo.originalAssetCloudId.has_value() && photoInfo.originalAssetCloudId.value().empty();
    CHECK_AND_EXECUTE(!conn, photoInfo.originalAssetCloudId.reset());
    conn = photoInfo.relativePath.has_value() && photoInfo.relativePath.value().empty();
    CHECK_AND_EXECUTE(!conn, photoInfo.relativePath.reset());
    conn = photoInfo.latitude.has_value() && photoInfo.latitude.value() == 0;
    conn = conn && photoInfo.longitude.has_value() && photoInfo.longitude.value() == 0;
    CHECK_AND_EXECUTE(!conn, photoInfo.latitude.reset());
    CHECK_AND_EXECUTE(!conn, photoInfo.longitude.reset());
    conn = photoInfo.userComment.has_value() && photoInfo.userComment.value().empty();
    CHECK_AND_EXECUTE(!conn, photoInfo.userComment.reset());
    return E_OK;
}

int32_t MediaAssetsDeleteService::DeleteCloudAssets(const std::vector<std::string> &fileIds)
{
    // Ensure the process is single-threaded.
    std::lock_guard<std::mutex> lock(this->deleteAssetsMutex_);
    // Find assets info.
    std::vector<PhotosPo> photosList;
    int32_t ret = this->mediaAssetsDao_.QueryAssets(fileIds, photosList);
    CHECK_AND_RETURN_RET_LOG(
        ret == E_OK, ret, "QueryAssets fail, ret: %{public}d, fileIds: %{public}zu", ret, fileIds.size());
    // Aggreate all the target fileIds.
    std::vector<std::string> targetFileIds;
    // Handle the LOCAL_AND_CLOUD assets, provide the CLOUD copy.
    ret = this->BatchCopyAndMoveCloudAssetToTrash(photosList, targetFileIds);
    CHECK_AND_RETURN_RET_LOG(
        !targetFileIds.empty(), E_OK, "No need to handle, all are LOCAL. fileIds: %{public}zu", fileIds.size());
    // Move the assets to trash.
    ret = MediaAssetsService::GetInstance().TrashPhotos(targetFileIds);
    MEDIA_INFO_LOG("DeleteCloudAssets completed, ret: %{public}d, fileIds size: %{public}zu, "
                   "photosList: %{public}zu, targetFileIds: %{public}zu",
        ret,
        fileIds.size(),
        photosList.size(),
        targetFileIds.size());
    return E_OK;
}

int32_t MediaAssetsDeleteService::BatchCopyAndMoveCloudAssetToTrash(
    const std::vector<PhotosPo> &photosList, std::vector<std::string> &targetFileIds)
{
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> photoRefresh =
        std::make_shared<AccurateRefresh::AssetAccurateRefresh>();
    CHECK_AND_RETURN_RET_LOG(
        photoRefresh != nullptr, E_RDB_STORE_NULL, "BatchCopyAndMoveCloudAssetToTrash Failed to get photoRefresh.");
    int32_t ret = E_OK;
    bool isValid = false;
    std::optional<PhotosPo> targetPhotoInfoOp;
    bool isCoverAsset = false;
    for (const PhotosPo &photoInfo : photosList) {
        // Only process cover asset.
        isCoverAsset = photoInfo.burstCoverLevel.value_or(1) == 1;
        CHECK_AND_CONTINUE_INFO_LOG(isCoverAsset,
            "Skip member asset. fileId: %{public}d, position: %{public}d, cloudId: %{public}s, burstKey: %{public}s",
            photoInfo.fileId.value_or(-1),
            photoInfo.position.value_or(-1),
            photoInfo.cloudId.value_or("").c_str(),
            photoInfo.burstKey.value_or("").c_str());
        // Fdirty asset should move to trash directly.
        isValid = photoInfo.dirty.value_or(0) != static_cast<int32_t>(DirtyType::TYPE_FDIRTY);
        CHECK_AND_EXECUTE(isValid, targetFileIds.emplace_back(photoInfo.BuildFileUri()));
        CHECK_AND_CONTINUE_INFO_LOG(isValid,
            "Delete directly. fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
            photoInfo.fileId.value_or(-1),
            photoInfo.position.value_or(-1),
            photoInfo.cloudId.value_or("").c_str());
        targetPhotoInfoOp.reset();
        // Only handle the LOCAL_AND_CLOUD assets.
        ret = this->DeleteCloudAssetSingle(photoInfo, targetPhotoInfoOp, photoRefresh);
        isValid = ret == E_OK && targetPhotoInfoOp.has_value();
        CHECK_AND_EXECUTE(!isValid, targetFileIds.emplace_back(targetPhotoInfoOp.value().BuildFileUri()));
        // Handle the CLOUD assets, ignore the LOCAL assets.
        isValid = photoInfo.position.value_or(1) == static_cast<int32_t>(PhotoPositionType::CLOUD);
        CHECK_AND_EXECUTE(!isValid, targetFileIds.emplace_back(photoInfo.BuildFileUri()));
    }
    photoRefresh->RefreshAlbumNoDateModified(static_cast<NotifyAlbumType>(
        NotifyAlbumType::SYS_ALBUM | NotifyAlbumType::USER_ALBUM | NotifyAlbumType::SOURCE_ALBUM));
    photoRefresh->Notify();
    return E_OK;
}

int32_t MediaAssetsDeleteService::BuildTargetFilePath(const PhotosPo &photoInfo, std::string &targetPath)
{
    std::string storagePath = photoInfo.storagePath.value_or("");
    int32_t fileSourceType = photoInfo.fileSourceType.value_or(0);
    int32_t ret = E_OK;
    if (!storagePath.empty()) {
#ifdef MEDIALIBRARY_LAKE_SUPPORT
        if (fileSourceType == static_cast<int32_t>(FileSourceType::FILE_MANAGER)) {
            ret = this->BuildMediaFilePath(photoInfo, targetPath);
            return ret;
        }
        ret = this->BuildLakeFilePath(photoInfo, targetPath);
        return ret;
#endif
    }
    ret = this->BuildMediaFilePath(photoInfo, targetPath);
    return ret;
}

int32_t MediaAssetsDeleteService::CopyAndMoveCloudAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    CHECK_AND_RETURN_RET_LOG(
        photoRefresh != nullptr, E_RDB_STORE_NULL, "CopyAndMoveCloudAssetToTrash Failed to get photoRefresh.");
    bool isValid = photoInfo.position.value_or(1) == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD);
    CHECK_AND_RETURN_RET_WARN_LOG(isValid,
        E_OK,
        "No need to handle, not LOCAL_AND_CLOUD. fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str());
    bool isLocalDirty = photoInfo.dirty.value_or(0) == static_cast<int32_t>(DirtyType::TYPE_FDIRTY);
    CHECK_AND_RETURN_RET_LOG(!isLocalDirty,
        E_OK,
        "Can not handle, file-modified. "
        "fileId: %{public}d, position: %{public}d, dirty: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.dirty.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    // 1. Copy the CLOUD asset record from LOCAL_AND_CLOUD asset record, and move it into trash.
    const std::vector<DeleteFuncHandle> deleteFuncs = {
        &MediaAssetsDeleteService::CopyAndMoveMediaCloudAssetToTrash,
        &MediaAssetsDeleteService::CopyAndMoveLakeCloudAssetToTrash,
        &MediaAssetsDeleteService::CopyAndMoveFileManagerCloudAssetToTrash,
    };
    int32_t ret = E_INVALID_MODE;
    for (auto deleteFunc : deleteFuncs) {  // Chain of responsibility.
        ret = (this->*(deleteFunc))(photoInfo, targetPhotoInfoOp, photoRefresh);
        CHECK_AND_BREAK(ret != E_OK);
    }
    MEDIA_INFO_LOG("CopyAndMoveCloudAssetToTrash completed, ret: %{public}d, "
        "fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
        ret,
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str());
    return E_OK;
}

int32_t MediaAssetsDeleteService::CleanLocalFileAndCreateDentryFile(
    const PhotosPo &photoInfo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    FileManagement::CloudSync::DentryFileInfo dentryInfo;
    int32_t ret = this->GetDentryFileInfo(photoInfo, dentryInfo);
    std::vector<std::string> failCloudIdList;
    std::vector<FileManagement::CloudSync::DentryFileInfo> dentryInfoList = {dentryInfo};
    ret = FileManagement::CloudSync::CloudSyncManager::GetInstance().BatchDentryFileInsert(dentryInfoList,
                                                                                           failCloudIdList);
    MEDIA_INFO_LOG("BatchDentryFileInsert completed, "
                   "ret: %{public}d, fileId: %{public}d, cloudId: %{public}s, failSize: %{public}zu.",
        ret,
        photoInfo.fileId.value_or(-1),
        photoInfo.cloudId.value_or("").c_str(),
        failCloudIdList.size());
    // update position to cloud only.
    ret = this->mediaAssetsDao_.ResetPositionToCloudOnly(photoRefresh, photoInfo.fileId.value_or(-1));
    // clean transcode info
    if (photoInfo.attributes.find(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE) != photoInfo.attributes.end()) {
        MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(photoInfo.data.value_or(""),
            to_string(photoInfo.fileId.value_or(-1)), __func__);
    }
    // 子弹时间 4D 兜底为纯本地文件，本地清理转云时一并清理兜底视频并重置记录。
    // 4D 兜底与 HEIF 兜底互相独立，必须用 4D 的 exist_livephoto_4d_compatible_duplicate 判断，
    // 不能复用 HEIF 的 exist_compatible_duplicate；同时要求标志非 0，避免对无兜底资产做无效清理。
    auto livePhoto4dDupIt = photoInfo.attributes.find(PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE);
    if (livePhoto4dDupIt != photoInfo.attributes.end() && livePhoto4dDupIt->second != "0") {
        MediaLibraryAssetOperations::DeleteLivePhoto4dTranscodeInfo(photoInfo.data.value_or(""),
            photoInfo.fileId.value_or(-1), __func__);
    }
    MEDIA_INFO_LOG("ResetPositionToCloudOnly, "
                   "ret: %{public}d, fileId: %{public}d.",
        ret,
        photoInfo.fileId.value_or(-1));
    return ret;
}

// Copy the LOCAL asset record from LOCAL_AND_CLOUD asset record, and move it into trash.
int32_t MediaAssetsDeleteService::CreateLocalAssetWithFile(const PhotosPo &photoInfo, PhotosPo &targetPhotoInfo,
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    int32_t ret = this->CreateLocalTrashedPhotosPo(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateLocalTrashedPhotosPo fail, ret: %{public}d", ret);
    ret = this->MoveLocalAssetFile(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateLocalAssetFile fail, ret: %{public}d", ret);
    // Create the new asset record in the database.
    ret = this->CreateNewAssetInfoAndReturnFileId(targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateNewAssetInfoAndReturnFileId fail, ret: %{public}d", ret);
    this->MoveOrGenerateLocalThumbnail(photoInfo, targetPhotoInfo);
    return ret;
}

int32_t MediaAssetsDeleteService::CreateLocalTrashedPhotosPo(const PhotosPo &photoInfo, PhotosPo &targetPhotoInfo)
{
    std::string targetPath;
    int32_t ret = this->BuildTargetFilePath(photoInfo, targetPath);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    targetPhotoInfo = photoInfo;
    this->SetFilePath(targetPhotoInfo, targetPath);
    this->ResetFileId(targetPhotoInfo);
    this->ResetVirtualPath(targetPhotoInfo);
    this->SetDateTrashed(targetPhotoInfo, MediaFileUtils::UTCTimeMilliSeconds());
    this->ClearCloudInfo(targetPhotoInfo);
    this->ResetNullableFields(targetPhotoInfo);
    this->ResetFileSourceType(targetPhotoInfo);  // Set file_source_type to MEDIA (default).
    this->ResetSouthDeviceType(targetPhotoInfo);  // Reset south_device_type to default: SOUTH_DEVICE_NULL(0).
    this->ResetTransCode(targetPhotoInfo);
    if (photoInfo.ShouldHandleAsFileManager()) {
        this->ResetStoragePath(targetPhotoInfo);
    }
    return E_OK;
}

// Move the origianl files from the LOCAL_AND_CLOUD asset to the LOCAL asset.
int32_t MediaAssetsDeleteService::MoveLocalAssetFile(const PhotosPo &photoInfo, const PhotosPo &targetPhotoInfo)
{
    PhotoFileOperation fileOperation;
    // Use Move instead of Copy, risk: if move fail, the source file is still in use by other process.
    int32_t ret = fileOperation.MovePhoto(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "MovePhoto fail, ret: %{public}d", ret);
    MEDIA_INFO_LOG("MoveLocalAssetFile completed, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, auditLog: %{public}s",
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        fileOperation.GetAuditLog().c_str());
    return E_OK;
}

int32_t MediaAssetsDeleteService::CreateCloudTrashedPhotosPo(const PhotosPo &photoInfo, PhotosPo &targetPhotoInfo)
{
    std::string targetPath;
    int32_t ret = this->BuildTargetFilePath(photoInfo, targetPath);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    targetPhotoInfo = photoInfo;
    this->SetFilePath(targetPhotoInfo, targetPath);
    this->ResetFileId(targetPhotoInfo);
    this->ResetVirtualPath(targetPhotoInfo);
    this->SetDateTrashed(targetPhotoInfo, MediaFileUtils::UTCTimeMilliSeconds());
    this->SetPosition(targetPhotoInfo, static_cast<int32_t>(PhotoPositionType::CLOUD));
    this->ResetLocalAssetSize(targetPhotoInfo);  // Cloud-only asset, local_asset_size = 0.
    this->ResetNullableFields(targetPhotoInfo);
    // Scenario, Cloud pulled data, require targetPhotoInfo's dirty should be same as photoInfo.
    CHECK_AND_EXECUTE(this->isCloudPullData_, this->SetMdirty(targetPhotoInfo));
    this->ResetFileSourceType(targetPhotoInfo);  // Set file_source_type to MEDIA (default).
    this->ResetUniqueId(targetPhotoInfo);
    this->ResetTransCode(targetPhotoInfo);
    return E_OK;
}

int32_t MediaAssetsDeleteService::CreateCloudAssetThumbnail(const PhotosPo &photoInfo, const PhotosPo &targetPhotoInfo)
{
    // Copy the thumnbail files from the LOCAL_AND_CLOUD asset to the LOCAL asset.
    PhotoFileOperation fileOperation;
    int32_t ret = fileOperation.CopyThumbnail(photoInfo, targetPhotoInfo, false);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CopyThumbnail fail, ret: %{public}d", ret);
    MEDIA_INFO_LOG("CreateCloudAssetThumbnail completed, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, auditLog: %{public}s",
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        fileOperation.GetAuditLog().c_str());
    return E_OK;
}

int32_t MediaAssetsDeleteService::CreateCloudAssetEditData(const PhotosPo &photoInfo, const PhotosPo &targetPhotoInfo)
{
    PhotoFileOperation fileOperation;
    int32_t ret = fileOperation.CopyCloudAssetEditData(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CopyCloudAssetEditData fail, ret: %{public}d", ret);
    return E_OK;
}

int32_t MediaAssetsDeleteService::CreateCloudAssetWithDentryFile(const PhotosPo &photoInfo, PhotosPo &targetPhotoInfo,
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    int32_t ret = this->CreateCloudTrashedPhotosPo(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudTrashedPhotosPo fail, ret: %{public}d", ret);
    ret = this->CreateCloudAssetThumbnail(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudAssetThumbnail fail, ret: %{public}d", ret);
    ret = this->CreateCloudAssetEditData(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudAssetEditData fail, ret: %{public}d", ret);
    // Must Clean the cloud info of original asset firstly, to avoid duplicate cloud info in the database.
    // Clear cloud info of the LOCAL_AND_CLOUD asset record to LOCAL asset record (local only).
    ret = this->ResetPhotosToLocalOnly(photoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "ResetPhotosToLocalOnly fail, ret: %{public}d", ret);
    // Create the new asset record in the database.
    ret = this->CreateNewAssetInfoAndReturnFileId(targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateNewAssetInfoAndReturnFileId fail, ret: %{public}d", ret);
    ret = this->CleanLocalFileAndCreateDentryFile(targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CleanLocalFileAndCreateDentryFile fail, ret: %{public}d", ret);
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetPhotosToLocalOnly(
    const PhotosPo &photoInfo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    return this->mediaAssetsDao_.ClearCloudInfo(photoRefresh, photoInfo.fileId.value_or(-1));
}

int32_t MediaAssetsDeleteService::SetMdirty(PhotosPo &photoInfo)
{
    int32_t ret = E_OK;
    photoInfo.dirty = photoInfo.TryGetMdirty();
    return ret;
}

int32_t MediaAssetsDeleteService::ResetFileSourceType(PhotosPo &photoInfo)
{
    int32_t ret = E_OK;
    photoInfo.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA);
    return ret;
}

int32_t MediaAssetsDeleteService::MoveAssetFileOutOfLake(const PhotosPo &photoInfo)
{
    std::string lakePath = photoInfo.storagePath.value_or("");
    std::string mediaPath = photoInfo.data.value_or("");
    int32_t ret = LakeFileOperations::MoveLakeFile(lakePath, mediaPath);
    MEDIA_INFO_LOG(
        "MoveAssetFileOutOfLake. ret: %{public}d, storagePath: %{public}s, data: %{public}s, errno: %{public}d",
        ret,
        DfxUtils::GetSafePath(lakePath).c_str(),
        DfxUtils::GetSafePath(mediaPath).c_str(),
        errno);
    return ret;
}

int32_t MediaAssetsDeleteService::CreateNewAssetInfoAndReturnFileId(
    PhotosPo &photoInfo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    NativeRdb::ValuesBucket valuesBucket;
    this->GetValuesBucket(photoInfo, valuesBucket);
    int64_t targetFileId;
    int32_t ret = this->mediaAssetsDao_.CreateNewAsset(photoRefresh, targetFileId, valuesBucket);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateNewAssetInfoAndReturnFileId fail, ret: %{public}d", ret);
    this->SetFileId(photoInfo, static_cast<int32_t>(targetFileId));
    return E_OK;
}

// Copy the LOCAL asset record from LOCAL_AND_CLOUD asset record, and move it into trash.
int32_t MediaAssetsDeleteService::CreateLocalAssetWithLakeFile(const PhotosPo &photoInfo, PhotosPo &targetPhotoInfo,
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    int32_t ret = this->CreateLocalTrashedPhotosPo(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateLocalTrashedPhotosPo fail, ret: %{public}d", ret);
    // identify Media HO Lake asset, and move the original file from lake.
    ret = this->MoveAssetFileOutOfLake(photoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "MoveAssetFileOutOfLake fail, ret: %{public}d", ret);
    ret = this->MoveLocalAssetFile(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateLocalAssetFile fail, ret: %{public}d", ret);
    // Create the new asset record in the database.
    ret = this->CreateNewAssetInfoAndReturnFileId(targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateNewAssetInfoAndReturnFileId fail, ret: %{public}d", ret);
    this->MoveOrGenerateLocalThumbnail(photoInfo, targetPhotoInfo);
    return ret;
}

int32_t MediaAssetsDeleteService::CreateLocalAssetWithFileManager(const PhotosPo &photoInfo, PhotosPo &targetPhotoInfo,
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    int32_t ret = this->CreateLocalTrashedPhotosPo(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateLocalTrashedPhotosPo fail, ret: %{public}d", ret);

    // 原图更新为纯云资产，删除本地文件路径
    // Reset the storage position of the LOCAL_AND_CLOUD asset record to CLOUD asset record (cloud only).
    ret = this->mediaAssetsDao_.ResetFileManagerPositionToCloudOnly(photoRefresh,
        photoInfo.fileId.value_or(-1));
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "ResetFileManagerPositionToCloudOnly fail, ret: %{public}d", ret);

    ret = this->MoveLocalAssetFile(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "MoveLocalAssetFile fail, ret: %{public}d", ret);

    if (targetPhotoInfo.fileSourceType == FileSourceType::MEDIA && targetPhotoInfo.storagePath.value_or("") != "") {
        targetPhotoInfo.storagePath = "";
    }
    // Create the new asset record in the database.
    ret = this->CreateNewAssetInfoAndReturnFileId(targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateNewAssetInfoAndReturnFileId fail, ret: %{public}d", ret);
    this->MoveOrGenerateLocalThumbnail(photoInfo, targetPhotoInfo);
    return ret;
}

int32_t MediaAssetsDeleteService::CopyAndMoveMediaLocalAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    bool isValid = photoInfo.ShouldHandleAsMediaFile();
    isValid = isValid && photoInfo.dateTrashed.value_or(0) == 0;
    CHECK_AND_RETURN_RET(isValid, E_INVALID_MODE);
    PhotosPo targetPhotoInfo;
    int32_t opRet = this->CreateLocalAssetWithFile(photoInfo, targetPhotoInfo, photoRefresh);
    // Reset the storage position of the LOCAL_AND_CLOUD asset record to CLOUD asset record (cloud only).
    int32_t ret = this->CleanLocalFileAndCreateDentryFile(photoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CleanLocalFileAndCreateDentryFile fail, ret: %{public}d", ret);
    MEDIA_INFO_LOG("CopyAndMoveMediaLocalAssetToTrash completed, create asset ret: %{public}d, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, cloudId: %{public}s",
        opRet,
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    targetPhotoInfoOp = targetPhotoInfo;
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, ret, "watch is nullptr");
    watch->Notify(PhotoColumn::PHOTO_URI_PREFIX + to_string(photoInfo.fileId.value_or(0)), NotifyType::NOTIFY_UPDATE);
    return E_OK;
}

int32_t MediaAssetsDeleteService::CopyAndMoveLakeLocalAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    bool isValid = (!photoInfo.ShouldHandleAsMediaFile() && !photoInfo.ShouldHandleAsFileManager());
    isValid = isValid && photoInfo.dateTrashed.value_or(0) == 0;
    CHECK_AND_RETURN_RET(isValid, E_INVALID_MODE);
    // Reset the storage position of the LOCAL_AND_CLOUD asset record to CLOUD asset record (cloud only).
    int32_t ret = this->mediaAssetsDao_.ResetPositionToCloudOnly(photoRefresh, photoInfo.fileId.value_or(-1));
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "UpdatePosition fail, ret: %{public}d", ret);
    PhotosPo targetPhotoInfo;
    int32_t opRet = this->CreateLocalAssetWithLakeFile(photoInfo, targetPhotoInfo, photoRefresh);
    MEDIA_INFO_LOG("CopyAndMoveLakeLocalAssetToTrash completed, create asset ret: %{public}d, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, cloudId: %{public}s",
        opRet,
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    targetPhotoInfoOp = targetPhotoInfo;
    return E_OK;
}

int32_t MediaAssetsDeleteService::CreateCloudAssetWithoutDentryFile(const PhotosPo &photoInfo,
    PhotosPo &targetPhotoInfo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    int32_t ret = this->CreateCloudTrashedPhotosPo(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudTrashedPhotosPo fail, ret: %{public}d", ret);
    ret = this->CreateCloudAssetThumbnail(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudAssetThumbnail fail, ret: %{public}d", ret);
    ret = this->CreateCloudAssetEditData(photoInfo, targetPhotoInfo);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudAssetEditData fail, ret: %{public}d", ret);
    // Must Clean the cloud info of original asset firstly, to avoid duplicate cloud info in the database.
    // Clear cloud info of the LOCAL_AND_CLOUD asset record to LOCAL asset record (local only).
    ret = this->ResetPhotosToLocalOnly(photoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "ResetPhotosToLocalOnly fail, ret: %{public}d", ret);
    // Create the new asset record in the database.
    ret = this->CreateNewAssetInfoAndReturnFileId(targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateNewAssetInfoAndReturnFileId fail, ret: %{public}d", ret);
    // In this case, Only Media file need to create dentry file. (No need for Lake file).
    // The asset file in Lake does not move out of the Lake, and does not need to create a dentry file.
    // Otherwise, the original file in Lake will be removed and make the asset record invalid.
    return E_OK;
}

int32_t MediaAssetsDeleteService::CopyAndMoveMediaCloudAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    bool isValid = photoInfo.ShouldHandleAsMediaFile();
    isValid = isValid && photoInfo.dateTrashed.value_or(0) == 0;
    CHECK_AND_RETURN_RET(isValid, E_INVALID_MODE);
    PhotosPo targetPhotoInfo;
    int32_t ret = this->CreateCloudAssetWithDentryFile(photoInfo, targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudAssetWithDentryFile fail, ret: %{public}d", ret);
    MEDIA_INFO_LOG("CopyAndMoveMediaCloudAssetToTrash completed, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    targetPhotoInfoOp = targetPhotoInfo;
    return E_OK;
}

int32_t MediaAssetsDeleteService::CopyAndMoveLakeCloudAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    bool isValid = (!photoInfo.ShouldHandleAsMediaFile() && !photoInfo.ShouldHandleAsFileManager());
    isValid = isValid && photoInfo.dateTrashed.value_or(0) == 0;
    CHECK_AND_RETURN_RET(isValid, E_INVALID_MODE);
    PhotosPo targetPhotoInfo;
    int32_t ret = this->CreateCloudAssetWithoutDentryFile(photoInfo, targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudAssetWithoutDentryFile fail, ret: %{public}d", ret);
    MEDIA_INFO_LOG("CopyAndMoveLakeCloudAssetToTrash completed, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    targetPhotoInfoOp = targetPhotoInfo;
    return E_OK;
}

int32_t MediaAssetsDeleteService::CopyAndMoveFileManagerCloudAssetToTrash(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    bool isValid = photoInfo.ShouldHandleAsFileManager();
    isValid = isValid && photoInfo.dateTrashed.value_or(0) == 0;
    CHECK_AND_RETURN_RET(isValid, E_INVALID_MODE);
    PhotosPo targetPhotoInfo;
    int32_t ret = this->CreateCloudAssetWithDentryFile(photoInfo, targetPhotoInfo, photoRefresh);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "CreateCloudAssetWithDentryFile fail, ret: %{public}d", ret);
    MEDIA_INFO_LOG("CopyAndMoveFileManagerCloudAssetToTrash completed, "
                   "sourceFileId: %{public}d, targetFileId: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        photoInfo.cloudId.value_or("").c_str());
    targetPhotoInfoOp = targetPhotoInfo;
    return E_OK;
}

int32_t MediaAssetsDeleteService::BuildMediaFilePath(const PhotosPo &photoInfo, std::string &targetPath)
{
    // check arguements
    std::string displayName = photoInfo.displayName.value_or("");
    int32_t mediaType = photoInfo.mediaType.value_or(0);
    CHECK_AND_RETURN_RET_LOG(!displayName.empty(), E_FILE_NAME_INVALID, "displayName is empty");
    MediaLibraryAlbumFusionUtils::BuildTargetFilePath(targetPath, displayName, mediaType);
    CHECK_AND_RETURN_RET_LOG(!targetPath.empty(),
        E_FILE_NAME_INVALID,
        "Build target path fail, photoInfo: %{public}s",
        photoInfo.ToString().c_str());
    return E_OK;
}

#ifdef MEDIALIBRARY_LAKE_SUPPORT
int32_t MediaAssetsDeleteService::BuildLakeFilePath(const PhotosPo &photoInfo, std::string &targetPath)
{
    // check arguements
    std::string displayName = photoInfo.displayName.value_or("");
    int32_t mediaType = photoInfo.mediaType.value_or(0);
    CHECK_AND_RETURN_RET_LOG(!displayName.empty(), E_FILE_NAME_INVALID, "displayName is empty");
    return FileScanUtils::BuildLakeFilePath(displayName, mediaType, targetPath);
}
#endif

int32_t MediaAssetsDeleteService::GetValuesBucket(const PhotosPo &photoInfo, NativeRdb::ValuesBucket &valuesBucket)
{
    PhotosPo tempPhotoInfo = photoInfo;
    PhotosPoWriter writer = PhotosPoWriter(tempPhotoInfo);
    std::unordered_map<std::string, std::string> valueBucketMap = writer.ToMap(false);
    std::stringstream ss;
    const std::vector<SetValHandle> setValFuncs = {
        &MediaAssetsDeleteService::SetValue,
        &MediaAssetsDeleteService::SetNull4EmptyColumn,
        &MediaAssetsDeleteService::SetNull4MissColumn,
    };
    int32_t ret = E_OK;
    int32_t index = 1;
    for (auto setValFunc : setValFuncs) {  // Loop to set value.
        ret = (this->*setValFunc)(valuesBucket, valueBucketMap, ss);
        ss << "fun: " << index++ << ", ret: " << ret << ", ";
    }
    MEDIA_DEBUG_LOG("GetValuesBucket, %{public}s", ss.str().c_str());
    return E_OK;
}

int32_t MediaAssetsDeleteService::SetValue(NativeRdb::ValuesBucket &valuesBucket,
    const std::unordered_map<std::string, std::string> &valueBucketMap, std::stringstream &ss)
{
    for (const auto &pair : valueBucketMap) {
        valuesBucket.Put(pair.first, pair.second);
        ss << pair.first << " : " << pair.second << ", ";
    }
    return E_OK;
}

int32_t MediaAssetsDeleteService::SetNull4EmptyColumn(NativeRdb::ValuesBucket &valuesBucket,
    const std::unordered_map<std::string, std::string> &valueBucketMap, std::stringstream &ss)
{
    std::vector<std::string> nullableColumns = {
        PhotoColumn::PHOTO_STORAGE_PATH,
        MediaColumn::MEDIA_DEVICE_NAME,
        PhotoColumn::PHOTO_USER_COMMENT,
    };
    bool isValid = false;
    for (const auto &columnName : nullableColumns) {
        auto it = valueBucketMap.find(columnName);
        isValid = it != valueBucketMap.end();
        isValid = isValid && it->second.empty();
        CHECK_AND_CONTINUE(isValid);  // Continue set NULL if empty.
        valuesBucket.Delete(columnName);
        valuesBucket.PutNull(columnName);
        ss << columnName << ": reset to null, ";
    }
    return E_OK;
}

int32_t MediaAssetsDeleteService::SetNull4MissColumn(NativeRdb::ValuesBucket &valuesBucket,
    const std::unordered_map<std::string, std::string> &valueBucketMap, std::stringstream &ss)
{
    std::set<std::string> nullableColumns = {
        PhotoColumn::PHOTO_LATITUDE,
        PhotoColumn::PHOTO_LONGITUDE,
    };
    bool isValid = false;
    for (const auto &columnName : nullableColumns) {
        isValid = valueBucketMap.find(columnName) == valueBucketMap.end();
        CHECK_AND_CONTINUE(isValid);  // Continue set NULL if not exist
        valuesBucket.PutNull(columnName);
        ss << columnName << ": null, ";
    }
    return E_OK;
}

int32_t MediaAssetsDeleteService::FindBurstAssetsAndResetBurstKey(
    const std::string &originalBurstKey, std::optional<PhotosPo> &coverAsset, std::vector<PhotosPo> &burstAssets)
{
    int32_t ret = this->mediaAssetsDao_.FindAssetsByBurstKey(originalBurstKey, burstAssets);
    bool isValid = ret == E_OK && !burstAssets.empty();
    CHECK_AND_RETURN_RET(isValid, E_INVALID_VALUES);
    // Generate new burst_key.
    const std::string newBurstKey = GenerateUuid();
    std::for_each(burstAssets.begin(), burstAssets.end(), [&](auto &element) { element.burstKey = newBurstKey; });
    auto it = std::find_if(burstAssets.begin(), burstAssets.end(), [](const PhotosPo &element) {
        return element.burstCoverLevel.value_or(static_cast<int32_t>(BurstCoverLevelType::COVER)) ==
            static_cast<int32_t>(BurstCoverLevelType::COVER);
    });
    CHECK_AND_EXECUTE(it == burstAssets.end(), coverAsset = *it);
    return E_OK;
}

/**
 * Caller should distinguish following scenario:
 * Scenario 1, Should handle as Burst Assets.
 *   Check: E_OK & !burstAssets.empty()
 * Scenario 2, Continuous to handle by responsibility-chain.
 */
int32_t MediaAssetsDeleteService::CheckAndFindBurstAssets(
    const PhotosPo &photoInfo, std::optional<PhotosPo> &coverAssetOp, std::vector<PhotosPo> &burstAssets)
{
    bool isValid = photoInfo.dateTrashed.value_or(0) == 0;
    const std::string originalBurstKey = photoInfo.burstKey.value_or("");
    const int32_t subType = photoInfo.subtype.value_or(static_cast<int32_t>(PhotoSubType::DEFAULT));
    isValid = isValid && !originalBurstKey.empty() && subType == static_cast<int32_t>(PhotoSubType::BURST);
    CHECK_AND_RETURN_RET(isValid, E_INVALID_MODE);
    // Find burst assets by burst_key.
    return this->FindBurstAssetsAndResetBurstKey(originalBurstKey, coverAssetOp, burstAssets);
}

int32_t MediaAssetsDeleteService::DeleteLocalAssetSingle(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    CHECK_AND_RETURN_RET_LOG(
        photoRefresh != nullptr, E_RDB_STORE_NULL, "Failed to get photoRefresh.");
    bool isValid = photoInfo.position.value_or(1) == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD);
    CHECK_AND_RETURN_RET_WARN_LOG(isValid,
        E_OK,
        "No need to handle, not LOCAL_AND_CLOUD. fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str());
    const std::vector<DeleteFuncHandle> deleteFuncs = {
        &MediaAssetsDeleteService::DeleteLocalBurstAssets,
        &MediaAssetsDeleteService::CopyAndMoveLocalAssetToTrash,
    };
    int32_t ret = E_INVALID_MODE;
    for (auto deleteFunc : deleteFuncs) {  // Chain of responsibility.
        ret = (this->*(deleteFunc))(photoInfo, targetPhotoInfoOp, photoRefresh);
        CHECK_AND_BREAK(ret != E_OK);
    }
    StoreThumbnailAndEditSizeConfig config;
    config.sourceUpdateType = EditAndAttachmentUpdateType::EDIT_ONLY;
    this->StoreThumbnailAndEditSize(photoInfo, targetPhotoInfoOp, config);
    return E_OK;
}

/**
 * The group (same burstKey) of photoInfo will be deleteLocal into trash.
 * @param photoInfo deleteLocal for this object.
 * @param targetPhotoInfoOp the new local trashed object of photoInfo.
 */
int32_t MediaAssetsDeleteService::DeleteLocalBurstAssets(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    std::optional<PhotosPo> coverAssetOp;
    std::vector<PhotosPo> burstAssets;
    int32_t ret = this->CheckAndFindBurstAssets(photoInfo, coverAssetOp, burstAssets);
    CHECK_AND_RETURN_RET(ret == E_OK, ret); // Not burst assets, continuous in responsibility-chain.
    const bool hasCoverAsset = coverAssetOp.has_value();
    const int32_t coverPosition = hasCoverAsset ? coverAssetOp.value().position.value_or(1) : 1;
    const int32_t coverFileId = hasCoverAsset ? coverAssetOp.value().fileId.value_or(0) : 0;
    const std::string coverCloudId = hasCoverAsset ? coverAssetOp.value().cloudId.value_or("") : "";
    bool isValid = hasCoverAsset;
    isValid = isValid && coverPosition == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD);
    CHECK_AND_RETURN_RET_WARN_LOG(isValid,
        E_OK, // end of responsibility-chain.
        "No need to handle, cover is not LOCAL_AND_CLOUD. "
        "fileId: %{public}d, position: %{public}d, cloudId: %{public}s, burstKey: %{public}s, "
        "hasCoverAsset: %{public}d, coverPosition: %{public}d, coverFileId: %{public}d, coverCloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str(),
        photoInfo.burstKey.value_or("").c_str(),
        hasCoverAsset, coverPosition, coverFileId, coverCloudId.c_str());
    std::optional<PhotosPo> tempPhotoInfoOp;
    int32_t opCount = 0;
    bool isCurrAsset = false;
    for (const auto &element : burstAssets) {
        ret = this->CopyAndMoveLocalAssetToTrash(element, tempPhotoInfoOp, photoRefresh);
        isValid = (ret == E_OK) && tempPhotoInfoOp.has_value();
        CHECK_AND_EXECUTE(!isValid, opCount++);
        isCurrAsset = photoInfo.fileId.value_or(0) == element.fileId.value_or(0);
        CHECK_AND_EXECUTE(!(isValid && isCurrAsset), targetPhotoInfoOp = tempPhotoInfoOp); // new asset.
    }
    const bool hasNewAsset = targetPhotoInfoOp.has_value();
    const int32_t targetFileId = hasNewAsset ? targetPhotoInfoOp.value().fileId.value_or(0) : 0;
    const std::string targetBurstKey = hasNewAsset ? targetPhotoInfoOp.value().burstKey.value_or("") : "";
    MEDIA_INFO_LOG(
        "DeleteLocalBurstAssets completed, "
        "fileId: %{public}d, cloudId: %{public}s, level: %{public}d, burstKey: %{public}s, group-size: %{public}zu, "
        "hasNewAsset: %{public}d, targetFileId: %{public}d, targetBurstKey: %{public}s, opCount: %{public}d",
        photoInfo.fileId.value_or(-1),
        photoInfo.cloudId.value_or("").c_str(),
        photoInfo.burstCoverLevel.value_or(1),
        photoInfo.burstKey.value_or("").c_str(),
        burstAssets.size(),
        hasNewAsset, targetFileId, targetBurstKey.c_str(), opCount);
    return E_OK; // end of responsibility-chain.
}

int32_t MediaAssetsDeleteService::DeleteCloudBurstAssets(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    std::optional<PhotosPo> coverAssetOp;
    std::vector<PhotosPo> burstAssets;
    int32_t ret = this->CheckAndFindBurstAssets(photoInfo, coverAssetOp, burstAssets);
    CHECK_AND_RETURN_RET(ret == E_OK, ret); // Not burst assets, continuous in responsibility-chain.
    const bool hasCoverAsset = coverAssetOp.has_value();
    const int32_t coverPosition = hasCoverAsset ? coverAssetOp.value().position.value_or(1) : 1;
    const int32_t coverFileId = hasCoverAsset ? coverAssetOp.value().fileId.value_or(0) : 0;
    const std::string coverCloudId = hasCoverAsset ? coverAssetOp.value().cloudId.value_or("") : "";
    bool isValid = hasCoverAsset;
    isValid = isValid && coverPosition == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD);
    CHECK_AND_RETURN_RET_WARN_LOG(isValid,
        E_OK, // end of responsibility-chain.
        "No need to handle, cover is not LOCAL_AND_CLOUD. "
        "fileId: %{public}d, position: %{public}d, cloudId: %{public}s, burstKey: %{public}s, "
        "hasCoverAsset: %{public}d, coverPosition: %{public}d, coverFileId: %{public}d, coverCloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str(),
        photoInfo.burstKey.value_or("").c_str(),
        hasCoverAsset, coverPosition, coverFileId, coverCloudId.c_str());
    std::optional<PhotosPo> tempPhotoInfoOp;
    int32_t opCount = 0;
    bool isCurrAsset = false;
    for (const auto &element : burstAssets) {
        ret = this->CopyAndMoveCloudAssetToTrash(element, tempPhotoInfoOp, photoRefresh);
        isValid = (ret == E_OK) && tempPhotoInfoOp.has_value();
        CHECK_AND_EXECUTE(!isValid, opCount++);
        isCurrAsset = photoInfo.fileId.value_or(0) == element.fileId.value_or(0);
        CHECK_AND_EXECUTE(!(isValid && isCurrAsset), targetPhotoInfoOp = tempPhotoInfoOp); // new asset.
    }
    const bool hasNewAsset = targetPhotoInfoOp.has_value();
    const int32_t targetFileId = hasNewAsset ? targetPhotoInfoOp.value().fileId.value_or(0) : 0;
    const std::string targetBurstKey = hasNewAsset ? targetPhotoInfoOp.value().burstKey.value_or("") : "";
    MEDIA_INFO_LOG(
        "DeleteCloudBurstAssets completed, "
        "fileId: %{public}d, cloudId: %{public}s, level: %{public}d, burstKey: %{public}s, group-size: %{public}zu, "
        "hasNewAsset: %{public}d, targetFileId: %{public}d, targetBurstKey: %{public}s, opCount: %{public}d",
        photoInfo.fileId.value_or(-1),
        photoInfo.cloudId.value_or("").c_str(),
        photoInfo.burstCoverLevel.value_or(1),
        photoInfo.burstKey.value_or("").c_str(),
        burstAssets.size(),
        hasNewAsset, targetFileId, targetBurstKey.c_str(), opCount);
    return E_OK; // end of responsibility-chain.
}

int32_t MediaAssetsDeleteService::DeleteCloudAssetSingle(const PhotosPo &photoInfo,
    std::optional<PhotosPo> &targetPhotoInfoOp, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh)
{
    CHECK_AND_RETURN_RET_LOG(
        photoRefresh != nullptr, E_RDB_STORE_NULL, "Failed to get photoRefresh.");
    bool isValid = photoInfo.position.value_or(1) == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD);
    CHECK_AND_RETURN_RET_WARN_LOG(isValid,
        E_OK,
        "No need to handle, not LOCAL_AND_CLOUD. fileId: %{public}d, position: %{public}d, cloudId: %{public}s",
        photoInfo.fileId.value_or(-1),
        photoInfo.position.value_or(-1),
        photoInfo.cloudId.value_or("").c_str());
    const std::vector<DeleteFuncHandle> deleteFuncs = {
        &MediaAssetsDeleteService::DeleteCloudBurstAssets,
        &MediaAssetsDeleteService::CopyAndMoveCloudAssetToTrash,
    };
    int32_t ret = E_INVALID_MODE;
    for (auto deleteFunc : deleteFuncs) {  // Chain of responsibility.
        ret = (this->*(deleteFunc))(photoInfo, targetPhotoInfoOp, photoRefresh);
        CHECK_AND_BREAK(ret != E_OK);
    }
    StoreThumbnailAndEditSizeConfig config;
    config.targetUpdateType = EditAndAttachmentUpdateType::EDIT_ONLY;
    this->StoreThumbnailAndEditSize(photoInfo, targetPhotoInfoOp, config);
    return E_OK;
}

int32_t MediaAssetsDeleteService::StoreThumbnailAndEditSize(
    const PhotosPo &photoInfo, const std::optional<PhotosPo> &targetPhotoInfoOp,
    const StoreThumbnailAndEditSizeConfig &config)
{
    bool isValid = targetPhotoInfoOp.has_value();
    CHECK_AND_RETURN_RET(isValid, E_OK);
    PhotosPo targetPhotoInfo = targetPhotoInfoOp.value();
    this->StoreThumbnailAndEditSize(photoInfo, config.sourceUpdateType);
    this->StoreThumbnailAndEditSize(targetPhotoInfo, config.targetUpdateType);
    return E_OK;
}

int32_t MediaAssetsDeleteService::StoreThumbnailAndEditSize(const PhotosPo &photoInfo,
    EditAndAttachmentUpdateType updateType)
{
    int32_t fileId = photoInfo.fileId.value_or(0);
    std::string data = photoInfo.data.value_or("");
    bool isValid = fileId > 0 && !data.empty();
    CHECK_AND_RETURN_RET(isValid, E_INVALID_VALUES);
    MediaLibraryPhotoOperations::StoreThumbnailAndEditSize(std::to_string(fileId), data, updateType);
    return E_OK;
}

int32_t MediaAssetsDeleteService::GenerateThumbnail(const PhotosPo &targetPhotosPo)
{
    CHECK_AND_RETURN_RET_LOG(targetPhotosPo.fileId.has_value(), E_INVALID_ARGUMENTS, "target fileId is invalid.");
    int32_t fileId = targetPhotosPo.fileId.value_or(0);
    std::string displayName = targetPhotosPo.displayName.value_or("");
    std::string path = targetPhotosPo.data.value_or("");
    int64_t dateTaken = targetPhotosPo.dateTaken.value_or(0);
    int64_t dateModified = targetPhotosPo.dateModified.value_or(0);
    std::string uri = PhotoColumn::PHOTO_URI_PREFIX + to_string(fileId) + MediaFileUtils::GetExtraUri(displayName, path)
        + "?api_version=10&date_modified=" + to_string(dateModified) + "&date_taken=" + to_string(dateTaken);
    CHECK_AND_RETURN_RET_LOG(ThumbnailService::GetInstance() != nullptr, E_ERR, "thumbnailService instance is nullptr");
    return ThumbnailService::GetInstance()->CreateThumbnailFileScaned(uri, path, false);
}

int32_t MediaAssetsDeleteService::MoveOrGenerateLocalThumbnail(const PhotosPo &photoInfo,
    const PhotosPo &targetPhotoInfo)
{
    PhotoFileOperation fileOperation;
    // Copy the local thumbnail files from the LOCAL_AND_CLOUD asset to the LOCAL asset.
    int32_t ret = fileOperation.CopyLocalThumbnail(photoInfo, targetPhotoInfo);
    MEDIA_INFO_LOG("CopyLocalThumbnail completed, "
                   "ret: %{public}d, sourceFileId: %{public}d, targetFileId: %{public}d, auditLog: %{public}s",
        ret,
        photoInfo.fileId.value_or(0),
        targetPhotoInfo.fileId.value_or(0),
        fileOperation.GetAuditLog().c_str());
    CHECK_AND_RETURN_RET(ret != E_OK, E_OK);
    // Generate thumbnail with local file.
    return this->GenerateThumbnail(targetPhotoInfo);
}

int32_t MediaAssetsDeleteService::ResetSouthDeviceType(PhotosPo &photoInfo)
{
    photoInfo.southDeviceType.reset();
    return E_OK;
}

std::string MediaAssetsDeleteService::GenerateUuid()
{
    const int32_t UUID_STR_LENGTH = 37;

    uuid_t uuid;
    uuid_generate(uuid);
    char str[UUID_STR_LENGTH] = {};
    uuid_unparse(uuid, str);
    return str;
}

int32_t MediaAssetsDeleteService::GetDentryFileInfo(
    const PhotosPo &photoInfo, FileManagement::CloudSync::DentryFileInfo &dentryInfo) const
{
    const std::string DENTRY_INFO_ORIGIN = "CONTENT";
    dentryInfo.cloudId = photoInfo.cloudId.value_or("");
    dentryInfo.modifiedTime = photoInfo.dateModified.value_or(0);
    dentryInfo.fileType = DENTRY_INFO_ORIGIN;
    dentryInfo.size = photoInfo.size.value_or(0);
    dentryInfo.path = photoInfo.data.value_or("");
    dentryInfo.fileName = photoInfo.displayName.value_or("");
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetUniqueId(PhotosPo &photoInfo)
{
    photoInfo.uniqueId.emplace("-1");
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetTransCode(PhotosPo &photoInfo)
{
    // 如果 photoInfo.attributes 哈希表包含以下 Key值，则删除该 key-value
    if (photoInfo.attributes.find(PhotoColumn::PHOTO_TRANSCODE_TIME) != photoInfo.attributes.end()) {
        photoInfo.attributes.erase(PhotoColumn::PHOTO_TRANSCODE_TIME);
    }
    if (photoInfo.attributes.find(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE) != photoInfo.attributes.end()) {
        photoInfo.attributes.erase(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE);
    }
    if (photoInfo.attributes.find(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE) != photoInfo.attributes.end()) {
        photoInfo.attributes.erase(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE);
    }
    // 4D 兜底字段同样属于转码信息，新建的副本记录不应继承，避免误判存在 4D 兜底文件
    photoInfo.attributes.erase(PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE);
    photoInfo.attributes.erase(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME);
    photoInfo.attributes.erase(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE);
    photoInfo.attributes.erase(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION);
    photoInfo.attributes.erase(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE);
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetStoragePath(PhotosPo &photoInfo)
{
    photoInfo.storagePath.reset();
    return E_OK;
}

int32_t MediaAssetsDeleteService::ResetLocalAssetSize(PhotosPo &photoInfo)
{
    photoInfo.localAssetSize.emplace(0);
    return E_OK;
}
}  // namespace OHOS::Media::Common