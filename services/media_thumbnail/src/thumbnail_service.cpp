/*
 * Copyright (C) 2022 Huawei Device Co., Ltd.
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
#define MLOG_TAG "Thumbnail"

#include "thumbnail_service.h"
#include "background_generate_manager.h"

#include "cloud_sync_helper.h"
#include "file_parser.h"

#include "display_manager.h"
#include "dfx_utils.h"
#include "ipc_skeleton.h"
#include "ithumbnail_helper.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_func_timer.h"
#include "encoder.h"
#include "thumbnail_helper_encoder.h"
#include "folder_scanner.h"
#include "medialibrary_async_worker.h"
#include "medialibrary_db_const.h"
#include "medialibrary_errno.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "media_log.h"
#include "preferences_helper.h"
#include "result_set_utils.h"
#include "thumbnail_aging_helper.h"
#include "thumbnail_const.h"
#include "thumbnail_generate_helper.h"
#include "thumbnail_generate_worker_manager.h"
#include "thumbnail_generation_post_process.h"
#include "thumbnail_image_framework_utils.h"
#include "thumbnail_ready_manager.h"
#include "thumbnail_source_loading.h"
#include "thumbnail_uri_utils.h"
#include "thumbnail_utils.h"
#include "thumb_retry_record.h"
#include "post_event_utils.h"
#include "permission_utils.h"
#include "thumbnail_restore_manager.h"
#include "file_manager_thumbnail_helper.h"
#include "thumbnail_power_notification_helper.h"
#ifdef HAS_THERMAL_MANAGER_PART
#include "thermal_mgr_client.h"
#endif
#ifdef HAS_BATTERY_MANAGER_PART
#include "battery_srv_client.h"
#endif
#include "media_audio_column.h"
#include "thumbnail_double_upgrade_config_manager.h"

using namespace std;
using namespace OHOS::NativeRdb;
using namespace OHOS::AbilityRuntime;

namespace OHOS {
namespace Media {
// LCOV_EXCL_START
std::shared_ptr<ThumbnailService> ThumbnailService::thumbnailServiceInstance_{nullptr};
std::mutex ThumbnailService::instanceLock_;
ThumbnailService::~ThumbnailService() = default;
ThumbnailService::ThumbnailService(void)
{
    rdbPredicatePtr_ = nullptr;
}

shared_ptr<ThumbnailService> ThumbnailService::GetInstance()
{
    if (thumbnailServiceInstance_ == nullptr) {
        std::lock_guard<std::mutex> lockGuard(instanceLock_);
        if (thumbnailServiceInstance_ != nullptr) {
            return thumbnailServiceInstance_;
        }
        thumbnailServiceInstance_ = shared_ptr<ThumbnailService>(new ThumbnailService());
    }

    return thumbnailServiceInstance_;
}

static bool GetDefaultWindowSize(Size &size)
{
    auto &displayMgr = OHOS::Rosen::DisplayManager::GetInstance();
    auto display = displayMgr.GetDefaultDisplay();
    CHECK_AND_RETURN_RET_LOG(display != nullptr, false, "Get display window size failed");
    size.width = display->GetWidth();
    size.height = display->GetHeight();
    if (size.width <= 0) {
        MEDIA_WARN_LOG("Get Default display width is invalid %{public}d", size.width);
        size.width = DEFAULT_LCD_SIZE;
    }
    if (size.height <= 0) {
        MEDIA_WARN_LOG("Get Default display height is invalid %{public}d", size.height);
        size.height = DEFAULT_LCD_SIZE;
    }
    MEDIA_INFO_LOG("display window size::w %{public}d, h %{public}d", size.width, size.height);

    return true;
}

bool ThumbnailService::CheckSizeValid()
{
    if (!isScreenSizeInit_) {
        if (!GetDefaultWindowSize(screenSize_)) {
            return false;
        }
        isScreenSizeInit_ = true;
    }
    return true;
}

void ThumbnailService::Init(const shared_ptr<Context> &context)
{
    context_ = context;
    rdbStorePtr_ = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();

    if (!GetDefaultWindowSize(screenSize_)) {
        MEDIA_ERR_LOG("GetDefaultWindowSize failed");
    } else {
        isScreenSizeInit_ = true;
    }

    ThumbnailDoubleUpgradeConfigManager::GetInstance().Init();
    // 重试记录组件：前台/后台生成失败入队，后台重试流消费（每条记录重试一次）
    auto retryRecord = std::make_shared<ThumbRetryRecord>();
    CHECK_AND_PRINT_LOG(IThumbnailHelper::SetRetryRecord(retryRecord), "SetRetryRecord failed");
    bgGenerateManager_ = std::make_unique<BackgroundGenerateManager>();
    bgGenerateManager_->Init(rdbStorePtr_, retryRecord);
    auto thumbnailEncoder = make_shared<ThumbnailEncoder>();
    CHECK_AND_PRINT_LOG(IThumbnailHelper::SetEncoder(thumbnailEncoder), "SetEncoder failed");
}

void ThumbnailService::ReleaseService()
{
    if (bgGenerateManager_ != nullptr) {
        bgGenerateManager_->Stop();
        bgGenerateManager_.reset();
    }
    context_ = nullptr;
    StopAllWorker();
    thumbnailServiceInstance_ = nullptr;
}

#ifdef MEDIALIBRARY_COMPATIBILITY
static int32_t GetPathFromDb(const shared_ptr<MediaLibraryRdbStore> rdbStorePtr, const string &fileId,
    const string &table, string &path)
{
    if (rdbStorePtr == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::THUMB}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_HAS_DB_ERROR;
    }
    if (!all_of(fileId.begin(), fileId.end(), ::isdigit)) {
        return E_INVALID_FILEID;
    }
    string querySql = "SELECT " + MediaColumn::MEDIA_FILE_PATH + " FROM " + table +
        " WHERE " + MediaColumn::MEDIA_ID + "=?";
    vector<string> selectionArgs = { fileId };
    auto resultSet = rdbStorePtr->QuerySql(querySql, selectionArgs);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::THUMB}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_HAS_DB_ERROR;
    }
    path = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
    if (path.empty()) {
        return E_INVALID_PATH;
    }
    return E_OK;
}
#endif

static bool CheckCriticalPhotoPermission(const shared_ptr<MediaLibraryRdbStore> &rdbStore,
    const string &id, const string &table)
{
    if (table != PhotoColumn::PHOTOS_TABLE) {
        return true;
    }

    if (PermissionUtils::CheckCallerPermission(MANAGE_RISK_PHOTOS)) {
        return true;
    }

    vector<string> columns = { PhotoColumn::PHOTO_IS_CRITICAL };
    AbsRdbPredicates predicates(table);
    predicates.EqualTo(MediaColumn::MEDIA_ID, id);

    auto resultSet = rdbStore->Query(predicates, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Failed to query is_critical for file_id: %{public}s", id.c_str());
        return false;
    }

    int32_t isCritical = 0;
    int32_t columnIndex = 0;
    resultSet->GetColumnIndex(PhotoColumn::PHOTO_IS_CRITICAL, columnIndex);
    resultSet->GetInt(columnIndex, isCritical);

    if (isCritical == 1) {
        MEDIA_ERR_LOG("Access denied: Critical photo requires MANAGE_RISK_PHOTOS permission");
        return false;
    }

    return true;
}

int ThumbnailService::GetThumbFd(const string &path, const string &table, const string &id, const string &uri,
    const Size &size, bool isAstc)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .path = path,
        .table = table,
        .row = id,
        .uri = uri,
    };
#ifdef MEDIALIBRARY_SECURE_ALBUM_ENABLE
    if (!CheckCriticalPhotoPermission(opts.store, opts.row, opts.table)) {
        return UniqueFd(E_PERMISSION_DENIED);
    }
#endif
    ThumbnailType thumbType = GetThumbType(size.width, size.height, isAstc);
    if (thumbType != ThumbnailType::THUMB && thumbType != ThumbnailType::THUMB_ASTC) {
        opts.screenSize = screenSize_;
    }
    ThumbnailData data;
    int fd = ThumbnailGenerateHelper::GetThumbnailPixelMap(data, opts, thumbType);
    {
        MediaFuncTimer timer("PostProcess id:%s", data.id.c_str());
        int32_t err = ThumbnailGenerationPostProcess::PostProcess(data, opts);
        CHECK_AND_PRINT_LOG(err == E_OK, "PostProcess failed! err %{public}d", err);
    }
    return fd;
}

int ThumbnailService::GetKeyFrameThumbFd(const string &path, const string &table, const string &id, const string &uri,
    int32_t &beginStamp, int32_t &type)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .path = path,
        .table = table,
        .row = id,
        .uri = uri,
    };

    int fd = ThumbnailGenerateHelper::GetKeyFrameThumbnailPixelMap(opts, beginStamp, type);
    CHECK_AND_PRINT_LOG(fd >= 0, "GetKeyFrameThumbnailPixelMap failed : %{public}d", fd);
    return fd;
}

int ThumbnailService::GetThumbnailFd(const string &uri, bool isAstc)
{
    if (!CheckSizeValid()) {
        MEDIA_ERR_LOG("GetThumbnailFd failed for invaild size, uri: %{public}s", uri.c_str());
        return E_THUMBNAIL_INVALID_SIZE;
    }
    string id;
    string path;
    string table;
    Size size;
    if (!ThumbnailUriUtils::ParseThumbnailInfo(uri, id, size, path, table)) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_FAIL},
            {KEY_OPT_FILE, uri}, {KEY_OPT_TYPE, OptType::THUMB}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::FILE_OPT_ERR, map);
        return E_FAIL;
    }
#ifdef MEDIALIBRARY_COMPATIBILITY
    if (path.empty()) {
        auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        int32_t errCode = GetPathFromDb(rdbStore, id, table, path);
        if (errCode != E_OK) {
            VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, errCode},
                {KEY_OPT_TYPE, OptType::THUMB}};
            PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
            MEDIA_ERR_LOG("GetPathFromDb failed, errCode = %{public}d", errCode);
            return errCode;
        }
    }
#endif
    return GetThumbFd(path, table, id, uri, size, isAstc);
}

int ThumbnailService::GetKeyFrameThumbnailFd(const string &uri, bool isAstc)
{
    if (!CheckSizeValid()) {
        MEDIA_ERR_LOG("GetKeyFrameThumbnailFd failed for invaild size, uri: %{public}s", uri.c_str());
        return E_THUMBNAIL_INVALID_SIZE;
    }
    string id;
    string path;
    int32_t beginStamp;
    int32_t type;
    if (!ThumbnailUriUtils::ParseKeyFrameThumbnailInfo(uri, id, beginStamp, type, path)) {
        MEDIA_ERR_LOG("failed to parse keyFrame thumbnail info");
        return E_FAIL;
    }
    string table = PhotoColumn::HIGHLIGHT_TABLE;
#ifdef MEDIALIBRARY_COMPATIBILITY
    if (path.empty()) {
        auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        int32_t errCode = GetPathFromDb(rdbStore, id, table, path);
        if (errCode != E_OK) {
            MEDIA_ERR_LOG("GetPathFromDb failed, errCode = %{public}d", errCode);
            return errCode;
        }
    }
#endif
    return GetKeyFrameThumbFd(path, table, id, uri, beginStamp, type);
}

int32_t ThumbnailService::ParseThumbnailParam(const std::string &uri, string &fileId, string &networkId,
    string &tableName)
{
    if (!CheckSizeValid()) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_THUMBNAIL_INVALID_SIZE},
            {KEY_OPT_FILE, uri}, {KEY_OPT_TYPE, OptType::THUMB}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::FILE_OPT_ERR, map);
        return E_THUMBNAIL_INVALID_SIZE;
    }
    if (!ThumbnailUriUtils::ParseFileUri(uri, fileId, networkId, tableName)) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_ERR},
            {KEY_OPT_FILE, uri}, {KEY_OPT_TYPE, OptType::THUMB}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::FILE_OPT_ERR, map);
        MEDIA_ERR_LOG("ParseThumbnailInfo faild");
        return E_ERR;
    }
    return E_OK;
}

int32_t ThumbnailService::CreateThumbnailPastDirtyDataFix(const std::string &fileId)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .row = fileId
    };
    int err = 0;
    ThumbnailData data;

    ThumbnailUtils::QueryThumbnailDataFromFileId(opts, fileId, data, err);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "QueryThumbnailDataFromFileId failed, path: %{public}s",
        DfxUtils::GetSafePath(data.path).c_str());
    data.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    data.isLocalFile = true;
    data.genThumbScene = GenThumbScene::UPLOAD_TO_CLOUD_NEED_THUMB;
    IThumbnailHelper::AddThumbnailGenerateTask(
        IThumbnailHelper::CreateThumbnail, opts, data, ThumbnailTaskType::FOREGROUND, ThumbnailTaskPriority::LOW);
    return E_OK;
}

int32_t ThumbnailService::CreateLcdPastDirtyDataFix(const std::string &fileId)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .row = fileId
    };
    int err = 0;
    ThumbnailData data;
    data.createLowQulityLcd = true;

    ThumbnailUtils::QueryThumbnailDataFromFileId(opts, fileId, data, err);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "QueryThumbnailDataFromFileId failed, path: %{public}s",
        DfxUtils::GetSafePath(data.path).c_str());
    data.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    data.isLocalFile = true;
    data.genThumbScene = GenThumbScene::UPLOAD_TO_CLOUD_NEED_LCD;
    IThumbnailHelper::AddThumbnailGenerateTask(
        IThumbnailHelper::CreateLcd, opts, data, ThumbnailTaskType::FOREGROUND, ThumbnailTaskPriority::LOW);
    return E_OK;
}

int32_t ThumbnailService::CreateThumbnailFileScaned(const std::string &uri, const string &path, bool isSync)
{
    string fileId;
    string networkId;
    string tableName;

    int err = ParseThumbnailParam(uri, fileId, networkId, tableName);
    if (err != E_OK) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_ERR},
            {KEY_OPT_FILE, uri}, {KEY_OPT_TYPE, OptType::THUMB}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::FILE_OPT_ERR, map);
        return err;
    }

    std::string dateTaken = ThumbnailUriUtils::GetDateTakenFromUri(uri);
    std::string dateModified = ThumbnailUriUtils::GetDateModifiedFromUri(uri);
    std::string fileUri = ThumbnailUriUtils::GetFileUriFromUri(uri);
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .path = path,
        .table = tableName,
        .row = fileId,
        .dateTaken = dateTaken,
        .dateModified = dateModified,
        .fileUri = fileUri,
        .screenSize = screenSize_
    };

    err = ThumbnailGenerateHelper::CreateThumbnailFileScaned(opts, isSync);
    if (err != E_OK) {
        MEDIA_ERR_LOG("CreateThumbnailFileScaned failed : %{public}d", err);
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, err},
            {KEY_OPT_FILE, uri}, {KEY_OPT_TYPE, OptType::THUMB}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::FILE_OPT_ERR, map);
        return err;
    }
    return E_OK;
}

int32_t ThumbnailService::CreateThumbnailFileScanedWithPicture(const std::string &uri, const string &path,
    std::shared_ptr<Picture> originalPhotoPicture, bool isSync)
{
    CHECK_AND_RETURN_RET_LOG(!uri.empty(), E_ERR, "Uri is empty");
    string fileId;
    string networkId;
    string tableName;

    int err = ParseThumbnailParam(uri, fileId, networkId, tableName);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "ParseThumbnailParam failed, err:%{public}d", err);

    std::string dateTaken = ThumbnailUriUtils::GetDateTakenFromUri(uri);
    std::string dateModified = ThumbnailUriUtils::GetDateModifiedFromUri(uri);
    std::string fileUri = ThumbnailUriUtils::GetFileUriFromUri(uri);
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .path = path,
        .table = tableName,
        .row = fileId,
        .dateTaken = dateTaken,
        .dateModified = dateModified,
        .fileUri = fileUri,
        .screenSize = screenSize_
    };

    err = ThumbnailGenerateHelper::CreateThumbnailFileScanedWithPicture(opts, originalPhotoPicture, isSync);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "CreateThumbnailFileScaned failed:%{public}d", err);
    return E_OK;
}

void ThumbnailService::InterruptBgworker()
{
    if (bgGenerateManager_ != nullptr) {
        bgGenerateManager_->Stop();
    }
    std::shared_ptr<ThumbnailGenerateWorker> thumbnailWorker =
        ThumbnailGenerateWorkerManager::GetInstance().GetThumbnailWorker(ThumbnailTaskType::BACKGROUND);
    CHECK_AND_RETURN_LOG(thumbnailWorker != nullptr, "thumbnailWorker is null");
    thumbnailWorker->ReleaseTaskQueue(ThumbnailTaskPriority::LOW);
}

void ThumbnailService::StopAllWorker()
{
    shared_ptr<MediaLibraryAsyncWorker> asyncWorker = MediaLibraryAsyncWorker::GetInstance();
    if (asyncWorker != nullptr) {
        asyncWorker->Stop();
    }

    ThumbnailGenerateWorkerManager::GetInstance().ClearAllTask();
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
    // 服务停止时任务终止，取消功耗提示卡片并重置会话计数
    FileManagerThumbnailHelper::StopPowerCardAndResetSession();
#endif
}

int32_t ThumbnailService::GenerateThumbnailBackground()
{
    if (!CheckSizeValid()) {
        return E_THUMBNAIL_INVALID_SIZE;
    }
    if (bgGenerateManager_ == nullptr) {
        MEDIA_ERR_LOG("bgGenerateManager_ is null");
        return E_ERR;
    }
    return bgGenerateManager_->Start();
}

int32_t ThumbnailService::UpgradeThumbnailBackground(bool isWifiConnected)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE
    };
    int32_t err = ThumbnailGenerateHelper::UpgradeThumbnailBackground(opts, isWifiConnected);
    if (err != E_OK) {
        MEDIA_ERR_LOG("UpgradeThumbnailBackground failed : %{public}d", err);
    }
    return err;
}

int32_t ThumbnailService::GenerateHighlightThumbnailBackground()
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::HIGHLIGHT_TABLE
    };
    int32_t err = ThumbnailGenerateHelper::GenerateHighlightThumbnailBackground(opts);
    if (err != E_OK) {
        MEDIA_ERR_LOG("GenerateHighlightThumbnailBackground failed : %{public}d", err);
    }
    return err;
}

int32_t ThumbnailService::TriggerHighlightThumbnail(std::string &id, std::string &tracks, std::string &trigger,
    std::string &genType)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::HIGHLIGHT_TABLE
    };
    int32_t err = ThumbnailGenerateHelper::TriggerHighlightThumbnail(opts, id, tracks, trigger, genType);
    CHECK_AND_PRINT_LOG(err == E_OK, "TriggerHighlightThumbnail failed : %{public}d", err);
    return err;
}

int32_t ThumbnailService::RestoreThumbnailDualFrame(const int32_t &restoreAstcCount)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE
    };

    return ThumbnailRestoreManager::GetInstance().RestoreAstcDualFrame(opts, restoreAstcCount);
}

void ThumbnailService::RestoreThumbnailOnScreenStateChanged(bool isScreenOn)
{
    ThumbnailRestoreManager::GetInstance().OnScreenStateChanged(isScreenOn);
}

int32_t ThumbnailService::LcdAging()
{
    int32_t err = 0;
    vector<string> tableList;
    tableList.emplace_back(PhotoColumn::PHOTOS_TABLE);
    tableList.emplace_back(AudioColumn::AUDIOS_TABLE);
    tableList.emplace_back(CONST_MEDIALIBRARY_TABLE);

    for (const auto &tableName : tableList) {
        ThumbRdbOpt opts = {
            .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
            .table = tableName,
        };
        err = ThumbnailAgingHelper::AgingLcdBatch(opts);
        if (err != E_OK) {
            MEDIA_ERR_LOG("AgingLcdBatch failed : %{public}d", err);
        }
    }

    return E_OK;
}

bool ThumbnailService::HasInvalidateThumbnail(const std::string &id,
    const std::string &tableName, const std::string &path, const std::string &dateTaken)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = tableName,
        .row = id,
    };
    ThumbnailData data;
    data.path = path;
    data.id = id;
    data.dateTaken = dateTaken;
    if (!ThumbnailUtils::DeleteAllThumbFilesAndAstc(opts, data)) {
        MEDIA_ERR_LOG("Failed to delete thumbnail");
        return false;
    }
    return true;
}

bool ThumbnailService::DeleteThumbnailDirAndAstc(const std::string &id,
    const std::string &tableName, const std::string &path, const std::string &dateTaken)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = tableName,
        .row = id,
    };
    ThumbnailData data;
    data.path = path;
    data.id = id;
    data.dateTaken = dateTaken;
    CHECK_AND_RETURN_RET_LOG(ThumbnailUtils::DeleteThumbnailDirAndAstc(opts, data), false,
        "Failed to delete thumbnail");
    return true;
}

bool ThumbnailService::BatchDeleteThumbnailDirAndAstc(const std::string &tableName,
    const std::vector<std::string> &ids, const std::vector<std::string> &paths,
    const std::vector<std::string> &dateTakens)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = tableName,
    };
    ThumbnailDataBatch dataBatch;
    dataBatch.ids = ids;
    dataBatch.paths = paths;
    dataBatch.dateTakens = dateTakens;
    CHECK_AND_RETURN_RET_LOG(ThumbnailUtils::BatchDeleteThumbnailDirAndAstc(opts, dataBatch), false,
        "Failed to batch delete thumbnail");
    return true;
}

int32_t ThumbnailService::GetAgingDataSize(const int64_t &time, int &count)
{
    int32_t err = 0;
    vector<string> tableList;
    tableList.emplace_back(PhotoColumn::PHOTOS_TABLE);
    tableList.emplace_back(AudioColumn::AUDIOS_TABLE);
    tableList.emplace_back(CONST_MEDIALIBRARY_TABLE);

    for (const auto &tableName : tableList) {
        ThumbRdbOpt opts = {
            .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
            .table = tableName,
        };
        int tempCount = 0;
        err = ThumbnailAgingHelper::GetAgingDataCount(time, true, opts, tempCount);
        if (err != E_OK) {
            MEDIA_ERR_LOG("AgingLcdBatch failed : %{public}d", err);
            return err;
        }
        count += tempCount;
    }

    return err;
}

int32_t ThumbnailService::QueryNewThumbnailCount(const int64_t &time, int32_t &count)
{
    int32_t err = 0;
    vector<string> tableList;
    tableList.emplace_back(PhotoColumn::PHOTOS_TABLE);
    tableList.emplace_back(AudioColumn::AUDIOS_TABLE);
    tableList.emplace_back(CONST_MEDIALIBRARY_TABLE);

    for (const auto &tableName : tableList) {
        ThumbRdbOpt opts = {
            .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
            .table = tableName
        };
        int32_t tempCount = 0;
        err = ThumbnailGenerateHelper::GetNewThumbnailCount(opts, time, tempCount);
        if (err != E_OK) {
            MEDIA_ERR_LOG("GetNewThumbnailCount failed : %{public}d", err);
            return err;
        }
        count += tempCount;
    }
    return E_OK;
}

int32_t ThumbnailService::CreateAstcCloudDownload(const string &id, bool isCloudInsertTaskPriorityHigh)
{
    if (!isCloudInsertTaskPriorityHigh && !currentStatusForTask_) {
        return E_CLOUD_NOT_SUITABLE_FOR_TASK;
    }
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .fileId = id,
    };

    int err = ThumbnailGenerateHelper::CreateAstcCloudDownload(opts, isCloudInsertTaskPriorityHigh);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "CreateAstcCloudDownload failed : %{public}d", err);
    return err;
}

bool ThumbnailService::CreateAstcMthAndYear(const std::string &id)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .fileId = id,
    };
    int err = ThumbnailGenerateHelper::CreateAstcMthAndYear(opts);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, false, "CreateAstcMthAndYear failed, err: %{public}d", err);
    return true;
}

bool ThumbnailService::RegenerateThumbnailFromCloud(const string &id)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .fileId = id,
    };
    int err = ThumbnailGenerateHelper::RegenerateThumbnailFromCloud(opts);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, false, "RegenerateThumbnailFromCloud failed, err: %{public}d", err);
    return true;
}

void ThumbnailService::DeleteAstcWithFileIdAndDateTaken(const std::string &fileId, const std::string &dateTaken)
{
    ThumbnailData data;
    data.id = fileId;
    data.dateTaken = dateTaken;
    ThumbRdbOpt opts;

    IThumbnailHelper::AddThumbnailGenerateTask(IThumbnailHelper::DeleteMonthAndYearAstc,
        opts, data, ThumbnailTaskType::BACKGROUND, ThumbnailTaskPriority::HIGH);
}

int32_t ThumbnailService::CreateAstcBatchOnDemand(NativeRdb::RdbPredicates &rdbPredicate, int32_t requestId, pid_t pid)
{
    return ThumbnailReadyManager::GetInstance().CreateAstcBatchOnDemand(rdbPredicate, requestId, pid);
}

void ThumbnailService::CancelAstcBatchTask(int32_t requestId, pid_t pid)
{
    ThumbnailReadyManager::GetInstance().CancelAstcBatchTask(requestId, pid);
}

void ThumbnailService::UpdateAstcWithNewDateTaken(const std::string &fileId, const std::string &newDateTaken,
    const std::string &formerDateTaken)
{
    ThumbnailData data;
    data.dateTaken = newDateTaken;
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .row = fileId,
        .dateTaken = formerDateTaken
    };

    IThumbnailHelper::AddThumbnailGenerateTask(IThumbnailHelper::UpdateAstcDateTaken,
        opts, data, ThumbnailTaskType::BACKGROUND, ThumbnailTaskPriority::HIGH);
}

int32_t ThumbnailService::CheckCloudThumbnailDownloadFinish()
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (!ThumbnailUtils::CheckCloudThumbnailDownloadFinish(rdbStore)) {
        return E_CLOUD_THUMBNAIL_NOT_DOWNLOAD_FINISH;
    }
    return E_OK;
}

static void UpdateThumbnailReadyToFailed(ThumbRdbOpt &opts, std::string id)
{
    if (opts.store == nullptr || id.empty()) {
        return;
    }

    ValuesBucket values;
    int changedRows;
    values.PutLong(PhotoColumn::PHOTO_THUMBNAIL_READY,
        static_cast<int64_t>(ThumbnailReady::GENERATE_THUMB_RETRY));
    int32_t err = opts.store->Update(changedRows, opts.table, values, string(CONST_MEDIA_DATA_DB_ID) + " = ?",
        vector<string> { id });
    CHECK_AND_PRINT_LOG(err == NativeRdb::E_OK, "RdbStore Update failed! %{public}d", err);
}

static bool IsAstcChangeOldKeyToNewKeySuccess(std::shared_ptr<MediaLibraryKvStore> &monthKvStore,
    std::shared_ptr<MediaLibraryKvStore> &yearKvStore, const std::string &oldKey, const std::string &newKey)
{
    if (oldKey.compare(newKey) == 0) {
        MEDIA_INFO_LOG("OldKey: %{public}s is same to newKey", oldKey.c_str());
        return true;
    }
    std::vector<uint8_t> monthValue;
    std::vector<uint8_t> yearValue;
    if (yearKvStore->Query(newKey, yearValue) == E_OK) {
        MEDIA_INFO_LOG("NewKey Astc exists, fileID %{public}s", newKey.c_str());
        monthKvStore->Delete(oldKey);
        yearKvStore->Delete(oldKey);
        return true;
    }
    bool isChangeKeySuccess = true;
    if (monthKvStore->Query(oldKey, monthValue) != E_OK || monthKvStore->Insert(newKey, monthValue) != E_OK ||
        monthKvStore->Delete(oldKey) != E_OK) {
        MEDIA_ERR_LOG("MonthValue update failed, fileID %{public}s", newKey.c_str());
        isChangeKeySuccess = false;
    }
    if (yearKvStore->Query(oldKey, yearValue) != E_OK || yearKvStore->Insert(newKey, yearValue) != E_OK ||
        yearKvStore->Delete(oldKey) != E_OK) {
        MEDIA_ERR_LOG("YearValue update failed, fileID %{public}s", newKey.c_str());
        isChangeKeySuccess = false;
    }
    return isChangeKeySuccess;
}

void ThumbnailService::AstcChangeKeyFromDateAddedToDateTaken()
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "RdbStorePtr is null");
    vector<ThumbnailData> infos;
    if (!ThumbnailUtils::QueryOldKeyAstcInfos(rdbStore, PhotoColumn::PHOTOS_TABLE, infos)) {
        return;
    }
    MEDIA_INFO_LOG("Old key astc data size: %{public}d", static_cast<int>(infos.size()));
    if (infos.empty()) {
        return;
    }
    ThumbRdbOpt opts = {
        .store = rdbStore,
        .table = PhotoColumn::PHOTOS_TABLE,
    };

    auto monthKvStore = MediaLibraryKvStoreManager::GetInstance()
        .GetKvStore(KvStoreRoleType::OWNER, KvStoreValueType::MONTH_ASTC);
    CHECK_AND_RETURN_LOG(monthKvStore != nullptr, "Init month kvStore failed");
    auto yearKvStore = MediaLibraryKvStoreManager::GetInstance()
        .GetKvStore(KvStoreRoleType::OWNER, KvStoreValueType::YEAR_ASTC);
    CHECK_AND_RETURN_LOG(yearKvStore != nullptr, "Init year kvStore failed");
    for (size_t i = 0; i < infos.size(); i++) {
        std::string oldKey;
        std::string newKey;
        if (!MediaFileUtils::GenerateKvStoreKey(infos[i].id, infos[i].dateAdded, oldKey) ||
            !MediaFileUtils::GenerateKvStoreKey(infos[i].id, infos[i].dateTaken, newKey)) {
            continue;
        }
        if (!IsAstcChangeOldKeyToNewKeySuccess(monthKvStore, yearKvStore, oldKey, newKey)) {
            monthKvStore->Delete(oldKey);
            yearKvStore->Delete(oldKey);
            UpdateThumbnailReadyToFailed(opts, infos[i].id);
        }
    }
    MEDIA_INFO_LOG("PerformKvStoreChangeKeyTask End");
}

void ThumbnailService::UpdateCurrentStatusForTask(const bool &currentStatusForTask)
{
    currentStatusForTask_ = currentStatusForTask;
}

bool ThumbnailService::GetCurrentStatusForTask()
{
    return currentStatusForTask_;
}

void ThumbnailService::NotifyTempStatusForReady(const int32_t &currentTemperatureLevel)
{
    ThumbnailReadyManager::GetInstance().NotifyTempStatusForReady(currentTemperatureLevel);
}

int32_t ThumbnailService::GetCurrentTemperatureLevel()
{
    return currentTemperatureLevel_;
}

void ThumbnailService::CheckLcdSizeAndUpdateStatus()
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE
    };
    int32_t err = ThumbnailGenerateHelper::CheckLcdSizeAndUpdateStatus(opts);
    CHECK_AND_PRINT_LOG(err == E_OK, "CheckLcdSizeAndUpdateStatus failed: %{public}d", err);
}

int32_t ThumbnailService::RepairExifRotateBackground()
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE
    };
    int32_t err = ThumbnailGenerateHelper::RepairExifRotateBackground(opts);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "RepairNoExifRotateBackground failed : %{public}d", err);
    return E_OK;
}

int32_t ThumbnailService::FixThumbnailExifRotateAfterDownloadAsset(const std::string &fileId,
    bool needDeleteFromVisionTables)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .fileId = fileId,
    };
    int err = ThumbnailGenerateHelper::FixThumbnailExifRotateAfterDownloadAsset(opts, needDeleteFromVisionTables);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "FixThumbnailExifRotateAfterDownloadAsset failed, err: %{public}d", err);
    return E_OK;
}

int32_t ThumbnailService::CreateAstcOnlyDownloadThm(const string &id, bool isCloudInsertTaskPriorityHigh)
{
    if (!isCloudInsertTaskPriorityHigh && !currentStatusForTask_) {
        return E_CLOUD_NOT_SUITABLE_FOR_TASK;
    }
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .fileId = id,
    };

    int err = ThumbnailGenerateHelper::CreateAstcOnlyDownloadThm(opts, isCloudInsertTaskPriorityHigh);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "CreateAstcOnlyDownloadThm failed : %{public}d", err);
    return E_OK;
}

int32_t ThumbnailService::RegenerateAstcBackground()
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE
    };
    int32_t err = ThumbnailGenerateHelper::RegenerateAstcBackground(opts);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "RegenerateAstcBackground failed : %{public}d", err);
    return E_OK;
}

int32_t ThumbnailService::SyncRegenerateAstcWithLocal(const std::string &id)
{
    ThumbRdbOpt opts = {
        .store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore(),
        .table = PhotoColumn::PHOTOS_TABLE,
        .fileId = id,
    };
    int32_t err = ThumbnailGenerateHelper::SyncRegenerateAstcWithLocal(opts);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "SyncRegenerateAstcWithLocal failed : %{public}d", err);
    return E_OK;
}

// FileManager缩略图生成相关实现
namespace {
    // SP存储相关常量
    const std::string FILE_MANAGER_THUMB_TASK_SP = "/data/storage/el2/base/preferences/file_manager_thumb_task_sp.xml";
    const std::string THUMB_TASK_FILE_ID_PREFIX = "thumb_task_file_id_";

    // 温度和电量控制常量
    const int32_t PROPER_DEVICE_TEMPERATURE_LEVEL_43 = 3;
    const int32_t PROPER_DEVICE_TEMPERATURE_LEVEL_37 = 2;
    const int32_t PROPER_DEVICE_BATTERY_CAPACITY_THUMBNAIL = 20; // 20%电量阈值
    const int32_t PROPER_DEVICE_BATTERY_CAPACITY_RESTORE = 30; // 30%电量恢复阈值

    // FileManager缩略图生成任务数据结构
    struct FileManagerThumbnailTaskData : public AsyncTaskData {
        std::string fileId;
        std::string path;
        std::shared_ptr<MediaLibraryRdbStore> rdbStore;
        Size screenSize;

        FileManagerThumbnailTaskData(const std::string &id, const std::string &p,
            std::shared_ptr<MediaLibraryRdbStore> store, const Size &size)
            : fileId(id), path(p), rdbStore(store), screenSize(size) {}
    };

    // 检查温电量条件是否符合缩略图生成要求（实时生成：>=43度或<=20%电量停止）
    bool CheckTemperatureBatteryConditionForRealtime()
    {
#ifdef HAS_THERMAL_MANAGER_PART
        auto &thermalMgrClient = PowerMgr::ThermalMgrClient::GetInstance();
        int32_t temperatureLevel = static_cast<int32_t>(thermalMgrClient.GetThermalLevel());
        if (temperatureLevel > PROPER_DEVICE_TEMPERATURE_LEVEL_43) {
            MEDIA_INFO_LOG("Temperature level %{public}d exceeds 43, stop thumbnail generation", temperatureLevel);
            return false;
        }
#endif

#ifdef HAS_BATTERY_MANAGER_PART
        auto &batteryClient = PowerMgr::BatterySrvClient::GetInstance();
        int32_t batteryCapacity = batteryClient.GetCapacity();
        if (batteryCapacity <= PROPER_DEVICE_BATTERY_CAPACITY_THUMBNAIL) {
            MEDIA_INFO_LOG("Battery capacity %{public}d below 20, stop thumbnail generation", batteryCapacity);
            return false;
        }
#endif

        return true;
    }

    // 通过fileId从数据库查询对应的data路径
    std::string GetFilePathFromDb(const std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr,
        const std::string &fileId)
    {
        if (rdbStorePtr == nullptr) {
            MEDIA_ERR_LOG("GetFilePathFromDb failed: rdbStorePtr is nullptr");
            return "";
        }
        if (!all_of(fileId.begin(), fileId.end(), ::isdigit)) {
            MEDIA_ERR_LOG("GetFilePathFromDb failed: invalid fileId");
            return "";
        }

        // 查询MEDIA_FILE_PATH（data路径）
        std::vector<std::string> columns = { MediaColumn::MEDIA_FILE_PATH };
        NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
        predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
        auto resultSet = rdbStorePtr->Query(predicates, columns);
        if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("GetFilePathFromDb failed: query database error, fileId: %{public}s", fileId.c_str());
            return "";
        }

        std::string path = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
        if (path.empty()) {
            MEDIA_WARN_LOG("GetFilePathFromDb: path is empty, fileId: %{public}s", fileId.c_str());
        }
        return path;
    }

    // 检查温电量恢复条件（<=37度且>30%电量恢复）
    bool CheckTemperatureBatteryRestoreCondition()
    {
#ifdef HAS_THERMAL_MANAGER_PART
        auto &thermalMgrClient = PowerMgr::ThermalMgrClient::GetInstance();
        int32_t temperatureLevel = static_cast<int32_t>(thermalMgrClient.GetThermalLevel());
        if (temperatureLevel > PROPER_DEVICE_TEMPERATURE_LEVEL_37) {
            MEDIA_INFO_LOG("Temperature level %{public}d exceeds 37, not ready to restore", temperatureLevel);
            return false;
        }
#endif

#ifdef HAS_BATTERY_MANAGER_PART
        auto &batteryClient = PowerMgr::BatterySrvClient::GetInstance();
        int32_t batteryCapacity = batteryClient.GetCapacity();
        if (batteryCapacity <= PROPER_DEVICE_BATTERY_CAPACITY_RESTORE) {
            MEDIA_INFO_LOG("Battery capacity %{public}d%% not above 30%%, not ready to restore", batteryCapacity);
            return false;
        }
#endif

        return true;
    }

    // 保存缩略图生成任务到SP
    void SaveThumbnailTaskToSP(const std::string &fileId)
    {
        int32_t errCode = 0;
        auto prefs = NativePreferences::PreferencesHelper::GetPreferences(FILE_MANAGER_THUMB_TASK_SP, errCode);
        if (prefs == nullptr) {
            MEDIA_ERR_LOG("Failed to get preferences for thumbnail task, errCode: %{public}d", errCode);
            return;
        }

        std::string key = THUMB_TASK_FILE_ID_PREFIX + fileId;
        prefs->PutString(key, fileId);
        prefs->Flush();
        MEDIA_INFO_LOG("Saved thumbnail task to SP, fileId: %{public}s", fileId.c_str());
    }

    // 从SP移除缩略图生成任务
    void RemoveThumbnailTaskFromSP(const std::string &fileId)
    {
        int32_t errCode = 0;
        auto prefs = NativePreferences::PreferencesHelper::GetPreferences(FILE_MANAGER_THUMB_TASK_SP, errCode);
        if (prefs == nullptr) {
            MEDIA_ERR_LOG("Failed to get preferences for thumbnail task, errCode: %{public}d", errCode);
            return;
        }

        std::string key = THUMB_TASK_FILE_ID_PREFIX + fileId;
        prefs->Delete(key);
        prefs->Flush();
        MEDIA_INFO_LOG("Removed thumbnail task from SP, fileId: %{public}s", fileId.c_str());
    }

    // 异步缩略图生成任务执行函数
    void FileManagerThumbnailTaskExecutor(AsyncTaskData *data)
    {
        if (data == nullptr) {
            MEDIA_ERR_LOG("Thumbnail task data is nullptr");
            return;
        }

        FileManagerThumbnailTaskData *taskData = static_cast<FileManagerThumbnailTaskData *>(data);
        MEDIA_INFO_LOG("Start executing FileManager thumbnail generate task, fileId: %{public}s",
            taskData->fileId.c_str());

        // 执行前再次检查温电量条件
        if (!CheckTemperatureBatteryConditionForRealtime()) {
            MEDIA_INFO_LOG("Temperature or battery condition not met, save task to SP, fileId: %{public}s",
                taskData->fileId.c_str());
            SaveThumbnailTaskToSP(taskData->fileId);
            return;
        }

        // 从SP中删除file_id
        RemoveThumbnailTaskFromSP(taskData->fileId);

        // 生成缩略图（只生成小缩略图，不生成LCD）
        std::string uri = PhotoColumn::PHOTO_URI_PREFIX + taskData->fileId;

        ThumbRdbOpt opts = {
            .store = taskData->rdbStore,
            .path = taskData->path,
            .table = PhotoColumn::PHOTOS_TABLE,
            .row = taskData->fileId,
            .dateTaken = "",
            .dateModified = "",
            .fileUri = uri,
            .screenSize = taskData->screenSize
        };

        // 构建ThumbnailData
        ThumbnailData thumbnailData;
        ThumbnailUtils::GetThumbnailInfo(opts, thumbnailData);
        thumbnailData.needResizeLcd = false; // 不生成LCD
        thumbnailData.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
        thumbnailData.genThumbScene = GenThumbScene::ADD_OR_UPDATE_MEDIA;

        // 记录开始生成统计
        ThumbnailUtils::RecordStartGenerateStats(
            thumbnailData.stats, GenerateScene::LOCAL, LoadSourceType::LOCAL_PHOTO);

        // 使用IThumbnailHelper::DoCreateThumbnail只生成小缩略图
        IThumbnailHelper::DoCreateThumbnail(opts, thumbnailData);
        int32_t ret = ThumbnailGenerationPostProcess::PostProcess(thumbnailData, opts);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("Failed to create thumbnail for fileId: %{public}s, ret: %{public}d",
                taskData->fileId.c_str(), ret);
        } else {
            MEDIA_INFO_LOG("Successfully created thumbnail for fileId: %{public}s", taskData->fileId.c_str());
        }

        // 记录耗时并上报
        ThumbnailUtils::RecordCostTimeAndReport(thumbnailData.stats);
    }
} // namespace

#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
// FileManager新增图片触发生成缩略图接口
int32_t ThumbnailService::CreateThumbnailForFileManager(const ThumbnailInfo &fileInfo)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR,
        "rdbStore is nullptr, fileId: %{public}d", fileInfo.fileId);
    return FileManagerThumbnailHelper::CreateThumbnailForFileManager(fileInfo, rdbStore);
}

// 温度电量恢复后从SP读取任务继续执行
void ThumbnailService::RestoreFileManagerThumbnailTasks()
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "rdbStore is nullptr");
    FileManagerThumbnailHelper::StartAsyncRestoreTasks(rdbStore);
}

// 充电优化模式下，息屏充电条件满足后从专用SP恢复任务（绑中小核执行）
void ThumbnailService::RestoreChargingOptimizedThumbnailTasks()
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "rdbStore is nullptr");
    FileManagerThumbnailHelper::StartAsyncRestoreChargingTasks(rdbStore);
}
#endif
// LCOV_EXCL_STOP
} // namespace Media
} // namespace OHOS
