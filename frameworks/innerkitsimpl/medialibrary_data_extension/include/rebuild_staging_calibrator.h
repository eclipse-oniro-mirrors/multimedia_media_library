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
#ifndef OHOS_MEDIA_REBUILD_STAGING_CALIBRATOR_H
#define OHOS_MEDIA_REBUILD_STAGING_CALIBRATOR_H

#include "rebuild_session.h"
#include <filesystem>

namespace OHOS::Media {
int32_t CalibrateUniqueNumberInStagingDb(NativeRdb::RdbStore &stage);
int32_t RefreshLegacyAlbumCount();
int32_t VerifyRecoveryStagingForImport(NativeRdb::RdbStore &store);
int32_t FinalizeRecoveryStaging(NativeRdb::RdbStore &store, const std::string &taskId);
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REBUILD_STAGING_CALIBRATOR_H
