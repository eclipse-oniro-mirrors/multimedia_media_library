/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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
#ifndef OHOS_MEDIALIBRARY_METARECOVERY_H
#define OHOS_MEDIALIBRARY_METARECOVERY_H


#include <atomic>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "file_asset.h"
#include "media_column.h"
#include "meta_backup_serializer.h"
#include "photo_album.h"
#include "values_bucket.h"

namespace OHOS {
namespace NativeRdb { class RdbStore; }
namespace Media {
#define EXPORT __attribute__ ((visibility ("default")))

using RecoveryValues = std::vector<std::pair<std::string, std::variant<int32_t, int64_t, std::string, double>>>;

struct RecoveryTableColumn {
    std::string name;
    uint8_t affinity {0};
    bool notNull {false};
};

struct ForceUnitGuard;
struct ForceUnitStats;
struct RebuildAdmission;
struct RebuildSessionContext;

enum class MediaLibraryMetaRecoveryState : int32_t {
    STATE_NONE = 0,
    STATE_RECOVERING,
    STATE_RECOVERING_ABORT,
    STATE_BACKING_UP
};

class MediaLibraryMetaRecovery {
public:
    EXPORT static MediaLibraryMetaRecovery &GetInstance();
    EXPORT static int32_t DeleteMetaDataByPath(const std::string &filePath);

    EXPORT void CheckRecoveryState();
    EXPORT void InterruptRecovery();
    EXPORT int32_t WriteSingleMetaDataById(int32_t rowId);
    EXPORT int32_t StartAsyncRecovery();
    EXPORT int32_t StartAsyncRecovery(bool isNeedReport);
    EXPORT bool IsRecovering() const;
    EXPORT int32_t StartForceRebuild();
    EXPORT std::string GetForceRebuildInfo() const;
    EXPORT int32_t ClearForceRebuildInfo();
    EXPORT bool IsForceRebuilding() const;
    EXPORT bool HasPendingForceRebuild() const;
    EXPORT bool IsForceRebuildBlockingTasks() const;
    EXPORT void SetForceRebuildPending(bool pending);
    EXPORT void ResumeForceRebuild();
    EXPORT bool ResumePendingRebuildCloudSync();
    EXPORT int32_t SetRdbRebuiltStatus(bool status);
    EXPORT int32_t ResetAllMetaDirty();
    EXPORT void RecoveryStatistic();
    EXPORT void StatisticSave();
    EXPORT int32_t WriteSingleMetaData(const FileAsset &asset, int64_t startTime);

private:
    MediaLibraryMetaRecovery() = default;
    virtual ~MediaLibraryMetaRecovery() = default;
    EXPORT void StatisticRestore();
    EXPORT void StatisticReset();

    // Backup
    EXPORT void DoBackupMetadata();
    void AlbumBackup();
    EXPORT void PhotoBackupBatch();
    int32_t WriteSingleMetaDataByRowId(int32_t rowId);
    int32_t WritePhotoBackupJson(const nlohmann::json &photoJson);
    EXPORT static std::vector<RecoveryTableColumn> QueryTableColumnSchema(const std::string &tableName);
    EXPORT static ColumnAffinity ParseSqliteColumnAffinity(const std::string &declaredType);
    EXPORT static std::vector<std::string> SelectDynamicBackupColumns(
        const std::vector<RecoveryTableColumn> &schema);

    friend class MetaRecoverySchemaTest;
    static const std::unordered_set<std::string> EXCLUDED_COLUMNS;
    static const std::unordered_set<std::string> RECOVERY_ALBUM_EXCLUDED_COLUMNS;

    struct ForceStateReset {
        explicit ForceStateReset(std::atomic<MediaLibraryMetaRecoveryState> &state) : state_(state) {}
        ~ForceStateReset();
        std::atomic<MediaLibraryMetaRecoveryState> &state_;
        bool armed {true};
    };

    enum class ForceAcquireResult : uint8_t {
        ACQUIRED = 0,
        ALREADY_RECOVERING,
        BUSY_CONFLICT,
    };
    ForceAcquireResult AcquireForceRebuildTask();
    int32_t StartForceRebuildLocked(RebuildAdmission &admission);
    int32_t AdmitNewForceRebuild(const std::string &path, nlohmann::json &progress, RebuildAdmission &admission);
    int32_t LaunchAcceptedForceRebuild(const std::string &path, NativeRdb::RdbStore &main,
        int64_t admissionCostMs, int32_t restoreRawRc, nlohmann::json &progress);
    void StartForceRebuildWorker(nlohmann::json progress, const std::string &path,
        int32_t callerUid = -1, int32_t callerPid = -1, uint64_t callerToken = 0, bool resumed = true,
        int64_t admissionCostMs = 0, int32_t restoreRawRc = 0);
    void ScheduleForceRebuildResumeRetry();
    void ScheduleRetainedResume(const std::string &path, const std::string &taskId);
    bool ResumeForceRebuildLocked(const std::string &path, const std::string &expectedTask);
    bool StartStoredForceTask(const std::string &path, nlohmann::json &progress);
    void RunForceRebuildResumeRetry();
    int32_t CompleteForceRebuild(RebuildSessionContext &context, int32_t result, int64_t count,
        nlohmann::json &terminalEvent);
    void TriggerForceRebuildSideEffects(uint64_t generation, bool publishChanges = false);
    std::optional<int32_t> RunForceRebuildAttempts(RebuildSessionContext &context, int64_t &count);
    int32_t RecoverFromStoredForceProgress(RebuildSessionContext &context, bool priorImportIntent);
    void RunForceRebuild(nlohmann::json progress, const std::string &statusPath,
        int32_t callerUid, int32_t callerPid, uint64_t callerToken, bool resumed,
        int64_t admissionCostMs, int32_t restoreRawRc, uint64_t generation);
    void TickForceRebuildProgress();
    void DecorateForceProgress(nlohmann::json &progress);

    int32_t StartLegacyMetaRecovery(bool isNeedReport);
    void LaunchLegacyMetaWorker(bool isNeedReport);
    EXPORT void DoLegacyDataBaseRecovery();

    // Recovery
    int32_t DoDataBaseRecovery(RebuildSessionContext &context);
    bool RecoverAndFinalizeStaging(RebuildSessionContext &context,
        const std::shared_ptr<NativeRdb::RdbStore> &stage, int32_t &failureCode);
    bool PrepareRebuildStaging(RebuildSessionContext &context, const std::string &stagePath, int32_t &failureCode);
    bool RestoreOriginalsAfterMeta(RebuildSessionContext &context, const std::string &cloudFilesDir,
        int32_t &failureCode);
    bool RestoreRebuildAlbumPhase(RebuildSessionContext &context, const std::string &albumPath,
        int32_t &failureCode);
    bool RestoreRecoveryRecords(RebuildSessionContext &context, int32_t &failureCode);
    int32_t RestoreRebuildMetaPhase(RebuildSessionContext &context, const std::string &cloudFilesDir,
        const std::string &albumPath);
    EXPORT int32_t AlbumRecovery(const std::string &path);
    EXPORT int32_t PhotoRecovery(const std::string &path);
    EXPORT int32_t ScanMetaDir(const std::string &path, int32_t bucket_id);
    int32_t ScanChildMetaBuckets(const std::string &path, const std::vector<RecoveryTableColumn> &photoSchema,
        std::vector<std::pair<int32_t, std::string>> &subBuckets, int32_t err);
    int32_t RestoreFormalMetaBucket(int32_t bucket, const std::vector<std::string> &files,
        const std::vector<RecoveryTableColumn> &photoSchema);
    int32_t ScanFormalMetaBatches(int32_t bucket, std::vector<std::string>::const_iterator first,
        std::vector<std::string>::const_iterator last, const std::vector<RecoveryTableColumn> &photoSchema,
        ForceUnitStats &counts);
    int32_t FinishLegacyMetaBucket(int32_t bucketId, int32_t recoverySuccessCnt);
    int32_t RestoreOneMetaFile(const std::string &currentPath, const std::vector<RecoveryTableColumn> &photoSchema,
        ForceUnitStats *counts, int32_t &recoverySuccessCnt);
    int32_t ScanMetaDir(const std::string &path, int32_t bucket_id,
        const std::vector<RecoveryTableColumn> &photoSchema);

    // Json
    EXPORT bool WriteJsonFile(const std::string &filePath, const nlohmann::json &j);
    EXPORT bool ReadJsonFile(const std::string &filePath, nlohmann::json &j);
    EXPORT int32_t WriteMetadataToFile(const std::string &filePath, const FileAsset &fileAsset);
    EXPORT int32_t ReadMetadataFromFile(const std::string &filePath, FileAsset &fileAsset);
    int32_t ReadRecoveryMetaAsset(const std::string &filePath, FileAsset &fileAsset, std::string &originalPath,
        std::string &verifiedState, RecoveryValues &fields);
    int32_t ReadRecoveryMetaAsset(const std::string &filePath, FileAsset &fileAsset, std::string &originalPath,
        std::string &verifiedState, RecoveryValues &fields, std::unordered_set<std::string> &presentColumns);
    int32_t ReadRecoveryMetaJson(const std::string &filePath, nlohmann::json &jsonMetadata,
        std::string &mediaFilePath, std::string &excludedLakePath, RecoveryValues &fields);
    void AddMetadataToJson(nlohmann::json &j, const FileAsset &fileAsset);
    bool GetMetadataFromJson(const nlohmann::json &j, FileAsset &fileAsset);
    bool GetMetadataFromJson(const nlohmann::json &j, FileAsset &fileAsset,
        std::unordered_set<std::string> &presentColumns);
    int32_t WriteSingleMetaData(const FileAsset &asset);
    EXPORT int32_t WritePhotoAlbumToFile(const std::string &filePath,
                                  const std::vector<std::shared_ptr<PhotoAlbum>> &vecPhotoAlbum);
    EXPORT int32_t ReadPhotoAlbumFromFile(const std::string &filePath,
                                   std::vector<std::shared_ptr<PhotoAlbum>> &photoAlbumVector);
    void AddPhotoAlbumToJson(nlohmann::json &j, const PhotoAlbum &photoAlbum);
    bool GetPhotoAlbumFromJson(const nlohmann::json &j, PhotoAlbum &photoAlbum);
    EXPORT int32_t LoadAlbumMaps(const std::string &path);
    void SyncExcludedLakePaths(nlohmann::json &progress);
    EXPORT int32_t ReadMetaStatusFromFile(std::set<int32_t> &status);
    EXPORT int32_t WriteMetaStatusToFile(const std::string &keyPath, const int32_t status);
    EXPORT int32_t ReadMetaRecoveryCountFromFile();

    // DB
    enum class OwnerAlbumIdUpdate { UPDATED, UNCHANGED, UNMAPPED };
    EXPORT OwnerAlbumIdUpdate ResolvePhotoOwnerAlbumId(NativeRdb::ValuesBucket &values);
    EXPORT int32_t InsertMetadataJsonInDbRetry(const std::string &filePath, const nlohmann::json &jsonMetadata,
        const RecoveryValues &fields, const std::vector<RecoveryTableColumn> &photoSchema);
    EXPORT int32_t InsertMetadataJsonInDb(const std::string &filePath, const nlohmann::json &jsonMetadata,
        const RecoveryValues &fields, const std::vector<RecoveryTableColumn> &photoSchema);
    int32_t InsertAlbumJsonInDb(const nlohmann::json &jsonArray,
        const std::vector<RecoveryTableColumn> &albumSchema);
    int32_t UpdateMetadataFlagInDb(const std::string &tableName, const std::string &fieldName,
        const int32_t fieldId, const MetadataFlags &flag);

    // cloudsync
    EXPORT void StopCloudSync();
    EXPORT void RestartCloudSync();
    void RestartCloudSync(bool triggerFullSync);
    void StatisticReport(bool instant = false);

    // RecoveryPhotosTableColumn
    EXPORT ResultSetDataType GetDataType(const std::string &name);
    EXPORT std::unordered_map<std::string, ResultSetDataType> QueryRecoveryPhotosTableColumnInfo();

private:
    std::atomic<MediaLibraryMetaRecoveryState> recoveryState_{MediaLibraryMetaRecoveryState::STATE_NONE};
    std::atomic<bool> rdbRebuilt_{false};
    std::atomic<bool> metaBackupRunning_{false};
    std::atomic<bool> forcePending_{false};
    std::set<int32_t> metaStatus;
    std::unordered_set<std::string> excludedLakePaths_;
    std::map<int32_t, std::string> oldAlbumIdToLpath;
    std::map<std::string, int32_t> lpathToNewAlbumId;
    std::map<int32_t, int32_t> emptyLpathUserAlbumIds_;

    std::atomic<int64_t> backupSuccCnt_{0};   // succ in 12 hours
    std::atomic<int64_t> backupCostTime_{0};  // costtime in 12 hours

    std::atomic<int64_t> recoverySuccCnt_{0};  // file recovered successfully after the recovery process
    std::atomic<int64_t> recoveryTotalBackupCnt_{0};   // total metafile in phone at the beginning of recovery
    std::atomic<int64_t> metaSkippedCnt_{0};
    std::atomic<int64_t> recoveredFromScanCnt_{0};
    std::atomic<int64_t> fieldMismatchCnt_{0};
    std::atomic<int64_t> consistentCnt_{0};
    nlohmann::json *activeRebuildProgress_{nullptr};
    std::string activeRebuildStatusPath_;

    std::atomic<int64_t> reBuiltCount_{0};      // rebuilt count in 12 hours
    std::atomic<int64_t> recoveryCostTime_{0};  // costtime in 12 hours
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIALIBRARY_METARECOVERY_H