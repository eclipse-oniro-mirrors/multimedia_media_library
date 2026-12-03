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
#include "lake_check_decision.h"

#include "media_file_utils.h"
#include "media_log.h"
#include "medialibrary_db_const.h"
#include "moving_photo_file_utils.h"
#include "userfile_manager_types.h"

namespace OHOS::Media {

LakeFileStatus NormalizeLakeFileStatus(LakeFileStatus status)
{
    return (status == LakeFileStatus::SIZE_ZERO) ? LakeFileStatus::NOT_EXIST : status;
}

LakeFileStatus CheckPhotoFileStatus(const std::string &path, int64_t expectedSize, bool isMovingPhotoAtData)
{
    FileStatInfo statInfo;
    if (!MediaFileUtils::GetFileStat(path, statInfo) || !statInfo.exists) {
        return LakeFileStatus::NOT_EXIST;
    }
    int64_t diskSize = statInfo.size;
    diskSize = isMovingPhotoAtData ? static_cast<int64_t>(MovingPhotoFileUtils::GetMovingPhotoSize(path)) : diskSize;
    if (diskSize == 0) {
        return LakeFileStatus::SIZE_ZERO;
    }
    if (diskSize == expectedSize) {
        return LakeFileStatus::SIZE_MATCH;
    }
    return LakeFileStatus::SIZE_MISMATCH;
}

bool IsFileComplete(LakeFileStatus status)
{
    return status == LakeFileStatus::SIZE_MATCH;
}

LakeRepairAction DecideLakeAction(LakeFileStatus dataPathStatus, LakeFileStatus storagePathStatus,
    const ConsistencyCheck::PhotoRecord &record)
{
    LakeFileStatus normalizedDataStatus = NormalizeLakeFileStatus(dataPathStatus);
    LakeFileStatus normalizedStoragePathStatus = NormalizeLakeFileStatus(storagePathStatus);

    bool dataPathMatch = (normalizedDataStatus == LakeFileStatus::SIZE_MATCH);
    bool storagePathMatch = (normalizedStoragePathStatus == LakeFileStatus::SIZE_MATCH);
    bool dataPathExists = (normalizedDataStatus != LakeFileStatus::NOT_EXIST);
    bool storagePathExists = (normalizedStoragePathStatus != LakeFileStatus::NOT_EXIST);

    if (dataPathMatch && storagePathMatch) {
        return (record.fileSourceType == static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE))
            ? LakeRepairAction::DEDUP_KEEP_STORAGE
            : LakeRepairAction::DEDUP_KEEP_DATA;
    }
    if (dataPathMatch) {
        return LakeRepairAction::DEDUP_KEEP_DATA;
    }
    if (storagePathMatch) {
        return LakeRepairAction::DEDUP_KEEP_STORAGE;
    }
    if (!dataPathExists && !storagePathExists) {
        if (record.position == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD) &&
            !record.cloudId.empty()) {
            return LakeRepairAction::DEMOTE_TO_CLOUD;
        }
        return LakeRepairAction::DELETE_ROW;
    }
    return LakeRepairAction::SKIP_MESSY;
}
} // namespace OHOS::Media
