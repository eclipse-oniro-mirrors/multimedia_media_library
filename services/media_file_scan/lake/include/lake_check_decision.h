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
#ifndef LAKE_CHECK_DECISION_H
#define LAKE_CHECK_DECISION_H

#include <cstdint>
#include <string>

#include "consistency_check_data_types.h"

namespace OHOS::Media {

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

LakeFileStatus NormalizeLakeFileStatus(LakeFileStatus status);
LakeFileStatus CheckPhotoFileStatus(const std::string &path, int64_t expectedSize, bool isMovingPhotoAtData);
bool IsFileComplete(LakeFileStatus status);
LakeRepairAction DecideLakeAction(LakeFileStatus dataPathStatus, LakeFileStatus storagePathStatus,
    const ConsistencyCheck::PhotoRecord &record);
}
#endif // LAKE_CHECK_DECISION_H
