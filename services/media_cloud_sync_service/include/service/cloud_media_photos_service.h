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

#ifndef OHOS_MEDIA_CLOUD_SYNC_CLOUD_MEDIA_PHOTOS_SERVICE_H
#define OHOS_MEDIA_CLOUD_SYNC_CLOUD_MEDIA_PHOTOS_SERVICE_H

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <vector>

#include <thread_pool.h>

#include "media_column.h"
#include "rdb_store.h"
#include "photos_dto.h"
#include "photos_po.h"
#include "check_file_data_dto.h"
#include "cloud_media_photo_service_processor.h"
#include "cloud_media_photos_dao.h"
#include "cloud_media_pull_data_dto.h"
#include "cloud_media_common_dao.h"
#include "report_failure_dto.h"
#include "cloud_media_define.h"
#include "accurate_common_data.h"
#include "asset_accurate_refresh.h"
#include "album_accurate_refresh.h"
#include "cloud_media_photos_delete_service.h"
#include "media_operate_result.h"
#include "cloud_media_asset_retain_compare_dao.h"
#include "cloud_media_photos_rename_service.h"
#include "cloud_media_photos_album_hidden_service.h"
#include "cloud_media_enhance_dao.h"
#include "cloud_sync_prepare_data_type.h"
#include "media_asset_bucket_type.h"
#include "cloud_media_share_check_service.h"
// LCOV_EXCL_START

namespace OHOS::Media::CloudSync {
class EXPORT CloudMediaPhotosService {
private:
    struct DataMergeResult {
        int32_t mergeCount;
        std::string failCloudId;
        std::string refreshAlbumId;
    };

public:
    std::vector<PhotosDto> GetCheckRecords(const std::vector<std::string> &cloudIds);
    int32_t GetCreatedRecords(int32_t size, std::vector<PhotosPo> &createdRecords);
    int32_t GetMetaModifiedRecords(int32_t size, std::vector<PhotosPo> &modifiedRecords);
    int32_t GetFileModifiedRecords(int32_t size, std::vector<PhotosPo> &modifiedRecords);
    std::vector<PhotosPo> GetDeletedRecords(int32_t size);
    int32_t GetCopyRecords(int32_t size, std::vector<PhotosPo> &copyRecords);
    bool GenerateThumbnailsForForceUpload();
    int32_t OnCreateRecords(std::vector<PhotosDto> &photos, int32_t &failSize);
    int32_t OnMdirtyRecords(std::vector<PhotosDto> &records, int32_t &failSize);
    int32_t OnFdirtyRecords(std::vector<PhotosDto> &records, int32_t &failSize);
    int32_t OnDeleteRecords(std::vector<PhotosDto> &records, int32_t &failSize);
    int32_t OnCopyRecords(std::vector<PhotosDto> &records, int32_t &failSize);
    int32_t OnFetchRecords(const std::vector<std::string> &cloudIds,
        std::map<std::string, CloudMediaPullDataDto> &cloudIdRelativeMap, std::vector<PhotosDto> &newData,
        std::vector<PhotosDto> &fdirtyData, std::vector<int32_t> &stats, std::vector<std::string> &failedRecords);
    int32_t OnDentryFileInsert(
        const std::vector<CloudMediaPullDataDto> &pullDatas, std::vector<std::string> &failedRecords);
    int32_t GetRetryRecords(std::vector<PhotosDto> &photoDtoList);
    int32_t OnStartSync();
    int32_t OnCompleteSync();
    int32_t OnCompletePull(const MediaOperateResult &optRet);
    int32_t OnCompletePush();
    int32_t OnCompleteCheck();
    int32_t ReportFailure(const ReportFailureDto &reportFailureDto);

public:
    int32_t HandleCloudDeleteRecord(const std::map<std::string, CloudMediaPullDataDto> &cloudIdRelativeMap);
    int32_t CreateEntry(const std::vector<CloudMediaPullDataDto> &pullDatas, std::set<std::string> &refreshAlbums,
        std::vector<PhotosDto> &newData, std::vector<int32_t> &stats, std::vector<std::string> &failedRecords,
        std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t IsMtimeChanged(const CloudMediaPullDataDto &cloudMediaPullData, bool &changed);
    int32_t ClearLocalData(const CloudMediaPullDataDto &pullData, std::vector<PhotosDto> &fdirtyData);
    int32_t PullUpdateEndWithNoFdirty(const CloudMediaPullDataDto &pullData, std::vector<PhotosDto> &fdirtyData);
    int32_t RemoveLocalFile(const CloudMediaPullDataDto &pullData);
    void SetPullDataFromPhotosPo(CloudMediaPullDataDto &pullData, const PhotosPo &photo);
    void Notify(const std::string &uri, NotifyType type);
    void ExtractEditDataCamera(const CloudMediaPullDataDto &cloudMediaPullData);
    void NotifyPhotoInserted(const std::vector<NativeRdb::ValuesBucket> &insertFiles,
        const std::set<std::string> &refreshAlbums = {});

private:
    int32_t HandleRecord(const std::vector<std::string> &cloudIds,
        std::map<std::string, CloudMediaPullDataDto> &cloudIdRelativeMap, std::vector<PhotosDto> &newData,
        std::vector<PhotosDto> &fdirtyData, std::vector<int32_t> &stats, std::vector<std::string> &failedRecords);
    int32_t PullUpdate(CloudMediaPullDataDto &pullData, std::set<std::string> &refreshAlbums,
        std::vector<PhotosDto> &fdirtyData, std::vector<int32_t> &stats,
        std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t PullDelete(const CloudMediaPullDataDto &data, std::set<std::string> &refreshAlbums,
        std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t PullInsert(const std::vector<CloudMediaPullDataDto> &pullDatas, std::vector<std::string> &failedRecords);
    int32_t MergeOrCreateEntry(const std::vector<CloudMediaPullDataDto> &pullDatas,
        std::set<std::string> &refreshAlbums, std::vector<PhotosDto> &newData, std::vector<int32_t> &stats,
        std::vector<std::string> &failedRecords, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t PullRecordsConflictProc(std::vector<CloudMediaPullDataDto> &allPullDatas,
        std::set<std::string> &refreshAlbums, std::vector<int32_t> &stats, std::vector<std::string> &failedRecords,
        std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t GetCloudKeyData(const CloudMediaPullDataDto &pullData, KeyData &keyData);
    void GetMergeDataMap(
        const std::vector<CloudMediaPullDataDto> &pullDatas, std::map<std::string, KeyData> &mergeDataMap);
    int32_t DoDataMerge(CloudMediaPullDataDto &pullData, const KeyData &localKeyData, const KeyData &cloudKeyData,
        std::set<std::string> &refreshAlbums, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t OnRecordFailed(
        PhotosDto &photo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t OnCopyRecordSuccess(PhotosDto &photo);
    int32_t HandleSameNameUploadFail(
        const PhotosDto &photo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t HandleDetailcode(const ErrorDetailCode &errorCode);
    int32_t OnFdirtyRecordSuccess(
        const PhotosDto &record, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t OnCreateRecordSuccess(
        const PhotosDto &record, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t NotifyUploadErr(const int32_t errorCode, const std::string fileId);
    int32_t OnRecordFailedErrorDetails(
        PhotosDto &photo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t PullRecordsDataMerge(std::vector<CloudMediaPullDataDto> &allPullDatas, const KeyData &localKeyData,
        std::map<std::string, KeyData> &mergeDataMap, DataMergeResult &mergeResult,
        std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t UpdateMetaStat(const std::vector<NativeRdb::ValuesBucket> &insertFiles,
        const std::vector<CloudMediaPullDataDto> &allPullDatas, const uint64_t dataFail);
    int32_t HandleInvalidCloudResource(
        const PhotosDto &photo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t HandleDuplicatedResource(const PhotosDto &photo);
    std::string GetCloudPath(const std::string &filePath);
    void RefreshAnalysisAlbum(const std::string &cloudId);
    int32_t FindPhotoAlbum(CloudMediaPullDataDto &pullData);
    int32_t PullRecycleUpdate(
        CloudMediaPullDataDto &pullData, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);

    bool IsIgnoreMatch(
        const CloudMediaPullDataDto &mergeData, const KeyData &cloudKeyData, const KeyData &localKeyData);
    int32_t CleanDuplicatePhotosAssets(const std::vector<DuplicatePhotoInfo> &cloudFileInfolist);
    int32_t ProcessHdcHomeStorageSwitching(const std::vector<CloudMediaPullDataDto> &pullDatas,
        std::vector<std::string> &failedRecords, std::set<std::string> &refreshAlbums,
        std::vector<int32_t> &stats, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    void ProcessSinglePhotoRecord(const CloudMediaPullDataDto &data, int64_t maxFileId,
        std::vector<NativeRdb::ValuesBucket> &inserts, std::vector<NativeRdb::ValuesBucket> &updates,
        std::vector<int32_t> &cloudFileIds, std::vector<DuplicatePhotoInfo> &duplicateInfos,
        std::set<std::string> &refreshAlbums, std::map<std::string, int> &analysisAlbumMaps,
        std::map<std::string, std::set<int>> &recordAlbumMaps, std::vector<std::string> &failedRecords);
    int32_t ApplyBatchDatabaseChanges(
        std::vector<NativeRdb::ValuesBucket> &inserts, std::vector<NativeRdb::ValuesBucket> &updates,
        const std::vector<int32_t> &cloudFileIds, std::map<std::string, int> &analysisAlbumMaps,
        std::map<std::string, std::set<int>> &recordAlbumMaps,
        std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    void FinalizeAndNotifyChanges(std::set<std::string> &refreshAlbums,
        const std::vector<NativeRdb::ValuesBucket> &inserts, const std::vector<NativeRdb::ValuesBucket> &updates,
        std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);
    int32_t ProcessDuplicatePhoto(const CloudMediaPullDataDto &pullData, const DuplicatePhotoInfo &duplicateInfo,
        std::set<std::string> &refreshAlbums, std::vector<NativeRdb::ValuesBucket> &updateFiles);
    void ProcessForceThumbnailBatches(int32_t &count);
    void SubmitThumbnailBatch(const std::vector<ThumbnailMissingRecord> &records);
    void WaitForBatchCompletion();
    AssetBucketType GetBucketType();
    int32_t HandleSharePhotoHighRisk(
        const PhotosDto &photo, std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &photoRefresh);

private:
    CloudMediaPhotoServiceProcessor processor_;
    CloudMediaPhotosDao photosDao_;
    CloudMediaCommonDao commonDao_;
    CloudMediaPhotosDeleteService photosDeleteService_;
    CloudMediaAssetCompareDao assetCompareDao_;
    bool needRecoverSmartData_{false};
    CloudMediaPhotosRenameService photosRenameService_;
    CloudMediaPhotosAlbumHiddenService photosAlbumHiddenService_;
    CloudMediaShareCheckService shareCheckService_;
    CloudMediaEnhanceDao enhanceDao_;

    static const int32_t FORCE_THUMB_THREAD_COUNT = 2;
    std::unique_ptr<OHOS::ThreadPool> thumbExecutor_{nullptr};
    std::atomic<bool> thumbBatchRunning_{false};
    std::atomic<bool> thumbStopRequested_{false};
    std::atomic<int32_t> thumbWatchdogCount_{0};
    std::atomic<int32_t> thumbTotalCount_{0};
    std::atomic<int32_t> thumbBatchRemaining_{0};
    std::condition_variable thumbCv_;
    std::mutex thumbMtx_;
};
}  // namespace OHOS::Media::CloudSync
#endif  // OHOS_MEDIA_CLOUD_SYNC_CLOUD_MEDIA_PHOTOS_SERVICE_H// LCOV_EXCL_STOP