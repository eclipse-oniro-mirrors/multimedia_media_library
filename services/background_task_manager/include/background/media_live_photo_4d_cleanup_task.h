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

#ifndef OHOS_MEDIA_BACKGROUND_MEDIA_LIVE_PHOTO_4D_CLEANUP_TASK_H
#define OHOS_MEDIA_BACKGROUND_MEDIA_LIVE_PHOTO_4D_CLEANUP_TASK_H

#include <cstdint>
#include <string>
#include <vector>

#include "i_media_background_task.h"

namespace OHOS::Media::Background {
#define EXPORT __attribute__ ((visibility ("default")))

// 24h 清理周期（毫秒）
constexpr int64_t LIVE_PHOTO_4D_CLEANUP_THRESHOLD_MS = 24LL * 60 * 60 * 1000; // 24h
// 单批扫描上限
constexpr int32_t LIVE_PHOTO_4D_CLEANUP_BATCH_SIZE = 100;

/**
 * @brief 子弹时间兜底文件清理记录（查询结果）
 */
struct LivePhoto4dCleanupEntry {
    int32_t fileId = 0;
    std::string photoPath;
    int32_t userId = -1;
    int64_t transcodeTime = 0;
};

/**
 * @brief 子弹时间兜底文件 24h 清理任务
 *
 * 清理条件：当前时间 - transcodeTime ≥ 24h，与 file_active 状态无关（0 或 1 均清理）。
 * 仅删除 video 兜底文件；图片文件复用 HEIF 兜底，由原兜底清理逻辑管理。
 * 清理后重置 Photos 表 5 字段。
 * 低优先级后台执行，不阻塞主线程（项目宪法）。
 */
class EXPORT MediaLivePhoto4dCleanupTask : public IMediaBackGroundTask {
public:
    virtual ~MediaLivePhoto4dCleanupTask() = default;

public:
    bool Accept() override;
    void Execute() override;

    // 暴露供单元测试
    int32_t ExecuteCleanup();
    int32_t DeleteDuplicateFiles(const std::string &photoPath, int32_t userId);

private:
    int32_t QueryExpiredRecords(int64_t nowMs, std::vector<LivePhoto4dCleanupEntry> &entries);
    void CleanupOneRecord(const LivePhoto4dCleanupEntry &entry);
};
}  // namespace OHOS::Media::Background
#endif  // OHOS_MEDIA_BACKGROUND_MEDIA_LIVE_PHOTO_4D_CLEANUP_TASK_H
