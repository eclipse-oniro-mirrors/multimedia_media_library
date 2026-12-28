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
#ifndef OHOS_MEDIA_REBUILD_SESSION_H
#define OHOS_MEDIA_REBUILD_SESSION_H

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>

#include "medialibrary_db_const.h"

namespace OHOS::NativeRdb {
class RdbStore;
}

namespace OHOS::Media {
enum class ForceStatusRead { MISSING, READ_ERROR, CORRUPT, FUTURE, OK };

enum class ForceDatabaseMatch { MATCHED, REPLACED, DEFER, MAIN_UNAVAILABLE };
enum class ForceImportOutcome { UNKNOWN, NOT_COMMITTED, COMMITTED };
enum class RebuildProgressState : int32_t { IDLE = 0, REBUILDING, CHECKING, IMPORTING, COMPLETED, FAILED };

struct ForceUnitStats {
    int64_t scanned {0};
    int64_t inserted {0};
    int64_t skipped {0};
    int64_t failed {0};
    int64_t metaSkipped {0};
    int64_t mismatch {0};
    int64_t consistent {0};
};

struct RebuildSessionContext {
    std::string statusPath;
    std::string taskId;
    nlohmann::json *progress {nullptr};
    bool accepted {false};
    bool resumed {false};
    bool reporting {false};
    bool cloudStopped {false};
    bool skipLake {false};
    bool lakeObserved {false};
    int32_t callerUid {-1};
    int32_t callerPid {-1};
    uint64_t callerToken {0};
    const char *trigger {"ResumeForceRebuild"};
    RebuildSessionContext();
    int64_t startedAt {0};
    int64_t phaseStart {startedAt};
    int64_t admissionCostMs {0};
    int32_t restoreRawRc {0};
    int64_t recoveredPhotos {0};
    std::string timedPhase;
    nlohmann::json phaseCosts = nlohmann::json::object();
    int32_t finalRc {0};
    int32_t rawErrorCode {0};
    uint8_t failReason {0};
    uint8_t envFlags {0};
    uint32_t freeSpaceMb {0};
    uint32_t dbSizeKb {0};
    uint32_t albumCount {0};
    bool slaveAlert {false};
    int32_t slaveAlertRc {0};
    uint32_t slaveAlertLine {0};
    const char *errFile {""};
    uint32_t errLine {0};
    bool unitActive {false};
    bool retryableFailure {false};
    ForceImportOutcome importOutcome {ForceImportOutcome::UNKNOWN};
    bool mainStoreReopened {false};
    std::shared_ptr<NativeRdb::RdbStore> unitStore;
    int32_t lastState {-1};
    int64_t lastCount {0};
    int64_t visibleCount {0};
    int64_t lastReportMs {0};
    int64_t metaCount {0};
    int64_t checkedCount {0};
    std::function<void(nlohmann::json &)> decorate;
    std::function<void()> tick;
    std::function<void(const nlohmann::json &, bool)> notifyProgress;
    std::function<bool()> save;
};

extern thread_local RebuildSessionContext *g_forceContext;
extern std::atomic<bool> g_forceActive;
extern std::atomic<uint64_t> g_forceTaskGeneration;
extern std::mutex g_forceControlMutex;

struct ForceContextScope {
    explicit ForceContextScope(RebuildSessionContext &context) { g_forceContext = &context; }
    ~ForceContextScope() { g_forceContext = nullptr; }
};

void RollbackForceUnit();

struct ForceUnitGuard {
    bool active {false};
    ~ForceUnitGuard()
    {
        if (active) { RollbackForceUnit(); }
    }
};

namespace Rebuild {
inline const std::string META_RECOVERY_ROOT_DIR = ROOT_MEDIA_DIR + ".meta/";
inline const std::string META_RECOVERY_META_PATH = ROOT_MEDIA_DIR + ".meta/Photo";
inline const std::string META_STATUS_PATH = META_RECOVERY_ROOT_DIR + "status.json";
inline constexpr int32_t REBUILD_STATUS_VERSION = 2;
inline constexpr int64_t METADATA_MODIFIED_TOLERANCE_MS = 1000;
inline constexpr uint64_t REBUILD_MIN_FREE_BYTES = 200ULL * 1024ULL * 1024ULL;
inline constexpr std::array<int32_t, 3> FORCE_RETRY_BACKOFF_MS = {1000, 2000, 4000};
enum class ForceRetryAction { FINISH, RETRY, RETAIN };

inline ForceRetryAction ChooseForceRetryAction(bool retain, bool retryable, size_t attempt)
{
    if (attempt < FORCE_RETRY_BACKOFF_MS.size() && (retain || retryable)) {
        return ForceRetryAction::RETRY;
    }
    return retain ? ForceRetryAction::RETAIN : ForceRetryAction::FINISH;
}
inline constexpr std::array<int32_t, 3> IMPORT_BUSY_BACKOFF_MS = {100, 300, 800};
inline constexpr const char *PHASE_PREPARING = "preparing";
inline constexpr const char *PHASE_ALBUMS = "restoring_albums";
inline constexpr const char *PHASE_META = "restoring_meta";
inline constexpr const char *PHASE_SCAN_OUT_OF_LAKE = "scanning_out_of_lake";
inline constexpr const char *PHASE_SCAN_IN_LAKE = "scanning_in_lake";
inline constexpr const char *PHASE_VERIFYING = "verifying";
inline constexpr const char *PHASE_PROMOTING = "promoting";
inline constexpr const char *PHASE_FINALIZING = "finalizing";

inline bool IsForceImportUnsettled(const nlohmann::json &progress)
{
    return progress["phase"] == PHASE_FINALIZING || progress.value("import_attempted", false);
}
inline constexpr char REBUILD_STAGE_PREFIX[] = ".media-rebuild-";
inline constexpr const char *META_TOTAL_STATUS_KEY = "meta_total";
inline constexpr int32_t QUERY_BATCH_SIZE = 500;
inline constexpr int32_t META_RETRY_MAX_COUNTS = 10;
inline constexpr int32_t META_RETRY_INTERVAL = 100;
inline const std::string RECOVERY_CONFIG = "/data/storage/el2/base/preferences/recovery_config.xml";
inline const std::string BACKUP_PHOTO_COUNT = "BACKUP_PHOTO_COUNT";
inline const std::string BACKUP_COST_TIME = "BACKUP_COST_TIME";
inline const std::string REBUILT_COUNT = "REBUILT_COUNT";
inline const std::string RECOVERY_BACKUP_TOTAL_COUNT = "RECOVERY_BACKUP_TOTAL_COUNT";
inline const std::string RECOVERY_SUCC_PHOTO_COUNT = "RECOVERY_SUCC_PHOTO_COUNT";
inline const std::string RECOVERY_COST_TIME = "RECOVERY_COST_TIME";
inline const std::string RECOVERY_START_TIME = "RECOVERY_START_TIME";
inline const std::string CLONE_FLAG = "multimedia.medialibrary.cloneFlag";
inline constexpr const char *FORCE_STATUS_FILE = "media_rebuild_status.json";
inline constexpr int32_t REBUILD_BUSY = 23800304;
inline constexpr int32_t REBUILD_FAILED = 23800305;
inline constexpr int32_t REBUILD_SOURCE_UNAVAILABLE = 23800307;
inline constexpr int32_t REBUILD_HEALTHY = 23800308;
inline constexpr int32_t REBUILD_RESTORED = 23800309;
inline constexpr int32_t REBUILD_ADMISSION_FAILED = 23800310;
inline constexpr int64_t REBUILD_PROGRESS_INTERVAL_MS = 1000;
inline constexpr int64_t REBUILD_PROGRESS_BATCH = 500;
inline constexpr int32_t FORCE_SCHEMA_VERSION = 2;
inline constexpr int32_t FORCE_BUCKET_LIMIT = 20000;
inline constexpr std::array<const char *, 7> FORCE_STATS = {"metaSkippedCount", "recoveredFromScanCount",
    "fieldMismatchCount", "consistentCount", "lakeChecked", "lakeSkipped", "lakeFailed"};
} // namespace Rebuild
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REBUILD_SESSION_H
