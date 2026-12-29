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
#define MLOG_TAG "DfxManager"

#include <sstream>
#include <chrono>
#include "dfx_manager.h"
#ifdef MEDIALIBRARY_CLOUD_SYNC_SERVICE_SUPPORT
#include "cloud_media_context.h"
#endif
#include "dfx_cloud_manager.h"
#include "dfx_utils.h"
#include "media_file_utils.h"
#include "media_file_uri.h"
#include "media_log.h"
#include "userfile_manager_types.h"
#include "medialibrary_bundle_manager.h"
#ifdef META_RECOVERY_SUPPORT
#include "medialibrary_meta_recovery.h"
#endif
#include "dfx_database_utils.h"
#include "dfx_deprecated_perm_usage.h"
#include "dfx_photo_error_processor.h"
#include "vision_aesthetics_score_column.h"
#include "parameters.h"
#include "photo_storage_operation.h"
#include "preferences.h"
#include "preferences_helper.h"
#include "hi_audit.h"
#include "medialibrary_errno.h"
#include "medialibrary_unistore_manager.h"
#include "result_set_utils.h"
#include "settings_data_manager.h"
#include "cloud_file_error.h"
#include "media_column.h"
#include "photo_album_column.h"
#include "medialibrary_rdbstore.h"
#include "net_connect_observer.h"
#include "net_conn_client.h"
#include "cloud_media_operation_code.h"
#include "media_map_const_utils.h"
#include "media_path_utils.h"

using namespace std;

namespace OHOS {
namespace Media {

shared_ptr<DfxManager> DfxManager::dfxManagerInstance_{nullptr};
mutex DfxManager::instanceLock_;

struct QueryParams {
    MediaType mediaType;
    PhotoPositionType positionType;
};

struct QueryLcdParams {
    std::vector<int32_t> thumbState;
    int32_t isFavorite;
};

shared_ptr<DfxManager> DfxManager::GetInstance()
{
    lock_guard<mutex> lockGuard(instanceLock_);
    if (dfxManagerInstance_ == nullptr) {
        dfxManagerInstance_ = make_shared<DfxManager>();
        if (dfxManagerInstance_ != nullptr) {
            dfxManagerInstance_->Init();
        }
    }
    return dfxManagerInstance_;
}

DfxManager::DfxManager() : isInitSuccess_(false),
    downloadMeta_(DOWNLOAD_META_LEN),
    uploadMeta_(UPLOAD_META_LEN),
    downloadThumb_(DOWNLOAD_THUMB_LEN),
    downloadLcd_(DOWNLOAD_LCD_LEN),
    uploadAlbum_(UPLOAD_ALBUM_LEN),
    downloadAlbum_(DOWNLOAD_ALBUM_LEN),
    updateDetails_(UPDATE_DETAILS_LEN),
    uploadMetaErr_(UPLOAD_META_ERR_LEN)
{
}

DfxManager::~DfxManager()
{
}

void DfxManager::Init()
{
    MEDIA_INFO_LOG("Init DfxManager");
    dfxCollector_ = make_shared<DfxCollector>();
    dfxAnalyzer_ = make_shared<DfxAnalyzer>();
    dfxReporter_ = make_shared<DfxReporter>();
    dfxWorker_ = DfxWorker::GetInstance();
    dfxWorker_->Init();
    isInitSuccess_ = true;
}

void DfxManager::HandleTimeOutOperation(std::string &bundleName, int32_t type, int32_t object, int32_t time)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxReporter_->ReportTimeOutOperation(bundleName, type, object, time);
}

void DfxManager::HandleControllerServiceError(uint32_t operationCode, int32_t errorCode)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxReporter_->ReportControllerService(operationCode, errorCode);
}

int32_t DfxManager::HandleHighMemoryThumbnail(std::string &path, int32_t mediaType, int32_t width,
    int32_t height)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return NOT_INIT;
    }
    string suffix = MediaFileUtils::GetExtensionFromPath(path);
    if (mediaType == MEDIA_TYPE_IMAGE) {
        return dfxReporter_->ReportHighMemoryImageThumbnail(path, suffix, width, height);
    } else {
        return dfxReporter_->ReportHighMemoryVideoThumbnail(path, suffix, width, height);
    }
}

void DfxManager::HandleThumbnailError(const std::string &path, int32_t method, int32_t errorCode)
{
    string safePath = DfxUtils::GetSafePath(path);
    MEDIA_ERR_LOG("Failed to %{public}d, path: %{public}s, err: %{public}d", method, safePath.c_str(), errorCode);
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxCollector_->CollectThumbnailError(safePath, method, errorCode);
}

void DfxManager::HandleThumbnailGeneration(const ThumbnailData::GenerateStats &stats)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxReporter_->ReportThumbnailGeneration(stats);
}

void DfxManager::HandleCommonBehavior(string bundleName, int32_t type)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxCollector_->AddCommonBahavior(bundleName, type);
}

static string GetDisplayName(const string &coverId, const std::map<std::string, std::string> &displayNames)
{
    auto it = std::find_if(displayNames.begin(), displayNames.end(),
        [&](const std::pair<std::string, std::string> &name) {
        return name.first == coverId;
    });
    string displayName = it == displayNames.end() ? "" : it->second;
    return DfxUtils::GetSafeDiaplayNameWhenChinese(displayName);
}

static int32_t GetMediaType(const string &coverId, const std::map<std::string, int32_t> &mediaTypes)
{
    auto it = std::find_if(mediaTypes.begin(), mediaTypes.end(),
        [&](const std::pair<std::string, int32_t> &mediaType) {
            return mediaType.first == coverId;
        });
    return it == mediaTypes.end() ? -1 : it->second;
}

static string GetAlbumName(const string &coverId, const DeleteBehaviorData &deleteBehaviorData)
{
    auto itIds = std::find_if(deleteBehaviorData.ownerAlbumIds.begin(), deleteBehaviorData.ownerAlbumIds.end(),
        [&](const std::pair<std::string, std::string> &ownerAlbumId) {
            return ownerAlbumId.first == coverId;
        });
    if (itIds == deleteBehaviorData.ownerAlbumIds.end()) {
        return "";
    }
    string albumId = itIds->second;
    auto it = std::find_if(deleteBehaviorData.albumNames.begin(), deleteBehaviorData.albumNames.end(),
        [&](const std::pair<std::string, std::string> &albumName) {
            return albumName.first == albumId;
        });
    string albumName = it == deleteBehaviorData.albumNames.end() ? "" : it->second;
    return DfxUtils::GetSafeAlbumNameWhenChinese(albumName);
}

static void LogDelete(DfxData *data)
{
    if (data == nullptr) {
        return;
    }
    auto *taskData = static_cast<DeleteBehaviorTask *>(data);
    string id = taskData->id_;
    int32_t type = taskData->type_;
    int32_t size = taskData->size_;
    std::shared_ptr<DfxReporter> dfxReporter = taskData->dfxReporter_;
    MEDIA_INFO_LOG("id: %{public}s, type: %{public}d, size: %{public}d", id.c_str(), type, size);

    std::vector<std::string> uris = taskData->uris_;
    if (!uris.empty()) {
        for (auto& uri: uris) {
            string::size_type pos = uri.find_last_of('/');
            if (pos == string::npos) {
                continue;
            }
            string halfUri = uri.substr(0, pos);
            string::size_type pathPos = halfUri.find_last_of('/');
            if (pathPos == string::npos) {
                continue;
            }
            string coverId = MediaFileUri::GetPhotoId(uri);
            string displayName = GetDisplayName(coverId, taskData->deleteBehaviorData_.displayNames);
            string albumName = GetAlbumName(coverId, taskData->deleteBehaviorData_);
            std::string mediaType =
                MediaMapConstUtils::MediaTypeToString(GetMediaType(coverId, taskData->deleteBehaviorData_.mediaTypes));
            AuditLog auditLog = { true, "USER BEHAVIOR", "DELETE", "io", 1, "running", "ok",
                id, type, size, halfUri.substr(pathPos + 1), displayName, albumName, mediaType };
            HiAudit::GetInstance().Write(auditLog);
            dfxReporter->ReportDeleteBehavior(id, type, halfUri.substr(pathPos + 1));
        }
    }
}

void DfxManager::HandleNoPermmison(int32_t type, int32_t object, int32_t error)
{
    MEDIA_INFO_LOG("permission deny: {%{public}d, %{public}d, %{public}d}", type, object, error);
}

void DfxManager::HandleDeleteBehavior(int32_t type, int32_t size, std::vector<std::string> &uris, string bundleName,
    const DeleteBehaviorData &deleteBehaviorData)
{
    if (bundleName == "") {
        bundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    }
    dfxCollector_->CollectDeleteBehavior(bundleName, type, size);
    if (dfxWorker_ == nullptr) {
        MEDIA_ERR_LOG("Can not get dfxWork_");
        return;
    }
    string id = bundleName == "" ? to_string(IPCSkeleton::GetCallingAppUid()) : bundleName;
    auto *taskData = new (nothrow) DeleteBehaviorTask(id, type, size, uris, dfxReporter_, deleteBehaviorData);
    if (taskData == nullptr) {
        MEDIA_ERR_LOG("Failed to new taskData");
        return;
    }
    auto deleteBehaviorTask = make_shared<DfxTask>(LogDelete, taskData);
    if (deleteBehaviorTask == nullptr) {
        MEDIA_ERR_LOG("Failed to create async task for deleteBehaviorTask.");
        return;
    }
    dfxWorker_->AddTask(deleteBehaviorTask);
}

void DfxManager::HandleInvalidKey(std::string& bundleName, std::string& sql)
{
    if (bundleName.empty() || sql.empty()) {
        return;
    }
    dfxCollector_->CollectInvalidKey(bundleName, sql);
}

void DfxManager::HandleInvalidPrivateOpen(std::string& bundleName, std::string& operation)
{
    if (bundleName.empty() || operation.empty()) {
        return;
    }
    dfxCollector_->CollectInvalidPrivateOpen(bundleName, operation);
}

void DfxManager::HandleSpecialOpen(std::string& bundleName, std::string& operation)
{
    if (bundleName.empty() || operation.empty()) {
        return;
    }
    dfxCollector_->CollectSpecialOpen(bundleName, operation);
}

const std::string SQL_BATCH_DOWNLOAD_INFO_COUNT = "\
    SELECT \
        COUNT(CASE WHEN download_status = 0 THEN 1 END) AS WAITING_COUNT, \
        COUNT(CASE WHEN download_status = 1 THEN 1 END) AS DOWNLOADING_COUNT, \
        COUNT(CASE WHEN download_status = 2 THEN 1 END) AS PAUSE_COUNT, \
        COUNT(CASE WHEN download_status = 3 THEN 1 END) AS FAILED_COUNT, \
        COUNT(CASE WHEN download_status = 4 THEN 1 END) AS SUCC_COUNT, \
        COUNT(CASE WHEN download_status = 5 THEN 1 END) AS AUTO_PAUSE_COUNT, \
        SUM(CASE WHEN download_status = 4 THEN size ELSE 0 END) AS SUCC_TOTAL_SIZE, \
        SUM(CASE WHEN download_status = 4 THEN (finish_time - add_time) ELSE 0 END) AS SUCC_TOTAL_TIME \
    FROM download_resources_task_records;";

static void AddDownloadTaskInfo(PhotoStatistics &stats)
{
    std::shared_ptr<MediaLibraryRdbStore> rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "rdbStore is nullptr");
    std::vector<NativeRdb::ValueObject> params = {};
    auto resultSet = rdbStore->QuerySql(SQL_BATCH_DOWNLOAD_INFO_COUNT, params);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "resultSet is nullptr");

    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        stats.tasksWaitingCount = GetInt32Val("WAITING_COUNT", resultSet);
        stats.tasksDownloadingCount = GetInt32Val("DOWNLOADING_COUNT", resultSet);
        stats.tasksPauseCount = GetInt32Val("PAUSE_COUNT", resultSet);
        stats.tasksFailedCount = GetInt32Val("FAILED_COUNT", resultSet);
        stats.tasksSuccessCount = GetInt32Val("SUCC_COUNT", resultSet);
        stats.tasksAutoPauseCount = GetInt32Val("AUTO_PAUSE_COUNT", resultSet);
        stats.tasksSuccessTotalSize = GetInt64Val("SUCC_TOTAL_SIZE", resultSet);
        stats.tasksSuccessTotalTime = GetInt64Val("SUCC_TOTAL_TIME", resultSet);
    };
    resultSet->Close();
}

const std::string SQL_ALBUM_UPLOAD_STATISTICS = "\
    SELECT \
        COUNT(CASE WHEN album_type = 2048 THEN 1 END) AS SOURCE_ALBUM_COUNT, \
        COUNT(CASE WHEN album_type = 0 THEN 1 END) AS USER_ALBUM_COUNT, \
        COUNT(CASE WHEN album_type = 2048 AND upload_status = 1 THEN 1 END) AS UPLOAD_SOURCE_ALBUM_COUNT, \
        COUNT(CASE WHEN album_type = 0 AND upload_status = 1 THEN 1 END) AS UPLOAD_USER_ALBUM_COUNT, \
        COUNT(CASE WHEN album_subtype = 2050 THEN 1 END) AS FILEMANAGER_ALBUM_COUNT, \
        COUNT(CASE WHEN album_subtype = 2050 AND upload_status = 1 THEN 1 END) AS UPLOAD_FILEMANAGER_ALBUM_COUNT \
    FROM PhotoAlbum;";

const std::string SQL_NOT_UPLOAD_ASSET_COUNT = "\
    WITH NOT_UPLOAD_ALBUM AS ( \
        SELECT album_id \
        FROM PhotoAlbum \
        WHERE album_type IN (0, 2048) AND \
            upload_status = 0 \
    ) \
    SELECT \
        COUNT(CASE WHEN dirty = 1 THEN 1 END) AS NOT_UPLOAD_ASSET_COUNT \
    FROM Photos \
    WHERE owner_album_id IN (SELECT album_id FROM NOT_UPLOAD_ALBUM);";

static void QueryAlbumCountByUpload(PhotoStatistics &stats)
{
    std::shared_ptr<MediaLibraryRdbStore> rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "QueryAlbumCountByUpload rdbStore is nullptr");
    std::vector<NativeRdb::ValueObject> params = {};
    auto resultSet = rdbStore->QuerySql(SQL_ALBUM_UPLOAD_STATISTICS, params);
    CHECK_AND_RETURN_WARN_LOG(resultSet != nullptr, "resultSet is nullptr");
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        stats.sourceAlbumCount = GetInt32Val("SOURCE_ALBUM_COUNT", resultSet);
        stats.userAlbumCount = GetInt32Val("USER_ALBUM_COUNT", resultSet);
        stats.uploadSourceAlbumCount = GetInt32Val("UPLOAD_SOURCE_ALBUM_COUNT", resultSet);
        stats.uploadUserAlbumCount = GetInt32Val("UPLOAD_USER_ALBUM_COUNT", resultSet);
        stats.fileManagerAlbumCount = GetInt32Val("FILEMANAGER_ALBUM_COUNT", resultSet);
        stats.uploadFileManagerAlbumCount = GetInt32Val("UPLOAD_FILEMANAGER_ALBUM_COUNT", resultSet);
    }
    resultSet->Close();
}

static void QueryAssetCountByUpload(PhotoStatistics &stats)
{
    std::shared_ptr<MediaLibraryRdbStore> rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "QueryAssetCountByUpload rdbStore is nullptr");
    std::vector<NativeRdb::ValueObject> params = {};
    auto resultSet = rdbStore->QuerySql(SQL_NOT_UPLOAD_ASSET_COUNT, params);
    CHECK_AND_RETURN_WARN_LOG(resultSet != nullptr, "resultSet is nullptr");
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        stats.notUploadAssetCount = GetInt32Val("NOT_UPLOAD_ASSET_COUNT", resultSet);
        stats.fileManagerAlbumCount = GetInt32Val("FILEMANAGER_ALBUM_COUNT", resultSet);
        stats.uploadFileManagerAlbumCount = GetInt32Val("UPLOAD_FILEMANAGER_ALBUM_COUNT", resultSet);
    }
    resultSet->Close();
}

static void QueryAlbumAndAssetCountByUpload(PhotoStatistics &stats)
{
    QueryAlbumCountByUpload(stats);
    QueryAssetCountByUpload(stats);
}

static void AddPhotoStats(PhotoStatistics &stats)
{
    const std::vector<QueryParams> queryParamsList = {
        {MediaType::MEDIA_TYPE_IMAGE, PhotoPositionType::LOCAL},
        {MediaType::MEDIA_TYPE_VIDEO, PhotoPositionType::LOCAL},
        {MediaType::MEDIA_TYPE_IMAGE, PhotoPositionType::CLOUD},
        {MediaType::MEDIA_TYPE_VIDEO, PhotoPositionType::CLOUD},
        {MediaType::MEDIA_TYPE_IMAGE, PhotoPositionType::LOCAL_AND_CLOUD},
        {MediaType::MEDIA_TYPE_VIDEO, PhotoPositionType::LOCAL_AND_CLOUD}
    };

    int32_t* countPtrs[] = {
        &stats.localImageCount,
        &stats.localVideoCount,
        &stats.cloudImageCount,
        &stats.cloudVideoCount,
        &stats.sharedImageCount,
        &stats.sharedVideoCount
    };

    for (size_t i = 0; i < queryParamsList.size(); i++) {
        const auto& params = queryParamsList[i];
        *countPtrs[i] = DfxDatabaseUtils::QueryFromPhotos(params.mediaType, static_cast<int32_t>(params.positionType));
    }
}

static void AddSouthDeviceType(PhotoStatistics &stats)
{
    stats.southDeviceType = static_cast<int32_t>(SettingsDataManager::GetPhotosSyncSwitchStatus());
}

static void AddFileManagerPhotoStats(PhotoStatistics &stats)
{
    const std::vector<QueryParams> queryParamsList = {
    {MediaType::MEDIA_TYPE_IMAGE, PhotoPositionType::LOCAL},
    {MediaType::MEDIA_TYPE_VIDEO, PhotoPositionType::LOCAL},
    {MediaType::MEDIA_TYPE_IMAGE, PhotoPositionType::CLOUD},
    {MediaType::MEDIA_TYPE_VIDEO, PhotoPositionType::CLOUD},
    {MediaType::MEDIA_TYPE_IMAGE, PhotoPositionType::LOCAL_AND_CLOUD},
    {MediaType::MEDIA_TYPE_VIDEO, PhotoPositionType::LOCAL_AND_CLOUD}
    };

    int32_t* countPtrs[] = {
    &stats.fileManagerLocalImageCount,
    &stats.fileManagerLocalVideoCount,
    &stats.fileManagerCloudImageCount,
    &stats.fileManagerCloudVideoCount,
    &stats.fileManagerSharedImageCount,
    &stats.fileManagerSharedVideoCount
    };

    for (size_t i = 0; i < queryParamsList.size(); i++) {
    const auto& params = queryParamsList[i];
    *countPtrs[i] = DfxDatabaseUtils::QueryFileManagerFromPhotos(params.mediaType,
    static_cast<int32_t>(params.positionType));
    }
}

static void HandlePhotoInfo(std::shared_ptr<DfxReporter>& dfxReporter)
{
    PhotoStatistics stats = {};
    AddPhotoStats(stats);
    AddFileManagerPhotoStats(stats);
    AddDownloadTaskInfo(stats);
    AddSouthDeviceType(stats);
    QueryAlbumAndAssetCountByUpload(stats);
    MEDIA_INFO_LOG("localImageCount: %{public}d, localVideoCount: %{public}d, "
                   "cloudImageCount: %{public}d, cloudVideoCount: %{public}d, "
                   "sharedImageCount: %{public}d, sharedVideoCount: %{public}d, "
                   "DownloadTasksWaitingCount: %{public}d, DownloadTasksDownloadingCount: %{public}d, "
                   "DownloadTasksPauseCount: %{public}d, DownloadTasksFailedCount: %{public}d, "
                   "DownloadTasksSuccessCount: %{public}d, DownloadTasksAutoPauseCount: %{public}d, "
                   "DownloadTasksSuccessTotalSize: %{public}" PRId64 " bytes, "
                   "DownloadTasksSuccessTotalTime: %{public}" PRId64 " seconds, "
                   "fileManagerLocalImageCount: %{public}d, fileManagerLocalVideoCount: %{public}d, "
                   "fileManagerCloudImageCount: %{public}d, fileManagerCloudVideoCount: %{public}d, "
                   "fileManagerSharedImageCount: %{public}d, fileManagerSharedVideoCount: %{public}d, "
                   "fileManagerAlbumCount: %{public}d, uploadFileManagerAlbumCount: %{public}d, ",
                   stats.localImageCount, stats.localVideoCount,
                   stats.cloudImageCount, stats.cloudVideoCount,
                   stats.sharedImageCount, stats.sharedVideoCount,
                   stats.tasksWaitingCount, stats.tasksDownloadingCount,
                   stats.tasksPauseCount, stats.tasksFailedCount,
                   stats.tasksSuccessCount, stats.tasksAutoPauseCount,
                   stats.tasksSuccessTotalSize, stats.tasksSuccessTotalTime,
                   stats.fileManagerLocalImageCount, stats.fileManagerLocalVideoCount,
                   stats.fileManagerCloudImageCount, stats.fileManagerCloudVideoCount,
                   stats.fileManagerSharedImageCount, stats.fileManagerSharedVideoCount,
                   stats.fileManagerAlbumCount, stats.uploadFileManagerAlbumCount
                   );
    dfxReporter->ReportPhotoInfo(stats);
}

static void HandleAlbumInfoBySubtype(std::shared_ptr<DfxReporter> &dfxReporter, int32_t albumSubType)
{
    AlbumInfo albumInfo = DfxDatabaseUtils::QueryAlbumInfoBySubtype(albumSubType);
    string albumName = ALBUM_MAP.at(albumSubType);
    MEDIA_INFO_LOG("album %{public}s: {count:%{public}d, imageCount:%{public}d, videoCount:%{public}d, \
        isLocal:%{public}d}", albumName.c_str(), albumInfo.count, albumInfo.imageCount, albumInfo.videoCount,
        albumInfo.isLocal);
    dfxReporter->ReportAlbumInfo(albumName.c_str(), albumInfo.imageCount, albumInfo.videoCount, albumInfo.isLocal);
}

static void HandleAlbumInfoByUploadStatus(std::shared_ptr<DfxReporter> &dfxReporter, const bool uploadStatus)
{
    vector<string> albumNames = DfxDatabaseUtils::QueryAlbumNamesByUploadStatus(static_cast<int32_t>(uploadStatus));
    for (const auto& albumName : albumNames) {
        MEDIA_INFO_LOG("albumNames: %{public}s, uploadStatus: %{public}d", albumName.c_str(), uploadStatus);
        dfxReporter->ReportAlbumInfo(albumName.c_str(), 0, 0, uploadStatus);
    }
}

static void HandleSmartAlbumInfo(std::shared_ptr<DfxReporter> &dfxReporter)
{
    // Portrait album
    DfxPortraitAlbumInfo portraitInfo;
    DfxDatabaseUtils::QueryPortraitAlbumInfo(portraitInfo);
    std::string portraitDetail = "visible:" + std::to_string(portraitInfo.visibleCount) +
        ",hidden:" + std::to_string(portraitInfo.hiddenCount) +
        ",named:" + std::to_string(portraitInfo.namedCount) +
        ",unnamed:" + std::to_string(portraitInfo.unnamedCount) +
        ",top10:" + portraitInfo.top10List;
    dfxReporter->ReportAlbumInfo("PORTRAIT", 0, 0, false, portraitDetail);

    // Group photo album
    DfxGroupPhotoAlbumInfo groupPhotoInfo;
    DfxDatabaseUtils::QueryGroupPhotoAlbumInfo(groupPhotoInfo);
    std::string groupPhotoDetail = "total:" + std::to_string(groupPhotoInfo.totalCount) +
        ",top10:" + groupPhotoInfo.top10List;
    dfxReporter->ReportAlbumInfo("GROUP_PHOTO", 0, 0, false, groupPhotoDetail);

    // Classify album
    DfxClassifyAlbumInfo classifyInfo;
    DfxDatabaseUtils::QueryClassifyAlbumInfo(classifyInfo);
    std::string classifyDetail = "total:" + std::to_string(classifyInfo.totalCount) +
        ",top10:" + classifyInfo.top10List;
    dfxReporter->ReportAlbumInfo("CLASSIFY", 0, 0, false, classifyDetail);

    // City album
    DfxCityAlbumInfo cityInfo;
    DfxDatabaseUtils::QueryCityAlbumInfo(cityInfo);
    std::string cityDetail = "total:" + std::to_string(cityInfo.totalCount) +
        ",top10:" + cityInfo.top10List;
    dfxReporter->ReportAlbumInfo("GEOGRAPHY_CITY", 0, 0, false, cityDetail);

    // Geography photo
    DfxGeographyPhotoInfo geoInfo;
    DfxDatabaseUtils::QueryGeographyPhotoInfo(geoInfo);
    std::string geoDetail = "location:" + std::to_string(geoInfo.locationPhotoCount) +
        ",local:" + std::to_string(geoInfo.localCount) +
        ",cloud:" + std::to_string(geoInfo.cloudCount);
    dfxReporter->ReportAlbumInfo("GEOGRAPHY_LOCATION", 0, 0, false, geoDetail);

    // Highlight album
    DfxHighlightAlbumInfo highlightInfo;
    DfxDatabaseUtils::QueryHighlightAlbumInfo(highlightInfo);
    std::string highlightDetail = "visible:" + std::to_string(highlightInfo.visibleCount) +
        ",hidden:" + std::to_string(highlightInfo.hiddenCount) +
        ",top10:" + highlightInfo.top10List;
    dfxReporter->ReportAlbumInfo("HIGHLIGHT", 0, 0, false, highlightDetail);

    // Shooting mode album
    DfxShootingModeAlbumInfo shootingModeInfo;
    DfxDatabaseUtils::QueryShootingModeAlbumInfo(shootingModeInfo);
    std::string shootingModeDetail = "total:" + std::to_string(shootingModeInfo.totalCount) +
        ",top10:" + shootingModeInfo.top10List;
    dfxReporter->ReportAlbumInfo("SHOOTING_MODE", 0, 0, false, shootingModeDetail);

    // Orphan analysis album count
    int32_t orphanCount = DfxDatabaseUtils::QueryOrphanAnalysisAlbumCount();
    std::string orphanDetail = "orphan:" + std::to_string(orphanCount);
    dfxReporter->ReportAlbumInfo("ORPHAN_ANALYSIS", 0, 0, false, orphanDetail);
}

static void HandleAlbumInfo(std::shared_ptr<DfxReporter> &dfxReporter)
{
    HandleAlbumInfoBySubtype(dfxReporter, static_cast<int32_t>(PhotoAlbumSubType::IMAGE));
    HandleAlbumInfoBySubtype(dfxReporter, static_cast<int32_t>(PhotoAlbumSubType::VIDEO));
    HandleAlbumInfoBySubtype(dfxReporter, static_cast<int32_t>(PhotoAlbumSubType::FAVORITE));
    HandleAlbumInfoBySubtype(dfxReporter, static_cast<int32_t>(PhotoAlbumSubType::HIDDEN));
    HandleAlbumInfoBySubtype(dfxReporter, static_cast<int32_t>(PhotoAlbumSubType::TRASH));
    HandleAlbumInfoByUploadStatus(dfxReporter, false);
    HandleAlbumInfoByUploadStatus(dfxReporter, true);
    HandleSmartAlbumInfo(dfxReporter);
}

static void HandleDirtyCloudPhoto(std::shared_ptr<DfxReporter> &dfxReporter)
{
    vector<PhotoInfo> photoInfoList = DfxDatabaseUtils::QueryDirtyCloudPhoto();
    if (photoInfoList.empty()) {
        return;
    }
    for (auto& photoInfo: photoInfoList) {
        dfxReporter->ReportDirtyCloudPhoto(photoInfo.data, photoInfo.dirty, photoInfo.cloudVersion);
    }
}

static void HandleLocalVersion(std::shared_ptr<DfxReporter> &dfxReporter)
{
    int32_t dbVersion = DfxDatabaseUtils::QueryDbVersion();
    dfxReporter->ReportCommonVersion(dbVersion);
    int32_t aestheticsVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_aesthetics_score",
        "aesthetics_version");
    dfxReporter->ReportAnalysisVersion("aesthetics_score", aestheticsVersion);
    int32_t compositionVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_composition",
        "composition_version");
    dfxReporter->ReportAnalysisVersion("composition", compositionVersion);
    int32_t headVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_head", "head_version");
    dfxReporter->ReportAnalysisVersion("head", headVersion);
    int32_t imageFaceVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_image_face", "features_version");
    dfxReporter->ReportAnalysisVersion("image_face", imageFaceVersion);
    int32_t labelVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_label", "label_version");
    dfxReporter->ReportAnalysisVersion("label", labelVersion);
    int32_t objectVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_object", "object_version");
    dfxReporter->ReportAnalysisVersion("object", objectVersion);
    int32_t ocrVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_ocr", "ocr_version");
    dfxReporter->ReportAnalysisVersion("ocr", ocrVersion);
    int32_t poseVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_pose", "pose_version");
    dfxReporter->ReportAnalysisVersion("pose", poseVersion);
    int32_t recommendationVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_recommendation",
        "recommendation_version");
    dfxReporter->ReportAnalysisVersion("recommendation", recommendationVersion);
    int32_t saliencyDetectVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_saliency_detect",
        "saliency_version");
    dfxReporter->ReportAnalysisVersion("saliency_detect", saliencyDetectVersion);
    int32_t segmentationVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_segmentation",
        "segmentation_version");
    dfxReporter->ReportAnalysisVersion("segmentation", segmentationVersion);
    int32_t videoLabelVersion = DfxDatabaseUtils::QueryAnalysisVersion("tab_analysis_video_label", "algo_version");
    dfxReporter->ReportAnalysisVersion("video_label", videoLabelVersion);
}

void HandleAstcInfo(std::shared_ptr<DfxReporter>& dfxReporter)
{
    LcdAndAstcCount count = {};
    count.localAstcCount = DfxDatabaseUtils::QueryASTCThumb(true);
    count.cloudAstcCount = DfxDatabaseUtils::QueryASTCThumb(false);
    count.localLcdCount = DfxDatabaseUtils::QueryLCDThumb(true);
    count.cloudLcdCount = DfxDatabaseUtils::QueryLCDThumb(false);

    MEDIA_INFO_LOG("localLcdCount: %{public}d, localAstcCount: %{public}d, "
                   "cloudLcdCount: %{public}d, cloudAstcCount: %{public}d",
                   count.localLcdCount, count.localAstcCount,
                   count.cloudLcdCount, count.cloudAstcCount);

    dfxReporter->ReportAstcInfo(count);
}

static void HandleStatistic(DfxData *data)
{
    if (data == nullptr) {
        return;
    }
    auto *taskData = static_cast<StatisticData *>(data);
    std::shared_ptr<DfxReporter> dfxReporter = taskData->dfxReporter_;
    HandlePhotoInfo(dfxReporter);
    HandleAlbumInfo(dfxReporter);
    HandleDirtyCloudPhoto(dfxReporter);
    HandleLocalVersion(dfxReporter);
    HandleAstcInfo(dfxReporter);
#ifdef META_RECOVERY_SUPPORT
    MediaLibraryMetaRecovery::GetInstance().RecoveryStatistic();
#endif
    DfxDeprecatedPermUsage::Statistics();
}

static void HandleCheckTwoDayTask(DfxData *data)
{
    CHECK_AND_RETURN_LOG(data != nullptr, "Failed to get data for Handle Check Two Day Task!");
    auto *taskData = static_cast<StatisticData *>(data);
    std::shared_ptr<DfxReporter> dfxReporter = taskData->dfxReporter_;
    CHECK_AND_RETURN_LOG(dfxReporter != nullptr, "Failed to get dfxReporter for Handle Check Two Day Task!");

    auto dfxManager = DfxManager::GetInstance();
    CHECK_AND_RETURN_LOG(dfxManager != nullptr, "Failed to get dfxManager");
    dfxManager->CheckPhotoError(dfxReporter);
}

void DfxManager::HandleHalfDayMissions()
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return;
    }
    int64_t lastReportTime = prefs->GetLong(LAST_HALF_DAY_REPORT_TIME, 0);
    if (MediaFileUtils::UTCTimeSeconds() - lastReportTime > HALF_DAY && dfxWorker_ != nullptr) {
        MEDIA_INFO_LOG("start handle statistic behavior");
        auto *taskData = new (nothrow) StatisticData(dfxReporter_);
        if (taskData == nullptr) {
            MEDIA_ERR_LOG("Failed to alloc async data for Handle Half Day Missions!");
            return;
        }
        auto statisticTask = make_shared<DfxTask>(HandleStatistic, taskData);
        if (statisticTask == nullptr) {
            MEDIA_ERR_LOG("Failed to create statistic task.");
            return;
        }
        dfxWorker_->AddTask(statisticTask);
        int64_t time = MediaFileUtils::UTCTimeSeconds();
        prefs->PutLong(LAST_HALF_DAY_REPORT_TIME, time);
        prefs->FlushSync();
    }
}

void DfxManager::HandleTwoDayMissions()
{
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return;
    }
    int64_t lastReportTime = prefs->GetLong(LAST_TWO_DAY_REPORT_TIME, 0);
    if (MediaFileUtils::UTCTimeSeconds() - lastReportTime > TWO_DAY && dfxWorker_ != nullptr) {
        MEDIA_INFO_LOG("start handle statistic behavior");
        auto *taskData = new (nothrow) StatisticData(dfxReporter_);
        CHECK_AND_RETURN_LOG(taskData != nullptr, "Failed to alloc async data for Handle Two Day Missions!");
        auto twoDayTask = make_shared<DfxTask>(HandleCheckTwoDayTask, taskData);
        if (twoDayTask == nullptr) {
            MEDIA_ERR_LOG("Failed to create dfx task.");
            delete taskData;
            return;
        }
        dfxWorker_->AddTask(twoDayTask);
        int64_t time = MediaFileUtils::UTCTimeSeconds();
        prefs->PutLong(LAST_TWO_DAY_REPORT_TIME, time);
        prefs->FlushSync();
    }
}

void DfxManager::IsDirectoryExist(const string& dirName)
{
    struct stat statInfo {};
    if (stat(dirName.c_str(), &statInfo) == E_SUCCESS) {
        if (statInfo.st_mode & S_IFDIR) {
            return;
        }
        MEDIA_ERR_LOG("Not Is DIR, errno is %{public}d", errno);
        return;
    }
    MEDIA_ERR_LOG("Directory Not Exist, errno is %{public}d", errno);
    return;
}

void DfxManager::CheckStatus()
{
    const std::string CLOUD_FILE_PATH = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES);
    IsDirectoryExist(CLOUD_FILE_PATH);
}

void DfxManager::HandleFiveMinuteTask()
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    std::unordered_map<string, CommonBehavior> commonBehavior = dfxCollector_->GetCommonBehavior();
    dfxAnalyzer_->FlushCommonBehavior(commonBehavior);
    HandleDeleteBehaviors();
    std::unordered_map<std::string, ThumbnailErrorInfo> result = dfxCollector_->GetThumbnailError();
    dfxAnalyzer_->FlushThumbnail(result);
    AdaptationToMovingPhotoInfo adaptationInfo = dfxCollector_->GetAdaptationToMovingPhotoInfo();
    dfxAnalyzer_->FlushAdaptationToMovingPhoto(adaptationInfo);
    CinematicVideoInfo cinematicVideoInfo = dfxCollector_->GetCinematicVideoInfo();
    dfxAnalyzer_->FlushCinematicVideoInfo(cinematicVideoInfo);
    CheckStatus();
}

void DfxManager::HandleDeleteBehaviors()
{
    std::unordered_map<string, int32_t> deleteAssetToTrash;
    dfxCollector_->GetDeleteBehavior(deleteAssetToTrash, DfxType::TRASH_PHOTO);
    dfxAnalyzer_->FlushDeleteBehavior(deleteAssetToTrash, DfxType::TRASH_PHOTO);
    std::unordered_map<string, int32_t> deleteAssetFromDisk;
    dfxCollector_->GetDeleteBehavior(deleteAssetFromDisk, DfxType::ALBUM_DELETE_ASSETS);
    dfxAnalyzer_->FlushDeleteBehavior(deleteAssetFromDisk, DfxType::ALBUM_DELETE_ASSETS);
    std::unordered_map<string, int32_t> removeAssets;
    dfxCollector_->GetDeleteBehavior(removeAssets, DfxType::ALBUM_REMOVE_PHOTOS);
    dfxAnalyzer_->FlushDeleteBehavior(removeAssets, DfxType::ALBUM_REMOVE_PHOTOS);

    std::unordered_map<string, string> invalidKeyMap;
    dfxCollector_->GetInvalidMap(invalidKeyMap, DfxType::INVALID_KEY);
    dfxAnalyzer_->FlushInvalidMap(invalidKeyMap, DfxType::INVALID_KEY);
    std::unordered_map<string, string> invalidPrivateOpenMap;
    dfxCollector_->GetInvalidMap(invalidPrivateOpenMap, DfxType::INVALID_PRIVATE_OPEN);
    dfxAnalyzer_->FlushInvalidMap(invalidPrivateOpenMap, DfxType::INVALID_PRIVATE_OPEN);
    std::unordered_map<string, string> specialOpenMap;
    dfxCollector_->GetInvalidMap(specialOpenMap, DfxType::SPECIAL_OPEN);
    dfxAnalyzer_->FlushInvalidMap(specialOpenMap, DfxType::SPECIAL_OPEN);
}

int64_t DfxManager::HandleMiddleReport()
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return MediaFileUtils::UTCTimeSeconds();
    }
    dfxReporter_->ReportCommonBehavior();
    dfxReporter_->ReportDeleteStatistic();
    dfxReporter_->ReportInvalidBehavior();
    return MediaFileUtils::UTCTimeSeconds();
}

int64_t DfxManager::HandleOneDayReport()
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return MediaFileUtils::UTCTimeSeconds();
    }
    dfxReporter_->ReportThumbnailError();
    dfxReporter_->ReportAdaptationToMovingPhoto();
    dfxReporter_->ReportPhotoRecordInfo();
    dfxReporter_->ReportOperationRecordInfo();
    dfxReporter_->ReportCinematicVideo();
    dfxReporter_->ReportAlibHeifDuplicate();
    dfxReporter_->ReportMediaLibCompatConfig();
    dfxReporter_->ReportReadLcd(static_cast<int32_t>(SouthDeviceType::SOUTH_DEVICE_NULL));
    dfxReporter_->ReportReadLcd(static_cast<int32_t>(SouthDeviceType::SOUTH_DEVICE_CLOUD));
    dfxReporter_->ReportReadLcd(static_cast<int32_t>(SouthDeviceType::SOUTH_DEVICE_HDC));
    dfxReporter_->ReportVisitLcd(static_cast<int32_t>(SouthDeviceType::SOUTH_DEVICE_VISIT));
    return MediaFileUtils::UTCTimeSeconds();
}

void DfxManager::HandleAdaptationToMovingPhoto(const string &appName, bool adapted)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxCollector_->CollectAdaptationToMovingPhotoInfo(appName, adapted);
}

static bool QueryCinematicVideoStatus(const string &fileId, MultiStagesCaptureVideoStatus &photoStatus)
{
    NativeRdb::RdbPredicates rdbPredicates(PhotoColumn::PHOTOS_TABLE);
    rdbPredicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    vector<string> columns { PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::PHOTO_QUALITY };
    shared_ptr<NativeRdb::ResultSet> resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicates, columns);

    if (resultSet == nullptr || resultSet->GoToFirstRow() != E_OK) {
        MEDIA_ERR_LOG("query resultSet is nullptr");
        return false;
    }

    int32_t columnIndexSubtype = -1;
    resultSet->GetColumnIndex(PhotoColumn::PHOTO_SUBTYPE, columnIndexSubtype);
    int32_t currentSubtype = 0;
    resultSet->GetInt(columnIndexSubtype, currentSubtype);
    if (currentSubtype != static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO) &&
        currentSubtype != static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO_V2)) {
        MEDIA_INFO_LOG("Current photo is not cinematic video");
        return false;
    }

    int32_t columnIndexQuality = -1;
    resultSet->GetColumnIndex(PhotoColumn::PHOTO_QUALITY, columnIndexQuality);
    int32_t currentPhotoQuality = 0;
    resultSet->GetInt(columnIndexQuality, currentPhotoQuality);
    photoStatus = currentPhotoQuality ? MultiStagesCaptureVideoStatus::LOW_QUALITY :
        MultiStagesCaptureVideoStatus::HIGH_QUALITY;
    return true;
}

void DfxManager::HandleCinematicVideoAccessTimes(bool isByUri, bool isHighQualityRequest, const std::string &fileId)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }

    if (!fileId.empty()) {
        MultiStagesCaptureVideoStatus photoStatus = MultiStagesCaptureVideoStatus::LOW_QUALITY;
        CHECK_AND_RETURN_INFO_LOG(QueryCinematicVideoStatus(fileId, photoStatus),
            "QueryCinematicVideoStatus failed");
        isHighQualityRequest = photoStatus == MultiStagesCaptureVideoStatus::HIGH_QUALITY ?
            true : false;
    }
    dfxCollector_->CollectCinematicVideoAccessTimes(isByUri, isHighQualityRequest);
}

void DfxManager::HandleCinematicVideoAddStartTime(const CinematicWaitType waitType, const string &videoId)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxCollector_->CollectCinematicVideoAddStartTime(waitType, videoId);
}

void DfxManager::HandleCinematicVideoAddEndTime(const CinematicWaitType waitType, const string &videoId)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxCollector_->CollectCinematicVideoAddEndTime(waitType, videoId);
}

void DfxManager::HandleCinematicVideoMultistageResult(bool multistageResult)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxCollector_->CollectCinematicVideoMultistageResult(multistageResult);
}

static void GetPhotoAndPhotoExtSizesNoCache(QuerySizeAndResolution &queryInfo)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "RdbStore is null");

    PhotoStorageOperation photoStorageOperation;
    int64_t cacheSize = photoStorageOperation.GetCacheSize();
    int64_t highlightSize = photoStorageOperation.GetHighlightSizeFromPreferences();

    TotalThumbnailSizeResult totalThumbnailSizeResult = {};
    photoStorageOperation.GetTotalThumbnailSize(rdbStore, totalThumbnailSizeResult);

    TotalEditdataSizeResult totalEditdataSizeRusult = {};
    photoStorageOperation.GetTotalEditdataSize(rdbStore, totalEditdataSizeRusult);

    int64_t totalExtSize = cacheSize + highlightSize + totalThumbnailSizeResult.totalThumbnailSize +
        totalEditdataSizeRusult.totalEditdataSize;
    LocalPhotoSizeResult localPhotoSizeResult = {};
    photoStorageOperation.GetLocalPhotoSize(rdbStore, localPhotoSizeResult);

    int64_t totalSize = localPhotoSizeResult.localImageSize + localPhotoSizeResult.localVideoSize + totalExtSize;

    queryInfo.cacheRomSize = std::to_string(cacheSize);
    queryInfo.highlightRomSize = std::to_string(highlightSize);
    queryInfo.ThumbnailRomSize = std::to_string(totalThumbnailSizeResult.totalThumbnailSize);
    queryInfo.EditdataRomSize = std::to_string(totalEditdataSizeRusult.totalEditdataSize);
    queryInfo.localImageRomSize = std::to_string(localPhotoSizeResult.localImageSize);
    queryInfo.localVideoRomSize = std::to_string(localPhotoSizeResult.localVideoSize);
    queryInfo.totalSize = std::to_string(totalSize);
    queryInfo.thumbDirRomSize = std::to_string(photoStorageOperation.GetThumbDirSize());
    queryInfo.editDataDirRomSize = std::to_string(photoStorageOperation.GetEditDataDirSize());
    queryInfo.kvdbDirRomSize = std::to_string(photoStorageOperation.GetKVDBDirSize());
    queryInfo.dentryRomSize = std::to_string(photoStorageOperation.GetDentrySize());
    MEDIA_INFO_LOG("localImageRomSize: %{public}s, localVideoRomSize: %{public}s, totalThumbnailSize: %{public}s, "
                   "totalEditdataSize: %{public}s, cacheSize: %{public}s, highlightSize: %{public}s, "
                   "totalSize: %{public}s, thumbDirRomSize: %{public}s, editDataDirRomSize: %{public}s, "
                   "kvdbDirRomSize: %{public}s, dentryRomSize: %{public}s",
                   queryInfo.localImageRomSize.c_str(), queryInfo.localVideoRomSize.c_str(),
                   queryInfo.ThumbnailRomSize.c_str(), queryInfo.EditdataRomSize.c_str(),
                   queryInfo.cacheRomSize.c_str(), queryInfo.highlightRomSize.c_str(),
                   queryInfo.totalSize.c_str(), queryInfo.thumbDirRomSize.c_str(),
                   queryInfo.editDataDirRomSize.c_str(), queryInfo.kvdbDirRomSize.c_str(),
                   queryInfo.dentryRomSize.c_str());
}

static void GetPhotoAndPhotoExtSizesFromCache(QuerySizeAndResolution &queryInfo, StorageQueryCache &cache)
{
    queryInfo.cacheRomSize = std::to_string(cache.cacheSize);
    queryInfo.highlightRomSize = std::to_string(cache.highlightSize);
    queryInfo.ThumbnailRomSize = std::to_string(cache.thumbnailResult.totalThumbnailSize);
    queryInfo.EditdataRomSize = std::to_string(cache.editdataResult.totalEditdataSize);
    queryInfo.localImageRomSize = std::to_string(cache.localPhotoResult.localImageSize);
    queryInfo.localVideoRomSize = std::to_string(cache.localPhotoResult.localVideoSize);
    queryInfo.totalSize = std::to_string(cache.totalSize);
    queryInfo.thumbDirRomSize = std::to_string(cache.thumbDirSize);
    queryInfo.editDataDirRomSize = std::to_string(cache.editDataDirSize);
    queryInfo.kvdbDirRomSize = std::to_string(cache.kvdbDirSize);
    queryInfo.dentryRomSize = std::to_string(cache.dentrySize);
    MEDIA_INFO_LOG("localImageRomSize: %{public}s, localVideoRomSize: %{public}s, totalThumbnailSize: %{public}s, "
                   "totalEditdataSize: %{public}s, cacheSize: %{public}s, highlightSize: %{public}s, "
                   "totalSize: %{public}s, thumbDirRomSize: %{public}s, editDataDirRomSize: %{public}s, "
                   "kvdbDirRomSize: %{public}s, dentryRomSize: %{public}s",
                   queryInfo.localImageRomSize.c_str(), queryInfo.localVideoRomSize.c_str(),
                   queryInfo.ThumbnailRomSize.c_str(), queryInfo.EditdataRomSize.c_str(),
                   queryInfo.cacheRomSize.c_str(), queryInfo.highlightRomSize.c_str(),
                   queryInfo.totalSize.c_str(), queryInfo.thumbDirRomSize.c_str(),
                   queryInfo.editDataDirRomSize.c_str(), queryInfo.kvdbDirRomSize.c_str(),
                   queryInfo.dentryRomSize.c_str());
}

static void GetPhotoAndPhotoExtSizes(QuerySizeAndResolution &queryInfo)
{
    GetPhotoAndPhotoExtSizesNoCache(queryInfo);
}

static void GetPhotoAndPhotoExtSizes(QuerySizeAndResolution &queryInfo, StorageQueryCache &cache)
{
    GetPhotoAndPhotoExtSizesFromCache(queryInfo, cache);
}

static void HandleGetSizeAndResolutionInfo(std::shared_ptr<DfxReporter>& dfxReporter)
{
    MEDIA_INFO_LOG("HandleGetSizeAndResolutionInfo start");
    CHECK_AND_RETURN_LOG(dfxReporter != nullptr, "Failed to get dfxReporter for HandleGetSizeAndResolutionInfo!");
    QuerySizeAndResolution queryInfo = {};
    bool bQueryInfo = DfxDatabaseUtils::GetSizeAndResolutionInfo(queryInfo, true);
    CHECK_AND_RETURN_LOG(bQueryInfo, "E_OK");
    std::string photoMimeType;
    DfxDatabaseUtils::GetPhotoMimeType(photoMimeType);
    GetPhotoAndPhotoExtSizes(queryInfo);
    dfxReporter->ReportPhotoSizeAndResolutionInfo(queryInfo, photoMimeType);
}

static void HandleGetSizeAndResolutionInfo(std::shared_ptr<DfxReporter>& dfxReporter, StorageQueryCache &cache)
{
    MEDIA_INFO_LOG("HandleGetSizeAndResolutionInfo start (with cache)");
    CHECK_AND_RETURN_LOG(dfxReporter != nullptr, "Failed to get dfxReporter for HandleGetSizeAndResolutionInfo!");
    QuerySizeAndResolution queryInfo = {};
    bool bQueryInfo = DfxDatabaseUtils::GetSizeAndResolutionInfo(queryInfo, false);
    CHECK_AND_RETURN_LOG(bQueryInfo, "E_OK");
    std::string photoMimeType;
    DfxDatabaseUtils::GetPhotoMimeType(photoMimeType);
    GetPhotoAndPhotoExtSizes(queryInfo, cache);
    dfxReporter->ReportPhotoSizeAndResolutionInfo(queryInfo, photoMimeType);
}

void DfxManager::HandleImmediatePhotoInfoExtReport(StorageQueryCache &cache)
{
    MEDIA_INFO_LOG("HandleImmediatePhotoInfoExtReport start");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    HandleGetSizeAndResolutionInfo(dfxReporter_, cache);
}

static void HandleCheckOneWeekDayTask(DfxData *data)
{
    CHECK_AND_RETURN_LOG(data != nullptr, "Failed to get data for Handle Check One Week Day Task!");
    auto *taskData = static_cast<StatisticData *>(data);
    std::shared_ptr<DfxReporter> dfxReporter = taskData->dfxReporter_;
    CHECK_AND_RETURN_LOG(dfxReporter != nullptr, "Failed to get dfxReporter for Handle Check One Week Day Task!");
    HandleGetSizeAndResolutionInfo(dfxReporter);
}

void DfxManager::HandleOneWeekMissions()
{
    MEDIA_INFO_LOG("HandlePhotoInfo start");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return;
    }
    int64_t lastReportTime = prefs->GetLong(LAST_WEEK_REPORT_TIME, 0);
    if (MediaFileUtils::UTCTimeSeconds() - lastReportTime > ONE_WEEK && dfxWorker_ != nullptr) {
        MEDIA_INFO_LOG("start handle statistic behavior");
        auto *taskData = new (nothrow) StatisticData(dfxReporter_);
        CHECK_AND_RETURN_LOG(taskData != nullptr, "Failed to alloc async data for Handle Week Day Missions!");
        auto oneWeekTask = make_shared<DfxTask>(HandleCheckOneWeekDayTask, taskData);
        CHECK_AND_RETURN_LOG(oneWeekTask != nullptr, "Failed to create dfx task.");
        dfxWorker_->AddTask(oneWeekTask);
        int64_t time = MediaFileUtils::UTCTimeSeconds();
        prefs->PutLong(LAST_WEEK_REPORT_TIME, time);
        prefs->FlushSync();
    }
}

static void HandleCheckSixHourTask(DfxData *data)
{
    CHECK_AND_RETURN_LOG(data != nullptr, "Failed to get data for Handle Check Six Hour Task!");
    auto *taskData = static_cast<StatisticData *>(data);
    std::shared_ptr<DfxReporter> dfxReporter = taskData->dfxReporter_;
    CHECK_AND_RETURN_LOG(dfxReporter != nullptr, "Failed to get dfxReporter for Handle Check Six Hour Task!");
    HandleGetSizeAndResolutionInfo(dfxReporter);
}

void DfxManager::HandleSixHourMissions()
{
    MEDIA_INFO_LOG("HandlePhotoInfo start");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get preferences error: %{public}d", errCode);
        return;
    }
    int64_t lastReportTime = prefs->GetLong(LAST_SIX_HOUR_REPORT_TIME, 0);
    if (MediaFileUtils::UTCTimeSeconds() - lastReportTime > SIX_HOUR && dfxWorker_ != nullptr) {
        MEDIA_INFO_LOG("start handle statistic behavior");
        auto *taskData = new (nothrow) StatisticData(dfxReporter_);
        CHECK_AND_RETURN_LOG(taskData != nullptr, "Failed to alloc async data for Handle Six Hour Missions!");
        auto sixHourTask = make_shared<DfxTask>(HandleCheckSixHourTask, taskData);
        CHECK_AND_RETURN_LOG(sixHourTask != nullptr, "Failed to create dfx task.");
        dfxWorker_->AddTask(sixHourTask);
        int64_t time = MediaFileUtils::UTCTimeSeconds();
        prefs->PutLong(LAST_SIX_HOUR_REPORT_TIME, time);
        prefs->FlushSync();
    }
}

bool IsReported()
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get dfx common preferences error: %{public}d", errCode);
        return false;
    }
    return prefs->GetBool(IS_REPORTED, false);
}

void SetReported(bool isReported)
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get dfx common preferences error: %{public}d", errCode);
        return;
    }
    prefs->PutBool(IS_REPORTED, isReported);
}

CloudSyncDfxManager::~CloudSyncDfxManager()
{
    ShutDownTimer();
}

CloudSyncDfxManager& CloudSyncDfxManager::GetInstance()
{
    static CloudSyncDfxManager cloudSyncDfxManager;
    return cloudSyncDfxManager;
}

CloudSyncStatus GetCloudSyncStatus()
{
    return static_cast<CloudSyncStatus>(system::GetParameter(CLOUDSYNC_STATUS_KEY, "0").at(0) - '0');
}

CloudSyncDfxManager::CloudSyncDfxManager()
{
    InitSyncState();
    uint16_t newState = static_cast<uint16_t>(syncState_);
    stateProcessFuncs_[newState].Process(*this);
}

void CloudSyncDfxManager::InitSyncState()
{
    CloudSyncStatus cloudSyncStatus = GetCloudSyncStatus();
    switch (cloudSyncStatus) {
        case CloudSyncStatus::BEGIN:
        case CloudSyncStatus::SYNC_SWITCHED_OFF:
            syncState_ = SyncState::INIT_STATE;
            return;
        case CloudSyncStatus::FIRST_FIVE_HUNDRED:
        case CloudSyncStatus::TOTAL_DOWNLOAD:
            syncState_ = SyncState::START_STATE;
            return;
        case CloudSyncStatus::TOTAL_DOWNLOAD_FINISH:
            syncState_ = SyncState::END_STATE;
            return;
        default:
            return;
    }
}

bool InitState::StateSwitch(CloudSyncDfxManager& manager)
{
    CloudSyncStatus cloudSyncStatus = GetCloudSyncStatus();
    switch (cloudSyncStatus) {
        case CloudSyncStatus::FIRST_FIVE_HUNDRED:
        case CloudSyncStatus::TOTAL_DOWNLOAD:
            manager.syncState_ = SyncState::START_STATE;
            return true;
        case CloudSyncStatus::TOTAL_DOWNLOAD_FINISH:
            manager.syncState_ = SyncState::END_STATE;
            MEDIA_INFO_LOG("CloudSyncDfxManager new status:%{public}hu", manager.syncState_);
            return true;
        default:
            return false;
    }
}

void InitState::Process(CloudSyncDfxManager& manager)
{
    MEDIA_INFO_LOG("CloudSyncDfxManager new status:%{public}hu", manager.syncState_);
    manager.ResetStartTime();
    manager.ShutDownTimer();
    SetReported(false);
}

void CloudSyncDfxManager::RunDfx()
{
    uint16_t oldState = static_cast<uint16_t>(syncState_);
    if (stateProcessFuncs_[oldState].StateSwitch(*this)) {
        uint16_t newState = static_cast<uint16_t>(syncState_);
        stateProcessFuncs_[newState].Process(*this);
    }
}

bool StartState::StateSwitch(CloudSyncDfxManager& manager)
{
    CloudSyncStatus cloudSyncStatus = GetCloudSyncStatus();
    switch (cloudSyncStatus) {
        case CloudSyncStatus::BEGIN:
        case CloudSyncStatus::SYNC_SWITCHED_OFF:
            manager.syncState_ = SyncState::INIT_STATE;
            return true;
        case CloudSyncStatus::TOTAL_DOWNLOAD_FINISH:
            manager.syncState_ = SyncState::END_STATE;
            MEDIA_INFO_LOG("CloudSyncDfxManager new status:%{public}hu", manager.syncState_);
            return true;
        default:
            return false;
    }
}

void StartState::Process(CloudSyncDfxManager& manager)
{
    MEDIA_INFO_LOG("CloudSyncDfxManager new status:%{public}hu", manager.syncState_);
    manager.SetStartTime();
    manager.StartTimer();
    SetReported(false);
}

bool EndState::StateSwitch(CloudSyncDfxManager& manager)
{
    CloudSyncStatus cloudSyncStatus = GetCloudSyncStatus();
    switch (cloudSyncStatus) {
        case CloudSyncStatus::BEGIN:
        case CloudSyncStatus::SYNC_SWITCHED_OFF:
            manager.syncState_ = SyncState::INIT_STATE;
            return true;
        case CloudSyncStatus::TOTAL_DOWNLOAD_FINISH:
            return true;
        default:
            return false;
    }
}

void EndState::Process(CloudSyncDfxManager& manager)
{
    std::unique_lock<std::mutex> lock(manager.endStateMutex_);
    if (IsReported()) {
        manager.ShutDownTimer();
        return;
    }
    manager.SetStartTime();
    manager.StartTimer();
    int32_t downloadedThumb = 0;
    int32_t generatedThumb = 0;
    if (!DfxDatabaseUtils::QueryDownloadedAndGeneratedThumb(downloadedThumb, generatedThumb)) {
        if (downloadedThumb != generatedThumb) {
            return;
        }
        int32_t totalDownload = 0;
        DfxDatabaseUtils::QueryTotalCloudThumb(totalDownload);
        if (totalDownload != downloadedThumb) {
            return;
        }
        SetReported(true);
        manager.ShutDownTimer();
        DfxReporter::ReportCloudSyncThumbGenerationStatus(downloadedThumb, generatedThumb, totalDownload,
            static_cast<int32_t>(SettingsDataManager::GetPhotosSyncSwitchStatus()));
    }
}

void CloudSyncDfxManager::StartTimer()
{
    std::unique_lock<std::mutex> lock(timerMutex_);
    if (timerId_ != 0) {
        return;
    }
    if (timer_.Setup() != ERR_OK) {
        MEDIA_INFO_LOG("CloudSync Dfx Set Timer Failed");
        return;
    }
    Utils::Timer::TimerCallback timerCallback = [this]() {
        (void)this;
        if (IsReported()) {
            return;
        }
        int32_t generatedThumb = 0;
        int32_t downloadedThumb = 0;
        if (!DfxDatabaseUtils::QueryDownloadedAndGeneratedThumb(downloadedThumb, generatedThumb)) {
            int32_t totalDownload = 0;
            DfxDatabaseUtils::QueryTotalCloudThumb(totalDownload);
            if (downloadedThumb == generatedThumb && totalDownload == generatedThumb) {
                MEDIA_INFO_LOG("CloudSyncDfxManager Dfx report Thumb generation status, "
                    "download: %{public}d, generate: %{public}d", downloadedThumb, generatedThumb);
                SetReported(true);
            }
            DfxReporter::ReportCloudSyncThumbGenerationStatus(downloadedThumb, generatedThumb, totalDownload,
                static_cast<int32_t>(SettingsDataManager::GetPhotosSyncSwitchStatus()));
        }
    };
    timerId_ = timer_.Register(timerCallback, SIX_HOUR * TO_MILLION, false);
    MEDIA_INFO_LOG("CloudSyncDfxManager StartTimer id:%{public}d", timerId_);
}

void CloudSyncDfxManager::ShutDownTimer()
{
    std::unique_lock<std::mutex> lock(timerMutex_);
    if (timerId_ == 0) {
        return;
    }
    MEDIA_INFO_LOG("CloudSyncDfxManager ShutDownTimer id:%{public}d", timerId_);
    timer_.Unregister(timerId_);
    timerId_ = 0;
    timer_.Shutdown();
}

void CloudSyncDfxManager::ResetStartTime()
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get dfx common preferences error: %{public}d", errCode);
        return;
    }
    prefs->PutLong(CLOUD_SYNC_START_TIME, 0);
    prefs->FlushSync();
}

void CloudSyncDfxManager::SetStartTime()
{
    int32_t errCode;
    shared_ptr<NativePreferences::Preferences> prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(DFX_COMMON_XML, true), errCode);
    if (!prefs) {
        MEDIA_ERR_LOG("get dfx common preferences error: %{public}d", errCode);
        return;
    }
    int64_t time = prefs->GetLong(CLOUD_SYNC_START_TIME, 0);
    // if startTime exists, no need to reset startTime
    if (time != 0) {
        return;
    }
    time = MediaFileUtils::UTCTimeSeconds();
    prefs->PutLong(CLOUD_SYNC_START_TIME, time);
    prefs->FlushSync();
}

void DfxManager::ResetStatistic()
{
    for (auto &value : downloadMeta_) {
        value.store(0);
    }
    for (auto &value : uploadMeta_) {
        value.store(0);
    }
    for (auto &value : downloadThumb_) {
        value.store(0);
    }
    for (auto &value : downloadLcd_) {
        value.store(0);
    }
    for (auto &value : uploadAlbum_) {
        value.store(0);
    }
    for (auto &value : downloadAlbum_) {
        value.store(0);
    }
    for (auto &value : updateDetails_) {
        value.store(0);
    }
    for (auto &value : uploadMetaErr_) {
        value.store(0);
    }
}

void DfxManager::CopyStatistic(CloudSyncStat& stat)
{
    stat.downloadMeta.reserve(downloadMeta_.size());
    for (auto &value : downloadMeta_) {
        stat.downloadMeta.push_back(value.load());
    }
    stat.uploadMeta.reserve(uploadMeta_.size());
    for (auto &value : uploadMeta_) {
        stat.uploadMeta.push_back(value.load());
    }
    stat.downloadThumb.reserve(downloadThumb_.size());
    for (auto &value : downloadThumb_) {
        stat.downloadThumb.push_back(value.load());
    }
    stat.downloadLcd.reserve(downloadLcd_.size());
    for (auto &value : downloadLcd_) {
        stat.downloadLcd.push_back(value.load());
    }

    stat.uploadAlbum.reserve(uploadAlbum_.size());
    for (auto &value : uploadAlbum_) {
        stat.uploadAlbum.push_back(value.load());
    }
    stat.downloadAlbum.reserve(downloadAlbum_.size());
    for (auto &value : downloadAlbum_) {
        stat.downloadAlbum.push_back(value.load());
    }

    stat.updateDetails.reserve(updateDetails_.size());
    for (auto &value : updateDetails_) {
        stat.updateDetails.push_back(value.load());
    }
    stat.uploadMetaErr.reserve(uploadMetaErr_.size());
    for (auto &value : uploadMetaErr_) {
        stat.uploadMetaErr.push_back(value.load());
    }
}

void DfxManager::HandleSyncStart(const std::string& taskId, const int32_t syncReason)
{
    // syncInfo_/taskId_ 与 HandleSyncEnd/HandleReportSyncFault 并发访问，复合写须持锁成为互斥事务
    std::lock_guard<std::mutex> lock(syncMutex_);
    ResetStatistic();
    syncInfo_.startTime = static_cast<uint64_t>(MediaFileUtils::UTCTimeSeconds());
    syncInfo_.syncReason = syncReason;
    taskId_ = taskId;
}

void DfxManager::HandleUpdateMetaStat(uint32_t index, uint64_t diff, uint32_t syncType)
{
    if (index < DOWNLOAD_META_LEN) {
        downloadMeta_[index].fetch_add(diff);
    } else if (index - INDEX_UL_META_SUCCESS < UPLOAD_META_LEN) {
        uploadMeta_[index - INDEX_UL_META_SUCCESS].fetch_add(diff);
    } else {
        MEDIA_DEBUG_LOG("HandleUpdateMetaStat get a invalid index");
    }

    if (syncType > 0 && syncType < UPDATE_DETAILS_LEN &&
        (index == INDEX_UL_META_SUCCESS || index == INDEX_DL_META_SUCCESS)) {
        updateDetails_[syncType].fetch_add(diff);
    }
}

void DfxManager::HandleUpdateAttachmentStat(uint32_t index, uint64_t diff)
{
    if (index < DOWNLOAD_THUMB_LEN) {
        downloadThumb_[index].fetch_add(diff);
    } else if (index - INDEX_LCD_SUCCESS < DOWNLOAD_LCD_LEN) {
        downloadLcd_[index - INDEX_LCD_SUCCESS].fetch_add(diff);
    } else {
        MEDIA_DEBUG_LOG("HandleUpdateAttachmentStat get a invalid index");
    }
}

void DfxManager::HandleUpdateAlbumStat(uint32_t index, uint64_t diff)
{
    if (index < DOWNLOAD_ALBUM_LEN) {
        downloadAlbum_[index].fetch_add(diff);
    } else if (index - INDEX_UL_ALBUM_SUCCESS < UPLOAD_ALBUM_LEN) {
        uploadAlbum_[index - INDEX_UL_ALBUM_SUCCESS].fetch_add(diff);
    } else {
        MEDIA_DEBUG_LOG("HandleUpdateAlbumStat get a invalid index");
    }
}

void DfxManager::HandleUpdateUploadMetaStat(uint32_t index, uint64_t diff)
{
    if (index < UPLOAD_META_ERR_LEN) {
        uploadMetaErr_[index].fetch_add(diff);
    }
}

void DfxManager::HandleUpdateUploadDetailError(int32_t error)
{
    if (error == FileManagement::E_CLOUD_STORAGE_FULL) {
        uploadMetaErr_[INDEX_UL_META_ERR_STORAGE].fetch_add(1);
    }
}

static std::string VectorToString(const std::vector<uint64_t>& vec)
{
    std::ostringstream oss;
    for (size_t i = 0; i < vec.size(); ++i) {
        if (0 != i) {
            oss << " ";
        }
        oss << vec[i];
    }
    return oss.str();
}

void DfxManager::HandleSyncEnd(const int32_t stopReason)
{
    // 锁内完成 syncInfo_ 读改写与统计拷贝，DFX 上报改用本地副本在锁外执行，避免重入死锁
    std::string taskIdCopy;
    CloudSyncInfo syncInfoCopy;
    CloudSyncStat stat;
    std::string syncInfo;
    {
        std::lock_guard<std::mutex> lock(syncMutex_);
        int64_t endTime = MediaFileUtils::UTCTimeSeconds();
        if (static_cast<uint64_t>(endTime) >= syncInfo_.startTime) {
            syncInfo_.duration = static_cast<uint64_t>(endTime) - syncInfo_.startTime;
        } else {
            syncInfo_.duration = 0;
        }
        syncInfo_.stopReason = stopReason;
        CopyStatistic(stat);

        for (auto &detail : stat.updateDetails) {
            if (detail > 0) {
                stat.updateDetails[0] = static_cast<uint64_t>(MediaFileUtils::UTCTimeSeconds());
                syncInfo = "[" + taskId_ + " " + std::to_string(syncInfo_.startTime) + " " +
                    VectorToString(stat.updateDetails) + "]";
                break;
            }
        }
        taskIdCopy = taskId_;
        syncInfoCopy = syncInfo_;
    }
    #ifdef MEDIALIBRARY_CLOUD_SYNC_SERVICE_SUPPORT
    DfxReporter::ReportSyncStat(taskIdCopy, syncInfoCopy, stat, syncInfo,
        CloudSync::CloudMediaContext::GetInstance().GetCloudType());
    #endif
}

void DfxManager::HandleReportSyncFault(const std::string& position, const SyncFaultEvent& event)
{
    // 锁内快照 taskId_，上报在锁外用副本执行
    std::string taskIdCopy;
    {
        std::lock_guard<std::mutex> lock(syncMutex_);
        taskIdCopy = taskId_;
    }
    #ifdef MEDIALIBRARY_CLOUD_SYNC_SERVICE_SUPPORT
    DfxReporter::ReportSyncFault(taskIdCopy, position, event,
        CloudSync::CloudMediaContext::GetInstance().GetCloudType());
    #endif
}

void DfxManager::HandleAccurateRefreshTimeOut(const AccurateRefreshDfxDataPoint& reportData)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    MEDIA_DEBUG_LOG("enter HandleAccurateRefreshTimeOut");
    dfxReporter_->ReportAccurateRefreshResult(reportData);
}

void DfxManager::HandleMultishotInfoMultishotNum(uint32_t captureEnhancementFlag)
{
    if (!isInitSuccess_) {
        MEDIA_WARN_LOG("DfxManager not init");
        return;
    }
    dfxCollector_->CollectMultishotInfoMultishotNum(captureEnhancementFlag);
}

void DfxManager::HandleTranscodeAccessTime(const TranscodeAccessType type, TranscodeType transcodeType)
{
    MEDIA_INFO_LOG("HandleTranscodeAccessTime type: %{public}d", type);
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    dfxAnalyzer_->FlushTranscodeAccessTimes(type, transcodeType);
}

void DfxManager::HandleTranscodeFailed(const TranscodeErrorType type, TranscodeType transcodeType)
{
    MEDIA_INFO_LOG("HandleTranscodeFailed type: %{public}d", type);
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    dfxAnalyzer_->FlushTranscodeFailed(type, transcodeType);
}

void DfxManager::HandleTranscodeCostTime(const int32_t costTime, TranscodeType transcodeType)
{
    MEDIA_INFO_LOG("HandleTranscodeCostTime type: %{public}d", costTime);
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    dfxAnalyzer_->FlushTranscodeCostTime(costTime, transcodeType);
}

void DfxManager::HandleUpgradeFault(const UpgradeExceptionInfo& reportData)
{
    dfxReporter_->ReportUpgradeFault(reportData);
}

int32_t DfxManager::HandleThmInodeCleanInfo(const ThmInodeCleanInfo &info)
{
    CHECK_AND_RETURN_RET_LOG(dfxReporter_ != nullptr, E_ERR, "DfxReporter is nullptr");
    return dfxReporter_->ReportThmInodeCleanInfo(info);
}

int64_t DfxManager::GetLastIPCTime()
{
    return lastIPCTime_;
}

void DfxManager::SetLastIPCTime(int64_t lastIPCTime)
{
    lastIPCTime_ = lastIPCTime;
    SetMemoryRelease(false);
}

bool DfxManager::GetMemoryRelease()
{
    return memoryRelease_;
}

void DfxManager::SetMemoryRelease(bool memoryRelease)
{
    memoryRelease_ = memoryRelease;
}

static void AddPhotoLcdCountStats(PhotoLcdStatistics &stats)
{
    const std::vector<QueryLcdParams> queryParamsList = {
        {
            {static_cast<int32_t>(CloudSync::ThumbState::DOWNLOADED),
             static_cast<int32_t>(CloudSync::ThumbState::THM_TO_DOWNLOAD)},
            0
        },
        {
            {static_cast<int32_t>(CloudSync::ThumbState::LCD_TO_DOWNLOAD),
             static_cast<int32_t>(CloudSync::ThumbState::TO_DOWNLOAD)},
            0
        },
        {{}, 1}
    };

    int32_t* countPtrs[] = {
        &stats.localPropertyCount,
        &stats.cloudPropertyCount,
        &stats.favoriteCount
    };

    for (size_t i = 0; i < queryParamsList.size(); i++) {
        const auto& params = queryParamsList[i];
        *countPtrs[i] = DfxDatabaseUtils::QueryLcdFromPhotos(params.thumbState, params.isFavorite);
    }
}

static void AddPhotoLcdAlbumCoverStats(PhotoLcdStatistics &stats)
{
    stats.albumCoverCount = DfxDatabaseUtils::QueryAlbumCoverCount();
}

static void AddPhotoExtSmartCountStats(PhotoLcdStatistics &stats)
{
    stats.smartCount = DfxDatabaseUtils::QueryPhotoExtSmartCount();
}

void DfxManager::HandleAgingLcdCount()
{
    MEDIA_INFO_LOG("HandleAgingLcdCount isSuccess");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    PhotoLcdStatistics stats = {};
    AddPhotoLcdCountStats(stats);
    AddPhotoLcdAlbumCoverStats(stats);
    AddPhotoExtSmartCountStats(stats);
    dfxAnalyzer_->FlushAgingLcdCount(stats);
}

void DfxManager::HandleAgingLcdContinue()
{
    MEDIA_INFO_LOG("HandlerAgingLcdContinue");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    dfxAnalyzer_->FlushAgingLcdContinue();
}

void DfxManager::HandleAgingLcdFinish(int64_t hasAgingLcdNumber, int32_t totalSize,
    int64_t freeSizeOld, int64_t freeSize, int64_t totalTime)
{
    MEDIA_INFO_LOG("HandleAgingLcdFinish");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    dfxAnalyzer_->FlushAgingLcdFinish(hasAgingLcdNumber, totalSize, freeSizeOld, freeSize, totalTime);
    dfxReporter_->ReportAgingLcdInfo();
}

void DfxManager::HandleReadLcd(bool isSuccess)
{
    MEDIA_DEBUG_LOG("HandleReadLcd isSuccess: %{public}d", isSuccess);
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    NetManagerStandard::NetHandle handle;
    int32_t ret = NetManagerStandard::NetConnClient::GetInstance().GetDefaultNet(handle);
    CHECK_AND_EXECUTE(ret == 0, dfxAnalyzer_->FlushReadLcdTimes(isSuccess, NetConnStatusType::NO_NETWORK));
    CHECK_AND_RETURN_LOG(ret == 0, "GetDefaultNet failed");
    NetManagerStandard::NetAllCapabilities netAllCap;
    ret = NetManagerStandard::NetConnClient::GetInstance().GetNetCapabilities(handle, netAllCap);
    CHECK_AND_EXECUTE(ret == 0, dfxAnalyzer_->FlushReadLcdTimes(isSuccess, NetConnStatusType::NO_NETWORK));
    CHECK_AND_RETURN_LOG(ret == 0, "GetNetCapabilities failed");
    NetConnStatusType netStatus = NetConnStatusType::NO_NETWORK;
    const std::set<NetManagerStandard::NetBearType>& types = netAllCap.bearerTypes_;   // 每次流读都去获取网络状态需要评估性能影响。
    if (types.count(NetManagerStandard::BEARER_CELLULAR)) {
        netStatus = NetConnStatusType::CELLULAR_CONNECTED;
    } else if (types.count(NetManagerStandard::BEARER_WIFI)) {
        netStatus = NetConnStatusType::WIFI_CONNECTED;
    } else if (types.count(NetManagerStandard::BEARER_ETHERNET)) {
        netStatus = NetConnStatusType::ETHERNET_CONNECTED;
    }
    dfxAnalyzer_->FlushReadLcdTimes(isSuccess, netStatus);
}

void DfxManager::HandleThumbnailQuality()
{
    MEDIA_DEBUG_LOG("HandleThumbnailQuality enter");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    const int32_t southDeviceType = static_cast<int32_t>(SettingsDataManager::GetPhotosSyncSwitchStatus());
    dfxAnalyzer_->FlushThumbnailQuality(southDeviceType);
}

void DfxManager::HandleVisitLcd()
{
    MEDIA_DEBUG_LOG("HandleVisitLcd enter");
    CHECK_AND_RETURN_LOG(isInitSuccess_, "DfxManager not init");
    CHECK_AND_RETURN_LOG(dfxAnalyzer_, "dfxAnalyzer_ is nullptr");
    dfxAnalyzer_->FlushVisitLcd();
}

static std::string GetPhotoErrorAuditLogExtend(int32_t typeCode, const PhotoErrorData &data)
{
    int64_t size = 0;
    int64_t dateAdded = 0;
    int64_t dateTaken = 0;
    int64_t dateModified = 0;
    int64_t metaDateModified = 0;
    int64_t changeTime = 0;
    do {
        auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_BREAK(rdbStore != nullptr);
        const std::string sql = "SELECT size, date_added, date_taken, date_modified, meta_date_modified, change_time "
            "FROM Photos WHERE file_id = ?";
        std::vector<NativeRdb::ValueObject> args = { data.fileId };
        auto resultSet = rdbStore->QuerySql(sql, args);
        CHECK_AND_BREAK(resultSet != nullptr);
        if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
            size = GetInt64Val(MediaColumn::MEDIA_SIZE, resultSet);
            dateAdded = GetInt64Val(MediaColumn::MEDIA_DATE_ADDED, resultSet);
            dateTaken = GetInt64Val(MediaColumn::MEDIA_DATE_TAKEN, resultSet);
            dateModified = GetInt64Val(MediaColumn::MEDIA_DATE_MODIFIED, resultSet);
            metaDateModified = GetInt64Val(PhotoColumn::PHOTO_META_DATE_MODIFIED, resultSet);
            changeTime = GetInt64Val(PhotoColumn::PHOTO_CHANGE_TIME, resultSet);
        }
        resultSet->Close();
    } while (0);

    FileStatInfo statInfo;
    MediaFileUtils::GetFileStat(data.path, statInfo);

    std::ostringstream extend;
    extend << "caller=" << data.bundleName << ";tc=" << typeCode << ";size=" << size
        << ";da=" << dateAdded << ";dt=" << dateTaken << ";dm=" << dateModified
        << ";mdm=" << metaDateModified << ";ct=" << changeTime << ";fsize=" << statInfo.size
        << ";fct=" << statInfo.ctimeMs << ";fmt=" << statInfo.mtimeMs << ";fat=" << statInfo.atimeMs;
    return extend.str();
}

static void LogPhotoError(DfxData *data)
{
    CHECK_AND_RETURN(data != nullptr);
    auto *taskData = static_cast<PhotoErrorTask *>(data);
    CHECK_AND_RETURN(taskData != nullptr);
    const int32_t typeCode = taskData->typeCode_;
    const PhotoErrorData &photoErrorData = taskData->photoErrorData_;

    std::string extend = GetPhotoErrorAuditLogExtend(typeCode, photoErrorData);
    AuditLog auditLog = { false, "DFX", "OPEN_EMPTY_CREATE", "io", 1, "success",
        extend, to_string(photoErrorData.fileId), DfxType::OLD_API_OPEN, 0,
        DfxUtils::GetSafePath(photoErrorData.path), DfxUtils::GetSafeDiaplayNameWhenChinese(photoErrorData.displayName),
        "", MediaMapConstUtils::MediaTypeToString(photoErrorData.mediaType) };
    HiAudit::GetInstance().Write(auditLog);
}

void DfxManager::HandlePhotoError(const PhotoErrorData &data)
{
    PhotoErrorDimension dim{ data.fileSourceType, data.southDeviceType, data.position, data.mediaType,
        PhotoErrorType::OPEN_CREATE_EMPTY_FILE };
    int32_t typeCode = DfxPhotoErrorHelper::EncodePhotoErrorType(dim);
    if (dfxCollector_ != nullptr) {
        dfxCollector_->CollectPhotoError(typeCode);
    }
    CHECK_AND_RETURN_LOG(dfxWorker_ != nullptr, "Can not get dfxWorker_");
    auto *taskData = new (nothrow) PhotoErrorTask(typeCode, data);
    CHECK_AND_RETURN_LOG(taskData != nullptr, "Failed to new taskData");
    auto photoErrorTask = make_shared<DfxTask>(LogPhotoError, taskData);
    if (photoErrorTask == nullptr) {
        MEDIA_ERR_LOG("Failed to create async task for photoErrorTask.");
        delete taskData;
        return;
    }
    dfxWorker_->AddTask(photoErrorTask);
}

void DfxManager::CheckPhotoError(std::shared_ptr<DfxReporter> &dfxReporter)
{
    static constexpr int32_t PHOTO_ERROR_SCAN_BATCH_SIZE = 500; // 每批查询、扫描数量
    static constexpr int32_t PHOTO_ERROR_PACK_BATCH_SIZE = 5;   // 一次上报长度
    CheckPhotoErrorInScan(dfxReporter, PHOTO_ERROR_SCAN_BATCH_SIZE, PHOTO_ERROR_PACK_BATCH_SIZE);
    CheckPhotoErrorInOpen(dfxReporter, PHOTO_ERROR_PACK_BATCH_SIZE);
}

void DfxManager::CheckPhotoErrorInScan(std::shared_ptr<DfxReporter> &dfxReporter, int32_t scanBatchSize,
    int32_t packBatchSize)
{
    CHECK_AND_RETURN_INFO_LOG(dfxReporter != nullptr, "E_OK");
    // processor 驱动完整扫描后返回打包 batches；中断则返回空，不上报。
    DfxPhotoErrorProcessor processor;
    auto batches = processor.GetPhotoErrorBatches(scanBatchSize, packBatchSize);
    MEDIA_INFO_LOG("DFX ReportPhotoError batches: %{public}d", static_cast<int32_t>(batches.size()));
    for (const auto& batch : batches) {
        dfxReporter->ReportPhotoError(batch);
    }
}

void DfxManager::CheckPhotoErrorInOpen(std::shared_ptr<DfxReporter> &dfxReporter, int32_t packBatchSize)
{
    CHECK_AND_RETURN_INFO_LOG(dfxReporter != nullptr, "E_OK");
    CHECK_AND_RETURN(dfxCollector_ != nullptr);
    auto openMap = dfxCollector_->GetPhotoError();
    CHECK_AND_RETURN(!openMap.empty());
    auto openBatches = DfxPhotoErrorHelper::PackPhotoErrors(openMap, packBatchSize);
    MEDIA_INFO_LOG("DFX ReportPhotoError open batches: %{public}d", static_cast<int32_t>(openBatches.size()));
    for (const auto& openBatch : openBatches) {
        dfxReporter->ReportPhotoError(openBatch);
    }
}
} // namespace Media
} // namespace OHOS
