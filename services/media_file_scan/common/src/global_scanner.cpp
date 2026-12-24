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
#define MLOG_TAG "GlobalScanner"

#include "global_scanner.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <deque>
#include <dirent.h>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>
#include <iostream>
#include <iterator>
#include <cinttypes>
#include <sys/stat.h>
#include <unordered_map>

#include "check_dfx_collector.h"
#include "check_scene_helper.h"
#include "i_scan_policy.h"
#include "file_scanner.h"
#include "file_scan_utils.h"
#include "media_time_utils.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log_utils.h"
#include "photo_album_column.h"
#include "values_bucket.h"
#include "folder_scanner.h"
#include "folder_scanner_utils.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_errno.h"
#include "userfile_manager_types.h"
#include "media_lake_clone_event_manager.h"
#ifdef META_RECOVERY_SUPPORT
#include "medialibrary_meta_recovery.h"
#endif
#ifdef HAS_THERMAL_MANAGER_PART
#include "thermal_mgr_client.h"
#endif
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include "lake_file_parser.h"
#include "lake_folder_parser.h"
#include "lake_scan_policy.h"
#include "lake_scan_rule_config.h"
#include "media_lake_check.h"
#include "rdb_predicates.h"
#endif
#ifdef MEDIALIBRARY_FILE_MGR_SUPPORT
#include "file_manager_scan_policy.h"
#endif

namespace OHOS::Media {
namespace fs = std::filesystem;
namespace {
bool IsRebuildBlockingGlobalScan()
{
#ifdef META_RECOVERY_SUPPORT
    return MediaLibraryMetaRecovery::GetInstance().IsForceRebuildBlockingTasks();
#else
    return false;
#endif
}
}
// LCOV_EXCL_START
GlobalScanner& GlobalScanner::GetInstance()
{
    static GlobalScanner instance;
    return instance;
}

int32_t GlobalScanner::EnsureRecoveryOtherAlbum(NativeRdb::RdbStore &store, int32_t &albumId)
{
    albumId = 0;
    const std::string lpath = "/Pictures/其它";
    auto rows = store.QuerySql("SELECT album_id FROM PhotoAlbum WHERE LOWER(lpath) = LOWER(?) AND dirty != ? LIMIT 1",
        std::vector<NativeRdb::ValueObject>{lpath, static_cast<int32_t>(DirtyTypes::TYPE_DELETED)});
    int32_t count = 0;
    CHECK_AND_RETURN_RET_LOG(rows != nullptr && rows->GetRowCount(count) == NativeRdb::E_OK, E_HAS_DB_ERROR,
        "Recovery cannot query other album");
    if (count > 0) {
        const bool found = rows->GoToFirstRow() == NativeRdb::E_OK &&
            rows->GetInt(0, albumId) == NativeRdb::E_OK && albumId > 0;
        rows->Close();
        return found ? E_OK : E_HAS_DB_ERROR;
    }
    rows->Close();
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoAlbumColumns::ALBUM_TYPE, static_cast<int32_t>(PhotoAlbumType::SOURCE));
    values.PutInt(PhotoAlbumColumns::ALBUM_SUBTYPE, static_cast<int32_t>(PhotoAlbumSubType::SOURCE_GENERIC));
    values.PutString(PhotoAlbumColumns::ALBUM_NAME, "其它");
    values.PutString(PhotoAlbumColumns::ALBUM_LPATH, lpath);
    values.PutInt(PhotoAlbumColumns::ALBUM_IS_LOCAL, 1);
    values.PutString(PhotoAlbumColumns::ALBUM_BUNDLE_NAME, "com.other.album");
    values.PutInt(PhotoAlbumColumns::ALBUM_PRIORITY, 1);
    values.PutInt(PhotoAlbumColumns::ALBUM_DIRTY, static_cast<int32_t>(DirtyTypes::TYPE_NEW));
    const int64_t now = MediaTimeUtils::UTCTimeMilliSeconds();
    values.PutLong(PhotoAlbumColumns::ALBUM_DATE_ADDED, now);
    values.PutLong(PhotoAlbumColumns::ALBUM_DATE_MODIFIED, now);
    values.PutString(PhotoAlbumColumns::UNIQUE_ID, MediaFileUtils::GenerateUUID());
    int64_t rowId = 0;
    const int32_t rc = store.Insert(rowId, PhotoAlbumColumns::TABLE, values);
    CHECK_AND_RETURN_RET_LOG(rc == NativeRdb::E_OK && rowId > 0, E_HAS_DB_ERROR,
        "Recovery cannot create other album, rc=%{public}d", rc);
    albumId = static_cast<int32_t>(rowId);
    MEDIA_INFO_LOG("Recovery created other album, albumId=%{public}d", albumId);
    return E_OK;
}

void GlobalScanner::RunLakeScan(const std::string &path, bool isFirstScanner)
{
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    LakeScanPolicy policy;
    CheckDfxCollector dfxCollector(CheckScene::LAKE);
    Run(path, policy, dfxCollector, isFirstScanner);
#endif
}

void GlobalScanner::RunLakeScan(const std::string &path, CheckDfxCollector &dfxCollector, bool isFirstScanner)
{
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    LakeScanPolicy policy;
    Run(path, policy, dfxCollector, isFirstScanner);
#endif
}

int32_t GlobalScanner::DropLakeRecoveryIndex(NativeRdb::RdbStore &staging)
{
    return staging.ExecuteSql("DROP INDEX IF EXISTS idx_rebuild_tmp_storage_path");
}

#ifdef MEDIALIBRARY_LAKE_SUPPORT
int32_t GlobalScanner::CreateLakeRecoveryIndex(NativeRdb::RdbStore &staging)
{
    const auto directory = fs::path(staging.GetPath()).parent_path().filename().string();
    CHECK_AND_RETURN_RET_LOG(directory.compare(0, sizeof(".media-rebuild-") - 1, ".media-rebuild-") == 0,
        E_INVALID_PATH, "Lake recovery index requires a rebuild staging database");
    return staging.ExecuteSql("CREATE INDEX IF NOT EXISTS idx_rebuild_tmp_storage_path ON Photos(storage_path)");
}

namespace {
class ScopedLakeRecoveryIndex {
public:
    explicit ScopedLakeRecoveryIndex(NativeRdb::RdbStore &staging) : staging_(staging) {}

    ~ScopedLakeRecoveryIndex()
    {
        if (created_) {
            CHECK_AND_PRINT_LOG(Drop() == E_OK, "Cannot drop temporary lake recovery index");
        }
    }

    int32_t Create()
    {
        int32_t rc = GlobalScanner::CreateLakeRecoveryIndex(staging_);
        created_ = rc == E_OK;
        return rc;
    }

    int32_t Drop()
    {
        int32_t rc = GlobalScanner::DropLakeRecoveryIndex(staging_);
        created_ = rc != E_OK;
        return rc;
    }

private:
    NativeRdb::RdbStore &staging_;
    bool created_ {false};
};

int32_t CheckLakeRecoveryDirectory(const fs::path &dir, const ScanRuleConfig &rule, bool &skip)
{
    const std::string path = dir.string();
    skip = FolderScannerUtils::IsDirectoryExcluded(path, rule) ||
        (rule.skipAppCache && std::regex_match(path, rule.appCachePattern)) ||
        std::regex_match(path, rule.invisiblePattern);
    if (skip || !rule.skipDirectoryWithNomedia || std::regex_match(path, rule.visiblePattern)) {
        return E_OK;
    }
    std::error_code error;
    skip = fs::exists(fs::symlink_status(dir / ".nomedia", error));
    if (error == std::errc::permission_denied) {
        return E_PERMISSION_DENIED;
    }
    return !error || error == std::errc::no_such_file_or_directory ? E_OK : E_HAS_FS_ERROR;
}

int32_t CountLakeRecoveryRows(NativeRdb::RdbStore &store, const NativeRdb::RdbPredicates &predicates)
{
    auto rows = store.Query(predicates, { MediaColumn::MEDIA_ID });
    CHECK_AND_RETURN_RET_LOG(rows != nullptr, E_HAS_DB_ERROR, "Lake recovery query returned no result set");
    int32_t count = 0;
    const int32_t rc = rows->GetRowCount(count);
    rows->Close();
    CHECK_AND_RETURN_RET_LOG(rc == NativeRdb::E_OK, E_HAS_DB_ERROR,
        "Lake recovery count failed, rc=%{public}d", rc);
    return count;
}

std::string ToLowerAscii(const std::string &value)
{
    std::string lower = value;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return lower;
}

std::unordered_set<std::string> CollectLakeSiblingImageStems(const std::vector<fs::path> &files)
{
    std::unordered_set<std::string> imageStems;
    for (const auto &file : files) {
        const std::string ext = ToLowerAscii(file.extension().string());
        if (ext == ".jpg" || ext == ".jpeg" || ext == ".heic" || ext == ".heif") {
            imageStems.insert(ToLowerAscii(file.stem().string()));
        }
    }
    return imageStems;
}

bool MayBeLakeMovingVideo(const std::string &path, const std::unordered_set<std::string> &imageStems)
{
    const fs::path filePath(path);
    if (ToLowerAscii(filePath.extension().string()) != ".mp4") {
        return false;
    }
    return imageStems.count(ToLowerAscii(filePath.stem().string())) != 0;
}

struct LocalBucketFileCache {
    std::unordered_map<std::string, std::unordered_set<std::string>> bucketEntries;
};

struct LakeRecoveryFileFilter {
    const std::unordered_set<std::string> *imageStems {nullptr};
    const std::function<void()> *onFileChecked {nullptr};
    const std::function<bool(const std::string &)> *shouldSkipFile {nullptr};
    const std::function<bool(const std::string &)> *shouldSkipMovingVideo {nullptr};
    LocalBucketFileCache *localBucketCache {nullptr};
};

bool LoadLocalBucketEntries(const std::string &parentDir, LocalBucketFileCache &cache,
    const std::unordered_set<std::string> *&entriesOut)
{
    const auto it = cache.bucketEntries.find(parentDir);
    if (it != cache.bucketEntries.end()) {
        entriesOut = &it->second;
        return true;
    }
    DIR *dir = opendir(parentDir.c_str());
    if (dir == nullptr) {
        if (errno == ENOENT) {
            auto [insertedIt, _] = cache.bucketEntries.emplace(parentDir, std::unordered_set<std::string>{});
            entriesOut = &insertedIt->second;
            return true;
        }
        return false;
    }
    std::unordered_set<std::string> entries;
    errno = 0;
    while (struct dirent *entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        entries.insert(ToLowerAscii(name));
    }
    const int readErr = errno;
    closedir(dir);
    if (readErr != 0) {
        return false;
    }
    auto [insertedIt, _] = cache.bucketEntries.emplace(parentDir, std::move(entries));
    entriesOut = &insertedIt->second;
    return true;
}

bool CheckLocalPhotoPathAbsent(const std::string &localPath, LocalBucketFileCache &cache)
{
    const fs::path pathObj(localPath);
    const std::string parentDir = pathObj.parent_path().string();
    const std::string fileName = pathObj.filename().string();
    const std::unordered_set<std::string> *entries = nullptr;
    if (!parentDir.empty() && !fileName.empty() && LoadLocalBucketEntries(parentDir, cache, entries)) {
        return entries->count(ToLowerAscii(fileName)) == 0;
    }
    struct stat info {};
    return lstat(localPath.c_str(), &info) != 0 && errno == ENOENT;
}

int32_t InsertRecoveredLakeFile(NativeRdb::RdbStore &store, LakeFileParser &file,
    const CommonAlbumInfo &album, bool useOtherAlbum, LocalBucketFileCache &localBucketCache, bool &inserted)
{
    NativeRdb::ValuesBucket values;
    const int32_t valuesRc = file.GetRecoveryValues(album.albumId, album.bundleName, album.albumName, values);
    CHECK_AND_RETURN_RET(valuesRc == E_OK, valuesRc);
    if (useOtherAlbum) {
        values.Delete(PhotoColumn::PHOTO_METADATA_FLAGS);
        values.PutInt(PhotoColumn::PHOTO_METADATA_FLAGS, static_cast<int32_t>(MetadataFlags::TYPE_DIRTY));
    }
    const auto dataPath = file.GetFileInfo().cloudPath;
    NativeRdb::RdbPredicates byData(PhotoColumn::PHOTOS_TABLE);
    byData.EqualTo(MediaColumn::MEDIA_FILE_PATH, dataPath);
    const int32_t existing = CountLakeRecoveryRows(store, byData);
    CHECK_AND_RETURN_RET_LOG(existing >= 0, E_HAS_DB_ERROR, "Lake recovery data query failed");
    if (existing > 0) {
        inserted = false;
        return E_OK;
    }
    const auto localPath = FileScanUtils::GetReplacedPathByPrefixType(PrefixType::CLOUD, PrefixType::LOCAL, dataPath);
    CHECK_AND_RETURN_RET_LOG(CheckLocalPhotoPathAbsent(localPath, localBucketCache), E_HAS_FS_ERROR,
        "Lake recovery local destination occupied or inaccessible");

    int64_t rowId = 0;
    values.PutInt(PhotoColumn::PHOTO_POSITION, static_cast<int32_t>(PhotoPositionType::LOCAL));
    const int32_t ret = store.Insert(rowId, PhotoColumn::PHOTOS_TABLE, values);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK && rowId > 0, E_HAS_DB_ERROR,
        "Lake recovery insert failed, RDB error=%{public}d", ret);
    inserted = true;
    return E_OK;
}

int32_t ProbeLakeRecoveryFile(const std::string &path, off_t size)
{
    const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) { return errno; }
    int error = 0;
    if (size > 0) {
        char firstByte;
        ssize_t bytes;
        do {
            bytes = pread(fd, &firstByte, sizeof(firstByte), 0);
        } while (bytes < 0 && errno == EINTR);
        if (bytes < 0) { error = errno; }
    }
    close(fd);
    return error;
}

bool ShouldSkipLakeRecoveryFile(const std::string &path, const LakeRecoveryFileFilter &filter)
{
    if (filter.shouldSkipFile != nullptr && (*filter.shouldSkipFile) && (*filter.shouldSkipFile)(path)) {
        return true;
    }
    if (filter.shouldSkipMovingVideo != nullptr && (*filter.shouldSkipMovingVideo) &&
        filter.imageStems != nullptr && MayBeLakeMovingVideo(path, *filter.imageStems) &&
        (*filter.shouldSkipMovingVideo)(path)) {
        return true;
    }
    return false;
}

int32_t CheckLakeRecoverySourceReadable(const std::string &path, bool &available)
{
    available = false;
    struct stat sourceInfo {};
    if (lstat(path.c_str(), &sourceInfo) != 0) {
        const int error = errno;
        MEDIA_WARN_LOG("Lake recovery original unavailable, errno=%{public}d", error);
        return error == ENOENT || error == ENOTDIR ? E_OK : E_HAS_FS_ERROR;
    }
    CHECK_AND_RETURN_RET(S_ISREG(sourceInfo.st_mode), E_OK);
    const int32_t openErr = ProbeLakeRecoveryFile(path, sourceInfo.st_size);
    if (openErr != 0) {
        MEDIA_WARN_LOG("Lake recovery original unreadable, errno=%{public}d", openErr);
        return openErr == ENOENT || openErr == ENOTDIR ? E_OK : E_HAS_FS_ERROR;
    }
    available = true;
    return E_OK;
}

int32_t RecoverLakeFile(NativeRdb::RdbStore &store, LakeFolderParser &folder, const std::string &path,
    const LakeRecoveryFileFilter &filter, bool &inserted)
{
    const auto name = fs::path(path).filename().string();
    auto type = MediaFileUtils::GetMediaType(name);
    if (type != MEDIA_TYPE_IMAGE && type != MEDIA_TYPE_VIDEO) {
        type = MediaFileUtils::GetMediaTypeNotSupported(name);
        CHECK_AND_RETURN_RET(type == MEDIA_TYPE_IMAGE || type == MEDIA_TYPE_VIDEO, E_OK);
    }
    if (filter.onFileChecked != nullptr && (*filter.onFileChecked)) {
        (*filter.onFileChecked)();
    }
    if (ShouldSkipLakeRecoveryFile(path, filter)) {
        return E_OK;
    }
    const int32_t existing = GlobalScanner::CountLakeRecoveryPhotos(store, path);
    CHECK_AND_RETURN_RET_LOG(existing >= 0, E_HAS_DB_ERROR, "Lake recovery storage_path query failed");
    if (existing > 1) {
        MEDIA_WARN_LOG("Lake recovery storage_path conflict, existing=%{public}d path=%{private}s, skip",
            existing, path.c_str());
    }
    CHECK_AND_RETURN_RET(existing == 0, E_OK);

    bool available = false;
    const int32_t readRc = CheckLakeRecoverySourceReadable(path, available);
    CHECK_AND_RETURN_RET(readRc == E_OK && available, readRc);
    LakeFileParser file(path, ScanMode::FULL);
    CHECK_AND_RETURN_RET(file.CheckTypeValid(), E_INVALID_VALUES);
    const auto fileInfo = file.GetFileInfo();
    CHECK_AND_RETURN_RET(fileInfo.needInsert && fileInfo.fileSize > 0 && fileInfo.width > 0 && fileInfo.height > 0,
        E_INVALID_VALUES);
    const int32_t albumResult = folder.InsertAlbumInfo(true);
    CHECK_AND_RETURN_RET(albumResult != E_NO_SUCH_FILE, E_OK);
    CHECK_AND_RETURN_RET_LOG(albumResult != E_HAS_DB_ERROR, albumResult, "Lake recovery album lookup or insert failed");
    auto album = folder.GetAlbumInfo();
    const bool useOtherAlbum = albumResult != E_OK || album.albumId <= 0;
    if (useOtherAlbum) {
        CHECK_AND_RETURN_RET(GlobalScanner::EnsureRecoveryOtherAlbum(store, album.albumId) == E_OK, E_HAS_DB_ERROR);
        album.bundleName.clear();
        album.albumName = "其它";
    }
    return InsertRecoveredLakeFile(store, file, album, useOtherAlbum, *filter.localBucketCache, inserted);
}

int32_t ReadLakeRecoveryDirectory(const fs::path &dir, std::deque<fs::path> &pending,
    std::vector<fs::path> &files, size_t &denied)
{
    const size_t before = denied;
    std::vector<fs::path> childDirectories;
    std::error_code error;
    fs::directory_iterator it(dir, error);
    fs::directory_iterator end;
    for (; !error && it != end; it.increment(error)) {
        const auto kind = it->symlink_status(error);
        if (error == std::errc::permission_denied) {
            ++denied;
            error.clear();
            continue;
        }
        if (error) {
            break;
        }
        if (fs::is_directory(kind)) {
            childDirectories.push_back(it->path());
        } else if (fs::is_regular_file(kind)) {
            files.push_back(it->path());
        }
    }
    if (error == std::errc::permission_denied) {
        ++denied;
    } else if (error) {
        MEDIA_ERR_LOG("Lake recovery cannot read directory, errno=%{public}d", error.value());
        return E_HAS_FS_ERROR;
    }
    std::sort(childDirectories.begin(), childDirectories.end());
    std::sort(files.begin(), files.end());
    for (auto &child : childDirectories) {
        pending.push_back(std::move(child));
    }
    return denied != before && files.empty() ? E_PERMISSION_DENIED : E_OK;
}

int32_t PrepareLakeRecoveryDirectory(const fs::path &dir, const fs::path &root,
    const LakeRecoveryCallbacks &callbacks, LakeRecoveryDirectory &identity, bool &skip)
{
    const int32_t result = CheckLakeRecoveryDirectory(dir, GetLakeScanRuleConfig(), skip);
    CHECK_AND_RETURN_RET(result == E_OK && !skip, result);
    CHECK_AND_RETURN_RET(callbacks.checkpoint || callbacks.checkpointWithStats, E_OK);
    identity.relativePath = dir.lexically_relative(root).generic_string();
    struct stat info {};
    if (lstat(dir.c_str(), &info) != 0) {
        return errno == EACCES ? E_PERMISSION_DENIED : E_HAS_FS_ERROR;
    }
    CHECK_AND_RETURN_RET(S_ISDIR(info.st_mode), E_HAS_FS_ERROR);
    identity.device = static_cast<uint64_t>(info.st_dev);
    identity.inode = static_cast<uint64_t>(info.st_ino);
    identity.modifiedMs = MediaFileUtils::Timespec2Millisecond(info.st_mtim);
    return E_OK;
}

int32_t RestoreLakeRecoveryFiles(NativeRdb::RdbStore &store, const fs::path &dir,
    const std::vector<fs::path> &files, const ScanRuleConfig &rule,
    const std::unordered_set<std::string> &excludedPaths, const LakeRecoveryCallbacks &callbacks,
    LocalBucketFileCache &localBucketCache, int32_t &restored, int32_t &failures,
    LakeRecoveryCounts *counts = nullptr)
{
    LakeFolderParser folder(dir.string(), ScanMode::FULL);
    const auto imageStems = CollectLakeSiblingImageStems(files);
    const LakeRecoveryFileFilter filter {
        &imageStems,
        counts != nullptr ? nullptr : &callbacks.onFileChecked,
        &callbacks.shouldSkipFile,
        &callbacks.shouldSkipMovingVideo,
        &localBucketCache,
    };
    for (const auto &file : files) {
        const auto path = file.string();
        if (counts != nullptr) {
            ++counts->scanned;
            if (callbacks.onFileChecked) {
                callbacks.onFileChecked();
            }
        }
        if (excludedPaths.count(path) != 0 || FolderScannerUtils::IsSkipCurrentFile(path, rule)) {
            if (counts != nullptr) { ++counts->skipped; }
            continue;
        }
        bool inserted = false;
        const int32_t result = RecoverLakeFile(store, folder, path, filter, inserted);
        if (result == E_HAS_DB_ERROR || result == E_HAS_FS_ERROR) {
            return result;
        }
        if (result != E_OK) {
            ++failures;
            if (counts != nullptr) { ++counts->failed; }
            MEDIA_WARN_LOG("Lake recovery file skipped, error=%{public}d, path=%{private}s", result, path.c_str());
        } else if (inserted) {
            ++restored;
            if (counts != nullptr) { ++counts->inserted; }
        } else if (counts != nullptr) {
            ++counts->skipped;
        }
    }
    return E_OK;
}

int32_t CheckLakeRecoveryRoot(const std::string &path)
{
    CHECK_AND_RETURN_RET_LOG(path == LAKE_ROOT_PATH, E_INVALID_PATH, "Invalid lake recovery root");
    std::error_code rootError;
    CHECK_AND_RETURN_RET_LOG(fs::is_directory(fs::symlink_status(path, rootError)) && !rootError,
        E_HAS_FS_ERROR, "Lake recovery root unavailable, errno=%{public}d", rootError.value());
    CHECK_AND_RETURN_RET_LOG(!MediaLakeCloneEventManager::GetInstance().IsRestoring(), NativeRdb::E_DATABASE_BUSY,
        "Cannot scan lake files during reverse clone");
    return E_OK;
}

bool LoadLakeRecoveryPending(const fs::path &root, const std::vector<std::string> &saved, std::deque<fs::path> &pending)
{
    if (saved.empty() || saved.size() > LakeRecoveryCallbacks::MAX_PENDING_DIRS) {
        return false;
    }
    std::deque<fs::path> resumed;
    std::size_t pathBytes = 0;
    for (const auto &relative : saved) {
        pathBytes += relative.size();
        const fs::path relativePath(relative);
        if (pathBytes > LakeRecoveryCallbacks::MAX_PENDING_PATH_BYTES || relative.empty() ||
            relative.find('\0') != std::string::npos || relativePath.has_root_path() ||
            relativePath.lexically_normal().generic_string() != relative) {
            return false;
        }
        if (relative == ".") {
            resumed.push_back(root);
            continue;
        }
        fs::path dir = root;
        for (const auto &part : relativePath) {
            if (part.empty() || part == "..") {
                return false;
            }
            dir /= part;
            struct stat info {};
            if (lstat(dir.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) {
                return false;
            }
        }
        resumed.push_back(std::move(dir));
    }
    pending = std::move(resumed);
    return true;
}

bool InitializeLakeRecoveryPending(const fs::path &root, const LakeRecoveryCallbacks &callbacks,
    std::deque<fs::path> &pending)
{
    const bool resumed = !callbacks.queueOverflowFallback &&
        LoadLakeRecoveryPending(root, callbacks.pendingDirs, pending);
    if (!resumed) {
        pending.push_back(root);
    }
    if (callbacks.checkpointWithStats) {
        std::sort(pending.begin(), pending.end(), [](const fs::path &left, const fs::path &right) {
            const auto leftDepth = std::distance(left.begin(), left.end());
            const auto rightDepth = std::distance(right.begin(), right.end());
            return leftDepth != rightDepth ? leftDepth < rightDepth : left.generic_string() < right.generic_string();
        });
        pending.erase(std::unique(pending.begin(), pending.end()), pending.end());
        return false;
    }
    return resumed;
}

std::vector<std::string> GetLakeRecoveryPendingPaths(const fs::path &root, const std::deque<fs::path> &pending,
    bool &overflowed)
{
    overflowed = false;
    if (pending.size() > LakeRecoveryCallbacks::MAX_PENDING_DIRS) {
        overflowed = true;
        return {};
    }
    std::vector<std::string> paths;
    paths.reserve(pending.size());
    std::size_t pathBytes = 0;
    for (const auto &path : pending) {
        auto relative = path.lexically_relative(root).generic_string();
        pathBytes += relative.size();
        if (pathBytes > LakeRecoveryCallbacks::MAX_PENDING_PATH_BYTES) {
            overflowed = true;
            return {};
        }
        paths.push_back(std::move(relative));
    }
    return paths;
}

int32_t CheckpointLakeRecoveryDirectory(const LakeRecoveryDirectory &identity,
    const LakeRecoveryCallbacks &callbacks, int32_t restored, int32_t failures, const fs::path &root,
    const std::deque<fs::path> &pending, bool verifyFromRoot, const LakeRecoveryCounts &counts)
{
    CHECK_AND_RETURN_RET(callbacks.checkpoint || callbacks.checkpointWithStats, E_OK);
    bool overflowed = false;
    auto pendingPaths = GetLakeRecoveryPendingPaths(root, pending, overflowed);
    if (callbacks.checkpointWithStats) {
        return callbacks.checkpointWithStats(identity, counts, pendingPaths, overflowed);
    }
    return callbacks.checkpoint(identity, restored, failures, pendingPaths, overflowed,
        verifyFromRoot || overflowed);
}

struct ScopedLakeRecoveryDirectory {
    const LakeRecoveryCallbacks &callbacks;
    bool active;

    ~ScopedLakeRecoveryDirectory()
    {
        if (active && callbacks.rollbackDirectory) { callbacks.rollbackDirectory(); }
    }
};

} // namespace

std::vector<std::string> GlobalScanner::GetLakeRecoveryPathForms(const std::string &path)
{
    const auto end = path.find_last_not_of('/');
    if (end == std::string::npos) {
        return {};
    }
    const std::string normalized = path.substr(0, end + 1);
    const std::string physical = std::string(LAKE_ROOT_PATH) + "/";
    const std::string logical = FileScanUtils::GetCurrentInLakeLogicPrefix();
    std::vector<std::string> forms{normalized};
    if (normalized.compare(0, logical.size(), logical) == 0) {
        forms.push_back(physical + normalized.substr(logical.size()));
    } else if (normalized.compare(0, physical.size(), physical) == 0) {
        forms.push_back(logical + normalized.substr(physical.size()));
    }
    return forms;
}

int32_t GlobalScanner::CountLakeRecoveryPhotos(NativeRdb::RdbStore &staging, const std::string &storagePath)
{
    const auto forms = GetLakeRecoveryPathForms(storagePath);
    CHECK_AND_RETURN_RET(!forms.empty(), 0);
    NativeRdb::RdbPredicates byStoragePath(PhotoColumn::PHOTOS_TABLE);
    byStoragePath.In(PhotoColumn::PHOTO_STORAGE_PATH, forms);
    byStoragePath.EqualTo(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int32_t>(FileSourceTypes::MEDIA_HO_LAKE));
    return CountLakeRecoveryRows(staging, byStoragePath);
}

static int32_t ProcessLakeRecoveryDirectory(NativeRdb::RdbStore &store, const fs::path &dir,
    const LakeRecoveryDirectory &identity, const std::vector<fs::path> &files, const ScanRuleConfig &rule,
    const std::unordered_set<std::string> &excludedPaths, const LakeRecoveryCallbacks &callbacks,
    LocalBucketFileCache &localBucketCache, const fs::path &root, const std::deque<fs::path> &pending,
    bool verifyFromRoot, int32_t &restored, int32_t &failures)
{
    int32_t result = E_OK;
    int32_t directoryRestored = 0;
    int32_t directoryFailures = 0;
    LakeRecoveryCounts counts;
    bool replay = false;
    ScopedLakeRecoveryDirectory transaction {callbacks, static_cast<bool>(callbacks.beginDirectory)};
    if (callbacks.beginDirectory) {
        result = callbacks.beginDirectory(identity, counts, replay);
        CHECK_AND_RETURN_RET_LOG(result == E_OK, result, "Lake recovery begin directory failed, rc=%{public}d", result);
        transaction.active = !replay;
    }
    if (!replay) {
        result = RestoreLakeRecoveryFiles(store, dir, files, rule, excludedPaths, callbacks,
            localBucketCache, directoryRestored, directoryFailures,
            callbacks.checkpointWithStats ? &counts : nullptr);
        CHECK_AND_RETURN_RET(result == E_OK, result);
    }
    if (callbacks.checkpointWithStats) {
        MEDIA_INFO_LOG("Lake recovery directory scanned=%{public}lld inserted=%{public}lld "
            "skipped=%{public}lld failed=%{public}lld replay=%{public}d path=%{private}s",
            static_cast<long long>(counts.scanned), static_cast<long long>(counts.inserted),
            static_cast<long long>(counts.skipped), static_cast<long long>(counts.failed), replay, dir.c_str());
    }
    result = CheckpointLakeRecoveryDirectory(identity, callbacks, directoryRestored, directoryFailures,
        root, pending, verifyFromRoot, counts);
    CHECK_AND_RETURN_RET_LOG(result == E_OK, result, "Lake recovery checkpoint failed, rc=%{public}d", result);
    transaction.active = false;
    restored += directoryRestored;
    failures += directoryFailures;
    return E_OK;
}

int32_t GlobalScanner::RunLakeRecoveryScan(NativeRdb::RdbStore &staging, const std::string &path,
    int32_t &restored, int32_t &failures,
    const std::unordered_set<std::string> &excludedPaths, const LakeRecoveryCallbacks &callbacks)
{
    restored = 0;
    failures = 0;
    const int32_t rootResult = CheckLakeRecoveryRoot(path);
    CHECK_AND_RETURN_RET(rootResult == E_OK, rootResult);
    return ScanLakeRecoveryRoot(staging, path, restored, failures, excludedPaths, callbacks);
}

int32_t GlobalScanner::ScanLakeRecoveryRoot(NativeRdb::RdbStore &staging, const std::string &path,
    int32_t &restored, int32_t &failures, const std::unordered_set<std::string> &excludedPaths,
    const LakeRecoveryCallbacks &callbacks)
{
    std::unique_lock<std::mutex> lock(scanMutex_, std::try_to_lock);
    CHECK_AND_RETURN_RET_LOG(lock.owns_lock() && scannerStatus_ == ScannerStatus::IDLE, NativeRdb::E_DATABASE_BUSY,
        "Cannot scan lake files while a global scan is running");

    ScopedLakeRecoveryIndex index(staging);
    const int32_t indexRc = index.Create();
    CHECK_AND_RETURN_RET_LOG(indexRc == E_OK, indexRc, "Cannot create temporary lake recovery index");
    const auto &rule = GetLakeScanRuleConfig();
    const fs::path root(path);
    LocalBucketFileCache localBucketCache;
    std::deque<fs::path> pending;
    bool verifyFromRoot = InitializeLakeRecoveryPending(root, callbacks, pending);
    size_t denied = 0;
    while (!pending.empty() || verifyFromRoot) {
        if (pending.empty()) {
            // Completed parents can have new children after an interruption.
            pending.push_back(root);
            verifyFromRoot = false;
        }
        const auto dir = std::move(pending.front());
        pending.pop_front();
        bool skip = false;
        LakeRecoveryDirectory identity;
        int32_t result = PrepareLakeRecoveryDirectory(dir, root, callbacks, identity, skip);
        if (result == E_PERMISSION_DENIED) {
            ++denied;
        }
        if (skip || result == E_PERMISSION_DENIED) {
            continue;
        }
        CHECK_AND_RETURN_RET_LOG(result == E_OK, result, "Lake recovery cannot check directory");
        std::vector<fs::path> files;
        result = ReadLakeRecoveryDirectory(dir, pending, files, denied);
        if (result == E_PERMISSION_DENIED) {
            continue;
        }
        CHECK_AND_RETURN_RET(result == E_OK, result);
        result = ProcessLakeRecoveryDirectory(staging, dir, identity, files, rule, excludedPaths,
            callbacks, localBucketCache, root, pending, verifyFromRoot, restored, failures);
        CHECK_AND_RETURN_RET(result == E_OK, result);
    }
    MEDIA_INFO_LOG("Lake recovery scan ended, restored=%{public}d, failed=%{public}d, denied=%{public}zu",
        restored, failures, denied);
    return index.Drop();
}

#endif

void GlobalScanner::RunFileManagerScan(const std::string &path, CheckDfxCollector &dfxCollector, bool isFirstScanner)
{
#ifdef MEDIALIBRARY_FILE_MGR_SUPPORT
    FileManagerScanPolicy policy;
    Run(path, policy, dfxCollector, isFirstScanner);
#endif
}

void GlobalScanner::Run(const std::string &path, IScanPolicy &policy, CheckDfxCollector &dfxCollector,
    bool isFirstScanner)
{
    CHECK_AND_RETURN_LOG(!IsRebuildBlockingGlobalScan(), "Global scan is prohibited during database rebuild");
    CHECK_AND_RETURN_LOG(!IsForceScanning(), "Global scan is prohibited during the Restore process");
    {
        std::lock_guard<std::mutex> lock(scanMutex_);
        // bug42: 第一道闸（恢复期禁止扫描）原在锁外执行 IsForceScanning()，
        // 检查通过后、锁内状态置位前，恢复/温控路径可穿插将 scannerStatus_ 改回 IDLE，
        // 放行第二个 Run() 与本线程并发 WalkFileTree。改为锁内快照检查，
        // 使"恢复判定 + 状态机判定 + 状态置位"成为单一生效的临界区。
        CHECK_AND_RETURN_LOG(!IsForceScanningLocked(),
            "Global scan is prohibited during the Restore process");
        if (scannerStatus_ != ScannerStatus::IDLE) {
            MEDIA_WARN_LOG("global scan is running: %{public}d", static_cast<int32_t>(scannerStatus_));
            return;
        }
        if (IsRebuildBlockingGlobalScan()) {
            MEDIA_WARN_LOG("Global scan is prohibited during database rebuild");
            return;
        }
        scannerStatus_ = isFirstScanner ? ScannerStatus::GLOBAL_SCAN : ScannerStatus::CHECK_SCAN;
        isNotInterruptScanner_ = true;
        isChargingLost_ = false;
        InitTemperatureCondition();
    }
    struct ScopedScanStatusRelease {
        GlobalScanner &owner;
        bool armed {true};
        ~ScopedScanStatusRelease()
        {
            if (armed) {
                owner.ReleaseOwnedScanStatus();
            }
        }
    } statusRelease{*this};

    MEDIA_INFO_LOG("global scan start, isFirstScanner: %{public}d, scannerStatus: %{public}d, "
        "isLakeCloneRestoring: %{public}d", isFirstScanner, static_cast<int32_t>(scannerStatus_),
        static_cast<int32_t>(isLakeCloneRestoring_.load()));
    int32_t ret = WalkFileTree(path, policy, dfxCollector);
    CHECK_AND_RETURN_LOG(!IsRebuildBlockingGlobalScan(), "WalkFileTree is stopped during database rebuild");
    CHECK_AND_RETURN_LOG(!IsForceScanning(), "WalkFileTree is prohibited during the Restore process");
    statusRelease.armed = false;
    CHECK_AND_RETURN(ProcessIncrementScanTask(true, policy) == ERR_SUCCESS);
    SetCloneScanInfo(false, 0);
    CHECK_AND_RETURN_LOG(ret == ERR_SUCCESS, "An exception occurred while walking the file tree");
    policy.OnScanFinished(isFirstScanner);
    MEDIA_INFO_LOG("global scan end, isFirstScanner: %{public}d, deleteCountForCloneRestore_: %{public}d",
        isFirstScanner, deleteCountForCloneRestore_.load());
}

int32_t GlobalScanner::WalkFileTree(const std::string &path, IScanPolicy &policy, CheckDfxCollector &dfxCollector)
{
    std::error_code errorCode;
    bool isDirectory = fs::exists(path, errorCode) && fs::is_directory(path, errorCode);
    CHECK_AND_RETURN_RET_LOG(isDirectory, ERR_INCORRECT_PATH, "invalid directory[%{public}s], error[%{public}s]",
        MediaLogUtils::GarbleFilePath(path).c_str(), errorCode.message().c_str());

    const auto &scanRule = CheckSceneHelper::GetScanRuleConfig(policy.GetScene());
    queue<std::string> dirQueue;
    dirQueue.push(path);

    while (!dirQueue.empty() && isNotInterruptScanner_) {
        CHECK_AND_RETURN_RET(ProcessIncrementScanTask(false, policy) == ERR_SUCCESS, NativeRdb::E_DATABASE_BUSY);

        std::string currentDir = dirQueue.front();
        dirQueue.pop();

        // 长度过长
        size_t len = currentDir.length();
        CHECK_AND_CONTINUE_ERR_LOG(len > 0 && len < FILENAME_MAX - 1, "dir[%{public}s] error.",
            MediaLogUtils::GarbleFilePath(currentDir).c_str());

        bool shouldScan = FolderScannerUtils::ShouldScanDirectory(currentDir, scanRule);
        CHECK_AND_CONTINUE_ERR_LOG(shouldScan, "Not scan dir: %{public}s",
            MediaLogUtils::GarbleFilePath(currentDir).c_str());

        bool isSkipDirectory = FolderScannerUtils::IsSkipCurrentDirectory(currentDir, scanRule);
        CHECK_AND_CONTINUE_ERR_LOG(!isSkipDirectory, "Skip dir path: %{public}s",
            MediaLogUtils::GarbleFilePath(currentDir).c_str());

        FolderScanner folderScanner(currentDir, ScanMode::FULL);
        int32_t ret = folderScanner.ScanCurrentDirectory(dirQueue);

        CHECK_AND_RETURN_RET_WARN_LOG(!IsRebuildBlockingGlobalScan(), ERR_SUCCESS,
            "Global scan is stopped during database rebuild at dir[%{public}s]",
            MediaLogUtils::GarbleFilePath(currentDir).c_str());
        CHECK_AND_RETURN_RET_WARN_LOG(!IsForceScanning(), ERR_SUCCESS,
            "Global scan is due to the Restore process stopping at dir[%{public}s] scanning",
            MediaLogUtils::GarbleFilePath(currentDir).c_str());

        CHECK_AND_CONTINUE_ERR_LOG(ret == ERR_SUCCESS, "Scan dir[%{public}s] failed",
            MediaLogUtils::GarbleFilePath(currentDir).c_str());

        dfxCollector.OnPhotoAdd(folderScanner.GetAddCount());
        dfxCollector.OnPhotoUpdate(folderScanner.GetUpdateCount());
        dfxCollector.OnPhotoDelete(CheckToDeleteAssets(folderScanner));
        deleteCountForCloneRestore_ += folderScanner.GetDeleteCountForCloneRestore();
    }
    return ERR_SUCCESS;
}

static void ProcessQueuedScan(const MediaNotifyInfo &info, ScanTaskType type, IScanPolicy &policy)
{
    if (type == ScanTaskType::File) {
        auto scanner = policy.CreateFileScanner(ScanMode::FULL);
        CHECK_AND_PRINT_LOG(scanner != nullptr && scanner->Run({info}) == ERR_SUCCESS,
            "Scan current file failed, current file path is %{public}s",
            MediaLogUtils::GarbleFilePath(info.afterPath).c_str());
        return;
    }
    FolderScanner scanner(info, ScanMode::FULL);
    CHECK_AND_PRINT_LOG(scanner.Run() == ERR_SUCCESS,
        "Scan current directory failed, current directory path is %{public}s",
        MediaLogUtils::GarbleFilePath(info.afterPath).c_str());
}

int32_t GlobalScanner::ProcessIncrementScanTask(bool isGlobalScanEnd, IScanPolicy &policy)
{
    if (!isGlobalScanEnd) {
        CheckScanTemperature();
    }
    std::unique_lock<std::mutex> lock(scanMutex_);
    while (!scanTaskQueue_.empty() && !IsRebuildBlockingGlobalScan()) {
        decltype(scanTaskQueue_) pending;
        pending.swap(scanTaskQueue_);
        lock.unlock();
        while (!pending.empty() && !IsRebuildBlockingGlobalScan()) {
            ProcessQueuedScan(pending.front().first, pending.front().second, policy);
            if (IsRebuildBlockingGlobalScan()) {
                break;
            }
            pending.pop();
        }
        lock.lock();
        if (!pending.empty()) {
            // Put the interrupted task and its successors ahead of newly acknowledged notifications.
            while (!scanTaskQueue_.empty()) {
                pending.push(std::move(scanTaskQueue_.front()));
                scanTaskQueue_.pop();
            }
            pending.swap(scanTaskQueue_);
        }
        if (!isGlobalScanEnd) {
            break;
        }
    }
    if (isGlobalScanEnd) {
        scannerStatus_ = ScannerStatus::IDLE;
        isChargingLost_ = false;
    }
    return IsRebuildBlockingGlobalScan() ? NativeRdb::E_DATABASE_BUSY : ERR_SUCCESS;
}

bool GlobalScanner::IsGlobalScanning(const std::vector<MediaNotifyInfo> &notifyInfos, const ScanTaskType &type)
{
    std::vector<MediaNotifyInfo> filteredInfos;
    for (const auto &notifyInfo : notifyInfos) {
        if (IsCloneRestoringFile(notifyInfo.afterPath)) {
            MEDIA_INFO_LOG("LakeClone: skip clone restoring file: %{public}s",
                MediaLogUtils::GarbleFilePath(notifyInfo.afterPath).c_str());
            continue;
        }
        filteredInfos.push_back(notifyInfo);
    }
    std::lock_guard<std::mutex> lock(scanMutex_);
    const bool cooling = scannerStatus_ == ScannerStatus::GLOBAL_SCAN && isHighTemperature_.load();
    if ((scannerStatus_ == ScannerStatus::IDLE || cooling) && !IsRebuildBlockingGlobalScan()) {
        return false;
    }

    for (const auto &notifyInfo : filteredInfos) {
        scanTaskQueue_.push({notifyInfo, type});
    }
    return true;
}

ScannerStatus GlobalScanner::GetScannerStatus()
{
    std::lock_guard<std::mutex> lock(scanMutex_);
    return scannerStatus_;
}

bool GlobalScanner::IsRebuildBlockingScan() const
{
    return IsRebuildBlockingGlobalScan();
}

bool GlobalScanner::ShouldStopScan()
{
    if (IsRebuildBlockingGlobalScan() || MediaLakeCloneEventManager::GetInstance().IsRestoring()) {
        return true;
    }
    return isChargingLost_.load();
}

void GlobalScanner::NotifyChargingLost()
{
    std::lock_guard<std::mutex> lock(scanMutex_);
    if (scannerStatus_ != ScannerStatus::CHECK_SCAN) {
        return;
    }
    isChargingLost_ = true;
    MEDIA_INFO_LOG("NotifyChargingLost, scannerStatus: %{public}d", static_cast<int32_t>(scannerStatus_));
}

void GlobalScanner::InterruptScanner()
{
    std::lock_guard<std::mutex> lock(scanMutex_);
    MEDIA_INFO_LOG("Interrupt scanner, scannerStatus: %{public}d, isNotInterruptScanner: %{public}d",
        static_cast<int32_t>(scannerStatus_), isNotInterruptScanner_.load());
    if (scannerStatus_ != ScannerStatus::CHECK_SCAN) {
        return;
    }
    isNotInterruptScanner_ = false;
}

int32_t GlobalScanner::CheckToDeleteAssets(FolderScanner &folderScanner)
{
    CHECK_AND_RETURN_RET(scannerStatus_ == ScannerStatus::CHECK_SCAN, 0);
    if (!folderScanner.IsScanFolderFile() || folderScanner.GetAlbumId() <= 0) {
        MEDIA_INFO_LOG("folder no change");
        return 0;
    }
    int32_t deleteNum = 0;
    std::vector<int32_t> fileIds;
    folderScanner.GetFileIds(fileIds);
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    CheckAndIfNeedDeleteAssets(folderScanner.GetAlbumId(), fileIds, deleteNum);
#endif
    return deleteNum;
}

void GlobalScanner::ReleaseOwnedScanStatus()
{
    {
        std::lock_guard<std::mutex> lock(scanMutex_);
        scannerStatus_ = ScannerStatus::IDLE;
        isChargingLost_ = false;
    }
    // The rebuild may already have finished while this scanner was releasing its slot.
    ResumeDeferredScanTasks();
}

// bug42: 调用方必须已持有 scanMutex_。IsRestoring() 内部仅取事件管理器自身的叶锁
// statusMutex_ 且只读原子量，锁序 scanMutex_ -> statusMutex_ 单向无环，无重入死锁。
bool GlobalScanner::IsForceScanningLocked()
{
    bool isRestore = MediaLakeCloneEventManager::GetInstance().IsRestoring();
    if (!isRestore) {
        return false;
    }
    std::queue<std::pair<MediaNotifyInfo, ScanTaskType>> scanTaskQueue;
    scanTaskQueue.swap(scanTaskQueue_);
    // 添加状态清理
    if (scannerStatus_ != ScannerStatus::IDLE) {
        scannerStatus_ = ScannerStatus::IDLE;
        isChargingLost_ = false;
        MEDIA_INFO_LOG("LakeClone: set scannerStatus to IDLE");
    }
    MEDIA_WARN_LOG("Global scan is forcibly stopped");
    return true;
}

void GlobalScanner::ResumeDeferredScanTasks()
{
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    CHECK_AND_RETURN(!IsRebuildBlockingGlobalScan() && !MediaLakeCloneEventManager::GetInstance().IsRestoring());
    {
        std::lock_guard<std::mutex> lock(scanMutex_);
        CHECK_AND_RETURN(!scanTaskQueue_.empty() && scannerStatus_ == ScannerStatus::IDLE &&
            !IsRebuildBlockingGlobalScan());
        scannerStatus_ = ScannerStatus::GLOBAL_SCAN;
    }
    LakeScanPolicy policy;
    ProcessIncrementScanTask(true, policy);
#endif
}

bool GlobalScanner::IsForceScanning()
{
    return MediaLakeCloneEventManager::GetInstance().IsRestoring();
}

void GlobalScanner::UpdateTemperatureCondition(bool isHighTemperature)
{
    if (isHighTemperature_.load() != isHighTemperature) {
        isHighTemperature_ = isHighTemperature;
        MEDIA_INFO_LOG("Global scanning temperature status changed, isHighTemperature update: %{public}d",
            isHighTemperature_.load());
    }
}

void GlobalScanner::CheckScanTemperature()
{
    CHECK_AND_RETURN(GetScannerStatus() == ScannerStatus::GLOBAL_SCAN && isHighTemperature_.load());
    // Keep the scan slot until its owner exits. Incremental notifications can still run during cooling.
    MEDIA_INFO_LOG("Global scan paused for cooling");
    while (isHighTemperature_.load() && !IsRebuildBlockingGlobalScan() && !IsForceScanning()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

void GlobalScanner::InitTemperatureCondition()
{
    const int32_t properDeviceTemperatureLevel40 = 2;
    isHighTemperature_ = false;

#ifdef HAS_THERMAL_MANAGER_PART
    auto& thermalMgrClient = PowerMgr::ThermalMgrClient::GetInstance();
    int32_t newTemperatureLevel = static_cast<int32_t>(thermalMgrClient.GetThermalLevel());
    isHighTemperature_ = newTemperatureLevel > properDeviceTemperatureLevel40 ? true : false;
#endif
    MEDIA_INFO_LOG("Init global scanner temperature condition: %{public}d", isHighTemperature_.load());
}

void GlobalScanner::SetCloneScanInfo(bool isLakeCloneRestoring, int64_t cloneEndTime)
{
    isLakeCloneRestoring_.store(isLakeCloneRestoring);
    cloneEndTime_.store(cloneEndTime);
    deleteCountForCloneRestore_.store(0);
    MEDIA_INFO_LOG("LakeClone: isLakeCloneRestoring: %{public}d, cloneEndTime: %{public}" PRId64
        "deleteCountForCloneRestore: %{public}d", static_cast<int32_t>(isLakeCloneRestoring),
        cloneEndTime, deleteCountForCloneRestore_.load());
}

bool GlobalScanner::IsLakeCloneRestoring()
{
    return isLakeCloneRestoring_.load();
}

bool GlobalScanner::IsCloneRestoringFile(const std::string &filePath)
{
    CHECK_AND_RETURN_RET(IsLakeCloneRestoring(), false);
    int64_t cloneEndTime = cloneEndTime_.load();
    CHECK_AND_RETURN_RET(cloneEndTime != 0, false);
    struct stat fileStat;
    CHECK_AND_RETURN_RET_WARN_LOG(stat(filePath.c_str(), &fileStat) == 0, false, "Failed to stat %{public}s",
        MediaLogUtils::GarbleFilePath(filePath).c_str());

    return MediaTimeUtils::Timespec2Millisecond(fileStat.st_atim) < cloneEndTime;
}
// LCOV_EXCL_STOP
}