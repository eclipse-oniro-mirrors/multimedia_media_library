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

#ifndef FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_INCLUDE_MOVING_PHOTO_PLAYBACK_OPTIMIZER_H
#define FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_INCLUDE_MOVING_PHOTO_PLAYBACK_OPTIMIZER_H

#include <memory>

namespace OHOS {
namespace Media {
class FileAsset;
#define EXPORT __attribute__ ((visibility ("default")))

class EXPORT MovingPhotoPlaybackOptimizer {
public:
    enum class RefreshAction {
        NONE = 0,
        DISPLAY_ONLY,   // 场景①：未编辑，只有显示视频（即原视频），刷新后由扫描更新 DB
        SOURCE_ONLY,    // 场景③：已编辑且 covertime 不一致，仅刷新编辑源（原视频）文件
        BOTH,           // 场景②：已编辑且 covertime 一致，原视频与效果视频均刷新
    };

    MovingPhotoPlaybackOptimizer() = delete;
    ~MovingPhotoPlaybackOptimizer() = delete;

    /**
     * @brief 图片二阶段高质量图落盘后调用：读取图片 EXIF offset，刷新动图视频 covertime。
     *        tag 缺失、视频未落盘、越界等场景静默跳过，不阻断图片落盘与扫描。
     * @param isMovingPhoto 是否动图，由调用方传入（二阶段 FileAsset 未查询 subtype 字段，不能以此判定）
     */
    static void ApplyCoverOffsetOnPhotoSecondStage(const std::shared_ptr<FileAsset> &fileAsset,
        bool isMovingPhoto);

    /**
     * @brief 根据编辑态与“原视频/效果视频”是否存在、covertime 关系决定刷新范围（供单测验证分支）。
     *        未编辑时显示视频即原视频；已编辑时编辑源为原视频、显示视频为效果视频。
     */
    static RefreshAction DecideRefreshAction(bool isEdited, bool sourceExists, bool displayExists,
        float sourceCoverTime, float displayCoverTime);
};
} // namespace Media
} // namespace OHOS

#endif // FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_INCLUDE_MOVING_PHOTO_PLAYBACK_OPTIMIZER_H
