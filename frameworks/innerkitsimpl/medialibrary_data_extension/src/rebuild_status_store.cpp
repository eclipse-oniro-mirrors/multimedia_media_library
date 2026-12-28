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

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <fcntl.h>
#include <filesystem>
#include <limits>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#include "application_context.h"
#include "fdsan_fd.h"
#include "medialibrary_db_const.h"
#include "medialibrary_meta_recovery.h"
#include "medialibrary_rdbstore.h"
#include "media_file_utils.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#include "media_string_utils.h"
#include "parameters.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_scope.h"
#include "account_manager.h"
#endif

#include "rebuild_import_promoter.h"
#include "rebuild_status_store.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

thread_local RebuildSessionContext *g_forceContext = nullptr;
atomic<bool> g_forceActive {false};
atomic<uint64_t> g_forceTaskGeneration {0};
static mutex g_forceMutex;
mutex g_forceControlMutex;
static string g_forceCachePath;
static json g_forceCache;
static std::atomic<uint64_t> g_recoveryStatusTmpSeq {0};

constexpr size_t FORCE_UNIT_SCANNED_INDEX = 0;
constexpr size_t FORCE_UNIT_INSERTED_INDEX = 1;
constexpr size_t RECOVERY_STATUS_READ_BUFFER_SIZE = 4096;
constexpr size_t FORCE_FILE_IDENTITY_FIELDS = 2;
constexpr size_t FORCE_UNIT_RESULT_FIELDS = 4;
constexpr size_t LAKE_PENDING_FIELDS = 2;
constexpr size_t LAKE_PENDING_DIRECTORY_LIMIT = 2048;
constexpr size_t LAKE_PENDING_TEXT_LIMIT = 256 * 1024;
constexpr const char *FORCE_COMPLETED_FILE = "media_rebuild_completed.json";
constexpr const char *FORCE_POST_FILE = "media_rebuild_post.json";

#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
int32_t ResolveRecoveryAccountId()
{
    int32_t accountId = AccountScope::Get();
    if (accountId == INVALID_ACCOUNT_ID) {
        AccountManager::GetInstance().GetForegroundAccountId(accountId);
    }
    return accountId;
}
#endif

RebuildSessionContext::RebuildSessionContext()
    : startedAt(MediaFileUtils::UTCTimeMilliSeconds()), phaseStart(startedAt)
{}


bool IsRecoveryFileMissing(int error)
{
    return error == ENOENT || error == ENOTDIR;
}

string GetLegacyMetaStatusPath()
{
    return MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES) + ".meta/status.json";
}

bool SyncRecoveryDirectory(const string &parent)
{
    FdsanFd fd(open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    return fd.Get() >= 0 && fsync(fd.Get()) == 0;
}

ForceStatusRead ReadForceStatus(const string &path, json &status)
{
    FdsanFd fd(open(path.c_str(), O_RDONLY | O_CLOEXEC));
    if (fd.Get() < 0) {
        const int error = errno;
        if (error == ENOENT) { return ForceStatusRead::MISSING; }
        MEDIA_ERR_LOG("[REBUILD] status open failed errno=%{public}d", error);
        return ForceStatusRead::READ_ERROR;
    }
    std::array<char, RECOVERY_STATUS_READ_BUFFER_SIZE> buffer {};
    string content;
    while (const ssize_t count = read(fd.Get(), buffer.data(), buffer.size())) {
        if (count < 0) {
            const int error = errno;
            if (error == EINTR) { continue; }
            MEDIA_ERR_LOG("[REBUILD] status read failed errno=%{public}d", error);
            return ForceStatusRead::READ_ERROR;
        }
        content.append(buffer.data(), static_cast<size_t>(count));
    }
    json parsed = json::parse(content, nullptr, false);
    if (!parsed.is_object()) {
        MEDIA_WARN_LOG("[REBUILD] invalid status JSON");
        return ForceStatusRead::CORRUPT;
    }
    status = std::move(parsed);
    return IsFutureForceStatus(status) ? ForceStatusRead::FUTURE : ForceStatusRead::OK;
}

json ReadRecoveryFileIdentity(const string &path, bool privateFile, int *statError)
{
    struct stat database {};
    if (lstat(path.c_str(), &database) != 0) {
        const int error = errno;
        if (statError != nullptr) { *statError = error; }
        if (privateFile && error != ENOENT && g_forceContext != nullptr) { g_forceContext->retryableFailure = true; }
        return json();
    }
    CHECK_AND_RETURN_RET(S_ISREG(database.st_mode) &&
        (!privateFile || (database.st_uid == getuid() && database.st_nlink == 1)), json());
    return json::array({static_cast<uint64_t>(database.st_dev), static_cast<uint64_t>(database.st_ino)});
}

string GetRecoveryRdbDirectory()
{
    auto context = AbilityRuntime::Context::GetApplicationContext();
    CHECK_AND_RETURN_RET(context != nullptr, string());
    filesystem::path directory(context->GetDatabaseDir());
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    const int32_t accountId = ResolveRecoveryAccountId();
    if (accountId != INVALID_ACCOUNT_ID) { directory /= to_string(accountId); }
#endif
    return (directory / "rdb").string();
}

static string ForceDiskPhase(const string &phase)
{
    if (phase == PHASE_ALBUMS) { return "meta_album"; }
    if (phase == PHASE_META) { return "meta_photos"; }
    if (phase == PHASE_SCAN_OUT_OF_LAKE) { return "scan_out_lake"; }
    if (phase == PHASE_SCAN_IN_LAKE) { return "scan_in_lake"; }
    return phase;
}

static string ForceEnginePhase(const string &phase)
{
    if (phase == "meta_album") { return PHASE_ALBUMS; }
    if (phase == "meta_photos") { return PHASE_META; }
    if (phase == "scan_out_lake") { return PHASE_SCAN_OUT_OF_LAKE; }
    if (phase == "scan_in_lake") { return PHASE_SCAN_IN_LAKE; }
    return phase;
}

json EmptyForceStats()
{
    json stats = json::object();
    for (const char *key : FORCE_STATS) { stats[key] = 0; }
    return stats;
}

bool IsFutureForceStatus(const json &status)
{
    const auto version = status.find("version");
    return version != status.end() && version->is_number_integer() &&
        (version->is_number_unsigned() ? version->get<uint64_t>() > FORCE_SCHEMA_VERSION :
        version->get<int64_t>() > FORCE_SCHEMA_VERSION);
}

static bool IsForceIdentity(const json &identity)
{
    return identity.is_array() && identity.size() == FORCE_FILE_IDENTITY_FIELDS && identity[0].is_number_unsigned() &&
        identity[1].is_number_unsigned();
}

static bool IsForceBucketMap(const json &buckets)
{
    if (!buckets.is_object()) {
        return false;
    }
    for (const auto &bucket : buckets.items()) {
        int32_t number = -1;
        const auto &name = bucket.key();
        const auto parsed = from_chars(name.data(), name.data() + name.size(), number);
        const auto &values = bucket.value();
        if (parsed.ec != errc() || parsed.ptr != name.data() + name.size() || number < 0 ||
            number >= FORCE_BUCKET_LIMIT || !values.is_array() || values.size() != FORCE_UNIT_RESULT_FIELDS ||
            !std::all_of(values.begin(), values.end(), [](const json &count) {
                return count.is_number_integer() && count.get<int64_t>() >= 0;
            })) {
            return false;
        }
    }
    return true;
}

static bool ExceedsLakePendingLimit(const json &dirs)
{
    return dirs.size() > LAKE_PENDING_DIRECTORY_LIMIT || dirs.dump().size() > LAKE_PENDING_TEXT_LIMIT;
}

static bool IsStringArray(const json &value)
{
    return value.is_array() && std::all_of(value.begin(), value.end(), [](const json &entry) {
        return entry.is_string();
    });
}

static bool HasValidForceIdentities(const json &status)
{
    if (!status["version"].is_number_integer() || status["version"] != FORCE_SCHEMA_VERSION ||
        !status["task_id"].is_string() || !IsRecoveryTaskId(status["task_id"].get<string>()) ||
        !IsForceIdentity(status["database"]) || !status["phase"].is_string()) {
        return false;
    }
    const auto &phase = status["phase"].get_ref<const string &>();
    static const set<string> phases = {"preparing", "meta_album", "meta_photos", "scan_out_lake", "scan_in_lake",
        "verifying", "promoting", "finalizing"};
    return phases.count(phase) != 0 && (IsForceIdentity(status["staging"]) ||
        (phase == PHASE_PREPARING && status["staging"].is_null()));
}

static bool HasValidForceCounters(const json &status)
{
    const auto &stats = status["stats"];
    if (!status["started_at_ms"].is_number_integer() || status["started_at_ms"].get<int64_t>() < 0 ||
        !stats.is_object() || stats.size() != FORCE_STATS.size()) {
        return false;
    }
    for (const char *key : FORCE_STATS) {
        const auto it = stats.find(key);
        if (it == stats.end() || !it->is_number_integer() || it->get<int64_t>() < 0) {
            return false;
        }
    }
    return true;
}

bool HasActiveForceStatus(const json &status)
{
    static const vector<string> keys = {"version", "task_id", "database", "staging", "phase", "meta_buckets",
        "local_buckets", "excluded_lake_paths", "lake_pending", "cursors_reset", "import_attempted",
        "cloud_stopped", "started_at_ms", "stats"};
    if (!status.is_object() || status.size() != keys.size()) {
        return false;
    }
    for (const auto &key : keys) {
        if (!status.contains(key)) {
            return false;
        }
    }
    if (!HasValidForceIdentities(status) || !IsForceBucketMap(status["meta_buckets"]) ||
        !IsForceBucketMap(status["local_buckets"]) || !IsStringArray(status["excluded_lake_paths"])) {
        return false;
    }
    const auto &pending = status["lake_pending"];
    if (!pending.is_object() || pending.size() != LAKE_PENDING_FIELDS || !pending.contains("dirs") ||
        !pending.contains("overflow") || !pending["overflow"].is_boolean() ||
        !IsStringArray(pending["dirs"]) || ExceedsLakePendingLimit(pending["dirs"])) {
        return false;
    }
    return status["cursors_reset"].is_boolean() && status["import_attempted"].is_boolean() &&
        status["cloud_stopped"].is_boolean() && HasValidForceCounters(status);
}

json EncodeForceProgress(const json &progress)
{
    const string phase = ForceDiskPhase(progress.value("phase", string(PHASE_PREPARING)));
    const bool sourcesComplete = phase == PHASE_VERIFYING || phase == PHASE_PROMOTING || phase == PHASE_FINALIZING;
    json pending = progress.value("lake_pending", json({{"dirs", json::array()}, {"overflow", false}}));
    if (sourcesComplete) {
        pending = {{"dirs", json::array()}, {"overflow", false}};
    } else if (ExceedsLakePendingLimit(pending["dirs"])) {
        pending = {{"dirs", json::array()}, {"overflow", true}};
    }
    return {{"version", FORCE_SCHEMA_VERSION}, {"task_id", progress.at("task_id")},
        {"database", progress.at("database")}, {"staging", progress.value("staging", json())},
        {"phase", phase},
        {"meta_buckets", progress.value("meta_buckets", json::object())},
        {"local_buckets", progress.value("local_buckets", json::object())},
        {"excluded_lake_paths", sourcesComplete ? json::array() :
            progress.value("excluded_lake_paths", json::array())}, {"lake_pending", pending},
        {"cursors_reset", progress.value("cursors_reset", false)},
        {"import_attempted", progress.value("import_attempted", false)},
        {"cloud_stopped", progress.value("cloud_stopped", false)},
        {"started_at_ms", progress.value("started_at_ms", MediaFileUtils::UTCTimeMilliSeconds())},
        {"stats", progress.value("stats", EmptyForceStats())}};
}

void DecodeForceProgress(json &progress)
{
    progress["phase"] = ForceEnginePhase(progress["phase"].get<string>());
    progress["allow_empty_import"] = true;
    progress["scanInLake"] = {{"pendingDirs", progress["lake_pending"]["dirs"]}, {"rootVerifyPending", false},
        {"queueOverflowFallback", progress["lake_pending"]["overflow"]}};
    progress["meta_done_buckets"] = json::array();
    for (const auto &bucket : progress["meta_buckets"].items()) {
        progress["meta_done_buckets"].push_back(stoi(bucket.key()));
    }
}

int64_t ForceBucketTotal(const json &progress, const char *mapName, size_t index)
{
    int64_t total = 0;
    const auto buckets = progress.find(mapName);
    if (buckets != progress.end() && buckets->is_object()) {
        for (const auto &bucket : buckets->items()) { total += bucket.value()[index].get<int64_t>(); }
    }
    return total;
}

void RestoreForceCounters(const json &progress)
{
    if (g_forceContext == nullptr) { return; }
    g_forceContext->metaCount = ForceBucketTotal(progress, "meta_buckets", 1);
    g_forceContext->checkedCount = ForceBucketTotal(progress, "local_buckets", 0) +
        progress.value("stats", EmptyForceStats()).value("lakeChecked", int64_t(0));
}

void RollbackForceUnit()
{
    if (g_forceContext != nullptr && g_forceContext->unitActive) {
        (void)g_forceContext->unitStore->RollBack();
        g_forceContext->unitActive = false;
        RestoreForceCounters(*g_forceContext->progress);
    }
}

static bool ReadCheckpointCounts(NativeRdb::ResultSet &rows, int32_t firstColumn, ForceUnitStats &counts)
{
    int64_t *const values[] = {&counts.scanned, &counts.inserted, &counts.skipped, &counts.failed,
        &counts.metaSkipped, &counts.mismatch, &counts.consistent};
    for (auto *value : values) {
        if (rows.GetLong(firstColumn++, *value) != E_OK) {
            return false;
        }
    }
    return true;
}

int32_t BeginForceUnit(const string &phase, const string &unit, ForceUnitStats &counts, bool &replay)
{
    auto store = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET(store != nullptr, E_HAS_DB_ERROR);
    auto &context = *g_forceContext;
    context.unitStore = store;
    const string create = "CREATE TABLE IF NOT EXISTS media_rebuild_checkpoint (phase TEXT, unit TEXT, "
        "scanned INTEGER, inserted INTEGER, skipped INTEGER, failed INTEGER, metaSkipped INTEGER, "
        "mismatch INTEGER, consistent INTEGER, excluded TEXT, PRIMARY KEY(phase, unit))";
    int32_t rc = store->ExecuteSql(create);
    if (rc != E_OK) { context.retryableFailure = true; }
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    auto rows = store->QuerySql("SELECT scanned,inserted,skipped,failed,metaSkipped,mismatch,consistent "
        "FROM media_rebuild_checkpoint WHERE phase=? AND unit=?",
        vector<NativeRdb::ValueObject>{NativeRdb::ValueObject(phase), NativeRdb::ValueObject(unit)});
    CHECK_AND_RETURN_RET(rows != nullptr, E_HAS_DB_ERROR);
    int count = 0;
    CHECK_AND_RETURN_RET(rows->GetRowCount(count) == E_OK, E_HAS_DB_ERROR);
    replay = count > 0;
    if (replay) {
        CHECK_AND_RETURN_RET(rows->GoToFirstRow() == E_OK, E_HAS_DB_ERROR);
        return ReadCheckpointCounts(*rows, 0, counts) ? E_OK : E_HAS_DB_ERROR;
    }
    rows->Close();
    rc = store->BeginTransaction();
    g_forceContext->unitActive = rc == E_OK;
    return rc;
}

int32_t CommitForceUnit(const string &phase, const string &unit, const ForceUnitStats &counts)
{
    auto &context = *g_forceContext;
    CHECK_AND_RETURN_RET(context.unitActive && context.unitStore != nullptr, E_HAS_DB_ERROR);
    const string excluded = phase == "meta" ?
        context.progress->value("excluded_lake_paths", json::array()).dump() : "[]";
    const int32_t rc = context.unitStore->ExecuteSql("INSERT INTO media_rebuild_checkpoint VALUES(?,?,?,?,?,?,?,?,?,?)",
        {phase, unit, counts.scanned, counts.inserted, counts.skipped, counts.failed, counts.metaSkipped,
         counts.mismatch, counts.consistent, excluded});
    if (rc != E_OK) { context.retryableFailure = true; }
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    const int32_t commit = context.unitStore->Commit();
    context.unitActive = commit != E_OK;
    if (commit != E_OK) { context.retryableFailure = true; }
    return commit;
}

bool RefreshForceLedger(json &progress)
{
    auto store = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET(store != nullptr, false);
    auto rows = store->QuerySql("SELECT phase,unit,scanned,inserted,skipped,failed,metaSkipped,mismatch,consistent,"
        "excluded FROM media_rebuild_checkpoint");
    CHECK_AND_RETURN_RET(rows != nullptr, false);
    constexpr int32_t firstCountColumn = 2;
    constexpr int32_t excludedColumn = 9;
    json meta = json::object();
    json local = json::object();
    json stats = EmptyForceStats();
    set<string> excluded;
    for (const auto &path : progress.value("excluded_lake_paths", json::array())) {
        excluded.insert(path.get<string>());
    }
    int rowCount = 0;
    CHECK_AND_RETURN_RET(rows->GetRowCount(rowCount) == E_OK, false);
    for (int row = 0; row < rowCount; ++row) {
        CHECK_AND_RETURN_RET(rows->GoToRow(row) == E_OK, false);
        string phase;
        string unit;
        string excludedText;
        CHECK_AND_RETURN_RET(rows->GetString(0, phase) == E_OK && rows->GetString(1, unit) == E_OK &&
            rows->GetString(excludedColumn, excludedText) == E_OK, false);
        ForceUnitStats counts {};
        CHECK_AND_RETURN_RET(ReadCheckpointCounts(*rows, firstCountColumn, counts), false);
        if (phase == "meta") { meta[unit] = {counts.scanned, counts.inserted, counts.skipped, counts.failed}; }
        if (phase == "local") { local[unit] = {counts.scanned, counts.inserted, counts.skipped, counts.failed}; }
        stats["metaSkippedCount"] = stats["metaSkippedCount"].get<int64_t>() + counts.metaSkipped;
        stats["fieldMismatchCount"] = stats["fieldMismatchCount"].get<int64_t>() + counts.mismatch;
        stats["consistentCount"] = stats["consistentCount"].get<int64_t>() + counts.consistent;
        if (phase == "local" || phase == "lake") {
            stats["recoveredFromScanCount"] = stats["recoveredFromScanCount"].get<int64_t>() + counts.inserted;
        }
        if (phase == "lake") {
            stats["lakeChecked"] = stats["lakeChecked"].get<int64_t>() + counts.scanned;
            stats["lakeSkipped"] = stats["lakeSkipped"].get<int64_t>() + counts.skipped;
            stats["lakeFailed"] = stats["lakeFailed"].get<int64_t>() + counts.failed;
        }
        const auto saved = json::parse(excludedText, nullptr, false);
        if (saved.is_array()) { for (const auto &path : saved) { excluded.insert(path.get<string>()); } }
    }
    progress["meta_buckets"] = std::move(meta);
    progress["local_buckets"] = std::move(local);
    progress["stats"] = std::move(stats);
    progress["excluded_lake_paths"] = vector<string>(excluded.begin(), excluded.end());
    RestoreForceCounters(progress);
    return true;
}

int32_t ForceStateForPhase(const string &phase)
{
    const string value = ForceEnginePhase(phase);
    if (value == PHASE_PROMOTING || value == PHASE_FINALIZING) {
        return static_cast<int32_t>(RebuildProgressState::IMPORTING);
    }
    if (value == PHASE_SCAN_OUT_OF_LAKE || value == PHASE_SCAN_IN_LAKE || value == PHASE_VERIFYING) {
        return static_cast<int32_t>(RebuildProgressState::CHECKING);
    }
    if (value == PHASE_PREPARING || value == PHASE_ALBUMS || value == PHASE_META) {
        return static_cast<int32_t>(RebuildProgressState::REBUILDING);
    }
    return static_cast<int32_t>(RebuildProgressState::IDLE);
}

json ForcePublicProgress(const json &status)
{
    const auto state = static_cast<RebuildProgressState>(ForceStateForPhase(status.value("phase", string())));
    int64_t count = 0;
    if (g_forceContext != nullptr && state != RebuildProgressState::IDLE) {
        count = state == RebuildProgressState::REBUILDING ? g_forceContext->metaCount : g_forceContext->checkedCount;
    } else if (state == RebuildProgressState::REBUILDING) {
        count = ForceBucketTotal(status, "meta_buckets", FORCE_UNIT_INSERTED_INDEX);
    } else if (state == RebuildProgressState::CHECKING || state == RebuildProgressState::IMPORTING) {
        count = ForceBucketTotal(status, "local_buckets", FORCE_UNIT_SCANNED_INDEX) +
            status.value("stats", EmptyForceStats()).value("lakeChecked", int64_t(0));
    }
    return {{"state", static_cast<int32_t>(state)}, {"processedCount", count}, {"errorCode", 0}};
}

void CacheForceProgress(const string &path, const json &progress)
{
    lock_guard<mutex> lock(g_forceMutex);
    g_forceCachePath = path;
    g_forceCache = progress;
}

void PublishForceProgress(const json &status, bool tick)
{
    auto &context = *g_forceContext;
    if (!context.accepted) { return; }
    const int32_t state = tick ? context.lastState : ForceStateForPhase(status.value("phase", string()));
    const int64_t count = state == static_cast<int32_t>(RebuildProgressState::REBUILDING) ?
        context.metaCount : context.checkedCount;
    const int64_t now = MediaFileUtils::UTCTimeMilliSeconds();
    const bool changed = state != context.lastState;
    const bool due = changed || (state != static_cast<int32_t>(RebuildProgressState::IMPORTING) &&
        (now - context.lastReportMs >= REBUILD_PROGRESS_INTERVAL_MS ||
         count - context.lastCount >= REBUILD_PROGRESS_BATCH));
    if (tick && !due) { return; }
    // A rolled-back unit is checked again. Do not publish the same phase going backwards.
    if (!changed && count < context.visibleCount) { return; }
    context.visibleCount = count;
    const json publicInfo = {{"state", state}, {"processedCount", count}, {"errorCode", 0}};
    CacheForceProgress(context.statusPath, publicInfo);
    if (!due) { return; }
    context.lastState = state;
    context.lastCount = count;
    context.lastReportMs = now;
    if (context.notifyProgress) {
        context.notifyProgress(publicInfo, changed);
    }
}

void CountForceCheckedFile()
{
    if (g_forceContext == nullptr) { return; }
    ++g_forceContext->checkedCount;
    if (g_forceContext->tick) { g_forceContext->tick(); }
}

static string GetRebuildStatusPath(const string &mainDbPath)
{
    if (mainDbPath.empty()) {
        return "";
    }
    return (filesystem::path(mainDbPath).parent_path() / FORCE_STATUS_FILE).string();
}

static string GetCompletedForcePath(const string &statusPath)
{
    return (filesystem::path(statusPath).parent_path() / FORCE_COMPLETED_FILE).string();
}

static bool IsDurableForceStatus(const filesystem::path &path)
{
    const auto name = path.filename();
    return name == FORCE_STATUS_FILE || name == FORCE_COMPLETED_FILE;
}

static bool WriteRecoveryFileAtomically(const string &path, const string &data)
{
    const string targetPath = MediaStringUtils::StartsWith(path, ROOT_MEDIA_DIR) ?
        MediaPathUtils::ConvertCloudPathToLocalPath(path) : path;
    const string parent = MediaPathUtils::GetParentPath(targetPath);
    CHECK_AND_RETURN_RET(MediaPureFileUtils::CreateDirectory(parent), false);
    const uint64_t seq = g_recoveryStatusTmpSeq.fetch_add(1, std::memory_order_relaxed);
    const string temp = targetPath + ".tmp." + to_string(static_cast<long long>(getpid())) + "." + to_string(seq);
    if (unlink(temp.c_str()) != 0 && errno != ENOENT) {
        return false;
    }
    const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
    CHECK_AND_RETURN_RET_LOG(fd >= 0, false,
        "[REBUILD] cannot create status temporary file, errno=%{public}d", errno);
    size_t offset = 0;
    while (offset < data.size()) {
        const ssize_t written = write(fd, data.data() + offset, data.size() - offset);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            break;
        }
        offset += static_cast<size_t>(written);
    }
    const bool synced = offset == data.size() && fsync(fd) == 0;
    const int closeResult = close(fd);
    if (synced && closeResult == 0 && rename(temp.c_str(), targetPath.c_str()) == 0) {
        const bool syncedParent = SyncRecoveryDirectory(parent);
        CHECK_AND_PRINT_LOG(syncedParent, "SyncRecoveryDirectory failed after write");
        return syncedParent || (!IsDurableForceStatus(targetPath) &&
            filesystem::path(targetPath).filename() != FORCE_POST_FILE);
    }
    const int writeError = errno;
    unlink(temp.c_str());
    MEDIA_ERR_LOG("[REBUILD] status write failed, errno=%{public}d written=%{public}zu total=%{public}zu",
        writeError, offset, data.size());
    return false;
}

void PublishForcePendingState(bool pending)
{
    MediaLibraryMetaRecovery::GetInstance().SetForceRebuildPending(pending);
}

static void SyncForcePendingForPath(const string &path, bool pending)
{
    if (IsDurableForceStatus(path)) {
        PublishForcePendingState(pending);
    }
}

bool WriteRecoveryStatus(const string &path, const json &status)
{
    json persisted = status;
    if (g_forceContext != nullptr && g_forceContext->decorate) {
        g_forceContext->decorate(persisted);
    }
    if (g_forceContext != nullptr) { persisted = EncodeForceProgress(persisted); }
    const bool saved = WriteRecoveryFileAtomically(path, persisted.dump() + "\n");
    if (saved) {
        SyncForcePendingForPath(path, true);
    }
    if (!saved && g_forceContext != nullptr && g_forceContext->accepted && path == g_forceContext->statusPath) {
        g_forceContext->retryableFailure = true;
    }
    if (saved && g_forceContext != nullptr) { PublishForceProgress(persisted); }
    return saved;
}

static bool SyncRemovedRecoveryStatus(const string &targetPath, const string &parent)
{
    const bool synced = SyncRecoveryDirectory(parent);
    CHECK_AND_PRINT_LOG(synced, "SyncRecoveryDirectory failed after remove");
    if (IsDurableForceStatus(targetPath)) {
        if (synced) {
            PublishForcePendingState(false);
        }
        return synced;
    }
    SyncForcePendingForPath(targetPath, false);
    return true;
}

bool RemoveRecoveryStatus(const string &path)
{
    if (path.empty()) {
        return true;
    }
    const string targetPath = MediaStringUtils::StartsWith(path, ROOT_MEDIA_DIR) ?
        MediaPathUtils::ConvertCloudPathToLocalPath(path) : path;
    if (unlink(targetPath.c_str()) != 0 && errno != ENOENT) {
        return false;
    }
    const string parent = MediaPathUtils::GetParentPath(targetPath);
    if (!parent.empty()) {
        return SyncRemovedRecoveryStatus(targetPath, parent);
    }
    SyncForcePendingForPath(targetPath, false);
    return true;
}

bool HasRecoveryStatus(const string &path)
{
    if (path.empty()) {
        return false;
    }
    const string targetPath = MediaStringUtils::StartsWith(path, ROOT_MEDIA_DIR) ?
        MediaPathUtils::ConvertCloudPathToLocalPath(path) : path;
    struct stat info {};
    return lstat(targetPath.c_str(), &info) == 0 || errno != ENOENT;
}

int32_t PublishForceLedger()
{
    auto &context = *g_forceContext;
    auto &progress = *context.progress;
    if (!RefreshForceLedger(progress)) {
        context.retryableFailure = true;
        return E_HAS_DB_ERROR;
    }
    context.metaCount = 0;
    for (const auto &entry : progress["meta_buckets"].items()) {
        context.metaCount += entry.value()[FORCE_UNIT_INSERTED_INDEX].get<int64_t>();
    }
    context.checkedCount = progress["stats"]["lakeChecked"].get<int64_t>();
    for (const auto &entry : progress["local_buckets"].items()) {
        context.checkedCount += entry.value()[FORCE_UNIT_SCANNED_INDEX].get<int64_t>();
    }
    return WriteRecoveryStatus(context.statusPath, progress) ? E_OK : E_FILE_OPER_FAIL;
}

int32_t FinishForceUnit(const string &phase, const string &unit, const ForceUnitStats &counts,
    ForceUnitGuard &guard)
{
    const int32_t rc = CommitForceUnit(phase, unit, counts);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    guard.active = false;
    MEDIA_INFO_LOG("[REBUILD] checkpoint phase=%{public}s unit=%{public}s scanned=%{public}lld "
        "inserted=%{public}lld skipped=%{public}lld failed=%{public}lld", phase.c_str(), unit.c_str(),
        static_cast<long long>(counts.scanned), static_cast<long long>(counts.inserted),
        static_cast<long long>(counts.skipped), static_cast<long long>(counts.failed));
    return PublishForceLedger();
}

filesystem::path GetRecoveryStageDirectory(const string &mainPath, const string &taskId)
{
    return filesystem::path(mainPath).parent_path() / (string(REBUILD_STAGE_PREFIX) + taskId);
}

bool IsRecoveryTaskId(const string &taskId)
{
    constexpr size_t maxTaskIdLength = 32;
    return !taskId.empty() && taskId.size() <= maxTaskIdLength &&
        taskId.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-") == string::npos;
}

bool IsRecoveryStageDirectory(const filesystem::path &directory, int *statError, bool requirePrivateMode)
{
    struct stat info {};
    if (lstat(directory.c_str(), &info) != 0) {
        const int error = errno;
        if (statError != nullptr) { *statError = error; }
        if (error != ENOENT && g_forceContext != nullptr) { g_forceContext->retryableFailure = true; }
        return false;
    }
    return S_ISDIR(info.st_mode) && info.st_uid == getuid() &&
        (!requirePrivateMode || (info.st_mode & (S_IWGRP | S_IWOTH)) == 0);
}

bool PrepareRecoveryProgress(json &progress, string &statusPath)
{
    auto main = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET_LOG(main != nullptr, false, "Rebuild primary unavailable");
    const string mainPath = main->GetPath();
    statusPath = GetRebuildStatusPath(mainPath);
    CHECK_AND_RETURN_RET(!statusPath.empty(), false);
    const auto identity = ReadRecoveryFileIdentity(mainPath);
    CHECK_AND_RETURN_RET(!identity.is_null(), false);
    string pattern = GetRecoveryStageDirectory(mainPath,
        to_string(MediaFileUtils::UTCTimeMilliSeconds()) + "-XXXXXX").string();
    CHECK_AND_RETURN_RET_LOG(mkdtemp(pattern.data()) != nullptr, false,
        "Cannot create rebuild staging directory, errno=%{public}d", errno);
    const auto directory = filesystem::path(pattern);
    const string stageDirName = directory.filename().string();
    const string taskId = stageDirName.substr(sizeof(REBUILD_STAGE_PREFIX) - 1);
    progress = {
        {"version", REBUILD_STATUS_VERSION},
        {"database", identity},
        {"task_id", taskId},
        {"phase", PHASE_PREPARING},
        {"allow_empty_import", true},
        {"cursors_reset", false},
        {"meta_done_buckets", json::array()},
        {"excluded_lake_paths", json::array()},
        {"scanInLake", {
            {"pendingDirs", json::array()},
            {"rootVerifyPending", false},
            {"queueOverflowFallback", false},
        }},
    };
    return SyncRecoveryDirectory(directory.parent_path().string()) && WriteRecoveryStatus(statusPath, progress);
}

bool RemoveForceStaging(const string &mainPath, const json &progress, bool failedBeforeImport)
{
    const string task = progress.value("task_id", string());
    if (!IsRecoveryTaskId(task)) { return false; }
    const auto directory = GetRecoveryStageDirectory(mainPath, task);
    int statError = 0;
    if (!IsRecoveryStageDirectory(directory, &statError)) {
        if (statError == ENOENT) { return SyncRecoveryDirectory(directory.parent_path().string()); }
        MEDIA_ERR_LOG("[REBUILD] staging directory unavailable, errno=%{public}d", statError);
        return false;
    }
    const string stagePath = (directory / filesystem::path(mainPath).filename()).string();
    const json identity = ReadRecoveryFileIdentity(stagePath, true, &statError);
    if (statError != ENOENT) {
        CHECK_AND_RETURN_RET(!identity.is_null(), false);
        const auto expected = progress.find("staging");
        CHECK_AND_RETURN_RET(expected == progress.end() || expected->is_null() || *expected == identity, false);
    }
    CHECK_AND_RETURN_RET(MediaLibraryRdbStore::DeleteRebuildStagingStore(stagePath) == E_OK, false);
    if (rmdir(directory.c_str()) != 0 && errno != ENOENT) {
        CHECK_AND_RETURN_RET(failedBeforeImport && errno == ENOTEMPTY, false);
        // Keep unrelated files without leaving a failed task resumable.
        std::error_code error;
        for (filesystem::directory_iterator file(directory, error), end; !error && file != end; file.increment(error)) {
            CHECK_AND_RETURN_RET(!MediaStringUtils::StartsWith(file->path().string(), stagePath), false);
        }
        CHECK_AND_RETURN_RET(!error && SyncRecoveryDirectory(directory.string()), false);
        MEDIA_WARN_LOG("[REBUILD] keep non-empty staging directory for failed task=%{public}s", task.c_str());
    }
    return SyncRecoveryDirectory(directory.parent_path().string());
}

bool HasStoredForceRebuild()
{
    const string path = (filesystem::path(GetRecoveryRdbDirectory()) / FORCE_STATUS_FILE).string();
    json status;
    const auto readResult = ReadForceStatus(path, status);
    if (readResult == ForceStatusRead::READ_ERROR) {
        return MediaLibraryMetaRecovery::GetInstance().IsForceRebuildBlockingTasks();
    }
    const bool pending = readResult == ForceStatusRead::OK && HasActiveForceStatus(status) &&
        !IsFutureForceStatus(status);
    PublishForcePendingState(pending);
    return pending;
}

json BuildCompletedForceProgress(const json &progress, int64_t count)
{
    const auto &stats = progress.at("stats");
    return {{"state", static_cast<int32_t>(RebuildProgressState::COMPLETED)}, {"processedCount", count},
        {"errorCode", E_OK}, {"rebuildInfo", {{"metaSkippedCount", stats.at("metaSkippedCount")},
            {"recoveredFromScanCount", stats.at("recoveredFromScanCount")},
            {"fieldMismatchCount", stats.at("fieldMismatchCount")}, {"consistentCount", stats.at("consistentCount")}}}};
}

string GetForcePostPath(const string &statusPath)
{
    return (filesystem::path(statusPath).parent_path() / FORCE_POST_FILE).string();
}

static const json &InitialForcePostSteps()
{
    static const json pending = {{"month", true}, {"year", true},
        {"kv_acl", true}, {"kv_marker", true}, {"search", true},
#ifdef MEDIALIBRARY_LAKE_SUPPORT
        {"lake", true},
#endif
        {"share_reset", true}, {"cloud_reset", true}};
    return pending;
}

bool IsValidForcePost(const json &post)
{
    if (!post.contains("task_id") || !post["task_id"].is_string() || !IsRecoveryTaskId(post["task_id"].get<string>()) ||
        !post.contains("database") || !IsForceIdentity(post["database"]) ||
        !post.contains("pending") || !post["pending"].is_object()) {
        return false;
    }
    const auto &pending = post["pending"];
    for (const auto &step : pending.items()) {
        const bool opening = step.key() == "month_open" || step.key() == "year_open";
        const bool replacing = step.key() == "month_swapping" || step.key() == "year_swapping";
        if ((!opening && !replacing && !InitialForcePostSteps().contains(step.key())) || step.value() != true) {
            return false;
        }
    }
    for (const string &name : {string("month"), string("year")}) {
        const auto states = pending.count(name) + pending.count(name + "_open") + pending.count(name + "_swapping");
        if (states > 1 || (states != 0 && !pending.contains("kv_acl"))) {
            return false;
        }
    }
    return !pending.contains("kv_acl") || pending.contains("kv_marker");
}

bool SaveForcePost(const string &path, const json &post)
{
    return WriteRecoveryFileAtomically(path, post.dump() + "\n");
}

bool PersistCompletedForceRebuild(const string &statusPath, const json &progress, int64_t count)
{
    // The public completion record can be cleared immediately. Save the remaining work separately
    // before removing the resumable status. No post worker can start while that status exists.
    const json post = {{"task_id", progress.at("task_id")}, {"database", progress.at("database")},
        {"pending", InitialForcePostSteps()}};
    CHECK_AND_RETURN_RET_LOG(SaveForcePost(GetForcePostPath(statusPath), post), false,
        "[REBUILD] cannot persist post_process");
    const json completed = BuildCompletedForceProgress(progress, count);
    if (!WriteRecoveryFileAtomically(GetCompletedForcePath(statusPath), completed.dump() + "\n")) {
        return false;
    }
    if (!RemoveRecoveryStatus(statusPath)) {
        // unlink can succeed before the directory fsync fails. Restore resumable finalizing state.
        CHECK_AND_PRINT_LOG(WriteRecoveryStatus(statusPath, progress), "[REBUILD] cannot retain finalizing status");
        return false;
    }
    return true;
}

bool RemoveCompletedForceRebuild(const string &statusPath)
{
    const string path = GetCompletedForcePath(statusPath);
    if (unlink(path.c_str()) != 0) {
        return errno == ENOENT;
    }
    return SyncRecoveryDirectory(filesystem::path(path).parent_path().string());
}

string ReadStoredForceRebuildInfo(const string &statusPath)
{
    const string resolvedPath = statusPath.empty() ?
        (filesystem::path(GetRecoveryRdbDirectory()) / FORCE_STATUS_FILE).string() : statusPath;
    {
        lock_guard<mutex> lock(g_forceMutex);
        if (g_forceActive.load() && g_forceCachePath == resolvedPath && !g_forceCache.is_null()) {
            return g_forceCache.dump();
        }
    }
    json saved;
    const auto active = ReadForceStatus(resolvedPath, saved);
    if (active == ForceStatusRead::OK && HasActiveForceStatus(saved)) {
        return ForcePublicProgress(saved).dump();
    }
    if (active != ForceStatusRead::MISSING) {
        return {};
    }
    const auto result = ReadForceStatus(GetCompletedForcePath(resolvedPath), saved);
    if (result == ForceStatusRead::MISSING) {
        return ForcePublicProgress(json::object()).dump();
    }
    if (result != ForceStatusRead::OK || saved.value("state", json()) !=
        static_cast<int32_t>(RebuildProgressState::COMPLETED)) {
        return {};
    }
    return saved.dump();
}

static ForceDatabaseMatch RebindCommittedForceTask(const string &path, const json &identity,
    json &progress, const string &taskId)
{
    json updated = progress;
    updated["database"] = identity;
    updated["import_attempted"] = true;
    updated["phase"] = PHASE_FINALIZING;
    updated = EncodeForceProgress(updated);
    if (!WriteRecoveryFileAtomically(path, updated.dump() + "\n")) {
        MEDIA_ERR_LOG("[REBUILD] cannot persist committed-main task binding");
        return ForceDatabaseMatch::DEFER;
    }
    SyncForcePendingForPath(path, true);
    progress = std::move(updated);
    MEDIA_INFO_LOG("[REBUILD] rebound committed task=%{public}s to imported main", taskId.c_str());
    return ForceDatabaseMatch::MATCHED;
}

static ForceDatabaseMatch RebindForceTaskToRebuiltMain(const string &path, const json &identity,
    json &progress, bool rebuilt)
{
    auto main = MediaLibraryRdbStore::GetRawChecked();
    // The file at this path changed. A cached connection can still read the old receipt or row count.
    if (main == nullptr || MediaLibraryRdbStore::ReopenRebuiltMainStore(main) != E_OK) {
        return ForceDatabaseMatch::DEFER;
    }
    const auto sameOwner = [&main, &identity]() {
        return MediaLibraryRdbStore::GetRawChecked() == main && ReadRecoveryFileIdentity(main->GetPath()) == identity;
    };
    const string taskId = progress["task_id"].get<string>();
    if (IsForceImportUnsettled(progress)) {
        string imported;
        if (!ReadImportedTask(*main, imported) || imported != taskId || !sameOwner()) {
            return ForceDatabaseMatch::DEFER;
        }
        return RebindCommittedForceTask(path, identity, progress, taskId);
    }
    int64_t count = -1;
    const int32_t countRc = main->ExecuteAndGetLong(count, "SELECT COUNT(1) FROM Photos");
    if (countRc != E_OK || !sameOwner()) {
        MEDIA_WARN_LOG("[REBUILD] defer rebuilt-main check, countRc=%{public}d", countRc);
        return ForceDatabaseMatch::DEFER;
    }
    if (count > 0) {
        MEDIA_WARN_LOG("[REBUILD] replaced task database: main Photos=%{public}lld", static_cast<long long>(count));
        return ForceDatabaseMatch::REPLACED;
    }
    if (!rebuilt) {
        string check;
        const int32_t checkRc = main->ExecuteAndGetString(check, "PRAGMA quick_check(1)");
        if (checkRc != E_OK || check.empty() || !sameOwner()) {
            MEDIA_WARN_LOG("[REBUILD] defer rebuilt-main check, quickCheckRc=%{public}d", checkRc);
            return ForceDatabaseMatch::DEFER;
        }
        if (check != "ok") { return ForceDatabaseMatch::REPLACED; }
    }
    json updated = progress;
    updated["database"] = identity;
    updated = EncodeForceProgress(updated);
    if (!WriteRecoveryFileAtomically(path, updated.dump() + "\n")) {
        MEDIA_ERR_LOG("[REBUILD] cannot persist rebuilt-main task binding; keep previous task");
        return ForceDatabaseMatch::DEFER;
    }
    SyncForcePendingForPath(path, true);
    progress = std::move(updated);
    MEDIA_INFO_LOG("[REBUILD] rebound task=%{public}s to empty rebuilt main, phase=%{public}s rebuilt=%{public}d",
        progress["task_id"].get_ref<const string &>().c_str(),
        progress["phase"].get_ref<const string &>().c_str(), rebuilt);
    return ForceDatabaseMatch::MATCHED;
}

ForceDatabaseMatch MatchForceDatabase(const string &path, json &progress, bool rebuilt)
{
    if (!HasActiveForceStatus(progress)) { return ForceDatabaseMatch::REPLACED; }
    const string mainPath = (filesystem::path(path).parent_path() / "media_library.db").string();
    const json identity = ReadRecoveryFileIdentity(mainPath);
    if (identity.is_null()) {
        MEDIA_WARN_LOG("[REBUILD] defer task identity check: main identity unavailable");
        return ForceDatabaseMatch::DEFER;
    }
    if (progress["database"] == identity) { return ForceDatabaseMatch::MATCHED; }
    const auto stageDirectory = GetRecoveryStageDirectory(mainPath, progress["task_id"].get<string>());
    int statError = 0;
    const bool unrecorded = progress["phase"] == PHASE_PREPARING && progress["staging"].is_null();
    const bool ownedDirectory = IsRecoveryStageDirectory(stageDirectory, &statError, unrecorded);
    const string stagePath = (stageDirectory / filesystem::path(mainPath).filename()).string();
    const json staging = ownedDirectory ? ReadRecoveryFileIdentity(stagePath, true, &statError) : json();
    if (statError != 0 && statError != ENOENT) {
        MEDIA_WARN_LOG("[REBUILD] defer staging identity check errno=%{public}d", statError);
        return ForceDatabaseMatch::DEFER;
    }
    const bool stageValid = (unrecorded && (statError == ENOENT || !staging.is_null())) ||
        (!staging.is_null() && staging == progress["staging"]);
    if (!stageValid) {
        MEDIA_WARN_LOG("[REBUILD] replaced task database: staging identity mismatch");
        return IsForceImportUnsettled(progress) ? ForceDatabaseMatch::DEFER : ForceDatabaseMatch::REPLACED;
    }
    const auto match = RebindForceTaskToRebuiltMain(path, identity, progress, rebuilt);
    return match == ForceDatabaseMatch::REPLACED && IsForceImportUnsettled(progress) ?
        ForceDatabaseMatch::DEFER : match;
}

bool ClearOwnedForceFlag()
{
    CHECK_AND_RETURN_RET_LOG(system::SetParameter(CLONE_FLAG, "0"), false, "[REBUILD] cannot clear clone flag");
    return true;
}

bool CleanInvalidForceStatus(const string &path, const json &progress)
{
    if (IsFutureForceStatus(progress)) {
        MEDIA_WARN_LOG("[REBUILD] newer status version is preserved");
        return false;
    }
    const auto legacyFlag = progress.find("force_rebuild");
    const bool oldFormal = legacyFlag != progress.end() && legacyFlag->is_boolean() && legacyFlag->get<bool>();
    const bool knownTask = progress.is_object() && progress.contains("task_id") && progress["task_id"].is_string() &&
        IsRecoveryTaskId(progress["task_id"].get<string>()) && progress.contains("staging");
    if (knownTask && (HasActiveForceStatus(progress) || oldFormal)) {
        const string main = (filesystem::path(path).parent_path() / "media_library.db").string();
        const auto directory = GetRecoveryStageDirectory(main, progress["task_id"].get<string>());
        const string stage = (directory / "media_library.db").string();
        int statError = 0;
        const bool unrecorded = progress["staging"].is_null();
        const bool preparing = HasActiveForceStatus(progress) && progress["phase"] == PHASE_PREPARING;
        const bool ownedDirectory = IsRecoveryStageDirectory(directory, &statError, unrecorded && preparing);
        if (!ownedDirectory && statError != ENOENT) {
            return false;
        }
        const json identity = ownedDirectory ? ReadRecoveryFileIdentity(stage, true, &statError) : json();
        if (statError != 0 && statError != ENOENT) { return false; }
        if ((unrecorded && (statError == ENOENT || (preparing && !identity.is_null()))) ||
            (!identity.is_null() && identity == progress["staging"])) {
            CHECK_AND_RETURN_RET_LOG(RemoveForceStaging(main, progress), false,
                "[REBUILD] stale staging cleanup failed");
        }
    }
    MEDIA_WARN_LOG("[REBUILD] remove invalid or replaced-database formal status");
    return RemoveRecoveryStatus(path);
}

ForceDatabaseMatch ReloadForceProgress(const string &path, json &active)
{
    json saved;
    const auto readResult = ReadForceStatus(path, saved);
    if (readResult == ForceStatusRead::READ_ERROR || IsFutureForceStatus(saved)) { return ForceDatabaseMatch::DEFER; }
    if (readResult != ForceStatusRead::OK || !HasActiveForceStatus(saved)) { return ForceDatabaseMatch::REPLACED; }
    if (saved["database"] != active["database"] || saved["task_id"] != active["task_id"]) {
        return ForceDatabaseMatch::DEFER;
    }
    const string mainPath = (filesystem::path(path).parent_path() / "media_library.db").string();
    const json identity = ReadRecoveryFileIdentity(mainPath);
    if (identity.is_null() || saved["database"] != identity) {
        // Only an owned task that has not attempted import can exhaust retries and fail safely.
        if (IsForceImportUnsettled(active) || IsForceImportUnsettled(saved)) {
            return ForceDatabaseMatch::DEFER;
        }
        MEDIA_WARN_LOG("[REBUILD] main unavailable before import, missing=%{public}d", identity.is_null());
        return ForceDatabaseMatch::MAIN_UNAVAILABLE;
    }
    if (IsForceImportUnsettled(active) && (saved["staging"] != active["staging"] || !IsForceImportUnsettled(saved))) {
        return ForceDatabaseMatch::DEFER;
    }
    DecodeForceProgress(saved);
    active = std::move(saved);
    return ForceDatabaseMatch::MATCHED;
}
} // namespace OHOS::Media
