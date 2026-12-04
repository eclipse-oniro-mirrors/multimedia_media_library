/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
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
 
#ifndef OHOS_MEDIA_BACKGROUND_MEDIA_MOVING_PHOTO_DIRTY_DATA_CORRECT_TASK_H
#define OHOS_MEDIA_BACKGROUND_MEDIA_MOVING_PHOTO_DIRTY_DATA_CORRECT_TASK_H
 
#include <cstdint>
#include <string>
#include <unordered_set>
 
#include "i_media_background_task.h"
#include "medialibrary_unistore_manager.h"
// LCOV_EXCL_START
namespace OHOS::Media::Background {
 
class MediaMovingPhotoDirtyDataCorrectTask : public IMediaBackGroundTask {
public:
    MediaMovingPhotoDirtyDataCorrectTask() = default;
    virtual ~MediaMovingPhotoDirtyDataCorrectTask() = default;
 
    bool Accept() override;
    void Execute() override;
 
private:
    // D2: single batch size of one query round
    static constexpr int32_t BATCH_SIZE = 10;
    // D2: max iteration count of one Execute, avoid dead loop
    static constexpr int32_t MAX_ITERATION = 5;
 
    std::shared_ptr<NativeRdb::ResultSet> QueryDirtyData();
    bool IsMovingPhotoDirtyData(const std::string &path);
    bool ProcessOneFile(const int32_t fileId, const std::string &path, const int64_t coverPosition);
    bool ExtractAndEncodeFrame(const std::string &path, const int64_t coverPosition,
        const std::string &tempPath);
    bool CopySourceImage(const std::string &path, const std::string &tempPath);
    bool ApplyCameraEditData(const std::string &path, const std::string &tempPath);
    bool MoveVideoToTarget(const std::string &path, std::string &movedTo);
    void TriggerFileScan(const std::string &path);
 
    // D6: failed file id set, skip them in the rest of this task lifecycle
    std::unordered_set<int32_t> failedIds_;
};
}  // namespace OHOS::Media::Background
#endif  // OHOS_MEDIA_BACKGROUND_MEDIA_MOVING_PHOTO_DIRTY_DATA_CORRECT_TASK_H
// LCOV_EXCL_STOP