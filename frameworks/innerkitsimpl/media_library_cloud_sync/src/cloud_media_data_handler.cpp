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
#define MLOG_TAG "Media_Client"

#include "cloud_media_data_handler.h"

#include <string>

#include "media_log.h"
#include "user_define_ipc_client.h"
#include "userfile_client.h"
#include "media_req_vo.h"
#include "media_resp_vo.h"
#include "media_empty_obj_vo.h"
#include "cloud_media_operation_code.h"
#include "medialibrary_errno.h"
#include "cloud_media_data_handler_factory.h"
#include "cloud_media_thread_limiter.h"
#include "cloud_share_album_define.h"

namespace OHOS::Media::CloudSync {
CloudMediaDataHandler::CloudMediaDataHandler(const std::string &tableName, int32_t cloudType, int32_t userId,
    int32_t sceneType)
    : cloudType_(cloudType), userId_(userId), tableName_(tableName), sceneType_(sceneType)
{
    this->dataHandler_ = CloudMediaDataHandlerFactory().GetDataHandler(tableName, cloudType, userId, sceneType);
    MEDIA_INFO_LOG("media-ipc userId: %{public}d, sceneType: %{public}d", userId, sceneType);
}

int32_t CloudMediaDataHandler::GetCloudType() const
{
    return this->cloudType_;
}

void CloudMediaDataHandler::SetUserId(const int32_t &userId)
{
    this->userId_ = userId;
}

int32_t CloudMediaDataHandler::GetUserId() const
{
    return this->userId_;
}

void CloudMediaDataHandler::SetCloudType(const int32_t cloudType)
{
    this->cloudType_ = cloudType;
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return;
    }
    this->dataHandler_->SetCloudType(cloudType);
}

void CloudMediaDataHandler::SetSceneType(int32_t sceneType)
{
    CLOUD_SYNC_HANDLER_READ_LOCK;
    CHECK_AND_RETURN_LOG(this->dataHandler_ != nullptr, "No data handler found! sceneType: %{public}d", sceneType);
    this->dataHandler_->SetSceneType(sceneType);
}

int32_t CloudMediaDataHandler::GetSceneType() const
{
    return this->sceneType_;
}

std::string CloudMediaDataHandler::GetTableName() const
{
    return this->tableName_;
}

void CloudMediaDataHandler::SetTableName(const std::string &tableName)
{
    // dataHandler_ 的重赋值与 On*/Get* 的判空+解引用互斥，须持写锁
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    this->tableName_ = tableName;
    this->dataHandler_ = CloudMediaDataHandlerFactory().GetDataHandler(tableName, cloudType_, userId_);
}

void CloudMediaDataHandler::SetTraceId(const std::string &traceId)
{
    this->traceId_ = traceId;
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return;
    }
    this->dataHandler_->SetTraceId(traceId);
}

std::string CloudMediaDataHandler::GetTraceId() const
{
    return this->traceId_;
}

int32_t CloudMediaDataHandler::GetCheckRecords(
    const std::vector<std::string> &cloudIds, std::unordered_map<std::string, CloudCheckData> &checkRecords)
{
    MEDIA_INFO_LOG("OnCompletePush enter, cloudIds: %{public}zu", cloudIds.size());
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->GetCheckRecords(cloudIds, checkRecords);
}

int32_t CloudMediaDataHandler::GetCreatedRecords(std::vector<MDKRecord> &records, int32_t size)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    bool isDeprecated = CloudMediaDataHandlerFactory::IsPhotoAlbum(this->GetTableName())
        && this->GetSceneType() == static_cast<int32_t>(SceneType::SHARE);
    CHECK_AND_RETURN_RET_WARN_LOG(!isDeprecated, E_OK, "API deprecated.");
    return this->dataHandler_->GetCreatedRecords(records, size);
}

int32_t CloudMediaDataHandler::GetMetaModifiedRecords(std::vector<MDKRecord> &records, int32_t size)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->GetMetaModifiedRecords(records, size);
}

int32_t CloudMediaDataHandler::GetFileModifiedRecords(std::vector<MDKRecord> &records, int32_t size)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->GetFileModifiedRecords(records, size);
}

int32_t CloudMediaDataHandler::GetDeletedRecords(std::vector<MDKRecord> &records, int32_t size)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->GetDeletedRecords(records, size);
}

int32_t CloudMediaDataHandler::GetCopyRecords(std::vector<MDKRecord> &records, int32_t size)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    bool isDeprecated = CloudMediaDataHandlerFactory::IsPhoto(this->GetTableName())
        && this->GetSceneType() == static_cast<int32_t>(SceneType::SHARE);
    CHECK_AND_RETURN_RET_WARN_LOG(!isDeprecated, E_OK, "API deprecated.");
    return this->dataHandler_->GetCopyRecords(records, size);
}

int32_t CloudMediaDataHandler::OnCreateRecords(const std::map<std::string, MDKRecordOperResult> &map, int32_t &failSize)
{
    MEDIA_INFO_LOG("map: %{public}zu", map.size());
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnCreateRecords(map, failSize);
}

int32_t CloudMediaDataHandler::OnMdirtyRecords(const std::map<std::string, MDKRecordOperResult> &map, int32_t &failSize)
{
    MEDIA_INFO_LOG("OnMdirtyRecords enter, map: %{public}zu", map.size());
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnMdirtyRecords(map, failSize);
}

int32_t CloudMediaDataHandler::OnFdirtyRecords(const std::map<std::string, MDKRecordOperResult> &map, int32_t &failSize)
{
    MEDIA_INFO_LOG("OnFdirtyRecords enter, map: %{public}zu", map.size());
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnFdirtyRecords(map, failSize);
}

int32_t CloudMediaDataHandler::OnDeleteRecords(const std::map<std::string, MDKRecordOperResult> &map, int32_t &failSize)
{
    MEDIA_INFO_LOG("OnDeleteRecords enter, map: %{public}zu", map.size());
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnDeleteRecords(map, failSize);
}

int32_t CloudMediaDataHandler::OnCopyRecords(const std::map<std::string, MDKRecordOperResult> &map, int32_t &failSize)
{
    MEDIA_INFO_LOG("OnCopyRecords enter, map: %{public}zu", map.size());
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnCopyRecords(map, failSize);
}

int32_t CloudMediaDataHandler::OnFetchRecords(const std::vector<MDKRecord> &records,
    std::vector<CloudMetaData> &newData, std::vector<CloudMetaData> &fdirtyData,
    std::vector<std::string> &failedRecords, std::vector<int32_t> &stats)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnFetchRecords(records, newData, fdirtyData, failedRecords, stats);
}

int32_t CloudMediaDataHandler::OnDentryFileInsert(
    std::vector<MDKRecord> &records, std::vector<std::string> &failedRecords)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnDentryFileInsert(records, failedRecords);
}

int32_t CloudMediaDataHandler::GetRetryRecords(std::vector<std::string> &records)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->GetRetryRecords(records);
}

int32_t CloudMediaDataHandler::GetRetryRecords(std::unordered_map<std::string, CloudMetaData> &retryRecords)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_READ_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->GetRetryRecords(retryRecords);
}

int32_t CloudMediaDataHandler::OnStartSync()
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnStartSync();
}

int32_t CloudMediaDataHandler::OnCompleteSync()
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnCompleteSync();
}

int32_t CloudMediaDataHandler::OnCompletePull(const MediaOperateResult &optRet)
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnCompletePull(optRet);
}

int32_t CloudMediaDataHandler::OnCompletePush()
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnCompletePush();
}

int32_t CloudMediaDataHandler::OnCompleteCheck()
{
    // dataHandler_ 可被并发 SetTableName 重赋值，判空与解引用须在锁内
    CLOUD_SYNC_HANDLER_WRITE_LOCK;
    if (this->dataHandler_ == nullptr) {
        MEDIA_ERR_LOG("No data handler found! tableName: %{public}s", this->tableName_.c_str());
        return E_IPC_INVAL_ARG;
    }
    return this->dataHandler_->OnCompleteCheck();
}

// LCOV_EXCL_START
void CloudMediaDataHandler::SetCloudSpaceFull(bool isCloudSpaceFull)
{
    CLOUD_SYNC_HANDLER_READ_LOCK;
    CHECK_AND_RETURN_LOG(
        this->dataHandler_ != nullptr, "No data handler found! tableName: %{public}s", this->tableName_.c_str());
    this->dataHandler_->SetCloudSpaceFull(isCloudSpaceFull);
}
// LCOV_EXCL_STOP

// LCOV_EXCL_START
bool CloudMediaDataHandler::IsCloudSpaceFull()
{
    CLOUD_SYNC_HANDLER_READ_LOCK;
    CHECK_AND_RETURN_RET_LOG(
        this->dataHandler_ != nullptr, false, "No data handler found! tableName: %{public}s", this->tableName_.c_str());
    return this->dataHandler_->IsCloudSpaceFull();
}
// LCOV_EXCL_STOP
}  // namespace OHOS::Media::CloudSync