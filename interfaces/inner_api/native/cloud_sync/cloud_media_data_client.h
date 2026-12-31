/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIA_CLOUD_SYNC_CLOUD_MEDIA_DATA_CLIENT_H
#define OHOS_MEDIA_CLOUD_SYNC_CLOUD_MEDIA_DATA_CLIENT_H

#include <string>
#include <vector>

#include "i_cloud_media_data_client.h"

#define EXPORT __attribute__ ((visibility ("default")))
//LCOV_EXCL_START
namespace OHOS::Media::CloudSync {
class EXPORT CloudMediaDataClient : public ICloudMediaDataClient {
public:  // constructors
    CloudMediaDataClient(const int32_t cloudType, const int32_t userId, int32_t sceneType = 0);
    virtual ~CloudMediaDataClient() = default;

public:  // getter & setter
    void SetTraceId(const std::string &traceId) override;
    std::string GetTraceId() const override;
    void SetUserId(const int32_t &userId) override;
    void SetCloudType(const int32_t cloudType) override;
    void SetSceneType(int32_t sceneType) override;

public:
    // 核查
    int32_t UpdateDirty(const std::string &cloudId, DirtyTypes dirtyType) override;
    int32_t UpdatePosition(const std::vector<std::string> &cloudIds, int32_t position) override;
    int32_t UpdatePosWithType(const std::vector<std::string> &cloudIds,
        int32_t position, int32_t fileSourceType) override;
    int32_t UpdateFileSourceType(const std::vector<std::string> &cloudIds,
        int32_t fileSourceType) override;
    int32_t UpdateThmStatus(const std::string &cloudId, int32_t thmStatus) override;
    int32_t GetAgingFile(const int64_t time, int32_t mediaType, int32_t sizeLimit, int32_t offset,
        std::vector<CloudMetaData> &metaData) override;
    int32_t GetActiveAgingFile(const int64_t time, int32_t mediaType, int32_t sizeLimit, int32_t offset,
        std::vector<CloudMetaData> &metaData) override;
    // 下载
    int32_t GetDownloadAsset(
        const std::vector<std::string> &uris, std::vector<CloudMetaData> &cloudMetaDataVec) override;
    // DEPRECATED: 此函数已废弃，请使用 GetDownloadAsset 替代
    // 废弃原因: GetDownloadAsset 已增强支持湖内外文件，此函数功能已合并
    // 计划删除时间: 待所有调用方迁移到 GetDownloadAsset 后删除
    // 注意: CloudDlFileMeta 继承自 CloudMetaData，可直接使用 GetDownloadAsset
    int32_t GetDownloadLakeAsset(
        const std::vector<std::string> &uris, std::vector<CloudDlFileMeta> &cloudMetaDataVec) override;
    int32_t GetDownloadThmsByUri(
        const std::vector<std::string> &uri, int32_t type, std::vector<CloudMetaData> &metaData) override;
    int32_t OnDownloadAsset(const std::unordered_map<std::string, AdditionFileInfo> &downloadedFileInfos,
        std::vector<MediaOperateResult> &result) override;
    int32_t OnDownloadAsset(const std::vector<std::string> &cloudIds, std::vector<MediaOperateResult> &result) override;
    int32_t OnDownloadLakeAsset(const std::unordered_map<std::string, AdditionFileInfo> &lakeInfos,
        std::vector<MediaOperateResult> &result) override;
    int32_t GetDownloadThms(std::vector<CloudMetaData> &cloudMetaDataVec, const DownloadThumPara &param) override;
    int32_t OnDownloadThms(const std::unordered_map<std::string, int32_t> &resMap,
        int32_t &failSize, const int32_t sceneCode = 0) override;
    int32_t GetDownloadThmNum(int32_t &totalNum, int32_t type) override;
    // 缓存视频
    int32_t GetVideoToCache(std::vector<CloudMetaData> &cloudMetaDataVec, int32_t size) override;
    // 大数据
    int32_t GetFilePosStat(std::vector<uint64_t> &filePosStat) override;
    int32_t GetCloudThmStat(std::vector<uint64_t> &cloudThmStat) override;
    int32_t GetDirtyTypeStat(std::vector<uint64_t> &dirtyTypeStat) override;
    int32_t UpdateLocalFileDirty(std::vector<MDKRecord> &records) override;
    int32_t UpdateSyncStatus(const std::string &cloudId, int32_t syncStatus) override;

    int32_t GetCloudSyncUnPreparedData(CloudSyncPrepareDataType type, int32_t &result) override;
    int32_t SubmitCloudSyncPreparedDataTask(CloudSyncPrepareDataType type) override;

    int32_t CheckAndFixAlbum() override;
    int32_t QueryData(const DataShare::DataSharePredicates &predicates, const std::vector<std::string> &columnNames,
        const std::string &tableName, std::vector<std::unordered_map<std::string, std::string>> &results) override;
    int32_t UpdateData(const std::string &tableName, const DataShare::DataSharePredicates &predicates,
        const DataShare::DataShareValuesBucket &value, const std::string &operateName) override;
    int32_t CleanAttachment(const std::vector<std::string> &cloudIdList, int64_t &attachmentSize) override;
    int32_t GetFullSyncDownloadInfo(std::map<std::string, int64_t> &flagsInfo) override;
    int32_t UpdateStoragePath(const std::string &cloudId, const AdditionFileInfo &info) override;

private:
    std::shared_ptr<ICloudMediaDataClient> dataHandler_;
    int32_t cloudType_;
    int32_t userId_;
    int32_t sceneType_ = 0;
};
}  // namespace OHOS::Media::CloudSync
#endif  // OHOS_MEDIA_CLOUD_SYNC_CLOUD_MEDIA_DATA_CLIENT_H
//LCOV_EXCL_STOP