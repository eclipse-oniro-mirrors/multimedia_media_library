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

#ifndef FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_INCLUDE_VISION_PET_FACE_COLUMN_H
#define FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_INCLUDE_VISION_PET_FACE_COLUMN_H

#include "vision_column_comm.h"

namespace OHOS {
namespace Media {
const std::string PET_ID = "pet_id";
const std::string PET_TAG_ID = "pet_tag_id";
const std::string PET_LABEL = "pet_label";
const std::string PET_TOTAL_FACES = "pet_total_faces";
const std::string PET_FEATURE_VERSION = "feature_version";
const std::string PET_TAG_VERSION = "tag_version";
const std::string PET_BEAUTY_BOUNDER_VERSION = "beauty_bounder_version";
const std::string PET_JOINT_BEAUTY_BOUNDER_X = "joint_beauty_bounder_x";
const std::string PET_JOINT_BEAUTY_BOUNDER_Y = "joint_beauty_bounder_y";
const std::string PET_JOINT_BEAUTY_BOUNDER_WIDTH = "joint_beauty_bounder_width";
const std::string PET_JOINT_BEAUTY_BOUNDER_HEIGHT = "joint_beauty_bounder_height";
const std::string PET_GROUP_VERSION = "group_version";
const std::string PET_CATEGORY_ID = "category_id";
const std::string PET_FACE_LANDMARKS = "face_landmarks";
const std::string PET_FACE_SCORE = "face_score";
const std::string PET_CATEGORY_PROB = "category_prob";
const std::string PET_FACE_SCORE_VERSION = "face_score_version";
const std::string PET_IS_EXCLUDED = "is_excluded";
const std::string PET_FACE_CLARITY = "face_clarity";
const std::string PET_FACE_LUMINANCE = "face_luminance";
const std::string PET_FACE_SATURATION = "face_saturation";
const std::string PET_SELF = "self";
} // namespace Media
} // namespace OHOS
#endif  // FRAMEWORKS_SERVICES_MEDIA_MULTI_STAGES_CAPTURE_INCLUDE_VISION_PET_FACE_COLUMN_H