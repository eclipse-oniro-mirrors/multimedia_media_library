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

#include "medialibrary_transcode_data_aging_operation.h"

#include <algorithm>
#include <chrono>
#include <dirent.h>
#include <memory>
#include <mutex>
#include <sstream>
#include <sys/stat.h>

#include "cloud_media_asset_manager.h"
#include "dfx_utils.h"
#include "directory_ex.h"
#include "file_asset.h"
#include "heif_transcoding_check_utils.h"
#include "live_photo_4d_transcode_operations.h"
#include "live_photo_4d_transcode_record.h"
#include "live_photo_4d_transcode_service.h"
#include "map_operation_flag.h"
#include "media_app_uri_permission_column.h"
#include "media_column.h"
#include "media_exif.h"
#include "media_file_utils.h"
#include "media_file_uri.h"
#include "media_log.h"
#include "media_pure_file_utils.h"
#include "media_scanner_manager.h"
#include "media_unique_number_column.h"
#include "medialibrary_album_operations.h"
#include "medialibrary_async_worker.h"
#include "medialibrary_audio_operations.h"
#include "medialibrary_bundle_manager.h"
#include "medialibrary_command.h"
#include "medialibrary_common_utils.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_data_manager_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_errno.h"
#include "medialibrary_object_utils.h"
#include "medialibrary_inotify.h"
#include "medialibrary_notify.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdb_transaction.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_tracer.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_urisensitive_operations.h"
#include "media_privacy_manager.h"
#include "mimetype_utils.h"
#include "multistages_capture_manager.h"
#include "permission_utils.h"
#include "photo_album_column.h"
#include "rdb_errno.h"
#include "rdb_predicates.h"
#include "rdb_store.h"
#include "rdb_utils.h"
#include "result_set_utils.h"
#include "thumbnail_service.h"
#include "uri_permission_manager_client.h"
#include "userfile_manager_types.h"
#include "value_object.h"
#include "values_bucket.h"
#include "medialibrary_formmap_operations.h"
#include "medialibrary_vision_operations.h"
#include "dfx_manager.h"
#include "dfx_const.h"
#include "moving_photo_file_utils.h"
#include "userfilemgr_uri.h"
#include "medialibrary_album_fusion_utils.h"
#include "unique_fd.h"
#include "data_secondary_directory_uri.h"
#include "medialibrary_restore.h"
#include "cloud_sync_helper.h"
#include "refresh_business_name.h"
#include "background_cloud_batch_selected_file_processor.h"
#include "cloud_media_dao_utils.h"
#include "media_file_manager_temp_file_aging_task.h"
#include "media_edit_utils.h"
#include "transcode_compatible_info_operations.h"

using namespace std;
using namespace OHOS::NativeRdb;
using namespace OHOS::Media::CloudSync;

namespace OHOS {
namespace Media {
unique_ptr<MediaLibraryTranscodeDataAgingOperation> MediaLibraryTranscodeDataAgingOperation::instance_ = nullptr;
mutex MediaLibraryTranscodeDataAgingOperation::mutex_;
const double TIMER_MULTIPLIER = 60.0;
constexpr int64_t SHARE_UID = 5520;
MediaLibraryTranscodeDataAgingOperation::MediaLibraryTranscodeDataAgingOperation(void)
{
}

MediaLibraryTranscodeDataAgingOperation::~MediaLibraryTranscodeDataAgingOperation(void)
{
    InterruptAgingTmpCompatibleDuplicates();
}

MediaLibraryTranscodeDataAgingOperation* MediaLibraryTranscodeDataAgingOperation::GetInstance()
{
    lock_guard<mutex> lock(mutex_);
    if (instance_ == nullptr) {
        instance_ = make_unique<MediaLibraryTranscodeDataAgingOperation>();
    }
    return instance_.get();
}

int32_t MediaLibraryTranscodeDataAgingOperation::DeleteTranscodePhotos(const std::string &filePath)
{
    CHECK_AND_RETURN_RET_LOG(!filePath.empty(), E_INNER_FAIL, "filePath is empty");

    auto editPath = MediaEditUtils::GetEditDataDirForCloud(filePath);
    CHECK_AND_RETURN_RET_LOG(!editPath.empty(), E_INNER_FAIL, "editPath is empty");

    auto transcodeFile = editPath + "/transcode.jpg";
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(transcodeFile), E_OK, "Transcode photo is not exists");

    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::DeleteFile(transcodeFile), E_INNER_FAIL,
        "Failed to delete transcode photo");
    MEDIA_INFO_LOG("Successfully deleted transcode photo, path: %{public}s", transcodeFile.c_str());
    return E_OK;
}

void MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(const std::string &filePath,
    const std::string &fileId, const std::string functionName)
{
    auto ret = DeleteTranscodePhotos(filePath);
    CHECK_AND_RETURN_LOG(ret == E_OK, "Failed to delete transcode photo, in function %{public}s:",
        functionName.c_str());
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "rdbStore is null, in function %{public}s:", functionName.c_str());
    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, fileId);
    ValuesBucket updateValues;
    updateValues.PutLong(PhotoColumn::PHOTO_TRANSCODE_TIME, 0);
    updateValues.PutLong(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE, 0);
    updateValues.PutLong(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, 0);
    updateCmd.SetValueBucket(updateValues);
    int32_t rowId = 0;
    int32_t result = rdbStore->Update(updateCmd, rowId);
    CHECK_AND_RETURN_LOG(result == NativeRdb::E_OK && rowId > 0,
        "Update TransCodePhoto failed. Result %{public}d, in function %{public}s:", result, functionName.c_str());
    MEDIA_INFO_LOG("Successfully delete transcode info, in function %{public}s:", functionName.c_str());
    return;
}

string LocationValueToString(double value)
{
    string result = "";
    double positiveValue = value;
    if (value < 0.0) {
        positiveValue = 0.0 - value;
    }

    int degrees = static_cast<int32_t>(positiveValue);
    result = result + to_string(degrees) + ", ";
    positiveValue -= static_cast<double>(degrees);
    positiveValue *= TIMER_MULTIPLIER;
    int minutes = static_cast<int32_t>(positiveValue);
    result = result + to_string(minutes) + ", ";
    positiveValue -= static_cast<double>(minutes);
    positiveValue *= TIMER_MULTIPLIER;
    result = result + to_string(positiveValue);
    return result;
}

void MediaLibraryTranscodeDataAgingOperation::ModifyTransCodeFileExif(const ExifType type, const std::string &path,
    const TransCodeExifInfo &exifInfo, const std::string &functionName)
{
    string transCodePath = MediaEditUtils::GetTransCodePath(path);
    MEDIA_DEBUG_LOG("transCodePath path is %{public}s", transCodePath.c_str());
    if (!MediaPureFileUtils::IsFileExists(transCodePath)) {
        MEDIA_DEBUG_LOG("transCodePath path is not exists.");
        return;
    }
    uint32_t err = 0;
    SourceOptions opts;
    string extension = MediaFileUtils::GetExtensionFromPath(transCodePath);
    opts.formatHint = "image/" + extension;
    std::unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(transCodePath, opts, err);
    bool cond = (err != 0 || imageSource == nullptr);
    CHECK_AND_RETURN_LOG(!cond, "Failed to obtain image source, err = %{public}d", err);
    switch (type) {
        case ExifType::EXIF_USER_COMMENT: {
            err = imageSource->ModifyImageProperty(0, PHOTO_DATA_IMAGE_USER_COMMENT,
                exifInfo.userComment, transCodePath);
            CHECK_AND_PRINT_LOG(err == 0, "modify transCode file property user comment failed");
            break;
        }
        case ExifType::EXIF_ORIENTATION: {
            err = imageSource->ModifyImageProperty(0, PHOTO_DATA_IMAGE_ORIENTATION,
                exifInfo.orientation, transCodePath);
            CHECK_AND_PRINT_LOG(err == 0, "modify transCode file property orientation failed");
            break;
        }
        case ExifType::EXIF_GPS: {
            uint32_t ret = imageSource->ModifyImageProperty(0, PHOTO_DATA_IMAGE_GPS_LONGITUDE,
                LocationValueToString(exifInfo.longitude), path);
            CHECK_AND_PRINT_LOG(ret == E_OK, "modify transCode file property longitude failed");

            ret = imageSource->ModifyImageProperty(0, PHOTO_DATA_IMAGE_GPS_LONGITUDE_REF,
                exifInfo.longitude > 0.0 ? "E" : "W", path);
            CHECK_AND_PRINT_LOG(ret == E_OK, "modify transCode file property longitude ref failed");

            ret = imageSource->ModifyImageProperty(0, PHOTO_DATA_IMAGE_GPS_LATITUDE,
                LocationValueToString(exifInfo.latitude), path);
            CHECK_AND_PRINT_LOG(ret == E_OK, "modify transCode file property latitude failed");

            ret = imageSource->ModifyImageProperty(0, PHOTO_DATA_IMAGE_GPS_LATITUDE_REF,
                exifInfo.latitude > 0.0 ? "N" : "S", path);
            CHECK_AND_PRINT_LOG(ret == E_OK, "modify transCode file property latitude ref failed");
            break;
        }
        default:
            MEDIA_ERR_LOG("No such exif type");
            return;
    }
    MEDIA_INFO_LOG("Successfully modify transcode file exif, in function %{public}s:", functionName.c_str());
    return;
}

static bool IsHighPixelPicture(int32_t width, int32_t height)
{
    if (IsHighPixel(width, height)) {
        return true;
    }
    return false;
}

static bool NeedTranscodeHighPixelPicture(int32_t width, int32_t height)
{
    if (IsHighPixelPicture(width, height)) {
        string clientBundle = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
        CompatibleInfo compatibleInfo;
        auto ret = TranscodeCompatibleInfoOperation::QueryCompatibleInfo(clientBundle, compatibleInfo);
        if (ret == E_OK && compatibleInfo.highResolution != -1) {
            return compatibleInfo.highResolution == 0;
        }
        if (PermissionUtils::IsSystemApp()) {
            return false;
        }
        if (HeifTranscodingCheckUtils::CanSupportedHighPixelPicture(clientBundle, HighPixelType::PIXEL_200)) {
            return false;
        }
        MEDIA_INFO_LOG("NeedTranscodeHighPixelPicture need transcode");
        return true;
    }
    return false;
}

static bool IsUriTranscoded(std::shared_ptr<FileAsset> &fileAsset, const string &inputUri, const string &newPath)
{
    if (inputUri.empty()) {
        return false;
    }
    if (MediaFileUtils::GetExtensionFromPath(fileAsset->GetPath()) !=
        MediaFileUtils::GetExtensionFromPath(inputUri)) {
        fileAsset->SetPath(newPath);
        return false;
    }
    return true;
}

/**
 * @brief 子弹时间 4D 兜底视频访问判断：命中时将 fileAsset 路径改写为兜底视频并推进状态机
 *
 * 判定链（全部命中才兜底）：
 * 1. 动图视频请求（movphotooprntype=open_video 链路）
 * 2. 只读模式（写模式不改写）
 * 3. fileAsset 中 4D 转码字段有效（exist_livephoto_4d_compatible_duplicate=1 且 file_active 有效；
 *    4D 字段随 GetFileAssetByUri 一次查询带出，免独立 DB 查询）
 * 4. 24h 老化窗口内（时钟回拨按过期处理）
 * 5. 调用方包名在 4D 黑名单内（黑名单内才兜底）
 * 6. 兜底视频文件物理存在
 *
 * @param fileAsset 资产（path 可能已被动图视频请求改写为 .mp4 子路径）
 * @param mode 打开模式
 * @param isMovingPhotoVideo 是否为动图视频请求（movphotooprntype=open_video 链路）
 * @param photoPath 照片原始路径（调用方在 path 改写前保存；兜底目录由照片路径派生）
 * @return true=已改写为兜底视频路径（调用方直接返回），false=不命中（走原 HEIF 兜底逻辑）
 */
static bool TryLivePhoto4dFallback(std::shared_ptr<FileAsset> &fileAsset,
    const std::string &mode, bool isMovingPhotoVideo, const std::string &photoPath)
{
    // 仅动图视频请求场景才做 4D 兜底；图片请求走原 HEIF 兜底（transcode.jpg）
    if (!isMovingPhotoVideo) {
        return false;
    }
    constexpr int64_t cleanupThresholdMs = 24LL * 60 * 60 * 1000;
    // 1. 只读模式 + 入参校验
    if (fileAsset == nullptr || mode != MEDIA_FILEMODE_READONLY || photoPath.empty()) {
        return false;
    }
    int32_t fileId = fileAsset->GetId();
    if (fileId <= 0) {
        return false;
    }
    // 2. 4D 转码字段校验（随 fileAsset 一次查询带出）：须已生成（existDuplicate=1）
    //    且 file_active=VALID（有效未消费，单次生成单次生效；已消费/失败为 INVALID 不放行）
    if (fileAsset->GetExistLivePhoto4dCompatibleDuplicate() != 1 ||
        fileAsset->GetLivePhoto4dTranscodeFileActive() != static_cast<int32_t>(LivePhoto4dFileActive::VALID)) {
        return false;
    }
    // 3. 24h 老化窗口：超期/时钟回拨不兜底，等待清理任务处理
    int64_t transcodeTime = fileAsset->GetLivePhoto4dTranscodeTime();
    if (transcodeTime <= 0) {
        return false;
    }
    auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (nowMs < transcodeTime || nowMs - transcodeTime >= cleanupThresholdMs) {
        MEDIA_INFO_LOG("TryLivePhoto4dFallback expired, fileId=%{public}d", fileId);
        return false;
    }
    // 4. 4D 支持能力校验：CanSupportedLivePhoto4d 返回 true=应用支持 4D（无需兜底，直接原样返回）；
    //    返回 false=应用不支持 4D（在黑名单内）→ 需要兜底转码
    string clientBundle = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    if (HeifTranscodingCheckUtils::CanSupportedLivePhoto4d(clientBundle)) {
        MEDIA_INFO_LOG("TryLivePhoto4dFallback bundle supports 4d, no fallback, bundle=%{public}s",
            clientBundle.c_str());
        return false;
    }
    // 5. 兜底视频路径（.editData/<照片相对路径>/livephoto_4d_transcode_video.mp4）与物理存在校验
    string editDataDir = MediaEditUtils::GetEditDataDirForCloud(photoPath);
    static const string duplicateVideoName = "livephoto_4d_transcode_video.mp4";
    string fallbackPath = editDataDir + "/" + duplicateVideoName;
    if (!MediaPureFileUtils::IsFileExists(fallbackPath)) {
        MEDIA_INFO_LOG("TryLivePhoto4dFallback video not exist, fileId=%{public}d", fileId);
        return false;
    }
    // 6. 命中：改写路径 + 推进 file_active 状态机（VALID→ACCESSED_VIDEO）
    MEDIA_INFO_LOG("TryLivePhoto4dFallback hit, fileId=%{public}d, fallback=%{private}s",
        fileId, fallbackPath.c_str());
    fileAsset->SetPath(fallbackPath);
    LivePhoto4dTranscodeService::GetInstance().MarkFileAccessed(fileId);
    return true;
}

int32_t MediaLibraryTranscodeDataAgingOperation::SetTranscodeUriToFileAsset(std::shared_ptr<FileAsset> &fileAsset,
    const std::string &mode, const bool isHeif, const string &inputUri, bool isMovingPhotoVideo,
    const string &photoPath)
{
    // 子弹时间 4D 兜底视频优先判断：命中则改写路径并直接返回，不走后续 HEIF/transcode.jpg 逻辑
    if (TryLivePhoto4dFallback(fileAsset, mode, isMovingPhotoVideo, photoPath)) {
        return E_OK;
    }
    CHECK_AND_RETURN_RET_INFO_LOG(IPCSkeleton::GetCallingUid() != SHARE_UID, E_INNER_FAIL, "share support heif");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INNER_FAIL, "fileAsset is nullptr");
    CHECK_AND_RETURN_RET_LOG(mode == MEDIA_FILEMODE_READONLY, E_INNER_FAIL,
        "mode is not read only, fileAsset uri: %{public}s", fileAsset->GetUri().c_str());
    bool isHighPixel = IsHighPixelPicture(fileAsset->GetWidth(), fileAsset->GetHeight());
    bool isHeifType = (fileAsset->GetMimeType() == "image/heif" || fileAsset->GetMimeType() == "image/heic");
    CHECK_AND_RETURN_RET_INFO_LOG(isHighPixel || isHeifType, E_INNER_FAIL, "not high, not heif");
    auto mediaLibraryBundleManager = MediaLibraryBundleManager::GetInstance();
    CHECK_AND_RETURN_RET_LOG(mediaLibraryBundleManager != nullptr, E_INVALID_VALUES,
        "MediaLibraryBundleManager::GetInstance() returned nullptr");
    string clientBundle = mediaLibraryBundleManager->GetClientBundleName();
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetExistCompatibleDuplicate(), E_INNER_FAIL,
        "SetTranscodeUriToFileAsset compatible duplicate is not exist, fileAsset uri: %{public}s",
        fileAsset->GetUri().c_str());
    string path = MediaEditUtils::GetEditDataDirForCloud(fileAsset->GetPath());
    CHECK_AND_RETURN_RET_LOG(!path.empty(), E_INNER_FAIL,
        "Get edit data dir path failed, fileAsset uri: %{public}s", fileAsset->GetUri().c_str());
    string newPath = path + "/transcode.jpg";
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists((newPath)), E_INNER_FAIL, "transcode.jpg is not exist");
    
    CHECK_AND_RETURN_RET_LOG(IsUriTranscoded(fileAsset, inputUri, newPath), E_OK, "fileAsset uri is transcoded");
    
    auto transcodeMode = HeifTranscodingCheckUtils::CheckTranscodeMode(clientBundle, isHighPixel, isHeifType);
    CHECK_AND_RETURN_RET_INFO_LOG(transcodeMode != TranscodeMode::CURRENT,
        E_INNER_FAIL, "CheckTranscodeMode is CURRENT, bundleName: %{public}s", clientBundle.c_str());

    if (transcodeMode == TranscodeMode::COMPATIBLE) {
        MEDIA_INFO_LOG("CheckTranscodeMode is COMPATIBLE, bundleName: %{public}s", clientBundle.c_str());
        if (!isHighPixel) {
            CHECK_AND_RETURN_RET_LOG(!isHeif, E_INNER_FAIL, "Is support heif");
        }
        fileAsset->SetPath(newPath);
        return E_OK;
    }

    if (!NeedTranscodeHighPixelPicture(fileAsset->GetWidth(), fileAsset->GetHeight())) {
        if (!isHeifType) {
            MEDIA_INFO_LOG("Display name is not heif, filePath: %{private}s", path.c_str());
            return E_INNER_FAIL;
        }
        CHECK_AND_RETURN_RET_LOG(!isHeif, E_INNER_FAIL, "Is support heif uri:%{public}s", fileAsset->GetUri().c_str());
        CHECK_AND_RETURN_RET_LOG(HeifTranscodingCheckUtils::CanSupportedCompatibleDuplicate(clientBundle),
            E_INNER_FAIL, "clientBundle support heif, fileAsset uri: %{public}s", fileAsset->GetUri().c_str());
    }
    fileAsset->SetPath(newPath);
    return E_OK;
}

void MediaLibraryTranscodeDataAgingOperation::DoTranscodeDfx(const int32_t &type, TranscodeType transcodeType)
{
    MEDIA_INFO_LOG("medialibrary open transcode file success");
    auto dfxManager = DfxManager::GetInstance();
    CHECK_AND_RETURN_LOG(dfxManager != nullptr, "DfxManager::GetInstance() returned nullptr");
    dfxManager->HandleTranscodeAccessTime(ACCESS_MEDIALIB, transcodeType);
}

static int32_t GetExpiredCount(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore, int64_t threshold)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, 0, "[HeifDup] rdbStore is nullptr");

    const std::string sql = R"(SELECT COUNT(1) AS expired_count FROM Photos
        WHERE transcode_time > 0 and transcode_time < ?)";
    std::vector<NativeRdb::ValueObject> params = { threshold };
    auto resultSet = rdbStore->QuerySql(sql, params);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK, 0,
        "[HeifDup] Query dup size, resultSet is nullptr or empty.");

    return GetInt32Val("expired_count", resultSet);
}

int32_t MediaLibraryTranscodeDataAgingOperation::AgingTmpCompatibleDuplicate(int32_t fileId,
    const std::string &filePath)
{
    CHECK_AND_RETURN_RET_LOG(!filePath.empty(), E_INNER_FAIL, "[HeifDup] filePath is empty");
    auto result = MediaLibraryTranscodeDataAgingOperation::DeleteTranscodePhotos(filePath);
    CHECK_AND_RETURN_RET_LOG(result == E_OK, result, "[HeifDup] Failed to delete transcode photo");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_INNER_FAIL, "[HeifDup] Failed to get rdbStore.");

    const std::string updateSql = R"(Update Photos SET transcode_time = 0, trans_code_file_size = 0,
        exist_compatible_duplicate = 0 where file_id =)" + std::to_string(fileId);
    result = rdbStore->ExecuteSql(updateSql);
    CHECK_AND_RETURN_RET_LOG(result == NativeRdb::E_OK, E_INNER_FAIL, "[HeifDup] Failed to update rdb");
    return result;
}

static int32_t GetExistsDupSize(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore,
    int32_t &totalCount, int64_t &totalSize)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_INNER_FAIL, "[HeifDup] rdbStore is nullptr");

    const std::string sql = R"(SELECT SUM(trans_code_file_size) AS total_size, COUNT(1) AS total_count FROM Photos
        WHERE exist_compatible_duplicate = 1)";
    auto resultSet = rdbStore->QuerySql(sql);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK, E_INNER_FAIL,
        "[HeifDup] Query dup size, resultSet is nullptr or empty.");

    totalCount = GetInt32Val("total_count", resultSet);
    if (totalCount > 0) {
        totalSize = GetInt64Val("total_size", resultSet);
    }
    return E_OK;
}

void MediaLibraryTranscodeDataAgingOperation::AgingTmpCompatibleDuplicatesThread()
{
    constexpr int64_t transcodeTimeThreshold = 24 * 60 * 60 * 1000;  // 24 hours in milliseconds
    constexpr int32_t batchSize = 100; // Number of photos to process in each batch
    const std::string querySql = R"(SELECT file_id, data, trans_code_file_size FROM Photos
        WHERE transcode_time > 0 and transcode_time < ? LIMIT ?)";

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "[HeifDup] Failed to get rdbStore");

    // transcode_time < current_Time - 24 hours
    int64_t threshold = MediaFileUtils::UTCTimeMilliSeconds() - transcodeTimeThreshold;
    int32_t expiredCount = GetExpiredCount(rdbStore, threshold);
    CHECK_AND_RETURN_INFO_LOG(expiredCount > 0, "[HeifDup] No duplicate transcode photos to delete");

    int32_t totalCount = 0;
    int64_t totalSize = 0;
    CHECK_AND_RETURN(GetExistsDupSize(rdbStore, totalCount, totalSize) == E_OK);

    int dealCnt = 0;
    int64_t dealSize = 0;
    int32_t queryTimes = static_cast<int32_t>(ceil(static_cast<double>(expiredCount) / batchSize));
    for (int32_t i = 0; i < queryTimes; i++) {
        std::vector<NativeRdb::ValueObject> params = { threshold, batchSize };
        auto resultSet = rdbStore->QuerySql(querySql, params);
        CHECK_AND_RETURN_INFO_LOG(resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK,
            "[HeifDup] Have no transcode photos to delete.");

        do {
            int32_t id = GetInt32Val(MediaColumn::MEDIA_ID, resultSet);
            std::string path = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
            auto ret = AgingTmpCompatibleDuplicate(id, std::move(path));
            CHECK_AND_CONTINUE(ret == E_OK);

            int64_t size = GetInt64Val(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE, resultSet);
            dealCnt++;
            dealSize += size;
            MEDIA_INFO_LOG("[HeifDup] expired: %{public}d, aged: %{public}d", expiredCount, dealCnt);
        } while (resultSet->GoToNextRow() == NativeRdb::E_OK && isAgingDup_.load());

        CHECK_AND_EXECUTE(resultSet == nullptr, resultSet->Close());
        CHECK_AND_BREAK(isAgingDup_.load());
    }
    HeifAgingStatistics heifAgingStatistics;
    heifAgingStatistics.transcodeFileNum = static_cast<uint32_t>(totalCount);
    heifAgingStatistics.transcodeTotalSize = static_cast<uint64_t>(totalSize);
    heifAgingStatistics.agingFileNum = static_cast<uint32_t>(dealCnt);
    heifAgingStatistics.agingTotalSize = static_cast<uint64_t>(dealSize);
    DfxReporter::reportHeifAgingStatistics(heifAgingStatistics);
}

void MediaLibraryTranscodeDataAgingOperation::AgingTmpCompatibleDuplicates()
{
    MEDIA_INFO_LOG("[HeifDup] Start to delete transcode photos in background thread.");
    std::lock_guard<std::mutex> lock(agingMutex_);
    CHECK_AND_RETURN_INFO_LOG(!isAgingDup_.load(), "[HeifDup] AgingTmpCompatibleDuplicatesThread is running.");
    if (agingThread_.joinable()) {
        agingThread_.join();
    }
    isAgingDup_.store(true);
    agingThread_ = std::thread([this] {
        AgingTmpCompatibleDuplicatesThread();
        isAgingDup_.store(false);
    });
}

void MediaLibraryTranscodeDataAgingOperation::InterruptAgingTmpCompatibleDuplicates()
{
    std::lock_guard<std::mutex> lock(agingMutex_);
    isAgingDup_.store(false);
    if (agingThread_.joinable() && agingThread_.get_id() != std::this_thread::get_id()) {
        agingThread_.join();
    }
    MEDIA_INFO_LOG("[HeifDup] Interrupt delete transcode photos is called.");
}

} // namespace Media
} // namespace OHOS
