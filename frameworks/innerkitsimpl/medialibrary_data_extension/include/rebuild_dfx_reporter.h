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
#ifndef OHOS_MEDIA_REBUILD_DFX_REPORTER_H
#define OHOS_MEDIA_REBUILD_DFX_REPORTER_H

#include <cstdint>
#include <string>

#include "rebuild_session.h"

namespace OHOS::Media {
enum class RebuildDfxResult : uint8_t {
    COMPLETED = 0,
    FAILED = 1,
    RETAIN = 2,
    ADMISSION_REJECTED = 3,
};

enum class RebuildDfxPhase : uint8_t {
    NONE = 0,
    ADMISSION = 1,
    PREPARING = 2,
    RESTORING_ALBUMS = 3,
    RESTORING_META = 4,
    SCANNING_OUT_OF_LAKE = 5,
    SCANNING_IN_LAKE = 6,
    VERIFYING = 7,
    PROMOTING = 8,
    FINALIZING = 9,
};

enum class RebuildDfxReason : uint8_t {
    NONE = 0,
    NO_SPACE = 1,
    SOURCE_UNAVAILABLE = 2,
    STOP_CLOUD_FAILED = 3,
    STAGE_PREPARE_FAILED = 4,
    STAGE_RECOVERY_FAILED = 5,
    STAGE_VERIFY_FAILED = 6,
    IMPORT_BUSY = 7,
    IMPORT_FAILED = 8,
    REOPEN_OR_FINALIZE_FAILED = 9,
    DB_HEALTHY = 10,
    BACKUP_RESTORED = 11,
    REBUILD_BUSY = 12,
    ADMISSION_FAILED = 13,
    UNKNOWN = 255,
};

uint8_t CollectRebuildEnvFlags(const std::string &dbPath);
uint32_t QueryRebuildFreeSpaceMb(const std::string &dbPath);
uint32_t QueryRebuildDbSizeKb(const std::string &dbPath);
uint8_t MapRebuildDfxPhase(const std::string &phase);

struct RebuildAdmissionDfxInput {
    std::string dbPath;
    int32_t errorCode {0};
    int32_t restoreRawRc {0};
    int64_t admissionCostMs {0};
    const char *errFile {nullptr};
    uint32_t errLine {0};
};

void ReportRebuildAdmissionDfx(const RebuildAdmissionDfxInput &input);

void ReportRebuildSessionDfx(const RebuildSessionContext &context, RebuildDfxResult result,
    int32_t publicErrorCode, int32_t rawErrorCode, const std::string &phase);
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REBUILD_DFX_REPORTER_H
