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

#ifndef GLOBAL_SCANNER_H
#define GLOBAL_SCANNER_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <string>
#include <unordered_set>
#include <vector>

#include "media_file_notify_info.h"

namespace OHOS::NativeRdb {
class RdbStore;
}

namespace OHOS::Media {
class IScanPolicy;
class CheckDfxCollector;
class FolderScanner;

enum ScanTaskType: int32_t {
    File = 0,
    Folder,
};

enum class ScannerStatus {
    IDLE,
    GLOBAL_SCAN,
    CHECK_SCAN
};

#ifdef MEDIALIBRARY_LAKE_SUPPORT
struct LakeRecoveryDirectory {
    std::string relativePath;
    uint64_t device = 0;
    uint64_t inode = 0;
    int64_t modifiedMs = 0;
};

struct LakeRecoveryCounts {
    int64_t scanned = 0;
    int64_t inserted = 0;
    int64_t skipped = 0;
    int64_t failed = 0;
};

struct LakeRecoveryCallbacks {
    static constexpr std::size_t MAX_PENDING_DIRS = 2048;
    static constexpr std::size_t MAX_PENDING_PATH_BYTES = 256 * 1024;

    std::function<int32_t(const LakeRecoveryDirectory &, int32_t, int32_t, const std::vector<std::string> &,
        bool, bool)> checkpoint;
    std::function<int32_t(const LakeRecoveryDirectory &, const LakeRecoveryCounts &,
        const std::vector<std::string> &, bool)> checkpointWithStats;
    std::function<int32_t(const LakeRecoveryDirectory &, LakeRecoveryCounts &, bool &)> beginDirectory;
    std::function<void()> rollbackDirectory;
    std::vector<std::string> pendingDirs;
    bool rootVerifyPending = false;
    bool queueOverflowFallback = false;
    std::function<void()> onFileChecked;
    std::function<bool(const std::string &)> shouldSkipFile;
    std::function<bool(const std::string &)> shouldSkipMovingVideo;
};
#endif

class GlobalScanner {
public:
    static GlobalScanner& GetInstance();
    static int32_t EnsureRecoveryOtherAlbum(NativeRdb::RdbStore &store, int32_t &albumId);
    static int32_t DropLakeRecoveryIndex(NativeRdb::RdbStore &staging);
    void RunLakeScan(const std::string &path, bool isFirstScanner = true);
    void RunLakeScan(const std::string &path, CheckDfxCollector &dfxCollector, bool isFirstScanner = true);
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    static int32_t CreateLakeRecoveryIndex(NativeRdb::RdbStore &staging);
    static int32_t CountLakeRecoveryPhotos(NativeRdb::RdbStore &staging, const std::string &storagePath);
    static std::vector<std::string> GetLakeRecoveryPathForms(const std::string &path);
    int32_t RunLakeRecoveryScan(NativeRdb::RdbStore &staging, const std::string &path,
        int32_t &restored, int32_t &failures,
        const std::unordered_set<std::string> &excludedPaths = {}, const LakeRecoveryCallbacks &callbacks = {});
#endif
    void RunFileManagerScan(const std::string &path, CheckDfxCollector &dfxCollector, bool isFirstScanner = true);
    bool IsGlobalScanning(const std::vector<MediaNotifyInfo> &notifyInfos, const ScanTaskType &type);
    void ResumeDeferredScanTasks();
    void InterruptScanner();
    ScannerStatus GetScannerStatus();
    bool ShouldStopScan();
    bool IsRebuildBlockingScan() const;
    void NotifyChargingLost();
    void UpdateTemperatureCondition(bool isHighTemperature);
    void SetCloneScanInfo(bool isLakeCloneRestoring, int64_t cloneEndTime);
    bool IsLakeCloneRestoring();

private:
    GlobalScanner() = default;
    ~GlobalScanner() = default;
    GlobalScanner(const GlobalScanner&) = delete;
    const GlobalScanner& operator=(const GlobalScanner&) = delete;

    void Run(const std::string &path, IScanPolicy &policy, CheckDfxCollector &dfxCollector, bool isFirstScanner = true);
    int32_t WalkFileTree(const std::string &path, IScanPolicy &policy, CheckDfxCollector &dfxCollector);
    int32_t ProcessIncrementScanTask(bool isGlobalScanEnd, IScanPolicy &policy);
    int32_t CheckToDeleteAssets(FolderScanner &folderScanner);
    void ReleaseOwnedScanStatus();
    bool IsForceScanning();
    // bug42: 供已持有 scanMutex_ 的调用方使用的 Locked 变体（避免重入自死锁）
    bool IsForceScanningLocked();
    void CheckScanTemperature();
    void InitTemperatureCondition();
    bool IsCloneRestoringFile(const std::string &filePath);
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    int32_t ScanLakeRecoveryRoot(NativeRdb::RdbStore &staging, const std::string &path,
        int32_t &restored, int32_t &failures, const std::unordered_set<std::string> &excludedPaths,
        const LakeRecoveryCallbacks &callbacks);
#endif

private:
    std::mutex scanMutex_;
    std::queue<std::pair<MediaNotifyInfo, ScanTaskType>> scanTaskQueue_;
    ScannerStatus scannerStatus_{ScannerStatus::IDLE};
    std::atomic<bool> isNotInterruptScanner_{true};
    std::atomic<bool> isChargingLost_{false};
    std::atomic<bool> isHighTemperature_{false};
    std::atomic<int32_t> deleteCountForCloneRestore_{0};
    std::atomic<bool> isLakeCloneRestoring_{false};
    std::atomic<int64_t> cloneEndTime_{0};
};
} // namespace OHOS::Media
#endif // GLOBAL_SCANNER_H