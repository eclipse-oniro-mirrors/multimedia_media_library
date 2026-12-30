/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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

#define MLOG_TAG "Media_Cloud_Controller"

#include "cloud_media_photo_controller_processor.h"

#include "media_log.h"
#include "cloud_file_data_vo.h"
#include "cloud_file_data_dto.h"
#include "photos_vo.h"
#include "photos_dto.h"
#include "photos_po_writer.h"
#include "cloud_media_sync_const.h"
#include "photos_sync_column_registry.h"

namespace OHOS::Media::CloudSync {
using namespace OHOS::Media::ORM;
std::vector<PhotosVo> CloudMediaPhotoControllerProcessor::SetFdirtyDataVoFromDto(std::vector<PhotosDto> &fdirtyDataDtos)
{
    std::vector<PhotosVo> fdirtyDatas;
    if (fdirtyDataDtos.size() <= 0) {
        return fdirtyDatas;
    }
    for (auto fdirtyDataDto : fdirtyDataDtos) {
        PhotosVo fdirtyDataVo;
        fdirtyDataVo.cloudId = fdirtyDataDto.cloudId;
        fdirtyDataVo.fileName = fdirtyDataDto.displayName;
        fdirtyDataVo.path = fdirtyDataDto.path;
        fdirtyDataVo.type = fdirtyDataDto.mediaType;
        fdirtyDataVo.size = fdirtyDataDto.size;
        fdirtyDataVo.modifiedTime = fdirtyDataDto.modifiedTime;
        fdirtyDataVo.originalCloudId = fdirtyDataDto.originalCloudId;
        fdirtyDataVo.fileSourceType = fdirtyDataDto.fileSourceType;
        fdirtyDataVo.storagePath = fdirtyDataDto.storagePath;
        fdirtyDataVo.uniqueId = fdirtyDataDto.uniqueId;
        fdirtyDataVo.packageName = fdirtyDataDto.packageName;
        fdirtyDataVo.photoRiskStatus = fdirtyDataDto.photoRiskStatus;
        fdirtyDataVo.isShared = fdirtyDataDto.isShared;
        fdirtyDataVo.shareAlbumOwner = fdirtyDataDto.shareAlbumOwner;
        fdirtyDataVo.localPath = fdirtyDataDto.localPath;
        fdirtyDataVo.attributesMediaType = fdirtyDataDto.attributesMediaType;
        for (auto &nodePair : fdirtyDataDto.attachment) {
            CloudFileDataVo fileData;
            fileData.fileName = nodePair.second.fileName;
            fileData.filePath = nodePair.second.path;
            fileData.size = nodePair.second.size;
            fdirtyDataVo.attachment[nodePair.first] = fileData;
        }
        fdirtyDatas.emplace_back(fdirtyDataVo);
    }
    return fdirtyDatas;
}
std::vector<PhotosVo> CloudMediaPhotoControllerProcessor::SetNewDataVoFromDto(std::vector<PhotosDto> &newDataDtos)
{
    std::vector<PhotosVo> newDatas;
    if (newDataDtos.size() <= 0) {
        return newDatas;
    }
    for (auto newDataDto : newDataDtos) {
        PhotosVo newDataVo;
        newDataVo.cloudId = newDataDto.cloudId;
        newDataVo.fileName = newDataDto.fileName;
        newDataVo.path = newDataDto.path;
        newDataVo.type = newDataDto.mediaType;
        newDataVo.size = newDataDto.size;
        newDataVo.modifiedTime = newDataDto.modifiedTime;
        newDataVo.originalCloudId = newDataDto.originalCloudId;
        newDataVo.fileSourceType = newDataDto.fileSourceType;
        newDataVo.storagePath = newDataDto.storagePath;
        newDataVo.uniqueId = newDataDto.uniqueId;
        newDataVo.packageName = newDataDto.packageName;
        newDataVo.photoRiskStatus = newDataDto.photoRiskStatus;
        newDataVo.isShared = newDataDto.isShared;
        newDataVo.shareAlbumOwner = newDataDto.shareAlbumOwner;
        for (auto &nodePair : newDataDto.attachment) {
            CloudFileDataVo fileData;
            fileData.fileName = nodePair.second.fileName;
            fileData.filePath = nodePair.second.path;
            fileData.size = nodePair.second.size;
            newDataVo.attachment[nodePair.first] = fileData;
        }
        newDatas.emplace_back(newDataVo);
    }
    return newDatas;
}
using CheckData = GetCheckRecordsRespBodyCheckData;
std::unordered_map<std::string, CheckData> CloudMediaPhotoControllerProcessor::GetCheckRecordsRespBody(
    std::vector<PhotosDto> photosDtoVec)
{
    std::unordered_map<std::string, GetCheckRecordsRespBodyCheckData> checkDataList;
    for (const auto &photosDto : photosDtoVec) {
        GetCheckRecordsRespBodyCheckData checkData;
        checkData.cloudId = photosDto.cloudId;
        checkData.size = photosDto.size;
        checkData.data = photosDto.path;
        checkData.displayName = photosDto.displayName;
        checkData.fileName = photosDto.fileName;
        checkData.mediaType = photosDto.mediaType;
        checkData.cloudVersion = photosDto.cloudVersion;
        checkData.position = photosDto.position;
        checkData.dateModified = photosDto.dateModified;
        checkData.dirty = photosDto.dirty;
        checkData.syncStatus = photosDto.syncStatus;
        checkData.thmStatus = photosDto.thumbStatus;
        checkData.fileSourceType = photosDto.fileSourceType;
        checkData.storagePath = photosDto.storagePath;
        checkData.shareAlbumOwner = photosDto.shareAlbumOwner;
        for (auto &[key, value] : photosDto.attachment) {
            CloudFileDataVo vo;
            vo.fileName = value.fileName;
            vo.filePath = value.path;
            vo.size = value.size;
            checkData.attachment[key] = vo;
        }
        checkDataList[checkData.cloudId] = checkData;
        MEDIA_DEBUG_LOG("CloudMediaDataControllerProcessor CheckData: %{public}s", checkData.ToString().c_str());
    }
    return checkDataList;
}

int32_t CloudMediaPhotoControllerProcessor::ConvertFromPhotosDtoToRetryRecordsRespBody(
    const std::vector<PhotosDto> &photosDtoVec, GetRetryRecordsRespBody &respBody)
{
    for (const auto &photosDto : photosDtoVec) {
        GetRetryRecordsDataVo retryData;
        retryData.cloudId = photosDto.cloudId;
        retryData.shareAlbumOwner = photosDto.shareAlbumOwner;
        respBody.retryDataList[retryData.cloudId] = retryData;
        MEDIA_DEBUG_LOG("CloudMediaPhotoControllerProcessor RetryCheckData: %{public}s", retryData.ToString().c_str());
    }
    return E_OK;
}

bool CloudMediaPhotoControllerProcessor::GetBasicInfo(const PhotosPo &record, CloudMdkRecordPhotosVo &photosVo)
{
    photosVo.sourcePath = record.sourcePath.value_or("");
    photosVo.displayName = record.displayName.value_or("");
    photosVo.dateTrashed = record.dateTrashed.value_or(0);
    photosVo.isFavorite = record.isFavorite.value_or(0);
    photosVo.dirty = record.dirty.value_or(0);
    photosVo.orientation = record.orientation.value_or(0);
    photosVo.size = record.size.value_or(0);
    photosVo.mimeType = record.mimeType.value_or("");
    photosVo.albumCloudId = record.albumCloudId.value_or("");
    photosVo.albumLPath = record.albumLPath.value_or("");
    return true;
}

bool CloudMediaPhotoControllerProcessor::GetAttributesInfo(const PhotosPo &record, CloudMdkRecordPhotosVo &photosVo)
{
    photosVo.dateYear = record.dateYear.value_or("");
    photosVo.dateMonth = record.dateMonth.value_or("");
    photosVo.dateDay = record.dateDay.value_or("");
    photosVo.duration = record.duration.value_or(0);
    photosVo.exifRotate = record.exifRotate.value_or(0);
    photosVo.fileId = record.fileId.value_or(0);
    photosVo.data = record.data.value_or("");
    photosVo.fileSourceType = record.fileSourceType.value_or(0);
    photosVo.storagePath = record.storagePath.value_or("");
    photosVo.shareOwnerInfo = record.shareOwnerInfo.value_or("");
    photosVo.shareAlbumOwner = record.shareAlbumOwner.value_or("");
    photosVo.shareDateDay = record.shareDateDay.value_or(0);
    photosVo.shareGroup = record.shareGroup.value_or(0);
    return true;
}

bool CloudMediaPhotoControllerProcessor::GetPropertiesInfo(const PhotosPo &record, CloudMdkRecordPhotosVo &photosVo)
{
    photosVo.dateAdded = record.dateAdded.value_or(0);
    photosVo.dateModified = record.dateModified.value_or(0);
    photosVo.dateTaken = record.dateTaken.value_or(0);
    photosVo.deviceName = record.deviceName.value_or("");
    photosVo.latitude = record.latitude.value_or(0);
    photosVo.longitude = record.longitude.value_or(0);
    this->HandleUserComment(record, photosVo);
    return true;
}

bool CloudMediaPhotoControllerProcessor::GetCloudInfo(const PhotosPo &record, CloudMdkRecordPhotosVo &photosVo)
{
    photosVo.cloudId = record.cloudId.value_or("");
    photosVo.originalAssetCloudId = record.originalAssetCloudId.value_or("");
    photosVo.recordType = record.recordType.value_or("");
    photosVo.recordId = record.cloudId.value_or("");
    photosVo.baseVersion = record.baseVersion.value_or(0);
    photosVo.isNew = record.isNew.value_or(false);
    return true;
}

CloudMdkRecordPhotosVo CloudMediaPhotoControllerProcessor::ConvertRecordPoToVo(const PhotosPo &record)
{
    CloudMdkRecordPhotosVo photosVo;
    this->GetBasicInfo(record, photosVo);
    this->GetAttributesInfo(record, photosVo);
    this->GetPropertiesInfo(record, photosVo);
    this->GetCloudInfo(record, photosVo);
    // ToMap 只构建一次，供动态列注册表填充与 lcd_aspect_ratio 改名共用
    PhotosPo photosInfo = record;
    PhotosPoWriter writer = PhotosPoWriter(photosInfo);
    std::unordered_map<std::string, std::string> stringfieldsMap = writer.ToMap(false);
    PhotosSyncFillFromPoMap(photosVo, stringfieldsMap);
    this->HandleLcdAspectRatio(stringfieldsMap, photosVo);
    return photosVo;
}

bool CloudMediaPhotoControllerProcessor::GetBasicInfo(const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    data.basicFileName = photosVo.fileName;
    data.basicDisplayName = photosVo.fileName;
    data.propertiesSourceFileName = photosVo.fileName;
    data.propertiesSourcePath = photosVo.fileSourcePath;
    data.basicFileType = photosVo.fileType;
    data.basicSize = photosVo.size;
    data.localSize = photosVo.size;
    data.lcdSize = photosVo.lcdSize;
    data.thmSize = photosVo.thmSize;
    data.basicIsFavorite = photosVo.isFavorite;
    data.basicRecycledTime = photosVo.recycledTime;
    data.latitude = photosVo.latitude;
    data.longitude = photosVo.longitude;
    data.localPath = photosVo.localPath;
    data.basicDeviceName = photosVo.source;
    data.basicDescription = photosVo.description;
    return true;
}

void CloudMediaPhotoControllerProcessor::GetShareAttributesInfo(const OnFetchPhotosVo &photosVo,
    CloudMediaPullDataDto &data)
{
    CHECK_AND_RETURN(photosVo.sharePhotoDetailOp.has_value());
    if (!data.sharePhotoDetailDtoOp.has_value()) {
        data.sharePhotoDetailDtoOp = SharePhotoDetailDto();
    }
    auto &shareDetailDto = data.sharePhotoDetailDtoOp.value();
    const auto &sharePhotoDetailVo = photosVo.sharePhotoDetailOp.value();
    shareDetailDto.attributesShareOwnerInfo = sharePhotoDetailVo.shareOwnerInfo;
    shareDetailDto.attributesShareAlbumOwner = sharePhotoDetailVo.shareAlbumOwner;
    shareDetailDto.attributesShareDateDay = sharePhotoDetailVo.shareDateDay;
    shareDetailDto.attributesShareGroup = sharePhotoDetailVo.shareGroup;
}

void CloudMediaPhotoControllerProcessor::GetScadetailInfo(const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    CHECK_AND_RETURN(photosVo.sharePhotoDetailOp.has_value());
    if (!data.sharePhotoDetailDtoOp.has_value()) {
        data.sharePhotoDetailDtoOp = SharePhotoDetailDto();
    }
    auto &shareDetailDto = data.sharePhotoDetailDtoOp.value();
    const auto &sharePhotoDetailVo = photosVo.sharePhotoDetailOp.value();
    shareDetailDto.currentUserId = sharePhotoDetailVo.currentUserId;
    shareDetailDto.mediaCreateId = sharePhotoDetailVo.mediaCreateId;
    for (const auto &scaDetailVo : sharePhotoDetailVo.scaDetailList) {
        ScaDetailDataDto scaDetail;
        scaDetail.usage = scaDetailVo.usage;
        scaDetail.riskResult = scaDetailVo.riskResult;
        shareDetailDto.scaDetailDataList.emplace_back(scaDetail);
    }
}

bool CloudMediaPhotoControllerProcessor::GetAttributesInfo(const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    data.attributesFileId = photosVo.fileId;
    data.basicMimeType = photosVo.mimeType;
    data.basicIsRecycle = photosVo.isRecycle;
    data.duration = photosVo.duration;
    data.exifRotate = photosVo.exifRotate;
    data.attributesEditDataCamera = photosVo.editDataCamera;
    // Safe Album: risk status for children's watch
    this->GetShareAttributesInfo(photosVo, data);
    return true;
}

bool CloudMediaPhotoControllerProcessor::GetPropertiesInfo(const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    data.basicCreatedTime = photosVo.createTime;
    data.basicEditedTime = photosVo.dualEditTime;
    // modifiedTime 读 int64fields 的 date_modified（注册表行，缺键保持 0）
    auto itModified = photosVo.int64fields.find(MediaColumn::MEDIA_DATE_MODIFIED);
    data.modifiedTime = (itModified != photosVo.int64fields.end()) ? itModified->second : 0;
    data.attributesDateYear = photosVo.dateYear;
    data.attributesDateMonth = photosVo.dateMonth;
    data.attributesDateDay = photosVo.dateDay;
    return true;
}

bool CloudMediaPhotoControllerProcessor::GetCloudInfo(const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    data.cloudId = photosVo.cloudId;
    data.attributesFixVersion = photosVo.fixVersion;
    data.basicCloudVersion = photosVo.version;
    data.basicIsDelete = photosVo.isDelete;
    data.hasAttributes = photosVo.hasAttributes;
    data.hasProperties = photosVo.hasproperties;
    return true;
}

bool CloudMediaPhotoControllerProcessor::GetAlbumInfo(const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    data.attributesSrcAlbumIds = photosVo.sourceAlbumIds;
    return true;
}

CloudMediaPullDataDto CloudMediaPhotoControllerProcessor::ConvertToCloudMediaPullData(const OnFetchPhotosVo &photosVo)
{
    CloudMediaPullDataDto data;
    this->GetBasicInfo(photosVo, data);
    this->GetAttributesInfo(photosVo, data);
    this->GetPropertiesInfo(photosVo, data);
    this->GetCloudInfo(photosVo, data);
    this->GetAlbumInfo(photosVo, data);
    this->GetAttributesHashMap(photosVo, data);
    this->GetInt64FieldsHashMap(photosVo, data);
    this->GetScadetailInfo(photosVo, data);
    return data;
}

PhotosDto CloudMediaPhotoControllerProcessor::ConvertToPhotoDto(const OnCreateRecord &recordVo)
{
    PhotosDto record;
    record.fileId = recordVo.fileId;
    record.localId = recordVo.localId;
    record.rotation = recordVo.rotation;
    record.fileType = recordVo.fileType;
    record.size = recordVo.size;
    record.createTime = recordVo.createTime;
    record.modifiedTime = recordVo.modifiedTime;
    record.editedTimeMs = recordVo.editedTimeMs;
    record.metaDateModified = recordVo.metaDateModified;
    record.version = recordVo.version;
    record.cloudId = recordVo.cloudId;
    record.path = recordVo.path;
    record.fileName = recordVo.fileName;
    record.sourcePath = recordVo.sourcePath;
    record.isSuccess = recordVo.isSuccess;
    record.errorType = recordVo.errorType;
    record.serverErrorCode = recordVo.serverErrorCode;
    record.livePhotoCachePath = recordVo.livePhotoCachePath;
    record.errorDetails = recordVo.errorDetails;
    return record;
}

void CloudMediaPhotoControllerProcessor::ConvertToPhotosDto(const OnFileDirtyRecord &recordVo, PhotosDto &dto)
{
    dto.fileId = recordVo.fileId;
    dto.rotation = recordVo.rotation;
    dto.fileType = recordVo.fileType;
    dto.size = recordVo.size;
    dto.createTime = recordVo.createTime;
    dto.modifiedTime = recordVo.modifyTime;
    dto.version = recordVo.version;
    dto.cloudId = recordVo.cloudId;
    dto.path = recordVo.path;
    dto.fileName = recordVo.fileName;
    dto.sourcePath = recordVo.sourcePath;
    dto.metaDateModified = recordVo.metaDateModified;
    dto.errorDetails = recordVo.errorDetails;
    dto.serverErrorCode = recordVo.serverErrorCode;
    dto.errorType = recordVo.errorType;
    dto.isSuccess = recordVo.isSuccess;
    return;
}

void CloudMediaPhotoControllerProcessor::ConvertToPhotosDto(const OnModifyRecord &recordVo, PhotosDto &dto)
{
    dto.cloudId = recordVo.cloudId;
    dto.fileId = recordVo.fileId;
    dto.fileName = recordVo.fileName;
    dto.modifiedTime = recordVo.modifyTime;
    dto.metaDateModified = recordVo.metaDateModified;
    dto.path = recordVo.path;
    dto.version = recordVo.version;
    dto.isSuccess = recordVo.isSuccess;
    dto.errorType = recordVo.errorType;
    dto.serverErrorCode = recordVo.serverErrorCode;
    dto.errorDetails = recordVo.errorDetails;
    return;
}

ReportFailureDto CloudMediaPhotoControllerProcessor::GetReportFailureDto(const ReportFailureReqBody &reqBody)
{
    ReportFailureDto reportFailureDto;
    reportFailureDto.apiCode = reqBody.apiCode;
    reportFailureDto.errorCode = reqBody.errorCode;
    reportFailureDto.fileId = reqBody.fileId;
    reportFailureDto.cloudId = reqBody.cloudId;
    return reportFailureDto;
}

bool CloudMediaPhotoControllerProcessor::GetAttributesHashMap(
    const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    data.stringfields = photosVo.stringfields;
    return true;
}

bool CloudMediaPhotoControllerProcessor::HandleUserComment(const PhotosPo &record, CloudMdkRecordPhotosVo &photosVo)
{
    // Note. no need to transfer userComment which exceed 1024 byte, avoid IPC exceed 200KB
    CHECK_AND_RETURN_RET_WARN_LOG(record.userComment.value_or("").size() <= USER_COMMENT_LIMIT_SIZE,
        true,
        "userComment size %{public}zu exceed %{public}d, skip it",
        record.userComment.value_or("").size(),
        USER_COMMENT_LIMIT_SIZE);
    photosVo.userComment = record.userComment.value_or("");
    return true;
}

bool CloudMediaPhotoControllerProcessor::GetInt64FieldsHashMap(
    const OnFetchPhotosVo &photosVo, CloudMediaPullDataDto &data)
{
    data.int64fields = photosVo.int64fields;
    return true;
}

// 数据库中lcd_size同步时，转换为attributes.lcd_aspect_ratio
bool CloudMediaPhotoControllerProcessor::HandleLcdAspectRatio(
    const std::unordered_map<std::string, std::string> &stringfieldsMap, CloudMdkRecordPhotosVo &photosVo)
{
    auto it = stringfieldsMap.find(PhotoColumn::PHOTO_LCD_SIZE);
    CHECK_AND_RETURN_RET(it != stringfieldsMap.end(), false);
    photosVo.stringfields[PhotoColumn::LCD_ASPECT_RATIO] = it->second;
    return true;
}
}  // namespace OHOS::Media::CloudSync