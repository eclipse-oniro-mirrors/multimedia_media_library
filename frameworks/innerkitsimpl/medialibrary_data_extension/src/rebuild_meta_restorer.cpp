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

#include "medialibrary_meta_recovery.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>
#include <sys/statvfs.h>
#include <type_traits>
#include <unistd.h>
#include <variant>

#include "acl.h"
#ifdef HAS_BATTERY_MANAGER_PART
#include "battery_srv_client.h"
#endif
#include "cloud_sync_manager.h"
#include "cloud_sync_utils.h"
#include "application_context.h"
#include "rdb_helper.h"
#include "medialibrary_restore.h"
#include "reverse_clone_restore_marker.h"
#include "media_change_info.h"
#include <fstream>
#include "dfx_utils.h"
#include "directory_ex.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_manager.h"
#include "account_scope.h"
#endif
#include "fdsan_fd.h"
#include "ipc_skeleton.h"
#include "media_asset_bucket_type.h"
#include "media_edit_utils.h"
#include "media_image_framework_utils.h"
#include "media_player_framework_utils.h"
#include "media_scanner_db.h"
#include "media_scanner_manager.h"
#include "global_scanner.h"
#include "media_unique_number_column.h"
#include "medialibrary_album_fusion_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_notify.h"
#include "medialibrary_notify_new.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_tracer.h"
#include "metadata_extractor.h"
#include "mimetype_utils.h"
#include "moving_photo_file_utils.h"
#include "photo_file_utils.h"
#include "post_event_utils.h"
#include "parameters.h"
#include "permission_utils.h"
#include "preferences_helper.h"
#include "rdb_sql_utils.h"
#include "result_set_utils.h"
#include "scanner_utils.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_utils.h"
#ifdef HAS_THERMAL_MANAGER_PART
#include "thermal_mgr_client.h"
#endif
#include "media_string_utils.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include <sstream>
#include <sys/vfs.h>

#include "file_const.h"
#include "file_scan_utils.h"
#endif


#include "meta_backup_serializer.h"
#include "rebuild_meta_restorer.h"
#include "rebuild_original_metadata.h"
#include "rebuild_staging_calibrator.h"
#include "rebuild_status_store.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

bool IsNormalPhotoBucket(string_view name)
{
    int32_t bucket = 0;
    const auto result = from_chars(name.data(), name.data() + name.size(), bucket);
    return result.ec == std::errc() && result.ptr == name.data() + name.size() &&
        bucket >= 0 && bucket < SHARE_ALBUM_BUCKET_OFFSET;
}

#ifdef MEDIALIBRARY_LAKE_SUPPORT
bool IsLakeRecoveryRequired()
{
    return system::GetParameter("persist.hmos_fusion_mgr.ctl.support_hmos", "false") == "true";
}

bool IsLakeRecoveryMounted()
{
    struct statfs lake {};
    struct statfs docs {};
    if (statfs(LAKE_SCAN_DIR.c_str(), &lake) != 0 || statfs(FILE_MANAGER_SCAN_DIR.c_str(), &docs) != 0) {
        return false;
    }
    if (memcmp(&lake.f_fsid, &docs.f_fsid, sizeof(lake.f_fsid)) != 0) {
        return true;
    }
    string alias = FileScanUtils::GetCurrentInLakeLogicPrefix();
    if (!alias.empty() && alias.back() == '/') {
        alias.pop_back();
    }
    ifstream mounts("/proc/self/mountinfo");
    string line;
    while (getline(mounts, line)) {
        istringstream fields(line);
        string id;
        string parent;
        string device;
        string root;
        string mountPoint;
        if ((fields >> id >> parent >> device >> root >> mountPoint) &&
            (mountPoint == LAKE_SCAN_DIR || mountPoint == alias)) {
            return true;
        }
    }
    return false;
}

static int32_t CollectExcludedLakeOriginals(const string &metaDir, unordered_set<string> &excluded)
{
    std::error_code error;
    auto it = filesystem::recursive_directory_iterator(metaDir, error);
    if (error == std::errc::no_such_file_or_directory) {
        error.clear();
    }
    for (const filesystem::recursive_directory_iterator end; !error && it != end; it.increment(error)) {
        const auto &path = it->path();
        if (path.extension() != META_RECOVERY_META_FILE_SUFFIX ||
            !filesystem::is_regular_file(it->symlink_status(error))) {
            continue;
        }
        ifstream input(path);
        const auto meta = json::parse(input, nullptr, false);
        const auto storage = meta.find(PhotoColumn::PHOTO_STORAGE_PATH);
        if (storage == meta.end() || !storage->is_string() ||
            (!SkipRecoveryMeta(meta) && IsNormalPhotoBucket(path.parent_path().filename().string()))) {
            continue;
        }
        for (const auto &alias : GlobalScanner::GetLakeRecoveryPathForms(storage->get_ref<const string &>())) {
            excluded.insert(filesystem::path(alias).lexically_normal().string());
        }
    }
    CHECK_AND_RETURN_RET(!error, E_HAS_FS_ERROR);
    return E_OK;
}

static void ReadPendingLakeDirectories(const json &scanInLake, LakeRecoveryCallbacks &callbacks)
{
    const auto pending = scanInLake.find("pendingDirs");
    if (!callbacks.queueOverflowFallback && pending != scanInLake.end() && pending->is_array() &&
        pending->size() <= LakeRecoveryCallbacks::MAX_PENDING_DIRS) {
        size_t pathBytes = 0;
        for (const auto &path : *pending) {
            if (!path.is_string()) {
                callbacks.pendingDirs.clear();
                break;
            }
            const auto &dir = path.get_ref<const string &>();
            pathBytes += dir.size();
            if (pathBytes > LakeRecoveryCallbacks::MAX_PENDING_PATH_BYTES) {
                callbacks.pendingDirs.clear();
                break;
            }
            callbacks.pendingDirs.push_back(dir);
        }
    }
}

static void BindLegacyLakeCheckpoints(json &progress, const string &statusPath,
    const std::function<void(int32_t)> &onDirInserted, LakeRecoveryCallbacks &callbacks)
{
    callbacks.checkpoint = [&progress, &statusPath, &onDirInserted](const LakeRecoveryDirectory &,
        int32_t dirInserted, int32_t,
        const vector<string> &pendingDirs, bool queueOverflow, bool rootVerifyPending) {
        auto &scanInLake = progress["scanInLake"];
        scanInLake["pendingDirs"] = pendingDirs;
        scanInLake["queueOverflowFallback"] = queueOverflow;
        scanInLake["rootVerifyPending"] = rootVerifyPending;
        onDirInserted(dirInserted);
        return WriteRecoveryStatus(statusPath, progress) ? E_OK : E_FILE_OPER_FAIL;
    };
}

static void BindForceLakeCheckpoints(json &progress, const string &statusPath, LakeRecoveryCallbacks &callbacks)
{
    callbacks.rootVerifyPending = false;
    callbacks.beginDirectory = [](const LakeRecoveryDirectory &directory, LakeRecoveryCounts &counts,
        bool &replay) {
        ForceUnitStats saved;
        const int32_t rc = BeginForceUnit("lake", directory.relativePath, saved, replay);
        counts = {saved.scanned, saved.inserted, saved.skipped, saved.failed};
        return rc;
    };
    callbacks.rollbackDirectory = []() { RollbackForceUnit(); };
    callbacks.checkpointWithStats = [&progress, &statusPath](const LakeRecoveryDirectory &directory,
        const LakeRecoveryCounts &counts, const vector<string> &pendingDirs, bool overflow) {
        if (g_forceContext->unitActive) {
            ForceUnitStats saved {counts.scanned, counts.inserted, counts.skipped, counts.failed, 0, 0, 0};
            const int32_t rc = CommitForceUnit("lake", directory.relativePath, saved);
            CHECK_AND_RETURN_RET(rc == E_OK, rc);
        }
        if (!RefreshForceLedger(progress)) {
            g_forceContext->retryableFailure = true;
            return E_HAS_DB_ERROR;
        }
        json pending = pendingDirs;
        overflow = overflow || pending.size() > LakeRecoveryCallbacks::MAX_PENDING_DIRS ||
            pending.dump().size() > LakeRecoveryCallbacks::MAX_PENDING_PATH_BYTES;
        progress["lake_pending"] = {{"dirs", overflow ? json::array() : pending}, {"overflow", overflow}};
        MEDIA_INFO_LOG("[REBUILD] lake checkpoint files=%{public}lld inserted=%{public}lld "
            "pending=%{public}zu overflow=%{public}d", static_cast<long long>(counts.scanned),
            static_cast<long long>(counts.inserted), pendingDirs.size(), overflow);
        return WriteRecoveryStatus(statusPath, progress) ? E_OK : E_FILE_OPER_FAIL;
    };
}

static int32_t RestoreLakeOriginals(const string &metaDir, json &progress, const string &statusPath,
    int32_t &inserted, int32_t &skipped, const std::unordered_set<string> &extraExcluded,
    const std::function<void(int32_t)> &onDirInserted)
{
    CHECK_AND_RETURN_RET(IsLakeRecoveryRequired() && !(g_forceContext && g_forceContext->skipLake), E_OK);
    CHECK_AND_RETURN_RET_LOG(IsLakeRecoveryMounted(), E_HAS_FS_ERROR, "[REBUILD] lake unavailable before scan");
    std::unordered_set<string> excluded = extraExcluded;
    const int32_t excludeRc = CollectExcludedLakeOriginals(metaDir, excluded);
    CHECK_AND_RETURN_RET(excludeRc == E_OK, excludeRc);

    auto &scanInLake = progress["scanInLake"];
    if (!scanInLake.is_object()) {
        scanInLake = {
            {"pendingDirs", json::array()},
            {"rootVerifyPending", false},
            {"queueOverflowFallback", false},
        };
    }
    LakeRecoveryCallbacks callbacks;
    if (g_forceContext != nullptr) {
        callbacks.onFileChecked = []() { CountForceCheckedFile(); };
        callbacks.shouldSkipMovingVideo = [](const string &path) { return IsRecoveryMovingVideo(path, path); };
    }
    callbacks.rootVerifyPending = scanInLake.value("rootVerifyPending", false);
    callbacks.queueOverflowFallback = scanInLake.value("queueOverflowFallback", false);
    ReadPendingLakeDirectories(scanInLake, callbacks);
    if (g_forceContext != nullptr) {
        BindForceLakeCheckpoints(progress, statusPath, callbacks);
    } else {
        BindLegacyLakeCheckpoints(progress, statusPath, onDirInserted, callbacks);
    }
    const auto staging = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET(staging != nullptr, E_HAS_DB_ERROR);
    return GlobalScanner::GetInstance().RunLakeRecoveryScan(
        *staging, LAKE_SCAN_DIR, inserted, skipped, excluded, callbacks);
}
#endif

void MediaLibraryMetaRecovery::SyncExcludedLakePaths(json &progress)
{
    const auto saved = progress.find("excluded_lake_paths");
    if (saved != progress.end()) {
        for (const auto &path : *saved) { excludedLakePaths_.insert(path.get<string>()); }
    }
    vector<string> paths(excludedLakePaths_.begin(), excludedLakePaths_.end());
    sort(paths.begin(), paths.end());
    progress["excluded_lake_paths"] = std::move(paths);
}

int32_t MediaLibraryMetaRecovery::RestoreRebuildMetaPhase(RebuildSessionContext &context,
    const string &cloudFilesDir, const string &albumPath)
{
    auto &progress = *context.progress;
    const auto &statusPath = context.statusPath;
    const auto &taskId = context.taskId;
    const int64_t phaseStart = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("[REBUILD] phase_begin task=%{public}s phase=%{public}s", taskId.c_str(), PHASE_META);
    metaStatus.clear();
    for (const auto &bucket : progress["meta_buckets"].items()) {
        metaStatus.insert(stoi(bucket.key()));
    }
    auto stageStore = MediaLibraryRdbStore::GetRawChecked();
    CHECK_AND_RETURN_RET(stageStore != nullptr, E_HAS_DB_ERROR);
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    const int32_t indexRc = GlobalScanner::CreateLakeRecoveryIndex(*stageStore);
    CHECK_AND_RETURN_RET_LOG(indexRc == E_OK, indexRc, "Cannot create temporary lake recovery index");
#endif
    const int32_t mapsRc = LoadAlbumMaps(albumPath);
    CHECK_AND_RETURN_RET(mapsRc == E_OK, mapsRc);
    MEDIA_INFO_LOG("Photo recovery start");
    const int32_t metaResult = PhotoRecovery(cloudFilesDir + ".meta/Photo");
    recoverySuccCnt_ = context.metaCount;
    oldAlbumIdToLpath.clear();
    lpathToNewAlbumId.clear();
    emptyLpathUserAlbumIds_.clear();
    MEDIA_INFO_LOG("Photo recovery end, rc=%{public}d", metaResult);
    MEDIA_INFO_LOG("[REBUILD] phase_end task=%{public}s phase=%{public}s rc=%{public}d costMs=%{public}lld",
        taskId.c_str(), PHASE_META, metaResult,
        static_cast<long long>(MediaFileUtils::UTCTimeMilliSeconds() - phaseStart));
    CHECK_AND_RETURN_RET(metaResult == E_OK, metaResult);

    // Calibrate UniqueNumber right after Meta recovery before scanning missing originals.
    const int32_t calibrationRc = CalibrateUniqueNumberInStagingDb(*stageStore);
    CHECK_AND_RETURN_RET(calibrationRc == E_OK, calibrationRc);

    progress[META_TOTAL_STATUS_KEY] = recoveryTotalBackupCnt_.load();
    progress["meta_succeeded"] = recoverySuccCnt_.load();
    SyncExcludedLakePaths(progress);

    progress["phase"] = PHASE_SCAN_OUT_OF_LAKE;
    CHECK_AND_RETURN_RET_LOG(WriteRecoveryStatus(statusPath, progress), E_FILE_OPER_FAIL,
        "Failed to persist rebuild out-of-lake scan phase");
    return E_OK;
}

static bool RecordRecoveryPhaseResult(RebuildSessionContext &context, int32_t &failureCode, int32_t result)
{
    if (result == E_OK) {
        return true;
    }
    failureCode = result;
    if (result == E_HAS_FS_ERROR) {
        context.retryableFailure = true;
    }
    return false;
}

bool MediaLibraryMetaRecovery::RestoreOriginalsAfterMeta(RebuildSessionContext &context,
    const string &cloudFilesDir, int32_t &failureCode)
{
    const auto &statusPath = context.statusPath;
    auto &progress = *context.progress;
    auto onScanInserted = [this](int32_t delta) {
        if (delta > 0) {
            recoveredFromScanCnt_.fetch_add(delta);
        }
    };

    if (progress["phase"] == PHASE_SCAN_OUT_OF_LAKE) {
        const int32_t scanResult = ScanOutOfLakeOriginals(cloudFilesDir, context.taskId, onScanInserted);
        CHECK_AND_RETURN_RET(RecordRecoveryPhaseResult(context, failureCode, scanResult), false);
        progress["phase"] = PHASE_SCAN_IN_LAKE;
        CHECK_AND_RETURN_RET_LOG(WriteRecoveryStatus(statusPath, progress), false,
            "Failed to persist rebuild in-lake scan phase");
    }

    if (progress["phase"] == PHASE_SCAN_IN_LAKE) {
#ifdef MEDIALIBRARY_LAKE_SUPPORT
        const string &taskId = context.taskId;
        const int64_t phaseStart = MediaFileUtils::UTCTimeMilliSeconds();
        MEDIA_INFO_LOG("[REBUILD] phase_begin task=%{public}s phase=%{public}s", taskId.c_str(), PHASE_SCAN_IN_LAKE);
        int32_t lakeInserted = 0;
        int32_t lakeSkipped = 0;
        const int32_t lakeResult = RestoreLakeOriginals(cloudFilesDir + ".meta/Photo", progress, statusPath,
            lakeInserted, lakeSkipped, excludedLakePaths_, onScanInserted);
        MEDIA_INFO_LOG("Rebuild lake originals end, rc=%{public}d inserted=%{public}d skipped=%{public}d",
            lakeResult, lakeInserted, lakeSkipped);
        MEDIA_INFO_LOG("[REBUILD] phase_end task=%{public}s phase=%{public}s rc=%{public}d costMs=%{public}lld",
            taskId.c_str(), PHASE_SCAN_IN_LAKE, lakeResult,
            static_cast<long long>(MediaFileUtils::UTCTimeMilliSeconds() - phaseStart));
        CHECK_AND_RETURN_RET(RecordRecoveryPhaseResult(context, failureCode, lakeResult), false);
#endif

        progress["phase"] = PHASE_VERIFYING;
        CHECK_AND_RETURN_RET_LOG(WriteRecoveryStatus(statusPath, progress), false,
            "Failed to persist rebuild verification phase");
    }
    return true;
}

bool MediaLibraryMetaRecovery::RestoreRebuildAlbumPhase(RebuildSessionContext &context,
    const string &albumPath, int32_t &failureCode)
{
    auto &progress = *context.progress;
    const auto &statusPath = context.statusPath;
    const auto &taskId = context.taskId;
    const int64_t phaseStart = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("[REBUILD] phase_begin task=%{public}s phase=%{public}s", taskId.c_str(), PHASE_ALBUMS);
    int32_t albumResult = E_OK;
    MEDIA_INFO_LOG("Album recovery start");
    if (HasRecoveryStatus(albumPath)) {
        albumResult = AlbumRecovery(albumPath);
    }
    MEDIA_INFO_LOG("Album recovery end, rc=%{public}d", albumResult);
    MEDIA_INFO_LOG("[REBUILD] phase_end task=%{public}s phase=%{public}s rc=%{public}d costMs=%{public}lld",
        taskId.c_str(), PHASE_ALBUMS, albumResult,
        static_cast<long long>(MediaFileUtils::UTCTimeMilliSeconds() - phaseStart));
    CHECK_AND_RETURN_RET(RecordRecoveryPhaseResult(context, failureCode, albumResult), false);
    progress["phase"] = PHASE_META;
    CHECK_AND_RETURN_RET_LOG(WriteRecoveryStatus(statusPath, progress), false,
        "Failed to persist rebuild meta phase");
    return true;
}

bool MediaLibraryMetaRecovery::RestoreRecoveryRecords(RebuildSessionContext &context, int32_t &failureCode)
{
    auto &progress = *context.progress;
    const auto &statusPath = context.statusPath;
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    if (progress["phase"] != PHASE_VERIFYING && !context.skipLake && !IsLakeRecoveryMounted()) {
        MEDIA_ERR_LOG("Rebuild lake mount not ready, keep recovery progress");
        return RecordRecoveryPhaseResult(context, failureCode, E_HAS_FS_ERROR);
    }
#endif
    std::string cloudFilesDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES);
    MimeTypeUtils::InitMimeTypeMap();
    excludedLakePaths_.clear();
    SyncExcludedLakePaths(progress);
    MEDIA_INFO_LOG("[REBUILD] resume excluded lake paths=%{public}zu", excludedLakePaths_.size());

    recoverySuccCnt_.store(context.metaCount);
    struct ScopedActiveRebuildProgress {
        MediaLibraryMetaRecovery *owner;
        ScopedActiveRebuildProgress(MediaLibraryMetaRecovery *self, json *p, const string &s) : owner(self)
        {
            owner->activeRebuildProgress_ = p;
            owner->activeRebuildStatusPath_ = s;
        }
        ~ScopedActiveRebuildProgress()
        {
            owner->activeRebuildProgress_ = nullptr;
            owner->activeRebuildStatusPath_.clear();
        }
    } activeProgressGuard(this, &progress, statusPath);

    const string albumPath = cloudFilesDir + ".meta/album.json";
    if (progress["phase"] == PHASE_ALBUMS) {
        CHECK_AND_RETURN_RET(RestoreRebuildAlbumPhase(context, albumPath, failureCode), false);
    }

    if (progress["phase"] == PHASE_META) {
        const int32_t rc = RestoreRebuildMetaPhase(context, cloudFilesDir, albumPath);
        CHECK_AND_RETURN_RET(RecordRecoveryPhaseResult(context, failureCode, rc), false);
    }

    const auto metaTotal = progress.find(META_TOTAL_STATUS_KEY);
    recoveryTotalBackupCnt_ = metaTotal != progress.end() && metaTotal->is_number_integer() ?
        metaTotal->get<int64_t>() : 0;
    recoverySuccCnt_ = context.metaCount;

    return RestoreOriginalsAfterMeta(context, cloudFilesDir, failureCode);
}

int32_t GetTotalBackupFileCount()
{
    int count = 0;
    const string path = MediaPathUtils::ConvertCloudPathToLocalPath(
        MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES) + ".meta/Photo");
    if (access(path.c_str(), F_OK) != E_OK) {
        return count;
    }

    filesystem::path dir(path);
    std::error_code ec;
    auto iter = filesystem::recursive_directory_iterator(dir, ec);
    CHECK_AND_RETURN_RET_LOG(!ec, count, "Iterator creation failed: %{public}s", ec.message().c_str());
    for (; iter != filesystem::recursive_directory_iterator(); iter.increment(ec)) {
        if (ec) {
            MEDIA_ERR_LOG("Iteration error: %{public}s", ec.message().c_str());
            ec.clear();
            continue;
        }
        std::error_code fsec;
        if (!iter->is_regular_file(fsec) || fsec) {
            if (fsec && fsec != std::errc::no_such_file_or_directory) {
                MEDIA_WARN_LOG("Check backup entry failed: %{public}s", fsec.message().c_str());
            }
            continue;
        }
        if (iter->path().extension() == ".json") {
            ++count;
        }
    }
    if (ec) {
        MEDIA_WARN_LOG("Backup count ended with iteration error: %{public}s", ec.message().c_str());
    }

    return count;
}

int32_t MediaLibraryMetaRecovery::PhotoRecovery(const string &path)
{
    string realPath;
    int32_t bucket_id = -1;

    if (!PathToRealPath(path, realPath)) {
        const int error = errno;
        if (error == ENOENT) {
            metaStatus.clear();
            MEDIA_ERR_LOG("no meta file no need to recovery");
            return E_OK;
        }
        MEDIA_ERR_LOG("Failed to get real path %{private}s, errno %{public}d", path.c_str(), error);
        if (g_forceContext != nullptr && (error == EIO || error == EACCES)) { return E_HAS_FS_ERROR; }
        return E_INVALID_PATH;
    }

    recoveryTotalBackupCnt_ = GetTotalBackupFileCount();
    MEDIA_INFO_LOG("recovery success total backup=%{public}" PRId64, recoveryTotalBackupCnt_.load());

    if (!ScannerUtils::IsDirectory(realPath)) {
        MEDIA_ERR_LOG("The path %{private}s is not a directory", realPath.c_str());
        return E_INVALID_PATH;
    }

    const auto photoSchema = QueryTableColumnSchema(PhotoColumn::PHOTOS_TABLE);
    if (photoSchema.empty()) {
        MEDIA_ERR_LOG("PhotoRecovery: QueryTableColumnSchema failed");
        return E_HAS_DB_ERROR;
    }

    int err = ScanMetaDir(path, bucket_id, photoSchema);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to ScanMetaDir, errCode=%{public}d", err);
    }

    if (activeRebuildProgress_ == nullptr) {
        recoverySuccCnt_ = ReadMetaRecoveryCountFromFile();
    }
    metaStatus.clear();

    return err;
}

int32_t MediaLibraryMetaRecovery::ScanMetaDir(const string &path, int32_t bucket_id)
{
    const auto photoSchema = QueryTableColumnSchema(PhotoColumn::PHOTOS_TABLE);
    if (photoSchema.empty()) {
        MEDIA_ERR_LOG("ScanMetaDir: QueryTableColumnSchema failed");
        return E_HAS_DB_ERROR;
    }
    return ScanMetaDir(path, bucket_id, photoSchema);
}

using RecoveryMetaBuckets = vector<pair<int32_t, string>>;

struct RecoveryMetaCollectContext {
    char *fName;
    size_t len;
    bool includeSubBuckets;
    RecoveryMetaBuckets &subBuckets;
    vector<string> &metaFiles;
    int &err;
};

static void CollectRecoveryMetaEntry(const char *name, RecoveryMetaCollectContext &ctx)
{
    if (!strcmp(name, ".") || !strcmp(name, "..")) {
        return;
    }

    const int32_t copyRc = strncpy_s(ctx.fName + ctx.len, FILENAME_MAX - ctx.len, name, FILENAME_MAX - ctx.len);
    if (copyRc != ERR_SUCCESS) {
        ctx.err = ERR_INCORRECT_PATH;
        return;
    }
    struct stat statInfo {};
    if (lstat(ctx.fName, &statInfo) == -1) {
        const int error = errno;
        if (!IsRecoveryFileMissing(error)) {
            MEDIA_ERR_LOG("Cannot stat recovery Meta entry, errno=%{public}d", error);
            ctx.err = E_HAS_FS_ERROR;
        }
        return;
    }

    string currentPath = ctx.fName;
    if (S_ISDIR(statInfo.st_mode)) {
        if (!ctx.includeSubBuckets || !IsNormalPhotoBucket(name)) {
            return;
        }
        ctx.subBuckets.emplace_back(atoi(name), std::move(currentPath));
        return;
    }
    if (S_ISREG(statInfo.st_mode) && MediaStringUtils::EndsWith(currentPath, META_RECOVERY_META_FILE_SUFFIX)) {
        ctx.metaFiles.push_back(std::move(currentPath));
    }
}

static int32_t ListRecoveryMetaDirectory(const string &path, bool includeSubBuckets,
    RecoveryMetaBuckets &subBuckets, vector<string> &metaFiles, bool &directoryRead)
{
    int err = E_OK;
    size_t len = path.length();
    if (len >= FILENAME_MAX - 1) {
        return ERR_INCORRECT_PATH;
    }

    std::array<char, FILENAME_MAX> fName {};
    const int32_t copyRc = strcpy_s(fName.data(), fName.size(), path.c_str());
    CHECK_AND_RETURN_RET(copyRc == ERR_SUCCESS, ERR_MEM_ALLOC_FAIL);
    fName[len++] = '/';
    DIR *dirPath = opendir(path.c_str());
    if (dirPath == nullptr) {
        const int error = errno;
        MEDIA_ERR_LOG("Failed to opendir %{public}s, errno %{public}d", DfxUtils::GetSafePath(path).c_str(), error);
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, -error},
            {KEY_OPT_FILE, path}, {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::RECOVERY_ERR, map);
        if (g_forceContext != nullptr && (error == EIO || error == EACCES || error == ENOENT)) {
            return E_HAS_FS_ERROR;
        }
        return ERR_NOT_ACCESSIBLE;
    }

    const auto readEntry = [dirPath]() {
        errno = 0;
        return readdir(dirPath);
    };
    RecoveryMetaCollectContext ctx {fName.data(), len, includeSubBuckets, subBuckets, metaFiles, err};
    while (const dirent *ent = readEntry()) {
        CollectRecoveryMetaEntry(ent->d_name, ctx);
    }
    if (errno != 0) {
        MEDIA_ERR_LOG("Cannot read recovery Meta directory, errno=%{public}d", errno);
        err = E_HAS_FS_ERROR;
    }

    closedir(dirPath);
    directoryRead = true;
    return err;
}

static void RecordRecoveredMeta(ForceUnitStats &counts, bool inserted, bool mismatch)
{
    if (inserted) {
        ++counts.inserted;
        ++g_forceContext->metaCount;
    } else {
        ++counts.skipped;
    }
    if (mismatch) {
        ++counts.mismatch;
    } else {
        ++counts.consistent;
    }
}

static int32_t HandleMetaWriteError(int32_t rc, ForceUnitStats *counts)
{
    if (counts == nullptr) {
        return rc;
    }
    ++counts->failed;
    if (rc != NativeRdb::E_SQLITE_CONSTRAINT && rc != E_INVALID_VALUES) {
        return rc;
    }
    // A constraint with ROLLBACK can end the whole transaction.
    CHECK_AND_RETURN_RET(g_forceContext->unitStore->IsInTransaction(), E_HAS_DB_ERROR);
    ++counts->skipped;
    ++counts->metaSkipped;
    return E_OK;
}

static int32_t HandleMetaReadError(int32_t rc, ForceUnitStats *counts, std::atomic<int64_t> &legacySkipped)
{
    if (rc == E_HAS_FS_ERROR) {
        MEDIA_ERR_LOG("ScanMetaDir: ReadRecoveryMetaJson fs error, rc=%{public}d", rc);
        return rc;
    }
    if (rc == E_INVALID_VALUES || rc == E_SYSCALL || rc == E_NO_SUCH_FILE) {
        MEDIA_DEBUG_LOG("ScanMetaDir: skip meta by policy or missing original, rc=%{public}d", rc);
    } else {
        MEDIA_WARN_LOG("ScanMetaDir: skip invalid or unreadable meta file, rc=%{public}d", rc);
    }
    if (counts != nullptr) {
        ++counts->skipped;
        ++counts->metaSkipped;
    } else {
        legacySkipped.fetch_add(1);
    }
    return E_OK;
}

int32_t MediaLibraryMetaRecovery::RestoreOneMetaFile(const string &currentPath,
    const vector<RecoveryTableColumn> &photoSchema, ForceUnitStats *counts, int32_t &recoverySuccessCnt)
{
    if (counts != nullptr) {
        ++counts->scanned;
    }
    if (g_forceContext != nullptr && g_forceContext->tick) { g_forceContext->tick(); }
    MEDIA_DEBUG_LOG("Recover Meta file, path=%{private}s", currentPath.c_str());
    json metadata;
    string mediaPath;
    string excludedLakePath;
    RecoveryValues fields;
    const int32_t read = ReadRecoveryMetaJson(currentPath, metadata, mediaPath, excludedLakePath, fields);
    if (read != E_OK) {
        return HandleMetaReadError(read, counts, metaSkippedCnt_);
    }
    const int32_t existing = CountRecoveryPhotos(mediaPath);
    CHECK_AND_RETURN_RET(existing >= 0, existing);
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    if (counts != nullptr && existing == 0 &&
        metadata.at(PhotoColumn::PHOTO_FILE_SOURCE_TYPE) == static_cast<int32_t>(FileSourceTypes::MEDIA_HO_LAKE)) {
        const auto &storagePath = metadata.at(PhotoColumn::PHOTO_STORAGE_PATH).get_ref<const string &>();
        const int32_t lakeRows = GlobalScanner::CountLakeRecoveryPhotos(*g_forceContext->unitStore, storagePath);
        CHECK_AND_RETURN_RET(lakeRows >= 0, E_HAS_DB_ERROR);
        if (lakeRows > 0) {
            MEDIA_WARN_LOG("ScanMetaDir: skip duplicate lake storage_path meta, existing=%{public}d path=%{private}s",
                lakeRows, mediaPath.c_str());
            ++counts->skipped;
            ++counts->metaSkipped;
            return E_OK;
        }
    }
#endif
    const int32_t write = existing == 1 ? UpdateExistingRecoveryPhoto(mediaPath, fields) :
        (counts == nullptr ? InsertMetadataJsonInDbRetry(mediaPath, metadata, fields, photoSchema) :
            InsertMetadataJsonInDb(mediaPath, metadata, fields, photoSchema));
    CHECK_AND_RETURN_RET(write == E_OK, HandleMetaWriteError(write, counts));
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    if (!excludedLakePath.empty()) {
        for (const auto &alias : GlobalScanner::GetLakeRecoveryPathForms(excludedLakePath)) {
            excludedLakePaths_.insert(filesystem::path(alias).lexically_normal().string());
        }
    }
#endif
    recoverySuccessCnt += existing == 0 ? 1 : 0;
    if (counts != nullptr) {
        RecordRecoveredMeta(*counts, existing == 0, HasRecoveryFieldMismatch(metadata, fields));
    }
    return E_OK;
}

int32_t MediaLibraryMetaRecovery::FinishLegacyMetaBucket(int32_t bucketId, int32_t recoverySuccessCnt)
{
    int32_t err = E_OK;
    if (activeRebuildProgress_ != nullptr && !activeRebuildStatusPath_.empty()) {
        metaStatus.insert(bucketId);
        recoverySuccCnt_.fetch_add(recoverySuccessCnt);
        json doneBuckets = json::array();
        for (const int32_t doneId : metaStatus) {
            doneBuckets.push_back(doneId);
        }
        (*activeRebuildProgress_)["meta_done_buckets"] = std::move(doneBuckets);
        (*activeRebuildProgress_)[META_TOTAL_STATUS_KEY] = recoveryTotalBackupCnt_.load();
        (*activeRebuildProgress_)["meta_succeeded"] = recoverySuccCnt_.load();
        SyncExcludedLakePaths(*activeRebuildProgress_);

        if (!WriteRecoveryStatus(activeRebuildStatusPath_, *activeRebuildProgress_)) {
            err = E_FILE_OPER_FAIL;
            MEDIA_ERR_LOG("write staged rebuild status failed");
        }
    } else {
        err = WriteMetaStatusToFile(to_string(bucketId), recoverySuccessCnt);
        if (err != E_OK) {
            MEDIA_ERR_LOG("write meta status failed");
        }
    }
    MEDIA_INFO_LOG("cur_bucket %{public}d recovery end", bucketId);
    return err;
}

int32_t MediaLibraryMetaRecovery::ScanChildMetaBuckets(const string &path,
    const vector<RecoveryTableColumn> &photoSchema, RecoveryMetaBuckets &subBuckets, int32_t err)
{
    // Traverse buckets in deterministic ascending numeric order (0, 1, 2, ...).
    std::sort(subBuckets.begin(), subBuckets.end(),
        [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &[curBucket, bucketPath] : subBuckets) {
        MEDIA_INFO_LOG("currentPath=%{public}s, path=%{public}s, cur_bucket %{public}d recovery start",
            DfxUtils::GetSafePath(bucketPath).c_str(), DfxUtils::GetSafePath(path).c_str(), curBucket);
        if (metaStatus.find(curBucket) != metaStatus.end()) {
            MEDIA_INFO_LOG("skip bucket id=%{public}d", curBucket);
            continue;
        }
        const int32_t bucketResult = ScanMetaDir(bucketPath, curBucket, photoSchema);
        if (bucketResult != E_OK) {
            if (g_forceContext != nullptr) { return bucketResult; }
            err = bucketResult;
        }
    }
    return err;
}

namespace {
constexpr size_t META_RESTORE_BATCH_SIZE = 300;

struct MetaBatchCursor {
    std::string lastPath;
    ForceUnitStats counts;
    std::vector<std::string> excluded;
};

int32_t ReadMetaBatchCursor(NativeRdb::RdbStore &stage, int32_t bucket, MetaBatchCursor &cursor)
{
    auto rows = stage.QuerySql("SELECT last_path, scanned, inserted, skipped, failed, meta_skipped, mismatch, "
        "consistent, excluded FROM media_rebuild_meta_cursor WHERE bucket = ?",
        vector<NativeRdb::ValueObject>{NativeRdb::ValueObject(bucket)});
    CHECK_AND_RETURN_RET(rows != nullptr, E_HAS_DB_ERROR);
    const int32_t row = rows->GoToFirstRow();
    if (row == NativeRdb::E_ROW_OUT_RANGE) {
        rows->Close();
        return E_OK;
    }
    CHECK_AND_RETURN_RET(row == NativeRdb::E_OK, row);
    CHECK_AND_RETURN_RET(rows->GetString(0, cursor.lastPath) == E_OK && !cursor.lastPath.empty(), E_HAS_DB_ERROR);
    int32_t column = 1;
    for (int64_t *count : {&cursor.counts.scanned, &cursor.counts.inserted, &cursor.counts.skipped,
        &cursor.counts.failed, &cursor.counts.metaSkipped, &cursor.counts.mismatch, &cursor.counts.consistent}) {
        CHECK_AND_RETURN_RET(rows->GetLong(column++, *count) == E_OK && *count >= 0, E_HAS_DB_ERROR);
    }
    string excludedText;
    CHECK_AND_RETURN_RET(rows->GetString(column, excludedText) == E_OK, E_HAS_DB_ERROR);
    rows->Close();
    auto excluded = json::parse(excludedText, nullptr, false);
    CHECK_AND_RETURN_RET(excluded.is_array() && all_of(excluded.begin(), excluded.end(),
        [](const json &path) { return path.is_string(); }), E_HAS_DB_ERROR);
    cursor.excluded = excluded.get<vector<string>>();
    return E_OK;
}

int32_t CommitMetaBatch(RebuildSessionContext &context, int32_t bucket, const string &lastPath,
    const ForceUnitStats &counts, const unordered_set<string> &excluded)
{
    auto &stage = *context.unitStore;
    int32_t rc = stage.ExecuteSql("INSERT OR REPLACE INTO media_rebuild_meta_cursor VALUES(?,?,?,?,?,?,?,?,?,?)",
        {bucket, lastPath, counts.scanned, counts.inserted, counts.skipped, counts.failed, counts.metaSkipped,
         counts.mismatch, counts.consistent, json(excluded).dump()});
    if (rc == E_OK) {
        rc = stage.Commit();
        context.unitActive = rc != E_OK;
    }
    if (rc == E_OK) {
        rc = stage.BeginTransaction();
        context.unitActive = rc == E_OK;
    }
    if (rc != E_OK) { context.retryableFailure = true; }
    return rc;
}
} // namespace

int32_t MediaLibraryMetaRecovery::RestoreFormalMetaBucket(int32_t bucket, const vector<string> &files,
    const vector<RecoveryTableColumn> &photoSchema)
{
    auto &context = *g_forceContext;
    const string unit = to_string(bucket);
    MetaBatchCursor cursor;
    bool replay = false;
    int32_t rc = BeginForceUnit("meta", unit, cursor.counts, replay);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    if (replay) {
        metaStatus.insert(bucket);
        return PublishForceLedger();
    }
    ForceUnitGuard guard {true};
    auto &stage = *context.unitStore;
    rc = stage.ExecuteSql("CREATE TABLE IF NOT EXISTS media_rebuild_meta_cursor (bucket INTEGER PRIMARY KEY, "
        "last_path TEXT NOT NULL, scanned INTEGER, inserted INTEGER, skipped INTEGER, failed INTEGER, "
        "meta_skipped INTEGER, mismatch INTEGER, consistent INTEGER, excluded TEXT)");
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    rc = ReadMetaBatchCursor(stage, bucket, cursor);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    excludedLakePaths_.insert(cursor.excluded.begin(), cursor.excluded.end());
    context.metaCount += cursor.counts.inserted;
    const auto first = upper_bound(files.begin(), files.end(), cursor.lastPath);
    rc = ScanFormalMetaBatches(bucket, first, files.end(), photoSchema, cursor.counts);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    rc = stage.ExecuteSql("DELETE FROM media_rebuild_meta_cursor WHERE bucket = ?", {NativeRdb::ValueObject(bucket)});
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    SyncExcludedLakePaths(*context.progress);
    rc = FinishForceUnit("meta", unit, cursor.counts, guard);
    if (rc == E_OK) {
        metaStatus.insert(bucket);
        recoverySuccCnt_ = context.metaCount;
    }
    return rc;
}

int32_t MediaLibraryMetaRecovery::ScanFormalMetaBatches(int32_t bucket, vector<string>::const_iterator first,
    vector<string>::const_iterator last, const vector<RecoveryTableColumn> &photoSchema, ForceUnitStats &counts)
{
    int32_t inserted = 0;
    size_t batchSize = 0;
    for (auto file = first; file != last; ++file) {
        const int32_t restore = RestoreOneMetaFile(*file, photoSchema, &counts, inserted);
        CHECK_AND_RETURN_RET(restore == E_OK, restore);
        if (++batchSize == META_RESTORE_BATCH_SIZE && next(file) != last) {
            const int32_t rc = CommitMetaBatch(*g_forceContext, bucket, *file, counts, excludedLakePaths_);
            CHECK_AND_RETURN_RET(rc == E_OK, rc);
            batchSize = 0;
        }
    }
    return E_OK;
}

int32_t MediaLibraryMetaRecovery::ScanMetaDir(const string &path, int32_t bucket_id,
    const std::vector<RecoveryTableColumn> &photoSchema)
{
    const bool formalBucket = g_forceContext != nullptr && bucket_id >= 0;
    RecoveryMetaBuckets subBuckets;
    vector<string> metaFiles;
    bool directoryRead = false;
    int32_t err = ListRecoveryMetaDirectory(path, !formalBucket, subBuckets, metaFiles, directoryRead);
    CHECK_AND_RETURN_RET(err == E_OK || (g_forceContext == nullptr &&
        (err == E_HAS_FS_ERROR || err == ERR_INCORRECT_PATH) && directoryRead), err);

    err = ScanChildMetaBuckets(path, photoSchema, subBuckets, err);
    CHECK_AND_RETURN_RET(err == E_OK || g_forceContext == nullptr, err);

    std::sort(metaFiles.begin(), metaFiles.end());
    if (formalBucket) {
        return RestoreFormalMetaBucket(bucket_id, metaFiles, photoSchema);
    }
    if (g_forceContext != nullptr) {
        return err;
    }
    int32_t recoverySuccessCnt = 0;
    for (const string &file : metaFiles) {
        const int32_t rc = RestoreOneMetaFile(file, photoSchema, nullptr,
            recoverySuccessCnt);
        if (rc != E_OK) {
            err = rc;
        }
    }

    if (bucket_id != -1 && err == E_OK) {
        return FinishLegacyMetaBucket(bucket_id, recoverySuccessCnt);
    }

    return err;
}

static bool IsForceSourceDirectory(const string &path)
{
    struct stat info {};
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && access(path.c_str(), R_OK | X_OK) == 0;
}

#ifdef MEDIALIBRARY_LAKE_SUPPORT
static bool CheckLakeSource(RebuildSessionContext &context, bool lastProbe)
{
    if (!IsLakeRecoveryRequired()) {
        context.skipLake = true;
        return true;
    }
    const auto &pending = context.progress->at("lake_pending");
    context.lakeObserved = context.lakeObserved || !pending.at("dirs").empty() || pending.at("overflow").get<bool>() ||
        !context.progress->at("excluded_lake_paths").empty();
    context.skipLake = false;
    if (access(LAKE_SCAN_DIR.c_str(), R_OK | X_OK) == 0) {
        context.lakeObserved = true;
        return IsLakeRecoveryMounted();
    }
    const int error = errno;
    // On restart the parent directory can appear before the lake is mounted.
    const bool absent = error == ENOENT && !context.lakeObserved &&
        access(FILE_MANAGER_SCAN_DIR.c_str(), R_OK | X_OK) == 0;
    if (lastProbe && (absent || error == EACCES)) {
        context.skipLake = true;
        MEDIA_WARN_LOG("[REBUILD] skip unavailable lake root, errno=%{public}d", error);
        return true;
    }
    return false;
}
#endif

static bool ForceSourcesReady(RebuildSessionContext &context, bool lastProbe)
{
    const string root = MediaPathUtils::ConvertCloudPathToLocalPath(
        MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES));
    if (!IsForceSourceDirectory(root + ".meta") || !IsForceSourceDirectory(root + "Photo")) { return false; }
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    return CheckLakeSource(context, lastProbe);
#else
    return true;
#endif
}

bool WaitForceSourcesReady(RebuildSessionContext &context)
{
    constexpr std::array<int32_t, 4> waits = {1, 2, 4, 8};
    for (int32_t seconds : waits) {
        if (ForceSourcesReady(context, !context.resumed)) {
            return true;
        }
        MEDIA_WARN_LOG("[REBUILD] source storage not ready; retry in %{public}d s", seconds);
        this_thread::sleep_for(chrono::seconds(seconds));
    }
    CHECK_AND_RETURN_RET_LOG(ForceSourcesReady(context, true), false,
        "[REBUILD] source storage unavailable after startup retries");
    return true;
}
} // namespace OHOS::Media
