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
#define MLOG_TAG "MediaLibraryMetaRecovery"

#include "rebuild_dfx_reporter.h"

#include <algorithm>
#include <cerrno>
#include <array>
#include <filesystem>
#include <limits>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_context.h"
#endif
#include "cloud_sync_utils.h"
#include "hisysevent.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_uid_utils.h"
#include "medialibrary_errno.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unistore_manager.h"
#include "rebuild_import_promoter.h"
#include "rebuild_status_store.h"

namespace OHOS::Media {
namespace {
using namespace Rebuild;
constexpr char MEDIA_LIBRARY_DOMAIN[] = "MEDIALIBRARY";
constexpr char REBUILD_ERROR_EVENT[] = "MEDIALIB_META_RECOVERY_ERROR";
constexpr char REBUILD_OPT_TYPE[] = "REBUILD";
constexpr uint64_t BYTES_PER_KB = 1024ULL;
constexpr uint64_t BYTES_PER_MB = 1024ULL * 1024ULL;
#ifndef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
constexpr uint32_t BASE_USER_RANGE = 200000U;
constexpr uint32_t DEFAULT_USER_ID = 100U;
#endif
constexpr size_t PHASE_COST_SLOTS = 9;
constexpr size_t REBUILD_SUMMARY_SLOTS = 6;

constexpr uint8_t ENV_SLAVE_EXISTS = 1U << 0;
constexpr uint8_t ENV_SLAVE_FAILURE = 1U << 1;
constexpr uint8_t ENV_CORRUPTED_FLG = 1U << 2;
constexpr uint8_t ENV_ALBUM_META = 1U << 3;
constexpr uint8_t ENV_CLOUD_SYNC_ON = 1U << 4;
constexpr uint8_t ENV_NON_DEFAULT_USER = 1U << 5;
constexpr uint8_t ENV_RESUMED = 1U << 6;
constexpr uint8_t ENV_SLAVE_INVALIDATE_FAILED = 1U << 7;

struct RebuildDfxPayload {
    std::string errFile;
    uint32_t errLine {0};
    int32_t errorCode {0};
    uint8_t rebuildResult {0};
    uint8_t rebuildStage {0};
    uint8_t failureReason {0};
    int32_t innerErrorCode {0};
    uint8_t rebuildFlags {0};
    uint32_t freeSpaceMb {0};
    uint32_t dbSizeKb {0};
    uint32_t totalCostMs {0};
    std::vector<uint32_t> stageCosts {std::vector<uint32_t>(PHASE_COST_SLOTS, 0)};
    std::vector<uint32_t> summaryCounts {std::vector<uint32_t>(REBUILD_SUMMARY_SLOTS, 0)};
};

uint32_t ClampU32(int64_t value)
{
    if (value <= 0) {
        return 0;
    }
    constexpr int64_t maxU32 = static_cast<int64_t>(std::numeric_limits<uint32_t>::max());
    return static_cast<uint32_t>(std::min(value, maxU32));
}

void WriteRebuildDfxEvent(const RebuildDfxPayload &p)
{
    const int ret = HiSysEventWrite(
        MEDIA_LIBRARY_DOMAIN, REBUILD_ERROR_EVENT, HiviewDFX::HiSysEvent::EventType::FAULT,
        "ERR_FILE", p.errFile, "LINE", p.errLine, "ERROR_CODE", p.errorCode, "TYPE", std::string(REBUILD_OPT_TYPE),
        "REBUILD_RESULT", p.rebuildResult, "REBUILD_STAGE", p.rebuildStage, "FAILURE_REASON", p.failureReason,
        "INNER_ERROR_CODE", p.innerErrorCode, "REBUILD_FLAGS", p.rebuildFlags, "FREE_SPACE_MB", p.freeSpaceMb,
        "DB_SIZE_KB", p.dbSizeKb, "TOTAL_COST_MS", p.totalCostMs, "STAGE_COSTS_MS", p.stageCosts,
        "REBUILD_SUMMARY_COUNTS", p.summaryCounts);
    if (ret != 0) {
        MEDIA_ERR_LOG("[REBUILD] HiSysEventWrite failed rc=%{public}d", ret);
    }
}

uint8_t ClassifyAdmissionReason(int32_t errorCode)
{
    switch (errorCode) {
        case REBUILD_HEALTHY:
            return static_cast<uint8_t>(RebuildDfxReason::DB_HEALTHY);
        case REBUILD_RESTORED:
            return static_cast<uint8_t>(RebuildDfxReason::BACKUP_RESTORED);
        case REBUILD_BUSY:
            return static_cast<uint8_t>(RebuildDfxReason::REBUILD_BUSY);
        default:
            return static_cast<uint8_t>(RebuildDfxReason::ADMISSION_FAILED);
    }
}

uint8_t ClassifySessionReason(const RebuildSessionContext &context, RebuildDfxResult result,
    int32_t publicErrorCode, int32_t rawErrorCode, uint8_t phaseCode)
{
    if (result == RebuildDfxResult::COMPLETED) {
        return static_cast<uint8_t>(RebuildDfxReason::NONE);
    }
    if (context.failReason != 0) {
        return context.failReason;
    }
    if (publicErrorCode == REBUILD_SOURCE_UNAVAILABLE) {
        return static_cast<uint8_t>(RebuildDfxReason::SOURCE_UNAVAILABLE);
    }
    if (phaseCode == static_cast<uint8_t>(RebuildDfxPhase::PREPARING)) {
        return static_cast<uint8_t>(RebuildDfxReason::STAGE_PREPARE_FAILED);
    }
    if (phaseCode == static_cast<uint8_t>(RebuildDfxPhase::PROMOTING)) {
        return IsForceDatabaseBusy(rawErrorCode) ? static_cast<uint8_t>(RebuildDfxReason::IMPORT_BUSY) :
            static_cast<uint8_t>(RebuildDfxReason::IMPORT_FAILED);
    }
    if (phaseCode == static_cast<uint8_t>(RebuildDfxPhase::FINALIZING)) {
        return static_cast<uint8_t>(RebuildDfxReason::REOPEN_OR_FINALIZE_FAILED);
    }
    if (phaseCode == static_cast<uint8_t>(RebuildDfxPhase::VERIFYING)) {
        return static_cast<uint8_t>(RebuildDfxReason::STAGE_VERIFY_FAILED);
    }
    if (phaseCode >= static_cast<uint8_t>(RebuildDfxPhase::RESTORING_ALBUMS) &&
        phaseCode <= static_cast<uint8_t>(RebuildDfxPhase::SCANNING_IN_LAKE)) {
        return static_cast<uint8_t>(RebuildDfxReason::STAGE_RECOVERY_FAILED);
    }
    return static_cast<uint8_t>(RebuildDfxReason::UNKNOWN);
}

std::vector<uint32_t> BuildPhaseCosts(const RebuildSessionContext &context)
{
    std::vector<uint32_t> costs(PHASE_COST_SLOTS, 0);
    costs[0] = ClampU32(context.admissionCostMs);
    static const std::array<const char *, PHASE_COST_SLOTS - 1> phaseNames = {
        PHASE_PREPARING, PHASE_ALBUMS, PHASE_META, PHASE_SCAN_OUT_OF_LAKE,
        PHASE_SCAN_IN_LAKE, PHASE_VERIFYING, PHASE_PROMOTING, PHASE_FINALIZING
    };
    for (size_t i = 0; i < phaseNames.size(); ++i) {
        if (context.phaseCosts.contains(phaseNames[i]) && context.phaseCosts[phaseNames[i]].is_number_integer()) {
            costs[i + 1] = ClampU32(context.phaseCosts[phaseNames[i]].get<int64_t>());
        }
    }
    return costs;
}

std::vector<uint32_t> BuildRebuildSummaryCounts(const RebuildSessionContext &context, RebuildDfxResult result)
{
    const bool completed = result == RebuildDfxResult::COMPLETED;
    const uint32_t photos = completed ? ClampU32(context.recoveredPhotos) : 0;
    const uint32_t albums = completed ? context.albumCount : 0;
    if (context.progress == nullptr || !context.progress->contains("stats") ||
        !(*context.progress)["stats"].is_object()) {
        return {photos, albums, 0, 0, 0, 0};
    }
    const auto &stats = (*context.progress)["stats"];
    return {photos, albums, ClampU32(stats.value("metaSkippedCount", int64_t(0))),
        ClampU32(stats.value("recoveredFromScanCount", int64_t(0))),
        ClampU32(stats.value("fieldMismatchCount", int64_t(0))),
        ClampU32(stats.value("consistentCount", int64_t(0)))};
}
} // namespace

uint8_t CollectRebuildEnvFlags(const std::string &dbPath)
{
    uint8_t flags = 0;
    if (!dbPath.empty()) {
        const std::filesystem::path db(dbPath);
        std::filesystem::path replicaDir = db.parent_path();
        if (auto manager = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
            manager != nullptr && !manager->GetConfig().GetReplicaPath().empty()) {
            replicaDir = std::filesystem::path(manager->GetConfig().GetReplicaPath());
        }
        const std::string replica = (replicaDir / (db.stem().string() + "_slave.db")).string();
        if (access(replica.c_str(), F_OK) == 0) {
            flags |= ENV_SLAVE_EXISTS;
        }
        if (access((dbPath + "-slaveFailure").c_str(), F_OK) == 0) {
            flags |= ENV_SLAVE_FAILURE;
        }
        if (access((dbPath + ".corruptedflg").c_str(), F_OK) == 0) {
            flags |= ENV_CORRUPTED_FLG;
        }
    }
    const auto metaDir = std::filesystem::path(GetLegacyMetaStatusPath()).parent_path();
    const std::string albumMeta = (metaDir / "album.json").string();
    if (access(albumMeta.c_str(), F_OK) == 0) {
        flags |= ENV_ALBUM_META;
    }
    if (CloudSyncUtils::IsCloudSyncSwitchOn()) {
        flags |= ENV_CLOUD_SYNC_ON;
    }
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    const int32_t accountId = ResolveRecoveryAccountId();
    if (accountId > 0 && accountId != AccountContext::GetDefaultAccountId()) {
        flags |= ENV_NON_DEFAULT_USER;
    }
#else
    const uint32_t uid = static_cast<uint32_t>(getuid());
    if (uid >= BASE_USER_RANGE && MediaUidUtils::GetUserIdByUid(uid) != DEFAULT_USER_ID) {
        flags |= ENV_NON_DEFAULT_USER;
    }
#endif
    return flags;
}

uint32_t QueryRebuildFreeSpaceMb(const std::string &dbPath)
{
    const std::string dir = dbPath.empty() ? GetRecoveryRdbDirectory() :
        std::filesystem::path(dbPath).parent_path().string();
    struct statvfs vfs {};
    if (dir.empty()) {
        return 0;
    }
    if (statvfs(dir.c_str(), &vfs) != 0) {
        MEDIA_WARN_LOG("[REBUILD] QueryRebuildFreeSpaceMb statvfs failed, errno=%{public}d", errno);
        return 0;
    }
    const uint64_t availBytes = static_cast<uint64_t>(vfs.f_bavail) * static_cast<uint64_t>(vfs.f_frsize);
    return ClampU32(static_cast<int64_t>(availBytes / BYTES_PER_MB));
}

uint32_t QueryRebuildDbSizeKb(const std::string &dbPath)
{
    struct stat info {};
    if (dbPath.empty()) {
        return 0;
    }
    if (lstat(dbPath.c_str(), &info) != 0) {
        if (errno != ENOENT) {
            MEDIA_WARN_LOG("[REBUILD] QueryRebuildDbSizeKb lstat failed, errno=%{public}d", errno);
        }
        return 0;
    }
    if (info.st_size <= 0) {
        return 0;
    }
    return ClampU32(static_cast<int64_t>(static_cast<uint64_t>(info.st_size) / BYTES_PER_KB));
}

uint8_t MapRebuildDfxPhase(const std::string &phase)
{
    if (phase == PHASE_PREPARING) {
        return static_cast<uint8_t>(RebuildDfxPhase::PREPARING);
    }
    if (phase == PHASE_ALBUMS || phase == "meta_album") {
        return static_cast<uint8_t>(RebuildDfxPhase::RESTORING_ALBUMS);
    }
    if (phase == PHASE_META || phase == "meta_photos") {
        return static_cast<uint8_t>(RebuildDfxPhase::RESTORING_META);
    }
    if (phase == PHASE_SCAN_OUT_OF_LAKE || phase == "scan_out_lake") {
        return static_cast<uint8_t>(RebuildDfxPhase::SCANNING_OUT_OF_LAKE);
    }
    if (phase == PHASE_SCAN_IN_LAKE || phase == "scan_in_lake") {
        return static_cast<uint8_t>(RebuildDfxPhase::SCANNING_IN_LAKE);
    }
    if (phase == PHASE_VERIFYING) {
        return static_cast<uint8_t>(RebuildDfxPhase::VERIFYING);
    }
    if (phase == PHASE_PROMOTING) {
        return static_cast<uint8_t>(RebuildDfxPhase::PROMOTING);
    }
    if (phase == PHASE_FINALIZING) {
        return static_cast<uint8_t>(RebuildDfxPhase::FINALIZING);
    }
    return static_cast<uint8_t>(RebuildDfxPhase::NONE);
}

void ReportRebuildAdmissionDfx(const RebuildAdmissionDfxInput &input)
{
    RebuildDfxPayload p;
    p.errFile = input.errFile != nullptr ? input.errFile : "";
    p.errLine = input.errLine;
    p.errorCode = input.errorCode;
    p.rebuildResult = static_cast<uint8_t>(RebuildDfxResult::ADMISSION_REJECTED);
    p.rebuildStage = static_cast<uint8_t>(RebuildDfxPhase::ADMISSION);
    p.failureReason = ClassifyAdmissionReason(input.errorCode);
    p.innerErrorCode = input.restoreRawRc != 0 ? input.restoreRawRc : input.errorCode;
    p.rebuildFlags = CollectRebuildEnvFlags(input.dbPath);
    p.freeSpaceMb = QueryRebuildFreeSpaceMb(input.dbPath);
    p.dbSizeKb = QueryRebuildDbSizeKb(input.dbPath);
    p.totalCostMs = ClampU32(input.admissionCostMs);
    p.stageCosts[0] = p.totalCostMs;
    WriteRebuildDfxEvent(p);
}

void ReportRebuildSessionDfx(const RebuildSessionContext &context, RebuildDfxResult result,
    int32_t publicErrorCode, int32_t rawErrorCode, const std::string &phase)
{
    const uint8_t phaseCode = result == RebuildDfxResult::COMPLETED ?
        (context.slaveAlert ? static_cast<uint8_t>(RebuildDfxPhase::FINALIZING) :
            static_cast<uint8_t>(RebuildDfxPhase::NONE)) :
        MapRebuildDfxPhase(phase);
    RebuildDfxPayload p;
    if (result == RebuildDfxResult::COMPLETED && context.slaveAlert) {
        p.errFile = "rebuild_import_promoter.cpp";
        p.errLine = context.slaveAlertLine != 0 ? context.slaveAlertLine : context.errLine;
    } else if (result != RebuildDfxResult::COMPLETED) {
        p.errFile = context.errFile != nullptr && context.errFile[0] != '\0' ?
            context.errFile : "medialibrary_meta_recovery.cpp";
        p.errLine = context.errLine;
    }
    p.errorCode = publicErrorCode;
    p.rebuildResult = static_cast<uint8_t>(result);
    p.rebuildStage = phaseCode;
    p.failureReason = ClassifySessionReason(context, result, publicErrorCode, rawErrorCode, phaseCode);
    p.innerErrorCode = (result == RebuildDfxResult::COMPLETED && context.slaveAlert) ?
        context.slaveAlertRc : rawErrorCode;
    p.rebuildFlags = context.envFlags;
    if (context.resumed) {
        p.rebuildFlags |= ENV_RESUMED;
    }
    if (context.slaveAlert) {
        p.rebuildFlags |= ENV_SLAVE_INVALIDATE_FAILED;
    }
    p.freeSpaceMb = context.freeSpaceMb;
    p.dbSizeKb = context.dbSizeKb;
    if (p.dbSizeKb == 0 && !context.statusPath.empty()) {
        const std::string mainDb =
            (std::filesystem::path(context.statusPath).parent_path() / CONST_MEDIA_DATA_ABILITY_DB_NAME).string();
        p.dbSizeKb = QueryRebuildDbSizeKb(mainDb);
    }
    p.totalCostMs = ClampU32(MediaFileUtils::UTCTimeMilliSeconds() - context.startedAt);
    p.stageCosts = BuildPhaseCosts(context);
    p.summaryCounts = BuildRebuildSummaryCounts(context, result);
    WriteRebuildDfxEvent(p);
}
} // namespace OHOS::Media
