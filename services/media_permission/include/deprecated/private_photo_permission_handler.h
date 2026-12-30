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

#ifndef PRIVATE_PHOTO_PERMISSION_HANDLER_H
#define PRIVATE_PHOTO_PERMISSION_HANDLER_H

#include "abs_permission_handler.h"

namespace OHOS::Media {
/**
 * Hidden/trashed photo permission handler.
 * Queries the DB to check if the target photo is hidden or trashed,
 * and enforces system app / PERM_MANAGE_PRIVATE_PHOTOS / file manager checks.
*/
class PrivatePhotoPermissionHandler : public AbsPermissionHandler {
public:
    PrivatePhotoPermissionHandler()
    {
        checkStopOnFail_ = true;
    };
private:
    int32_t ExecuteCheckPermission(MediaLibraryCommand &cmd, PermParam &permParam) override;
};
} // namespace OHOS::Media
#endif