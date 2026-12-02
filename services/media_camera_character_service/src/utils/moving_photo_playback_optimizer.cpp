/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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

#define MLOG_TAG "MovingPhotoPlaybackOptimizer"

#include "moving_photo_playback_optimizer.h"

#include <cmath>

#include "file_asset.h"
#include "media_edit_utils.h"
#include "media_image_framework_utils.h"
#include "media_log.h"
#include "media_pure_file_utils.h"
#include "medialibrary_errno.h"
#include "moving_photo_cover_time_utils.h"
#include "moving_photo_file_utils.h"
#include "photo_file_utils.h"

namespace OHOS {
namespace Media {
namespace {
constexpr float COVER_TIME_EPSILON = 0.001f;

bool IsLocalMovingPhoto(const std::shared_ptr<FileAsset> &fileAsset, bool isMovingPhoto)
{
    if (fileAsset == nullptr || !isMovingPhoto) {
        return false;
    }
    return !fileAsset->GetPath().empty();
}
bool IsEditedMovingPhoto(const std::shared_ptr<FileAsset> &fileAsset)
{
    std::string path = fileAsset->GetPath();
    bool hasEditDataCamera = MediaPureFileUtils::IsFileExists(MediaEditUtils::GetEditDataCameraPath(path));
    int32_t editDataExist = static_cast<int32_t>(
        MediaPureFileUtils::IsFileExists(MediaEditUtils::GetEditDataSourcePath(path)));
    return PhotoFileUtils::HasSource(hasEditDataCamera, fileAsset->GetPhotoEditTime(),
        fileAsset->GetMovingPhotoEffectMode(), fileAsset->GetPhotoSubType(), editDataExist);
}

int32_t GetCoverOffset(double &offsetMs, const std::string &displayPath, const std::string &editSourcePath)
{
    int32_t ret = MediaImageFrameWorkUtils::GetCoverOffsetFromImage(displayPath, offsetMs);
    MEDIA_INFO_LOG("CoverOffsetProbe: display read, ret:%{public}d, path:%{private}s", ret, displayPath.c_str());
    if (ret == E_OK) {
        return E_OK;
    }
    if (!editSourcePath.empty() && MediaPureFileUtils::IsFileExists(editSourcePath)) {
        ret = MediaImageFrameWorkUtils::GetCoverOffsetFromImage(editSourcePath, offsetMs);
        MEDIA_INFO_LOG("CoverOffsetProbe: editSource read, ret:%{public}d, path:%{private}s",
            ret, editSourcePath.c_str());
    }
    return ret;
}

int32_t ReadCoverTime(const std::string &videoPath, float &coverTime)
{
    coverTime = 0.0f;
    int32_t ret = MovingPhotoFileUtils::GetCoverTimeFromVideoMeta(videoPath, coverTime);
    if (ret != E_OK) {
        MEDIA_WARN_LOG("Failed to read covertime, video: %{private}s, ret: %{public}d",
            videoPath.c_str(), ret);
        return ret;
    }
    return coverTime > 0.0f ? E_OK : E_INVALID_VALUES;
}

void RefreshVideoIfNeeded(const std::string &videoPath, double offsetMs)
{
    if (!MediaPureFileUtils::IsFileExists(videoPath)) {
        MEDIA_INFO_LOG("Moving photo video not exist, skip: %{private}s", videoPath.c_str());
        return;
    }
    float oldCoverTime = 0.0f;
    int32_t ret = ReadCoverTime(videoPath, oldCoverTime);
    if (ret != E_OK) {
        return;
    }
    int32_t duration = MovingPhotoFileUtils::GetMovingPhotoVideoDuration(videoPath);
    if (duration <= 0) {
        MEDIA_WARN_LOG("Invalid video duration, video: %{private}s, duration: %{public}d",
            videoPath.c_str(), duration);
        return;
    }
    float newCoverTime = 0.0f;
    ret = MovingPhotoFileUtils::CalculateCoverTimeWithOffset(oldCoverTime, offsetMs, duration, newCoverTime);
    if (ret != E_OK) {
        MEDIA_WARN_LOG("New covertime out of range, video: %{private}s, old: %{public}f, offset: %{public}f,"
            " duration: %{public}d", videoPath.c_str(), oldCoverTime, offsetMs, duration);
        return;
    }
    MEDIA_INFO_LOG("Refresh covertime before: %{public}f, offset: %{public}f, after: %{public}f,"
        " duration: %{public}d, video: %{private}s", oldCoverTime, offsetMs, newCoverTime, duration,
        videoPath.c_str());
    ret = MovingPhotoCoverTimeUtils::RewriteCoverTime(videoPath, newCoverTime);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("Failed to rewrite covertime, video: %{private}s, ret: %{public}d",
            videoPath.c_str(), ret);
        return;
    }
    MEDIA_INFO_LOG("Rewrite covertime success, video: %{private}s, old: %{public}f, new: %{public}f",
        videoPath.c_str(), oldCoverTime, newCoverTime);
}

bool ReadEditedCoverTimes(const std::string &originalVideoPath, const std::string &effectVideoPath,
    float &originalCoverTime, float &effectCoverTime)
{
    return ReadCoverTime(originalVideoPath, originalCoverTime) == E_OK &&
           ReadCoverTime(effectVideoPath, effectCoverTime) == E_OK;
}

void ApplyRefreshAction(MovingPhotoPlaybackOptimizer::RefreshAction action, const std::string &displayPath,
    const std::string &sourceVideoPath, const std::string &displayVideoPath, double offsetMs)
{
    switch (action) {
        case MovingPhotoPlaybackOptimizer::RefreshAction::DISPLAY_ONLY:
            // 场景①：未编辑，显示视频即原视频
            RefreshVideoIfNeeded(displayVideoPath, offsetMs);
            break;
        case MovingPhotoPlaybackOptimizer::RefreshAction::SOURCE_ONLY:
            // 场景③：仅改原视频（编辑源），不动效果视频与数据库
            MEDIA_INFO_LOG("Refresh source video only: %{private}s", displayPath.c_str());
            RefreshVideoIfNeeded(sourceVideoPath, offsetMs);
            break;
        case MovingPhotoPlaybackOptimizer::RefreshAction::BOTH:
            // 场景②：原视频与效果视频均刷新
            RefreshVideoIfNeeded(sourceVideoPath, offsetMs);
            RefreshVideoIfNeeded(displayVideoPath, offsetMs);
            break;
        default:
            MEDIA_INFO_LOG("No video needs refresh: %{private}s", displayPath.c_str());
            break;
    }
}
} // namespace

void MovingPhotoPlaybackOptimizer::ApplyCoverOffsetOnPhotoSecondStage(
    const std::shared_ptr<FileAsset> &fileAsset, bool isMovingPhoto)
{
    if (!IsLocalMovingPhoto(fileAsset, isMovingPhoto)) {
        MEDIA_DEBUG_LOG("Not local moving photo, skip, isMovingPhoto: %{public}d, fileAsset null: %{public}d,"
            " path empty: %{public}d", static_cast<int32_t>(isMovingPhoto),
            static_cast<int32_t>(fileAsset == nullptr),
            static_cast<int32_t>(fileAsset != nullptr && fileAsset->GetPath().empty()));
        return;
    }
    std::string displayPath = fileAsset->GetPath();
    std::string editSourcePath = MediaEditUtils::GetEditDataSourcePath(displayPath);
    double offsetMs = 0.0;
    int32_t ret = GetCoverOffset(offsetMs, displayPath, editSourcePath);
    if (ret != E_OK) {
        MEDIA_INFO_LOG("No cover offset in image exif, skip: %{private}s", displayPath.c_str());
        return;
    }
    if (std::fabs(offsetMs) < COVER_TIME_EPSILON) {
        MEDIA_INFO_LOG("Cover offset is zero, skip: %{private}s", displayPath.c_str());
        return;
    }
    MEDIA_INFO_LOG("Cover offset read success, offset: %{public}f ms, image: %{private}s",
        offsetMs, displayPath.c_str());

    std::string displayVideoPath = MovingPhotoFileUtils::GetMovingPhotoVideoPath(displayPath);
    std::string sourceVideoPath = MovingPhotoFileUtils::GetMovingPhotoVideoPath(editSourcePath);
    bool isEdited = IsEditedMovingPhoto(fileAsset);
    bool sourceExists = MediaPureFileUtils::IsFileExists(sourceVideoPath);
    bool displayExists = MediaPureFileUtils::IsFileExists(displayVideoPath);
    float sourceCoverTime = 0.0f;
    float displayCoverTime = 0.0f;
    if (isEdited && sourceExists && displayExists &&
        !ReadEditedCoverTimes(sourceVideoPath, displayVideoPath, sourceCoverTime, displayCoverTime)) {
        MEDIA_WARN_LOG("Failed to read covertime of edited moving photo, skip: %{private}s",
            displayPath.c_str());
        return;
    }
    auto action = DecideRefreshAction(isEdited, sourceExists, displayExists, sourceCoverTime,
        displayCoverTime);
    MEDIA_INFO_LOG("Refresh action: %{public}d, edited: %{public}d, sourceExists: %{public}d,"
        " displayExists: %{public}d, image: %{private}s", static_cast<int32_t>(action),
        static_cast<int32_t>(isEdited), static_cast<int32_t>(sourceExists),
        static_cast<int32_t>(displayExists), displayPath.c_str());
    ApplyRefreshAction(action, displayPath, sourceVideoPath, displayVideoPath, offsetMs);
}

MovingPhotoPlaybackOptimizer::RefreshAction MovingPhotoPlaybackOptimizer::DecideRefreshAction(bool isEdited,
    bool sourceExists, bool displayExists, float sourceCoverTime, float displayCoverTime)
{
    if (!isEdited) {
        // 场景①：未编辑时显示视频即原视频，刷新后由扫描刷新 cover_position
        return displayExists ? RefreshAction::DISPLAY_ONLY : RefreshAction::NONE;
    }
    // 场景④（只有效果视频）与“已编辑但只有原视频”均属异常态，不处理
    if (!sourceExists || !displayExists) {
        return RefreshAction::NONE;
    }
    if (sourceCoverTime <= 0.0f || displayCoverTime <= 0.0f) {
        return RefreshAction::NONE;
    }
    // 场景②：covertime 一致，原视频与效果视频都刷新；
    // 场景③：covertime 不一致（用户重选过封面帧），仅改原视频文件，不动效果视频与数据库
    if (std::fabs(sourceCoverTime - displayCoverTime) < COVER_TIME_EPSILON) {
        return RefreshAction::BOTH;
    }
    return RefreshAction::SOURCE_ONLY;
}
} // namespace Media
} // namespace OHOS
