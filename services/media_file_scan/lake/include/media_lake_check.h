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
#ifndef MEDIA_LAKE_CHECK_H
#define MEDIA_LAKE_CHECK_H

#include <cstdint>
#include <vector>
#include <functional>

#include "consistency_check_data_types.h"
#include "file_const.h"

namespace OHOS::Media {
namespace AccurateRefresh {
class AssetAccurateRefresh;
}

enum class LakeFileStatus {
    NOT_EXIST,
    SIZE_ZERO,
    SIZE_MATCH,
    SIZE_MISMATCH,
};

enum class LakeRepairAction {
    NONE,
    NORMALIZE_TO_LAKE,
    NORMALIZE_TO_DATA,
    DEDUP_KEEP_STORAGE,
    DEDUP_KEEP_DATA,
    DEMOTE_TO_CLOUD,
    DELETE_ROW,
    SKIP_MESSY,
};

void CheckAndIfNeedDeleteAssets(int32_t albumId, const std::vector<int32_t>& scannerFileIds, int32_t& deleteNum);
bool CheckAndIfNeedDeletePhotoAlbum(int32_t& deletePhotoAlbumNum, std::function<bool()> isInterrupted);
void ClearLakeAlbum();

bool MediaInLakeNeedCheck();
void MediaInLakeSetCheckFinish();

LakeFileStatus NormalizeLakeFileStatus(LakeFileStatus status);
LakeFileStatus CheckPhotoFileStatus(const std::string &path, int64_t expectedSize, bool isMovingPhotoAtData);
bool IsFileComplete(LakeFileStatus status);
LakeRepairAction DecideLakeAction(LakeFileStatus dataPathStatus, LakeFileStatus storagePathStatus,
    const ConsistencyCheck::PhotoRecord &record);
std::vector<ConsistencyCheck::PhotoRecord> GetLakePhotoRecords(int32_t lastFileId, int32_t batchSize);
int32_t RepairLakePhoto(AccurateRefresh::AssetAccurateRefresh &assetRefresh,
    const ConsistencyCheck::PhotoRecord &record);
}
#endif // MEDIA_LAKE_CHECK_H
