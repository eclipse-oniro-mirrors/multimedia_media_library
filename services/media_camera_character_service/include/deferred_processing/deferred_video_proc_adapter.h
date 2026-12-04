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

#ifndef FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_DEFERRED_VIDEO_PROC_ADAPTER_H
#define FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_DEFERRED_VIDEO_PROC_ADAPTER_H

#include <string>
#include <vector>

#ifdef ABILITY_CAMERA_SUPPORT
#include "deferred_proc_session/deferred_video_proc_session.h"
#include "dps_metadata_info.h"
#endif

namespace OHOS {
namespace Media {
#define EXPORT __attribute__ ((visibility ("default")))
#ifdef ABILITY_CAMERA_SUPPORT
class DeferredVideoProcessingAdapter : public RefBase {
#else
class DeferredVideoProcessingAdapter {
#endif
public:
    EXPORT DeferredVideoProcessingAdapter();
    EXPORT virtual ~DeferredVideoProcessingAdapter();

    EXPORT virtual void BeginSynchronize();
    EXPORT virtual void EndSynchronize();
    void AddVideo(const std::string &videoId, const std::vector<std::string> &srcPath,
        const std::string &sharedTemp1Path, const std::string &sharedTemp2Path, const std::string &moviePath);
    void AddVideo(const std::string &videoId, const std::vector<std::string> &srcPath,
        const std::string &sharedTemp1Path, const std::string &sharedTemp2Path);
#ifdef ABILITY_CAMERA_SUPPORT
    void AddVideo(const std::string &videoId, const std::vector<std::string> &srcPaths,
        const std::vector<std::string> &srcImagePaths, const std::vector<std::string> &tempPaths,
        const CameraStandard::DpsMetadata &metadata);
#endif
    EXPORT virtual void RemoveVideo(const std::string &videoId, const bool isRestorable = true);
    EXPORT void RestoreVideo(const std::string &videoId);
    EXPORT void ProcessVideo(const std::string &appName, const std::string &videoId);
    EXPORT void CancelProcessVideo(const std::string &videoId);

private:
#ifdef ABILITY_CAMERA_SUPPORT
    sptr<CameraStandard::DeferredVideoProcSession> deferredVideoProcSession_;
#endif
};
} // namespace Media
} // namespace OHOS
#endif // FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_DEFERRED_VIDEO_PROC_ADAPTER_H