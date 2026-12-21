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

#ifndef OHOS_MEDIA_PHOTO_CUSTOM_RESTORE_OPERATION_H
#define OHOS_MEDIA_PHOTO_CUSTOM_RESTORE_OPERATION_H

#include "asset_accurate_refresh.h"
#include "medialibrary_custom_restore_notify.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_rdb_transaction.h"
#include "medialibrary_rdb_utils.h"
#include "metadata.h"
#include "tlv_util.h"
#include "media_custom_restore_dao.h"
#include "custom_restore_types.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_manager.h"
#include "account_enable_checker.h"
#include "account_scope.h"
#include "duration_parser.h"
#endif

namespace OHOS::Media {
struct RestoreTaskInfo {
    std::string dbPath;
    std::string albumLpath;
    std::string keyPath;
    bool isDeduplication;
    bool hasPhotoCache = false;
    std::string bundleName;
    std::string packageName;
    int32_t uriType;
    std::string uri;
    int32_t progress = 0;
    int32_t totalNum = 0;
    int32_t firstFileId;
    std::string firstFileUri;
    std::string appId;
    int32_t albumId;
    std::string imageAlbumUri;
    std::string videoAlbumUri;
    std::string sourceDir;
    int64_t beginTime;
    int64_t endTime;
    int32_t imageAlbumId;
    int32_t videoAlbumId;
    int32_t accountId{-1};
};

// 苹果原生配对动图的伴生视频信息，配对阶段一次性解析缓存
struct PairedVideoInfo {
    std::string videoPath;
    std::string videoExtension;
    std::string extraDataPath;
    // 封面帧时间（us）：视频customInfo 含com.openharmony.covertime 时取其值，否则为 0
    int64_t coverPositionUs{0};
};

class ShareRestoreRdbCallback : public NativeRdb::RdbOpenCallback {
public:
    virtual int32_t OnCreate(NativeRdb::RdbStore &rdb) override
    {
        return 0;
    }

    virtual int32_t OnUpgrade(NativeRdb::RdbStore &rdb, int32_t oldVersion, int32_t newVersion) override
    {
        return 0;
    }
};

const std::string LOCAL_ROOT_MEDIA_DIR = "/storage/media/local/files/";
const std::string CUSTOM_RESTORE_DIR = LOCAL_ROOT_MEDIA_DIR + CUSTOM_RESTORE_VALUES;
const int MAX_RESTORE_FILE_NUM = 200;
const int MAX_RESTORE_THREAD_NUM = 2;
const int RESTORE_URI_TYPE_PHOTO = 1;
const int RESTORE_URI_TYPE_ALBUM = 2;
const int PROGRESS_MULTI_NUM = 100;
const int NOTIFY_FIRST = 0;
const int NOTIFY_PROGRESS = 1;
const int NOTIFY_LAST = 2;
const int NOTIFY_CANCEL = 3;
const int BASE_EFFICIENCY_QUOTA = 712;
const int BASE_FILE_NUM = 25000;
const int MAX_PHOTO_CACHE_NUM = 5000;
const int MODULE_POWER_OVERUSED = 8;
const int64_t TIMEOUT_TASK_DIR_CLEAN_INTERVAL = 43200000;   //12h
const std::string ABNORMAL_MANAGER_LIB = "libabnormal_mgr.z.so";
const std::string ALBUM_PATH_PREFIX = "/Pictures/";
const std::string PVT_SUFFIX = ".pvt";
const int64_t MS_TO_US = 1000;

class PhotoCustomRestoreOperation {
public:
    static PhotoCustomRestoreOperation &GetInstance();
    PhotoCustomRestoreOperation &AddTask(RestoreTaskInfo restoreTaskInfo);
    PhotoCustomRestoreOperation &Start();
    void CancelTask(RestoreTaskInfo restoreTaskInfo);
    void CancelAllTask();
    void CleanTimeoutCustomRestoreTaskDir();
    ~PhotoCustomRestoreOperation();

private:
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    class AccountLogoutObserver : public AccountObserver {
    public:
        explicit AccountLogoutObserver(PhotoCustomRestoreOperation &owner) : owner_(owner) {}
        void OnAccountLogout(int32_t accountId) override;

    private:
        PhotoCustomRestoreOperation &owner_;
    };
    void RegisterAccountObserver();
    void UnregisterAccountObserver();
    std::shared_ptr<AccountLogoutObserver> accountObserver_;
    std::vector<RestoreFileInfo> movingPhotoForDuration_;
    std::mutex movingPhotoMutex_;
#endif

private:
    bool PopRestoreTask(RestoreTaskInfo &restoreTaskInfo);
    void DoCustomRestore(RestoreTaskInfo &restoreTaskInfo);
    void InitRestoreTask(RestoreTaskInfo &restoreTaskInfo, int32_t fileNum);
    void ReleaseCustomRestoreTask(RestoreTaskInfo &restoreTaskInfo);
    int32_t HandleCustomRestore(const unordered_map<string, TimeInfo> &timeInfoMap, RestoreTaskInfo &restoreTaskInfo,
        const vector<string> &filePathVector, bool isFirst, UniqueNumber &uniqueNumber);
    bool HandleFirstRestoreFile(const unordered_map<string, TimeInfo> &timeInfoMap, RestoreTaskInfo &restoreTaskInfo,
        const vector<string> &files, int32_t index, int32_t &firstRestoreIndex);
    void HandleBatchCustomRestore(const unordered_map<string, TimeInfo> &timeInfoMap, RestoreTaskInfo &restoreTaskInfo,
        int32_t notifyType, const vector<string> &subFiles);
    void SubmitBatchRestore(int32_t index, int32_t firstRestoreIndex, int32_t lastIndex, const vector<string> &files,
        const unordered_map<string, TimeInfo> &timeInfoMap, RestoreTaskInfo &restoreTaskInfo);
    int32_t HandleTlvRestore(const unordered_map<string, TimeInfo> &timeInfoMap, RestoreTaskInfo &restoreTaskInfo,
        const vector<string> &filePathVector, bool isFirst, UniqueNumber &uniqueNumber);
    void RestoreTlvRollback(const std::string &assetPath);
    // 苹果原生动图配对：在 *.pvt 目录内按同名/字典序把图片与独立视频配对
    void PairMovingPhotoFiles(vector<string> &files);
    void HandlePairedMovingPhoto(const string &imagePath, const string &videoPath,
        unordered_set<string> &pairedVideos);
    vector<RestoreFileInfo> GetFileInfos(const vector<string> &filePathVector, UniqueNumber &uniqueNumber);
    int32_t UpdateUniqueNumber(UniqueNumber &uniqueNumber);
    int32_t CreateAssetUniqueNumber(int32_t type, UniqueNumber &uniqueNumber);
    vector<RestoreFileInfo> SetDestinationPath(vector<RestoreFileInfo> &restoreFiles,
        UniqueNumber &uniqueNumber, int32_t accountId = -1);
    void GetAssetRootDir(int32_t mediaType, string &rootDirPath);
    int32_t RenameFiles(const vector<RestoreFileInfo> &restoreFiles);
    int32_t BatchUpdateTimePending(const vector<RestoreFileInfo> &restoreFiles,
        AccurateRefresh::AssetAccurateRefresh &assetRefresh);
    int32_t UpdatePhotoAlbum(RestoreTaskInfo &restoreTaskInfo, RestoreFileInfo fileInfo);
    void SendNotifyMessage(RestoreTaskInfo &restoreTaskInfo, int32_t notifyType, int32_t errCode, int32_t fileNum,
        const UniqueNumber &uniqueNumber);
    InnerRestoreResult GenerateCustomRestoreNotify(RestoreTaskInfo &restoreTaskInfo, int32_t notifyType);
    void SendPhotoAlbumNotify(RestoreTaskInfo &restoreTaskInfo, int32_t notifyType, const UniqueNumber &uniqueNumber);
    bool IsCancelTask(RestoreTaskInfo &restoreTaskInfo);
    void CancelTaskFinish(RestoreTaskInfo &restoreTaskInfo);
    void ApplyEfficiencyQuota(int32_t fileNum);
    int32_t InitPhotoCache(RestoreTaskInfo &restoreTaskInfo);
    void QueryAlbumId(RestoreTaskInfo &restoreTaskInfo);
    void ReportCustomRestoreTask(RestoreTaskInfo &restoreTaskInfo);
    int32_t MoveLivePhoto(const string &originFilePath, const string &filePath);
    int32_t MovePairedLivePhoto(const RestoreFileInfo &fileInfo);
    static int32_t MoveLivePhotoFiles(const string &originFilePath, const string &imagePath,
        const string &originVideoPath, const string &videoPath, const string &originExtraDataPath);
    void DeleteDatabaseRecord(const string &filePath);
    int32_t GetAlbumInfoBySubType(int32_t subType, string &albumUri, int32_t &albumId);
    unordered_map<string, TimeInfo> QueryMediaInfo(const std::shared_ptr<NativeRdb::RdbStore> &rdbStore);
    unordered_map<string, TimeInfo> GetTimeInfoMap(RestoreTaskInfo &restoreTaskInfo);

    int32_t HandleTlvSingleRestore(const std::unordered_map<TlvTag, std::string> &editFileMap,
        const unordered_map<string, TimeInfo> &timeInfoMap, RestoreTaskInfo &restoreTaskInfo, bool isFirst,
        UniqueNumber &uniqueNumber);
    static int32_t UpdateTlvEditDataSize(const std::string &assetPath);

    static std::string GetUniqueTempDir(const std::string &tlvPath);

    vector<RestoreFileInfo> scanfile(const unordered_map<string, TimeInfo> &timeInfoMap,
        RestoreTaskInfo &restoreTaskInfo, const vector<string> &filePathVector,
        vector<RestoreFileInfo> &restoreFiles, int32_t &sameFileNum, bool isFirst);

    int32_t HandlePhotoSourceRestore(const std::string &sourceBackSrcPath, const std::string &assetPath);
    int32_t HandleEditDataRestore(const std::string &sourceBackSrcPath, const std::string &assetPath);
    int32_t HandleEditDataCameraRestore(const std::string &sourceBackSrcPath, const std::string &assetPath);
    int32_t HandleExtraDataRestore(const string &editDataCameraSrcPath, const std::string &assetPath);
    int32_t HandleMovingPhotoVideoRestore(const string &originalSrcPath, const std::string &assetPath);
    int32_t HandleDbFieldsFromJsonRestore(const std::string &jsonPath, const std::string &assetPath);
    int32_t HandleAllEditData(const std::unordered_map<TlvTag, std::string> &decodeTlvPathMap,
        const std::string &assetPath);
    int32_t HandlePhotoSourceBackRestore(const std::string &sourceBackSrcPath, const std::string &assetPath);
    int32_t HandleMovingPhotoVideoSourceRestore(const std::string &srcPath, const std::string &assetPath);
    int32_t HandleMovingPhotoVideoSourceBackRestore(const std::string &srcPath, const std::string &assetPath);
    static int32_t MoveFile(const std::string &srcPath, const std::string &destPath);
    static bool DeleteDirectoryIfExists(const std::string &dirPath);
    static bool CheckNeedProcessMovingPhotoSize(const NativeRdb::ValuesBucket &values);
    bool HasTlvFiles(const vector<string> &files);
    int32_t ProcessExtractTlvFile(const std::string &tlvFilePath, std::string &destDir,
        std::unordered_map<TlvTag, std::string> &extractedFiles);
    int32_t HandleExtraDataVersion(const std::string &filePath, const uint32_t version);
    // key: 配对图片的源绝对路径；配对阶段写入，分批恢复阶段只读
    std::unordered_map<std::string, PairedVideoInfo> pairedVideoMap_;
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    void CollectMovingPhotoForDuration(const std::vector<RestoreFileInfo> &restoreFiles);
    void SubmitDurationRefresh(int32_t accountId);
#endif

private:
    std::atomic<bool> isRunning_{false};
    static std::shared_ptr<PhotoCustomRestoreOperation> instance_;
    static std::mutex objMutex_;
    std::queue<RestoreTaskInfo> taskQueue_;
    // 保护 taskQueue_ 的并发访问: sync 路径 Start 的 empty/front/pop 与其它 IPC 线程的
    // AddTask push、CancelAllTask 拷贝并发时, 会读到 push 扩容失效的 deque 内部结构 (UB)。
    // 该锁为叶子锁, 不与 cancelOprationLock_ 嵌套持有 (避免反向锁序死锁)。
    std::mutex queueMutex_;
    std::unordered_set<std::string> cancelKeySet_;
    std::mutex uniqueNumberLock_;
    std::shared_mutex cancelOprationLock_;
    std::atomic<int32_t> successNum_{0};
    std::atomic<int32_t> failNum_{0};
    std::atomic<int32_t> sameNum_{0};
    std::unordered_set<std::string> photoCache_;
    Restore::MediaCustomRestoreDao customRestoreDao_;
};
}  // namespace OHOS::Media
#endif  // OHOS_MEDIA_PHOTO_CUSTOM_RESTORE_OPERATION_H
// LCOV_EXCL_STOP