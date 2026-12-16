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

#ifndef FRAMEWORKS_ANI_SRC_INCLUDE_MEDIA_LIBRARY_REBUILD_ANI_H
#define FRAMEWORKS_ANI_SRC_INCLUDE_MEDIA_LIBRARY_REBUILD_ANI_H

#include <cstdint>
#include <string>
#include "ani.h"

namespace OHOS::Media {
class MediaRebuildAni {
public:
    static void Rebuild(ani_env *env, ani_object object);
    static ani_object GetRebuildInfo(ani_env *env, ani_object object);
    static void ClearRebuildInfo(ani_env *env, ani_object object);
    static ani_long QueryExt(ani_env *env, ani_object object, ani_string sql);
    static ani_status QueryExtResultSetInit(ani_env *env);
    static ani_object CreateRebuildProgressInfo(ani_env *env, const std::string &payload);
    static int32_t ReadRebuildProgress(ani_env *env, ani_object object, std::string &payload);
    static int32_t NormalizeRebuildError(int32_t error);
};
} // namespace OHOS::Media
#endif // FRAMEWORKS_ANI_SRC_INCLUDE_MEDIA_LIBRARY_REBUILD_ANI_H
