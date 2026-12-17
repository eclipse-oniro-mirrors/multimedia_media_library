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

#ifndef FRAMEWORKS_INNERKITSIMPL_MEDIA_LIBRARY_INCLUDE_MEDIA_EDIT_UTILS_H
#define FRAMEWORKS_INNERKITSIMPL_MEDIA_LIBRARY_INCLUDE_MEDIA_EDIT_UTILS_H

#include <string>

namespace OHOS::Media {
#define EXPORT __attribute__ ((visibility ("default")))
class MediaEditUtils {
public:
    EXPORT static std::string GetEditDataDirForCloud(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetEditDataDirForLocal(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetEditDataPath(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetEditDataCameraPath(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetTransCodePath(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetEditDataSourcePath(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetEditDataSourceBackPath(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetEditDataTempPath(const std::string &photoPath, int32_t userId = -1);
    EXPORT static std::string GetEditDataSourceTempPath(const std::string &photoPath, int32_t userId = -1);
    EXPORT static bool IsEditDataSourceBackExists(const std::string &photoPath, int32_t userId = -1);
    EXPORT static bool IsCameraEditDataPath(const std::string &editDataPath);
    EXPORT static bool HasEditData(int64_t editTime);
    EXPORT static std::string GetEnhancementTempMovingPhotoVideoPath(const std::string& photoPath, int32_t userId = -1);
    EXPORT static std::string GetEnhancementTempLivePhotoImagePath(const std::string& photoPath, int32_t userId = -1);
    EXPORT static bool CheckAndCreateEditDataDir(const std::string& photoPath);

    EXPORT static std::string GetCacheDirForCloud(const std::string& photoPath, int32_t userId = -1);
    EXPORT static std::string GetCacheDirForLocal(const std::string& photoPath, int32_t userId = -1);

    /**
     * @brief 判断给定路径是否为子弹时间兜底转码文件
     * 文件名前缀：livephoto_4d_transcode_（命中 livephoto_4d_transcode_video.mp4 等）
     * 注：返工后仅生成 video；image/extraData 不再生成，前缀匹配仍兼容历史路径用于清理与克隆跳过判断。
     * @param path 待判断路径
     * @return true 是子弹时间兜底文件；false 不是
     */
    EXPORT static bool IsLivePhoto4dTranscodeFile(const std::string &path);
};
} // namespace OHOS::Media

#endif // FRAMEWORKS_INNERKITSIMPL_MEDIA_LIBRARY_INCLUDE_MEDIA_EDIT_UTILS_H