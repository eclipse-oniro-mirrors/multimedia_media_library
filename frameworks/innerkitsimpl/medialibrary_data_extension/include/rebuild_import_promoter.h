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
#ifndef OHOS_MEDIA_REBUILD_IMPORT_PROMOTER_H
#define OHOS_MEDIA_REBUILD_IMPORT_PROMOTER_H

#include "rebuild_session.h"
#include <filesystem>

namespace OHOS::Media {
bool StopForceCloud(RebuildSessionContext &context);
void ResumeFailedForceCloud(const RebuildSessionContext &context);
bool IsForceDatabaseBusy(int32_t result);
bool ReadImportedTask(NativeRdb::RdbStore &store, std::string &taskId);
bool CheckRecoverySchemaVersion(NativeRdb::RdbStore &store);
using VerifyStagingFn = int32_t (*)(NativeRdb::RdbStore &);
using ResetFileIdStateFn = int32_t (*)(int64_t);
bool PromoteRecoveryDatabase(NativeRdb::RdbStore &main, const std::string &stagePath, RebuildSessionContext &context,
    VerifyStagingFn verifyStaging, int32_t &failureCode);
bool FinishConfirmedForceImport(std::shared_ptr<NativeRdb::RdbStore> &main, RebuildSessionContext &context,
    ResetFileIdStateFn resetFileIdState, int64_t &count);
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REBUILD_IMPORT_PROMOTER_H
