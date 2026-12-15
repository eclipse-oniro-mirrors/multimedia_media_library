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

#define MLOG_TAG "MediaEditUtils"

#include "media_edit_utils.h"

#include "media_log.h"
#include "media_string_utils.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#include "media_file_utils.h"

using namespace std;

namespace OHOS::Media {
std::string MediaEditUtils::GetEditDataDirForCloud(const string& photoPath, int32_t userId)
{
    if (!MediaPathUtils::CheckFilesPath(MediaPathType::CLOUD_FILES, photoPath, AdaptAccount::YES)) {
        return "";
    }
    std::string rootCloudFilesDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES);
    std::string cloudEditDataDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_EDIT_DATA, AdaptAccount::YES);
    return MediaPathUtils::AppendUserId(cloudEditDataDir, userId) + photoPath.substr(rootCloudFilesDir.length());
}

std::string MediaEditUtils::GetEditDataDirForLocal(const string& photoPath, int32_t userId)
{
    if (!MediaPathUtils::CheckFilesPath(MediaPathType::LOCAL_FILES, photoPath, AdaptAccount::YES)) {
        return "";
    }
    std::string rootMediaFilesDir = MediaPathUtils::GetDir(MediaPathType::LOCAL_FILES, AdaptAccount::YES);
    std::string cloudEditDataDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_EDIT_DATA, AdaptAccount::YES);
    return MediaPathUtils::AppendUserId(cloudEditDataDir, userId) + photoPath.substr(rootMediaFilesDir.length());
}

std::string MediaEditUtils::GetCacheDirForCloud(const string& photoPath, int32_t userId)
{
    if (!MediaPathUtils::CheckFilesPath(MediaPathType::CLOUD_FILES, photoPath, AdaptAccount::YES)) {
        return "";
    }
    std::string rootCloudFilesDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES);
    std::string cloudCacheDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_CACHE, AdaptAccount::YES);
    return MediaPathUtils::AppendUserId(cloudCacheDir, userId) + photoPath.substr(rootCloudFilesDir.length());
}

std::string MediaEditUtils::GetCacheDirForLocal(const string& photoPath, int32_t userId)
{
    if (!MediaPathUtils::CheckFilesPath(MediaPathType::LOCAL_FILES, photoPath, AdaptAccount::YES)) {
        return "";
    }
    std::string rootMediaFilesDir = MediaPathUtils::GetDir(MediaPathType::LOCAL_FILES, AdaptAccount::YES);
    std::string cloudCacheDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_CACHE, AdaptAccount::YES);
    return MediaPathUtils::AppendUserId(cloudCacheDir, userId) + photoPath.substr(rootMediaFilesDir.length());
}

string MediaEditUtils::GetEditDataPath(const string& photoPath, int32_t userId)
{
    string parentPath = GetEditDataDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/editdata";
}

string MediaEditUtils::GetEditDataCameraPath(const string& photoPath, int32_t userId)
{
    string parentPath = GetEditDataDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/editdata_camera";
}

bool MediaEditUtils::IsCameraEditDataPath(const std::string& editDataPath)
{
    // 仅判断路径是否为 editdata_camera 文件。
    const std::string cameraEditDataFileName = "editdata_camera";
    bool isCameraEditDataPath = MediaPathUtils::GetFileName(editDataPath) == cameraEditDataFileName;
    MEDIA_DEBUG_LOG("IsCameraEditDataPath: %{public}d, path: %{private}s",
        isCameraEditDataPath, editDataPath.c_str());
    return isCameraEditDataPath;
}

std::string MediaEditUtils::GetTransCodePath(const std::string &photoPath, int32_t userId)
{
    std::string parentPath = GetEditDataDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/transcode.jpg";
}

string MediaEditUtils::GetEditDataSourcePath(const string& photoPath, int32_t userId)
{
    string parentPath = GetEditDataDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/source." + MediaPathUtils::GetExtension(photoPath);
}

string MediaEditUtils::GetEditDataSourceBackPath(const string& photoPath, int32_t userId)
{
    string parentPath = GetEditDataDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/source_back." + MediaPathUtils::GetExtension(photoPath);
}

string MediaEditUtils::GetEditDataTempPath(const string &photoPath, int32_t userId)
{
    string parentPath = GetEditDataDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/photo_temp." + MediaPathUtils::GetExtension(photoPath);
}

string MediaEditUtils::GetEditDataSourceTempPath(const string& photoPath, int32_t userId)
{
    string parentPath = GetEditDataDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/source_temp." + MediaPathUtils::GetExtension(photoPath);
}

bool MediaEditUtils::IsEditDataSourceBackExists(const std::string &photoPath, int32_t userId)
{
    string editDataSourceBackPath = GetEditDataSourceBackPath(photoPath);
    return MediaPureFileUtils::IsFileExists(editDataSourceBackPath);
}

bool MediaEditUtils::HasEditData(int64_t editTime)
{
    return editTime > 0;
}

string MediaEditUtils::GetEnhancementTempMovingPhotoVideoPath(const string& photoPath, int32_t userId)
{
    string parentPath = GetCacheDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    if (!MediaFileUtils::IsDirExists(parentPath) && !MediaPureFileUtils::CreateDirectory(parentPath)) {
        MEDIA_ERR_LOG("Cannot create dir %{private}s, errno %{public}d", parentPath.c_str(), errno);
        return "";
    }
    return parentPath + "/enhancement_temp_video.mp4";
}

string MediaEditUtils::GetEnhancementTempLivePhotoImagePath(const string& photoPath, int32_t userId)
{
    string parentPath = GetCacheDirForCloud(photoPath, userId);
    if (parentPath.empty()) {
        return "";
    }
    if (!MediaFileUtils::IsDirExists(parentPath) && !MediaPureFileUtils::CreateDirectory(parentPath)) {
        MEDIA_ERR_LOG("Cannot create dir %{private}s, errno %{public}d", parentPath.c_str(), errno);
        return "";
    }
    return parentPath + "/enhancement_temp_image." + MediaPathUtils::GetExtension(photoPath);
}

bool MediaEditUtils::CheckAndCreateEditDataDir(const string& photoPath)
{
    string editDataDirPath = MediaEditUtils::GetEditDataDirForCloud(photoPath);
    if (!MediaFileUtils::IsDirExists(editDataDirPath)) {
        if (!MediaPureFileUtils::CreateDirectory(editDataDirPath)) {
            MEDIA_ERR_LOG("Create edit data directory %{public}s failed", editDataDirPath.c_str());
            return false;
        }
    }
    return true;
}

bool MediaEditUtils::IsLivePhoto4dTranscodeFile(const std::string &path)
{
    // 子弹时间兜底文件名前缀：livephoto_4d_transcode_（返工后仅生成 video；image/extraData 不再生成，
    // 前缀匹配兼容历史路径用于清理与克隆跳过判断）
    static const std::string LIVE_PHOTO_4D_TRANSCODE_PREFIX = "livephoto_4d_transcode_";
    if (path.empty()) {
        return false;
    }
    // 提取文件名部分（最后一个 '/' 之后的内容）
    size_t pos = path.find_last_of('/');
    std::string fileName = (pos == std::string::npos) ? path : path.substr(pos + 1);
    return fileName.find(LIVE_PHOTO_4D_TRANSCODE_PREFIX) == 0;
}
} // namespace OHOS::Media