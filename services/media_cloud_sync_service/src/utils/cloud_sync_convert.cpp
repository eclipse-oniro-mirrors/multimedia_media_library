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

#define MLOG_TAG "Media_Cloud_Utils"

#include "cloud_sync_convert.h"

#include <string>
#include <vector>
#include <regex>
#include <unistd.h>
#include <sys/stat.h>
#include <charconv>

#include "cloud_media_photos_service.h"
#include "cloud_media_sync_const.h"
#include "media_column.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "shooting_mode_column.h"
#include "media_file_utils.h"
#include "photo_file_utils.h"
#include "media_values_bucket_utils.h"
#include "cloud_media_context.h"

namespace OHOS::Media::CloudSync {
static const int32_t MAX_SCAND_SIZE = 3;
static bool convertToLong(const std::string &str, int64_t &value)
{
    auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), value);
    return ec == std::errc{} && ptr == str.data() + str.size();
}

int32_t CloudSyncConvert::CompensateAttTitle(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string title = GetDtoStringField(data, PhotoColumn::MEDIA_TITLE);
    CHECK_AND_RETURN_RET_WARN_LOG(!title.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::title.");
    values.PutString(PhotoColumn::MEDIA_TITLE, title);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttMediaType(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t mediaType = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::MEDIA_TYPE, -1));
    if (mediaType == -1) {
        mediaType = data.basicFileType == FILE_TYPE_VIDEO ? static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO)
                                                          : static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    }
    CHECK_AND_RETURN_RET_WARN_LOG(mediaType != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::mediaType.");
    values.PutInt(PhotoColumn::MEDIA_TYPE, mediaType);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateDuration(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t duration = data.duration;
    CHECK_AND_RETURN_RET_WARN_LOG(duration != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::duration.");
    values.PutInt(PhotoColumn::MEDIA_DURATION, duration);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttHidden(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // -1 哨兵（云端显式下发）跳过不落库
    int32_t hidden = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::MEDIA_HIDDEN, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(hidden != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::hidden.");
    values.PutInt(PhotoColumn::MEDIA_HIDDEN, hidden);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttHiddenTime(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int64_t hiddenTime = GetDtoInt64Field(data, PhotoColumn::PHOTO_HIDDEN_TIME, -1);
    CHECK_AND_RETURN_RET_WARN_LOG(hiddenTime != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::hiddenTime.");
    values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, hiddenTime);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttRelativePath(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string relativePath = GetDtoStringField(data, PhotoColumn::MEDIA_RELATIVE_PATH);
    CHECK_AND_RETURN_RET(!relativePath.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::MEDIA_RELATIVE_PATH, relativePath);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttVirtualPath(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string virtualPath = GetDtoStringField(data, PhotoColumn::MEDIA_VIRTUAL_PATH);
    CHECK_AND_RETURN_RET(!virtualPath.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::MEDIA_VIRTUAL_PATH, virtualPath);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttMetaDateModified(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // 0 时回退 basicEditedTime（跨字段回退语义）
    int64_t metaDateModified = GetDtoInt64Field(data, PhotoColumn::PHOTO_META_DATE_MODIFIED, 0);
    metaDateModified = metaDateModified == 0 ? data.basicEditedTime : metaDateModified;
    CHECK_AND_RETURN_RET_WARN_LOG(
        metaDateModified != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::metaDateModified.");
    values.PutLong(PhotoColumn::PHOTO_META_DATE_MODIFIED, metaDateModified);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttSubtype(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // -1 哨兵（云端显式下发）跳过不落库
    int32_t subtype = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_SUBTYPE, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(subtype != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::subtype.");
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, subtype);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttBurstCoverLevel(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t burstCoverLevel = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_BURST_COVER_LEVEL, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        burstCoverLevel != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::burstCoverLevel.");
    int32_t maxLevel = static_cast<int32_t>(BurstCoverLevelType::MEMBER);
    int32_t minLevel = static_cast<int32_t>(BurstCoverLevelType::DEFAULT);
    if (burstCoverLevel > maxLevel || burstCoverLevel < minLevel) {
        burstCoverLevel = minLevel;
    }
    values.PutInt(PhotoColumn::PHOTO_BURST_COVER_LEVEL, burstCoverLevel);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttBurstKey(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string burstKey = GetDtoStringField(data, PhotoColumn::PHOTO_BURST_KEY);
    CHECK_AND_RETURN_RET(!burstKey.empty(), E_CLOUDSYNC_INVAL_ARG);
    const bool hasLocalAsset = data.localPhotosPoOp.has_value();
    const std::string localBurstKey = hasLocalAsset ? data.localPhotosPoOp.value().burstKey.value_or("") : "";
    CHECK_AND_RETURN_RET(localBurstKey.empty(), E_OK); // No update for burst_key
    values.PutString(PhotoColumn::PHOTO_BURST_KEY, burstKey);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttDateYear(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string dateYear = data.attributesDateYear;
    CHECK_AND_RETURN_RET_WARN_LOG(!dateYear.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::dateYear.");
    values.PutString(PhotoColumn::PHOTO_DATE_YEAR, dateYear);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttDateMonth(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string dateMonth = data.attributesDateMonth;
    CHECK_AND_RETURN_RET_WARN_LOG(!dateMonth.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::dateMonth.");
    values.PutString(PhotoColumn::PHOTO_DATE_MONTH, dateMonth);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttDateDay(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string dateDay = data.attributesDateDay;
    CHECK_AND_RETURN_RET_WARN_LOG(!dateDay.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::dateDay.");
    values.PutString(PhotoColumn::PHOTO_DATE_DAY, dateDay);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttShootingMode(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string shootingMode = GetDtoStringField(data, PhotoColumn::PHOTO_SHOOTING_MODE);
    std::string shootingModeTag = GetDtoStringField(data, PhotoColumn::PHOTO_SHOOTING_MODE_TAG);
    if (!shootingModeTag.empty()) {
        shootingMode = ShootingModeAlbum::MapShootingModeTagToShootingMode(shootingModeTag);
    }
    CHECK_AND_RETURN_RET(!shootingMode.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::PHOTO_SHOOTING_MODE, shootingMode);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttShootingModeTag(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string shootingModeTag = GetDtoStringField(data, PhotoColumn::PHOTO_SHOOTING_MODE_TAG);
    CHECK_AND_RETURN_RET(!shootingModeTag.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::PHOTO_SHOOTING_MODE_TAG, shootingModeTag);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttDynamicRangeType(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t dynamicRangeType = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        dynamicRangeType != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::dynamicRangeType.");
    values.PutInt(PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, dynamicRangeType);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttHdrMode(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t hdrMode = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_HDR_MODE, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        hdrMode != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::hdrMode.");
    values.PutInt(PhotoColumn::PHOTO_HDR_MODE, hdrMode);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttVideoMode(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // 原值无条件落库
    int32_t videoMode = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_VIDEO_MODE, -1));
    values.PutInt(PhotoColumn::PHOTO_VIDEO_MODE, videoMode);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttFrontCamera(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string frontCamera = GetDtoStringField(data, PhotoColumn::PHOTO_FRONT_CAMERA);
    CHECK_AND_RETURN_RET(!frontCamera.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::PHOTO_FRONT_CAMERA, frontCamera);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttXtStyleTemplateName(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string xtStyleTemplateName = GetDtoStringField(data, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME);
    CHECK_AND_RETURN_RET(!xtStyleTemplateName.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, xtStyleTemplateName);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttEditTime(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int64_t editTime = GetDtoInt64Field(data, PhotoColumn::PHOTO_EDIT_TIME, -1);
    CHECK_AND_RETURN_RET_WARN_LOG(editTime != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::editTime.");
    values.PutLong(PhotoColumn::PHOTO_EDIT_TIME, editTime);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttOriginalSubtype(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // -1 哨兵（云端显式下发）跳过不落库
    int32_t originalSubtype = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        originalSubtype != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::originalSubtype.");
    values.PutInt(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, originalSubtype);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttCoverPosition(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // -1 哨兵（云端显式下发）跳过不落库
    int64_t coverPosition = GetDtoInt64Field(data, PhotoColumn::PHOTO_COVER_POSITION, -1);
    CHECK_AND_RETURN_RET_WARN_LOG(coverPosition != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::coverPosition.");
    values.PutLong(PhotoColumn::PHOTO_COVER_POSITION, coverPosition);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttIsRectificationCover(const CloudMediaPullDataDto &data,
                                                            NativeRdb::ValuesBucket &values)
{
    int32_t isRectificationCover =
        static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_IS_RECTIFICATION_COVER, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(isRectificationCover != -1, E_CLOUDSYNC_INVAL_ARG,
                                  "Cannot find attributes::isRectificationCover.");
    values.PutInt(PhotoColumn::PHOTO_IS_RECTIFICATION_COVER, isRectificationCover);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttMovingPhotoEffectMode(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // -1 哨兵（云端显式下发）跳过不落库
    int32_t movingPhotoEffectMode =
        static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        movingPhotoEffectMode != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::movingPhotoEffectMode.");
    values.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, movingPhotoEffectMode);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttSupportedWatermarkType(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t watermarkType = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::SUPPORTED_WATERMARK_TYPE, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(watermarkType != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::watermarkType.");
    values.PutInt(PhotoColumn::SUPPORTED_WATERMARK_TYPE, watermarkType);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateIsStylePhoto(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t isStylePhoto = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::IS_STYLE_PHOTO, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        isStylePhoto != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::isStylePhoto.");
    values.PutInt(PhotoColumn::IS_STYLE_PHOTO, isStylePhoto);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateSupportedDeferredEffects(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t supportedDeferredEffects =
        static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::SUPPORTED_DEFERRED_EFFECTS, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        supportedDeferredEffects != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::supportedDeferredEffects.");
    values.PutInt(PhotoColumn::SUPPORTED_DEFERRED_EFFECTS, supportedDeferredEffects);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateDeferredEffectsStatus(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // -2 哨兵（云端显式下发）跳过不落库，通道缺键时初值 -1 无条件落库
    int32_t deferredEffectsStatus =
        static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::DEFERRED_EFFECT_STATUS, -2));
    CHECK_AND_RETURN_RET_WARN_LOG(
        // 字段初始默认值就是-1，做特殊适配-2
        deferredEffectsStatus != -2, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::deferredEffectsStatus.");
    values.PutInt(PhotoColumn::DEFERRED_EFFECT_STATUS, deferredEffectsStatus);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttStrongAssociation(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t strongAssociation =
        static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_STRONG_ASSOCIATION, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        strongAssociation != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::strongAssociation.");
    values.PutInt(PhotoColumn::PHOTO_STRONG_ASSOCIATION, strongAssociation);
    return E_OK;
}

// Safe Album: risk status for children's watch
// According to doc: "If only one party has risk control information, that party prevails."
// photo_risk_status = 0 (UNIDENTIFIED) means no information, so don't overwrite local value
int32_t CloudSyncConvert::CompensateAttRiskStatus(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t photoRiskStatus = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_RISK_STATUS, 0));
    // Only put value if cloud has actual risk control information (analyzed)
    // UNIDENTIFIED(0) means not analyzed, so don't overwrite local value
    if (photoRiskStatus >= 1) {
        values.PutInt(PhotoColumn::PHOTO_RISK_STATUS, photoRiskStatus);
    }
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttIsCritical(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t photoRiskStatus = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_RISK_STATUS, 0));
    // Put value according to photoRiskStatus
    if (photoRiskStatus > 1) {
        values.PutInt(PhotoColumn::PHOTO_IS_CRITICAL, 1);
    } else {
        values.PutInt(PhotoColumn::PHOTO_IS_CRITICAL, 0);
    }
    return E_OK;
}

static bool ComputeRiskFromScaDetailList(const std::vector<ScaDetailDataDto> &scaDetailList,
    const std::set<std::string> &usageFilter, int32_t &outStatus, std::string &outType)
{
    if (scaDetailList.empty()) {
        return false;
    }
    std::vector<std::string> usages[MAX_SCAND_SIZE];  // [BLOCKED]=高风险, [REVIEWING]=审核中, [VISIBLE]=低风险
    for (const auto &scaDetail : scaDetailList) {
        if (!usageFilter.empty() && usageFilter.find(scaDetail.usage) == usageFilter.end()) {
            continue;
        }
        if (scaDetail.riskResult >= RISK_RESULT_REVIEWING && scaDetail.riskResult <= RISK_RESULT_BLOCKED) {
            usages[scaDetail.riskResult].push_back(scaDetail.usage);
        }
    }
    if (usages[RISK_RESULT_BLOCKED].empty() && usages[RISK_RESULT_REVIEWING].empty() &&
        usages[RISK_RESULT_VISIBLE].empty()) {
        return false;
    }
    auto joinType = [](const std::vector<std::string> &items) {
        return std::accumulate(items.begin(), items.end(), std::string(),
            [](const std::string &a, const std::string &b) {
                return a.empty() ? b : a + "," + b;
            });
    };
    if (!usages[RISK_RESULT_BLOCKED].empty()) {
        outStatus = RISK_RESULT_BLOCKED;
        outType = joinType(usages[RISK_RESULT_BLOCKED]);
    } else if (!usages[RISK_RESULT_REVIEWING].empty()) {
        outStatus = RISK_RESULT_REVIEWING;
        outType = joinType(usages[RISK_RESULT_REVIEWING]);
    } else {
        outStatus = RISK_RESULT_VISIBLE;
        outType = joinType(usages[RISK_RESULT_VISIBLE]);
    }
    return true;
}

int32_t CloudSyncConvert::CompensateAssetShareRisk(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t shareType = CloudMediaContext::GetInstance().GetSceneType();
    CHECK_AND_RETURN_RET(shareType == static_cast<int32_t>(SceneType::SHARE), E_OK);
    int32_t shareRiskStatus = -1;
    std::string shareRiskType;
    if (!data.sharePhotoDetailDtoOp.has_value()) {
        MEDIA_ERR_LOG("CompensateAssetShareRisk: no share photo detail, cloudId:%{public}s",
            data.cloudId.c_str());
        return E_CLOUDSYNC_INVAL_ARG;
    }
    const auto &sharePhotoDetailDto = data.sharePhotoDetailDtoOp.value();
    if (!ComputeRiskFromScaDetailList(sharePhotoDetailDto.scaDetailDataList, MEDIA_ASSET_USAGES,
        shareRiskStatus, shareRiskType)) {
        MEDIA_ERR_LOG(
            "CompensateAssetShareRisk: invalid sca share risk data, cloudId=%{public}s",
            data.cloudId.c_str());
        return E_CLOUDSYNC_INVAL_ARG;
    }
    values.PutInt(PhotoColumn::PHOTO_SHARE_RISK_STATUS, shareRiskStatus);
    values.PutString(PhotoColumn::PHOTO_SHARE_RISK_TYPE, shareRiskType);
    values.PutInt(PhotoColumn::PHOTO_VISIBILITY, shareRiskStatus == RISK_RESULT_BLOCKED ? 1 : 0);
    MEDIA_INFO_LOG("CompensateAssetShareRisk: status=%{public}d, type=%{public}s, cloudId=%{public}s",
        shareRiskStatus, shareRiskType.c_str(), data.cloudId.c_str());
    return E_OK;
}

void CloudSyncConvert::CompensateAlbumShareRisk(const PhotoAlbumDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t shareRiskStatus = -1;
    std::string shareRiskType;
    if (!data.shareAlbumDetailDtoOp.has_value() ||
        !ComputeRiskFromScaDetailList(data.shareAlbumDetailDtoOp.value().scaDetailDataList,
        ALBUM_ASSET_USAGES, shareRiskStatus, shareRiskType)) {
        MEDIA_ERR_LOG(
            "CompensateAlbumShareRisk: invalid sca share risk data, cloudId=%{public}s",
            data.cloudId.c_str());
        return;
    }
    values.PutInt(PhotoAlbumColumns::SHARE_RISK_STATUS, shareRiskStatus);
    values.PutString(PhotoAlbumColumns::SHARE_RISK_TYPE, shareRiskType);

    MEDIA_INFO_LOG("CompensateAlbumShareRisk: status=%{public}d, type=%{public}s",
        shareRiskStatus, shareRiskType.c_str());
}

int32_t CloudSyncConvert::CompensatePropTitle(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string title = data.propertiesSourceFileName;
    CHECK_AND_RETURN_RET_WARN_LOG(!title.empty(), E_OK, "Cannot find properties::sourceFileName.");

    size_t pos = title.find_last_of(".");
    if (pos != std::string::npos) {
        title = title.substr(0, pos);
    }
    if (values.HasColumn(PhotoColumn::MEDIA_TITLE)) {
        values.Delete(PhotoColumn::MEDIA_TITLE);
    }
    values.PutString(PhotoColumn::MEDIA_TITLE, title);
    return E_OK;
}

int32_t CloudSyncConvert::CompensatePropOrientation(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // orientation 经注册表下行钩子转换（EXIF->角度）写入 int64fields，缺键保持 -1 跳过语义
    int32_t exifRotateValue = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_ORIENTATION, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        exifRotateValue != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::exifRotateValue.");
    values.PutInt(PhotoColumn::PHOTO_ORIENTATION, exifRotateValue);
    return E_OK;
}

int32_t CloudSyncConvert::CompensatePropPosition(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET(!(data.latitude == 0 && data.longitude == 0), E_OK);
    values.PutDouble(PhotoColumn::PHOTO_LATITUDE, data.latitude);
    values.PutDouble(PhotoColumn::PHOTO_LONGITUDE, data.longitude);
    return E_OK;
}

int32_t CloudSyncConvert::CompensatePropHeight(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // -1 哨兵（云端未下发）由注册表下行钩子 PhotosSyncSkipDownlinkOnNegOne 收口过滤，
    // -1 不进 int64fields 通道；本存在性检查为下游防线（原 height != -1 跳过语义的等价实现）
    auto it = data.int64fields.find(PhotoColumn::PHOTO_HEIGHT);
    CHECK_AND_RETURN_RET_WARN_LOG(it != data.int64fields.end(), E_CLOUDSYNC_INVAL_ARG,
        "Cannot find properties::height.");
    int32_t height = static_cast<int32_t>(it->second);
    CHECK_AND_PRINT_LOG(height != 0, "height is invalid, height: %{public}d", height);
    values.PutInt(PhotoColumn::PHOTO_HEIGHT, height);
    return E_OK;
}

int32_t CloudSyncConvert::CompensatePropWidth(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // 同 CompensatePropHeight：-1 哨兵由注册表下行钩子收口，本存在性检查为下游防线
    auto it = data.int64fields.find(PhotoColumn::PHOTO_WIDTH);
    CHECK_AND_RETURN_RET_WARN_LOG(it != data.int64fields.end(), E_CLOUDSYNC_INVAL_ARG,
        "Cannot find properties::width.");
    int32_t width = static_cast<int32_t>(it->second);
    CHECK_AND_PRINT_LOG(width != 0, "width is invalid, width: %{public}d", width);
    values.PutInt(PhotoColumn::PHOTO_WIDTH, width);
    return E_OK;
}

int32_t CloudSyncConvert::CompensatePropAspectRatio(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t height = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_HEIGHT, 0));
    int32_t width = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_WIDTH, 0));
    double aspectRatio = MediaFileUtils::CalculateAspectRatio(height, width);
    values.PutDouble(PhotoColumn::PHOTO_ASPECT_RATIO, aspectRatio);
    return E_OK;
}

void CloudSyncConvert::CompensateTimeInfo(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string firstUpdateTime = GetDtoStringField(data, FILE_FIRST_UPDATE_TIME);
    int64_t dateAdded = 0;
    if (firstUpdateTime.empty() || !convertToLong(firstUpdateTime, dateAdded) || dateAdded <= 0) {
        MEDIA_ERR_LOG("invalid propertiesFirstUpdateTime: %{public}s, cloudId: %{public}s",
            firstUpdateTime.c_str(),
            data.cloudId.c_str());
        dateAdded = data.basicCreatedTime;
    }
    int64_t originalDateAdded = dateAdded;
    dateAdded = PhotoFileUtils::NormalizeTimestamp(dateAdded, MediaFileUtils::UTCTimeMilliSeconds());
    values.Put(PhotoColumn::MEDIA_DATE_ADDED, dateAdded);
    HandleDateAddedYearMonthDay(originalDateAdded, dateAdded, values);

    // editedTime_ms（=date_modified 通道键，毫秒）经 int64fields 传递，缺键 0
    int64_t dateModified = GetDtoInt64Field(data, MediaColumn::MEDIA_DATE_MODIFIED, 0);
    if (dateModified <= 0) {
        MEDIA_DEBUG_LOG("invalid attributesEditedTimeMs: %{public}lld, cloudId: %{public}s",
            static_cast<long long>(dateModified),
            data.cloudId.c_str());
        dateModified = data.basicEditedTime;
        CHECK_AND_PRINT_LOG(dateModified > 0,
            "invalid basicEditedTime: %{public}lld, cloudId: %{public}s",
            static_cast<long long>(dateModified),
            data.cloudId.c_str());
    }
    dateModified = PhotoFileUtils::NormalizeTimestamp(dateModified, dateAdded);
    values.Put(PhotoColumn::MEDIA_DATE_MODIFIED, dateModified);

    int64_t dateTaken = data.basicCreatedTime;
    dateTaken = PhotoFileUtils::NormalizeTimestamp(dateTaken, std::min(dateAdded, dateModified));
    values.Put(PhotoColumn::MEDIA_DATE_TAKEN, dateTaken);

    std::string detailTime = GetDtoStringField(data, PhotoColumn::PHOTO_DETAIL_TIME);
    const auto [parseDateTaken, parseDetailTime] =
        PhotoFileUtils::ExtractTimeInfo(detailTime, PhotoColumn::PHOTO_DETAIL_TIME_FORMAT);
    if (parseDateTaken < MIN_MILSEC_TIMESTAMP || parseDateTaken > MAX_MILSEC_TIMESTAMP ||
        abs(dateTaken - parseDateTaken) > MAX_TIMESTAMP_DIFF) {
        MEDIA_ERR_LOG("invalid detailTime: %{public}s, dateTaken: %{public}lld, cloudId: %{public}s",
            detailTime.c_str(),
            static_cast<long long>(dateTaken),
            data.cloudId.c_str());
        detailTime = MediaFileUtils::StrCreateTimeByMilliseconds(PhotoColumn::PHOTO_DETAIL_TIME_FORMAT, dateTaken);
    } else {
        detailTime = parseDetailTime;
    }
    values.Put(PhotoColumn::PHOTO_DETAIL_TIME, detailTime);

    const auto [dateYear, dateMonth, dateDay] = PhotoFileUtils::ExtractYearMonthDay(detailTime);
    values.Put(PhotoColumn::PHOTO_DATE_YEAR, dateYear);
    values.Put(PhotoColumn::PHOTO_DATE_MONTH, dateMonth);
    values.Put(PhotoColumn::PHOTO_DATE_DAY, dateDay);
}

int32_t CloudSyncConvert::CompensatePropSourcePath(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string sourcePath = data.propertiesSourcePath;
    CHECK_AND_RETURN_RET_WARN_LOG(!sourcePath.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find properties::sourcePath.");
    size_t pos = sourcePath.find(SCREENSHOT_ALBUM_PATH);
    if (pos != std::string::npos) {
        int32_t fileType = data.basicFileType;
        if (fileType == -1) {
            MEDIA_ERR_LOG("Cannot find basic::fileType.");
        }
        std::string displayName = data.basicFileName;
        CHECK_AND_RETURN_RET_WARN_LOG(!displayName.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::displayName.");
        if (fileType == FILE_TYPE_VIDEO) {
            sourcePath = SCREENRECORD_ALBUM_PATH + displayName;
        }
    }
    values.PutString(PhotoColumn::PHOTO_SOURCE_PATH, sourcePath);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicSize(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int64_t size = data.basicSize;
    CHECK_AND_RETURN_RET_WARN_LOG(size != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::size.");
    values.PutLong(MediaColumn::MEDIA_SIZE, size);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicDisplayName(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string displayName = data.basicDisplayName;
    CHECK_AND_RETURN_RET_WARN_LOG(!displayName.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::displayName.");
    values.PutString(MediaColumn::MEDIA_NAME, displayName);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicMimeType(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string mimeType = data.basicMimeType;
    CHECK_AND_RETURN_RET_WARN_LOG(!mimeType.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::mimeType.");
    values.PutString(MediaColumn::MEDIA_MIME_TYPE, mimeType);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicDeviceName(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string deviceName = data.basicDeviceName;
    CHECK_AND_RETURN_RET(!deviceName.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::MEDIA_DEVICE_NAME, deviceName);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicFavorite(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t isFavorite = data.basicIsFavorite;
    CHECK_AND_RETURN_RET_WARN_LOG(isFavorite != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::isFavorite.");
    values.PutInt(PhotoColumn::MEDIA_IS_FAV, isFavorite);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicDateTrashed(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t isRecycle = data.basicIsRecycle;
    CHECK_AND_RETURN_RET_WARN_LOG(isRecycle != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::isRecycle.");
    if (isRecycle) {
        int64_t dataTrashed = data.basicRecycledTime;
        CHECK_AND_RETURN_RET_WARN_LOG(dataTrashed != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::dataTrashed.");
        values.PutLong(PhotoColumn::MEDIA_DATE_TRASHED, dataTrashed);
    } else {
        values.PutLong(PhotoColumn::MEDIA_DATE_TRASHED, 0);
    }
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicCloudId(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string cloudId = data.cloudId;
    CHECK_AND_RETURN_RET_WARN_LOG(!cloudId.empty(), E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::cloudId.");
    values.PutString(PhotoColumn::PHOTO_CLOUD_ID, cloudId);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicDescription(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string description = data.basicDescription;
    values.PutString(PhotoColumn::PHOTO_USER_COMMENT, description);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicFixLivePhoto(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t fileType = data.basicFileType;
    CHECK_AND_RETURN_RET_WARN_LOG(fileType != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::fileType.");
    int32_t movingPhotoEffectMode =
        static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 0));
    if (fileType == FILE_TYPE_LIVEPHOTO &&
        movingPhotoEffectMode != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        values.Put(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicMediaType(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t fileType = data.basicFileType;
    CHECK_AND_RETURN_RET_LOG(fileType != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::fileType.");
    int32_t mediaType = fileType == FILE_TYPE_VIDEO ? static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO)
                                                    : static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    values.PutInt(PhotoColumn::MEDIA_TYPE, mediaType);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicMetaDateModified(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int64_t metaDataModified = data.basicEditedTime;
    CHECK_AND_RETURN_RET_LOG(metaDataModified != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::metaDataModified.");

    // imputed value, may not be accurate
    values.PutLong(PhotoColumn::PHOTO_META_DATE_MODIFIED, metaDataModified);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicSubtype(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t fileType = data.basicFileType;
    CHECK_AND_RETURN_RET_LOG(fileType != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find basic::fileType.");
    if (fileType == FILE_TYPE_LIVEPHOTO) {
        MEDIA_INFO_LOG("current file is live photo");
        values.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
        return E_OK;
    }

    CHECK_AND_RETURN_RET_WARN_LOG(data.hasProperties, E_OK, "Data cannot find properties");
    std::string sourcePath = data.propertiesSourcePath;
    if (sourcePath.empty()) {
        values.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
        return E_OK;
    }

    int32_t subType = static_cast<int32_t>(PhotoSubType::DEFAULT);
    if (sourcePath.find("DCIM") != std::string::npos && sourcePath.find("Camera") != std::string::npos) {
        subType = static_cast<int32_t>(PhotoSubType::CAMERA);
    } else if (sourcePath.find("Screenshots") != std::string::npos) {
        subType = static_cast<int32_t>(PhotoSubType::SCREENSHOT);
    } else {
        subType = static_cast<int32_t>(PhotoSubType::DEFAULT);
    }
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, subType);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateBasicBurstCoverLevel(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    values.PutInt(PhotoColumn::PHOTO_BURST_COVER_LEVEL, static_cast<int32_t>(BurstCoverLevelType::DEFAULT));
    return E_OK;
}

int32_t CloudSyncConvert::CompensateEditDataExist(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t editDataExist = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::PHOTO_EDIT_DATA_EXIST, -1));
    CHECK_AND_RETURN_RET_WARN_LOG(
        editDataExist != -1, E_CLOUDSYNC_INVAL_ARG, "Cannot find attributes::editDataExist.");
    values.PutInt(PhotoColumn::PHOTO_EDIT_DATA_EXIST, editDataExist);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateCompressionQuality(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    int32_t compressionQuality = static_cast<int32_t>(GetDtoInt64Field(data, PhotoColumn::COMPRESSION_QUALITY, -1));
    CHECK_AND_RETURN_RET(compressionQuality != -1, E_CLOUDSYNC_INVAL_ARG);
    values.PutInt(PhotoColumn::COMPRESSION_QUALITY, compressionQuality);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateUniqueId(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string uniqueId = GetDtoStringField(data, PhotoColumn::UNIQUE_ID);
    CHECK_AND_RETURN_RET(!uniqueId.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(PhotoColumn::UNIQUE_ID, uniqueId);
    return E_OK;
}

int32_t CloudSyncConvert::CompensatePackageName(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string packageName = GetDtoStringField(data, MediaColumn::MEDIA_PACKAGE_NAME);
    CHECK_AND_RETURN_RET(!packageName.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.PutString(MediaColumn::MEDIA_PACKAGE_NAME, packageName);
    return E_OK;
}

int32_t CloudSyncConvert::TryCompensateValue(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET_WARN_LOG(data.hasProperties, E_OK, "Data cannot find properties");
    CHECK_AND_RETURN_RET_LOG(CompensatePropTitle(data, values) == E_OK, E_ERR, "CompensateTitle Error");
    CHECK_AND_RETURN_RET_LOG(CompensateBasicMediaType(data, values) == E_OK, E_ERR, "CompensateMediaType Error");
    CHECK_AND_RETURN_RET_LOG(CompensateBasicMetaDateModified(data, values) == E_OK, E_ERR, "MetaModified Error");
    CHECK_AND_RETURN_RET_LOG(CompensateBasicSubtype(data, values) == E_OK, E_ERR, "CompensateSubtype Error");

    // Prevent device-cloud inconsistency caused by the value of the PHOTO_BURST_COVER_LEVEL field out of range.
    CHECK_AND_RETURN_RET(CompensateBasicBurstCoverLevel(data, values) == E_OK, E_ERR);
    return E_OK;
}

int32_t CloudSyncConvert::ExtractAttributeValue(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET_WARN_LOG(data.hasAttributes, E_OK, "Data cannot find hasAttributes");
    CompensateAttTitle(data, values);
    CompensateAttMediaType(data, values);
    CompensateAttHidden(data, values);
    CompensateAttHiddenTime(data, values);
    CompensateAttRelativePath(data, values);
    CompensateAttVirtualPath(data, values);
    CompensateAttMetaDateModified(data, values);
    CompensateAttSubtype(data, values);
    CompensateAttBurstCoverLevel(data, values);
    CompensateAttBurstKey(data, values);
    CompensateAttDateYear(data, values);
    CompensateAttDateMonth(data, values);
    CompensateAttDateDay(data, values);
    CompensateAttShootingMode(data, values);
    CompensateAttShootingModeTag(data, values);
    CompensateAttDynamicRangeType(data, values);
    CompensateAttHdrMode(data, values);
    CompensateAttVideoMode(data, values);
    CompensateAttFrontCamera(data, values);
    CompensateAttXtStyleTemplateName(data, values);
    CompensateAttEditTime(data, values);
    CompensateAttOriginalSubtype(data, values);
    CompensateAttCoverPosition(data, values);
    CompensateAttIsRectificationCover(data, values);
    CompensateAttMovingPhotoEffectMode(data, values);
    CompensateAttSupportedWatermarkType(data, values);
    CompensateIsStylePhoto(data, values);
    CompensateAttStrongAssociation(data, values);
    CompensateSupportedDeferredEffects(data, values);
    CompensateDeferredEffectsStatus(data, values);
    CompensateEditDataExist(data, values);
    CompensateUniqueId(data, values);
    CompensatePackageName(data, values);
    // Safe Album: risk status for children's watch
    CompensateAttRiskStatus(data, values);
    CompensateAttIsCritical(data, values);
    CompensateCompressionQuality(data, values);
    CompensateAttIsShared(data, values);
    CompensateAttShareOwnerInfo(data, values);
    CompensateAttShareAlbumOwner(data, values);
    CompensateAttShareDateDay(data, values);
    CompensateAttShareGroup(data, values);
    CompensateAssetShareRisk(data, values);
    return E_OK;
}

int32_t CloudSyncConvert::ExtractCompatibleValue(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    /* extract value in first level*/
    CompensateBasicSize(data, values);
    CompensateBasicDisplayName(data, values);
    CompensateBasicMimeType(data, values);
    CompensateBasicDeviceName(data, values);
    CompensateBasicFavorite(data, values);
    CompensateBasicDateTrashed(data, values);
    CompensateBasicCloudId(data, values);
    CompensateBasicDescription(data, values);
    CompensateBasicFixLivePhoto(data, values);
    CompensateDuration(data, values);
    CompensateTimeInfo(data, values);

    /* extract value in properties*/
    CompensatePropOrientation(data, values);
    CompensatePropPosition(data, values);
    CompensatePropHeight(data, values);
    CompensatePropWidth(data, values);
    CompensatePropAspectRatio(data, values);
    CompensatePropSourcePath(data, values);
    // attributes HashMap
    CompensateAttributesHashMap(data, values);
    CompensateInt64FieldsHashMap(data, values);
    return E_OK;
}

bool CloudSyncConvert::RecordToValueBucket(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    if (!data.hasAttributes) {
        int32_t ret = TryCompensateValue(data, values);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "PullData lose key value, ret: %{public}d.", ret);
    } else {
        int32_t ret = ExtractAttributeValue(data, values);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "PullData do not have attributes set, need, ret: %{public}d.", ret);
        CHECK_AND_RETURN_RET_LOG(CompensatePropTitle(data, values) == E_OK, E_ERR, "CompensatePropTitle Error");
    }
    CHECK_AND_RETURN_RET_LOG(ExtractCompatibleValue(data, values) == E_OK, E_ERR, "ExtractCompatibleValue Error");
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttributesHashMap(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // compensate attributes HashMap here.
    CompensateDateAddedYearMonthDay(data, values);
    CompensatePhotoLcdSize(data, values);
    CompensateLivePhoto4DPair(data, values);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateDateAddedYearMonthDay(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    string dateAddedYear = GetDtoStringField(data, PhotoColumn::PHOTO_DATE_ADDED_YEAR);
    string dateAddedMonth = GetDtoStringField(data, PhotoColumn::PHOTO_DATE_ADDED_MONTH);
    string dateAddedDay = GetDtoStringField(data, PhotoColumn::PHOTO_DATE_ADDED_DAY);
    int64_t dateAdded = 0;
    MediaValuesBucketUtils::GetLong(values, MediaColumn::MEDIA_DATE_ADDED, dateAdded);
    if (!PhotoFileUtils::ValidateDateAddedYearMonthDay(dateAddedYear, dateAddedMonth, dateAddedDay, dateAdded)) {
        DateParts parts = PhotoFileUtils::ConstructDateAddedDateParts(dateAdded);
        dateAddedYear = parts.year;
        dateAddedMonth = parts.month;
        dateAddedDay = parts.day;
    }
    values.Put(PhotoColumn::PHOTO_DATE_ADDED_YEAR, dateAddedYear);
    values.Put(PhotoColumn::PHOTO_DATE_ADDED_MONTH, dateAddedMonth);
    values.Put(PhotoColumn::PHOTO_DATE_ADDED_DAY, dateAddedDay);
    return E_OK;
}

void CloudSyncConvert::HandleDateAddedYearMonthDay(int64_t originalDateAdded, int64_t dateAdded,
    NativeRdb::ValuesBucket &values)
{
    if (originalDateAdded != dateAdded) {
        const auto [dateAddedYear, dateAddedMonth, dateAddedDay] =
            PhotoFileUtils::ConstructDateAddedDateParts(dateAdded);
        values.Put(PhotoColumn::PHOTO_DATE_ADDED_YEAR, dateAddedYear);
        values.Put(PhotoColumn::PHOTO_DATE_ADDED_MONTH, dateAddedMonth);
        values.Put(PhotoColumn::PHOTO_DATE_ADDED_DAY, dateAddedDay);
    }
}

int32_t CloudSyncConvert::CompensateInt64FieldsHashMap(
    const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    // compensate attributes HashMap here.
    HandleMusicMasterModeStatus(data, values);
    HandleLivePhoto4dStatus(data, values);
    HandleXtStyleTemplateNumberStatus(data, values);
    return E_OK;
}

int32_t CloudSyncConvert::HandleXtStyleTemplateNumberStatus(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    auto it = pullData.int64fields.find(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER);
    CHECK_AND_RETURN_RET(it != pullData.int64fields.end(), E_OK);
    values.PutInt(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, static_cast<int32_t>(it->second));
    return E_OK;
}

int32_t CloudSyncConvert::HandleMusicMasterModeStatus(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    auto it = pullData.int64fields.find(PhotoColumn::MUSIC_MASTER_MODE);
    CHECK_AND_RETURN_RET(it != pullData.int64fields.end(), E_OK);
    values.PutInt(PhotoColumn::MUSIC_MASTER_MODE, static_cast<int32_t>(it->second));
    return E_OK;
}

int32_t CloudSyncConvert::HandleLivePhoto4dStatus(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    auto it = pullData.int64fields.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS);
    bool isValid = it != pullData.int64fields.end();
    CHECK_AND_RETURN_RET(isValid, E_OK);
    int64_t livePhoto4dStatus = it->second;
    int64_t maxStatus = static_cast<int64_t>(LivePhoto4dStatusType::TYPE_MAX_VALUE);
    int64_t minStatus = static_cast<int64_t>(LivePhoto4dStatusType::TYPE_MIN_VALUE);
    isValid = (livePhoto4dStatus <= maxStatus) && (livePhoto4dStatus >= minStatus);
    CHECK_AND_EXECUTE(isValid, livePhoto4dStatus = minStatus);
    // If local already has a 4D effect status (4-9) and cloud value is 0-4, skip cloud update
    // to protect the correct local value from being overwritten by inferior cloud value
    if (pullData.localPhotosPoOp.has_value()) {
        int32_t localStatus = pullData.localPhotosPoOp.value().livePhoto4dStatus.value_or(0);
        if (MediaFileUtils::IsLivePhoto4dEffect(localStatus) &&
            livePhoto4dStatus <= static_cast<int64_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D)) {
            MEDIA_INFO_LOG("HandleLivePhoto4dStatus: local status %{public}d is 4d effect and cloud status "
                "%{public}lld is 0-4, skip cloud update", localStatus, static_cast<long long>(livePhoto4dStatus));
            return E_OK;
        }
    }
    values.Put(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, livePhoto4dStatus);
    return E_OK;
}

int32_t CloudSyncConvert::CompensatePhotoLcdSize(const CloudMediaPullDataDto &data, NativeRdb::ValuesBucket &values)
{
    std::string lcdSize = GetDtoStringField(data, PhotoColumn::LCD_ASPECT_RATIO);
    CHECK_AND_RETURN_RET(!lcdSize.empty(), E_CLOUDSYNC_INVAL_ARG);
    values.Put(PhotoColumn::PHOTO_LCD_SIZE, lcdSize);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateLivePhoto4DPair(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    auto it = pullData.stringfields.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR);
    bool isValid = it != pullData.stringfields.end();
    CHECK_AND_RETURN_RET(isValid, E_OK);
    const std::string livePhoto4dPair = it->second;

    isValid = pullData.localPhotosPoOp.has_value();
    if (!isValid) { // 新增下行
        values.Put(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, livePhoto4dPair);
    } else { // 更新下行
        const PhotosPo &photoInfo = pullData.localPhotosPoOp.value();
        const std::string &localLivePhoto4dPair = photoInfo.livePhoto4DPair.value_or("");
        if (localLivePhoto4dPair.empty()) {
            values.Put(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, livePhoto4dPair);
        }
    }
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttIsShared(const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    int32_t isShared = static_cast<int32_t>(GetDtoInt64Field(pullData, PhotoColumn::PHOTO_IS_SHARED, 0));
    int32_t sceneType = CloudMediaContext::GetInstance().GetSceneType();
    CHECK_AND_RETURN_RET_WARN_LOG(sceneType == isShared, E_ERR,
        "sceneType:%{public}d inconsistent with attributesIsShared:%{public}d",
        sceneType, isShared);
    CHECK_AND_RETURN_RET(sceneType == static_cast<int32_t>(SceneType::SHARE), E_OK);
    values.PutInt(PhotoColumn::PHOTO_IS_SHARED, sceneType);
    values.PutInt(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceType::MEDIA_SHARE_ALBUM));
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttShareOwnerInfo(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET(pullData.sharePhotoDetailDtoOp.has_value(), E_OK);
    const auto &sharePhotoDetailDto = pullData.sharePhotoDetailDtoOp.value();
    values.PutString(PhotoColumn::PHOTO_SHARE_OWNER_INFO, sharePhotoDetailDto.attributesShareOwnerInfo);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttShareAlbumOwner(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET(pullData.sharePhotoDetailDtoOp.has_value(), E_OK);
    const auto &sharePhotoDetailDto = pullData.sharePhotoDetailDtoOp.value();
    values.PutString(PhotoColumn::PHOTO_SHARE_ALBUM_OWNER, sharePhotoDetailDto.attributesShareAlbumOwner);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttShareDateDay(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET(pullData.sharePhotoDetailDtoOp.has_value(), E_OK);
    const auto &sharePhotoDetailDto = pullData.sharePhotoDetailDtoOp.value();
    values.PutLong(PhotoColumn::PHOTO_SHARE_DATE_DAY, sharePhotoDetailDto.attributesShareDateDay);
    return E_OK;
}

int32_t CloudSyncConvert::CompensateAttShareGroup(
    const CloudMediaPullDataDto &pullData, NativeRdb::ValuesBucket &values)
{
    CHECK_AND_RETURN_RET(pullData.sharePhotoDetailDtoOp.has_value(), E_OK);
    const auto &sharePhotoDetailDto = pullData.sharePhotoDetailDtoOp.value();
    values.PutLong(PhotoColumn::PHOTO_SHARE_GROUP, sharePhotoDetailDto.attributesShareGroup);
    return E_OK;
}
}  // namespace OHOS::Media::CloudSync