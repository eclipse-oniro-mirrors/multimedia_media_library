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
#ifndef OHOS_MEDIA_REBUILD_ORIGINAL_METADATA_H
#define OHOS_MEDIA_REBUILD_ORIGINAL_METADATA_H

#include <memory>
#include <optional>
#include <sys/stat.h>

#include "medialibrary_meta_recovery.h"
#include "moving_photo_file_utils.h"

namespace OHOS::Media {
class Metadata;
struct RecoveryMovingPhotoMetadata {
    int64_t size = 0;
    int64_t localAssetSize = 0;
    int64_t modified = 0;
    int32_t duration = 0;
    std::optional<int64_t> coverPosition;

    bool MatchesMissingExtraVideo(int64_t imageBytes, int64_t videoBytes, int32_t durationMs, float coverMs) const
    {
        if (imageBytes <= 0 || videoBytes <= 0 || size <= imageBytes ||
            !MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(durationMs) || duration != durationMs ||
            !(coverMs > 0 && coverMs <= durationMs)) {
            return false;
        }
        // Require the video's own motion marker, in the same units used by MetadataExtractor.
        constexpr int32_t msToUs = 1000;
        const int64_t missingBytes = size - imageBytes - videoBytes;
        return (missingBytes == LIVE_TAG_LEN + PLAY_INFO_LEN || missingBytes == MIN_STANDARD_SIZE) &&
            coverPosition && *coverPosition > 0 && *coverPosition == static_cast<int64_t>(coverMs * msToUs);
    }
};

struct RecoveryOriginal {
    const std::string &path;
    const std::string &data;
    bool lake;
};

struct RecoveryMovingHints {
    int32_t subtype {0};
    int32_t effectMode {0};
    int32_t originalSubtype {0};
    int64_t dateTaken {0};
    std::string detailTime {};
};

int32_t CountRecoveryPhotos(const std::string &dataPath);
int32_t ReadRecoveryFileMetadata(const std::string &path, const struct stat &info,
    std::unique_ptr<Metadata> &metadata);
bool RecoveryFileUnchanged(const std::string &path, const struct stat &original);
bool ReadRecoveryMovingPhotoMetadata(const std::string &imagePath, const std::string &dataPath,
    const struct stat &imageInfo, RecoveryMovingPhotoMetadata &moving);
void ReadRecoveryAttachments(const std::string &dataPath, int64_t sourceModifiedMs, int64_t editTime,
    RecoveryValues &fields);
std::string RecoveryOriginalStamp(const RecoveryOriginal &original);
int32_t ReadVerifiedMediaValues(const RecoveryOriginal &original, const struct stat &info,
    const RecoveryMovingHints &hints, RecoveryValues &fields, int64_t &modified);
bool IsRecoveryMovingVideo(const std::string &video, const std::string &dataPath,
    bool checkRestoredPhoto = false);
bool HasRecoveryFieldMismatch(const nlohmann::json &metadata, const RecoveryValues &fields);
int32_t UpdateExistingRecoveryPhoto(const std::string &path, const RecoveryValues &fields);
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REBUILD_ORIGINAL_METADATA_H
