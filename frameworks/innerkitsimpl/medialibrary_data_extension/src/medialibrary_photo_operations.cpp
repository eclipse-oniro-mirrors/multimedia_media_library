/*
 * Copyright (C) 2023 Huawei Device Co., Ltd.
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

#include "medialibrary_photo_operations.h"

#include <grp.h>
#include <mutex>
#include <regex>
#include <unordered_set>
#include "album_plugin_base.h"
#include "c2pa_utils.h"
#include "directory_ex.h"
#include "duplicate_photo_operation.h"
#include "file_utils.h"
#include "map_operation_flag.h"
#include "media_analysis_helper.h"
#include "image_packer.h"
#include "local_enhancement_manager.h"
#include "media_change_effect.h"
#include "media_exif.h"
#include "media_pure_file_utils.h"
#include "media_values_bucket_utils.h"
#include "medialibrary_album_helper.h"
#include "medialibrary_album_fusion_utils.h"
#include "metadata_extractor.h"
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
#include "medialibrary_analysis_album_operations.h"
#include "medialibrary_vision_operations.h"
#endif
#include "medialibrary_album_operations.h"
#include "medialibrary_asset_operations.h"
#include "medialibrary_bundle_manager.h"
#include "medialibrary_data_manager_utils.h"
#include "medialibrary_json_operation.h"
#include "medialibrary_notify.h"
#include "medialibrary_object_utils.h"
#include "medialibrary_tracer.h"
#include "mimetype_utils.h"
#include "multistages_camera_capture_manager.h"
#include "multistages_capture_manager.h"
#include "multistages_moving_photo_capture_manager.h"
#include "multistages_video_capture_manager.h"
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
#include "enhancement_manager.h"
#endif
#include "parameters.h"
#include "permission_utils.h"
#ifdef MEDIALIBRARY_FEATURE_CUSTOM_RESTORE
#include "photo_custom_restore_operation.h"
#endif
#include "result_set_utils.h"
#include "thumbnail_service.h"
#include "medialibrary_formmap_operations.h"
#include "dfx_manager.h"
#include "dfx_reporter.h"
#include "dfx_utils.h"
#include "moving_photo_file_utils.h"
#include "hi_audit.h"
#include "video_composition_callback_imp.h"

#include "shooting_mode_column.h"
#include "refresh_business_name.h"
#include "medialibrary_bundle_manager.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include "lake_file_operations.h"
#include "file_scan_utils.h"
#include "task_coordinator.h"
#include "operation_persistence.h"
#include "consistency_check_manager.h"
#else
#include "scanner_utils.h"
#endif
#include "burst_dao.h"
#include "camera_character_types.h"
#include "medialibrary_notify_new.h"
#include "multistages_capture_notify_info.h"
#include "operation/medialibrary_transcode_data_aging_operation.h"
#include "multistages_capture_notify.h"
#include "medialibrary_data_manager.h"
#include "cloud_media_define.h"
#include "cloud_media_common.h"
#include "thumbnail_utils.h"
#include "media_edit_utils.h"
#include "media_string_utils.h"
#include "media_path_utils.h"
#include "scan_config_builder.h"
#include "heif_transcoding_check_utils.h"
#include "file_manager_asset_operations.h"
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
#include "media_file_access_utils.h"
#endif
#include "file_asset.h"
#include "media_duplicate_checker_utils.h"
#include "photo_file_utils.h"
#include "mediatool_uri.h"
#include "file_parser.h"
#include "media_values_bucket_utils.h"
#include "medialibrary_rdb_helper.h"
#include "medialibrary_rdb_operations.h"
#include "last_visit_time_manager.h"
#include "medialibrary_unistore_manager.h"
#include "media_manage_share_permission_check.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_enable_checker.h"
#include "account_manager.h"
#include <variant>
#endif


using namespace OHOS::DataShare;
using namespace std;
using namespace OHOS::NativeRdb;
using namespace OHOS::RdbDataShareAdapter;
//LCOV_EXCL_START
namespace OHOS {
namespace Media {
static const string ANALYSIS_HAS_DATA = "1";
const string PHOTO_ALBUM_URI_PREFIX_V0 = "file://media/PhotoAlbum/";
const string FILE_MANAGER_BUNDLE_NAME = "com." + AlbumPlugin::BRAND_NAME + ".hmos.filemanager";
constexpr int SAVE_PHOTO_WAIT_MS = 300;
constexpr int TASK_NUMBER_MAX = 5;

constexpr int32_t BATCH_SIZE = 200;
constexpr int32_t CROSS_POLICY_ERR = 18;
constexpr int32_t ORIENTATION_0 = 1;
constexpr int32_t ORIENTATION_90 = 6;
constexpr int32_t ORIENTATION_180 = 3;
constexpr int32_t ORIENTATION_270 = 8;
constexpr int32_t OFFSET = 5;
constexpr int32_t ZERO_ASCII = '0';
constexpr int32_t ORIGIN_VIDEO = 0;
constexpr int32_t XT_ORIGIN_VIDEO = 1;
constexpr int32_t XT_EFFECT_VIDEO = 2;
constexpr int64_t FIXED_PADDING_BYTES = 1024;
constexpr int32_t HIGH_PIXEL_SIDE = 12 * 1024;
constexpr int32_t PHONE_8G_CPU_NUMS = 8;
constexpr int32_t INVALID_DURATION = -1;
const std::string SET_LOCATION_KEY = "set_location";
const std::string SET_LOCATION_VALUE = "1";
const std::string SPECIAL_EDIT_COMPATIBLE_FORMAT = "system";
const std::string SPECIAL_EDIT_FORMAT_VERSION = "1.0";
const std::string SPECIAL_EDIT_EDIT_DATA = "";
const std::string SPECIAL_EDIT_APP_ID = "com.ohos.photos";
const std::string DEBUG_CAMERA_EDIT_DATA = "persist.multimedia.debug_camera_edit_data";
const std::string DEFAULT_CAMERA_EDIT_DATA_VALUE = "0";
static const string IS_ORIGINAL_IMAGE_RESOURCE = "is_original_image_resource";
static const string ORIGINAL_IMAGE_RESOURCE = "1";
const bool PROCESS_TRANSCODE_SIZE = false;
static const std::string ORIGIN_VIDEO_STR = "1";
static const std::string CONTAIN_ADD_RESOURCE_FALSE = "0";
static const std::string CONTAIN_ADD_RESOURCE_TRUE = "1";
static const std::string IS_CAPTURE = "is_capture";

const int32_t PACKOPTION_QUALITY = 90;
const int32_t PACKOPTION_QUALITY_HEIF = 95;
const int32_t PACKOPTION_FULL_QUALITY = 100;

// 单批 IN 数量控制在 30000 (配合谓词附加条件仍低于 SQLITE_MAX_VARIABLE_NUMBER=32766) ，
// 防止 IN 条件超限导致整批查询/更新失败
static constexpr size_t TRASH_PHOTOS_BATCH_SIZE = 30000;

enum ImageFileType : int32_t {
    JPEG = 1,
    HEIF = 2
};

const std::string MULTI_USER_URI_FLAG = "user=";

const std::string MIME_TYPE_JPEG = "image/jpeg";

const std::string MIME_TYPE_HEIF = "image/heif";

const std::string EXTENSION_JPEG = ".jpg";

const std::string EXTENSION_HEIF = ".heic";

const std::string LAKE_PATH_PREFIX = "/storage/media/local/files/Docs/HO_DATA_EXT_MISC";

const std::string EDITDATA_CAMERA = "/editdata_camera";

const std::unordered_map<ImageFileType, std::string> IMAGE_FILE_TYPE_MAP = {
    {JPEG, MIME_TYPE_JPEG},
    {HEIF, MIME_TYPE_HEIF},
};

const std::unordered_map<ImageFileType, std::string> IMAGE_EXTENSION_MAP = {
    {JPEG, EXTENSION_JPEG},
    {HEIF, EXTENSION_HEIF},
};
shared_ptr<PhotoEditingRecord> PhotoEditingRecord::instance_ = nullptr;
mutex PhotoEditingRecord::mutex_;
std::mutex MediaLibraryPhotoOperations::saveCameraPhotoMutex_;
std::condition_variable MediaLibraryPhotoOperations::condition_;
std::string MediaLibraryPhotoOperations::lastPhotoId_ = "default";

const std::vector<std::string> CAMERA_BUNDLE_NAMES = {
    "com.huawei.hmos.camera"
};

struct DeleteBehaviorParams {
    map<string, string> displayNames;
    map<string, string> albumNames;
    map<string, string> ownerAlbumIds;
    map<string, int32_t> mediaTypes;
};

struct TrashSceneInfo {
    bool hasBurstCover = false;
};

static void DetectTrashScene(shared_ptr<NativeRdb::ResultSet> &resultSet, TrashSceneInfo &sceneInfo)
{
    if (!sceneInfo.hasBurstCover) {
        int32_t burstCoverLevel = GetInt32Val(PhotoColumn::PHOTO_BURST_COVER_LEVEL, resultSet);
        string burstKey = GetStringVal(PhotoColumn::PHOTO_BURST_KEY, resultSet);
        int32_t subtype = GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet);
        if (burstCoverLevel == static_cast<int32_t>(BurstCoverLevelType::COVER)
            && subtype == static_cast<int32_t>(PhotoSubType::BURST) && !burstKey.empty()) {
            sceneInfo.hasBurstCover = true;
        }
    }
}

class DeleteBehaviorTaskData : public AsyncTaskData {
public:
    DeleteBehaviorTaskData() = default;
    ~DeleteBehaviorTaskData() override = default;

    std::string bundleName_;
    vector<string> notifyUris_;
    int32_t updatedRows_;
};

int32_t MediaLibraryPhotoOperations::Create(MediaLibraryCommand &cmd)
{
    switch (cmd.GetApi()) {
        case MediaLibraryApi::API_10:
            return CreateV10(cmd);
        case MediaLibraryApi::API_OLD:
            return CreateV9(cmd);
        default:
            MEDIA_ERR_LOG("get api failed");
            return E_FAIL;
    }
}

int32_t MediaLibraryPhotoOperations::DeleteCache(MediaLibraryCommand& cmd)
{
    string uriString = cmd.GetUriStringWithoutSegment();
    CHECK_AND_RETURN_RET(MediaStringUtils::StartsWith(uriString, PhotoColumn::PHOTO_CACHE_URI_PREFIX),
        E_INVALID_VALUES);

    string fileName = uriString.substr(PhotoColumn::PHOTO_CACHE_URI_PREFIX.size());
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CheckDisplayName(fileName) == E_OK, E_INVALID_URI,
        "Check fileName failed, fileName=%{private}s", fileName.c_str());
    string cacheDir = GetAssetCacheDir();
    string path = cacheDir + "/" + fileName;
    if (!MediaFileUtils::DeleteFile(path)) {
        MEDIA_ERR_LOG("Delete cache file failed, errno: %{public}d, uri: %{private}s", errno, uriString.c_str());
        return E_HAS_FS_ERROR;
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::Delete(MediaLibraryCommand& cmd)
{
    // delete file in .cache
    if (MediaStringUtils::StartsWith(cmd.GetUri().ToString(), PhotoColumn::PHOTO_CACHE_URI_PREFIX)) {
        return DeleteCache(cmd);
    }

    string fileId = cmd.GetOprnFileId();
    vector<string> columns = {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_RELATIVE_PATH,
        PhotoColumn::MEDIA_TYPE
    };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(*(cmd.GetAbsRdbPredicates()),
        cmd.GetOprnObject(), columns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_FILEID, "Get fileAsset failed, fileId: %{private}s",
        fileId.c_str());
    int32_t deleteRow = DeletePhoto(fileAsset, cmd.GetApi());
    CHECK_AND_RETURN_RET_LOG(deleteRow >= 0, deleteRow, "delete photo failed, deleteRow=%{public}d", deleteRow);

    return deleteRow;
}

static int32_t GetAlbumTypeSubTypeById(const string &albumId, PhotoAlbumType &type, PhotoAlbumSubType &subType)
{
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, albumId);
    vector<string> columns = { PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumColumns::ALBUM_SUBTYPE };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("album id %{private}s is not exist", albumId.c_str());
        return E_INVALID_ARGUMENTS;
    }
    CHECK_AND_RETURN_RET_LOG(resultSet->GoToFirstRow() == NativeRdb::E_OK, E_INVALID_ARGUMENTS,
        "album id is not exist");
    type = static_cast<PhotoAlbumType>(GetInt32Val(PhotoAlbumColumns::ALBUM_TYPE, resultSet));
    subType = static_cast<PhotoAlbumSubType>(GetInt32Val(PhotoAlbumColumns::ALBUM_SUBTYPE, resultSet));
    resultSet->Close();
    return E_SUCCESS;
}

static int32_t GetPredicatesByAlbumId(const string &albumId, RdbPredicates &predicates)
{
    PhotoAlbumType type;
    PhotoAlbumSubType subType;
    CHECK_AND_RETURN_RET_LOG(GetAlbumTypeSubTypeById(albumId, type, subType) == E_SUCCESS, E_INVALID_ARGUMENTS,
        "invalid album uri");

    if ((!PhotoAlbum::CheckPhotoAlbumType(type)) || (!PhotoAlbum::CheckPhotoAlbumSubType(subType))) {
        MEDIA_ERR_LOG("album id %{private}s type:%d subtype:%d", albumId.c_str(), type, subType);
        return E_INVALID_ARGUMENTS;
    }

    if (PhotoAlbum::IsUserPhotoAlbum(type, subType)) {
        CHECK_AND_RETURN_RET_LOG(MediaLibraryDataManagerUtils::IsNumber(albumId),
            E_INVALID_ARGUMENTS, "invalid album id: %{public}s", albumId.c_str());
        PhotoAlbumColumns::GetUserAlbumPredicates(stoi(albumId), predicates, false);
        return E_SUCCESS;
    }

    if (PhotoAlbum::IsSourceAlbum(type, subType)) {
        CHECK_AND_RETURN_RET_LOG(MediaLibraryDataManagerUtils::IsNumber(albumId),
            E_INVALID_ARGUMENTS, "invalid album id: %{public}s", albumId.c_str());
        PhotoAlbumColumns::GetSourceAlbumPredicates(stoi(albumId), predicates, false);
        return E_SUCCESS;
    }

    if ((type != PhotoAlbumType::SYSTEM) || (subType == PhotoAlbumSubType::USER_GENERIC) ||
        (subType == PhotoAlbumSubType::ANY)) {
        MEDIA_ERR_LOG("album id %{private}s type:%d subtype:%d", albumId.c_str(), type, subType);
        return E_INVALID_ARGUMENTS;
    }
    PhotoAlbumColumns::GetSystemAlbumPredicates(subType, predicates, false);
    return E_SUCCESS;
}

static bool GetValidOrderClause(const DataSharePredicates &predicate, string &clause)
{
    constexpr int32_t FIELD_IDX = 0;
    vector<OperationItem> operations;
    const auto &items = predicate.GetOperationList();
    int32_t count = 0;
    clause = "ROW_NUMBER() OVER (ORDER BY ";
    for (const auto &item : items) {
        if (item.operation != ORDER_BY_ASC && item.operation != ORDER_BY_DESC) {
            continue;
        }
        if (item.singleParams.empty()) {
            MEDIA_ERR_LOG("OrderBy singleParams is empty, operation: %{public}d", static_cast<int32_t>(item.operation));
            continue;
        }
        count++;
        if (count > 1) { // past the first OrderBy clause
            clause += ", ";
        }
        if (item.operation == ORDER_BY_ASC) {
            clause += static_cast<string>(item.GetSingle(FIELD_IDX)) + " ASC";
        } else if (item.operation == ORDER_BY_DESC) {
            clause += static_cast<string>(item.GetSingle(FIELD_IDX)) + " DESC";
        }
    }
    clause += ") as " + string(CONST_PHOTO_INDEX);

    return (count > 0);
}

static bool AppendValidOrderClause(MediaLibraryCommand &cmd, RdbPredicates &predicates, const string &photoId)
{
    constexpr int32_t FIELD_IDX = 0;
    const auto &items = cmd.GetDataSharePred().GetOperationList();
    int32_t count = 0;
    string dateType;
    string comparisonOperator;
    for (const auto &item : items) {
        if (item.singleParams.empty()) {
            MEDIA_ERR_LOG("OrderBy singleParams is empty, operation: %{public}d", static_cast<int32_t>(item.operation));
            continue;
        }
        if (item.operation == ORDER_BY_ASC) {
            count++;
            dateType = static_cast<string>(item.GetSingle(FIELD_IDX)) == MediaColumn::MEDIA_DATE_TAKEN ?
                MediaColumn::MEDIA_DATE_TAKEN : MediaColumn::MEDIA_DATE_ADDED;
            comparisonOperator = " <= ";
        } else if (item.operation == ORDER_BY_DESC) {
            count++;
            dateType = static_cast<string>(item.GetSingle(FIELD_IDX)) == MediaColumn::MEDIA_DATE_TAKEN ?
                MediaColumn::MEDIA_DATE_TAKEN : MediaColumn::MEDIA_DATE_ADDED;
            comparisonOperator = " >= ";
        }
    }
    string columnName = " (" + dateType + ", " + MediaColumn::MEDIA_ID + ") ";
    string value = " (SELECT " + dateType + ", " + MediaColumn::MEDIA_ID + " FROM " +
        PhotoColumn::PHOTOS_TABLE + " WHERE " + MediaColumn::MEDIA_ID + " = " + photoId + " AND " +
        MediaColumn::MEDIA_DATE_TRASHED + " = 0 AND " + MediaColumn::MEDIA_HIDDEN + " = 0 AND " +
        PhotoColumn::PHOTO_IS_TEMP + " = 0 AND " + MediaColumn::MEDIA_TIME_PENDING + " = 0 ) ";
    string whereClause = predicates.GetWhereClause();
    whereClause += " AND " + columnName + comparisonOperator + value;
    predicates.SetWhereClause(whereClause);

    // only support orderby with one item
    return (count == 1);
}

static shared_ptr<NativeRdb::ResultSet> HandleAlbumIndexOfUri(MediaLibraryCommand &cmd, const string &photoId,
    const string &albumId)
{
    string orderClause;
    CHECK_AND_RETURN_RET_LOG(GetValidOrderClause(cmd.GetDataSharePred(), orderClause), nullptr, "invalid orderby");
    vector<string> columns;
    columns.push_back(orderClause);
    columns.push_back(MediaColumn::MEDIA_ID);
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    CHECK_AND_RETURN_RET_LOG(GetPredicatesByAlbumId(albumId, predicates) == E_SUCCESS, nullptr, "invalid album uri");
    return MediaLibraryRdbOperations::GetIndexOfUri(predicates, columns, photoId);
}

shared_ptr<NativeRdb::ResultSet> MediaLibraryPhotoOperations::HandleIndexOfUri(
    MediaLibraryCommand &cmd, RdbPredicates &predicates, const string &photoId, const string &albumId)
{
    CHECK_AND_RETURN_RET(albumId.empty(), HandleAlbumIndexOfUri(cmd, photoId, albumId));
    string indexClause = " COUNT(*) as " + string(CONST_PHOTO_INDEX);
    vector<string> columns;
    columns.push_back(indexClause);
    predicates.And()->EqualTo(
        PhotoColumn::PHOTO_SYNC_STATUS, std::to_string(static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE)));
    predicates.And()->EqualTo(
        PhotoColumn::PHOTO_CLEAN_FLAG, std::to_string(static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN)));
    CHECK_AND_RETURN_RET_LOG(AppendValidOrderClause(cmd, predicates, photoId), nullptr, "invalid orderby");
    return MediaLibraryRdbOperations::GetIndexOfUriForPhotos(predicates, columns, photoId);
}

static int32_t QueryAnalysisAlbumById(const string &albumId, PhotoAlbumSubType &subType, string &albumName)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "rdbStore is nullptr!");
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, albumId);
    vector<string> columns = { PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumColumns::ALBUM_NAME };
    auto resultSet = rdbStore->QueryByStep(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("Analysis album id %{public}s is not exist", albumId.c_str());
        return E_INVALID_ARGUMENTS;
    }
    CHECK_AND_RETURN_RET_LOG(resultSet->GoToFirstRow() == NativeRdb::E_OK, E_INVALID_ARGUMENTS,
        "Analysis album id %{public}s is not exist", albumId.c_str());
    subType = static_cast<PhotoAlbumSubType>(GetInt32Val(PhotoAlbumColumns::ALBUM_SUBTYPE, resultSet));
    albumName = GetStringVal(PhotoAlbumColumns::ALBUM_NAME, resultSet);
    resultSet->Close();
    return E_SUCCESS;
}

shared_ptr<NativeRdb::ResultSet> MediaLibraryPhotoOperations::HandleAnalysisIndex(MediaLibraryCommand &cmd,
    const string &photoId, const string &albumId)
{
    string orderClause;
    CHECK_AND_RETURN_RET_LOG(GetValidOrderClause(cmd.GetDataSharePred(), orderClause), nullptr, "invalid orderby");
    CHECK_AND_RETURN_RET_LOG(albumId.size() > 0, nullptr, "null albumId");
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    PhotoAlbumSubType albumSubtype;
    string albumName;
    CHECK_AND_RETURN_RET_LOG(QueryAnalysisAlbumById(albumId, albumSubtype, albumName) == E_SUCCESS, nullptr,
        "invalid analysis album id: %{public}s", albumId.c_str());
    MediaLibraryAlbumHelper::GetAnalysisAlbumPredicates(atoi(albumId.c_str()), albumSubtype,
        albumName, predicates, false);
    if (albumSubtype == PhotoAlbumSubType::PORTRAIT) {
        predicates.GroupBy({MediaColumn::MEDIA_ID});
    }
    vector<string> columns;
    columns.push_back(orderClause);
    columns.push_back(MediaColumn::MEDIA_ID);
    return MediaLibraryRdbOperations::GetIndexOfUri(predicates, columns, photoId);
}

#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
static bool AdaptMediatoolPathItem(DataShare::OperationItem &item, int32_t &accountId, bool &changed)
{
    if (item.operation != DataShare::EQUAL_TO && item.operation != DataShare::LIKE) {
        return true;
    }
    if (item.singleParams.empty()) {
        return true;
    }
    const auto field = std::get_if<std::string>(&item.singleParams[0]);
    if (field == nullptr || *field != MediaColumn::MEDIA_FILE_PATH) {
        return true;
    }
    CHECK_AND_RETURN_RET_LOG(item.singleParams.size() >= 2, false, "Missing mediatool path value");
    auto path = std::get_if<std::string>(&item.singleParams[1]);
    CHECK_AND_RETURN_RET_LOG(path != nullptr, false, "Invalid mediatool path value type");
    const auto cloudPhoto = MediaPathUtils::GetDir(MediaPathType::CLOUD_PHOTO, AdaptAccount::NO);
    CHECK_AND_RETURN_RET_LOG(!cloudPhoto.empty() && MediaStringUtils::StartsWith(*path, cloudPhoto),
        false, "Invalid compatible cloud photo path");
    if (accountId == -1) {
        CHECK_AND_RETURN_RET_LOG(AccountManager::GetInstance().GetForegroundAccountId(accountId) && accountId > 0,
            false, "Failed to get account for mediatool path query");
    }
    auto accountPath = MediaPathUtils::AppendAccountId(*path, accountId);
    CHECK_AND_RETURN_RET_LOG(accountPath != *path && MediaPathUtils::CheckAccountId(accountPath, accountId),
        false, "Failed to convert mediatool query path");
    *path = accountPath;
    changed = true;
    return true;
}

static bool AdaptMediatoolPathPredicates(DataShare::DataSharePredicates &predicates)
{
    auto operations = predicates.GetOperationList();
    int32_t accountId = -1;
    bool changed = false;
    for (auto &item : operations) {
        if (!AdaptMediatoolPathItem(item, accountId, changed)) {
            return false;
        }
    }
    if (!changed) {
        return true;
    }
    // Never discard separate SQL conditions when rebuilding structured predicates.
    CHECK_AND_RETURN_RET_LOG(predicates.GetWhereClause().empty() && predicates.GetWhereArgs().empty() &&
        predicates.GetOrder().empty(), false, "Mixed mediatool query conditions are not supported");
    auto settingMode = predicates.GetSettingMode();
    predicates = DataShare::DataSharePredicates(operations);
    predicates.SetSettingMode(settingMode);
    return true;
}
#endif

shared_ptr<NativeRdb::ResultSet> MediaLibraryPhotoOperations::Query(
    MediaLibraryCommand &cmd, const vector<string> &columns)
{
    auto queryPredicates = cmd.GetDataSharePred();
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    if (cmd.GetOprnType() == OperationType::TOOL_QUERY_BY_DISPLAY_NAME &&
        AccountEnableChecker::IsMultiAccountEnabled()) {
        CHECK_AND_RETURN_RET_LOG(AdaptMediatoolPathPredicates(queryPredicates), nullptr,
            "Failed to adapt mediatool query path");
    }
#endif
    RdbPredicates predicates = RdbUtils::ToPredicates(queryPredicates, PhotoColumn::PHOTOS_TABLE);
    if (cmd.GetOprnType() == OperationType::INDEX || cmd.GetOprnType() == OperationType::ANALYSIS_INDEX) {
        constexpr int32_t COLUMN_SIZE = 2;
        CHECK_AND_RETURN_RET_LOG(columns.size() >= COLUMN_SIZE, nullptr, "invalid id param");
        constexpr int32_t PHOTO_ID_INDEX = 0;
        constexpr int32_t ALBUM_ID_INDEX = 1;
        string photoId = columns[PHOTO_ID_INDEX];
        string albumId;
        if (!columns[ALBUM_ID_INDEX].empty()) {
            albumId = columns[ALBUM_ID_INDEX];
        }
        if (cmd.GetOprnType() == OperationType::ANALYSIS_INDEX) {
            return HandleAnalysisIndex(cmd, photoId, albumId);
        }
        return MediaLibraryPhotoOperations::HandleIndexOfUri(cmd, predicates, photoId, albumId);
    }
    CHECK_AND_RETURN_RET(cmd.GetOprnType() != OperationType::FIND_DUPLICATE_ASSETS,
        DuplicatePhotoOperation::GetAllDuplicateAssets(predicates, columns));
    CHECK_AND_RETURN_RET(cmd.GetOprnType() != OperationType::FIND_DUPLICATE_ASSETS_TO_DELETE,
        DuplicatePhotoOperation::GetDuplicateAssetsToDelete(predicates, columns));
    CHECK_AND_RETURN_RET(cmd.GetOprnType() != OperationType::UPDATE_SEARCH_INDEX,
        MediaLibraryRdbStore::Query(predicates, columns));
    CHECK_AND_RETURN_RET(cmd.GetOprnType() != OperationType::EDIT_DATA_EXISTS,
        MediaLibraryRdbOperations::QueryEditDataExists(predicates));
    CHECK_AND_RETURN_RET(cmd.GetOprnType() != OperationType::MOVING_PHOTO_VIDEO_READY,
        MediaLibraryRdbOperations::QueryMovingPhotoVideoReady(predicates));
    MediaLibraryRdbUtils::AddQueryIndex(predicates, columns);
    return MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
}

shared_ptr<NativeRdb::ResultSet> MediaLibraryPhotoOperations::QueryGeoPhoto(
    MediaLibraryCommand &cmd, const vector<string> &columns, const DataShare::DataSharePredicates &predicates)
{
    DataShare::DataSharePredicates predicatesCopy = predicates;
    if (cmd.GetTableName() == PhotoColumn::PHOTOS_TABLE &&
        cmd.GetOprnType() == OperationType::QUERY) {
        predicatesCopy.And()->EqualTo(PhotoColumn::PHOTO_IS_SHARED, std::string(0));
    }
    return MediaLibraryRdbStore::QueryWithFilter(RdbUtils::ToPredicates(predicatesCopy, cmd.GetTableName()),
        columns);
}

int32_t MediaLibraryPhotoOperations::Update(MediaLibraryCommand &cmd)
{
    switch (cmd.GetApi()) {
        case MediaLibraryApi::API_10:
            return UpdateV10(cmd);
        case MediaLibraryApi::API_OLD:
            return UpdateV9(cmd);
        default:
            MEDIA_ERR_LOG("get api failed");
            return E_FAIL;
    }

    return E_OK;
}

const static vector<string> PHOTO_COLUMN_VECTOR = {
    PhotoColumn::MEDIA_FILE_PATH,
    PhotoColumn::MEDIA_TYPE,
    PhotoColumn::MEDIA_TIME_PENDING,
    PhotoColumn::PHOTO_SUBTYPE,
    PhotoColumn::PHOTO_COVER_POSITION,
    PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
    PhotoColumn::PHOTO_BURST_COVER_LEVEL,
    PhotoColumn::PHOTO_POSITION,
    MediaColumn::MEDIA_HIDDEN,
    MediaColumn::MEDIA_DATE_TRASHED,
    MediaColumn::MEDIA_SIZE,
    MediaColumn::MEDIA_NAME,
    PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE,
    PhotoColumn::PHOTO_WIDTH,
    PhotoColumn::PHOTO_HEIGHT,
    MediaColumn::MEDIA_MIME_TYPE,
    PhotoColumn::PHOTO_FILE_SOURCE_TYPE,
    PhotoColumn::PHOTO_IS_SHARED,
    PhotoColumn::PHOTO_STORAGE_PATH,
    PhotoColumn::PHOTO_SOUTH_DEVICE_TYPE,
    PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME,
    PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE,
    PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE,
    PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION,
    PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE,
};

bool CheckOpenMovingPhoto(int32_t photoSubType, int32_t effectMode, const string& request)
{
    return photoSubType == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
        (effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY) &&
        request == CONST_SOURCE_REQUEST);
}

static void RefreshLivePhotoCache(const string &movingPhotoImagePath, int64_t movingPhotoSize)
{
    string livePhotoCachePath = MovingPhotoFileUtils::GetLivePhotoCachePath(movingPhotoImagePath);
    if (!MediaPureFileUtils::IsFileExists(livePhotoCachePath)) {
        return;
    }
    size_t livePhotoSize = 0;
    if (!MediaFileUtils::GetFileSize(livePhotoCachePath, livePhotoSize) ||
        static_cast<int64_t>(livePhotoSize) != movingPhotoSize) {
        MEDIA_INFO_LOG("Live photo need update from %{public}ld to %{public}ld",
            static_cast<long>(livePhotoSize), static_cast<long>(movingPhotoSize));
        CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoCachePath),
            "Failed to delete live photo cache, errno: %{public}d", errno);
    }
}

int32_t GetMovingPhotoVideoInputPath(MediaLibraryCommand &cmd, string &inputPath, const string &imagePath, bool isTemp)
{
    string videoTypeStr = cmd.GetQuerySetParam(CONST_VIDEO_TYPE_KEYWORD);
    int32_t videoTypeNum = 0;

    if (videoTypeStr != "") {
        videoTypeNum = std::stoul(videoTypeStr);
    }

    if (videoTypeNum == XT_ORIGIN_VIDEO) {
        inputPath = isTemp ? MediaFileUtils::GetTempOriMovingPhotoVideoPath(imagePath)
            : MediaFileUtils::GetOriMovingPhotoVideoPath(imagePath);
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(
            MediaEditUtils::GetEditDataDirForCloud(imagePath)), E_HAS_FS_ERROR,
                "Can not create dir %{private}s", inputPath.c_str());
    } else {
        inputPath = isTemp ? MediaFileUtils::GetTempMovingPhotoVideoPath(imagePath)
            : MediaFileUtils::GetMovingPhotoVideoPath(imagePath);
        MEDIA_INFO_LOG("GetMovingPhotoVideoInputPath inputPath %{public}s, videoType %{public}d", inputPath.c_str(),
            cmd.GetVideoType());
    }
    MEDIA_INFO_LOG("GetMovingPhotoVideoInputPath inputPath %{public}s, videoType %{public}d",
        inputPath.c_str(), videoTypeNum);
    return E_OK;
}

static int32_t ProcessOpenMovingPhotoVideo(MediaLibraryCommand& cmd,
    shared_ptr<FileAsset>& fileAsset, const string& id, bool& isMovingPhotoVideo, const string& movingPhotoOprnKey)
{
    bool isTemp = movingPhotoOprnKey == CONST_CREATE_MOVING_PHOTO_VIDEO;
    CHECK_AND_RETURN_RET_LOG(CheckOpenMovingPhoto(fileAsset->GetPhotoSubType(),
        fileAsset->GetMovingPhotoEffectMode(), cmd.GetQuerySetParam(CONST_MEDIA_OPERN_KEYWORD)),
        E_INVALID_VALUES,
        "Non-moving photo is requesting moving photo operation, file id: %{public}s, actual subtype: %{public}d",
        id.c_str(), fileAsset->GetPhotoSubType());
    string imagePath = fileAsset->GetPath();
    string realPath = MediaFileAccessUtils::GetAssetRealPath(imagePath);
    if (!realPath.empty() && MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        fileAsset->SetPath(realPath);
        isMovingPhotoVideo = false;
    } else {
        string inputPath = isTemp ? MediaFileUtils::GetTempMovingPhotoVideoPath(imagePath)
        : MediaFileUtils::GetMovingPhotoVideoPath(imagePath);
        fileAsset->SetPath(inputPath);
        isMovingPhotoVideo = true;
    }
    if (movingPhotoOprnKey == CONST_OPEN_MOVING_PHOTO_VIDEO_CLOUD &&
        fileAsset->GetPosition() == static_cast<int32_t>(PhotoPositionType::CLOUD)) {
        fileAsset->SetPath(imagePath);
        isMovingPhotoVideo = false;
    }
    return E_OK;
}

static int32_t ProcessOpenPrivateLivePhoto(shared_ptr<FileAsset>& fileAsset, const string& id)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO),
        E_INVALID_VALUES,
        "Non-moving photo is requesting moving photo operation, file id: %{public}s, actual subtype: %{public}d",
        id.c_str(), fileAsset->GetPhotoSubType());
    string imagePath = fileAsset->GetPath();
    string realPath = MediaFileAccessUtils::GetAssetRealPath(imagePath);
    if (!realPath.empty() && MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        fileAsset->SetPath(realPath);
    } else {
        int64_t movingPhotoSize =
            static_cast<int64_t>(MovingPhotoFileUtils::GetMovingPhotoSize(fileAsset->GetPath()));
        if (fileAsset->GetSize() != movingPhotoSize) {
            MEDIA_WARN_LOG("size of moving photo need scan from %{public}ld to %{public}ld",
                static_cast<long>(fileAsset->GetSize()), static_cast<long>(movingPhotoSize));
            MediaLibraryAssetOperations::ScanFileWithoutAlbumUpdate(fileAsset->GetPath(), false, false, true);
        }
        RefreshLivePhotoCache(fileAsset->GetPath(), movingPhotoSize);
        string livePhotoPath;
        CHECK_AND_RETURN_RET_LOG(MovingPhotoFileUtils::ConvertToLivePhoto(fileAsset->GetPath(),
            fileAsset->GetCoverPosition(), livePhotoPath) == E_OK,
            E_INVALID_VALUES,
            "Failed convert to live photo");
        fileAsset->SetPath(livePhotoPath);
    }
    return E_OK;
}

static int32_t ProcessOpenPrivateMovingPhotoMetadata(shared_ptr<FileAsset>& fileAsset)
{
    string imagePath = fileAsset->GetPath();
    string realPath = MediaFileAccessUtils::GetAssetRealPath(imagePath);
    if (!realPath.empty() && MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        string cacheDir = MovingPhotoFileUtils::GetLivePhotoCacheDir(imagePath);
        CHECK_AND_RETURN_RET_LOG((!cacheDir.empty() && MediaPureFileUtils::CreateDirectory(cacheDir)),
            E_HAS_FS_ERROR, "Failed to create cache directory for extraData, cacheDir: %{private}s",
            DfxUtils::GetSafePath(cacheDir).c_str());
        string extraDataCachePath = cacheDir + "/extradata_livephoto";
        int32_t ret = MovingPhotoFileUtils::ConvertToMovingPhoto(
            realPath, "", "", extraDataCachePath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR, "Failed to convert extraDataCache");
        fileAsset->SetPath(extraDataCachePath);
    } else {
        string extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(imagePath);
        fileAsset->SetPath(extraDataPath);
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ProcessMovingPhotoOprnKey(MediaLibraryCommand& cmd,
    shared_ptr<FileAsset>& fileAsset, const string& id, bool& isMovingPhotoVideo)
{
    string movingPhotoOprnKey = cmd.GetQuerySetParam(CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD);
    if (movingPhotoOprnKey == CONST_OPEN_MOVING_PHOTO_VIDEO || movingPhotoOprnKey == CONST_CREATE_MOVING_PHOTO_VIDEO ||
        movingPhotoOprnKey == CONST_OPEN_MOVING_PHOTO_VIDEO_CLOUD) {
        return ProcessOpenMovingPhotoVideo(cmd, fileAsset, id, isMovingPhotoVideo, movingPhotoOprnKey);
    } else if (movingPhotoOprnKey == CONST_OPEN_PRIVATE_LIVE_PHOTO) {
        return ProcessOpenPrivateLivePhoto(fileAsset, id);
    } else if (movingPhotoOprnKey == CONST_OPEN_PRIVATE_MOVING_PHOTO_METADATA) {
        return ProcessOpenPrivateMovingPhotoMetadata(fileAsset);
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ProcessCinematicVideoOprnKey(MediaLibraryCommand& cmd,
    shared_ptr<FileAsset>& fileAsset, const string& id)
{
    string cinematicVideoOprnKey = cmd.GetQuerySetParam(CONST_MEDIA_CINEMATIC_VIDEO_OPRN_KEYWORD);
    bool isValid = (cinematicVideoOprnKey == CONST_CREATE_CINEMATIC_VIDEO);
    CHECK_AND_RETURN_RET_INFO_LOG(isValid, E_OK,
        "cinematicVideoOprnKey is not valid. cinematicVideoOprnKey: %{public}s", cinematicVideoOprnKey.c_str());

    string videoPath = fileAsset->GetPath();
    MEDIA_INFO_LOG("ProcessCinematicVideoOprnKey videoPath %{private}s", videoPath.c_str());
    string inputPath;
    if (cmd.GetQuerySetParam(CONST_VIDEO_TYPE_KEYWORD) == ORIGIN_VIDEO_STR) {
        inputPath = MediaEditUtils::GetEditDataSourcePath(videoPath);
        string editDataDirPath = MediaEditUtils::GetEditDataDirForCloud(videoPath);
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(editDataDirPath), E_HAS_FS_ERROR,
            "Can not create dir %{private}s", editDataDirPath.c_str());
    } else {
        inputPath = videoPath;
    }
    MEDIA_INFO_LOG("ProcessCinematicVideoOprnKey inputPath %{private}s, videoType %{public}s",
        inputPath.c_str(), cmd.GetQuerySetParam(CONST_VIDEO_TYPE_KEYWORD).c_str());
    fileAsset->SetPath(inputPath);
    return E_OK;
}

static void UpdateLastVisitTime(MediaLibraryCommand &cmd, const string &id)
{
    if (cmd.GetTableName() != PhotoColumn::PHOTOS_TABLE) {
        return;
    }
    // Batch the write through LastVisitTimeManager: per-open UPDATE transactions
    // on the shared rdb connection block concurrent read queries (e.g. GetFileAssetFromDb
    // in other OpenFile requests), which can stall UI sync-binder callers for 100ms+. Batching
    // all open ids of a 2s window into one parameterized UPDATE removes that contention.
    LastVisitTimeManager::GetInstance().MarkVisited(id);
}

static void GetType(string &uri, int32_t &type)
{
    size_t pos = uri.find("type=");
    if (pos != uri.npos) {
        type = uri[pos + OFFSET] - ZERO_ASCII;
    }
}

static bool CheckPermissionToOpenFileAsset(const shared_ptr<FileAsset>& fileAsset)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, false, "File asset is nullptr");

    if (PermissionUtils::IsRootShell()) {
        return true;
    }

    if (fileAsset->GetDateTrashed() > 0) {
        bool cond = (!(PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp() ||
            (PermissionUtils::IsHdcShell() &&
            OHOS::system::GetBoolParameter("const.security.developermode.state", true))));

        CHECK_AND_RETURN_RET_LOG(!cond, false,
            "Non-system app is not allowed to open trashed photo, %{public}d, %{public}d, %{public}d, "
            "%{public}d", PermissionUtils::IsSystemApp(), PermissionUtils::IsNativeSAApp(),
            PermissionUtils::IsHdcShell(),
            OHOS::system::GetBoolParameter("const.security.developermode.state", true));
    }

    if (fileAsset->IsHidden() && fileAsset->GetDateTrashed() == 0) {
        CHECK_AND_RETURN_RET_LOG(PermissionUtils::CheckCallerPermission(PERM_MANAGE_PRIVATE_PHOTOS),
            false, "MANAGE_PRIVATE_PHOTOS permission is required to open hidden photo");
        bool cond = (!(PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp() ||
            (PermissionUtils::IsHdcShell() &&
            OHOS::system::GetBoolParameter("const.security.developermode.state", true))));

        CHECK_AND_RETURN_RET_LOG(!cond, false, "Non-system app is not allowed to open hidden photo,"
            " %{public}d, %{public}d, %{public}d, %{public}d", PermissionUtils::IsSystemApp(),
            PermissionUtils::IsNativeSAApp(), PermissionUtils::IsHdcShell(),
            OHOS::system::GetBoolParameter("const.security.developermode.state", true));

        string bundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
        CHECK_AND_RETURN_RET_LOG(!(bundleName == FILE_MANAGER_BUNDLE_NAME), false,
            "The filemanager application is not allowed to open hidden photo");
    }
    return true;
}

static void SetTranscodeType(std::shared_ptr<FileAsset> &fileAsset, TranscodeType &transcodeType)
{
    int32_t width = fileAsset->GetWidth();
    int32_t height = fileAsset->GetHeight();
    string mimeType = fileAsset->GetMimeType();
    bool isHeif = (mimeType == "image/heic" || mimeType == "image/heif");
    bool isHighPixel = IsHighPixel(width, height);
    if (isHeif) {
        if (isHighPixel) {
            transcodeType = TranscodeType::HIGH_PIXEL_HEIF;
            return;
        }
        transcodeType = TranscodeType::HEIF;
    } else {
        if (isHighPixel) {
            transcodeType = TranscodeType::HIGH_PIXEL;
            return;
        }
        transcodeType = TranscodeType::DEFAULT;
    }
}

bool MediaLibraryPhotoOperations::CheckPermissionToOpenHiddenFileAsset(const shared_ptr<FileAsset>& fileAsset)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, false, "File asset is nullptr");

    if (!(fileAsset->IsHidden() && fileAsset->GetDateTrashed() == 0)) {
        return true;
    }

    CHECK_AND_RETURN_RET_LOG(PermissionUtils::CheckCallerPermission(PERM_MANAGE_PRIVATE_PHOTOS),
        false, "MANAGE_PRIVATE_PHOTOS permission is required to open hidden photo");
    bool cond = (!(PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp() ||
        (PermissionUtils::IsHdcShell() &&
        OHOS::system::GetBoolParameter("const.security.developermode.state", true))));

    CHECK_AND_RETURN_RET_LOG(!cond, false, "Non-system app is not allowed to open hidden photo,"
        " %{public}d, %{public}d, %{public}d, %{public}d", PermissionUtils::IsSystemApp(),
        PermissionUtils::IsNativeSAApp(), PermissionUtils::IsHdcShell(),
        OHOS::system::GetBoolParameter("const.security.developermode.state", true));

    string bundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    CHECK_AND_RETURN_RET_LOG(!(bundleName == FILE_MANAGER_BUNDLE_NAME), false,
        "The filemanager application is not allowed to open hidden photo");
    return true;
}

int32_t MediaLibraryPhotoOperations::Open(MediaLibraryCommand &cmd, const string &mode)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::Open");

    bool isCacheOperation = false;
    int32_t errCode = OpenCache(cmd, mode, isCacheOperation);
    if (errCode != E_OK || isCacheOperation) {
        return errCode;
    }
    bool isSkipEdit = true;
    errCode = OpenEditOperation(cmd, mode, isSkipEdit);
    if (errCode != E_OK || !isSkipEdit) {
        return errCode;
    }
    bool isHeif = cmd.GetQuerySetParam(CONST_PHOTO_TRANSCODE_OPERATION) == CONST_OPRN_TRANSCODE_HEIF;
    string uriString = cmd.GetUriStringWithoutSegment();
    string id = MediaFileUtils::GetIdFromUri(uriString);
    CHECK_AND_RETURN_RET(!uriString.empty() && MediaLibraryDataManagerUtils::IsNumber(id), E_INVALID_URI);
    string pendingStatus = cmd.GetQuerySetParam(MediaColumn::MEDIA_TIME_PENDING);
    string cmdUri = cmd.GetUri().ToString();
    size_t pos = cmdUri.find(MULTI_USER_URI_FLAG);
    string userId = "";
    if (pos != std::string::npos) {
        userId = cmdUri.substr(pos + MULTI_USER_URI_FLAG.length());
        uriString = uriString + "?" + MULTI_USER_URI_FLAG + userId;
    }
    shared_ptr<FileAsset> fileAsset = GetFileAssetByUri(uriString, true, PHOTO_COLUMN_VECTOR, pendingStatus);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_URI,
        "Get FileAsset From Uri Failed, uri:%{public}s", uriString.c_str());
    CHECK_AND_RETURN_RET_LOG(CheckPermissionToOpenFileAsset(fileAsset),
        E_PERMISSION_DENIED, "Open not allowed");
    CHECK_AND_RETURN_RET_LOG(ManageSharePermissionCheck::CheckOpenPermission(fileAsset, mode),
        E_INVALID_VALUES, "invalid values");

    if (fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO) ||
        fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO_V2)) {
        errCode = ProcessCinematicVideoOprnKey(cmd, fileAsset, id);
        CHECK_AND_RETURN_RET(errCode == E_OK, errCode);
    }
    int32_t effectMode = fileAsset->GetMovingPhotoEffectMode();
    int32_t fileSourceType = fileAsset->GetFileSourceType();
    bool isCloseMovingPhotoStatusSharing =  (effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) &&
        (cmd.GetQuerySetParam(CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD) == CONST_SHARE_MOVING_PHOTO) &&
        (fileSourceType == FileSourceType::FILE_MANAGER || fileSourceType == FileSourceType::MEDIA_HO_LAKE);
    bool isMovingPhotoVideo = false;
    // 保存照片原始路径：ProcessMovingPhotoOprnKey 可能将 fileAsset path 改写为动图视频子路径，
    // 子弹时间 4D 兜底目录需基于照片原始路径派生，故在改写前保存
    string originPhotoPath = fileAsset->GetPath();
    errCode = ProcessMovingPhotoOprnKey(cmd, fileAsset, id, isMovingPhotoVideo);
    CHECK_AND_RETURN_RET(errCode == E_OK, errCode);
    UpdateLastVisitTime(cmd, id);
    string uri = cmd.GetUri().ToString();
    int32_t type = -1;
    GetType(uri, type);
    MEDIA_DEBUG_LOG("After spliting, uri is %{public}s, type is %{public}d", uri.c_str(), type);
    bool noNeedWatchNotify = cmd.GetQuerySetParam(CONST_MEDIA_WHETHER_NEED_WATCH_NOTIFY) == CONST_NO_NEED_WATCH_NOTIFY;
    int32_t err = MediaLibraryTranscodeDataAgingOperation::SetTranscodeUriToFileAsset(
        fileAsset, mode, isHeif, uriString, isMovingPhotoVideo, originPhotoPath);
    int32_t ret = E_ERR;
    if (uriString.find(PhotoColumn::PHOTO_URI_PREFIX) != string::npos) {
        ret = OpenAsset(fileAsset, mode, MediaLibraryApi::API_10, isMovingPhotoVideo, type, noNeedWatchNotify);
    } else {
        ret = OpenAsset(fileAsset, mode, cmd.GetApi(), isMovingPhotoVideo, type);
    }
    if (err == 0 && ret >= 0) {
        TranscodeType transcodeType = TranscodeType::DEFAULT;
        SetTranscodeType(fileAsset, transcodeType);
        MediaLibraryTranscodeDataAgingOperation::DoTranscodeDfx(ACCESS_MEDIALIB, transcodeType);
    }
    return ret;
}

static int32_t CheckToolMovingPhotoClose(MediaLibraryCommand &cmd, const shared_ptr<FileAsset> &fileAsset,
    int32_t &movingPhotoVersion, string &extraDataPath)
{
    string operationUri = cmd.GetUri().ToString();
    operationUri = operationUri.substr(0, operationUri.find('?'));
    CHECK_AND_RETURN_RET_LOG(operationUri == CONST_TOOL_CLOSE_PHOTO, E_INVALID_VALUES,
        "Invalid mediatool moving photo close operation, fileId:%{public}d", fileAsset->GetId());
    const ValuesBucket &values = cmd.GetValueBucket();
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetInt(values, CONST_TOOL_MOVING_PHOTO_VERSION,
        movingPhotoVersion) && (movingPhotoVersion == TOOL_MOVING_PHOTO_JPEG_VERSION ||
        movingPhotoVersion == TOOL_MOVING_PHOTO_HEIF_VERSION), E_INVALID_VALUES,
        "Invalid mediatool moving photo version, fileId:%{public}d, version:%{public}d",
        fileAsset->GetId(), movingPhotoVersion);
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetMediaType() == MediaType::MEDIA_TYPE_IMAGE &&
        fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO), E_INVALID_VALUES,
        "Invalid mediatool moving photo subtype, fileId:%{public}d, subtype:%{public}d",
        fileAsset->GetId(), fileAsset->GetPhotoSubType());
    size_t imageSize = 0;
    size_t videoSize = 0;
    string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(fileAsset->GetPath());
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::GetFileSize(fileAsset->GetPath(), imageSize) && imageSize > 0 &&
        MediaFileUtils::GetFileSize(videoPath, videoSize) && videoSize > 0, E_HAS_FS_ERROR,
        "Mediatool moving photo files incomplete, fileId:%{public}d, imageSize:%{public}zu, videoSize:%{public}zu",
        fileAsset->GetId(), imageSize, videoSize);
    extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(fileAsset->GetPath());
    CHECK_AND_RETURN_RET_LOG(!extraDataPath.empty(), E_INVALID_PATH,
        "Invalid mediatool extra data path, fileId:%{public}d", fileAsset->GetId());
    return E_OK;
}

static int32_t CompleteToolMovingPhotoClose(const shared_ptr<FileAsset> &completedAsset,
    const string &extraDataPath, int32_t movingPhotoVersion)
{
    CHECK_AND_RETURN_RET_LOG(completedAsset != nullptr && completedAsset->GetTimePending() == 0 &&
        completedAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO), E_HAS_DB_ERROR,
        "Mediatool moving photo scan result invalid, fileId:%{public}d, requestedVersion:%{public}d",
        completedAsset == nullptr ? -1 : completedAsset->GetId(), movingPhotoVersion);
    uint32_t actualVersion = 0;
    int32_t errCode = MovingPhotoFileUtils::GetExtraDataVersion(extraDataPath, actualVersion);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode,
        "Read mediatool extra data version failed, fileId:%{public}d, ret:%{public}d",
        completedAsset->GetId(), errCode);
    if (actualVersion != static_cast<uint32_t>(movingPhotoVersion)) {
        MEDIA_INFO_LOG("Update mediatool extra data version, fileId:%{public}d, from:%{public}u, to:%{public}d",
            completedAsset->GetId(), actualVersion, movingPhotoVersion);
        errCode = MovingPhotoFileUtils::ModifyExtraDataVersion(extraDataPath,
            static_cast<uint32_t>(movingPhotoVersion));
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode,
            "Update mediatool extra data version failed, fileId:%{public}d, ret:%{public}d",
            completedAsset->GetId(), errCode);
        errCode = MovingPhotoFileUtils::GetExtraDataVersion(extraDataPath, actualVersion);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK && actualVersion == static_cast<uint32_t>(movingPhotoVersion),
            E_HAS_FS_ERROR, "Verify mediatool extra data failed, fileId:%{public}d, ret:%{public}d, version:%{public}u",
            completedAsset->GetId(), errCode, actualVersion);
    }
    MEDIA_INFO_LOG("Mediatool moving photo complete, fileId:%{public}d, version:%{public}u",
        completedAsset->GetId(), actualVersion);
    return errCode;
}

void MediaLibraryPhotoOperations::CompensateToolMovingPhotoClose(const string &uriString,
    const string &pendingStatus, const shared_ptr<FileAsset> &fileAsset,
    const string &extraDataPath, int32_t movingPhotoVersion)
{
    auto completedAsset = GetFileAssetByUri(uriString, true, PHOTO_COLUMN_VECTOR, pendingStatus);
    int32_t completeRet = CompleteToolMovingPhotoClose(completedAsset, extraDataPath,
        movingPhotoVersion);
    if (completeRet != E_OK) {
        MEDIA_ERR_LOG("Mediatool moving photo version compensation failed, fileId:%{public}d, "
            "ret:%{public}d", fileAsset->GetId(), completeRet);
    }
}

int32_t MediaLibraryPhotoOperations::Close(MediaLibraryCommand &cmd)
{
    const ValuesBucket &values = cmd.GetValueBucket();
    string uriString;
    CHECK_AND_RETURN_RET(MediaValuesBucketUtils::GetString(values, CONST_MEDIA_DATA_DB_URI, uriString),
        E_INVALID_VALUES);
    string pendingStatus = cmd.GetQuerySetParam(MediaColumn::MEDIA_TIME_PENDING);

    shared_ptr<FileAsset> fileAsset = GetFileAssetByUri(uriString, true, PHOTO_COLUMN_VECTOR, pendingStatus);
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("Get FileAsset From Uri Failed, uri:%{public}s", uriString.c_str());
        return E_INVALID_URI;
    }
    if (fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::SHARED)) {
        MEDIA_ERR_LOG("This operation is not supported for assets in shared albums");
        return E_SHARE_ASSET_NOT_SUPPORT_PARAM_ERR;
    }

    ValueObject movingPhotoVersionValue;
    bool isToolMovingPhoto = values.GetObject(CONST_TOOL_MOVING_PHOTO_VERSION, movingPhotoVersionValue);
    int32_t movingPhotoVersion = 0;
    string extraDataPath;
    if (isToolMovingPhoto) {
        int32_t ret = CheckToolMovingPhotoClose(cmd, fileAsset, movingPhotoVersion, extraDataPath);
        CHECK_AND_RETURN_RET(ret == E_OK, ret);
    }

    int32_t isSync = 0;
    int32_t errCode = 0;
    if (MediaValuesBucketUtils::GetInt(cmd.GetValueBucket(), CLOSE_CREATE_THUMB_STATUS, isSync) &&
        isSync == CREATE_THUMB_SYNC_STATUS) {
        errCode = CloseAsset(fileAsset, true);
    } else {
        errCode = CloseAsset(fileAsset, false);
    }
    if (errCode != E_OK || !isToolMovingPhoto) {
        if (isToolMovingPhoto) {
            MEDIA_ERR_LOG("Close mediatool moving photo failed, fileId:%{public}d, ret:%{public}d",
                fileAsset->GetId(), errCode);
        }
        return errCode;
    }
    CompensateToolMovingPhotoClose(uriString, pendingStatus, fileAsset, extraDataPath,
        movingPhotoVersion);
    return errCode;
}

static inline void SetPhotoTypeByRelativePath(const string &relativePath, FileAsset &fileAsset)
{
    int32_t subType = static_cast<int32_t>(PhotoSubType::DEFAULT);
    if (relativePath.compare(CONST_CAMERA_PATH) == 0) {
        subType = static_cast<int32_t>(PhotoSubType::CAMERA);
    } else if (relativePath.compare(CONST_SCREEN_RECORD_PATH) == 0 ||
        relativePath.compare(CONST_SCREEN_SHOT_PATH) == 0) {
        subType = static_cast<int32_t>(PhotoSubType::SCREENSHOT);
    }

    fileAsset.SetPhotoSubType(subType);
}

static void SetPhotoSubTypeFromCmd(MediaLibraryCommand &cmd, FileAsset &fileAsset)
{
    int32_t subType = static_cast<int32_t>(PhotoSubType::DEFAULT);
    ValueObject value;
    if (cmd.GetValueBucket().GetObject(PhotoColumn::PHOTO_SUBTYPE, value)) {
        value.GetInt(subType);
    }
    fileAsset.SetPhotoSubType(subType);
    if (fileAsset.GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::BURST)) {
        return;
    }
 
    int32_t burstCoverLevel = static_cast<int32_t>(BurstCoverLevelType::COVER);
    if (cmd.GetValueBucket().GetObject(PhotoColumn::PHOTO_BURST_COVER_LEVEL, value)) {
        value.GetInt(burstCoverLevel);
    }
    fileAsset.SetBurstCoverLevel(burstCoverLevel);
}

static void SetCompressionQualityFromCmd(MediaLibraryCommand &cmd, FileAsset &fileAsset)
{
    int32_t compressionQuality = -1;
    ValueObject value;
    if (cmd.GetValueBucket().GetObject(PhotoColumn::COMPRESSION_QUALITY, value)) {
        value.GetInt(compressionQuality);
    }
    MEDIA_DEBUG_LOG("SetCompressionQualityFromCmd, compressionQuality:%{public}d", compressionQuality);
    fileAsset.SetCompressionQuality(compressionQuality);
}

static void SetSupportLuminanceTransferFromCmd(MediaLibraryCommand &cmd)
{
    int32_t supportLuminanceTransfer = 0;
    ValueObject value;
    if (cmd.GetValueBucket().GetObject(PhotoColumn::SUPPORT_LUMINANCE_TRANSFER, value)) {
        value.GetInt(supportLuminanceTransfer);
    }
    MultiStagesVideoCaptureManager::GetInstance().SetSupportLuminanceTransfer(supportLuminanceTransfer);
    MEDIA_DEBUG_LOG("SetSupportLuminanceTransferFromCmd, supportLuminanceTransfer:%{public}d",
        supportLuminanceTransfer);
}

static void SetC2paConfigInfoFromCmd(MediaLibraryCommand &cmd, FileAsset &fileAsset)
{
    string c2paConfigInfo;
    ValueObject value;
    if (cmd.GetValueBucket().GetObject(PhotoColumn::C2PA_CONFIG_INFO, value)) {
        value.GetString(c2paConfigInfo);
    }
    fileAsset.SetC2paConfigInfo(c2paConfigInfo);
}

static inline void SetCameraShotKeyFromCmd(MediaLibraryCommand &cmd, FileAsset &fileAsset)
{
    string cameraShotKey;
    ValueObject value;
    if (cmd.GetValueBucket().GetObject(PhotoColumn::CAMERA_SHOT_KEY, value)) {
        value.GetString(cameraShotKey);
    }
    fileAsset.SetCameraShotKey(cameraShotKey);
}

static inline int32_t GetCallingUid(MediaLibraryCommand &cmd)
{
    int32_t callingUid = 0;
    ValueObject value;
    if (cmd.GetValueBucket().GetObject(CONST_MEDIA_DATA_CALLING_UID, value)) {
        value.GetInt(callingUid);
    }
    return callingUid;
}

static inline void SetCallingPackageName(MediaLibraryCommand &cmd, FileAsset &fileAsset)
{
    int32_t callingUid = GetCallingUid(cmd);
    if (callingUid == 0) {
        return;
    }
    string bundleName;
    PermissionUtils::GetClientBundle(callingUid, bundleName);
    fileAsset.SetOwnerPackage(bundleName);
    string packageName;
    PermissionUtils::GetPackageName(callingUid, packageName);
    fileAsset.SetPackageName(packageName);
}

int32_t MediaLibraryPhotoOperations::CreateV9(MediaLibraryCommand& cmd)
{
    FileAsset fileAsset;
    ValuesBucket &values = cmd.GetValueBucket();

    string displayName;
    CHECK_AND_RETURN_RET(MediaValuesBucketUtils::GetString(values, PhotoColumn::MEDIA_NAME, displayName),
        E_HAS_DB_ERROR);
    fileAsset.SetDisplayName(displayName);

    string relativePath;
    CHECK_AND_RETURN_RET(MediaValuesBucketUtils::GetString(values, PhotoColumn::MEDIA_RELATIVE_PATH, relativePath),
        E_HAS_DB_ERROR);
    fileAsset.SetRelativePath(relativePath);
    MediaFileUtils::FormatRelativePath(relativePath);

    int32_t mediaType = 0;
    CHECK_AND_RETURN_RET(MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_TYPE, mediaType),
        E_HAS_DB_ERROR);
    fileAsset.SetMediaType(static_cast<MediaType>(mediaType));

    int32_t errCode = CheckRelativePathWithType(relativePath, mediaType);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to Check RelativePath and Extention, "
        "relativePath=%{private}s, mediaType=%{public}d", relativePath.c_str(), mediaType);
    SetPhotoTypeByRelativePath(relativePath, fileAsset);
    errCode = CheckDisplayNameWithType(displayName, mediaType);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to Check Dir and Extention, "
        "displayName=%{private}s, mediaType=%{public}d", displayName.c_str(), mediaType);
    std::shared_ptr<TransactionOperations> trans = make_shared<TransactionOperations>(__func__);
    int32_t outRow = -1;
    auto assetRefresh = make_shared<AccurateRefresh::AssetAccurateRefresh>(trans);
    std::function<int(void)> func = [&]()->int {
        errCode = SetAssetPathInCreate(fileAsset, trans);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode,
            "Failed to Solve FileAsset Path and Name, displayName=%{private}s", displayName.c_str());

        outRow = InsertAssetInDb(trans, cmd, fileAsset, assetRefresh);
        if (outRow <= 0) {
            MEDIA_ERR_LOG("insert file in db failed, error = %{public}d", outRow);
            return E_HAS_DB_ERROR;
        }
        return errCode;
    };
    errCode = trans->RetryTrans(func);
    if (errCode != E_OK) {
        MEDIA_ERR_LOG("CreateV9: tans finish fail!, ret:%{public}d", errCode);
        return errCode;
    }
    assetRefresh->RefreshAlbum();
    assetRefresh->Notify();
    return outRow;
}

void PhotosAddAsset(const int &albumId, const string &assetId, const string &extrUri)
{
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_LOG(watch != nullptr, "Can not get MediaLibraryNotify Instance");
    watch->Notify(MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, assetId, extrUri),
        NotifyType::NOTIFY_ALBUM_ADD_ASSET, albumId);
}

void MediaLibraryPhotoOperations::SolvePhotoAlbumInCreate(MediaLibraryCommand &cmd, FileAsset &fileAsset)
{
    ValuesBucket &values = cmd.GetValueBucket();
    string albumUri;
    MediaValuesBucketUtils::GetString(values, CONST_MEDIA_DATA_DB_ALBUM_ID, albumUri);
    if (!albumUri.empty()) {
        PhotosAddAsset(stoi(MediaFileUtils::GetIdFromUri(albumUri)), to_string(fileAsset.GetId()),
            MediaFileUtils::GetExtraUri(fileAsset.GetDisplayName(), fileAsset.GetPath()));
    }
}

static void SetAssetDisplayName(const string &displayName, FileAsset &fileAsset, bool &isContains)
{
    fileAsset.SetDisplayName(displayName);
    isContains = true;
}

static void Check200MPicture(MediaLibraryCommand &cmd, std::string& photoId, std::string& editData)
{
    string isCapture = cmd.GetQuerySetParam(IS_CAPTURE);
    if (isCapture != "true") {
        MEDIA_DEBUG_LOG("no need Check200mPicture");
        return;
    }

    const NativeRdb::ValuesBucket& values = cmd.GetValueBucket();
    MediaValuesBucketUtils::GetString(values, PhotoColumn::PHOTO_ID, photoId);
    MediaValuesBucketUtils::GetString(values, EDIT_DATA, editData);
    MEDIA_DEBUG_LOG("editdata: %{public}s.", editData.c_str());

    auto pictureManagerThread = PictureManagerThread::GetInstance();
    CHECK_AND_RETURN_LOG(pictureManagerThread != nullptr, "pictureManagerThread is null");
    string imageId = pictureManagerThread->GetLast200mImageId();
    if (pictureManagerThread->IsExsitPictureByImageId(imageId)) {
        pictureManagerThread->DeleteDataWithImageId(imageId, LOW_QUALITY_PICTURE);
        pictureManagerThread->SetLast200mImageId("defult");
    }
}

int32_t MediaLibraryPhotoOperations::HandleTrans(FileAsset &fileAsset, const string &extention,
    MediaLibraryCommand &cmd, bool isContains, int32_t &outRow)
{
    std::shared_ptr<TransactionOperations> trans = make_shared<TransactionOperations>(__func__);
    outRow = -1;
    int32_t errCode;
    string displayName = fileAsset.GetDisplayName();
    std::function<int(void)> func = [&]()->int {
        errCode = isContains ? SetAssetPathInCreate(fileAsset, trans) : SetAssetPath(fileAsset, extention, trans);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to Set Path, Name=%{private}s", displayName.c_str());
        outRow = InsertAssetInDb(trans, cmd, fileAsset);
        AuditLog auditLog = { true, "USER BEHAVIOR", "ADD", "io", 1, "running", "ok" };
        HiAudit::GetInstance().Write(auditLog);
        CHECK_AND_RETURN_RET_LOG(outRow > 0, E_HAS_DB_ERROR, "insert file in db failed, error = %{public}d", outRow);
        fileAsset.SetId(outRow);
        SolvePhotoAlbumInCreate(cmd, fileAsset);
        return errCode;
    };
    errCode = trans->RetryTrans(func);
    return errCode;
}

void MediaLibraryPhotoOperations::SetFileAssetFromCmd(FileAsset &fileAsset, MediaLibraryCommand &cmd,
    int32_t mediaType, int32_t fileResourceType)
{
    fileAsset.SetFileResourceType(fileResourceType);
    fileAsset.SetMediaType(static_cast<MediaType>(mediaType));
    SetPhotoSubTypeFromCmd(cmd, fileAsset);
    SetCameraShotKeyFromCmd(cmd, fileAsset);
    SetCallingPackageName(cmd, fileAsset);
    SetCompressionQualityFromCmd(cmd, fileAsset);
    SetSupportLuminanceTransferFromCmd(cmd);
    SetC2paConfigInfoFromCmd(cmd, fileAsset);
}

static void CreateCameraPipeline(MediaLibraryCommand &cmd, const FileAsset& fileAsset,
    const std::string& editData = "")
{
    // 仅分段式拍照、分段式视频
    size_t count = MultistagesCameraCaptureManager::GetInstance().InsertCaptureData(cmd, fileAsset, editData);
    if (count > 0) {
        MEDIA_INFO_LOG("current pipelines count: %{public}zu.", count);
    }
}

int32_t MediaLibraryPhotoOperations::HandleCreateV10(MediaLibraryCommand &cmd)
{
    string photoId;
    string editData;
    Check200MPicture(cmd, photoId, editData);
    FileAsset fileAsset;
    fileAsset.SetPhotoId(photoId);
    ValuesBucket &values = cmd.GetValueBucket();
    string displayName;
    string extention;
    bool isContains = false;
    bool isNeedGrant = false;
    if (MediaValuesBucketUtils::GetString(values, PhotoColumn::MEDIA_NAME, displayName)) {
        SetAssetDisplayName(displayName, fileAsset, isContains);
        fileAsset.SetTimePending(UNCREATE_FILE_TIMEPENDING);
    } else {
        CHECK_AND_RETURN_RET(MediaValuesBucketUtils::GetString(values, CONST_ASSET_EXTENTION, extention),
            E_HAS_DB_ERROR);
        isNeedGrant = true;
        fileAsset.SetTimePending(UNOPEN_FILE_COMPONENT_TIMEPENDING);
        string title;
        if (MediaValuesBucketUtils::GetString(values, PhotoColumn::MEDIA_TITLE, title)) {
            displayName = title + "." + extention;
            SetAssetDisplayName(displayName, fileAsset, isContains);
        }
    }
    int32_t mediaType = 0;
    CHECK_AND_RETURN_RET(MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_TYPE, mediaType), E_HAS_DB_ERROR);
    int32_t fileSourceType = 0;
    MediaValuesBucketUtils::GetInt(values, PhotoColumn::PHOTO_FILE_SOURCE_TYPE, fileSourceType);
    SetFileAssetFromCmd(fileAsset, cmd, mediaType, fileSourceType);
    ProcessAlbumIdInCreate(fileAsset, cmd);
    int32_t errCode = CheckWithType(isContains, displayName, extention, mediaType);
    CHECK_AND_RETURN_RET(errCode == E_OK, errCode);
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddAssetTime(photoId, AddAssetTimeStat::SET_FILE_ASSET);
    int32_t outRow = -1;
    errCode = HandleTrans(fileAsset, extention, cmd, isContains, outRow);
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddAssetTime(photoId, AddAssetTimeStat::UPDATE_DB);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "CreateV10: trans retry fail!, ret:%{public}d", errCode);
    string fileUri = CreateExtUriForV10Asset(fileAsset);
    if (isNeedGrant) {
        bool isMovingPhoto = fileAsset.GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
        int32_t ret = GrantUriPermission(fileUri, cmd.GetBundleName(), fileAsset.GetPath(), isMovingPhoto);
        CHECK_AND_RETURN_RET(ret == E_OK, ret);
    }
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddAssetTime(photoId, AddAssetTimeStat::END);
    if (mediaType == static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO)) {
        MultiStagesCaptureDfxCaptureTimes::GetInstance().AddCaptureTimes(CaptureMessageType::CAPTURE_VIDEO_TIMES);
    }
    CreateCameraPipeline(cmd, fileAsset, editData);
    cmd.SetResult(fileUri);
    return outRow;
}

int32_t MediaLibraryPhotoOperations::CreateV10(MediaLibraryCommand &cmd)
{
    ValuesBucket &values = cmd.GetValueBucket();
    string photoId;
    MediaValuesBucketUtils::GetString(values, PhotoColumn::PHOTO_ID, photoId);
    MultiStagesCaptureDfxCaptureTimes::GetInstance().AddCaptureTimes(CaptureMessageType::CREATE_ASSET);
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddAssetTime(photoId, AddAssetTimeStat::START);
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddCaptureTime(photoId, AddCaptureTimeStat::START);
    int32_t ret = HandleCreateV10(cmd);
    if (ret < 0) {
        MultiStagesCaptureDfxCaptureTimes::GetInstance().AddCaptureTimes(CaptureMessageType::CREATE_ASSET_DB_ERROR);
        MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().RemoveTime(photoId);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::DeletePhoto(const shared_ptr<FileAsset> &fileAsset, MediaLibraryApi api,
    shared_ptr<AccurateRefresh::AssetAccurateRefresh> assetRefresh)
{
    string filePath = fileAsset->GetPath();
    CHECK_AND_RETURN_RET_LOG(!filePath.empty(), E_INVALID_PATH, "get file path failed");
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
    filePath = MediaFileAccessUtils::GetAssetRealPath(filePath);
#endif
    bool res = MediaFileUtils::DeleteFile(filePath);
    CHECK_AND_RETURN_RET_LOG(res, E_HAS_FS_ERROR, "Delete photo file failed, errno: %{public}d", errno);

    // delete thumbnail
    int32_t fileId = fileAsset->GetId();
    InvalidateThumbnail(to_string(fileId), fileAsset->GetMediaType());

    string displayName = fileAsset->GetDisplayName();
    // delete file in db
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::DELETE);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    int32_t deleteRows = DeleteAssetInDb(cmd, assetRefresh);
    CHECK_AND_RETURN_RET_LOG(deleteRows > 0, E_HAS_DB_ERROR,
        "Delete photo in database failed, errCode=%{public}d", deleteRows);

    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    string notifyDeleteUri =
        MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, to_string(deleteRows),
        (api == MediaLibraryApi::API_10 ? MediaFileUtils::GetExtraUri(displayName, filePath) : ""));
    watch->Notify(notifyDeleteUri, NotifyType::NOTIFY_REMOVE);
    if (assetRefresh !=nullptr) {
        assetRefresh->Notify();
    }
    DeleteRevertMessage(filePath);
    return deleteRows;
}

void MediaLibraryPhotoOperations::TrashPhotosSendNotify(const vector<string> &notifyUris,
    shared_ptr<AlbumData> albumData)
{
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_LOG(watch != nullptr, "Can not get MediaLibraryNotify Instance");
    int trashAlbumId = watch->GetAlbumIdBySubType(PhotoAlbumSubType::TRASH);
    CHECK_AND_RETURN_LOG(trashAlbumId > 0,
        "Skip to send trash photos notify, trashAlbumId=%{public}d", trashAlbumId);
    CHECK_AND_RETURN_LOG(!notifyUris.empty(), "Skip to send trash photos notify, notifyUris is empty.");
    if (notifyUris.size() == 1) {
        if (albumData != nullptr && albumData->isHidden.size() != 0) {
            watch->Notify(notifyUris[0], albumData->isHidden[0] ?
                NotifyType::NOTIFY_UPDATE : NotifyType::NOTIFY_REMOVE);
        } else {
            watch->Notify(notifyUris[0], NotifyType::NOTIFY_REMOVE);
        }
        watch->Notify(notifyUris[0], NotifyType::NOTIFY_ALBUM_REMOVE_ASSET);
        watch->Notify(notifyUris[0], NotifyType::NOTIFY_ALBUM_ADD_ASSET, trashAlbumId);
    } else {
        watch->Notify(PhotoColumn::PHOTO_URI_PREFIX, NotifyType::NOTIFY_UPDATE);
        watch->Notify(PhotoAlbumColumns::ALBUM_URI_PREFIX, NotifyType::NOTIFY_REMOVE);
    }

    if (MAP_OPERATION_FLAG) {
        MEDIA_INFO_LOG("map operation flag is true");
        vector<int64_t> formIds;
        MediaLibraryFormMapOperations::GetFormIdsByUris(notifyUris, formIds);
        if (!formIds.empty()) {
            MediaLibraryFormMapOperations::PublishedChange("", formIds, false);
        }
    }
}

static void GetPhotoHiddenStatus(std::shared_ptr<AlbumData> data, const string& assetId)
{
    if (data == nullptr) {
        return;
    }
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Failed to get rdbStore.");
    const std::string queryAssetHiddenInfo = "SELECT hidden FROM Photos WHERE file_id = ?";
    vector<ValueObject> bindArgs;
    bindArgs.push_back(ValueObject(assetId));
    shared_ptr<NativeRdb::ResultSet> resultSet = rdbStore->QuerySql(queryAssetHiddenInfo, bindArgs);
    if (resultSet == nullptr) {
        return;
    }
    int32_t isHidden = 0;
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t isHiddenIndex = -1;
        resultSet->GetColumnIndex(MediaColumn::MEDIA_HIDDEN, isHiddenIndex);
        if (resultSet->GetInt(isHiddenIndex, isHidden) != NativeRdb::E_OK) {
            return;
        }
    }
    data->isHidden.push_back(isHidden);
}

void MediaLibraryPhotoOperations::UpdateSourcePath(const vector<string> &whereArgs)
{
    if (whereArgs.empty()) {
        MEDIA_WARN_LOG("whereArgs is empty");
        return;
    }

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "RdbStore is null");

    std::string inClause;
    std::vector<ValueObject> bindArgs;
    bindArgs.reserve(whereArgs.size());
    for (size_t i = 0; i < whereArgs.size(); ++i) {
        if (i > 0) {
            inClause += ",";
        }
        inClause += "?";
        bindArgs.emplace_back(whereArgs[i]);
    }

    std::string updateSql = "UPDATE Photos "
        "SET source_path = ("
            "SELECT "
                "CASE "
                    "WHEN COALESCE(PhotoAlbum.lpath, '') = '/' THEN "
                        "'/storage/emulated/0' || '/' || Photos.display_name "
                    "WHEN COALESCE(PhotoAlbum.lpath, '') = '/FromDocs/' THEN "
                        "'/storage/emulated/0' || PhotoAlbum.lpath || Photos.display_name "
                    "WHEN COALESCE(PhotoAlbum.lpath, '') <> '/' AND "
                        "COALESCE(PhotoAlbum.lpath, '') <> '' THEN "
                        "'/storage/emulated/0' || PhotoAlbum.lpath || '/' || Photos.display_name "
                    "WHEN COALESCE(PhotoAlbum.lpath, '') = '' AND "
                        "COALESCE(Photos.source_path, '') = '' THEN "
                        "'/storage/emulated/0/Pictures/其它/' || Photos.display_name "
                    "ELSE "
                        "Photos.source_path "
                "END "
            "FROM (SELECT 1) "
            "LEFT JOIN PhotoAlbum ON PhotoAlbum.album_id = Photos.owner_album_id "
            "LIMIT 1 "
        ") "
        "WHERE file_id IN (" + inClause + ")";
    int32_t result = rdbStore->ExecuteSql(updateSql, bindArgs);
    MEDIA_INFO_LOG("UpdateSourcePath completed, ret: %{public}d, count: %{public}zu", result, whereArgs.size());
}

static void GetAlbumNamesById(DeleteBehaviorParams &filesParams)
{
    MediaLibraryTracer tracer;
    tracer.Start("GetAlbumNamesById");
    CHECK_AND_RETURN_LOG(!filesParams.ownerAlbumIds.empty(), "ownerAlbumIds is empty");
    vector<string> albumIdList;
    set<string> albumIdSet;
    for (const auto &fileId : filesParams.ownerAlbumIds) {
        albumIdSet.insert(fileId.second);
    }
    albumIdList.assign(albumIdSet.begin(), albumIdSet.end());
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(uniStore != nullptr, "rdbstore is nullptr");
    MediaLibraryCommand queryAlbumMapCmd(OperationObject::PAH_ALBUM, OperationType::QUERY);
    queryAlbumMapCmd.GetAbsRdbPredicates()->In(PhotoAlbumColumns::ALBUM_ID, albumIdList);
    auto resultSet = uniStore->Query(queryAlbumMapCmd, {PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_NAME});
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "Failed to query resultSet");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        filesParams.albumNames.insert({
            to_string(get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_ID, resultSet,
                TYPE_INT32))),
            get<string>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_NAME, resultSet,
                TYPE_STRING))});
    }
    resultSet->Close();
}

static void GetFilesParams(const vector<string> &notifyUris, DeleteBehaviorParams &filesParams)
{
    MediaLibraryTracer tracer;
    tracer.Start("GetFilesParams");
    vector<string> photoIdList;
    for (const auto &uri : notifyUris) {
        photoIdList.push_back(MediaFileUri::GetPhotoId(uri));
    }
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(uniStore != nullptr, "rdbstore is nullptr");
    MediaLibraryCommand queryAlbumMapCmd(OperationObject::PAH_PHOTO, OperationType::QUERY);
    queryAlbumMapCmd.GetAbsRdbPredicates()->In(MediaColumn::MEDIA_ID, photoIdList);
    auto resultSet = uniStore->Query(queryAlbumMapCmd, {MediaColumn::MEDIA_ID, MediaColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_OWNER_ALBUM_ID, MediaColumn::MEDIA_TYPE});
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "Failed to query resultSet");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        string fileId = to_string(get<int32_t>(
            ResultSetUtils::GetValFromColumn(MediaColumn::MEDIA_ID, resultSet, TYPE_INT32)));
        filesParams.displayNames.insert({fileId,
            get<string>(ResultSetUtils::GetValFromColumn(MediaColumn::MEDIA_NAME, resultSet, TYPE_STRING))});
        filesParams.ownerAlbumIds.insert({fileId,
            to_string(get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoColumn::PHOTO_OWNER_ALBUM_ID, resultSet,
                TYPE_INT32)))});
        filesParams.mediaTypes.insert({fileId,
            get<int32_t>(ResultSetUtils::GetValFromColumn(MediaColumn::MEDIA_TYPE, resultSet, TYPE_INT32))});
    }
    resultSet->Close();
}

static void DeleteBehaviorAsync(AsyncTaskData *data)
{
    MEDIA_DEBUG_LOG("DeleteBehaviorAsync start.");
    CHECK_AND_RETURN_LOG(data != nullptr, "task data is nullptr");
    auto *taskData = static_cast<DeleteBehaviorTaskData *>(data);
    CHECK_AND_RETURN_LOG(taskData != nullptr, "taskData is nullptr");
    DeleteBehaviorParams filesParams;
    GetFilesParams(taskData->notifyUris_, filesParams);
    GetAlbumNamesById(filesParams);
    DeleteBehaviorData dataInfo {filesParams.displayNames, filesParams.albumNames, filesParams.ownerAlbumIds,
        filesParams.mediaTypes};
    DfxManager::GetInstance()->HandleDeleteBehavior(DfxType::TRASH_PHOTO,
        taskData->updatedRows_, taskData->notifyUris_, taskData->bundleName_, dataInfo);
}

static void HandleQualityAndHiddenSingle(NativeRdb::AbsRdbPredicates predicates,  const vector<string> &fileIds,
    std::shared_ptr<AlbumData> albumData, TrashSceneInfo &sceneInfo)
{
    vector<string> columns { MediaColumn::MEDIA_ID, CONST_MEDIA_DATA_DB_PHOTO_ID, CONST_MEDIA_DATA_DB_PHOTO_QUALITY,
        CONST_MEDIA_DATA_DB_MEDIA_TYPE, CONST_MEDIA_DATA_DB_STAGE_VIDEO_TASK_STATUS, MediaColumn::MEDIA_FILE_PATH,
        PhotoColumn::PHOTO_SUBTYPE, MediaColumn::MEDIA_HIDDEN, PhotoColumn::PHOTO_BURST_COVER_LEVEL,
        PhotoColumn::PHOTO_BURST_KEY, PhotoColumn::LOCAL_ENHANCEMENT_ABILITY, PhotoColumn::LOCAL_ENHANCEMENT_STATUS };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Result set is empty");
        if (albumData != nullptr && albumData->isHidden.size() == 0) {
            GetPhotoHiddenStatus(albumData, fileIds[0]);
        }
        return;
    }
    int32_t isHiddenIndex = -1;
    int32_t isHidden = 0;
    resultSet->GetColumnIndex(MediaColumn::MEDIA_HIDDEN, isHiddenIndex);
    if (resultSet->GetInt(isHiddenIndex, isHidden) == NativeRdb::E_OK) {
        albumData->isHidden.push_back(isHidden);
    }
    DetectTrashScene(resultSet, sceneInfo);
    int32_t quality = GetInt32Val(PhotoColumn::PHOTO_QUALITY, resultSet);
    int32_t taskStatus = GetInt32Val(CONST_MEDIA_DATA_DB_STAGE_VIDEO_TASK_STATUS, resultSet);
    int32_t localEnhancementStatus = GetInt32Val(PhotoColumn::LOCAL_ENHANCEMENT_STATUS, resultSet);
    if (quality == static_cast<int32_t>(MultiStagesPhotoQuality::LOW)
        || taskStatus == static_cast<int32_t>(StageVideoTaskStatus::STAGE_TASK_DELIVERED)
        || localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::IDEL)
        || localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_AUTO)
        || localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_MANUAL)) {
        MultiStagesCaptureManager::RemovePhotosWithResultSet(resultSet, true);
    }
    resultSet->Close();
}

static void HandleQualityAndHiddenBatch(NativeRdb::AbsRdbPredicates predicates, const vector<string> &fileIds,
    std::shared_ptr<AlbumData> albumData, TrashSceneInfo &sceneInfo)
{
    string where = predicates.GetWhereClause() + " AND (" + PhotoColumn::PHOTO_QUALITY + "=" +
        to_string(static_cast<int32_t>(MultiStagesPhotoQuality::LOW)) + " OR " +
        PhotoColumn::STAGE_VIDEO_TASK_STATUS + " = " +
        to_string(static_cast<int32_t>(StageVideoTaskStatus::STAGE_TASK_DELIVERED)) + " OR " +
        PhotoColumn::PHOTO_BURST_COVER_LEVEL + " = " +
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)) + " OR " +
        PhotoColumn::LOCAL_ENHANCEMENT_ABILITY + " > " +
        to_string(static_cast<int32_t>(LocalEnhancementAbilityType::NOT_SUPPORT)) + ")";
    predicates.SetWhereClause(where);
    vector<string> columns { MediaColumn::MEDIA_ID, CONST_MEDIA_DATA_DB_PHOTO_ID, CONST_MEDIA_DATA_DB_PHOTO_QUALITY,
        CONST_MEDIA_DATA_DB_MEDIA_TYPE, CONST_MEDIA_DATA_DB_STAGE_VIDEO_TASK_STATUS, MediaColumn::MEDIA_FILE_PATH,
        PhotoColumn::PHOTO_SUBTYPE, MediaColumn::MEDIA_HIDDEN, PhotoColumn::PHOTO_BURST_COVER_LEVEL,
        PhotoColumn::PHOTO_BURST_KEY, PhotoColumn::LOCAL_ENHANCEMENT_ABILITY, PhotoColumn::LOCAL_ENHANCEMENT_STATUS };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Result set is empty");
        if (albumData != nullptr && albumData->isHidden.size() == 0) {
            GetPhotoHiddenStatus(albumData, fileIds[0]);
        }
        return;
    }
    int32_t isHiddenIndex = -1;
    int32_t isHidden = 0;
    resultSet->GetColumnIndex(MediaColumn::MEDIA_HIDDEN, isHiddenIndex);
    if (resultSet->GetInt(isHiddenIndex, isHidden) == NativeRdb::E_OK) {
        albumData->isHidden.push_back(isHidden);
    }
    do {
        DetectTrashScene(resultSet, sceneInfo);
        int32_t quality = GetInt32Val(PhotoColumn::PHOTO_QUALITY, resultSet);
        int32_t taskStatus = GetInt32Val(CONST_MEDIA_DATA_DB_STAGE_VIDEO_TASK_STATUS, resultSet);
        int32_t localEnhancementStatus = GetInt32Val(PhotoColumn::LOCAL_ENHANCEMENT_STATUS, resultSet);
        if (quality == static_cast<int32_t>(MultiStagesPhotoQuality::LOW)
            || taskStatus == static_cast<int32_t>(StageVideoTaskStatus::STAGE_TASK_DELIVERED)
            || localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::IDEL)
            || localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_AUTO)
            || localEnhancementStatus == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_MANUAL)) {
            MultiStagesCaptureManager::RemovePhotosWithResultSet(resultSet, true);
        }
    } while (resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
}

static void HandleQualityAndHidden(NativeRdb::RdbPredicates predicates, const vector<string> &fileIds,
    std::shared_ptr<AlbumData> albumData, TrashSceneInfo &sceneInfo)
{
    if (predicates.GetTableName() != PhotoColumn::PHOTOS_TABLE) {
        MEDIA_INFO_LOG("Invalid table name: %{public}s", predicates.GetTableName().c_str());
        return;
    }
    NativeRdb::AbsRdbPredicates predicatesNew(predicates.GetTableName());
    predicatesNew.SetWhereClause(predicates.GetWhereClause());
    predicatesNew.SetWhereArgs(predicates.GetWhereArgs());
    if (predicates.GetWhereArgs().size() > 1) {
        HandleQualityAndHiddenBatch(predicatesNew, fileIds, albumData, sceneInfo);
    } else {
        HandleQualityAndHiddenSingle(predicatesNew, fileIds, albumData, sceneInfo);
    }
}

static int32_t TrashPhotosDbUpdateAndRefreshAlbum(AccurateRefresh::AssetAccurateRefresh &assetRefresh,
    NativeRdb::RdbPredicates &rdbPredicate, vector<string> &fileIds,
    ValuesBucket &values, const TrashSceneInfo &sceneInfo)
{
    // 2、AssetRefresh -> Update()
    // 删除适配连拍照片
    if (sceneInfo.hasBurstCover) {
        std::vector<std::string> uris;
        BurstDao::CompleteBurstFileIds(fileIds, uris);
    }
    CHECK_AND_PRINT_LOG(!fileIds.empty(), "get burst member photo failed. fileIds is empty.");
    // 获取完连拍成员后，按 30000 分批更新，避免 IN 条件绑定变量超限
    int32_t updatedRows = 0;
    for (size_t begin = 0; begin < fileIds.size(); begin += TRASH_PHOTOS_BATCH_SIZE) {
        size_t end = min(begin + TRASH_PHOTOS_BATCH_SIZE, fileIds.size());
        vector<string> batchIds(fileIds.begin() + begin, fileIds.begin() + end);
        rdbPredicate.Clear();
        rdbPredicate.In(PhotoColumn::MEDIA_ID, batchIds);
        rdbPredicate.EqualTo(MediaColumn::MEDIA_DATE_TRASHED, to_string(0));
        int32_t batchUpdated = assetRefresh.UpdateWithDateTime(values, rdbPredicate);
        CHECK_AND_RETURN_RET_LOG(batchUpdated >= 0, batchUpdated,
            "Trash photo batch failed. Result %{public}d.", batchUpdated);
        updatedRows += batchUpdated;
    }
    MEDIA_DEBUG_LOG("TrashPhotos updatedRows: %{public}d.", updatedRows);
    // 3、AssetRefresh -> RefreshAlbums()
    assetRefresh.RefreshAlbum(NotifyAlbumType::SYS_ALBUM);
    return updatedRows;
}

int32_t MediaLibraryPhotoOperations::TrashPhotos(MediaLibraryCommand &cmd)
{
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::TRASH_PHOTOS_BUSSINESS_NAME);
    NativeRdb::RdbPredicates rdbPredicate = RdbUtils::ToPredicates(cmd.GetDataSharePred(),
        PhotoColumn::PHOTOS_TABLE);
    vector<string> notifyUris = rdbPredicate.GetWhereArgs();
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(rdbPredicate);
    std::shared_ptr<AlbumData> albumData = std::make_shared<AlbumData>();
    vector<string> fileIds = rdbPredicate.GetWhereArgs();
    MEDIA_INFO_LOG("Start trash %{public}zu photos", fileIds.size());
    MediaLibraryPhotoOperations::FilterSharedAssets(fileIds, true);
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), 0, "fileIds is empty after filter shared");
    notifyUris = fileIds;
    TrashSceneInfo sceneInfo;
    HandleQualityAndHidden(rdbPredicate, fileIds, albumData, sceneInfo);
    // 1、AssetRefresh -> Init(rdbPredicate)
    UpdateSourcePath(fileIds);
    ValuesBucket values;
    values.Put(MediaColumn::MEDIA_DATE_TRASHED, MediaFileUtils::UTCTimeMilliSeconds());
    cmd.SetValueBucket(values);
    int32_t updatedRows = TrashPhotosDbUpdateAndRefreshAlbum(assetRefresh, rdbPredicate, fileIds, values, sceneInfo);
    CHECK_AND_RETURN_RET_LOG(updatedRows >= 0, E_HAS_DB_ERROR, "Trash photo failed. Result %{public}d.", updatedRows);
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    int32_t ret = LakeFileOperations::MoveAssetsFromLake(assetRefresh, rdbPredicate.GetWhereArgs());
    CHECK_AND_PRINT_LOG(ret >= 0, "trash inner anco file error");
    ret = FileManagerAssetOperations::MoveAssetsFromFileManager(assetRefresh, rdbPredicate.GetWhereArgs(), true);
    CHECK_AND_PRINT_LOG(ret == E_OK, "trash file manager asset error");
#endif
    // delete cloud enhanacement task
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    vector<string> photoIds;
    EnhancementManager::GetInstance().CancelTasksInternal(fileIds, photoIds, CloudEnhancementAvailableType::TRASH);
#endif
    MediaAnalysisHelper::StartMediaAnalysisServiceAsync(
        static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), notifyUris);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore");
    MediaLibraryRdbUtils::UpdateAnalysisAlbumByUri(rdbStore, notifyUris);
    CHECK_AND_WARN_LOG(static_cast<size_t>(updatedRows) == notifyUris.size(),
        "Try to notify %{public}zu items, but only %{public}d items updated.", notifyUris.size(), updatedRows);
    // 4、AssetRefresh -> Notify()
    assetRefresh.Notify();
    TrashPhotosSendNotify(notifyUris, albumData);
    auto asyncWorker = MediaLibraryAsyncWorker::GetInstance();
    CHECK_AND_RETURN_RET_LOG(asyncWorker != nullptr, updatedRows, "Failed to get async worker instance!");
    auto *taskData = new (std::nothrow) DeleteBehaviorTaskData();
    CHECK_AND_RETURN_RET_LOG(taskData != nullptr, updatedRows, "Failed to alloc async data!");
    taskData->notifyUris_ = move(notifyUris);
    taskData->updatedRows_ = updatedRows;
    taskData->bundleName_ = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    auto asyncTask = std::make_shared<MediaLibraryAsyncTask>(DeleteBehaviorAsync, taskData);
    asyncWorker->AddTask(asyncTask, false);
    return updatedRows;
}

int32_t GetPhotoIdByFileId(int32_t fileId, std::string &photoId)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));

    std::vector<std::string> columns = { PhotoColumn::PHOTO_ID };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK,
        E_FILE_EXIST, "result set is empty");

    photoId = GetStringVal(PhotoColumn::PHOTO_ID, resultSet);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::DiscardCameraPhoto(MediaLibraryCommand &cmd)
{
    std::string fileId = cmd.GetQuerySetParam(PhotoColumn::MEDIA_ID);
    MEDIA_INFO_LOG("MultistagesCapture, start discard fileId: %{public}s", fileId.c_str());
    bool isClearCachedPicture = false;
    std::string photoId;
    int32_t ret = E_ERR;
    if (!fileId.empty() && MediaLibraryDataManagerUtils::IsNumber(fileId)) {
        MEDIA_INFO_LOG("MultistagesCapture start discard fileId: %{public}s.", fileId.c_str());
        isClearCachedPicture = true;
        ret = GetPhotoIdByFileId(stoi(fileId), photoId);
        if (ret != E_OK || photoId.empty()) {
            MEDIA_WARN_LOG("MultistagesCapture Memory leak may occur, please check yuv picture.");
            isClearCachedPicture = false;
        }
        MultistagesCameraCaptureManager::GetInstance().DeletePipelineWithFileId(stoi(fileId), true);
    }

    if (isClearCachedPicture) {
        MEDIA_INFO_LOG("MultistagesCapture start clear cached picture, photoId: %{public}s.", photoId.c_str());
        auto pictureManagerThread = PictureManagerThread::GetInstance();
        if (pictureManagerThread != nullptr) {
            pictureManagerThread->DeleteDataWithImageId(photoId, LOW_QUALITY_PICTURE);
        }
        MultistagesCaptureNotify::NotifyLowQualityMemoryCount();
        MultiStagesPhotoCaptureManager::GetInstance().CancelProcessRequest(photoId);
    }

    NativeRdb::RdbPredicates rdbPredicate = RdbUtils::ToPredicates(cmd.GetDataSharePred(),
        PhotoColumn::PHOTOS_TABLE);
    vector<string> notifyUris = rdbPredicate.GetWhereArgs();
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(rdbPredicate);
    ret = MediaLibraryAssetOperations::DeleteFromDisk(rdbPredicate, false, true);
    MEDIA_INFO_LOG("MultistagesCapture discard end, ret: %{public}d.", ret);
    return ret;
}

static string GetUriWithoutSeg(const string &oldUri)
{
    size_t questionMaskPoint = oldUri.rfind('?');
    if (questionMaskPoint != string::npos) {
        return oldUri.substr(0, questionMaskPoint);
    }
    return oldUri;
}

static int32_t UpdateDirtyWithoutIsTemp(RdbPredicates &predicates)
{
    predicates.EqualTo(PhotoColumn::PHOTO_QUALITY, to_string(static_cast<int32_t>(MultiStagesPhotoQuality::FULL)));
    predicates.NotEqualTo(PhotoColumn::PHOTO_SUBTYPE, to_string(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)));
    ValuesBucket valuesBucketDirty;
    valuesBucketDirty.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
    return MediaLibraryRdbStore::UpdateWithDateTime(valuesBucketDirty, predicates);
}

static int32_t UpdateThirdPartyPhotoDirtyFlag(
    ValuesBucket &values, const RdbPredicates &predicates, AccurateRefresh::AssetAccurateRefresh &assetRefresh)
{
    values.Put(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
    values.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
    return assetRefresh.UpdateWithDateTime(values, predicates);
}

static void UpdateValuesBucketForExt(MediaLibraryCommand &cmd, ValuesBucket &values)
{
    ValuesBucket &cmdValues = cmd.GetValueBucket();
    int32_t supportedWatermarkType = 0;
    if (MediaValuesBucketUtils::GetInt(cmdValues, PhotoColumn::SUPPORTED_WATERMARK_TYPE, supportedWatermarkType)) {
        values.Put(PhotoColumn::SUPPORTED_WATERMARK_TYPE, supportedWatermarkType);
    }

    std::string cameraShotKey;
    if (MediaValuesBucketUtils::GetString(cmdValues, PhotoColumn::CAMERA_SHOT_KEY, cameraShotKey)) {
        values.Put(PhotoColumn::CAMERA_SHOT_KEY, cameraShotKey);
    }
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "MultistagesCapture, supportedWatermarkType: %{public}d, cameraShotKey: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__,
        supportedWatermarkType, cameraShotKey.c_str());
}

static void HandleThumbnailForLowPerformanceDevice(ValuesBucket &values)
{
    long cpuNums = sysconf(_SC_NPROCESSORS_CONF);
    MEDIA_INFO_LOG("device cpuNums is %{public}ld", cpuNums);
    if (cpuNums > 0 && cpuNums <= PHONE_8G_CPU_NUMS) {
        // For devices with <= 8 cores, the thumbnail generated by capturing does not take the ready process,
        // it is directly set to visible, and the ready status is set to retry generating the thumbnail
        values.Put(PhotoColumn::PHOTO_THUMBNAIL_VISIBLE, 1);
        values.Put(PhotoColumn::PHOTO_THUMBNAIL_READY, static_cast<int64_t>(ThumbnailReady::GENERATE_THUMB_RETRY));
    }
}

static int32_t UpdateIsTempAndDirty(MediaLibraryCommand &cmd, const string &fileId,
    const string &fileType, int32_t &getPicRet, PhotoExtInfo &photoExtInfo)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
    ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_IS_TEMP, false);
    
    HandleThumbnailForLowPerformanceDevice(values);
    UpdateValuesBucketForExt(cmd, values);

    CHECK_AND_RETURN_RET_LOG(MediaLibraryDataManagerUtils::IsNumber(fileId), 0, "MultistagesCapture, get fileId fail");
    getPicRet = MediaLibraryPhotoOperations::GetPicture(std::stoi(fileId.c_str()), photoExtInfo.picture, false,
        photoExtInfo.photoId, photoExtInfo.isHighQualityPicture);
    if (!fileType.empty() && getPicRet == E_OK) {
        auto ret = MediaLibraryPhotoOperations::UpdateExtension(std::stoi(fileId.c_str()), std::stoi(fileType.c_str()),
            photoExtInfo, values);
        CHECK_AND_PRINT_LOG(ret == E_OK, "execute UpdateExtension failed, fileId: %{public}s, ret: %{public}d.",
            fileId.c_str(), ret);
    }

    int32_t updateRows = 0;
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::SAVE_CAMERA_PHOTO_BUSSINESS_NAME);
    do {
        if (cmd.GetQuerySetParam(PhotoColumn::PHOTO_DIRTY) == to_string(static_cast<int32_t>(DirtyType::TYPE_NEW))) {
            // Only third-party app save photo, it will bring dirty flag
            // The photo saved by third-party apps, whether of low or high quality, should set dirty to TYPE_NEW
            // Every subtype of photo saved by third-party apps, should set dirty to TYPE_NEW
            // Need to change the quality to high quality before updating
            updateRows = UpdateThirdPartyPhotoDirtyFlag(values, predicates, assetRefresh);
            CHECK_AND_RETURN_RET_LOG(updateRows >= 0, E_ERR,
                "update third party photo temp, dirty flag, watermark type and camera shot key fail.");
            break;
        }

        string subTypeStr = cmd.GetQuerySetParam(PhotoColumn::PHOTO_SUBTYPE);
        CHECK_AND_RETURN_RET_LOG(!subTypeStr.empty(), E_ERR, "get subType fail");
        int32_t subType = stoi(subTypeStr);
        if (subType == static_cast<int32_t>(PhotoSubType::BURST)) {
            predicates.EqualTo(PhotoColumn::PHOTO_QUALITY,
                to_string(static_cast<int32_t>(MultiStagesPhotoQuality::FULL)));
            predicates.EqualTo(PhotoColumn::PHOTO_SUBTYPE, to_string(static_cast<int32_t>(PhotoSubType::BURST)));
            values.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
            updateRows = assetRefresh.UpdateWithDateTime(values, predicates);
            CHECK_AND_RETURN_RET_LOG(updateRows >= 0, E_ERR,
                "burst photo update temp, dirty flag, watermark type and camera shot key fail.");
            break;
        }

        updateRows = assetRefresh.UpdateWithDateTime(values, predicates);
        CHECK_AND_RETURN_RET_LOG(updateRows >= 0, E_ERR, "update temp flag fail.");
        if (subType != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
            int32_t updateDirtyRows = UpdateDirtyWithoutIsTemp(predicates);
            CHECK_AND_RETURN_RET_LOG(updateDirtyRows >= 0, E_ERR, "update dirty flag fail.");
        }
    } while (0);

    assetRefresh.RefreshAlbum(static_cast<NotifyAlbumType>(SYS_ALBUM | USER_ALBUM | SOURCE_ALBUM));
    assetRefresh.Notify();
    return updateRows;
}

int32_t MediaLibraryPhotoOperations::CalSingleEditDataSize(const std::string &fileId, EditAndAttachmentUpdateType type)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("rdbStore is nullptr");
        return E_DB_FAIL;
    }
    if (MAP_OPERATION_FLAG) {
        MEDIA_INFO_LOG("map operation flag is true");
        std::string filePath;
        int ret = MediaLibraryPhotoOperations::GetFilePathById(rdbStore, fileId, filePath);
        if (ret != E_OK) {
            MEDIA_WARN_LOG("Skip invalid file ID: %{public}s (error code: %{public}d)",
                fileId.c_str(), ret);
            return ret;
        }
        return MediaLibraryRdbStore::UpdateEditDataSize(rdbStore, fileId, filePath, type);
    }

    return E_OK;
}

int32_t MediaLibraryPhotoOperations::Get500FileIdsAndPathS(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    std::vector<std::string> &fileIds, std::vector<std::string> &filePaths, std::string startFileId, bool &hasMore)
{
    fileIds.clear();
    filePaths.clear();

    MediaLibraryCommand queryCmd(OperationObject::UFM_PHOTO, OperationType::QUERY);
    queryCmd.GetAbsRdbPredicates()
        ->IsNotNull(MediaColumn::MEDIA_ID)
        ->And()
        ->IsNotNull(MediaColumn::MEDIA_FILE_PATH);

    if ((!startFileId.empty()) && MediaLibraryDataManagerUtils::IsNumber(startFileId)) {
        queryCmd.GetAbsRdbPredicates()->Offset(std::stoi(startFileId));
    }
    // 一次查取500个
    queryCmd.GetAbsRdbPredicates()->Limit(500);

    std::vector<std::string> columns = {MediaColumn::MEDIA_ID, MediaColumn::MEDIA_FILE_PATH};

    auto result = rdbStore->Query(queryCmd, columns);
    if (!result || result->GoToFirstRow() != NativeRdb::E_OK) {
        hasMore = false;
        MEDIA_ERR_LOG("Query files failed");
        return E_GET_PRAMS_FAIL;
    }

    std::string fileId;
    std::string filePath;
    int count = 0;
    do {
        fileId = GetStringVal(MediaColumn::MEDIA_ID, result);
        filePath = GetStringVal(MediaColumn::MEDIA_FILE_PATH, result);
        if (!fileId.empty() && !filePath.empty()) {
            fileIds.push_back(fileId);
            filePaths.push_back(filePath);
            count++;
        }
    } while (result->GoToNextRow() == NativeRdb::E_OK);

    // 没有取到500个，认为已经取完了所有的数据
    if (count < 500) {
        hasMore = false;
    }

    return E_OK;
}

static int32_t ConvertPhotoPathToEditDataDirPath(const std::string &sourcePath, std::string &editDataDir)
{
    if (sourcePath.empty()) {
        return E_INVALID_PATH;
    }

    editDataDir = MediaEditUtils::GetEditDataDirForCloud(sourcePath);
    if (editDataDir.empty()) {
        MEDIA_ERR_LOG("Failed to convert path: %{public}s", sourcePath.c_str());
        return E_INVALID_PATH;
    }
    return E_OK;
}

static int32_t GetCloudFilePath(const shared_ptr<MediaLibraryRdbStore> rdbStore, const std::string &fileId,
    std::string &filePath)
{
    std::string sql = "SELECT " + MediaColumn::MEDIA_FILE_PATH +
                     " FROM " + PhotoColumn::PHOTOS_TABLE +
                     " WHERE " + MediaColumn::MEDIA_ID + " = ?";

    std::vector<NativeRdb::ValueObject> params = {fileId};
    auto result = rdbStore->QuerySql(sql, params);
    if (!result) {
        MEDIA_ERR_LOG("Query failed for fileId: %{public}s", fileId.c_str());
        return E_HAS_DB_ERROR;
    }

    if (result->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_WARN_LOG("File not found for ID: %{public}s", fileId.c_str());
        return E_INVALID_FILEID;
    }

    if (result->GetString(0, filePath) != NativeRdb::E_OK || filePath.empty()) {
        MEDIA_ERR_LOG("Failed to retrieve file path for ID: %{public}s", fileId.c_str());
        return E_INVALID_FILEID;
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ConvertPhotoCloudPathToLocalData(std::string retrievedPath, std::string &filePath)
{
    static const std::string OLD_PREFIX = "/storage/cloud/";
    static const std::string NEW_PREFIX = "/storage/media/local/";
    if (retrievedPath.compare(0, OLD_PREFIX.length(), OLD_PREFIX) == 0) {
        std::string editDataDir;
        int32_t ret = ConvertPhotoPathToEditDataDirPath(retrievedPath, editDataDir);
        if (ret != E_OK) {
            return ret;
        }
        filePath = NEW_PREFIX + editDataDir.substr(OLD_PREFIX.length());
        MEDIA_INFO_LOG("Converted to local path: %{private}s", filePath.c_str());
    } else {
        filePath = std::move(retrievedPath);
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::GetFilePathById(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const std::string &fileId, std::string &filePath)
{
    std::string retrievedPath;
    if (GetCloudFilePath(rdbStore, fileId, retrievedPath) != E_OK) {
        MEDIA_ERR_LOG("Failed to retrieve file path for ID: %{public}s", fileId.c_str());
        return E_INVALID_FILEID;
    }

    if (ConvertPhotoCloudPathToLocalData(retrievedPath, filePath) != E_OK) {
        MEDIA_ERR_LOG("Failed to Convert cloue path: %{public}s to local path", retrievedPath.c_str());
        return E_INVALID_FILEID;
    }

    return E_OK;
}

void MediaLibraryPhotoOperations::HandleContainsAddResource(const std::string &fileId,
    const std::string containsAddResource)
{
    MEDIA_ERR_LOG("HandleContainsAddResource containsAddResource: %{public}s.", containsAddResource.c_str());
    if (containsAddResource == CONTAIN_ADD_RESOURCE_FALSE) {
        MEDIA_WARN_LOG("no need execute HandleContainsAddResource.");
        return;
    }

    const std::vector<std::string> columns = {
        PhotoColumn::PHOTO_ID,
    };
    std::shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, fileId, OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_LOG(fileAsset != nullptr, "MultistagesCapture, get fileAsset fail");

    auto pictureManagerThread = PictureManagerThread::GetInstance();
    if (pictureManagerThread != nullptr) {
        pictureManagerThread->DeleteDataWithImageId(fileAsset->GetPhotoId(), LOW_QUALITY_PICTURE);
        pictureManagerThread->DeleteDataWithImageId(fileAsset->GetPhotoId(), HIGH_QUALITY_PICTURE);
    }
    MultistagesCaptureNotify::NotifyLowQualityMemoryCount();
}

static void ResizePicture(std::shared_ptr<Media::Picture> &picture)
{
    CHECK_AND_RETURN_LOG(picture != nullptr, "picture is nullptr");
    auto pixelMap = picture->GetMainPixel();
    CHECK_AND_RETURN_LOG(pixelMap != nullptr, "pixelMap is nullptr");
    int32_t height = pixelMap->GetHeight();
    int32_t width = pixelMap->GetWidth();
    if (height < HIGH_PIXEL_SIDE || width < HIGH_PIXEL_SIDE) {
        MEDIA_INFO_LOG("not 200m picture");
        return;
    }
    ThumbnailUtils::ResizeLcd(width, height);
    float widthScal = (1.0f * width) / pixelMap->GetWidth();
    float heightScal = (1.0f * height) / pixelMap->GetHeight();
    pixelMap->resize(widthScal, heightScal);
    MEDIA_INFO_LOG("ResizePicture : height %{public}d, width%{public}d",
        pixelMap->GetHeight(), pixelMap->GetWidth());
}

bool MediaLibraryPhotoOperations::CheckAndReport(bool cond, const int32_t &fileId,
    CaptureFaultType faultType, const string &reason)
{
    if (!cond) {
        vector<string> columns = {PhotoColumn::PHOTO_ID, PhotoColumn::PHOTO_SUBTYPE};
        shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
            PhotoColumn::MEDIA_ID, to_string(fileId), OperationObject::FILESYSTEM_PHOTO, columns);
        CHECK_AND_RETURN_RET(fileAsset != nullptr, cond);
        MultiStagesCaptureDfxCaptureFault::Report(fileAsset->GetPhotoId(),
            fileAsset->GetPhotoSubType(), faultType, reason);
    }
    return cond;
}

bool MediaLibraryPhotoOperations::HandleScanFile(std::shared_ptr<Media::Picture> &resultPicture,
    const std::string &fileId)
{
    MediaLibraryTracer tracer;
    auto fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, fileId,
        OperationObject::FILESYSTEM_PHOTO, PHOTO_COLUMN_VECTOR);
    CHECK_AND_RETURN_RET_LOG(CheckAndReport(fileAsset != nullptr, std::stoi(fileId),
        CaptureFaultType::ASSET_FILE_CHECK_ERROR, "MultistagesCapture, get fileAsset fail"),
        false, "MultistagesCapture, get fileAsset fail");
    std::string path = fileAsset->GetPath();
    int32_t burstCoverLevel = fileAsset->GetBurstCoverLevel();
    tracer.Start("MediaLibraryPhotoOperations::Scan");
    if (!path.empty()) {
        ResizePicture(resultPicture);
        MEDIA_INFO_LOG("MultistagesCapture, scan file start, fileId: %{public}s", fileId.c_str());
        if (burstCoverLevel == static_cast<int32_t>(BurstCoverLevelType::COVER)) {
            ScanFile(path, false, true, true, stoi(fileId), resultPicture);
        } else {
            resultPicture = nullptr;
            MediaLibraryAssetOperations::ScanFileWithoutAlbumUpdate(
                path, false, true, true, stoi(fileId));
        }
    }
    tracer.Finish();
    return true;
}

int32_t MediaLibraryPhotoOperations::HandleSaveCameraPhoto(MediaLibraryCommand &cmd)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::SaveCameraPhoto");
    string fileId = cmd.GetQuerySetParam(PhotoColumn::MEDIA_ID);
    bool cond = fileId.empty() && !MediaLibraryDataManagerUtils::IsNumber(fileId);
    CHECK_AND_RETURN_RET_LOG(CheckAndReport(!cond, std::stoi(fileId), CaptureFaultType::ASSET_FILE_CHECK_ERROR,
        "MultistagesCapture, get fileId fail"), 0, "MultistagesCapture, get fileId fail");
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture, start save fileId: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, fileId.c_str());

    std::string containsAddResource = cmd.GetQuerySetParam(CONST_CONTAIN_ADD_RESOURCE);
    if (!containsAddResource.empty()) {
        HandleContainsAddResource(fileId, containsAddResource);
    }
    tracer.Start("MediaLibraryPhotoOperations::UpdateIsTempAndDirty");
    string fileType = cmd.GetQuerySetParam(CONST_IMAGE_FILE_TYPE);
    MEDIA_ERR_LOG("MultistagesCapture fileType: %{public}s", fileType.c_str());
    int32_t getPicRet = -1;
    PhotoExtInfo photoExtInfo = {"", MIME_TYPE_JPEG, "", "", nullptr};
    int32_t ret = UpdateIsTempAndDirty(cmd, fileId, fileType, getPicRet, photoExtInfo);
    tracer.Finish();
    CHECK_AND_RETURN_RET_LOG(MediaLibraryDataManagerUtils::IsNumber(fileId), 0, "MultistagesCapture, get fileId fail");
    CHECK_AND_RETURN_RET_LOG(CheckAndReport(ret >= 0, std::stoi(fileId), CaptureFaultType::UPDATE_DB_TIMEOUT,
        "UpdateIsTempAndDirty failed"), 0, "UpdateIsTempAndDirty failed, ret: %{public}d", ret);
    if (photoExtInfo.oldFilePath != "") {
        UpdateEditDataPath(photoExtInfo.oldFilePath, photoExtInfo.extension);
    }
    tracer.Start("MediaLibraryPhotoOperations::SavePicture");
    std::shared_ptr<Media::Picture> resultPicture = nullptr;
    if (!fileType.empty()) {
        SavePicture(stoi(fileType), stoi(fileId), getPicRet, photoExtInfo, resultPicture);
        MEDIA_DEBUG_LOG("MultistagesCapture, save picture end, fileId: %{public}s", fileId.c_str());
    }
    tracer.Finish();
    if (containsAddResource == CONTAIN_ADD_RESOURCE_TRUE) {
        MEDIA_ERR_LOG("MultistagesCapture Success, no need scanfile, fileId: %{public}s, ret: %{public}d",
            fileId.c_str(), ret);
        return ret;
    }
    string needScanStr = cmd.GetQuerySetParam(CONST_MEDIA_OPERN_KEYWORD);
    CHECK_AND_RETURN_RET(HandleScanFile(resultPicture, fileId), 0);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "MultistagesCapture Success, fileId: %{public}s, ret: %{public}d, needScanStr: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, fileId.c_str(), ret, needScanStr.c_str());
    return ret;
}

int32_t MediaLibraryPhotoOperations::SaveCameraPhoto(MediaLibraryCommand &cmd)
{
    MultiStagesCaptureDfxCaptureTimes::GetInstance().AddCaptureTimes(CaptureMessageType::SAVE_ASSET);
    string fileId = cmd.GetQuerySetParam(PhotoColumn::MEDIA_ID);
    string photoId;
    int32_t fileIdNum = 0;
    if (!MediaLibraryDataManagerUtils::IsNumber(fileId) ||
        !MediaStringUtils::ConvertToInt(fileId, fileIdNum)) {
        MEDIA_ERR_LOG("MultistagesCapture, get fileId fail");
        return E_ERR;
    }
    GetPhotoIdByFileId(fileIdNum, photoId);
    int32_t subType = 0;
    string subTypeStr = cmd.GetQuerySetParam(PhotoColumn::PHOTO_SUBTYPE);
    if (!MediaStringUtils::ConvertToInt(subTypeStr, subType)) {
        subType = 0;
    }

    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::START);
    int32_t ret = HandleSaveCameraPhoto(cmd);
    if (ret <= 0) {
        MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().RemoveTime(photoId);
    } else {
        MultiStagesCaptureDfxCaptureTimes::GetInstance().AddCaptureTimes(
            CaptureMessageType::CAPTURE_IMAGE_TIMES_SUCCESS);
        MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::END);
        MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().Report(photoId, false, subType);
    }

    CameraPipelineType type = CameraPipelineType::UNDEFINED;
    auto pipeline = MultistagesCameraCaptureManager::GetInstance().GetPipelineByFileId(fileIdNum, type);
    if (pipeline == nullptr) {
        MEDIA_WARN_LOG("pipeline not support, pipeline is nullptr, type: %{public}d.", static_cast<int32_t>(type));
        return ret;
    }
    // 尝试清理数据
    pipeline->SaveCameraPhotoFinished();
    MultistagesCameraCaptureManager::GetInstance().DeletePipelineWithFileId(fileIdNum, false);
    return ret;
}

int32_t MediaLibraryPhotoOperations::SetVideoEnhancementAttr(MediaLibraryCommand &cmd)
{
    std::string videoId = cmd.GetQuerySetParam(PhotoColumn::PHOTO_ID);
    std::string fileId = cmd.GetQuerySetParam(MediaColumn::MEDIA_ID);
    std::string filePath = cmd.GetQuerySetParam(MediaColumn::MEDIA_FILE_PATH);
    if (filePath.find("..") != string::npos) {
        MEDIA_ERR_LOG("Invalid file path with path traversal: %{public}s",
            MediaPathUtils::DesensitizePath(filePath).c_str());
        return E_INVALID_VALUES;
    }
    int32_t fileIdNum = static_cast<int32_t>(std::strtoul(fileId.c_str(), nullptr, 10));
    VideoInfo videoInfo = {fileIdNum, VideoCount::SINGLE, filePath, "", ""};
    MultiStagesVideoCaptureManager::GetInstance().AddVideo(videoId, fileId, videoInfo);
    return E_OK;
}

static int32_t GetHiddenState(const ValuesBucket &values)
{
    ValueObject obj;
    auto ret = values.GetObject(MediaColumn::MEDIA_HIDDEN, obj);
    CHECK_AND_RETURN_RET(ret, E_INVALID_VALUES);
    int32_t hiddenState = 0;
    ret = obj.GetInt(hiddenState);
    CHECK_AND_RETURN_RET(ret == E_OK, E_INVALID_VALUES);
    return hiddenState == 0 ? 0 : 1;
}

static void SkipNotifyIfBurstMember(vector<string> &notifyUris)
{
    vector<string> tempUris;
    vector<string> ids;
    unordered_map<string, string> idUriMap;
    for (auto& uri : notifyUris) {
        string fileId = MediaLibraryDataManagerUtils::GetFileIdFromPhotoUri(uri);
        if (fileId.empty()) {
            return;
        }
        ids.push_back(fileId);
        idUriMap.insert({fileId, uri});
    }
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    vector<string> columns = {
        MediaColumn::MEDIA_ID,
    };
    NativeRdb::RdbPredicates rdbPredicates(PhotoColumn::PHOTOS_TABLE);
    rdbPredicates.In(MediaColumn::MEDIA_ID, ids);
    rdbPredicates.NotEqualTo(PhotoColumn::PHOTO_BURST_COVER_LEVEL, static_cast<int32_t>(BurstCoverLevelType::MEMBER));
    auto resultSet = uniStore->Query(rdbPredicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("IsAssetReadyById failed");
        return;
    }
    unordered_map<string, string>::iterator iter;
    while (resultSet->GoToNextRow() == E_OK) {
        int32_t fileId = get<int32_t>(ResultSetUtils::GetValFromColumn(MediaColumn::MEDIA_ID,
            resultSet, TYPE_INT32));
        if ((iter = idUriMap.find(to_string(fileId))) != idUriMap.end()) {
            tempUris.push_back(iter->second);
        }
    }
    resultSet->Close();
    notifyUris.swap(tempUris);
}

static void SendHideNotify(vector<string> &notifyUris, const int32_t hiddenState)
{
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_LOG(watch != nullptr, "notify watch is nullptr");
    int hiddenAlbumId = watch->GetAlbumIdBySubType(PhotoAlbumSubType::HIDDEN);
    CHECK_AND_RETURN_LOG(hiddenAlbumId > 0, "hiddenAlbumId is invalid");

    NotifyType assetNotifyType;
    NotifyType albumNotifyType;
    NotifyType hiddenAlbumNotifyType;
    if (hiddenState > 0) {
        assetNotifyType = NotifyType::NOTIFY_REMOVE;
        albumNotifyType = NotifyType::NOTIFY_ALBUM_REMOVE_ASSET;
        hiddenAlbumNotifyType = NotifyType::NOTIFY_ALBUM_ADD_ASSET;
    } else {
        assetNotifyType = NotifyType::NOTIFY_ADD;
        albumNotifyType = NotifyType::NOTIFY_ALBUM_ADD_ASSET;
        hiddenAlbumNotifyType = NotifyType::NOTIFY_ALBUM_REMOVE_ASSET;
    }
    vector<int64_t> formIds;
    SkipNotifyIfBurstMember(notifyUris);
    for (auto &notifyUri : notifyUris) {
        watch->Notify(notifyUri, assetNotifyType);
        watch->Notify(notifyUri, albumNotifyType, 0);
        watch->Notify(notifyUri, hiddenAlbumNotifyType, hiddenAlbumId);
        if (!hiddenState) {
            watch->Notify(notifyUri, NotifyType::NOTIFY_THUMB_ADD);
        }
    }
    if (MAP_OPERATION_FLAG) {
        MEDIA_INFO_LOG("map operation flag is true");
        MediaLibraryFormMapOperations::GetFormIdsByUris(notifyUris, formIds);
        if (!formIds.empty()) {
            MediaLibraryFormMapOperations::PublishedChange("", formIds, false);
        }
    }
}

static void HideNonMediaPhotos(int32_t hiddenState, const std::vector<std::string> &fileIds,
    AccurateRefresh::AssetAccurateRefresh &assetRefresh, int32_t &changedRows)
{
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    CHECK_AND_RETURN(!fileIds.empty());
    Task::TaskGuard guard(Task::TaskType::LAKE_HIDE);
    ConsistencyCheckManager::GetInstance().Interrupt();
    constexpr const char *HIDE_SCENE = "hide";
    Task::TaskId taskId = guard.GetTaskId();
    CHECK_AND_RETURN_LOG(OperationPersistence::Save(HIDE_SCENE, taskId, fileIds) == E_OK,
        "Save failed, taskId=%{public}s", taskId.c_str());
    if (hiddenState == 0) {
        int32_t lakeRows = LakeFileOperations::MoveAssetsToLake(assetRefresh, fileIds,
            HiddenStateInfo{HiddenState::NOT_HIDDEN});
        CHECK_AND_PRINT_LOG(lakeRows >= 0, "recover inner anco file error when cancel hide asset");
        changedRows += (lakeRows > 0 ? lakeRows : 0);
        int32_t ret = FileManagerAssetOperations::MoveAssetsToFileManager(assetRefresh, fileIds);
        CHECK_AND_PRINT_LOG(ret == E_OK, "recover inner file manager error when cancel hide asset");
    } else {
        int32_t lakeRows = LakeFileOperations::MoveAssetsFromLake(assetRefresh, fileIds,
            HiddenStateInfo{HiddenState::HIDDEN});
        CHECK_AND_PRINT_LOG(lakeRows >= 0, "hide photo inner anco file error");
        changedRows += (lakeRows > 0 ? lakeRows : 0);
        int32_t ret =
            FileManagerAssetOperations::MoveAssetsFromFileManager(assetRefresh, fileIds, true);
        CHECK_AND_PRINT_LOG(ret == E_OK, "hide photo inner file manager error");
    }
    OperationPersistence::Remove(HIDE_SCENE, taskId);
#endif
}

static std::vector<std::string> GetNonMediaFileIdsForHidePhotos(const std::vector<std::string> &fileIds)
{
    std::vector<std::string> nonMediafileIds;
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, nonMediafileIds, "RdbStore is null");

    std::vector<std::string> columns = { MediaColumn::MEDIA_ID, PhotoColumn::PHOTO_POSITION,
        PhotoColumn::PHOTO_STORAGE_PATH };
    NativeRdb::RdbPredicates rdbPredicates(PhotoColumn::PHOTOS_TABLE);
    rdbPredicates.In(MediaColumn::MEDIA_ID, fileIds);
    auto resultSet = rdbStore->Query(rdbPredicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, nonMediafileIds, "Query failed, resultSet is nullptr");

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t fileId = GetInt32Val(MediaColumn::MEDIA_ID, resultSet);
        int32_t position = GetInt32Val(PhotoColumn::PHOTO_POSITION, resultSet);
        std::string storagePath = GetStringVal(PhotoColumn::PHOTO_STORAGE_PATH, resultSet);
        CHECK_AND_CONTINUE(!storagePath.empty() && (position == static_cast<int32_t>(PhotoPositionType::LOCAL) ||
            position == static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD)));
        nonMediafileIds.push_back(std::to_string(fileId));
    }
    resultSet->Close();
    return nonMediafileIds;
}

static bool HasShareAsset(NativeRdb::RdbPredicates predicates, const vector<string> &fileIds)
{
    if (predicates.GetTableName() != PhotoColumn::PHOTOS_TABLE) {
        MEDIA_INFO_LOG("Invalid table name: %{public}s", predicates.GetTableName().c_str());
        return false;
    }
    NativeRdb::AbsRdbPredicates predicatesNew(predicates.GetTableName());
    predicatesNew.In(PhotoColumn::MEDIA_ID, fileIds);
    predicatesNew.EqualTo(PhotoColumn::PHOTO_IS_SHARED, to_string(static_cast<int>(PhotoSharedType::SHARED)));
    vector<string> columns { MediaColumn::MEDIA_ID };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicatesNew, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, false, "resultSet is nullptr");
    int32_t rowCount = 0;
    if (resultSet->GetRowCount(rowCount) != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("GetRowCount error");
        resultSet->Close();
        return false;
    }
    resultSet->Close();
    return (rowCount > 0) ? true : false;
}

static int32_t HidePhotos(MediaLibraryCommand &cmd)
{
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::HIDE_PHOTOS_BUSSINESS_NAME);
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::HidePhotos");
    int64_t startTime = MediaFileUtils::UTCTimeMilliSeconds();

    int32_t hiddenState = GetHiddenState(cmd.GetValueBucket());
    CHECK_AND_RETURN_RET(hiddenState >= 0, hiddenState);

    RdbPredicates predicates = RdbUtils::ToPredicates(cmd.GetDataSharePred(), PhotoColumn::PHOTOS_TABLE);

    vector<string> notifyUris = predicates.GetWhereArgs();
    MEDIA_INFO_LOG("Hide %{public}zu Photos, hiddenState: %{public}d", notifyUris.size(), hiddenState);
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(predicates);
    vector<string> hideFileIds = predicates.GetWhereArgs();
    CHECK_AND_RETURN_RET_LOG(!HasShareAsset(predicates, hideFileIds), E_INVALID_VALUES,
        "HidePhotos does not support shared album asset");
    const vector<string> fileIds = predicates.GetWhereArgs();
    if (hiddenState != 0) {
        MediaLibraryPhotoOperations::UpdateSourcePath(fileIds);
    } else {
        MediaLibraryAlbumOperations::DealwithNoAlbumAssets(fileIds);
    }
    ValuesBucket values;
    values.Put(MediaColumn::MEDIA_HIDDEN, hiddenState);
    if (predicates.GetTableName() == PhotoColumn::PHOTOS_TABLE) {
        values.PutLong(PhotoColumn::PHOTO_HIDDEN_TIME, hiddenState ? MediaFileUtils::UTCTimeMilliSeconds() : 0);
    }
    // 仅批量更新媒体资产的隐藏状态，非媒体资产的更新在各自函数内部实现
    const vector<string> nonMediafileIds = GetNonMediaFileIdsForHidePhotos(fileIds);
    MEDIA_INFO_LOG("Size: fileIds: %{public}zu, nonMediafileIds: %{public}zu", fileIds.size(), nonMediafileIds.size());
    RdbPredicates mediaPredicates = predicates;
    mediaPredicates.And()->NotIn(MediaColumn::MEDIA_ID, nonMediafileIds);
    int32_t changedRows = assetRefresh.UpdateWithDateTime(values, mediaPredicates);
    CHECK_AND_RETURN_RET(changedRows >= 0, changedRows);
    HideNonMediaPhotos(hiddenState, nonMediafileIds, assetRefresh, changedRows);
    assetRefresh.RefreshAlbum(NotifyAlbumType::SYS_ALBUM);
    MediaAnalysisHelper::StartMediaAnalysisServiceAsync(
        static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), notifyUris);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore");
    MediaLibraryRdbUtils::UpdateAnalysisAlbumByUri(rdbStore, notifyUris);
    assetRefresh.RefreshAlbum(NotifyAlbumType::SYS_ALBUM);
    SendHideNotify(notifyUris, hiddenState);
    assetRefresh.Notify();
    int64_t endTime = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("HidePhotos end, changedRows: %{public}d, timeCostInMs: %{public}" PRId64, changedRows,
        endTime - startTime);
    return changedRows;
}

static int32_t GetFavoriteState(const ValuesBucket& values)
{
    ValueObject obj;
    bool isValid = values.GetObject(PhotoColumn::MEDIA_IS_FAV, obj);
    CHECK_AND_RETURN_RET(isValid, E_INVALID_VALUES);

    int32_t favoriteState = -1;
    int ret = obj.GetInt(favoriteState);
    bool cond = (ret != E_OK || (favoriteState != 0 && favoriteState != 1));
    CHECK_AND_RETURN_RET(!cond, E_INVALID_VALUES);
    return favoriteState;
}

static bool CheckExistsHiddenPhoto(std::shared_ptr<MediaLibraryRdbStore> rdbStore, RdbPredicates predicates)
{
    string where = predicates.GetWhereClause() + " AND " + MediaColumn::MEDIA_HIDDEN + " > 0";
    NativeRdb::AbsRdbPredicates predicatesNew(predicates.GetTableName());
    predicatesNew.SetWhereClause(where);
    predicatesNew.SetWhereArgs(predicates.GetWhereArgs());
    vector<string> columns { MediaColumn::MEDIA_ID };
    shared_ptr<NativeRdb::ResultSet> resultSet = MediaLibraryRdbStore::QueryWithFilter(predicatesNew, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("Result set is empty");
        return false;
    }
    int32_t rowCount = 0;
    int32_t ret = resultSet->GetRowCount(rowCount);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("result set get row count err %{public}d", ret);
        return false;
    }
    return rowCount > 0;
}

static int32_t BatchSetFavorite(MediaLibraryCommand& cmd)
{
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::SET_ASSETS_FAVORITE_BUSSINESS_NAME);
    int32_t favoriteState = GetFavoriteState(cmd.GetValueBucket());
    CHECK_AND_RETURN_RET_LOG(favoriteState >= 0, favoriteState, "Failed to get favoriteState");

    RdbPredicates predicates = RdbUtils::ToPredicates(cmd.GetDataSharePred(), PhotoColumn::PHOTOS_TABLE);
    vector<string> notifyUris = predicates.GetWhereArgs();
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(predicates);
    ValuesBucket values;
    values.Put(PhotoColumn::MEDIA_IS_FAV, favoriteState);
    int32_t updatedRows = assetRefresh.UpdateWithDateTime(values, predicates);
    CHECK_AND_RETURN_RET_LOG(updatedRows >= 0, E_HAS_DB_ERROR, "Failed to set favorite, err: %{public}d", updatedRows);
    assetRefresh.RefreshAlbum();
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    int favAlbumId = watch->GetAlbumIdBySubType(PhotoAlbumSubType::FAVORITE);
    if (favAlbumId > 0) {
        NotifyType type = favoriteState ? NotifyType::NOTIFY_ALBUM_ADD_ASSET : NotifyType::NOTIFY_ALBUM_REMOVE_ASSET;
        for (const string& notifyUri : notifyUris) {
            watch->Notify(notifyUri, type, favAlbumId);
        }
    } else {
        MEDIA_WARN_LOG("Favorite album not found, failed to notify favorite album.");
    }

    for (const string& notifyUri : notifyUris) {
        watch->Notify(notifyUri, NotifyType::NOTIFY_UPDATE);
    }

    assetRefresh.Notify();
    CHECK_AND_WARN_LOG(static_cast<size_t>(updatedRows) == notifyUris.size(),
        "Try to notify %{public}zu items, but only %{public}d items updated.", notifyUris.size(), updatedRows);
    return updatedRows;
}

static string ParseUserComment(const std::string &userComment)
{
    std::string compatibleUserComment = MetadataExtractor::GetCompatibleUserComment(userComment);
    // 当设置备注时，传入备注不兼容仍使用原备注信息，保持Js侧setUserComment接口兼容性
    CHECK_AND_RETURN_RET(!compatibleUserComment.empty(), userComment);
    return compatibleUserComment;
}

static std::string GetUserComment(MediaLibraryCommand& cmd)
{
    ValueObject valueObject;
    bool hasUserComment = cmd.GetValueBucket().GetObject(PhotoColumn::PHOTO_USER_COMMENT, valueObject);
    CHECK_AND_RETURN_RET_LOG(hasUserComment, "", "Failed to get user comment from value bucket");
    std::string userComment;
    valueObject.GetString(userComment);
    return userComment;
}

int32_t MediaLibraryPhotoOperations::BatchSetUserComment(MediaLibraryCommand& cmd)
{
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::SET_ASSETS_USER_COMMENT_BUSSINESS_NAME);
    vector<shared_ptr<FileAsset>> fileAssetVector;
    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_TYPE, PhotoColumn::MEDIA_NAME };
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(*(cmd.GetAbsRdbPredicates()));

    int32_t errCode = GetFileAssetVectorFromDb(*(cmd.GetAbsRdbPredicates()),
        OperationObject::FILESYSTEM_PHOTO, fileAssetVector, columns);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode,
        "Failed to query file asset vector from db, errCode=%{private}d", errCode);
    RdbPredicates predicates = RdbUtils::ToPredicates(cmd.GetDataSharePred(), PhotoColumn::PHOTOS_TABLE);
    vector<string> notifyUris = predicates.GetWhereArgs();
    
    // 进行兼容性转换，写入数据库后再转换回来，写入图片exif的备注原封不动
    std::string userComment = GetUserComment(cmd);
    cmd.GetValueBucket().Put(PhotoColumn::PHOTO_USER_COMMENT, ParseUserComment(userComment));
    int32_t updateRows = UpdateFileInDb(cmd);
    cmd.GetValueBucket().Put(PhotoColumn::PHOTO_USER_COMMENT, userComment);

    CHECK_AND_RETURN_RET_LOG(updateRows >= 0, updateRows,
        "Update Photo in database failed, updateRows=%{public}d", updateRows);

    for (const auto& fileAsset : fileAssetVector) {
        errCode = SetUserComment(cmd, fileAsset);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to set user comment, errCode=%{private}d", errCode);
    }

    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    for (const auto& fileAsset : fileAssetVector) {
        string extraUri = MediaFileUtils::GetExtraUri(fileAsset->GetDisplayName(), fileAsset->GetPath());
        string assetUri = MediaFileUtils::GetUriByExtrConditions(
            PhotoColumn::PHOTO_URI_PREFIX, to_string(fileAsset->GetId()), extraUri);
        watch->Notify(assetUri, NotifyType::NOTIFY_UPDATE);
    }
    MediaAnalysisHelper::StartMediaAnalysisServiceAsync(
        static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), notifyUris);
    return updateRows;
}

static const std::unordered_map<int, int> ORIENTATION_MAP = {
    {0, ORIENTATION_0},
    {90, ORIENTATION_90},
    {180, ORIENTATION_180},
    {270, ORIENTATION_270}
};

static int32_t CreateImageSource(
    const std::shared_ptr<FileAsset> &fileAsset, std::unique_ptr<ImageSource> &imageSource)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is null");
    string filePath = fileAsset->GetFilePath();
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
    filePath = MediaFileAccessUtils::GetAssetRealPath(filePath);
#endif
    string extension = MediaFileUtils::GetExtensionFromPath(filePath);
    SourceOptions opts;
    opts.formatHint = "image/" + extension;
    uint32_t err = E_OK;
    imageSource = ImageSource::CreateImageSource(filePath, opts, err);
    if (err != E_OK || imageSource == nullptr) {
        MEDIA_ERR_LOG("Failed to obtain image exif, err = %{public}d", err);
        return E_INVALID_VALUES;
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::UpdateOrientationAllExif(
    MediaLibraryCommand &cmd, const std::shared_ptr<FileAsset> &fileAsset, string &currentOrientation)
{
    std::unique_ptr<ImageSource> imageSource;
    uint32_t err = E_OK;
    if (CreateImageSource(fileAsset, imageSource) != E_OK) {
        return E_INVALID_VALUES;
    }

    err = imageSource->GetImagePropertyString(0, PHOTO_DATA_IMAGE_ORIENTATION, currentOrientation);
    if (err != E_OK) {
        currentOrientation = "";
        MEDIA_WARN_LOG("The rotation angle exlf of the image is empty");
    }

    MEDIA_INFO_LOG("Update image exif information, DisplayName=%{private}s, Orientation=%{private}d",
        fileAsset->GetDisplayName().c_str(), fileAsset->GetOrientation());

    ValuesBucket &values = cmd.GetValueBucket();
    ValueObject valueObject;
    CHECK_AND_RETURN_RET(values.GetObject(PhotoColumn::PHOTO_ORIENTATION, valueObject), E_OK);
    int32_t cmdOrientation;
    valueObject.GetInt(cmdOrientation);

    auto imageSourceOrientation = ORIENTATION_MAP.find(cmdOrientation);
    CHECK_AND_RETURN_RET_LOG(imageSourceOrientation != ORIENTATION_MAP.end(), E_INVALID_VALUES,
        "imageSourceOrientation value is invalid.");

    string exifStr = fileAsset->GetAllExif();
    if (!exifStr.empty() && nlohmann::json::accept(exifStr)) {
        nlohmann::json exifJson = nlohmann::json::parse(exifStr, nullptr, false);
        CHECK_AND_RETURN_RET_LOG(!exifJson.is_discarded(), E_INVALID_VALUES, "JSON parse error");
        exifJson["Orientation"] = imageSourceOrientation->second;
        exifStr = exifJson.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        CHECK_AND_RETURN_RET_LOG(!exifStr.empty(), E_INVALID_VALUES,
            "JSON dump error, failed to convert JSON to string");
        values.PutString(PhotoColumn::PHOTO_ALL_EXIF, exifStr);
    }

    err = imageSource->ModifyImageProperty(0, PHOTO_DATA_IMAGE_ORIENTATION,
        std::to_string(imageSourceOrientation->second), fileAsset->GetFilePath());
    CHECK_AND_RETURN_RET_LOG(err == E_OK, E_INVALID_VALUES,
        "Modify image property all exif failed, err = %{public}d", err);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::HandleLakeAssetRename(AccurateRefresh::AccurateRefreshBase &refresh,
    MediaLibraryCommand &cmd, const std::shared_ptr<FileAsset> &fileAsset)
{
    ValueObject valueDisplayName;
    string newDisplayName;
    if (cmd.GetValueBucket().GetObject(MediaColumn::MEDIA_NAME, valueDisplayName)) {
        valueDisplayName.GetString(newDisplayName);
    }
    if (!newDisplayName.empty() && newDisplayName != fileAsset->GetDisplayName() &&
        !fileAsset->GetStoragePath().empty()) {
        return LakeFileOperations::RenamePhoto(
            refresh, fileAsset->GetId(), newDisplayName, fileAsset->GetStoragePath(), fileAsset->GetFilePath());
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::UpdateOrientationExif(MediaLibraryCommand &cmd,
    const shared_ptr<FileAsset> &fileAsset, bool &orientationUpdated, string &currentOrientation)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is null");
    ValuesBucket &values = cmd.GetValueBucket();
    ValueObject valueObject;
    if (!values.GetObject(PhotoColumn::PHOTO_ORIENTATION, valueObject)) {
        MEDIA_INFO_LOG("No need update orientation.");
        return E_OK;
    }
    bool cond = ((fileAsset->GetMediaType() != MEDIA_TYPE_IMAGE) ||
        (fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)));
    CHECK_AND_RETURN_RET_LOG(!cond,
        E_INVALID_VALUES, "Only images support rotation.");
    int32_t errCode = UpdateOrientationAllExif(cmd, fileAsset, currentOrientation);
    if (errCode == E_OK) {
        orientationUpdated = true;
    }
    return errCode;
}

int32_t IsSystemAlbumMovement(MediaLibraryCommand &cmd, bool &isSystemAlbum)
{
    static vector<int32_t> systemAlbumIds;
    static std::mutex systemAlbumIdsMutex;
    std::lock_guard<std::mutex> lock(systemAlbumIdsMutex);
    if (systemAlbumIds.empty()) {
        auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, E_HAS_DB_ERROR, "rdbstore is nullptr");
        vector<string> columns = {PhotoAlbumColumns::ALBUM_ID};
        NativeRdb::RdbPredicates rdbPredicates(PhotoAlbumColumns::TABLE);
        rdbPredicates.EqualTo(PhotoAlbumColumns::ALBUM_TYPE, static_cast<int32_t>(PhotoAlbumType::SYSTEM));
        auto resultSet = uniStore->Query(rdbPredicates, columns);
        CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Failed to query system albums");

        while (resultSet->GoToNextRow() == E_OK) {
            int32_t albumId =
                get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_ID, resultSet, TYPE_INT32));
            systemAlbumIds.push_back(albumId);
        }
        resultSet->Close();
    }

    auto whereClause = cmd.GetAbsRdbPredicates()->GetWhereClause();
    auto whereArgs = cmd.GetAbsRdbPredicates()->GetWhereArgs();
    int32_t oriAlbumId = MediaLibraryAssetOperations::GetAlbumIdByPredicates(whereClause, whereArgs);
    isSystemAlbum = std::find(systemAlbumIds.begin(), systemAlbumIds.end(), oriAlbumId) != systemAlbumIds.end();
    return E_OK;
}

void GetSystemMoveAssets(AbsRdbPredicates &predicates)
{
    const vector<string> &whereUriArgs = predicates.GetWhereArgs();
    CHECK_AND_RETURN_LOG(whereUriArgs.size() > 1, "Move vector empty when move from system album");
    vector<string> whereIdArgs;
    whereIdArgs.reserve(whereUriArgs.size() - 1);
    for (size_t i = 1; i < whereUriArgs.size(); ++i) {
        whereIdArgs.push_back(whereUriArgs[i]);
    }
    predicates.SetWhereArgs(whereIdArgs);
}

int32_t PrepareUpdateArgs(std::vector<std::string> fileIds, std::map<int32_t, std::vector<int32_t>> &ownerAlbumIds,
    std::vector<std::string> &assetString, RdbPredicates &predicates)
{
    for (const auto &fileAsset : fileIds) {
        assetString.push_back(fileAsset);
    }

    predicates.And()->In(PhotoColumn::MEDIA_ID, assetString);
    vector<string> columns = { PhotoColumn::PHOTO_OWNER_ALBUM_ID, PhotoColumn::MEDIA_ID };
    auto resultSetQuery = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSetQuery != nullptr, E_INVALID_ARGUMENTS, "album id is not exist");
    while (resultSetQuery->GoToNextRow() == NativeRdb::E_OK) {
        int32_t albumId = 0;
        albumId = GetInt32Val(PhotoColumn::PHOTO_OWNER_ALBUM_ID, resultSetQuery);
        ownerAlbumIds[albumId].push_back(GetInt32Val(MediaColumn::MEDIA_ID, resultSetQuery));
    }
    resultSetQuery->Close();
    return E_OK;
}

enum MoveStrategy {
    FROM_FILEMANAGER_TO_MEDIA,
    FROM_FILEMANAGER_TO_FILEMANAGER,
    FROM_LAKE_TO_FILEMANAGER,
    FROM_MEDIA_TO_FILEMANAGER,
};

struct MoveInfo {
    string fileId;
    AssetOperationInfo srcObj;
};

static std::string ToArgsStringWithComma(const std::vector<std::string> &fileIds)
{
    std::stringstream os;
    for (size_t i = 0; i < fileIds.size(); ++i) {
        os << '?';
        if (i != fileIds.size() - 1) {
            os << ",";
        }
    }
    return os.str();
}

static void InsertOrUpdate(unordered_map<MoveStrategy, vector<string>>& partition, MoveStrategy strategy,
    const string &fileId)
{
    if (partition.find(strategy) == partition.end()) {
        partition[strategy] = {fileId};
    } else {
        partition[strategy].push_back(fileId);
    }
}

static unordered_map<MoveStrategy, vector<string>> BuildMoveStrategyPatitions(const vector<string> &fileIds,
    int targetAlbumId)
{
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, {}, "rdbstore is nullptr");

    vector<string> columns = {PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumColumns::ALBUM_ID};
    NativeRdb::RdbPredicates rdbPredicates(PhotoAlbumColumns::TABLE);
    rdbPredicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, targetAlbumId);
    auto resultSet = uniStore->Query(rdbPredicates, columns);
    CHECK_AND_RETURN_RET_LOG(TryToGoToFirstRow(resultSet), {}, "Failed to query system albums");

    PhotoAlbumSubType targetSubtype =
        static_cast<PhotoAlbumSubType>(GetInt32Val(PhotoAlbumColumns::ALBUM_SUBTYPE, resultSet));

    string argsStr = ToArgsStringWithComma(fileIds);
    string queryOwnerTypeSql =
        "SELECT file_id, storage_path, pa.album_subtype AS OwnerAlbumSubtype "
        "FROM Photos p "
        "LEFT JOIN PhotoAlbum pa "
        "   ON pa.album_id = p.owner_album_id "
        "WHERE p.file_id IN  (" + argsStr + ")";
    resultSet = uniStore->QuerySql(queryOwnerTypeSql, fileIds);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, {}, "Failed to query system albums");
    unordered_map<MoveStrategy, vector<string>> partition;
    while (resultSet->GoToNextRow() == E_OK) {
        PhotoAlbumSubType ownerSubtype = static_cast<PhotoAlbumSubType>(GetInt32Val("OwnerAlbumSubtype", resultSet));
        int32_t fileId = GetInt32Val("file_id", resultSet);
        std::string storagePath = GetStringVal("storage_path", resultSet);
        bool isLakeAsset = storagePath.find(LAKE_PATH_PREFIX) != std::string::npos;
        if (ownerSubtype == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
            if (targetSubtype == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
                InsertOrUpdate(partition, MoveStrategy::FROM_FILEMANAGER_TO_FILEMANAGER, to_string(fileId));
            } else if (targetSubtype != PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
                InsertOrUpdate(partition, MoveStrategy::FROM_FILEMANAGER_TO_MEDIA, to_string(fileId));
            }
        } else {
            if (isLakeAsset && targetSubtype == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
                InsertOrUpdate(partition, MoveStrategy::FROM_LAKE_TO_FILEMANAGER, to_string(fileId));
            } else if (!isLakeAsset && targetSubtype == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
                InsertOrUpdate(partition, MoveStrategy::FROM_MEDIA_TO_FILEMANAGER, to_string(fileId));
            }
        }
    }
    return partition;
}

static void UpdateMetadataFileManagerToMedia(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &fileIds)
{
    if (fileIds.empty()) {
        return;
    }
    string argsStr = ToArgsStringWithComma(fileIds);
    string updateSql = "UPDATE Photos SET file_source_type = 0, "
        "storage_path = (CASE WHEN burst_cover_level = 1 THEN '' ELSE storage_path END) "
        "where file_id IN (" + argsStr + ")";
    std::vector<ValueObject> fileIdArgs;
    fileIdArgs.reserve(fileIds.size());

    for (const auto& fileIdStr : fileIds) {
        int fileIdInt = atoi(fileIdStr.c_str());
        if (fileIdInt > 0) {
            fileIdArgs.emplace_back(fileIdInt);
        }
    }
    int32_t ret = assetRefresh->ExecuteSql(updateSql, fileIdArgs, RdbOperation::RDB_OPERATION_UPDATE);
    CHECK_AND_RETURN_LOG(ret == E_OK, "Failed to update storage path and file source type, ret=%{public}d", ret);
}

static void UpdateMetadataFileManagerToFileManager(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &fileIds, const string &targetPath)
{
    if (fileIds.empty()) {
        return;
    }
    string argsStr = ToArgsStringWithComma(fileIds);
    string updateSql = "UPDATE Photos SET file_source_type = 1, "
        "storage_path = (CASE WHEN burst_cover_level = 1 THEN CONCAT('" + targetPath + "', '', display_name) "
        "ELSE storage_path END) "
        "where file_id IN (" + argsStr + ")";
    std::vector<ValueObject> fileIdArgs;
    fileIdArgs.reserve(fileIds.size());

    for (const auto& fileIdStr : fileIds) {
        int fileIdInt = atoi(fileIdStr.c_str());
        if (fileIdInt > 0) {
            fileIdArgs.emplace_back(fileIdInt);
        }
    }
    int32_t ret = assetRefresh->ExecuteSql(updateSql, fileIdArgs, RdbOperation::RDB_OPERATION_UPDATE);
    CHECK_AND_RETURN_LOG(ret == E_OK, "Failed to update storage path and file source type, ret=%{public}d", ret);
}

static void UpdateMetadataMediaToFileManager(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &fileIds, const string &targetPath)
{
    if (fileIds.empty()) {
        return;
    }
    string argsStr = ToArgsStringWithComma(fileIds);
    string updateSql = "UPDATE Photos SET file_source_type = 1, "
        "storage_path = (CASE WHEN burst_cover_level = 1 THEN CONCAT('" + targetPath + "', '', display_name) "
        "ELSE storage_path END) "
        "where file_id IN (" + argsStr + ")";
    std::vector<ValueObject> fileIdArgs;
    fileIdArgs.reserve(fileIds.size());
    for (const auto& fileIdStr : fileIds) {
        int fileIdInt = atoi(fileIdStr.c_str());
        if (fileIdInt > 0) {
            fileIdArgs.emplace_back(fileIdInt);
        }
    }
    int32_t ret = assetRefresh->ExecuteSql(updateSql, fileIdArgs, RdbOperation::RDB_OPERATION_UPDATE);
    CHECK_AND_RETURN_LOG(ret == E_OK, "Failed to update storage path and file source type, ret=%{public}d", ret);
}

static void UpdateMetadataLakeToFileManager(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &fileIds, const string &targetPath)
{
    if (fileIds.empty()) {
        return;
    }
    string argsStr = ToArgsStringWithComma(fileIds);
    string updateSql = "UPDATE Photos SET "
        "file_source_type = 1, "
        "storage_path = (CASE WHEN burst_cover_level = 1 THEN CONCAT('" + targetPath + "', '', display_name) "
        "ELSE storage_path END) "
        "where file_id IN (" + argsStr + ")";
    std::vector<ValueObject> fileIdArgs;
    fileIdArgs.reserve(fileIds.size());

    for (const auto& fileIdStr : fileIds) {
        int fileIdInt = atoi(fileIdStr.c_str());
        if (fileIdInt > 0) {
            fileIdArgs.emplace_back(fileIdInt);
        }
    }
    int32_t ret = assetRefresh->ExecuteSql(updateSql, fileIdArgs, RdbOperation::RDB_OPERATION_UPDATE);
    CHECK_AND_RETURN_LOG(ret == E_OK, "Failed to update storage path and file source type, ret=%{public}d", ret);
}

static vector<MoveInfo> BuildMoveInfo(const vector<string> & ids,
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh)
{
    vector<MoveInfo> moveInfos;
    for (const auto &id : ids) {
        AssetOperationInfo srcObj = AssetOperationInfo::CreateFromFileId(id);
        srcObj.SetAssetRefresh(assetRefresh);
        MoveInfo info { id, srcObj };
        moveInfos.push_back(info);
    }
    return moveInfos;
}

static void MoveFileFileManagerToMedia(const vector<MoveInfo> &idsToMove)
{
    for (const auto& id : idsToMove) {
        PhotoPositionType position = static_cast<PhotoPositionType>(id.srcObj.GetAssetInfo()->GetPosition());
        if (position == PhotoPositionType::LOCAL || position == PhotoPositionType::LOCAL_AND_CLOUD) {
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, true);
            MediaFileAccessUtils::MoveAsset(id.srcObj, id.srcObj.GetAssetPath(), FileSourceType::MEDIA, true);
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, false);
        }
    }
}

static void MoveFileFileManagerToFileManager(const vector<MoveInfo> &idsToMove, const string &targetPath)
{
    for (const auto& id : idsToMove) {
        PhotoPositionType position = static_cast<PhotoPositionType>(id.srcObj.GetAssetInfo()->GetPosition());
        if (position == PhotoPositionType::LOCAL || position == PhotoPositionType::LOCAL_AND_CLOUD) {
            std::string path = targetPath + id.srcObj.GetAssetInfo()->GetDisplayName();
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, true);
            MediaFileAccessUtils::MoveAsset(id.srcObj, path, FileSourceType::FILE_MANAGER, true);
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, false);
        }
    }
}

static void MoveFileMediaToFileManager(const vector<MoveInfo> &idsToMove, const string &targetPath)
{
    for (const auto& id : idsToMove) {
        PhotoPositionType position = static_cast<PhotoPositionType>(id.srcObj.GetAssetInfo()->GetPosition());
        if (position == PhotoPositionType::LOCAL || position == PhotoPositionType::LOCAL_AND_CLOUD) {
            std::string path = targetPath + id.srcObj.GetAssetInfo()->GetDisplayName();
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, true);
            MediaFileAccessUtils::MoveAsset(id.srcObj, path, FileSourceType::FILE_MANAGER, true);
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, false);
        }
    }
}

static void MoveLakeToFileManager(const vector<MoveInfo> &idsToMove, const string &targetPath)
{
    for (const auto& id : idsToMove) {
        PhotoPositionType position = static_cast<PhotoPositionType>(id.srcObj.GetAssetInfo()->GetPosition());
        if (position == PhotoPositionType::LOCAL || position == PhotoPositionType::LOCAL_AND_CLOUD) {
            std::string path = targetPath + id.srcObj.GetAssetInfo()->GetDisplayName();
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, true);
            MediaFileAccessUtils::MoveAsset(id.srcObj, path, FileSourceType::FILE_MANAGER, true);
            FileParser::SetFileManagerScanFlagBySingle(id.fileId, false);
        }
    }
}

static void HandleFileManagerToFileManager(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &idsToMove, int32_t targetAlbumId)
{
    if (idsToMove.empty()) {
        return;
    }
    string targetPath;
    CHECK_AND_RETURN_LOG(
        MediaDuplicateCheckerUtils::getAlbumActualPathByAlbumId(to_string(targetAlbumId), targetPath) == E_OK,
        "Failed to get album actual path");
    CHECK_AND_RETURN_LOG(!targetPath.empty(), "targetPath is empty");
    vector<MoveInfo> moveInfos = BuildMoveInfo(idsToMove, assetRefresh);
    if (targetPath[targetPath.length() - 1] != '/') {
        targetPath += "/";
    }
    UpdateMetadataFileManagerToFileManager(assetRefresh, idsToMove, targetPath);
    MoveFileFileManagerToFileManager(moveInfos, targetPath);
}

static void DivideLakeAsset(const vector<string> &totalIds, vector<string> &mediaIds, vector<string> &lakeIds)
{
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN(uniStore != nullptr);
    string argsStr = ToArgsStringWithComma(totalIds);
    string queryOwnerTypeSql = "SELECT file_id, storage_path FROM Photos WHERE file_id IN  (" + argsStr + ")";
    auto resultSet = uniStore->QuerySql(queryOwnerTypeSql, totalIds);
    CHECK_AND_RETURN(resultSet != nullptr);
    while (resultSet->GoToNextRow() == E_OK) {
        int32_t fileId = GetInt32Val("file_id", resultSet);
        std::string storagePath = GetStringVal("storage_path", resultSet);
        bool isLakeAsset = storagePath.find(LAKE_PATH_PREFIX) != std::string::npos;
        if (isLakeAsset) {
            lakeIds.push_back(std::to_string(fileId));
        } else {
            mediaIds.push_back(std::to_string(fileId));
        }
    }
    resultSet->Close();
}

static void HandleLakeToFileManager(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &idsToMove, int32_t targetAlbumId)
{
    if (idsToMove.empty()) {
        return;
    }
    string targetPath;
    CHECK_AND_RETURN_LOG(
        MediaDuplicateCheckerUtils::getAlbumActualPathByAlbumId(to_string(targetAlbumId), targetPath) == E_OK,
        "Failed to get album actual path");
    CHECK_AND_RETURN_LOG(!targetPath.empty(), "targetPath is empty");
    vector<MoveInfo> moveInfos = BuildMoveInfo(idsToMove, assetRefresh);
    if (targetPath[targetPath.length() - 1] != '/') {
        targetPath += "/";
    }
    UpdateMetadataLakeToFileManager(assetRefresh, idsToMove, targetPath);
    MoveLakeToFileManager(moveInfos, targetPath);
}

static void HandleMediaToFileManager(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &idsToMove, int32_t targetAlbumId, bool isDivide = false)
{
    if (idsToMove.empty()) {
        return;
    }
    vector<string> mediaIds;
    if (isDivide) {
        vector<string> lakeIds;
        DivideLakeAsset(idsToMove, mediaIds, lakeIds);
        HandleLakeToFileManager(assetRefresh, lakeIds, targetAlbumId);
    } else {
        mediaIds = idsToMove;
    }
    CHECK_AND_RETURN(!mediaIds.empty());
    string targetPath;
    CHECK_AND_RETURN_LOG(
        MediaDuplicateCheckerUtils::getAlbumActualPathByAlbumId(to_string(targetAlbumId), targetPath) == E_OK,
        "Failed to get album actual path");
    CHECK_AND_RETURN_LOG(!targetPath.empty(), "targetPath is empty");
    vector<MoveInfo> moveInfos = BuildMoveInfo(idsToMove, assetRefresh);
    if (targetPath[targetPath.length() - 1] != '/') {
        targetPath += "/";
    }
    UpdateMetadataMediaToFileManager(assetRefresh, mediaIds, targetPath);
    MoveFileMediaToFileManager(moveInfos, targetPath);
}

static void HandleFileManagerToMedia(std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh,
    const vector<string> &idsToMove)
{
    if (idsToMove.empty()) {
        return;
    }
    vector<MoveInfo> moveInfos = BuildMoveInfo(idsToMove, assetRefresh);
    UpdateMetadataFileManagerToMedia(assetRefresh, idsToMove);
    MoveFileFileManagerToMedia(moveInfos);
}

static int32_t HandleOtherMoveOperationsPartitionById(AccurateRefresh::AssetAccurateRefresh &assetRefresh,
    const vector<string> &idsToMove, int32_t targetAlbumId)
{
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT)
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> refresh(&assetRefresh,
        [](AccurateRefresh::AssetAccurateRefresh*) {});
    unordered_map<MoveStrategy, vector<string>> partitions = BuildMoveStrategyPatitions(idsToMove, targetAlbumId);
    if (partitions.empty()) {
        return E_ERR;
    }
    HandleLakeToFileManager(refresh, partitions[MoveStrategy::FROM_LAKE_TO_FILEMANAGER], targetAlbumId);
    HandleMediaToFileManager(refresh, partitions[MoveStrategy::FROM_MEDIA_TO_FILEMANAGER], targetAlbumId);
    HandleFileManagerToMedia(refresh, partitions[MoveStrategy::FROM_FILEMANAGER_TO_MEDIA]);
    HandleFileManagerToFileManager(refresh, partitions[MoveStrategy::FROM_FILEMANAGER_TO_FILEMANAGER],
        targetAlbumId);
    CHECK_AND_RETURN_RET(partitions.size() != 0, E_ERR);
    return E_OK;
#endif
    return E_ERR;
}

int32_t UpdateSystemRows(std::vector<std::string> fileIds, int32_t targetAlbumId)
{
    std::map<int32_t, std::vector<int32_t>> ownerAlbumIds;
    vector<string> assetString;
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    CHECK_AND_RETURN_RET(
        PrepareUpdateArgs(fileIds, ownerAlbumIds, assetString, predicates) == E_OK, E_INVALID_ARGUMENTS);
    ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(targetAlbumId));
    NativeRdb::AbsRdbPredicates initPredicates(PhotoColumn::PHOTOS_TABLE);
    initPredicates.In(PhotoColumn::MEDIA_ID, fileIds);
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::UPDATE_SYSTEM_ASSET_BUSSINESS_NAME);
    int32_t ret = assetRefresh.Init(initPredicates);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "fail to init");
    int32_t lakeRet {E_ERR};
    int32_t fileRet {E_ERR};
#ifdef MEDIALIBRARY_FILE_MGR_SUPPORT
    fileRet = HandleOtherMoveOperationsPartitionById(assetRefresh, fileIds, targetAlbumId);
#endif
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    lakeRet = LakeFileOperations::MoveInnerLakeAssetsToNewAlbum(assetRefresh, fileIds, targetAlbumId);
#endif
    int32_t changedRows = assetRefresh.UpdateWithDateTime(values, predicates);
    CHECK_AND_RETURN_RET_LOG(changedRows >= 0, changedRows, "Update owner album id fail when move from system album");
    CHECK_AND_PRINT_LOG(lakeRet == E_OK || fileRet == E_OK, "move inner anco asset to system album error");
    CHECK_AND_EXECUTE(assetString.empty(), MediaAnalysisHelper::AsyncStartMediaAnalysisService(
        static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), assetString));

    assetRefresh.RefreshAlbum();
    for (auto it = ownerAlbumIds.begin(); it != ownerAlbumIds.end(); it++) {
        MEDIA_INFO_LOG("System album move assets target album id is: %{public}s", to_string(it->first).c_str());
        int32_t oriAlbumId = it->first;
        auto watch = MediaLibraryNotify::GetInstance();
        CHECK_AND_CONTINUE_ERR_LOG(watch != nullptr, "Can not get MediaLibraryNotify Instance");
        for (const auto &id : it->second) {
            watch->Notify(PhotoColumn::PHOTO_URI_PREFIX + to_string(id),
                NotifyType::NOTIFY_ALBUM_REMOVE_ASSET, oriAlbumId);
            watch->Notify(PhotoColumn::PHOTO_URI_PREFIX + to_string(id),
                NotifyType::NOTIFY_ALBUM_ADD_ASSET, targetAlbumId);
        }
    }
    assetRefresh.Notify();
    return changedRows;
}

static int32_t QueryAlbumSubtypes(int targetAlbumId, int oriAlbumId, pair<PhotoAlbumSubType, PhotoAlbumSubType> &out)
{
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, E_HAS_DB_ERROR, "rdbstore is nullptr");
    vector<string> columns = {PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumColumns::ALBUM_ID};
    NativeRdb::RdbPredicates rdbPredicates(PhotoAlbumColumns::TABLE);
    rdbPredicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, targetAlbumId);
    rdbPredicates.Or();
    rdbPredicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, oriAlbumId);
    auto resultSet = uniStore->Query(rdbPredicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Failed to query system albums");

    bool firstFilled = false;
    bool secondFilled = false;
    while (resultSet->GoToNextRow() == E_OK) {
        int32_t albumId = GetInt32Val(PhotoAlbumColumns::ALBUM_ID, resultSet);
        if (albumId == oriAlbumId) {
            out.first = static_cast<PhotoAlbumSubType>(GetInt32Val(PhotoAlbumColumns::ALBUM_SUBTYPE, resultSet));
            firstFilled = true;
        } else if (albumId == targetAlbumId) {
            out.second = static_cast<PhotoAlbumSubType>(GetInt32Val(PhotoAlbumColumns::ALBUM_SUBTYPE, resultSet));
            secondFilled = true;
        }
    }
    return (firstFilled && secondFilled) ? E_OK : E_HAS_DB_ERROR;
}

static int32_t HandleOtherMoveOperations(AccurateRefresh::AssetAccurateRefresh &assetRefresh,
    const vector<string> &idsToMove, int32_t targetAlbumId, int32_t oriAlbumId)
{
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT)
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> refresh(&assetRefresh,
        [](AccurateRefresh::AssetAccurateRefresh*) {});
    pair<PhotoAlbumSubType, PhotoAlbumSubType> albumTypes {};
    int32_t ret = QueryAlbumSubtypes(targetAlbumId, oriAlbumId, albumTypes);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "Query album subtype failed");
    if (albumTypes.first == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER &&
        albumTypes.second != PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
        HandleFileManagerToMedia(refresh, idsToMove);
    } else if (albumTypes.first == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER &&
        albumTypes.second == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
        HandleFileManagerToFileManager(refresh, idsToMove, targetAlbumId);
    } else if (albumTypes.first != PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER &&
        albumTypes.second == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
        HandleMediaToFileManager(refresh, idsToMove, targetAlbumId, true);
    }
    if (albumTypes.first == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER ||
        albumTypes.second == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
        return E_OK;
    }
#endif
    return E_ERR;
}

std::vector<std::vector<std::string>> SplitVector(const std::vector<std::string> &input, size_t batchSize)
{
    std::vector<std::vector<std::string>> result;
    for (size_t i = 0; i < input.size(); i += batchSize) {
        std::vector<std::string> batch;
        batch.reserve(batchSize);
        size_t end = std::min(i + batchSize, input.size());
        for (size_t j = i; j < end; ++j) {
            batch.push_back(input[j]);
        }
        result.push_back(batch);
    }
    return result;
}

int32_t DealWithSystemAlbumMovement(MediaLibraryCommand &cmd)
{
    GetSystemMoveAssets(*cmd.GetAbsRdbPredicates());
    std::vector<std::string> fileIds = cmd.GetAbsRdbPredicates()->GetWhereArgs();
    ValueObject value;
    int32_t targetAlbumId = 0;
    CHECK_AND_RETURN_RET_LOG(cmd.GetValueBucket().GetObject(PhotoColumn::PHOTO_OWNER_ALBUM_ID, value),
        E_INVALID_ARGUMENTS, "get owner album id fail when move from system album");
    value.GetInt(targetAlbumId);
    std::vector<std::vector<std::string>> fileIdsVector = SplitVector(fileIds, BATCH_SIZE);
    int32_t updateSysRows = 0;
    for (size_t i = 0; i < fileIdsVector.size(); i++) {
        int32_t updateSysRow = UpdateSystemRows(fileIdsVector[i], targetAlbumId);
        CHECK_AND_RETURN_RET_LOG(updateSysRow >= 0, updateSysRow, "fail to update system row");
        updateSysRows += updateSysRow;
    }
    return updateSysRows;
}

int32_t MediaLibraryPhotoOperations::BatchSetOwnerAlbumId(MediaLibraryCommand &cmd)
{
    vector<shared_ptr<FileAsset>> fileAssetVector;
    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_TYPE, PhotoColumn::MEDIA_NAME };
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(*(cmd.GetAbsRdbPredicates()));

    // Check if move from system album
    bool isSystemAlbum = false;
    int32_t errCode = IsSystemAlbumMovement(cmd, isSystemAlbum);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode,
        "Failed to check whether move from system album, errCode=%{public}d", errCode);
    if (isSystemAlbum) {
        MEDIA_INFO_LOG("Move assets from system album");
        int32_t updateSysRows = DealWithSystemAlbumMovement(cmd);
        return updateSysRows;
    }

    errCode = GetFileAssetVectorFromDb(*(cmd.GetAbsRdbPredicates()),
        OperationObject::FILESYSTEM_PHOTO, fileAssetVector, columns);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode,
        "Failed to query file asset vector from db, errCode=%{public}d, predicates=%{public}s",
        errCode, cmd.GetAbsRdbPredicates()->ToString().c_str());

    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::MOVE_ASSETS_BUSSINESS_NAME);
    int32_t updateRows = -1;
    assetRefresh.Update(cmd, updateRows);
    CHECK_AND_RETURN_RET_LOG(updateRows >= 0, updateRows,
        "Update Photo in database failed, updateRows=%{public}d", updateRows);
    int32_t targetAlbumId = 0;
    int32_t oriAlbumId = 0;
    vector<string> idsToUpdateIndex;
    UpdateOwnerAlbumIdOnMove(cmd, targetAlbumId, oriAlbumId);
    assetRefresh.RefreshAlbum();
    int32_t lakeRet {E_ERR};
    int32_t fileRet {E_ERR};
#ifdef MEDIALIBRARY_FILE_MGR_SUPPORT
    vector<string> fileIdsToMove;
    for (auto &fileAsset : fileAssetVector) {
        fileIdsToMove.push_back(to_string(fileAsset->GetId()));
    }
    if (!fileIdsToMove.empty()) {
        fileRet = HandleOtherMoveOperations(assetRefresh, fileIdsToMove, targetAlbumId, oriAlbumId);
    }
#endif
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    vector<string> idsToMove;
    for (auto &fileAsset : fileAssetVector) {
        idsToMove.push_back(to_string(fileAsset->GetId()));
    }
    if (!idsToMove.empty()) {
        lakeRet = LakeFileOperations::MoveInnerLakeAssetsToNewAlbum(assetRefresh, idsToMove, targetAlbumId);
    }
#endif
    CHECK_AND_PRINT_LOG(fileRet == E_OK || lakeRet == E_OK, "move inner anco asset to new album error");
    auto watch =  MediaLibraryNotify::GetInstance();
    for (const auto &fileAsset : fileAssetVector) {
        idsToUpdateIndex.push_back(to_string(fileAsset->GetId()));
        string extraUri = MediaFileUtils::GetExtraUri(fileAsset->GetDisplayName(), fileAsset->GetPath());
        string assetUri = MediaFileUtils::GetUriByExtrConditions(
            PhotoColumn::PHOTO_URI_PREFIX, to_string(fileAsset->GetId()), extraUri);
        watch->Notify(assetUri, NotifyType::NOTIFY_UPDATE);
        watch->Notify(assetUri, NotifyType::NOTIFY_ALBUM_ADD_ASSET, targetAlbumId);
        watch->Notify(assetUri, NotifyType::NOTIFY_ALBUM_REMOVE_ASSET, oriAlbumId);
    }
    assetRefresh.Notify();
    if (!idsToUpdateIndex.empty()) {
        MediaAnalysisHelper::AsyncStartMediaAnalysisService(
            static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), idsToUpdateIndex);
    }
    return updateRows;
}

static int32_t GetRecentShowState(const ValuesBucket& values)
{
    ValueObject obj;
    bool isValid = values.GetObject(PhotoColumn::PHOTO_IS_RECENT_SHOW, obj);
    CHECK_AND_RETURN_RET(isValid, E_INVALID_VALUES);

    int32_t recentShowState = -1;
    int ret = obj.GetInt(recentShowState);
    bool cond = (ret != E_OK || (recentShowState != 0 && recentShowState != 1));
    CHECK_AND_RETURN_RET(!cond, E_INVALID_VALUES);
    return recentShowState;
}

int32_t MediaLibraryPhotoOperations::BatchSetRecentShow(MediaLibraryCommand &cmd)
{
    int32_t recentShowState = GetRecentShowState(cmd.GetValueBucket());
    CHECK_AND_RETURN_RET_LOG(recentShowState >= 0, recentShowState, "Failed to get recentShowState");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore");

    RdbPredicates predicates = RdbUtils::ToPredicates(cmd.GetDataSharePred(), PhotoColumn::PHOTOS_TABLE);
    vector<string> notifyUris = predicates.GetWhereArgs();
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(predicates);
    ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_IS_RECENT_SHOW, recentShowState);
    int32_t updatedRows = rdbStore->UpdateWithDateTime(values, predicates);
    CHECK_AND_RETURN_RET_LOG(updatedRows >= 0, E_HAS_DB_ERROR, "Failed to set recentShow, err: %{public}d",
        updatedRows);
    return updatedRows;
}

static void RevertOrientation(const shared_ptr<FileAsset> &fileAsset, string &currentOrientation)
{
    CHECK_AND_RETURN_LOG(fileAsset != nullptr, "fileAsset is null");
    std::unique_ptr<ImageSource> imageSource;
    int32_t err = CreateImageSource(fileAsset, imageSource);
    CHECK_AND_RETURN_LOG(err == E_OK, "Failed to obtain image exif information, err = %{public}d", err);
    uint32_t ret = imageSource->ModifyImageProperty(
        0,
        PHOTO_DATA_IMAGE_ORIENTATION,
        currentOrientation.empty() ? ANALYSIS_HAS_DATA : currentOrientation,
        fileAsset->GetFilePath()
    );
    CHECK_AND_RETURN_LOG(ret == E_OK, "Rollback of exlf information failed, err = %{public}d", ret);
}

static void CreateThumbnailFileScaned(const string &uri, const string &path, bool isSync)
{
    auto thumbnailService = ThumbnailService::GetInstance();
    if (thumbnailService == nullptr || uri.empty()) {
        return;
    }

    int32_t err = thumbnailService->CreateThumbnailFileScaned(uri, path, isSync);
    if (err != E_SUCCESS) {
        MEDIA_ERR_LOG("ThumbnailService CreateThumbnailFileScaned failed: %{public}d", err);
    }
}

void MediaLibraryPhotoOperations::CreateThumbnailFileScan(const shared_ptr<FileAsset> &fileAsset, string &extraUri,
    bool orientationUpdated, bool isNeedScan)
{
    CHECK_AND_RETURN_LOG(fileAsset != nullptr, "fileAsset is null");
    if (orientationUpdated) {
        auto watch = MediaLibraryNotify::GetInstance();
        CHECK_AND_RETURN_LOG(watch != nullptr, "Can not get MediaLibraryNotify Instance");
        ScanFile(fileAsset->GetPath(), true, false, true);
        watch->Notify(MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX,
            to_string(fileAsset->GetId()), extraUri), NotifyType::NOTIFY_THUMB_UPDATE);
    }
    if (isNeedScan) {
        ScanFile(fileAsset->GetPath(), true, true, true);
        return;
    }
}

void HandleUpdateIndex(MediaLibraryCommand &cmd, string id)
{
    set<string> targetColumns = {"user_comment", "title"};
    bool needUpdate = false;

    map<string, ValueObject> valuesMap;
    cmd.GetValueBucket().GetAll(valuesMap);
    for (auto i : valuesMap) {
        if (targetColumns.find(i.first) != targetColumns.end()) {
            MEDIA_INFO_LOG("need update index");
            needUpdate = true;
            break;
        }
    }
    if (needUpdate) {
        MediaAnalysisHelper::AsyncStartMediaAnalysisService(
            static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), {id});
    }
}

static int32_t UpdateAlbumDateModified(int32_t albumId)
{
    CHECK_AND_RETURN_RET_LOG(albumId > 0, E_ERR, "Update date modified albumId err. albumId=%{public}d.", albumId);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(rdbStore != nullptr, E_HAS_DB_ERROR);
    MediaLibraryCommand updateCmd(OperationObject::PHOTO_ALBUM, OperationType::UPDATE);
    updateCmd.GetAbsRdbPredicates()->EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(albumId));
    ValuesBucket updateValues;
    updateValues.PutLong(PhotoAlbumColumns::ALBUM_DATE_MODIFIED, MediaFileUtils::UTCTimeMilliSeconds());
    updateCmd.SetValueBucket(updateValues);
    int32_t rowId = 0;
    int32_t result = rdbStore->Update(updateCmd, rowId);
    CHECK_AND_RETURN_RET_LOG(result == NativeRdb::E_OK && rowId > 0, E_HAS_DB_ERROR,
        "Update date modified failed. Result %{public}d.", result);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::UpdateOrientation(MediaLibraryCommand &cmd,
    const shared_ptr<FileAsset>& fileAsset, bool &orientationUpdated,
    std::shared_ptr<AccurateRefresh::AssetAccurateRefresh> &assetRefresh, int32_t &errCode)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is null");
    string currentOrientation = "";
    errCode = UpdateOrientationExif(cmd, fileAsset, orientationUpdated, currentOrientation);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Update allexif failed, allexif=%{private}s",
        fileAsset->GetAllExif().c_str());

    int32_t rowId = -1;
    CHECK_AND_RETURN_RET_LOG(assetRefresh != nullptr, E_INVALID_VALUES, "assetRefresh is null");
    assetRefresh->Update(cmd, rowId);
    if (rowId < 0) {
        MEDIA_ERR_LOG("Update Photo In database failed, rowId=%{public}d", rowId);
        RevertOrientation(fileAsset, currentOrientation);
        return rowId;
    }
    if (orientationUpdated) {
        ValuesBucket &values = cmd.GetValueBucket();
        ValueObject valueObject;
        CHECK_AND_RETURN_RET(values.GetObject(PhotoColumn::PHOTO_ORIENTATION, valueObject), rowId);
        int32_t cmdOrientation;
        valueObject.GetInt(cmdOrientation);
        auto transCodeOrientation = ORIENTATION_MAP.find(cmdOrientation);
        CHECK_AND_RETURN_RET_LOG(transCodeOrientation != ORIENTATION_MAP.end(), rowId,
            "transCodeOrientation value is invalid.");
        TransCodeExifInfo transCodeExifInfo;
        transCodeExifInfo.orientation = std::to_string(transCodeOrientation->second);
        MediaLibraryTranscodeDataAgingOperation::ModifyTransCodeFileExif(ExifType::EXIF_ORIENTATION,
            fileAsset->GetFilePath(), transCodeExifInfo, __func__);
        AccurateRefresh::AlbumAccurateRefresh albumRefresh;
        albumRefresh.IsCoverContentChange({to_string(fileAsset->GetId())});
    }
    return rowId;
}

static void HandleAssetMoveFromLake(AccurateRefresh::AccurateRefreshBase &refresh, int32_t mediaId)
{
    MEDIA_INFO_LOG("HandleAssetMoveFromLake media: %{public}d", mediaId);
    int32_t ret = LakeFileOperations::MoveAssetsFromLake(refresh, { to_string(mediaId) });
    CHECK_AND_PRINT_LOG(ret >= 0, "HandleAssetMoveFromLake");
}

static vector<string> GetUpdateFileAssetColumns()
{
    return {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_TYPE,
        PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_SUBTYPE,
        PhotoColumn::PHOTO_EDIT_TIME,
        MediaColumn::MEDIA_HIDDEN,
        PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
        PhotoColumn::PHOTO_ORIENTATION,
        PhotoColumn::PHOTO_ALL_EXIF,
        PhotoColumn::PHOTO_OWNER_ALBUM_ID,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE,
        PhotoColumn::PHOTO_STORAGE_PATH,
        PhotoColumn::PHOTO_FILE_SOURCE_TYPE
    };
}

static bool GetDateTrashedFromCmd(MediaLibraryCommand &cmd, int64_t &dateTrashed)
{
    ValueObject dateTrashedValObj;
    bool hasDateTrashed = cmd.GetValueBucket().GetObject(PhotoColumn::MEDIA_DATE_TRASHED, dateTrashedValObj);
    dateTrashedValObj.GetLong(dateTrashed);
    return hasDateTrashed;
}

int32_t MediaLibraryPhotoOperations::HandleAssetRenameAndMove(MediaLibraryCommand &cmd, shared_ptr<FileAsset> fileAsset,
    bool isNameChanged, AccurateRefresh::AccurateRefreshBase &baseRefresh)
{
#ifdef MEDIALIBRARY_LAKE_SUPPORT
    int64_t dateTrashed = 0;
    bool hasDateTrashed = GetDateTrashedFromCmd(cmd, dateTrashed);
    if (isNameChanged && !fileAsset->GetStoragePath().empty() &&
        fileAsset->GetStoragePath().find(LAKE_PATH_PREFIX) != std::string::npos) {
        HandleLakeAssetRename(baseRefresh, cmd, fileAsset);
    } else if (hasDateTrashed && dateTrashed != 0) {
        HandleAssetMoveFromLake(baseRefresh, fileAsset->GetId());
    }
#endif
    CHECK_AND_RETURN_RET_LOG(
        FileManagerAssetOperations::CheckAndRenameFileManagerAsset(baseRefresh, cmd, fileAsset) == E_OK,
        E_ERR, "falied to check or rename file manager asset failed");
    CHECK_AND_EXECUTE(!isNameChanged, UpdateAlbumDateModified(fileAsset->GetOwnerAlbumId()));
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::UpdateFileAsset(MediaLibraryCommand &cmd, bool useDotCompatibleRule)
{
    // 写数据库时去除备注双框架格式标签
    std::string userComment = GetUserComment(cmd);
    if (cmd.GetOprnType() == OperationType::SET_USER_COMMENT) {
        cmd.GetValueBucket().Put(PhotoColumn::PHOTO_USER_COMMENT, ParseUserComment(userComment));
    }
    shared_ptr<AccurateRefresh::AssetAccurateRefresh> assetRefresh =
        make_shared<AccurateRefresh::AssetAccurateRefresh>(AccurateRefresh::UPDATE_FILE_ASSTE_BUSSINESS_NAME);
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(*(cmd.GetAbsRdbPredicates()),
        OperationObject::FILESYSTEM_PHOTO, GetUpdateFileAssetColumns());
    CHECK_AND_RETURN_RET(fileAsset != nullptr, E_INVALID_VALUES);
    if (fileAsset->GetIsShared()) {
        MEDIA_ERR_LOG("UpdateFileAsset does not support shared album asset, fileId=%{public}d", fileAsset->GetId());
        return E_INVALID_VALUES;
    }

    bool isNeedScan = false;
    int32_t errCode = RevertToOriginalEffectMode(cmd, fileAsset, isNeedScan);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to revert original effect mode: %{public}d", errCode);
    // Update if FileAsset.title or FileAsset.displayName is modified
    bool isNameChanged = false;
    errCode = UpdateFileName(cmd, fileAsset, isNameChanged, useDotCompatibleRule);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Update Photo Name failed, fileName=%{private}s",
        fileAsset->GetDisplayName().c_str());

    bool orientationUpdated = false;
    errCode = HandleAssetRenameAndMove(cmd, fileAsset, isNameChanged, *assetRefresh);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Handle asset rename and move failed");
    int32_t rowId = UpdateOrientation(cmd, fileAsset, orientationUpdated, assetRefresh, errCode);
    CHECK_AND_RETURN_RET(rowId >= 0, rowId);
    AccurateRefresh::AccurateRefreshBase &baseRefresh = *assetRefresh;

    if (cmd.GetOprnType() == OperationType::SET_USER_COMMENT) {
        // 写图片exif时，将应用传入备注原封不动写入
        cmd.GetValueBucket().Put(PhotoColumn::PHOTO_USER_COMMENT, userComment);
        errCode = SetUserComment(cmd, fileAsset);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Edit user comment errCode = %{private}d", errCode);
    }
    HandleUpdateIndex(cmd, to_string(fileAsset->GetId()));
    string extraUri = MediaFileUtils::GetExtraUri(fileAsset->GetDisplayName(), fileAsset->GetPath());
    errCode = SendTrashNotify(cmd, fileAsset->GetId(), extraUri, assetRefresh);
    CHECK_AND_RETURN_RET(errCode != E_OK, rowId);
    SendFavoriteNotify(cmd, fileAsset, extraUri, assetRefresh);
    SendModifyUserCommentNotify(cmd, fileAsset->GetId(), extraUri);

    CreateThumbnailFileScan(fileAsset, extraUri, orientationUpdated, isNeedScan);
    assetRefresh->RefreshAlbum();
    assetRefresh->Notify();
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    watch->Notify(MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, to_string(fileAsset->GetId()),
        extraUri), NotifyType::NOTIFY_UPDATE);
    return rowId;
}

int32_t MediaLibraryPhotoOperations::UpdateV10(MediaLibraryCommand &cmd)
{
    switch (cmd.GetOprnType()) {
        case OperationType::TRASH_PHOTO:
            return TrashPhotos(cmd);
        case OperationType::UPDATE_PENDING:
            return SetPendingStatus(cmd);
        case OperationType::HIDE:
            return HidePhotos(cmd);
        case OperationType::BATCH_UPDATE_FAV:
            return BatchSetFavorite(cmd);
        case OperationType::BATCH_UPDATE_USER_COMMENT:
            return BatchSetUserComment(cmd);
        case OperationType::BATCH_UPDATE_OWNER_ALBUM_ID:
            return BatchSetOwnerAlbumId(cmd);
        case OperationType::BATCH_UPDATE_RECENT_SHOW:
            return BatchSetRecentShow(cmd);
        case OperationType::DISCARD_CAMERA_PHOTO:
            return DiscardCameraPhoto(cmd);
        case OperationType::SAVE_CAMERA_PHOTO:
            return SaveCameraPhoto(cmd);
        case OperationType::SAVE_PICTURE:
            return ForceSavePicture(cmd);
        case OperationType::SET_VIDEO_ENHANCEMENT_ATTR:
            return SetVideoEnhancementAttr(cmd);
        case OperationType::DEGENERATE_MOVING_PHOTO:
            return DegenerateMovingPhoto(cmd);
        case OperationType::SET_OWNER_ALBUM_ID:
            return UpdateOwnerAlbumId(cmd);
        case OperationType::UPDATE_SUPPORTED_WATERMARK_TYPE:
            return UpdateSupportedWatermarkType(cmd);
        default:
            return UpdateFileAsset(cmd);
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::UpdateV9(MediaLibraryCommand &cmd)
{
    vector<string> columns = {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_TYPE,
        PhotoColumn::MEDIA_NAME,
        PhotoColumn::MEDIA_RELATIVE_PATH,
        MediaColumn::MEDIA_HIDDEN
    };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(*(cmd.GetAbsRdbPredicates()),
        OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_RET(fileAsset != nullptr, E_INVALID_VALUES);

    // Update if FileAsset.title or FileAsset.displayName is modified
    bool isNameChanged = false;
    int32_t errCode = UpdateFileName(cmd, fileAsset, isNameChanged);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Update Photo Name failed, fileName=%{private}s",
        fileAsset->GetDisplayName().c_str());
    errCode = UpdateRelativePath(cmd, fileAsset, isNameChanged);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Update Photo RelativePath failed, relativePath=%{private}s",
        fileAsset->GetRelativePath().c_str());
    if (isNameChanged) {
        UpdateVirtualPath(cmd, fileAsset);
    }

    int32_t rowId = UpdateFileInDb(cmd);
    if (rowId < 0) {
        MEDIA_ERR_LOG("Update Photo In database failed, rowId=%{public}d", rowId);
        return rowId;
    }

    errCode = SendTrashNotify(cmd, fileAsset->GetId());
    CHECK_AND_RETURN_RET(errCode != E_OK, rowId);
    SendFavoriteNotify(cmd, fileAsset);
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    watch->Notify(MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, to_string(fileAsset->GetId())),
        NotifyType::NOTIFY_UPDATE);
    return rowId;
}

int32_t MediaLibraryPhotoOperations::OpenCache(MediaLibraryCommand& cmd, const string& mode, bool& isCacheOperation)
{
    isCacheOperation = false;
    string uriString = cmd.GetUriStringWithoutSegment();
    if (!MediaStringUtils::StartsWith(uriString, PhotoColumn::PHOTO_CACHE_URI_PREFIX)) {
        return E_OK;
    }

    isCacheOperation = true;
    string fileName = uriString.substr(PhotoColumn::PHOTO_CACHE_URI_PREFIX.size());
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CheckDisplayName(fileName) == E_OK, E_INVALID_URI,
        "Check fileName failed, fileName=%{private}s", fileName.c_str());
    MediaType mediaType = MediaFileUtils::GetMediaType(fileName);
    CHECK_AND_RETURN_RET_LOG(mediaType == MediaType::MEDIA_TYPE_IMAGE || mediaType == MediaType::MEDIA_TYPE_VIDEO,
        E_INVALID_URI, "Check mediaType failed, fileName=%{private}s, mediaType=%{public}d", fileName.c_str(),
        mediaType);

    string cacheDir = GetAssetCacheDir();
    string path = cacheDir + "/" + fileName;
    string fileId = MediaFileUtils::GetIdFromUri(uriString);

    if (mode == MEDIA_FILEMODE_READONLY) {
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(path), E_HAS_FS_ERROR,
            "Cache file does not exist, path=%{private}s", path.c_str());
        return OpenFileWithPrivacy(path, mode, fileId);
    }
    CHECK_AND_RETURN_RET_LOG(
        MediaPureFileUtils::CreateDirectory(cacheDir), E_HAS_FS_ERROR,
        "Cannot create dir %{private}s", cacheDir.c_str());
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateAsset(path) == E_SUCCESS, E_HAS_FS_ERROR,
        "Create cache file failed, path=%{private}s", path.c_str());
    return OpenFileWithPrivacy(path, mode, fileId);
}

int32_t MediaLibraryPhotoOperations::OpenEditOperation(MediaLibraryCommand &cmd, const string &mode, bool &isSkip)
{
    isSkip = true;
    string operationKey = cmd.GetQuerySetParam(CONST_MEDIA_OPERN_KEYWORD);
    if (operationKey.empty()) {
        return E_OK;
    }
    // 编辑类操作在各语言绑定侧均为系统应用专属，服务端补齐校验，防止经 URI 拼接 operation 绕过
    if (operationKey == CONST_EDIT_DATA_REQUEST || operationKey == CONST_SOURCE_REQUEST ||
        operationKey == CONST_COMMIT_REQUEST) {
        CHECK_AND_RETURN_RET_LOG(PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp(),
            -E_CHECK_SYSTEMAPP_FAIL, "edit operation is only allowed for system app");
    }
    if (operationKey == CONST_EDIT_DATA_REQUEST) {
        isSkip = false;
        return RequestEditData(cmd);
    } else if (operationKey == CONST_SOURCE_REQUEST) {
        isSkip = false;
        return RequestEditSource(cmd);
    } else if (operationKey == CONST_COMMIT_REQUEST) {
        isSkip = false;
        return CommitEditOpen(cmd, mode);
    }

    return E_OK;
}

const static vector<string> EDITED_COLUMN_VECTOR = {
    MediaColumn::MEDIA_ID,
    MediaColumn::MEDIA_FILE_PATH,
    MediaColumn::MEDIA_NAME,
    MediaColumn::MEDIA_TYPE,
    PhotoColumn::PHOTO_EDIT_TIME,
    PhotoColumn::MEDIA_TIME_PENDING,
    PhotoColumn::MEDIA_DATE_TRASHED,
    PhotoColumn::PHOTO_SUBTYPE,
    PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
    PhotoColumn::PHOTO_ORIGINAL_SUBTYPE,
    PhotoColumn::PHOTO_OWNER_ALBUM_ID,
    PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE,
    PhotoColumn::PHOTO_STORAGE_PATH,
    PhotoColumn::LOCAL_ENHANCEMENT_ABILITY,
    PhotoColumn::LOCAL_ENHANCEMENT_STATUS,
    PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE,
};

static int32_t CheckFileAssetStatus(const shared_ptr<FileAsset>& fileAsset, bool checkMovingPhoto = false)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_URI, "FileAsset is nullptr");
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetDateTrashed() == 0, E_IS_RECYCLED, "FileAsset is in recycle");
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetTimePending() == 0, E_IS_PENDING_ERROR, "FileAsset is in pending");
    if (checkMovingPhoto) {
        CHECK_AND_RETURN_RET_LOG((fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
            fileAsset->GetMovingPhotoEffectMode() == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)),
            E_INVALID_VALUES, "FileAsset is not moving photo");
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::RequestEditData(MediaLibraryCommand &cmd)
{
    string uriString = cmd.GetUriStringWithoutSegment();
    string id = MediaFileUtils::GetIdFromUri(uriString);
    if (uriString.empty() || (!MediaLibraryDataManagerUtils::IsNumber(id))) {
        return E_INVALID_URI;
    }

    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, id,
        OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    MediaLibraryObjectUtils::HandlePrivateAsset(fileAsset, CONST_EDIT_DATA_REQUEST);
    int32_t err = CheckFileAssetStatus(fileAsset);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to check status of fileAsset: %{private}s", uriString.c_str());

    string path = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!path.empty(), E_INVALID_URI, "Can not get file path, uri=%{private}s",
        uriString.c_str());

    string editDataPath = MediaEditUtils::GetEditDataPath(path);
    string dataPath = editDataPath;
    if (!MediaPureFileUtils::IsFileExists(dataPath)) {
        dataPath = MediaEditUtils::GetEditDataCameraPath(path);
    }
    CHECK_AND_RETURN_RET_LOG(!dataPath.empty(), E_INVALID_PATH, "Get edit data path from path %{private}s failed",
        dataPath.c_str());
    if (fileAsset->GetPhotoEditTime() == 0 && !MediaPureFileUtils::IsFileExists(dataPath)) {
        MEDIA_INFO_LOG("File %{private}s does not have edit data", uriString.c_str());
        dataPath = editDataPath;
        string dataPathDir = MediaEditUtils::GetEditDataDirForCloud(path);
        CHECK_AND_RETURN_RET_LOG(!dataPathDir.empty(), E_INVALID_PATH,
            "Get edit data dir path from path %{private}s failed", path.c_str());
        if (!MediaPureFileUtils::IsDirectory(dataPathDir)) {
            CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(dataPathDir), E_HAS_FS_ERROR,
                "Failed to create dir %{private}s", dataPathDir.c_str());
        }
        err = MediaFileUtils::CreateAsset(dataPath);
        CHECK_AND_RETURN_RET_LOG(err == E_SUCCESS || err == E_FILE_EXIST, E_HAS_FS_ERROR,
            "Failed to create file %{private}s", dataPath.c_str());
    } else {
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(dataPath), E_HAS_FS_ERROR,
            "File %{public}s has edit at %{public}ld, but cannot get editdata", uriString.c_str(),
            (long)fileAsset->GetPhotoEditTime());
    }

    return OpenFileWithPrivacy(dataPath, "r", id);
}

static int32_t ProcessLivePhotoVideoPath(const string &path, const string &realPath, string &movingPhotoVideoPath)
{
    string cacheDir = MovingPhotoFileUtils::GetLivePhotoCacheDir(path);
    CHECK_AND_RETURN_RET_LOG(!cacheDir.empty(), E_INVALID_PATH, "Failed to get live photo cache dir");
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(cacheDir), E_HAS_FS_ERROR,
        "Cannot create dir %{private}s", cacheDir.c_str());
    string tempVideoPath = cacheDir + "/video_livephoto.mp4";

    int32_t ret = MovingPhotoFileUtils::ConvertToMovingPhoto(realPath, "", tempVideoPath, "");
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to convert live photo, ret:%{public}d", ret);
    movingPhotoVideoPath = tempVideoPath;
    return E_OK;
}

int32_t ProcessLivePhotoExtradataPath(const string &path, const string &realPath, string &movingPhotoExtradataPath)
{
    if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        string cacheDir = MovingPhotoFileUtils::GetLivePhotoCacheDir(path);
        CHECK_AND_RETURN_RET_LOG(!cacheDir.empty(), E_INVALID_PATH, "Failed to get live photo cache dir");
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(cacheDir), E_HAS_FS_ERROR,
            "Cannot create dir %{private}s", cacheDir.c_str());
        string tempExtradataPath = cacheDir + "/extradata_livephoto";

        int32_t ret = MovingPhotoFileUtils::ConvertToMovingPhoto(realPath, "", "", tempExtradataPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to convert live photo, ret:%{public}d", ret);
        movingPhotoExtradataPath = tempExtradataPath;
    } else {
        movingPhotoExtradataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(path);
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::RequestEditSource(MediaLibraryCommand &cmd)
{
    string uriString = cmd.GetUriStringWithoutSegment();
    string id = MediaFileUtils::GetIdFromUri(uriString);
    if (uriString.empty() || (!MediaLibraryDataManagerUtils::IsNumber(id))) {
        return E_INVALID_URI;
    }
    CHECK_AND_RETURN_RET_LOG(!PhotoEditingRecord::GetInstance()->IsInRevertOperation(stoi(id)),
        E_IS_IN_COMMIT, "File %{public}s is in revert, can not request source", id.c_str());
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, id,
        OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    MediaLibraryObjectUtils::HandlePrivateAsset(fileAsset, CONST_SOURCE_REQUEST);
    int32_t err = CheckFileAssetStatus(fileAsset);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to check status of fileAsset: %{private}s", uriString.c_str());
    string path = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!path.empty(), E_INVALID_URI,
        "Can not get file path, uri=%{private}s", uriString.c_str());
    string movingPhotoVideoPath = "";
    bool isMovingPhotoVideoRequest =
        cmd.GetQuerySetParam(CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD) == CONST_OPEN_MOVING_PHOTO_VIDEO;
    bool isMovingPhotoMetadataRequest =
        cmd.GetQuerySetParam(CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD) == CONST_OPEN_PRIVATE_MOVING_PHOTO_METADATA;
    CHECK_AND_RETURN_RET_LOG((!isMovingPhotoVideoRequest && !isMovingPhotoMetadataRequest) ||
        CheckOpenMovingPhoto(fileAsset->GetPhotoSubType(), fileAsset->GetMovingPhotoEffectMode(),
            cmd.GetQuerySetParam(CONST_MEDIA_OPERN_KEYWORD)),
        E_INVALID_VALUES,
        "Non-moving photo requesting moving photo operation, file id: %{public}s, actual subtype: %{public}d",
        id.c_str(), fileAsset->GetPhotoSubType());
    if (isMovingPhotoVideoRequest) {
        movingPhotoVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(path);
    }

    string realPath = MediaFileAccessUtils::GetAssetRealPath(path);

    if (isMovingPhotoMetadataRequest) {
        string livePhotoExtradataPath = "";
        int32_t ret = ProcessLivePhotoExtradataPath(path, realPath, livePhotoExtradataPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to process livephoto extra path, ret:%{public}d", ret);
        return OpenFileWithPrivacy(livePhotoExtradataPath, MEDIA_FILEMODE_READONLY, id);
    }

    string sourcePath = isMovingPhotoVideoRequest ?
        MediaFileUtils::GetMovingPhotoVideoPath(MediaEditUtils::GetEditDataSourcePath(path)) :
        MediaEditUtils::GetEditDataSourcePath(path);

    if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        int32_t ret = ProcessLivePhotoVideoPath(path, realPath, movingPhotoVideoPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to process livephoto video path, ret:%{public}d", ret);
    }

    if (sourcePath.empty() || !MediaPureFileUtils::IsFileExists(sourcePath)) {
        MEDIA_INFO_LOG("sourcePath does not exist: %{private}s", sourcePath.c_str());
        return OpenFileWithPrivacy(isMovingPhotoVideoRequest ? movingPhotoVideoPath : path, "r", id);
    }
    return OpenFileWithPrivacy(sourcePath, "r", id);
}

int32_t MediaLibraryPhotoOperations::CommitEditOpen(MediaLibraryCommand &cmd, const string &mode)
{
    // 提交编辑会移动源文件并以 rw 打开，授权模式必须同时含读写，否则可越权读或改存储
    CHECK_AND_RETURN_RET_LOG(mode.find('r') != string::npos && mode.find('w') != string::npos,
        E_PERMISSION_DENIED, "commit edit requires read-write mode");
    string uriString = cmd.GetUriStringWithoutSegment();
    string id = MediaFileUtils::GetIdFromUri(uriString);
    if (uriString.empty() || (!MediaLibraryDataManagerUtils::IsNumber(id))) {
        return E_INVALID_URI;
    }

    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, id,
        OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("Get FileAsset From Uri Failed, uri:%{public}s", uriString.c_str());
        return E_INVALID_URI;
    }
    int32_t fileId = stoi(id);  // after MediaLibraryDataManagerUtils::IsNumber, id must be number
    CHECK_AND_RETURN_RET(PhotoEditingRecord::GetInstance()->StartCommitEdit(fileId), E_IS_IN_REVERT);
    int32_t fd = CommitEditOpenExecute(fileAsset);
    if (fd < 0) {
        PhotoEditingRecord::GetInstance()->EndCommitEdit(fileId);
    }
    return fd;
}

#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
static int32_t HandleMoveFileManagerToSource(const std::string& realPath, const std::string& sourcePath)
{
    MEDIA_DEBUG_LOG("move start");
    CHECK_AND_RETURN_RET_LOG(MediaFileAccessUtils::MoveFileInEditScene(realPath, sourcePath) == E_SUCCESS,
        E_HAS_FS_ERROR, "Move file failed, srcPath:%{private}s, newPath:%{private}s", realPath.c_str(),
        sourcePath.c_str());
    if (!MediaPureFileUtils::IsFileExists(realPath)) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateFile(realPath), E_HAS_FS_ERROR,
            "Create file failed, path:%{private}s", realPath.c_str());
    }
    return E_SUCCESS;
}
#endif

int32_t MediaLibraryPhotoOperations::CommitEditOpenExecute(const shared_ptr<FileAsset> &fileAsset)
{
    MediaLibraryObjectUtils::HandlePrivateAsset(fileAsset, CONST_COMMIT_REQUEST);
    int32_t err = CheckFileAssetStatus(fileAsset);
    CHECK_AND_RETURN_RET(err == E_OK, err);
    string path = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!path.empty(), E_INVALID_URI, "Can not get file path");
    if (fileAsset->GetPhotoEditTime() == 0) {
        string sourceDirPath = MediaEditUtils::GetEditDataDirForCloud(path);
        CHECK_AND_RETURN_RET_LOG(!sourceDirPath.empty(), E_INVALID_URI, "Can not get edit dir path");
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(sourceDirPath), E_HAS_FS_ERROR,
            "Can not create dir %{private}s", sourceDirPath.c_str());
        string sourcePath = MediaEditUtils::GetEditDataSourcePath(path);
        CHECK_AND_RETURN_RET_LOG(!sourcePath.empty(), E_INVALID_URI, "Can not get edit source path");
        if (!MediaPureFileUtils::IsFileExists(sourcePath)) {
            string realPath;
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
            realPath = MediaFileAccessUtils::GetAssetRealPath(path);
#endif
            if (realPath.find("HO_DATA_EXT_MISC") != std::string::npos) {
                CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileUtil(realPath, sourcePath), E_HAS_FS_ERROR,
                    "Move file failed, srcPath:%{private}s, newPath:%{private}s", realPath.c_str(), sourcePath.c_str());
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
            } else if (PhotoFileUtils::CheckFileManagerRealPath(realPath)) {
                CHECK_AND_RETURN_RET_LOG(HandleMoveFileManagerToSource(realPath, sourcePath) == E_SUCCESS,
                    E_HAS_FS_ERROR, "Move file failed, srcPath:%{private}s, newPath:%{private}s", realPath.c_str(),
                    sourcePath.c_str());
#endif
            } else {
                CHECK_AND_RETURN_RET_LOG(MediaFileUtils::ModifyAsset(path, sourcePath) == E_SUCCESS, E_HAS_FS_ERROR,
                    "Move file failed, srcPath:%{private}s, newPath:%{private}s", path.c_str(), sourcePath.c_str());
                CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateFile(path), E_HAS_FS_ERROR,
                    "Create file failed, path:%{private}s", path.c_str());
            }
        } else {
            MEDIA_WARN_LOG("Unexpected source file already exists for a not-edited asset, display name: %{private}s",
                fileAsset->GetDisplayName().c_str());
        }
    }

    string fileId = MediaFileUtils::GetIdFromUri(fileAsset->GetUri());
    return OpenFileWithPrivacy(path, "rw", fileId);
}

static void SetLocalEnhancementPipelineStatus(const std::shared_ptr<FileAsset> &fileAsset, int32_t status)
{
    CHECK_AND_RETURN_LOG(fileAsset != nullptr, "fileAsset is nullptr");

    int32_t fileId = fileAsset->GetId();
    auto pipeline = LocalEnhancementManager::GetInstance().GetLocalEnhancementPipeline(fileId);
    CHECK_AND_RETURN_LOG(pipeline != nullptr, "image is not in Enhancement process, fileId: %{public}d", fileId);

    if (status == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_AUTO)) {
        pipeline->SetLocalEnhancementType(LocalEnhancementType::AUTO);
    } else if (status == static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_MANUAL)) {
        pipeline->SetLocalEnhancementType(LocalEnhancementType::MANUAL);
    }
}

static int32_t UpdateEditTime(const shared_ptr<FileAsset>& fileAsset, int64_t time)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_HAS_DB_ERROR, "fileAsset is nullptr");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(rdbStore != nullptr, E_HAS_DB_ERROR);
    MediaLibraryCommand updatePendingCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updatePendingCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileAsset->GetId()));
    ValuesBucket updateValues;
    updateValues.PutLong(PhotoColumn::PHOTO_EDIT_TIME, time);
    if (fileAsset->GetLocalEnhancementStatus() != static_cast<int32_t>(LocalEnhancementStatus::SUCCESS) &&
        fileAsset->GetLocalEnhancementAbility() != static_cast<int32_t>(LocalEnhancementAbilityType::NOT_SUPPORT)) {
        updateValues.Put(PhotoColumn::LOCAL_ENHANCEMENT_STATUS, static_cast<int32_t>(LocalEnhancementStatus::EDIT));
        SetLocalEnhancementPipelineStatus(fileAsset, static_cast<int32_t>(LocalEnhancementStatus::EDIT));
    }

    updatePendingCmd.SetValueBucket(updateValues);
    int32_t rowId = 0;
    int32_t result = rdbStore->Update(updatePendingCmd, rowId);
    CHECK_AND_RETURN_RET_LOG(result == NativeRdb::E_OK && rowId > 0, E_HAS_DB_ERROR,
        "Update File pending failed. Result %{public}d.", result);
    return E_OK;
}

static int32_t RevertMetadata(int32_t fileId, int64_t time, const std::shared_ptr<FileAsset> &fileAsset)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(rdbStore != nullptr, E_HAS_DB_ERROR);
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    cmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket updateValues;
    updateValues.PutLong(PhotoColumn::PHOTO_EDIT_TIME, time);
    if (fileAsset->GetMovingPhotoEffectMode() == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        updateValues.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
            static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT));
        updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    } else if (fileAsset->GetMovingPhotoEffectMode() != static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT)) {
        updateValues.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
            static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT));
    }
    if (fileAsset->GetLocalEnhancementStatus() == static_cast<int32_t>(LocalEnhancementStatus::EDIT)) {
        if (fileAsset->GetLocalEnhancementAbility() ==
            static_cast<int32_t>(LocalEnhancementAbilityType::SUPPORT_MANUAL)) {
            updateValues.Put(PhotoColumn::LOCAL_ENHANCEMENT_STATUS, static_cast<int32_t>(LocalEnhancementStatus::IDEL));
        } else if (fileAsset->GetLocalEnhancementAbility() ==
                static_cast<int32_t>(LocalEnhancementAbilityType::SUPPORT_MANUAL_AUTO)) {
            updateValues.Put(PhotoColumn::LOCAL_ENHANCEMENT_STATUS,
                static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_AUTO));
            SetLocalEnhancementPipelineStatus(fileAsset, static_cast<int32_t>(LocalEnhancementStatus::PROCESSING_AUTO));
        }
    }

    cmd.SetValueBucket(updateValues);
    int32_t rowId = 0;
    AccurateRefresh::AssetAccurateRefresh assetRefresh;
    int32_t errCode = assetRefresh.Update(cmd, rowId);
    assetRefresh.RefreshAlbum();
    assetRefresh.NotifyForAnalysisInfoChange();
    CHECK_AND_RETURN_RET_LOG(errCode == NativeRdb::E_OK && rowId > 0, E_HAS_DB_ERROR,
        "Failed to revert metadata. Result %{public}d.", errCode);
    return E_OK;
}

static void HandleSetLivePhoto4dStatusValuesBucket(MediaLibraryCommand &cmd, const shared_ptr<FileAsset> &fileAsset)
{
    ValuesBucket& updateValues = cmd.GetValueBucket();
    int32_t livePhoto4dStatus = fileAsset->GetLivePhoto4dStatus();
    string filePath = fileAsset->GetFilePath();
    std::string extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(filePath);
    if (extraDataPath.empty()) {
        MEDIA_INFO_LOG("livePhoto4d:get extraDataPath path failed");
        return;
    }

    uint32_t version = 0;
    int32_t ret = MovingPhotoFileUtils::GetExtraDataVersion(extraDataPath, version);
    if (ret != E_OK) {
        MEDIA_INFO_LOG("livePhoto4d:get extraData version failed");
        return;
    }
    if (MediaFileUtils::IsLivePhoto4dEffect(livePhoto4dStatus) || version == LIVE_PHOTO_4D_VERSION) {
        MEDIA_INFO_LOG("livePhoto4d:skip update, status=%{public}d, version=%{public}u", livePhoto4dStatus, version);
        return;
    }
    updateValues.PutInt(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED));
}

static int32_t UpdateEffectMode(const shared_ptr<FileAsset> &fileAsset, int32_t effectMode)
{
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("FileAsset is nullptr");
        return E_ERR;
    }
    int32_t fileId = fileAsset->GetId();
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore when updating effect mode");

    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket& updateValues = updateCmd.GetValueBucket();
    updateValues.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, effectMode);
    if (effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
        updateValues.PutInt(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
    } else {
        updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    HandleSetLivePhoto4dStatusValuesBucket(updateCmd, fileAsset);
    if (fileAsset->GetLocalEnhancementAbility() != static_cast<int32_t>(LocalEnhancementAbilityType::NOT_SUPPORT) &&
        fileAsset->GetLocalEnhancementStatus() != static_cast<int32_t>(LocalEnhancementStatus::SUCCESS)) {
        updateValues.Put(PhotoColumn::LOCAL_ENHANCEMENT_STATUS, static_cast<int32_t>(LocalEnhancementStatus::EDIT));
        SetLocalEnhancementPipelineStatus(fileAsset, static_cast<int32_t>(LocalEnhancementStatus::EDIT));
    }
    updateCmd.SetValueBucket(updateValues);

    int32_t updateRows = -1;
    int32_t errCode = rdbStore->Update(updateCmd, updateRows);
    CHECK_AND_RETURN_RET_LOG((errCode == NativeRdb::E_OK && updateRows > 0), E_HAS_DB_ERROR,
        "Update effect mode failed. errCode:%{public}d, updateRows:%{public}d.", errCode, updateRows);
    return E_OK;
}

static int32_t UpdateMimeType(const int32_t &fileId, const std::string mimeType)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get rdbStore when updating mime type");
        return E_HAS_DB_ERROR;
    }
    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket updateValues;

    updateCmd.SetValueBucket(updateValues);
    int32_t updateRows = -1;
    int32_t errCode = rdbStore->Update(updateCmd, updateRows);
    if (errCode != NativeRdb::E_OK || updateRows < 0) {
        MEDIA_ERR_LOG("Update mime type failed. errCode:%{public}d, updateRows:%{public}d.", errCode, updateRows);
        return E_HAS_DB_ERROR;
    }
    return E_OK;
}

static void GetModityExtensionPath(std::string &path, std::string &modifyFilePath, const std::string &extension)
{
    size_t pos = path.find_last_of('.');
    CHECK_AND_RETURN_LOG(pos != string::npos, "Failed to parse the path");
    modifyFilePath = path.substr(0, pos) + extension;
}

static int32_t Move(const string& srcPath, const string& destPath)
{
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(srcPath), E_NO_SUCH_FILE,
        "srcPath: %{private}s does not exist!", srcPath.c_str());

    CHECK_AND_RETURN_RET_LOG(!destPath.empty(), E_INVALID_VALUES, "Failed to check empty destPath");

    int32_t ret = rename(srcPath.c_str(), destPath.c_str());
    if (ret < 0) {
        MEDIA_ERR_LOG("Failed to rename, src: %{public}s, dest: %{public}s, ret: %{public}d, errno: %{public}d",
            srcPath.c_str(), destPath.c_str(), ret, errno);
        if (errno == CROSS_POLICY_ERR) {
            ret = MediaFileUtils::CopyFileAndDelSrc(srcPath, destPath) ? 0 : -1;
            MEDIA_INFO_LOG("sendfile result:%{public}d", ret);
        }
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::UpdateExtension(const int32_t &fileId, const int32_t &fileType,
    PhotoExtInfo &photoExtInfo, ValuesBucket &updateValues)
{
    ImageFileType type = static_cast<ImageFileType>(fileType);
    auto itr = IMAGE_FILE_TYPE_MAP.find(type);
    CHECK_AND_RETURN_RET_LOG(itr != IMAGE_FILE_TYPE_MAP.end(), E_INVALID_ARGUMENTS,
        "fileType : %{public} is not support", fileType);
    photoExtInfo.format = itr->second;
    auto extensionItr = IMAGE_EXTENSION_MAP.find(type);
    CHECK_AND_RETURN_RET_LOG(itr != IMAGE_EXTENSION_MAP.end(), E_INVALID_ARGUMENTS,
        "fileType : %{public} is not support", fileType);
    photoExtInfo.extension = extensionItr->second;

    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, to_string(fileId),
                                                         OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    std::string filePath = fileAsset->GetFilePath();
    std::string displayName = fileAsset->GetDisplayName();
    std::string modifyFilePath;
    std::string modifyDisplayName;
    GetModityExtensionPath(filePath, modifyFilePath, photoExtInfo.extension);
    GetModityExtensionPath(displayName, modifyDisplayName, photoExtInfo.extension);
    MEDIA_DEBUG_LOG("modifyFilePath:%{public}s", MediaPathUtils::DesensitizePath(modifyFilePath).c_str());
    MEDIA_DEBUG_LOG("modifyDisplayName:%{public}s", MediaFileUtils::DesensitizeName(modifyDisplayName).c_str());
    bool cond = ((modifyFilePath == filePath) && (modifyDisplayName == displayName));
    CHECK_AND_RETURN_RET(!cond, E_OK);
    updateValues.PutString(MediaColumn::MEDIA_FILE_PATH, modifyFilePath);
    updateValues.PutString(MediaColumn::MEDIA_NAME, modifyDisplayName);
    updateValues.PutString(MediaColumn::MEDIA_MIME_TYPE, photoExtInfo.format);
    updateValues.PutString(PhotoColumn::PHOTO_MEDIA_SUFFIX, ScannerUtils::GetFileExtension(modifyDisplayName));
    photoExtInfo.oldFilePath = filePath;
    return E_OK;
}

void MediaLibraryPhotoOperations::UpdateEditDataPath(std::string filePath, const std::string &extension)
{
    string editDataPath = MediaEditUtils::GetEditDataDirForCloud(filePath);
    string tempOutputPath = editDataPath;
    size_t pos = tempOutputPath.find_last_of('.');
    if (pos != string::npos) {
        tempOutputPath.erase(pos);
        tempOutputPath.append(extension);
        rename(editDataPath.c_str(), tempOutputPath.c_str());
        MEDIA_DEBUG_LOG("rename, src: %{public}s, dest: %{public}s",
            editDataPath.c_str(), tempOutputPath.c_str());
    }
}

void MediaLibraryPhotoOperations::DeleteAbnormalFile(std::string &assetPath, const int32_t &fileId,
    const std::string &oldFilePath)
{
    MEDIA_INFO_LOG("DeleteAbnormalFile fileId:%{public}d, assetPath = %{public}s", fileId,
        MediaPathUtils::DesensitizePath(assetPath).c_str());
    MediaLibraryObjectUtils::ScanFileAsync(assetPath, to_string(fileId), MediaLibraryApi::API_10);
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    vector<string> columns = { MediaColumn::MEDIA_ID, MediaColumn::MEDIA_FILE_PATH};
    string whereClause = MediaColumn::MEDIA_FILE_PATH + "= ?";
    vector<string> args = {oldFilePath};
    predicates.SetWhereClause(whereClause);
    predicates.SetWhereArgs(args);
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "query file path failed");
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MediaFileUtils::DeleteFile(oldFilePath);
        DeleteRevertMessage(oldFilePath);
        return;
    }
    int32_t fileIdTemp = GetInt32Val(MediaColumn::MEDIA_ID, resultSet);
    string filePathTemp = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
    resultSet->Close();
    MEDIA_INFO_LOG("DeleteAbnormalFile fileId:%{public}d, filePathTemp = %{public}s",
        fileIdTemp,
        MediaPathUtils::DesensitizePath(filePathTemp).c_str());
    auto oldFileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, to_string(fileIdTemp),
                                           OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    if (oldFileAsset != nullptr) {
        int32_t deleteRow = DeletePhoto(oldFileAsset, MediaLibraryApi::API_10);
        CHECK_AND_PRINT_LOG(deleteRow >= 0, "delete photo failed, deleteRow=%{public}d", deleteRow);
    }
}

int32_t MediaLibraryPhotoOperations::CommitEditInsert(MediaLibraryCommand &cmd)
{
    const ValuesBucket &values = cmd.GetValueBucket();
    string editData;
    int32_t id = 0;
    if (!MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, id)) {
        MEDIA_ERR_LOG("Failed to get fileId");
        PhotoEditingRecord::GetInstance()->EndCommitEdit(id);
        return E_INVALID_VALUES;
    }
    if (!MediaValuesBucketUtils::GetString(values, CONST_EDIT_DATA, editData)) {
        MEDIA_ERR_LOG("Failed to get editdata");
        PhotoEditingRecord::GetInstance()->EndCommitEdit(id);
        return E_INVALID_VALUES;
    }

    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, to_string(id),
        OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("Get FileAsset Failed, fileId=%{public}d", id);
        PhotoEditingRecord::GetInstance()->EndCommitEdit(id);
        return E_INVALID_VALUES;
    }
    if (fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::SHARED)) {
        MEDIA_ERR_LOG("CommitEditInsert does not support shared album asset, fileId=%{public}d", id);
        PhotoEditingRecord::GetInstance()->EndCommitEdit(id);
        return E_INVALID_VALUES;
    }
    fileAsset->SetId(id);
    int32_t ret = CommitEditInsertExecute(fileAsset, editData);
    PhotoEditingRecord::GetInstance()->EndCommitEdit(id);
    MEDIA_INFO_LOG("commit edit finished, fileId=%{public}d", id);
    return ret;
}

static void NotifyFormMap(const int32_t fileId, const string& path, const bool isSave)
{
    if (MAP_OPERATION_FLAG) {
        MEDIA_INFO_LOG("map operation flag is true");
        string uri = MediaLibraryFormMapOperations::GetUriByFileId(fileId, path);
        CHECK_AND_RETURN_LOG(!uri.empty(), "Failed to GetUriByFileId(%{public}d, %{private}s)", fileId, path.c_str());

        vector<int64_t> formIds;
        MediaLibraryFormMapOperations::GetFormMapFormId(uri.c_str(), formIds);
        if (!formIds.empty()) {
            MediaLibraryFormMapOperations::PublishedChange(uri, formIds, isSave);
        }
    }
}

int32_t MediaLibraryPhotoOperations::CommitEditInsertExecute(const shared_ptr<FileAsset> &fileAsset,
    const string &editData)
{
    int32_t errCode = CheckFileAssetStatus(fileAsset);
    CHECK_AND_RETURN_RET(errCode == E_OK, errCode);

    string path = fileAsset->GetPath();
    CHECK_AND_RETURN_RET_LOG(!path.empty(), E_INVALID_VALUES, "File path is empty");
    string editDataPath = MediaEditUtils::GetEditDataPath(path);
    CHECK_AND_RETURN_RET_LOG(!editDataPath.empty(), E_INVALID_VALUES, "EditData path is empty");
    if (!MediaPureFileUtils::IsFileExists(editDataPath)) {
        string dataPathDir = MediaEditUtils::GetEditDataDirForCloud(path);
        CHECK_AND_RETURN_RET_LOG(!dataPathDir.empty(), E_INVALID_PATH,
            "Get edit data dir path from path %{private}s failed", path.c_str());
        if (!MediaPureFileUtils::IsDirectory(dataPathDir)) {
            CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(dataPathDir), E_HAS_FS_ERROR,
                "Failed to create dir %{private}s", dataPathDir.c_str());
        }
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateAsset(editDataPath) == E_SUCCESS, E_HAS_FS_ERROR,
            "Failed to create file %{private}s", editDataPath.c_str());
    }
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::WriteStrToFile(editDataPath, editData), E_HAS_FS_ERROR,
        "Failed to write editdata path:%{private}s", editDataPath.c_str());

    errCode = UpdateEditTime(fileAsset, MediaFileUtils::UTCTimeSeconds());
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to update edit time, fileId:%{public}d",
        fileAsset->GetId());
    if (fileAsset->GetMediaType() == MEDIA_TYPE_IMAGE && fileAsset->GetExistCompatibleDuplicate() != 0) {
        MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(fileAsset->GetFilePath(),
            to_string(fileAsset->GetId()), __func__);
    }
    // 编辑提交后资产内容已变化，子弹时间 4D 兜底视频基于编辑前内容生成，需同步清理
    if (fileAsset->GetExistLivePhoto4dCompatibleDuplicate() != 0) {
        MediaLibraryAssetOperations::DeleteLivePhoto4dTranscodeInfo(fileAsset->GetFilePath(),
            fileAsset->GetId(), __func__);
    }
    UpdateAlbumDateModified(fileAsset->GetOwnerAlbumId());
    ScanFile(path, false, true, true);
    NotifyFormMap(fileAsset->GetId(), fileAsset->GetFilePath(), false);
    AccurateRefresh::AlbumAccurateRefresh albumRefresh;
    albumRefresh.IsCoverContentChange({to_string(fileAsset->GetId())});
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::RevertLivePhoto4dStatus(const std::shared_ptr<FileAsset> &fileAsset)
{
    int32_t fileId = fileAsset->GetId();
    MEDIA_INFO_LOG("livephoto4d: begin to do live photo 4d status, fileId:%{public}d", fileId);
    std::string filePath = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!filePath.empty(), E_ERR, "livephoto4d: get filePath failed");

    std::string extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(filePath);
    CHECK_AND_RETURN_RET_LOG(!extraDataPath.empty(), E_ERR, "livePhoto4d: get extraDataPath failed");

    uint32_t version = 0;
    int32_t ret = MovingPhotoFileUtils::GetExtraDataVersion(extraDataPath, version);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "livephoto4d: get extraDataPath version failed");

    int32_t livePhoto4dStatus = fileAsset->GetLivePhoto4dStatus();
    if (MediaFileUtils::IsLivePhoto4dEffect(livePhoto4dStatus) || version == LIVE_PHOTO_4D_VERSION) {
        MEDIA_INFO_LOG("livePhoto4d: skip revert, status=%{public}d, version=%{public}u",
            livePhoto4dStatus, version);
        return E_OK;
    }

    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.And()->EqualTo(MediaColumn::MEDIA_ID, fileId);
    AccurateRefresh::AssetAccurateRefresh assetRefresh;
    NativeRdb::ValuesBucket updateValues;
    updateValues.PutInt(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED));

    int32_t updateRows = -1;
    int32_t updateRet = assetRefresh.Update(updateRows, updateValues, predicates);
    CHECK_AND_RETURN_RET_LOG(updateRet == NativeRdb::E_OK && updateRows > 0, E_ERR,
        "livephoto4d: update live photo 4d status failed, ret:%{public}d, updateRows:%{public}d",
        updateRet, updateRows);
    assetRefresh.Notify();
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::RevertToOrigin(MediaLibraryCommand &cmd)
{
    const ValuesBucket &values = cmd.GetValueBucket();
    int32_t fileId = 0;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, fileId), E_INVALID_VALUES,
        "Failed to get fileId");

    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, to_string(fileId),
        OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("Get FileAsset From Uri Failed, fileId:%{public}d", fileId);
        return E_INVALID_VALUES;
    }
    fileAsset->SetId(fileId);
    if (fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::SHARED)) {
        MEDIA_ERR_LOG("RevertToOrigin does not support shared album asset, fileId=%{public}d", fileId);
        return E_INVALID_VALUES;
    }
    CHECK_AND_RETURN_RET(PhotoEditingRecord::GetInstance()->StartRevert(fileId), E_IS_IN_COMMIT);

    int32_t errCode = DoRevertEdit(fileAsset);
    PhotoEditingRecord::GetInstance()->EndRevert(fileId);
    return errCode;
}

int32_t MediaLibraryPhotoOperations::UpdateMovingPhotoSubtype(int32_t fileId, int32_t currentPhotoSubType)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore when updating subtype");

    int32_t updatePhotoSubType = currentPhotoSubType == static_cast<int32_t>(PhotoSubType::DEFAULT) ?
        static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) : static_cast<int32_t>(PhotoSubType::DEFAULT);
    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket updateValues;
    updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, updatePhotoSubType);
    if (currentPhotoSubType == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
        updateValues.PutInt(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    } else {
        updateValues.PutInt(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
    }
    updateCmd.SetValueBucket(updateValues);
    int32_t updateRows = -1;
    AccurateRefresh::AssetAccurateRefresh assetRefresh;
    int32_t errCode = assetRefresh.Update(updateCmd, updateRows);
    assetRefresh.RefreshAlbum();
    assetRefresh.NotifyForAnalysisInfoChange();
    CHECK_AND_RETURN_RET_LOG((errCode == NativeRdb::E_OK && updateRows > 0), E_HAS_DB_ERROR,
        "Update subtype field failed. errCode:%{public}d, updateRows:%{public}d", errCode, updateRows);
    return E_OK;
}

void ResetOcrInfo(const int32_t &fileId)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "MediaLibrary rdbStore is nullptr!");
    string sqlDeleteOcr = "DELETE FROM " + VISION_OCR_TABLE + " WHERE file_id = " + to_string(fileId) + ";" +
        " UPDATE " + VISION_TOTAL_TABLE + " SET ocr = 0 WHERE file_id = " + to_string(fileId) + ";";

    int ret = rdbStore->ExecuteSql(sqlDeleteOcr);
    CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK,
        "Update ocr info failed, ret = %{public}d, file id is %{public}d", ret, fileId);
}

static void RemoveMovingPhotoVideo(std::string &sourcePath, std::string &path)
{
    string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourcePath);
    if (!MediaPureFileUtils::IsFileExists(sourceVideoPath)) {
        MEDIA_ERR_LOG("source video path not exists");
        return;
    }
    string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(path);
    if (!MediaPureFileUtils::IsFileExists(videoPath)) {
        MEDIA_ERR_LOG("video path not exists");
        return;
    }
    CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(videoPath),
        "Failed to delete video file, errno: %{public}d", errno);
}

static void NotifyAnalysisAlbum(int32_t albumId)
{
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_LOG(watch != nullptr, "Can not get MediaLibraryNotify Instance");
    watch->Notify(MediaFileUtils::GetUriByExtrConditions(
        PhotoAlbumColumns::ANALYSIS_ALBUM_URI_PREFIX, to_string(albumId)), NotifyType::NOTIFY_UPDATE);
}

static void UpdateAndNotifyMovingPhotoAlbum()
{
    int32_t albumId;
    CHECK_AND_RETURN_LOG(
        MediaLibraryRdbUtils::QueryShootingModeAlbumIdByType(ShootingModeAlbumType::MOVING_PICTURE, albumId),
        "Failed to query albumId");

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "rdbstore is nullptr");

    MediaLibraryRdbUtils::UpdateAnalysisAlbumInternal(rdbStore, { to_string(albumId) });
    NotifyAnalysisAlbum(albumId);
}

int32_t MediaLibraryPhotoOperations::DoRevertEdit(const std::shared_ptr<FileAsset> &fileAsset)
{
    MEDIA_INFO_LOG("begin to do revertEdit");
    int32_t errCode = CheckFileAssetStatus(fileAsset);
    CHECK_AND_RETURN_RET(errCode == E_OK, errCode);
    int32_t fileId = fileAsset->GetId();
    int32_t subtype = static_cast<int32_t>(fileAsset->GetPhotoSubType());
    bool isMovingPhoto = MovingPhotoFileUtils::IsMovingPhoto(subtype,
        fileAsset->GetMovingPhotoEffectMode(), fileAsset->GetOriginalSubType());
    string fileIdStr = to_string(fileId);
    if (isMovingPhoto && fileAsset->GetPhotoEditTime() == 0) {
        // For non-edited moving photo, when switching effect mode to default,
        // thumbnail needs to be deleted before CHECK_AND_RETURN.
        ThumbnailService::GetInstance()->HasInvalidateThumbnail(fileIdStr, PhotoColumn::PHOTOS_TABLE);
    }
    bool isRevert = (fileAsset->GetPhotoEditTime() != 0 || fileAsset->GetEditDataExist() == 1);
    CHECK_AND_RETURN_RET_INFO_LOG(isRevert, E_OK, "File %{public}d is not edit or not slowmotion", fileId);

    string path = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!path.empty(), E_INVALID_URI, "Can not get file path, fileId=%{public}d", fileId);
    string sourcePath = MediaEditUtils::GetEditDataSourcePath(path);
    CHECK_AND_RETURN_RET_LOG(!sourcePath.empty(), E_INVALID_URI, "Cannot get source path, id=%{public}d", fileId);
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(sourcePath), E_NO_SUCH_FILE, "Can not get source file");

    int32_t movingPhotoSubtype = static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
    bool revertMovingPhotoGraffiti = false;
    if (fileAsset->GetOriginalSubType() == movingPhotoSubtype &&
        subtype == static_cast<int32_t>(PhotoSubType::DEFAULT)) {
        errCode = UpdateMovingPhotoSubtype(fileAsset->GetId(), subtype);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_HAS_DB_ERROR, "Failed to update movingPhoto subtype");
        revertMovingPhotoGraffiti = true;
    }

    string editDataPath = MediaEditUtils::GetEditDataPath(path);
    CHECK_AND_RETURN_RET_LOG(!editDataPath.empty(), E_INVALID_URI, "Cannot get editdata path, id=%{public}d", fileId);

    errCode = RevertMetadata(fileId, 0, fileAsset);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_HAS_DB_ERROR, "Failed to update data, fileId=%{public}d", fileId);
    ResetOcrInfo(fileId);
    if (MediaPureFileUtils::IsFileExists(editDataPath)) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::DeleteFile(editDataPath), E_HAS_FS_ERROR,
            "Failed to delete edit data, path:%{private}s", editDataPath.c_str());
    }

    if (MediaPureFileUtils::IsFileExists(path)) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::DeleteFileWithRetry(path), E_HAS_FS_ERROR,
            "Failed to delete asset, path:%{private}s", path.c_str());
    }

    if (isMovingPhoto) {
        RemoveMovingPhotoVideo(sourcePath, path);
    }
    CHECK_AND_RETURN_RET_LOG(DoRevertFilters(fileAsset, path, sourcePath) == E_OK, E_FAIL,
        "Failed to DoRevertFilters to photo");

    // revert cloud enhancement ce_available
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    EnhancementManager::GetInstance().RevertEditUpdateInternal(fileId);
#endif
    ThumbnailService::GetInstance()->HasInvalidateThumbnail(fileIdStr, PhotoColumn::PHOTOS_TABLE);
    ScanFile(path, true, true, true);
    RevertLivePhoto4dStatus(fileAsset);
    if (revertMovingPhotoGraffiti) {
        UpdateAndNotifyMovingPhotoAlbum();
    }
    AccurateRefresh::AlbumAccurateRefresh albumRefresh;
    albumRefresh.IsCoverContentChange({fileIdStr});
    NotifyFormMap(fileAsset->GetId(), fileAsset->GetFilePath(), false);
    MEDIA_INFO_LOG("end to do revertEdit");
    return E_OK;
}

// 与图库约定，图片一键还原失败时，将source文件作为效果图，并在editdata文件中写入EDITDATA，作为一种特殊的编辑保存
int32_t MediaLibraryPhotoOperations::DoRevertAfterAddFiltersFailed(const std::shared_ptr<FileAsset> &fileAsset,
    const std::string &path, const std::string &sourcePath)
{
    MEDIA_WARN_LOG("Failed to add filters to photo.");
    string storagePath = fileAsset->GetStoragePath();
    bool isLivePhoto = MovingPhotoFileUtils::IsLivePhotoAsset(storagePath);
    if (isLivePhoto) {
        string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourcePath);
        int64_t coverPosition = 0;
        int32_t ret = MovingPhotoFileUtils::GetLivePhotoCoverPosition(sourceVideoPath, storagePath, coverPosition);
        if (ret != E_OK) {
            MEDIA_WARN_LOG("Failed to get cover position, use default 0, ret:%{public}d", ret);
            coverPosition = 0;
        }
        string livePhotoPath;
        ret = MovingPhotoFileUtils::ConvertToLivePhoto(sourcePath, sourceVideoPath, "", coverPosition, livePhotoPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR, "Failed to convert to livePhoto");
        ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, path);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("failed to move live photo file, ret: %{public}d", ret);
            CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoPath),
                "failed to delete cache file, errno: %{public}d", errno);
            return E_HAS_FS_ERROR;
        }
    } else {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileUtil(sourcePath, path), E_HAS_FS_ERROR,
            "Failed to copy source file.");
    }
    string editDataPath = MediaEditUtils::GetEditDataPath(path);
    CHECK_AND_RETURN_RET_LOG(!editDataPath.empty(), E_INVALID_VALUES, "EditData path is empty");
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateFile(editDataPath), E_HAS_FS_ERROR,
        "Failed to create editdata file %{private}s", editDataPath.c_str());
    nlohmann::json editDataJson;
    editDataJson[CONST_COMPATIBLE_FORMAT] = SPECIAL_EDIT_COMPATIBLE_FORMAT;
    editDataJson[CONST_FORMAT_VERSION] = SPECIAL_EDIT_FORMAT_VERSION;
    editDataJson[CONST_EDIT_DATA] = SPECIAL_EDIT_EDIT_DATA;
    editDataJson[CONST_APP_ID] = SPECIAL_EDIT_APP_ID;
    string editData = editDataJson.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::WriteStrToFile(editDataPath, editData), E_HAS_FS_ERROR,
        "Failed to write editdata:%{private}s", editDataPath.c_str());
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_ERR, "fileAsset is nullptr");
    UpdateEditTime(fileAsset, MediaFileUtils::UTCTimeSeconds());
    return E_OK;
}

static int32_t RevertLivePhotoFiltersWithoutEditData(const std::string &sourcePath, const std::string &sourceVideoPath,
    const std::string &storagePath, const std::string &path)
{
    int64_t coverPosition = 0;
    int32_t ret = MovingPhotoFileUtils::GetLivePhotoCoverPosition(sourceVideoPath, storagePath, coverPosition);
    if (ret != E_OK) {
        MEDIA_WARN_LOG("Failed to get cover position, use default 0, ret:%{public}d", ret);
        coverPosition = 0;
    }
    string livePhotoPath;
    CHECK_AND_RETURN_RET_LOG(
        MovingPhotoFileUtils::ConvertToLivePhoto(sourcePath, sourceVideoPath, "", coverPosition,
            livePhotoPath) == E_OK,
        E_HAS_FS_ERROR, "Failed to convert to livePhoto");

    ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, path);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("failed to move live photo file, ret: %{public}d", ret);
        CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoPath),
            "failed to delete cache file, errno: %{public}d", errno);
        return E_HAS_FS_ERROR;
    }
    (void)MediaFileUtils::DeleteFile(sourcePath);
    (void)MediaFileUtils::DeleteFile(sourceVideoPath);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::RevertFiltersWithoutEditData(const std::shared_ptr<FileAsset> &fileAsset,
    const std::string &path, const std::string &sourcePath)
{
    std::string storagePath = fileAsset->GetStoragePath();
    std::string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourcePath);
    bool isLivePhoto = MovingPhotoFileUtils::IsLivePhotoAsset(storagePath);
    int32_t subtype = fileAsset->GetPhotoSubType();
    int32_t originalSubtype = fileAsset->GetOriginalSubType();
    bool isRevertMovingPhotoGraffiti = originalSubtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) &&
        subtype == static_cast<int32_t>(PhotoSubType::DEFAULT);
    int32_t fileSourceType = fileAsset->GetFileSourceType();
    bool isLivePhotoSourceType = fileSourceType == static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE) ||
        fileSourceType == static_cast<int32_t>(FileSourceType::FILE_MANAGER);

    if (isLivePhoto || (isRevertMovingPhotoGraffiti && isLivePhotoSourceType)) {
        return RevertLivePhotoFiltersWithoutEditData(sourcePath, sourceVideoPath, storagePath, path);
    } else {
        if (!storagePath.empty() && MediaPureFileUtils::IsFileExists(storagePath)) {
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
            if (PhotoFileUtils::CheckFileManagerRealPath(storagePath)) {
                CHECK_AND_RETURN_RET_LOG(MediaFileAccessUtils::MoveFileInEditScene(sourcePath, storagePath) == E_OK,
                    E_HAS_FS_ERROR, "Can not move %{private}s to %{private}s", sourcePath.c_str(), storagePath.c_str());
            } else {
                CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileUtil(sourcePath, storagePath), E_HAS_FS_ERROR,
                    "Can not cover %{private}s to %{private}s", sourcePath.c_str(), storagePath.c_str());
            }
#endif
        } else {
            CHECK_AND_RETURN_RET_LOG(MediaFileUtils::ModifyAsset(sourcePath, path) == E_OK, E_HAS_FS_ERROR,
                "Can not modify %{private}s to %{private}s", sourcePath.c_str(), path.c_str());
        }
        if (MovingPhotoFileUtils::IsMovingPhoto(subtype,
            fileAsset->GetMovingPhotoEffectMode(), fileAsset->GetOriginalSubType())) {
            string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(path);
            CHECK_AND_RETURN_RET_LOG(Move(sourceVideoPath, videoPath) == E_OK, E_HAS_FS_ERROR,
                "Can not move %{private}s to %{private}s", sourceVideoPath.c_str(), videoPath.c_str());
        }
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::RevertFiltersWithEditDataLivePhoto(const std::shared_ptr<FileAsset> &fileAsset,
    const std::string &path, const std::string &sourcePath, const std::string &editData)
{
    string cacheDir = MovingPhotoFileUtils::GetLivePhotoCacheDir(path);
    CHECK_AND_RETURN_RET_LOG(!cacheDir.empty(), E_INVALID_PATH, "Failed to get live photo cache dir");
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(cacheDir), E_HAS_FS_ERROR,
        "Cannot create dir %{private}s", cacheDir.c_str());
    
    string tempImagePath = cacheDir + "/image_livephoto." + MediaFileUtils::GetExtensionFromPath(path);
    string tempVideoPath = cacheDir + "/video_livephoto.mp4";
    
    EditdataOperation operation {editData,
        MediaEditUtils::IsCameraEditDataPath(MediaEditUtils::GetEditDataCameraPath(path))};
    int32_t ret = AddFiltersToPhoto(sourcePath, tempImagePath, operation, "", true);
    if (ret != E_OK) {
        MediaFileUtils::DeleteFile(tempImagePath);
        CHECK_AND_RETURN_RET_LOG(
            MediaLibraryPhotoOperations::DoRevertAfterAddFiltersFailed(fileAsset, path, sourcePath) == E_OK,
            E_HAS_FS_ERROR, "Failed to do revertAfterAddFiltersFailed");
        return E_OK;
    }
    
    ret = MediaLibraryPhotoOperations::AddFiltersToVideoExecute(path, false, false, tempVideoPath);
    if (ret != E_OK) {
        MediaFileUtils::DeleteFile(tempImagePath);
        MediaFileUtils::DeleteFile(tempVideoPath);
        CHECK_AND_RETURN_RET_LOG(
            MediaLibraryPhotoOperations::DoRevertAfterAddFiltersFailed(fileAsset, path, sourcePath) == E_OK,
            E_HAS_FS_ERROR, "Failed to do revertAfterAddFiltersFailed");
        return E_OK;
    }
    std::string storagePath = fileAsset->GetStoragePath();
    if (!storagePath.empty() && MediaPureFileUtils::IsFileExists(storagePath)) {
        int64_t coverPosition = 0;
        string livePhotoPath;
        ret = MovingPhotoFileUtils::GetLivePhotoCoverPosition(tempVideoPath, "", coverPosition);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR, "Failed to get coverposition");
        ret = MovingPhotoFileUtils::ConvertToLivePhoto(tempImagePath, tempVideoPath, "", coverPosition, livePhotoPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR, "conver to livePhoto failed");
        ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, storagePath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR, "move file in edit scene failed");
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::RevertFiltersWithEditData(const std::shared_ptr<FileAsset> &fileAsset,
    const std::string &path, const std::string &sourcePath, const std::string &editDataCameraPath)
{
    string editData;
    CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataCameraPath, editData) == E_OK, E_HAS_FS_ERROR,
        "Failed to read editdata, path=%{public}s", editDataCameraPath.c_str());

    std::string storagePath = fileAsset->GetStoragePath();
    bool isLivePhoto = MovingPhotoFileUtils::IsLivePhotoAsset(storagePath);

    int32_t subtype = fileAsset->GetPhotoSubType();
    int32_t originalSubtype = fileAsset->GetOriginalSubType();
    bool isRevertMovingPhotoGraffiti = originalSubtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) &&
        subtype == static_cast<int32_t>(PhotoSubType::DEFAULT);
    int32_t fileSourceType = fileAsset->GetFileSourceType();
    bool isLivePhotoSourceType = fileSourceType == static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE) ||
        fileSourceType == static_cast<int32_t>(FileSourceType::FILE_MANAGER);

    if (isLivePhoto || (isRevertMovingPhotoGraffiti && isLivePhotoSourceType)) {
        return RevertFiltersWithEditDataLivePhoto(fileAsset, path, sourcePath, editData);
    }
    string tagPath = path;
    if (!storagePath.empty() && MediaPureFileUtils::IsFileExists(storagePath)) {
        tagPath = storagePath;
    }
    EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataCameraPath)};
    if (MediaLibraryPhotoOperations::AddFiltersToPhoto(sourcePath, tagPath, operation, "", true) != E_OK) {
        CHECK_AND_RETURN_RET_LOG(
            MediaLibraryPhotoOperations::DoRevertAfterAddFiltersFailed(fileAsset, path, sourcePath) == E_OK,
            E_HAS_FS_ERROR, "Failed to do revertAfterAddFiltersFailed");
    }
    if (MovingPhotoFileUtils::IsMovingPhoto(subtype,
        fileAsset->GetMovingPhotoEffectMode(), fileAsset->GetOriginalSubType())) {
        CHECK_AND_RETURN_RET_LOG(MediaLibraryPhotoOperations::AddFiltersToVideoExecute(fileAsset->GetFilePath(), false,
            true) == E_OK, E_FAIL, "Failed to add filters to video");
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::DoRevertFilters(const std::shared_ptr<FileAsset> &fileAsset,
    std::string &path, std::string &sourcePath)
{
    string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(path);
    int32_t subtype = static_cast<int32_t>(fileAsset->GetPhotoSubType());
    string storagePath = fileAsset->GetStoragePath();
    bool isLivePhoto = MovingPhotoFileUtils::IsLivePhotoAsset(storagePath);
    
    string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourcePath);
    
    if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
        return RevertFiltersWithoutEditData(fileAsset, path, sourcePath);
    }
    return RevertFiltersWithEditData(fileAsset, path, sourcePath, editDataCameraPath);
}

void MediaLibraryPhotoOperations::DeleteRevertMessage(const string &path)
{
    CHECK_AND_RETURN_LOG(!path.empty(), "Input path is empty");

    string editDirPath = MediaEditUtils::GetEditDataDirForCloud(path);
    CHECK_AND_RETURN_LOG(!editDirPath.empty(), "Can not get edit data dir path from path %{private}s", path.c_str());

    CHECK_AND_RETURN(MediaPureFileUtils::IsFileExists(editDirPath) && MediaPureFileUtils::IsDirectory(editDirPath));

    CHECK_AND_RETURN_LOG(MediaFileUtils::DeleteDir(editDirPath),
        "Failed to delete %{private}s dir, filePath is %{private}s", editDirPath.c_str(), path.c_str());
}

bool MediaLibraryPhotoOperations::IsNeedRevertEffectMode(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, int32_t& effectMode)
{
    if (fileAsset->GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) &&
        fileAsset->GetMovingPhotoEffectMode() != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        return false;
    }
    if (fileAsset->GetPhotoEditTime() != 0) {
        ProcessEditedEffectMode(cmd);
        return false;
    }

    if (!MediaValuesBucketUtils::GetInt(cmd.GetValueBucket(), PhotoColumn::MOVING_PHOTO_EFFECT_MODE, effectMode) ||
        (effectMode != static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT) &&
        effectMode != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY))) {
        return false;
    }
    return true;
}

void MediaLibraryPhotoOperations::ProcessEditedEffectMode(MediaLibraryCommand& cmd)
{
    int32_t effectMode = 0;
    if (!MediaValuesBucketUtils::GetInt(cmd.GetValueBucket(), PhotoColumn::MOVING_PHOTO_EFFECT_MODE, effectMode) ||
        effectMode != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        return;
    }
    ValuesBucket& updateValues = cmd.GetValueBucket();
    updateValues.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, effectMode);
    updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
}

static void HandleMovingPhotoDuration(const string &imagePath)
{
    string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(imagePath);
    int32_t duration = MovingPhotoFileUtils::GetMovingPhotoVideoDuration(videoPath);
    if (duration <= 0) {
        MEDIA_ERR_LOG("Get duration failed or invalid duration of moving photo video: %{public}d ms", duration);
        duration = INVALID_DURATION;
    }

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Failed to get rdbStore when updating duration");

    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updateCmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_FILE_PATH, imagePath);
    NativeRdb::ValuesBucket updateValues;
    updateValues.PutInt(PhotoColumn::MEDIA_DURATION, duration);
    updateCmd.SetValueBucket(updateValues);

    int32_t updateRows = -1;
    int32_t errCode = rdbStore->Update(updateCmd, updateRows);
    CHECK_AND_RETURN_LOG((errCode == NativeRdb::E_OK && updateRows > 0),
        "Update duration failed. errCode:%{public}d, updateRows:%{public}d.", errCode, updateRows);
}

int32_t MediaLibraryPhotoOperations::RevertLivePhotoAsset(const string &realPath, const string &imagePath,
    const string &sourceImagePath, const string &sourceVideoPath)
{
    string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(imagePath);
    int64_t coverPosition = 0;
    int32_t ret = MovingPhotoFileUtils::GetLivePhotoCoverPosition(sourceVideoPath, realPath, coverPosition);
    if (ret != E_OK) {
        MEDIA_WARN_LOG("Failed to get cover position, use default 0, ret:%{public}d", ret);
        coverPosition = 0;
    }

    if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
        string livePhotoPath;
        ret = MovingPhotoFileUtils::ConvertToLivePhoto(
            sourceImagePath, sourceVideoPath, "", coverPosition, livePhotoPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR,
            "Failed to convert to livePhoto, ret:%{public}d", ret);
        ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, imagePath);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("failed to move live photo file, ret: %{public}d", ret);
            CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoPath),
                "failed to delete cache file, errno: %{public}d", errno);
            return E_HAS_FS_ERROR;
        }
    } else {
        string cacheDir = MovingPhotoFileUtils::GetLivePhotoCacheDir(imagePath);
        CHECK_AND_RETURN_RET_LOG(!cacheDir.empty(), E_INVALID_PATH, "Failed to get live photo cache dir");
        string tempImagePath = cacheDir + "/image_livephoto." + MediaFileUtils::GetExtensionFromPath(imagePath);

        string editData;
        CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataCameraPath, editData) == E_OK, E_HAS_FS_ERROR,
            "Failed to read editdata, path=%{public}s", editDataCameraPath.c_str());

        EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataCameraPath)};
        ret = AddFiltersToPhoto(sourceImagePath, tempImagePath, operation, "", true);
        if (ret != E_OK) {
            MediaFileUtils::DeleteFile(tempImagePath);
            CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_FAIL, "Failed to add filters to photo");
        }

        string livePhotoPath;
        ret = MovingPhotoFileUtils::ConvertToLivePhoto(
            tempImagePath, sourceVideoPath, "", coverPosition, livePhotoPath);
        MediaFileUtils::DeleteFile(tempImagePath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR,
            "Failed to convert to livePhoto, ret:%{public}d", ret);
        ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, imagePath);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("failed to move live photo file, ret: %{public}d", ret);
            CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoPath),
                "failed to delete cache file, errno: %{public}d", errno);
            return E_HAS_FS_ERROR;
        }
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::HandleRevertLivePhotoAsset(const shared_ptr<FileAsset> &fileAsset,
    const string &realPath, const string &imagePath,
    const string &sourceImagePath, const string &sourceVideoPath)
{
    int32_t errCode = MediaLibraryPhotoOperations::RevertLivePhotoAsset(realPath, imagePath, sourceImagePath,
        sourceVideoPath);
    if (MediaFileUtils::IsLivePhoto4dEffect(static_cast<int32_t>(fileAsset->GetLivePhoto4dStatus()))) {
        MediaLibraryPhotoOperations::SetExtraDataVersion(fileAsset->GetId(),
            static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_8));
    }
    return errCode;
}

int32_t MediaLibraryPhotoOperations::RevertToOriginalEffectMode(
    MediaLibraryCommand& cmd, const shared_ptr<FileAsset>& fileAsset, bool& isNeedScan)
{
    isNeedScan = false;
    int32_t effectMode{0};
    if (!IsNeedRevertEffectMode(cmd, fileAsset, effectMode)) {
        return E_OK;
    }
    isNeedScan = true;
    ValuesBucket& updateValues = cmd.GetValueBucket();
    updateValues.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, effectMode);
    if (effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
    } else {
        updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    HandleSetLivePhoto4dStatusValuesBucket(cmd, fileAsset);
    string imagePath = fileAsset->GetFilePath();
    string sourceImagePath = MediaEditUtils::GetEditDataSourcePath(imagePath);
    CHECK_AND_RETURN_RET_LOG(!sourceImagePath.empty(), E_INVALID_PATH, "Cannot get source image path");
    string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourceImagePath);
    CHECK_AND_RETURN_RET_LOG(!sourceVideoPath.empty(), E_INVALID_PATH, "Cannot get source video path");
    bool isSourceImageExist = MediaPureFileUtils::IsFileExists(sourceImagePath);
    bool isSourceVideoExist = MediaPureFileUtils::IsFileExists(sourceVideoPath);
    if (!isSourceImageExist || !isSourceVideoExist) {
        MEDIA_INFO_LOG("isSourceImageExist=%{public}d, isSourceVideoExist=%{public}d",
            isSourceImageExist, isSourceVideoExist);
        if (effectMode == static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT)) {
            HandleMovingPhotoDuration(imagePath);
        }
        isNeedScan = false;
        return E_OK;
    }
    string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(imagePath);
    string realPath = MediaFileAccessUtils::GetAssetRealPath(imagePath);
    string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(imagePath);
    int32_t errCode = E_OK;
    if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        return HandleRevertLivePhotoAsset(fileAsset, realPath, imagePath, sourceImagePath, sourceVideoPath);
    } else {
        errCode = Move(sourceVideoPath, videoPath);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_HAS_FS_ERROR,
            "Failed to move video from %{private}s to %{private}s", sourceVideoPath.c_str(), videoPath.c_str());
        if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
            errCode = Move(sourceImagePath, imagePath);
            CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_HAS_FS_ERROR,
                "Failed to move image from %{private}s to %{private}s",
                sourceImagePath.c_str(), imagePath.c_str());
        } else {
            string editData;
            CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataCameraPath, editData) == E_OK, E_HAS_FS_ERROR,
                "Failed to read editdata, path=%{public}s", editDataCameraPath.c_str());
            EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataCameraPath)};
            CHECK_AND_RETURN_RET_LOG(AddFiltersToPhoto(sourceImagePath, imagePath, operation, "", true) == E_OK,
                E_FAIL, "Failed to add filters to photo");
        }
    }
    return E_OK;
}

// 保存合一文件时沿用源文件末尾的整段 extraData（40B / 60B / 60B+N）：落盘后据此预创建 extraData，
// 避免扫描器首次扫描时按默认版本（v3/v6）与默认帧重拼 VersionAndFrameNum，并保留 CinemagraphInfo
static void CreateSingleFileMovingPhotoExtraData(MediaLibraryCommand &cmd, const string &imagePath,
    const string &videoPath)
{
    string extraData;
    bool hasExtraData = MediaValuesBucketUtils::GetString(cmd.GetValueBucket(),
        CONST_CACHE_MOVING_PHOTO_EXTRA_DATA, extraData);
    if (!hasExtraData || extraData.empty()) {
        return;  // 未透传时保持扫描器的原有默认行为
    }
    MovingPhotoExtraDataParams params;
    params.imagePath = imagePath;
    params.videoPath = videoPath;
    params.extraData = extraData;
    off_t extraDataSize = 0;
    int32_t ret = MovingPhotoFileUtils::CreateExtraData(params, extraDataSize);
    CHECK_AND_PRINT_LOG(ret == E_OK, "Failed to create extra data of single file moving photo, ret:%{public}d", ret);
}

static bool CheckCacheMovingPhotoVideo(const NativeRdb::ValuesBucket &values, const std::string &videoPath)
{
    // 合一文件拆出的视频原时长可能超过 10s，仅校验格式与可解析性；普通动态照片沿用 10s 上限的原有规则
    bool isSingleFile = false;
    MediaValuesBucketUtils::GetBool(values, CONST_CACHE_IS_SINGLE_FILE, isSingleFile);
    return isSingleFile ? MovingPhotoFileUtils::CheckMovingPhotoVideoFormat(videoPath)
                        : MovingPhotoFileUtils::CheckMovingPhotoVideo(videoPath);
}

int32_t MediaLibraryPhotoOperations::MoveCacheFile(MediaLibraryCommand &cmd, const MoveCacheFileInfo &moveCacheFileInfo)
{
    if (moveCacheFileInfo.subtype == static_cast<int32_t>(PhotoSubType::DEFAULT) &&
        moveCacheFileInfo.effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        string realPath = MediaFileAccessUtils::GetAssetRealPath(moveCacheFileInfo.destPath);
        if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
            string fileName = MediaFileUtils::GetFileName(moveCacheFileInfo.destPath);
            string cacheDir = GetAssetCacheDir();
            string cacheVideoPath = cacheDir + "/video_" + fileName;
            string cacheExtraDataPath = cacheDir + "/extradata_" + fileName;
            int32_t ret = MovingPhotoFileUtils::ConvertToMovingPhoto(
                realPath, moveCacheFileInfo.cachePath, cacheVideoPath, cacheExtraDataPath);
            CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
                "Failed to convert live photo to moving photo, ret:%{public}d", ret);

            int64_t coverPosition = 0;
            ret = MovingPhotoFileUtils::GetCoverPositionFromExtraData(cacheVideoPath, cacheExtraDataPath,
                coverPosition);
            CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
                "Failed to get cover position from extra data, ret:%{public}d", ret);

            string livePhotoPath;
            ret = MovingPhotoFileUtils::ConvertToLivePhoto(moveCacheFileInfo.cachePath, cacheVideoPath,
                cacheExtraDataPath, coverPosition, livePhotoPath);
            CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR,
                "Failed to convert to livePhoto, ret:%{public}d", ret);
            ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, moveCacheFileInfo.destPath);
            if (ret != E_OK) {
                MEDIA_ERR_LOG("failed to move live photo file, ret: %{public}d", ret);
                CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoPath),
                    "failed to delete cache file, errno: %{public}d", errno);
                return E_HAS_FS_ERROR;
            }

            return E_OK;
        }
    }

    if (moveCacheFileInfo.subtype != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
        if (moveCacheFileInfo.isEdited && moveCacheFileInfo.isOriginalImageResource) {
            string destPath = MediaEditUtils::GetEditDataSourcePath(moveCacheFileInfo.destPath);
            HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
                "MediaLibraryPhotoOperations MoveCacheFile not MOVING_PHOTO destPath %{public}s",
                MLOG_TAG, __FUNCTION__, __LINE__, destPath.c_str());
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
            return MediaFileAccessUtils::MoveFileInEditScene(moveCacheFileInfo.cachePath, destPath);
#else
            return Move(moveCacheFileInfo.cachePath, destPath);
#endif
        }
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
        return MediaFileAccessUtils::MoveFileInEditScene(moveCacheFileInfo.cachePath, moveCacheFileInfo.destPath);
#else
        return Move(moveCacheFileInfo.cachePath, moveCacheFileInfo.destPath);
#endif
    }

    string realPath = MediaFileAccessUtils::GetAssetRealPath(moveCacheFileInfo.destPath);
    if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        string cacheMovingPhotoVideoName;
        MediaValuesBucketUtils::GetString(cmd.GetValueBucket(), CONST_CACHE_MOVING_PHOTO_VIDEO_NAME,
            cacheMovingPhotoVideoName);
        string cacheDir = GetAssetCacheDir();
        string cacheVideoPath = cacheDir + "/" + cacheMovingPhotoVideoName;
        string fileName = MediaFileUtils::GetFileName(moveCacheFileInfo.destPath);

        int64_t coverPosition = 0;
        int32_t ret = MovingPhotoFileUtils::GetLivePhotoCoverPosition(cacheVideoPath, realPath, coverPosition);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
            "Failed to get cover position from extra data, ret:%{public}d", ret);

        string livePhotoPath;
        ret = MovingPhotoFileUtils::ConvertToLivePhoto(moveCacheFileInfo.cachePath, cacheVideoPath,
            "", coverPosition, livePhotoPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR,
            "Failed to convert to livePhoto, ret:%{public}d", ret);
        ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, moveCacheFileInfo.destPath);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("failed to move live photo file, ret: %{public}d", ret);
            CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoPath),
                "failed to delete cache file, errno: %{public}d", errno);
            return E_HAS_FS_ERROR;
        }

        return E_OK;
    }

    // write moving photo
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CheckMovingPhotoImage(moveCacheFileInfo.cachePath), E_INVALID_MOVING_PHOTO,
        "Failed to check image of moving photo");
    string cacheMovingPhotoVideoName;
    string destVideoPath;
    if (MediaValuesBucketUtils::GetString(cmd.GetValueBucket(), CONST_CACHE_MOVING_PHOTO_VIDEO_NAME,
        cacheMovingPhotoVideoName) && !cacheMovingPhotoVideoName.empty()) {
        string cacheVideoPath = GetAssetCacheDir() + "/" + cacheMovingPhotoVideoName;
        // 合一动态照片的视频不受 10s 限制，但仍需能解析出有效时长，空/损坏文件仍需拒绝
        CHECK_AND_RETURN_RET_LOG(CheckCacheMovingPhotoVideo(cmd.GetValueBucket(), cacheVideoPath),
            E_INVALID_MOVING_PHOTO,
            "Failed to check video of moving photo");
        destVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(moveCacheFileInfo.destPath);
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
        int32_t errCode = MediaFileAccessUtils::MoveFileInEditScene(cacheVideoPath, destVideoPath);
#else
        int32_t errCode = Move(cacheVideoPath, destVideoPath);
#endif
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_FILE_OPER_FAIL,
            "Failed to move moving photo video from %{private}s to %{private}s, errCode: %{public}d",
            cacheVideoPath.c_str(), destVideoPath.c_str(), errCode);
    }
    if (moveCacheFileInfo.isEdited && moveCacheFileInfo.isOriginalImageResource) {
        string destPath = MediaEditUtils::GetEditDataSourcePath(moveCacheFileInfo.destPath);
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
            "MediaLibraryPhotoOperations MoveCacheFile MOVING_PHOTO destPath %{public}s",
            MLOG_TAG, __FUNCTION__, __LINE__, destPath.c_str());
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
        int32_t editMoveRet = MediaFileAccessUtils::MoveFileInEditScene(moveCacheFileInfo.cachePath, destPath);
#else
        int32_t editMoveRet = Move(moveCacheFileInfo.cachePath, destPath);
#endif
        // 编辑场景主文件已存在，extraData 可基于主文件路径创建，与移动编辑源文件的顺序无关
        if (editMoveRet == E_OK && !destVideoPath.empty()) {
            CreateSingleFileMovingPhotoExtraData(cmd, moveCacheFileInfo.destPath, destVideoPath);
        }
        return editMoveRet;
    }
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
    int32_t moveRet = MediaFileAccessUtils::MoveFileInEditScene(moveCacheFileInfo.cachePath,
        moveCacheFileInfo.destPath);
#else
    int32_t moveRet = Move(moveCacheFileInfo.cachePath, moveCacheFileInfo.destPath);
#endif
    // extraData 的路径基于图片的真实路径解析，必须在图片落盘成功后再创建，否则会因文件不存在而透传失效
    if (moveRet == E_OK && !destVideoPath.empty()) {
        CreateSingleFileMovingPhotoExtraData(cmd, moveCacheFileInfo.destPath, destVideoPath);
    }
    return moveRet;
}

bool MediaLibraryPhotoOperations::CheckCacheCmd(MediaLibraryCommand& cmd, int32_t subtype, const string& displayName)
{
    string cacheFileName;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(cmd.GetValueBucket(), CONST_CACHE_FILE_NAME,
        cacheFileName), false, "Failed to get cache file name");
    string cacheMimeType = MimeTypeUtils::GetMimeTypeFromExtension(MediaFileUtils::GetExtensionFromPath(cacheFileName));
    string assetMimeType = MimeTypeUtils::GetMimeTypeFromExtension(MediaFileUtils::GetExtensionFromPath(displayName));

    if (cacheMimeType.compare(assetMimeType) != 0) {
        MEDIA_ERR_LOG("cache mime type %{public}s mismatches the asset %{public}s",
            cacheMimeType.c_str(), assetMimeType.c_str());
        return false;
    }

    int32_t id = 0;
    bool isCreation = !MediaValuesBucketUtils::GetInt(cmd.GetValueBucket(), PhotoColumn::MEDIA_ID, id);
    if (subtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) && isCreation) {
        string movingPhotoVideoName;
        bool containsVideo = MediaValuesBucketUtils::GetString(cmd.GetValueBucket(),
            CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, movingPhotoVideoName);
        CHECK_AND_RETURN_RET_LOG(containsVideo, false, "Failed to get video when creating moving photo");

        string videoExtension = MediaFileUtils::GetExtensionFromPath(movingPhotoVideoName);
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CheckMovingPhotoVideoExtension(videoExtension), false,
            "Failed to check video of moving photo, extension: %{public}s", videoExtension.c_str());
    }
    return true;
}

int32_t MediaLibraryPhotoOperations::ParseMediaAssetEditData(MediaLibraryCommand& cmd, string& editData)
{
    string compatibleFormat;
    string formatVersion;
    string data;
    const ValuesBucket& values = cmd.GetValueBucket();
    bool containsCompatibleFormat =
        MediaValuesBucketUtils::GetString(values, CONST_COMPATIBLE_FORMAT, compatibleFormat);
    bool containsFormatVersion = MediaValuesBucketUtils::GetString(values, CONST_FORMAT_VERSION, formatVersion);
    bool containsData = MediaValuesBucketUtils::GetString(values, CONST_EDIT_DATA, data);
    bool notContainsEditData = !containsCompatibleFormat && !containsFormatVersion && !containsData;
    bool containsEditData = containsCompatibleFormat && containsFormatVersion && containsData;
    if (!containsEditData && !notContainsEditData) {
        MEDIA_ERR_LOG(
            "Failed to parse edit data, compatibleFormat: %{public}s, formatVersion: %{public}s, data: %{public}s",
            compatibleFormat.c_str(), formatVersion.c_str(), data.c_str());
        return E_INVALID_VALUES;
    }

    nlohmann::json editDataJson;
    string bundleName = cmd.GetBundleName();
    editDataJson[CONST_COMPATIBLE_FORMAT] = compatibleFormat.empty() ? bundleName : compatibleFormat;
    editDataJson[CONST_FORMAT_VERSION] = formatVersion;
    editDataJson[CONST_EDIT_DATA] = data;
    editDataJson[CONST_APP_ID] = bundleName;
    editData = editDataJson.dump();
    return E_OK;
}

void MediaLibraryPhotoOperations::ParseCloudEnhancementEditData(string& editData)
{
    CHECK_AND_RETURN_LOG(nlohmann::json::accept(editData),
        "Failed to verify the editData format, editData is: %{private}s", editData.c_str());
    string editDataJsonStr;
    nlohmann::json jsonObject = nlohmann::json::parse(editData);
    if (jsonObject.contains(CONST_EDIT_DATA) && jsonObject[CONST_EDIT_DATA].is_string()) {
        editDataJsonStr = jsonObject[CONST_EDIT_DATA];
        nlohmann::json editDataJson = nlohmann::json::parse(editDataJsonStr, nullptr, false);
        if (editDataJson.is_discarded()) {
            MEDIA_INFO_LOG("editDataJson parse failed");
            return;
        }
        string editDataStr = editDataJson.dump();
        editData = editDataStr;
    }
}

static bool ConvertPhotoPathToThumbnailDirPath(std::string& path)
{
    const std::string photoRelativePath = MediaPathUtils::GetDir(MediaPathType::CLOUD_PHOTO, AdaptAccount::YES);
    const std::string thumbRelativePath = MediaPathUtils::GetDir(MediaPathType::LOCAL_THUMB_PHOTO, AdaptAccount::YES);
    size_t pos = path.find(photoRelativePath);
    CHECK_AND_RETURN_RET_LOG(pos != string::npos, false, "source file invalid! path is %{public}s", path.c_str());
    path.replace(pos, photoRelativePath.length(), thumbRelativePath);
    return true;
}

static bool GetThumbnailAndAttachmentSizes(const string &photoPath, const string &photoId,
    uint64_t &photoThumbnailSize, uint64_t &editDataSize, uint64_t &attachmentSize)
{
    string thumbnailDir {photoPath};
    CHECK_AND_RETURN_RET_LOG(ConvertPhotoPathToThumbnailDirPath(thumbnailDir), false,
        "Failed to get thumbnail dir path from photo path! file id: %{public}s", photoId.c_str());
    photoThumbnailSize = GetFolderSize(thumbnailDir);

    string editDataDir;
    if (MediaLibraryPhotoOperations::ConvertPhotoCloudPathToLocalData(photoPath, editDataDir) != E_OK) {
        MEDIA_ERR_LOG("Failed to Convert cloue path: %{public}s to local path", photoPath.c_str());
        return false;
    }
    MediaLibraryRdbStore::StatEditAndAttachmentSize(editDataDir, editDataSize, attachmentSize);
    return true;
}

static int32_t StoreThumbnailAndAttachmentSizes(const string &photoId, uint64_t photoThumbnailSize,
    uint64_t editDataSize, uint64_t attachmentSize, EditAndAttachmentUpdateType updateType)
{
    string updatePhotoExtSql = "INSERT INTO " + PhotoExtColumn::PHOTOS_EXT_TABLE + " (" +
        PhotoExtColumn::PHOTO_ID + ", " +
        PhotoExtColumn::THUMBNAIL_SIZE + ", " +
        PhotoExtColumn::EDITDATA_SIZE + ") VALUES (?, ?, ?)" +
        " ON CONFLICT(" + PhotoExtColumn::PHOTO_ID + ") DO UPDATE SET " +
        PhotoExtColumn::THUMBNAIL_SIZE + " = excluded." + PhotoExtColumn::THUMBNAIL_SIZE + ", " +
        PhotoExtColumn::EDITDATA_SIZE + " = excluded." + PhotoExtColumn::EDITDATA_SIZE;
    string updatePhotoSql = "UPDATE " + PhotoColumn::PHOTOS_TABLE +
        " SET " + PhotoColumn::ATTACHMENT_SIZE + " = ?" +
        " WHERE " + MediaColumn::MEDIA_ID + " = ? ;";

    vector<NativeRdb::ValueObject> editDataBindArgs = {
        NativeRdb::ValueObject(photoId),
        NativeRdb::ValueObject(to_string(photoThumbnailSize)),
        NativeRdb::ValueObject(to_string(editDataSize))
    };
    vector<NativeRdb::ValueObject> attachmentBindArgs = {
        NativeRdb::ValueObject(to_string(attachmentSize)),
        NativeRdb::ValueObject(photoId)
    };

    std::shared_ptr<TransactionOperations> trans = std::make_shared<TransactionOperations>(__func__);
    std::function<int(void)> updateFunc = [&]() -> int32_t {
        int32_t ret = trans->ExecuteSql(updatePhotoExtSql, editDataBindArgs);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_DB_FAIL,
            "Update editdata_size failed, photoId:%{public}s", photoId.c_str());
        CHECK_AND_RETURN_RET(updateType != EditAndAttachmentUpdateType::EDIT_ONLY, E_OK);
        ret = trans->ExecuteSql(updatePhotoSql, attachmentBindArgs);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_DB_FAIL,
            "Update attachment_size failed, photoId:%{public}s", photoId.c_str());
        return E_OK;
    };
    return trans->RetryTrans(updateFunc);
}

void MediaLibraryPhotoOperations::StoreThumbnailAndEditSize(const string& photoId, const string& photoPath,
    EditAndAttachmentUpdateType updateType)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "RdbStore is nullptr!");

    uint64_t editDataSize = 0;
    uint64_t attachmentSize = 0;
    uint64_t photoThumbnailSize = 0;
    CHECK_AND_RETURN_LOG(GetThumbnailAndAttachmentSizes(photoPath, photoId,
        photoThumbnailSize, editDataSize, attachmentSize), "Failed to calculate sizes");

    int32_t errCode = StoreThumbnailAndAttachmentSizes(photoId,
        photoThumbnailSize, editDataSize, attachmentSize, updateType);
    CHECK_AND_RETURN_LOG(errCode == E_OK,
        "StoreThumbnailAndEditSize trans failed, photoId:%{public}s, ret:%{public}d", photoId.c_str(), errCode);

    MEDIA_INFO_LOG("Successfully stored thumbnail size: %{public}" PRIu64, photoThumbnailSize);
    MEDIA_INFO_LOG("Edit data size: %{public}" PRIu64, editDataSize);
    MEDIA_INFO_LOG("Attachment size: %{public}" PRIu64, attachmentSize);
    MEDIA_INFO_LOG("For photo ID: %{public}s", photoId.c_str());
}

bool MediaLibraryPhotoOperations::IsSetEffectMode(MediaLibraryCommand &cmd)
{
    int32_t effectMode;
    return MediaValuesBucketUtils::GetInt(cmd.GetValueBucket(), PhotoColumn::MOVING_PHOTO_EFFECT_MODE, effectMode);
}

bool MediaLibraryPhotoOperations::IsContainsData(MediaLibraryCommand &cmd)
{
    string compatibleFormat;
    string formatVersion;
    string data;
    const ValuesBucket& values = cmd.GetValueBucket();
    bool containsCompatibleFormat = MediaValuesBucketUtils::GetString(values, CONST_COMPATIBLE_FORMAT,
        compatibleFormat);
    bool containsFormatVersion = MediaValuesBucketUtils::GetString(values, CONST_FORMAT_VERSION, formatVersion);
    bool containsData = MediaValuesBucketUtils::GetString(values, CONST_EDIT_DATA, data);
    return containsCompatibleFormat && containsFormatVersion && containsData;
}

bool MediaLibraryPhotoOperations::IsCameraEditData(MediaLibraryCommand &cmd)
{
    string compatibleFormat;
    string formatVersion;
    string data;
    const ValuesBucket& values = cmd.GetValueBucket();
    bool containsCompatibleFormat = MediaValuesBucketUtils::GetString(values, CONST_COMPATIBLE_FORMAT,
        compatibleFormat);
    bool containsFormatVersion = MediaValuesBucketUtils::GetString(values, CONST_FORMAT_VERSION, formatVersion);
    bool containsData = MediaValuesBucketUtils::GetString(values, CONST_EDIT_DATA, data);
    bool isCameraEditDataMode = false;
    if (OHOS::system::GetParameter(DEBUG_CAMERA_EDIT_DATA, DEFAULT_CAMERA_EDIT_DATA_VALUE) ==
        DEFAULT_CAMERA_EDIT_DATA_VALUE) {
        string bundleName = cmd.GetBundleName();
        isCameraEditDataMode = count(CAMERA_BUNDLE_NAMES.begin(), CAMERA_BUNDLE_NAMES.end(), bundleName) > 0;
    } else {
        MediaValuesBucketUtils::GetBool(values, CONST_IS_CAMERA_EDIT_DATA, isCameraEditDataMode);
    }
    MEDIA_INFO_LOG("IsCameraEditData: %{public}d", isCameraEditDataMode);
    return containsCompatibleFormat && containsFormatVersion && containsData && isCameraEditDataMode;
}

int32_t MediaLibraryPhotoOperations::ReadEditdataFromFile(const std::string &editDataPath, std::string &editData)
{
    string editDataStr;
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::ReadStrFromFileWithExtRetry(editDataPath, editDataStr), E_HAS_FS_ERROR,
        "Can not read editdata from %{private}s", editDataPath.c_str());
    if (!nlohmann::json::accept(editDataStr)) {
        MEDIA_WARN_LOG("Failed to verify the editData format, editData is: %{private}s", editDataStr.c_str());
        editData = editDataStr;
        return E_OK;
    }
    nlohmann::json editdataJson = nlohmann::json::parse(editDataStr);
    if (editdataJson.contains(CONST_EDIT_DATA) && editdataJson[CONST_EDIT_DATA].is_string()) {
        editData = editdataJson[CONST_EDIT_DATA];
    } else {
        editData = editDataStr;
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SaveEditDataCamera(MediaLibraryCommand &cmd, const std::string &assetPath,
    std::string &editData)
{
    string editDataStr;
    string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!editDataCameraPath.empty(), E_INVALID_VALUES, "Failed to get edit data path");
    if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateFile(editDataCameraPath), E_HAS_FS_ERROR,
            "Failed to create file %{private}s", editDataCameraPath.c_str());
    }
    int ret = ParseMediaAssetEditData(cmd, editDataStr);
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::WriteStrToFile(editDataCameraPath, editDataStr), E_HAS_FS_ERROR,
        "Failed to write editdata:%{private}s", editDataCameraPath.c_str());
    const ValuesBucket& values = cmd.GetValueBucket();
    MediaValuesBucketUtils::GetString(values, CONST_EDIT_DATA, editData);
    MEDIA_DEBUG_LOG("SaveEditDataCamera yuv, editDataStr: %{public}s.", editDataStr.c_str());
    return ret;
}

int32_t MediaLibraryPhotoOperations::SaveSourceAndEditData(
    const shared_ptr<FileAsset>& fileAsset, const string& editData)
{
    CHECK_AND_RETURN_RET_LOG(!editData.empty(), E_INVALID_VALUES, "editData is empty");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_INVALID_VALUES, "Failed to get asset path");
    string editDataPath = MediaEditUtils::GetEditDataPath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!editDataPath.empty(), E_INVALID_VALUES, "Failed to get edit data path");
    string tmpPath = assetPath;
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
    tmpPath = MediaFileAccessUtils::GetAssetRealPath(assetPath);
#endif
    if (fileAsset->GetPhotoEditTime() == 0) { // the asset has not been edited before
        string editDataDirPath = MediaEditUtils::GetEditDataDirForCloud(assetPath);
        CHECK_AND_RETURN_RET_LOG(!editDataDirPath.empty(), E_INVALID_URI, "Failed to get edit dir path");
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(editDataDirPath), E_HAS_FS_ERROR,
            "Failed to create dir %{private}s", editDataDirPath.c_str());

        string sourcePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
        CHECK_AND_RETURN_RET_LOG(!sourcePath.empty(), E_INVALID_URI, "Failed to get source path");
        if (!MediaPureFileUtils::IsFileExists(sourcePath)) {
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
            CHECK_AND_RETURN_RET_LOG(MediaFileAccessUtils::MoveFileInEditScene(tmpPath, sourcePath) == E_SUCCESS,
                E_HAS_FS_ERROR, "Move file failed, srcPath:%{private}s, newPath:%{private}s",
                assetPath.c_str(), sourcePath.c_str());
#endif
        }

        if (!MediaPureFileUtils::IsFileExists(editDataPath)) {
            CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateFile(editDataPath), E_HAS_FS_ERROR,
                "Failed to create file %{private}s", editDataPath.c_str());
        }
    }

    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(editDataPath), E_OK,
        "Failed to find editdata:%{private}s", editDataPath.c_str());
    if (!tmpPath.empty()) {
        MEDIA_INFO_LOG("NEW Edit lake assets need delete invalid thumbnails");
        ThumbnailService::GetInstance()->HasInvalidateThumbnail(to_string(fileAsset->GetId()),
            PhotoColumn::PHOTOS_TABLE);
    }
    std::string imageId = fileAsset->GetPhotoId();
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    if (pictureManagerThread != nullptr) {
        pictureManagerThread->DeleteDataWithImageId(imageId, PictureType::HIGH_QUALITY_PICTURE);
        pictureManagerThread->DeleteDataWithImageId(imageId, PictureType::LOW_QUALITY_PICTURE);
    }
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::WriteStrToFile(editDataPath, editData), E_HAS_FS_ERROR,
        "Failed to write editdata:%{private}s", editDataPath.c_str());

    return E_OK;
}

std::shared_ptr<FileAsset> MediaLibraryPhotoOperations::GetFileAsset(MediaLibraryCommand& cmd)
{
    const ValuesBucket& values = cmd.GetValueBucket();
    int32_t id = 0;
    MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, id);
    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::MEDIA_TIME_PENDING, PhotoColumn::MEDIA_DATE_TRASHED,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(id), OperationObject::FILESYSTEM_PHOTO, columns);
    return fileAsset;
}

int32_t MediaLibraryPhotoOperations::GetPicture(const int32_t &fileId, std::shared_ptr<Media::Picture> &picture,
    bool isCleanImmediately, std::string &photoId, bool &isHighQualityPicture)
{
    MEDIA_ERR_LOG("Enter GetPicture");
    int32_t ret = GetPhotoIdByFileId(fileId, photoId);
    if (ret != E_OK || photoId.empty()) {
        HILOG_COMM_ERROR("%{public}s:{%{public}s:%{public}d} photoId is emply fileId is: %{public}d",
            MLOG_TAG, __FUNCTION__, __LINE__, fileId);
        return E_FILE_EXIST;
    }

    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} photoId: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, photoId.c_str());
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    bool isTakeEffect = false;
    CHECK_AND_EXECUTE(pictureManagerThread == nullptr,
        picture = pictureManagerThread->GetDataWithImageId(photoId,
        isHighQualityPicture, isTakeEffect, isCleanImmediately));
    CHECK_AND_RETURN_RET_LOG(picture != nullptr, E_FILE_EXIST, "picture is not exists!");
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "photoId: %{public}s, picture use: %{public}d, picture point to addr: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__,
        photoId.c_str(), static_cast<int32_t>(picture.use_count()),
        std::to_string(reinterpret_cast<long long>(picture.get())).c_str());
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::GetTakeEffect(std::shared_ptr<Media::Picture> &picture, std::string &photoId)
{
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    bool isHighQualityPicture = false;
    bool isTakeEffect = false;
    if (pictureManagerThread != nullptr) {
        picture = pictureManagerThread->GetDataWithImageId(photoId, isHighQualityPicture,
            isTakeEffect, false);
    }
    CHECK_AND_RETURN_RET_LOG(picture != nullptr, E_FILE_EXIST, "picture is not exists!");
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} get takeEffect: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__, isTakeEffect);
    if (isTakeEffect) {
        return E_ERR;
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::FinishRequestPicture(MediaLibraryCommand &cmd)
{
    const ValuesBucket& values = cmd.GetValueBucket();
    int32_t fileId = 0;
    MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, fileId);

    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));
    vector<string> columns = { PhotoColumn::PHOTO_ID };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet->GoToFirstRow() == NativeRdb::E_OK, E_FILE_EXIST, "result set is empty");

    string photoId = GetStringVal(PhotoColumn::PHOTO_ID, resultSet);
    resultSet->Close();
    CHECK_AND_RETURN_RET_LOG(!photoId.empty(), E_FILE_EXIST, "photoId is emply fileId is: %{public}d", fileId);

    MEDIA_INFO_LOG("photoId: %{public}s", photoId.c_str());
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    CHECK_AND_EXECUTE(pictureManagerThread == nullptr, pictureManagerThread->FinishAccessingPicture(photoId));
    MediaLibraryObjectUtils::ClearBufferFdMap(fileId);
    return E_OK;
}

int64_t MediaLibraryPhotoOperations::CloneSingleAsset(MediaLibraryCommand &cmd)
{
    const ValuesBucket& values = cmd.GetValueBucket();
    int fileId = -1;
    ValueObject valueObject;
    CHECK_AND_RETURN_RET_LOG(values.GetObject(MediaColumn::MEDIA_ID, valueObject), fileId,
        "Failed to get media id from values bucket.");
    valueObject.GetInt(fileId);
    string title;
    MediaValuesBucketUtils::GetString(values, MediaColumn::MEDIA_TITLE, title);
    return MediaLibraryAlbumFusionUtils::CloneSingleAsset(static_cast<int64_t>(fileId), title);
}

bool MediaLibraryPhotoOperations::AddFiltersForPipeline(MediaLibraryCommand& cmd)
{
    const ValuesBucket& values = cmd.GetValueBucket();
    int32_t fileId = 0;
    MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, fileId);

    CameraPipelineType type = CameraPipelineType::UNDEFINED;
    auto pipeline = MultistagesCameraCaptureManager::GetInstance().GetPipelineByFileId(fileId, type);
    CHECK_AND_RETURN_RET_LOG(pipeline != nullptr, false, "failed to AddFiltersForPipeline.");

    std::string bundleName = cmd.GetBundleName();
    pipeline->SaveEditDataCamera(cmd, bundleName);
    return true;
}

int32_t MediaLibraryPhotoOperations::AddFilters(MediaLibraryCommand& cmd)
{
    // moving photo video save and add filters
    const ValuesBucket& values = cmd.GetValueBucket();
    int32_t videoType = ORIGIN_VIDEO;
    MediaValuesBucketUtils::GetInt(values, CONST_VIDEO_TYPE_KEYWORD, videoType);
    string videoSaveFinishedUri;
    if (MediaValuesBucketUtils::GetString(values, CONST_NOTIFY_VIDEO_SAVE_FINISHED, videoSaveFinishedUri)) {
        int32_t id = -1;
        CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, id),
            E_INVALID_VALUES, "Failed to get fileId");
        vector<string> columns = { videoSaveFinishedUri };

        vector<string> fileAssetColumns = {PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH,
            PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::PHOTO_ID,
            PhotoColumn::STAGE_VIDEO_TASK_STATUS };
        shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
            PhotoColumn::MEDIA_ID, to_string(id), OperationObject::FILESYSTEM_PHOTO, fileAssetColumns);
        CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES,
            "Failed to GetFileAssetFromDb, fileId = %{public}d", id);
        int32_t errCode = AddFiltersToVideoExecute(fileAsset->GetFilePath(), true, true, "", id);
        if (fileAsset->GetStageVideoTaskStatus() == static_cast<int32_t>(StageVideoTaskStatus::NEED_TO_STAGE)) {
            MultiStagesMovingPhotoCaptureManager::SaveMovingPhotoVideoFinished(id);
        }
        return errCode;
    }

    if (IsCameraEditData(cmd)) {
        if (AddFiltersForPipeline(cmd)) {
            MEDIA_INFO_LOG("convert to pipeline, success.");
            return E_OK;
        }
        MEDIA_WARN_LOG("no need convert to pipeline.");
        shared_ptr<FileAsset> fileAsset = GetFileAsset(cmd);
        // 不允许失败
        SaveCameraPhotoWithFilters(cmd, fileAsset);
        return E_OK;
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ForceSavePicture(MediaLibraryCommand& cmd)
{
    MEDIA_DEBUG_LOG("ForceSavePicture");
    int fileType = std::atoi(cmd.GetQuerySetParam(CONST_IMAGE_FILE_TYPE).c_str());
    int fileId = std::atoi(cmd.GetQuerySetParam(PhotoColumn::MEDIA_ID).c_str());
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));
    vector<string> columns = { PhotoColumn::PHOTO_IS_TEMP };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK,
        E_ERR, "result set is empty");
    if (GetInt32Val(PhotoColumn::PHOTO_IS_TEMP, resultSet) == 0) {
        resultSet->Close();
        return E_OK;
    }
    resultSet->Close();
    string uri = cmd.GetQuerySetParam("uri");
    std::shared_ptr<Media::Picture> resultPicture = nullptr;

    PhotoExtInfo photoExtInfo = {"", MIME_TYPE_JPEG, "", "", nullptr};
    string photoId;
    int32_t getPicRet = GetPicture(fileId, photoExtInfo.picture, false, photoId, photoExtInfo.isHighQualityPicture);
    SavePicture(fileType, fileId, getPicRet, photoExtInfo, resultPicture);
    string path = MediaFileUri::GetPathFromUri(uri, true);
    MediaLibraryAssetOperations::ScanFileWithoutAlbumUpdate(path, false, false, true, fileId, resultPicture);
    return E_OK;
}

void UpdateQualityAndDirty(const int32_t &fileId, bool isHighQualityPicture, shared_ptr<FileAsset> &fileAsset)
{
    if (isHighQualityPicture) {
        RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
        predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
        ValuesBucket values;
        values.Put(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
        values.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
        int32_t updatedRows = MediaLibraryRdbStore::UpdateWithDateTime(values, predicates);
        CHECK_AND_PRINT_LOG(updatedRows >= 0, "update photo quality fail.");
        MultistagesCaptureNotify::NotifyOnProcess(fileAsset, MultistagesCaptureNotifyType::ON_PROCESS_IMAGE_DONE);
    }
}

int32_t MediaLibraryPhotoOperations::CheckSavePicture(const int32_t getPicRet, PhotoExtInfo &photoExtInfo,
    shared_ptr<FileAsset> &fileAsset, string &assetPath, const int32_t &fileId)
{
    CHECK_AND_RETURN_RET_LOG(CheckAndReport(getPicRet == E_OK && photoExtInfo.picture != nullptr,
        fileId, CaptureFaultType::ASSET_FILE_CHECK_ERROR, "Failed get picture"),
        E_FILE_EXIST, "Failed get picture");
    fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, to_string(fileId),
        OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    CHECK_AND_RETURN_RET_LOG(CheckAndReport(fileAsset != nullptr,
        fileId, CaptureFaultType::ASSET_FILE_CHECK_ERROR, "fileAsset is nullptr"),
        E_INVALID_VALUES, "fileAsset is nullptr");
    assetPath = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(CheckAndReport(!assetPath.empty(),
        fileId, CaptureFaultType::ASSET_FILE_CHECK_ERROR, "Failed to get asset path"),
        E_INVALID_VALUES, "Failed to get asset path");
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SavePicture(const int32_t &fileType, const int32_t &fileId,
    const int32_t getPicRet, PhotoExtInfo &photoExtInfo, std::shared_ptr<Media::Picture> &resultPicture)
{
    std::string photoId;
    GetPhotoIdByFileId(fileId, photoId);
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::SAVE_PICTURE);
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} savePicture fileType is: %{public}d, fileId is: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__, fileType, fileId);
    shared_ptr<FileAsset> fileAsset;
    string assetPath;
    int32_t ret = CheckSavePicture(getPicRet, photoExtInfo, fileAsset, assetPath, fileId);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::GET_FILE_ASSET);
    string editData = "";
    string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(assetPath);
    bool existEditData = (ReadEditdataFromFile(editDataCameraPath, editData) == E_OK);
    if (existEditData) {
        FileUtils::DealPicture(photoExtInfo.format, MediaEditUtils::GetEditDataSourcePath(assetPath),
            photoExtInfo.picture, photoExtInfo.isHighQualityPicture);
    } else {
        FileUtils::DealPicture(photoExtInfo.format, assetPath, photoExtInfo.picture, photoExtInfo.isHighQualityPicture);
    }
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::DEAL_PICTURE);
    std::shared_ptr<Media::Picture> picture;
    bool isHighQualityPicture = false;
    if (existEditData && GetPicture(fileId, picture, false, photoId, isHighQualityPicture) == E_OK &&
        GetTakeEffect(picture, photoId) == E_OK) {
        EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataCameraPath)};
        int32_t ret = MediaChangeEffect::TakeEffectForPicture(picture, operation);
        MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::TAKE_EFFECT);
        FileUtils::DealPicture(photoExtInfo.format, assetPath, picture, isHighQualityPicture);
        MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::SAVE_EFFECT);
    }
    isHighQualityPicture = (picture == nullptr) ? photoExtInfo.isHighQualityPicture : isHighQualityPicture;
    UpdateQualityAndDirty(fileId, isHighQualityPicture, fileAsset);
    MultiStagesCaptureDfxSaveCameraPhoto::GetInstance().AddSaveTime(photoId, AddSaveTimeStat::UPDATE_DB);
    resultPicture = (picture == nullptr) ? photoExtInfo.picture : picture;
    photoId = (picture == nullptr) ? photoExtInfo.photoId : photoId;
    auto pictureManagerThread = PictureManagerThread::GetInstance();
    if (pictureManagerThread != nullptr) {
        pictureManagerThread->FinishAccessingPicture(photoId);
        pictureManagerThread->DeleteDataWithImageId(lastPhotoId_, LOW_QUALITY_PICTURE);
        auto pixelMap = resultPicture->GetMainPixel();
        if (pixelMap != nullptr) {
            int32_t height = pixelMap->GetHeight();
            int32_t width = pixelMap->GetWidth();
            if (height >= HIGH_PIXEL_SIDE && width >= HIGH_PIXEL_SIDE) {
                pictureManagerThread->DeleteDataWithImageId(photoId, LOW_QUALITY_PICTURE);
                pictureManagerThread->SetLast200mImageId("default");
            }
        }
    }
    lastPhotoId_ = photoId;
    MultistagesCaptureNotify::NotifyLowQualityMemoryCount();

    size_t size = -1;    // 删除已经存在的异常后缀的图片
    MediaFileUtils::GetFileSize(photoExtInfo.oldFilePath, size);
    bool cond = (photoExtInfo.oldFilePath != "" && size > 0);
    CHECK_AND_EXECUTE(!cond, DeleteAbnormalFile(assetPath, fileId, photoExtInfo.oldFilePath));
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::AddFiltersExecute(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, const string& cachePath)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    int32_t fileId = fileAsset->GetId();
    string assetPath = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_INVALID_VALUES, "Failed to get asset path");
    string editDataDirPath = MediaEditUtils::GetEditDataDirForCloud(assetPath);
    CHECK_AND_RETURN_RET_LOG(!editDataDirPath.empty(), E_INVALID_URI, "Can not get editdara dir path");
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(editDataDirPath), E_HAS_FS_ERROR,
        "Can not create dir %{private}s", editDataDirPath.c_str());
    string sourcePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!sourcePath.empty(), E_INVALID_URI, "Can not get edit source path");
    if (cachePath.empty()) {
        // Photo目录照片复制到.editdata目录的source.jpg
        MediaFileUtils::CopyFileUtil(assetPath, sourcePath);
    } else {
        // cache移动到source.jpg
        int32_t subtype = fileAsset->GetPhotoSubType();
        MoveCacheFile(cmd, MoveCacheFileInfo(subtype, cachePath, sourcePath));
    }
    // 保存editdata_camera文件
    string editData;
    SaveEditDataCamera(cmd, assetPath, editData);
    // 生成水印
    EditdataOperation operation {editData,
        MediaEditUtils::IsCameraEditDataPath(MediaEditUtils::GetEditDataCameraPath(assetPath))};
    int32_t ret = AddFiltersToPhoto(sourcePath, assetPath, operation, "", false);
    if (ret == E_OK) {
        MediaLibraryObjectUtils::ScanFileAsync(assetPath, to_string(fileAsset->GetId()), MediaLibraryApi::API_10);
    }
    std::shared_ptr<Media::Picture> picture;
    std::string photoId;
    bool isHighQualityPicture = false;
    CHECK_AND_RETURN_RET(GetPicture(fileId, picture, true, photoId, isHighQualityPicture) != E_OK, E_OK);
    return ret;
}

int32_t MediaLibraryPhotoOperations::SaveCameraPhotoWithFilters(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset)
{
    MEDIA_INFO_LOG("SaveCameraPhotoWithFilters enter.");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    int32_t fileId = fileAsset->GetId();
    string assetPath = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_INVALID_VALUES, "Failed to get asset path");
    string editDataDirPath = MediaEditUtils::GetEditDataDirForCloud(assetPath);
    CHECK_AND_RETURN_RET_LOG(!editDataDirPath.empty(), E_INVALID_URI, "Can not get editdara dir path");
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(editDataDirPath), E_HAS_FS_ERROR,
        "Can not create dir %{private}s", editDataDirPath.c_str());
    string sourcePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!sourcePath.empty(), E_INVALID_URI, "Can not get edit source path");

    // Photo目录照片复制到.editdata目录的source.jpg
    MediaFileUtils::CopyFileUtil(assetPath, sourcePath);

    // 保存editdata_camera文件
    string editData;
    SaveEditDataCamera(cmd, assetPath, editData);
    // 生成水印
    EditdataOperation operation {editData,
        MediaEditUtils::IsCameraEditDataPath(MediaEditUtils::GetEditDataCameraPath(assetPath))};
    FileUtils::SavePhotoWithFilters(sourcePath, assetPath, operation, "");
    return E_OK;
}

int32_t SaveTempMovingPhotoVideo(const string &assetPath)
{
    string assetTempPath = MediaFileUtils::GetTempMovingPhotoVideoPath(assetPath);
    string assetSavePath = MediaFileUtils::GetMovingPhotoVideoPath(assetPath);
    MEDIA_INFO_LOG("SaveTempMovingPhotoVideo assetTempPath %{public}s", assetTempPath.c_str());
    MEDIA_INFO_LOG("SaveTempMovingPhotoVideo assetSavePath %{public}s", assetSavePath.c_str());
    if (!MediaPureFileUtils::IsFileExists(assetSavePath)) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::ModifyAsset(assetTempPath, assetSavePath) == E_SUCCESS,
            E_HAS_FS_ERROR, "Move video file failed, srcPath:%{private}s, newPath:%{private}s",
            assetTempPath.c_str(), assetSavePath.c_str());
        return E_OK;
    }
    MEDIA_ERR_LOG("File exists, assetSavePath: %{public}s.", assetSavePath.c_str());
    return E_ERR;
}

int32_t MediaLibraryPhotoOperations::CopyVideoFile(const string& assetPath, bool toSource)
{
    string sourceImagePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(assetPath);
    string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourceImagePath);
    if (toSource) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileSafeWithExtRetry(videoPath, sourceVideoPath, false),
            E_HAS_FS_ERROR, "Copy videoPath to sourceVideoPath, path:%{private}s", videoPath.c_str());
    } else {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileSafe(sourceVideoPath, videoPath), E_HAS_FS_ERROR,
            "Copy sourceVideoPath to videoPath, path:%{private}s", sourceVideoPath.c_str());
    }

    if (MediaPureFileUtils::IsFileExists(assetPath)) {
        MediaLibraryObjectUtils::ScanMovingPhotoVideoAsync(assetPath, true);
    }

    return E_OK;
}

static std::string GetAlternateEditDataCameraPath(const std::string& filePath)
{
    string parentPath = MediaEditUtils::GetEditDataDirForCloud(filePath);
    if (parentPath.empty()) {
        return "";
    }
    size_t dotPos = parentPath.find_last_of('.');
    if (dotPos == std::string::npos) {
        return "";
    }
    std::string basePath = parentPath.substr(0, dotPos);
    std::string extension = parentPath.substr(dotPos);
    std::string extLower = extension;
    std::transform(extLower.begin(), extLower.end(), extLower.begin(), ::tolower);

    if (extLower == EXTENSION_JPEG) {
        return basePath + EXTENSION_HEIF + EDITDATA_CAMERA;
    } else if (extLower == EXTENSION_HEIF) {
        return basePath + EXTENSION_JPEG + EDITDATA_CAMERA;
    }
    return "";
}

static std::string GetAlternateAssetPath(const std::string& filePath)
{
    size_t dotPos = filePath.find_last_of('.');
    if (dotPos == std::string::npos) {
        return "";
    }
    std::string basePath = filePath.substr(0, dotPos);
    std::string extension = filePath.substr(dotPos);
    std::string extLower = extension;
    std::transform(extLower.begin(), extLower.end(), extLower.begin(), ::tolower);
 
    if (extLower == EXTENSION_JPEG) {
        return basePath + EXTENSION_HEIF;
    } else if (extLower == EXTENSION_HEIF) {
        return basePath + EXTENSION_JPEG;
    }
    return "";
}

int32_t MediaLibraryPhotoOperations::AddFiltersToVideoExecute(const std::string &assetPath,
    bool isSaveVideo, bool isNeedScan, const std::string &outputVideoPath, int32_t fileId)
{
    std::string newAssetPath = assetPath;
    if (!MediaPureFileUtils::IsFileExists(newAssetPath)) {
        newAssetPath = GetAlternateAssetPath(newAssetPath);
    }
    string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(assetPath);
    if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
        editDataCameraPath = GetAlternateEditDataCameraPath(assetPath);
    }
    if (MediaFileUtils::IsFileExistsWithExtRetry(editDataCameraPath)) {
        string editData;
        CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataCameraPath, editData) == E_OK, E_HAS_FS_ERROR,
            "Failed to read editData, path = %{public}s", editDataCameraPath.c_str());
        bool isFiltersFieldEmpty = false;
        // erase watermark tag and sticker field
        int32_t errCode = VideoCompositionCallbackImpl::EraseWatermarkTagAndStickerField(editData, isFiltersFieldEmpty);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to erase watermark tag and sticker field");
        if (isFiltersFieldEmpty && isSaveVideo) {
            HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MovingPhoto video only supports filter now.",
                MLOG_TAG, __FUNCTION__, __LINE__);
            CHECK_AND_RETURN_RET_LOG(SaveTempMovingPhotoVideo(newAssetPath) == E_OK, E_HAS_FS_ERROR,
                "Failed to save temp movingphoto video, path = %{public}s", newAssetPath.c_str());
            return CopyVideoFile(newAssetPath, true);
        } else if (isFiltersFieldEmpty && !isSaveVideo) {
            return CopyVideoFile(newAssetPath, false);
        }
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
            "AddFiltersToVideoExecute after EraseStickerField, editData = %{public}s",
            MLOG_TAG, __FUNCTION__, __LINE__, editData.c_str());
        CHECK_AND_RETURN_RET_LOG(SaveSourceVideoFile(newAssetPath, true) == E_OK, E_HAS_FS_ERROR,
            "Failed to save source video, path = %{public}s", newAssetPath.c_str());
        VideoCompositionCallbackImpl::AddCompositionTask(newAssetPath, editData, isNeedScan, outputVideoPath, fileId);
    } else {
        int32_t ret = SaveTempMovingPhotoVideo(newAssetPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
            "Failed to save temp video, path = %{private}s", newAssetPath.c_str());

        DefaultScanInfo scanInfo;
        scanInfo.SetIsMovingPhoto(true);
        scanInfo.SetFilePath(newAssetPath);
        scanInfo.SetFileId(fileId);
        ScanConfig config = ScanConfigBuilder()
            .UseCameraShotPreset(ScanQuality::DEFAULT)
            .SetNeedGenerateThumbnail(false)
            .SetDefaultScanInfo(scanInfo)
            .Build();
        MediaLibraryObjectUtils::ScanFileAsync(config);
    }

    return E_OK;
}

int32_t MediaLibraryPhotoOperations::AddFiltersForSourcePicture(std::shared_ptr<Media::Picture> &picture,
    const string& assetPath, const string& editDataCameraSourcePath, const string& mimeType, int32_t fileId)
{
    string editData;
    MediaFileUtils::ReadStrFromFile(editDataCameraSourcePath, editData);
    ParseCloudEnhancementEditData(editData);
    EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataCameraSourcePath)};
    int32_t ret = AddFiltersToPicture(picture, assetPath, operation);
    if (ret != E_OK) {
        return ret;
    }
    FileUtils::DealPicture(mimeType, assetPath, picture, true, false);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::AddFiltersForCloudEnhancementPhoto(int32_t fileId,
    const string& assetPath, const string& editDataCameraSourcePath, const string& mimeType)
{
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_INVALID_VALUES, "Failed to get asset path");
    string editDataDirPath = MediaEditUtils::GetEditDataDirForCloud(assetPath);
    CHECK_AND_RETURN_RET_LOG(!editDataDirPath.empty(), E_INVALID_URI, "Can not get editdata dir path");
    string sourcePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!sourcePath.empty(), E_INVALID_URI, "Can not get edit source path");

    string editData;
    MediaFileUtils::ReadStrFromFile(editDataCameraSourcePath, editData);
    ParseCloudEnhancementEditData(editData);
    EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataCameraSourcePath)};
    return AddFiltersToPhoto(sourcePath, assetPath, operation, "", false);
}

static int32_t UpdateEditData(const int32_t &fileId, const int32_t existEditData)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(rdbStore != nullptr, E_HAS_DB_ERROR);
    MediaLibraryCommand updatePendingCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updatePendingCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket updateValues;
    updateValues.PutLong(PhotoColumn::PHOTO_EDIT_TIME, 0);
    updatePendingCmd.SetValueBucket(updateValues);
    int32_t rowId = 0;
    int32_t result = rdbStore->Update(updatePendingCmd, rowId);
    CHECK_AND_RETURN_RET_LOG(result == NativeRdb::E_OK && rowId > 0, E_HAS_DB_ERROR,
        "Update existEditData failed. Result %{public}d.", result);
    return E_OK;
}

#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
static void UpdateCoverSatisfied(int32_t fileId)
{
    MediaLibraryAnalysisAlbumOperations::UpdatePortraitAlbumCoverSatisfied(fileId);
    MediaLibraryAnalysisAlbumOperations::UpdatePetAlbumCoverSatisfied(fileId);
}
#endif

int32_t MediaLibraryPhotoOperations::SlowMotionMove(int32_t id)
{
    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::MEDIA_TIME_PENDING, PhotoColumn::MEDIA_DATE_TRASHED,
        PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_OWNER_ALBUM_ID,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, MediaColumn::MEDIA_TYPE };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(id), OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES,
        "Failed to getmapmanagerthread:: FileAsset, fileId=%{public}d", id);
    string path = fileAsset->GetFilePath();
    auto editPath = MediaEditUtils::GetEditDataDirForCloud(path);
    string cachePath = editPath + "/transcode.mp4";
    MoveCacheFileInfo moveCacheFileInfo(0, cachePath, "", false, false, 0);
    int32_t errCode =  MediaLibraryPhotoOperations::SubmitSlowMotionExecute(fileAsset, moveCacheFileInfo);
    return errCode;
}

int32_t MediaLibraryPhotoOperations::SubmitSlowMotionExecute(const shared_ptr<FileAsset>& fileAsset,
    MoveCacheFileInfo& moveCacheFileInfo)
{
    string editData;
    MEDIA_INFO_LOG("SubmitSlowMotionExecute enter");
    int32_t id = fileAsset->GetId();
    nlohmann::json editDataJson;
    nlohmann::json editJson;
    editJson["canvas"] = "SlowMotion";
    editDataJson[CONST_COMPATIBLE_FORMAT] = "SlowMotion";
    editDataJson[CONST_FORMAT_VERSION] = "SlowMotion";
    editDataJson[CONST_EDIT_DATA] = editJson.dump();
    editDataJson[CONST_APP_ID] = "SlowMotion";
    editData = editDataJson.dump();
    int32_t errCode = SaveSourceAndEditData(fileAsset, editData);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to save source and editData");
    string assetPath = fileAsset->GetFilePath();
    moveCacheFileInfo.destPath = assetPath;
    errCode = MediaFileAccessUtils::MoveFileInEditScene(moveCacheFileInfo.cachePath, moveCacheFileInfo.destPath);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_FILE_OPER_FAIL,
        "Failed to move %{private}s to %{private}s, errCode: %{public}d",
        moveCacheFileInfo.cachePath.c_str(), assetPath.c_str(), errCode);
    errCode = UpdateEditData(id, 1);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to update edit data, fileId:%{public}d", id);
    UpdateAlbumDateModified(fileAsset->GetOwnerAlbumId());
    ResetOcrInfo(id);
        // delete cloud enhacement task
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    vector<string> fileIds;
    fileIds.emplace_back(to_string(fileAsset->GetId()));
    vector<string> photoIds;
    EnhancementManager::GetInstance().CancelTasksInternal(fileIds, photoIds, CloudEnhancementAvailableType::EDIT);
#endif
    ScanFile(assetPath, false, true, true);
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
    UpdateCoverSatisfied(id);
#endif
    string fileIdStr = to_string(fileAsset->GetId());
    AccurateRefresh::AlbumAccurateRefresh albumRefresh;
    albumRefresh.IsCoverContentChange({fileIdStr});
    NotifyFormMap(id, assetPath, false);
    MEDIA_INFO_LOG("SubmitSlowMotionExecute success.");
    return errCode;
}

int32_t MediaLibraryPhotoOperations::SubmitEditCacheExecute(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, const string& cachePath, bool isWriteGpsAdvanced)
{
    string editData;
    int32_t id = fileAsset->GetId();
    int32_t errCode = ParseMediaAssetEditData(cmd, editData);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to parse MediaAssetEditData");
    errCode = SaveSourceAndEditData(fileAsset, editData);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to save source and editData");

    int32_t subtype = fileAsset->GetPhotoSubType();
    bool addMovingPhotoGraffiti = false;
    if (subtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
        fileAsset->GetMovingPhotoEffectMode() == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        errCode = SubmitEditMovingPhotoExecute(cmd, fileAsset, addMovingPhotoGraffiti);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to SubmitEditMovingPhotoExecute");
    }

    errCode = UpdateEditTime(fileAsset, MediaFileUtils::UTCTimeSeconds());
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to update edit time, fileId:%{public}d", id);

    string assetPath = fileAsset->GetFilePath();
    errCode = MoveCacheFile(cmd, MoveCacheFileInfo(subtype, cachePath, assetPath));
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_FILE_OPER_FAIL,
        "Failed to move %{private}s to %{private}s, errCode: %{public}d",
        cachePath.c_str(), assetPath.c_str(), errCode);
    UpdateAlbumDateModified(fileAsset->GetOwnerAlbumId());
    ResetOcrInfo(id);
    if (isWriteGpsAdvanced) {
        MultiStagesPhotoCaptureManager::UpdateLocation(cmd.GetValueBucket(), true, assetPath, id);
    }
    // delete cloud enhacement task
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    vector<string> fileId = { to_string(fileAsset->GetId()) };
    vector<string> photoId;
    EnhancementManager::GetInstance().CancelTasksInternal(fileId, photoId, CloudEnhancementAvailableType::EDIT);
#endif
    ScanFile(assetPath, false, true, true);
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
    UpdateCoverSatisfied(id);
#endif
    if (addMovingPhotoGraffiti) {
        UpdateAndNotifyMovingPhotoAlbum();
    }
    string fileIdStr = to_string(fileAsset->GetId());
    AccurateRefresh::AlbumAccurateRefresh albumRefresh;
    albumRefresh.IsCoverContentChange({fileIdStr});
    NotifyFormMap(id, assetPath, false);
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
    MediaLibraryVisionOperations::EditCommitOperation(cmd);
#endif
    MEDIA_INFO_LOG("SubmitEditCacheExecute success, isWriteGpsAdvanced: %{public}d.", isWriteGpsAdvanced);
    return errCode;
}

int32_t MediaLibraryPhotoOperations::HandleSubmitEditCache(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, bool isWriteGpsAdvanced,
    MoveCacheFileInfo& moveCacheFileInfo, int32_t id)
{
    int32_t errCode = SubmitEditCacheExecute(cmd, fileAsset, moveCacheFileInfo.cachePath,
        isWriteGpsAdvanced);
    if (fileAsset->GetExistCompatibleDuplicate() != 0) {
        MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(fileAsset->GetFilePath(),
            to_string(fileAsset->GetId()), __func__);
    }
    // 编辑提交后资产内容已变化，子弹时间 4D 兜底视频基于编辑前内容生成，需同步清理
    if (fileAsset->GetExistLivePhoto4dCompatibleDuplicate() != 0) {
        MediaLibraryAssetOperations::DeleteLivePhoto4dTranscodeInfo(fileAsset->GetFilePath(),
            fileAsset->GetId(), __func__);
    }
    PhotoEditingRecord::GetInstance()->EndCommitEdit(id);
    return errCode;
}

int32_t MediaLibraryPhotoOperations::SubmitCacheExecute(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, const string& cachePath)
{
    string assetPath;
    int32_t subtype;
    int32_t id;
    bool isEdit;
    int32_t effectMode = fileAsset->GetMovingPhotoEffectMode();

    int32_t checkResult = ValidateAndExtractFileAssetParams(cmd, fileAsset, assetPath, subtype, id, isEdit);
    CHECK_AND_RETURN_RET_LOG(checkResult == E_OK, E_FILE_OPER_FAIL,
        "Failed to ValidateAndExtractFileAssetParams, errCode: %{public}d", checkResult);

    std::string val = cmd.GetQuerySetParam(SET_LOCATION_KEY);
    bool isWriteGpsAdvanced = val == SET_LOCATION_VALUE;

    val = cmd.GetQuerySetParam(IS_ORIGINAL_IMAGE_RESOURCE);
    bool isOriginalImageResource = val == ORIGINAL_IMAGE_RESOURCE;
 
    string editDataSourceImagePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    // 检查source.jpg是否存在，存在就是编辑过，不存在没编辑过
    bool isSourceImageExist = MediaPureFileUtils::IsFileExists(editDataSourceImagePath);
    MEDIA_INFO_LOG("MediaLibraryPhotoOperations SubmitCacheExecute isSourceImageExist %{public}d, \
        isOriginalImageResource %{public}d, isEdit %{public}d", isSourceImageExist, isOriginalImageResource, isEdit);
 
    // addsource type=6 处理,直接move替换原图
    if (isOriginalImageResource) {
        MoveCacheFileInfo moveCacheFileInfo(subtype, cachePath, assetPath, isSourceImageExist, isOriginalImageResource,
            effectMode);
        int32_t errCode = MoveCacheFile(cmd, moveCacheFileInfo);
        return errCode;
    }
    // 原始逻辑
    if (isEdit && !IsCameraEditData(cmd)) {
        // 转正后的资产设置CameraEditData无效
        CHECK_AND_RETURN_RET(PhotoEditingRecord::GetInstance()->StartCommitEdit(id), E_IS_IN_REVERT);
        MoveCacheFileInfo moveCacheFileInfo(0, cachePath, "", isSourceImageExist, isOriginalImageResource,
            effectMode);
        CHECK_AND_RETURN_RET(fileAsset != nullptr, E_INVALID_VALUES);
        return HandleSubmitEditCache(cmd, fileAsset, isWriteGpsAdvanced, moveCacheFileInfo, id);
    } else if (!isEdit && IsCameraEditData(cmd)) {
        // 未转正资产才支持设置水印
        AddFiltersExecute(cmd, fileAsset, cachePath);
    } else {
        MoveCacheFileInfo moveCacheFileInfo(subtype, cachePath, assetPath, isSourceImageExist, isOriginalImageResource,
            effectMode);
        int32_t errCode = MoveCacheFile(cmd, moveCacheFileInfo);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_FILE_OPER_FAIL,
            "Failed to move %{private}s to %{private}s, errCode: %{public}d",
            moveCacheFileInfo.cachePath.c_str(), moveCacheFileInfo.destPath.c_str(), errCode);
    }
    if (isWriteGpsAdvanced) {
        MultiStagesPhotoCaptureManager::UpdateLocation(cmd.GetValueBucket(), true, assetPath, id);
    }
    ScanFile(assetPath, false, true, true);
    MEDIA_INFO_LOG("SubmitCacheExecute success, isWriteGpsAdvanced: %{public}d.", isWriteGpsAdvanced);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ValidateAndExtractFileAssetParams(MediaLibraryCommand& cmd,
    const std::shared_ptr<FileAsset>& fileAsset, string& assetPath, int32_t& subtype, int32_t& id, bool& isEdit)
{
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    
    subtype = fileAsset->GetPhotoSubType();
    CHECK_AND_RETURN_RET_LOG(CheckCacheCmd(cmd, subtype, fileAsset->GetDisplayName()),
        E_INVALID_VALUES, "Failed to check cache cmd");
        
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetDateTrashed() == 0, E_IS_RECYCLED, "FileAsset is in recycle");

    int64_t pending = fileAsset->GetTimePending();
    CHECK_AND_RETURN_RET_LOG(
        pending == 0 || pending == UNCREATE_FILE_TIMEPENDING || pending == UNOPEN_FILE_COMPONENT_TIMEPENDING,
        E_IS_PENDING_ERROR, "FileAsset is in pending: %{public}ld", static_cast<long>(pending));

    assetPath = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_INVALID_VALUES, "Failed to get asset path");

    id = fileAsset->GetId();
    isEdit = (pending == 0);

    return E_OK;
}

int32_t MediaLibraryPhotoOperations::HandleNonEditAddResourceOperation(MediaLibraryCommand& cmd,
    MoveCacheFileInfo& moveCacheFileInfo)
{
    int32_t errCode = MoveCacheFile(cmd, moveCacheFileInfo);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_FILE_OPER_FAIL,
        "Failed to move %{private}s to %{private}s, errCode: %{public}d",
        moveCacheFileInfo.cachePath.c_str(), moveCacheFileInfo.destPath.c_str(), errCode);
    return errCode;
}

int32_t MediaLibraryPhotoOperations::SaveSourceVideoFile(const string& assetPath, const bool& isTemp)
{
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "Moving photo SaveSourceVideoFile begin, assetPath: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, DfxUtils::GetSafePath(assetPath).c_str());

    string sourceImagePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!sourceImagePath.empty(), E_INVALID_PATH, "Can not get source image path");
    string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourceImagePath);
    CHECK_AND_RETURN_RET_LOG(!sourceVideoPath.empty(), E_INVALID_PATH, "Can not get source video path");
    string realPath = MediaFileAccessUtils::GetAssetRealPath(assetPath);
    if (!MediaPureFileUtils::IsFileExists(sourceVideoPath) && MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        int32_t ret = MovingPhotoFileUtils::ConvertToMovingPhoto(
            sourceImagePath, sourceImagePath, sourceVideoPath, "");
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
            "Failed to convert live photo to moving photo, ret:%{public}d", ret);
        return E_OK;
    }

    string videoPath = isTemp ? MediaFileUtils::GetTempMovingPhotoVideoPath(assetPath)
        : MediaFileUtils::GetMovingPhotoVideoPath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!videoPath.empty(), E_INVALID_PATH, "Can not get video path");
    if (!MediaFileUtils::IsFileExistsWithExtRetry(sourceVideoPath)) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::MoveFileWithExtRetry(videoPath, sourceVideoPath),
            E_HAS_FS_ERROR, "Can not move %{private}s to %{private}s",
            videoPath.c_str(), sourceVideoPath.c_str());
    }
    return E_OK;
}

int32_t UpdateEffectModeWhenGraffiti(int32_t fileId)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR,
        "Failed to get rdbStore when updating effect mode of graffiti");

    MediaLibraryCommand updateCmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE);
    updateCmd.GetAbsRdbPredicates()->EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    ValuesBucket updateValues;
    int32_t updatedRows = -1;
    updateValues.PutInt(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, static_cast<int32_t>(MovingPhotoEffectMode::DEFAULT));
    updateValues.PutInt(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    updateValues.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
    updateCmd.SetValueBucket(updateValues);
    AccurateRefresh::AssetAccurateRefresh assetRefresh;
    int32_t errCode = assetRefresh.Update(updateCmd, updatedRows);
    assetRefresh.RefreshAlbum();
    assetRefresh.NotifyForAnalysisInfoChange();
    CHECK_AND_RETURN_RET_LOG(errCode == NativeRdb::E_OK && updatedRows >= 0, E_HAS_DB_ERROR,
        "Failed to update db, errCode:%{public}d, updatedRows:%{public}d", errCode, updatedRows);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SubmitEditMovingPhotoExecute(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, bool& isAddGraffiti)
{
    MEDIA_INFO_LOG("Moving photo SubmitEditMovingPhotoExecute begin, fileId:%{public}d", fileAsset->GetId());
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetFilePath();
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_INVALID_VALUES, "Failed to get asset path");
    int32_t errCode = E_OK;
    if (fileAsset->GetPhotoEditTime() == 0) { // the asset has not been edited before
        // Save video file in the photo direvtory to the .editdata directory
        errCode = SaveSourceVideoFile(assetPath, false);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, E_FILE_OPER_FAIL,
            "Failed to save %{private}s to sourcePath, errCode: %{public}d", assetPath.c_str(), errCode);
    }

    string cacheMovingPhotoVideoName;
    MediaValuesBucketUtils::GetString(cmd.GetValueBucket(), CONST_CACHE_MOVING_PHOTO_VIDEO_NAME,
        cacheMovingPhotoVideoName);
    if (cacheMovingPhotoVideoName.empty()) {
        string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(assetPath);
        CHECK_AND_RETURN_RET_LOG(!videoPath.empty(), E_INVALID_PATH, "Can not get video path");
        if (MediaPureFileUtils::IsFileExists(videoPath)) {
            MEDIA_INFO_LOG("Delete video file in photo directory, file is: %{private}s", videoPath.c_str());
            CHECK_AND_RETURN_RET_LOG(MediaFileUtils::DeleteFile(videoPath), E_HAS_FS_ERROR,
                "Failed to delete video file, path:%{private}s", videoPath.c_str());
        }
        if (fileAsset->GetMovingPhotoEffectMode() != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
            errCode = UpdateMovingPhotoSubtype(fileAsset->GetId(), fileAsset->GetPhotoSubType());
        } else {
            errCode = UpdateEffectModeWhenGraffiti(fileAsset->GetId());
        }
        isAddGraffiti = true;
        MEDIA_INFO_LOG("Moving photo graffiti editing, which becomes a normal photo, fileId:%{public}d",
            fileAsset->GetId());
    }
    return errCode;
}

int32_t MediaLibraryPhotoOperations::GetMovingPhotoCachePath(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, string& imageCachePath, string& videoCachePath)
{
    string imageCacheName;
    string videoCacheName;
    const ValuesBucket& values = cmd.GetValueBucket();
    MediaValuesBucketUtils::GetString(values, CONST_CACHE_FILE_NAME, imageCacheName);
    MediaValuesBucketUtils::GetString(values, CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, videoCacheName);
    CHECK_AND_RETURN_RET_LOG(!imageCacheName.empty() || !videoCacheName.empty(),
        E_INVALID_VALUES, "Failed to check cache file of moving photo");

    string cacheDir = GetAssetCacheDir();
    if (!videoCacheName.empty()) {
        // 合一动态照片的视频不受 10s 限制，但仍需能解析出有效时长
        CHECK_AND_RETURN_RET_LOG(CheckCacheMovingPhotoVideo(values, cacheDir + "/" + videoCacheName),
            E_INVALID_MOVING_PHOTO, "Failed to check cache video of moving photo");
    }

    string assetPath = fileAsset->GetPath();
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_INVALID_PATH, "Failed to get image path of moving photo");
    string assetVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!assetVideoPath.empty(), E_INVALID_PATH, "Failed to get video path of moving photo");

    if (imageCacheName.empty()) {
        imageCacheName = MediaFileUtils::GetTitleFromDisplayName(videoCacheName) + "_image." +
                         MediaFileUtils::GetExtensionFromPath(fileAsset->GetDisplayName());
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileUtil(assetPath, cacheDir + "/" + imageCacheName),
            E_HAS_FS_ERROR, "Failed to copy image to cache");
    }
    if (videoCacheName.empty()) {
        videoCacheName = MediaFileUtils::GetTitleFromDisplayName(imageCacheName) + "_video.mp4";
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CopyFileUtil(assetVideoPath, cacheDir + "/" + videoCacheName),
            E_HAS_FS_ERROR, "Failed to copy video to cache");
    }

    imageCachePath = cacheDir + "/" + imageCacheName;
    videoCachePath = cacheDir + "/" + videoCacheName;
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(imageCachePath), E_NO_SUCH_FILE,
        "imageCachePath: %{private}s does not exist!", imageCachePath.c_str());
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(videoCachePath), E_NO_SUCH_FILE,
        "videoCachePath: %{private}s does not exist!", videoCachePath.c_str());
    return E_OK;
}

static int32_t SaveSourceMovingPhoto(const shared_ptr<FileAsset>& fileAsset,
    const string& assetPath, const string& assetVideoPath, const string& realPath)
{
    string editDataDirPath = MediaEditUtils::GetEditDataDirForCloud(assetPath);
    CHECK_AND_RETURN_RET_LOG(!editDataDirPath.empty(), E_INVALID_URI, "Failed to get edit dir path");
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(editDataDirPath), E_HAS_FS_ERROR,
        "Failed to create dir %{private}s", editDataDirPath.c_str());

    string sourceImagePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!sourceImagePath.empty(), E_INVALID_PATH, "Cannot get source image path");
    string sourceVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(sourceImagePath);
    CHECK_AND_RETURN_RET_LOG(!sourceVideoPath.empty(), E_INVALID_PATH, "Cannot get source video path");

    bool isSourceImageExist = MediaPureFileUtils::IsFileExists(sourceImagePath);
    bool isSourceVideoExist = MediaPureFileUtils::IsFileExists(sourceVideoPath);
    if (isSourceImageExist && isSourceVideoExist) {
        MEDIA_INFO_LOG("Source files already exist, skip saving");
    } else {
        if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
            string targetImagePath = isSourceImageExist ? "" : sourceImagePath;
            string targetVideoPath = isSourceVideoExist ? "" : sourceVideoPath;
            int32_t ret = MovingPhotoFileUtils::ConvertToMovingPhoto(
                realPath, targetImagePath, targetVideoPath, "");
            CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR,
                "Failed to convert livePhoto to moving photo, ret:%{public}d", ret);
        } else {
            if (!isSourceVideoExist) {
                CHECK_AND_RETURN_RET_LOG(MediaFileUtils::ModifyAsset(assetVideoPath, sourceVideoPath) == E_SUCCESS,
                    E_HAS_FS_ERROR, "Move file failed, srcPath:%{private}s, newPath:%{private}s",
                    assetVideoPath.c_str(), sourceVideoPath.c_str());
            }
            if (!isSourceImageExist) {
                CHECK_AND_RETURN_RET_LOG(MediaFileUtils::ModifyAsset(assetPath, sourceImagePath) == E_SUCCESS,
                    E_HAS_FS_ERROR, "Move file failed, srcPath:%{private}s, newPath:%{private}s",
                    assetPath.c_str(), sourceImagePath.c_str());
            }
        }
    }
    return E_OK;
}

static int32_t ProcessLivePhotoConversion(const string& assetPath,
    const string& assetVideoPath, const string& imageCachePath,
    const string& videoCachePath, const string& realPath)
{
    if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        int64_t coverPosition = 0;
        int32_t ret = MovingPhotoFileUtils::GetLivePhotoCoverPosition(videoCachePath, realPath, coverPosition);
        if (ret != E_OK) {
            MEDIA_WARN_LOG("Failed to get cover position, use default 0, ret:%{public}d", ret);
            coverPosition = 0;
        }
        string livePhotoPath;
        ret = MovingPhotoFileUtils::ConvertToLivePhoto(
            imageCachePath, videoCachePath, "", coverPosition, livePhotoPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_HAS_FS_ERROR,
            "Failed to convert to livePhoto, ret:%{public}d", ret);

        ret = MediaFileAccessUtils::MoveFileInEditScene(livePhotoPath, assetPath);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("failed to move live photo file, ret: %{public}d", ret);
            CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(livePhotoPath),
                "failed to delete cache file, errno: %{public}d", errno);
            return E_HAS_FS_ERROR;
        }
    } else {
        CHECK_AND_RETURN_RET_LOG(Move(imageCachePath, assetPath) == E_OK, E_HAS_FS_ERROR, "Failed to move image");
        CHECK_AND_RETURN_RET_LOG(Move(videoCachePath, assetVideoPath) == E_OK, E_HAS_FS_ERROR, "Failed to move video");
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SubmitEffectModeExecute(MediaLibraryCommand& cmd)
{
    // 50617 修复：与 NAPI JSSetEffectMode 的系统应用校验对齐，防止非系统应用经 IPC 越权取动态照片源文件
    CHECK_AND_RETURN_RET_LOG(PermissionUtils::IsSystemApp(), -E_CHECK_SYSTEMAPP_FAIL, "caller is not system app");
    int32_t id = -1;
    int32_t effectMode = -1;
    const ValuesBucket& values = cmd.GetValueBucket();
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, id) && id > 0,
        E_INVALID_VALUES, "Failed to get file id");
    CHECK_AND_RETURN_RET_LOG(
        MediaValuesBucketUtils::GetInt(values, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, effectMode) &&
        MediaFileUtils::CheckMovingPhotoEffectMode(effectMode), E_INVALID_VALUES,
        "Failed to check effect mode: %{public}d", effectMode);
    vector<string> columns = { PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME, PhotoColumn::PHOTO_SUBTYPE,
        PhotoColumn::MEDIA_TIME_PENDING, PhotoColumn::MEDIA_DATE_TRASHED, PhotoColumn::PHOTO_EDIT_TIME,
        PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_IS_SHARED, PhotoColumn::LOCAL_ENHANCEMENT_ABILITY,
        PhotoColumn::LOCAL_ENHANCEMENT_STATUS };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, to_string(id),
        OperationObject::FILESYSTEM_PHOTO, columns);
    int32_t errCode = CheckFileAssetStatus(fileAsset, true);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to check status of fileAsset, id: %{public}d", id);
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        E_INVALID_VALUES, "This operation is not supported for assets in shared albums");

    string imageCachePath;
    string videoCachePath;
    errCode = GetMovingPhotoCachePath(cmd, fileAsset, imageCachePath, videoCachePath);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to get cache file path of moving photo");

    string assetPath = fileAsset->GetPath();
    string assetVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(assetPath);
    string realPath = MediaFileAccessUtils::GetAssetRealPath(assetPath);
    if (fileAsset->GetPhotoEditTime() == 0) {
        errCode = SaveSourceMovingPhoto(fileAsset, assetPath, assetVideoPath, realPath);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to save source moving photo");
    }

    if (MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        errCode = ProcessLivePhotoConversion(assetPath, assetVideoPath, imageCachePath, videoCachePath, realPath);
        CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to processlive photo conversion");
        ThumbnailService::GetInstance()->HasInvalidateThumbnail(to_string(id), PhotoColumn::PHOTOS_TABLE);
        if (MediaFileUtils::IsLivePhoto4dEffect(static_cast<int32_t>(fileAsset->GetLivePhoto4dStatus()))) {
            int32_t ret = MediaLibraryPhotoOperations::SetExtraDataVersion(id,
                static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_8));
        }
    } else {
        CHECK_AND_RETURN_RET_LOG(Move(imageCachePath, assetPath) == E_OK, E_HAS_FS_ERROR, "Failed to move image");
        CHECK_AND_RETURN_RET_LOG(Move(videoCachePath, assetVideoPath) == E_OK, E_HAS_FS_ERROR, "Failed to move video");
    }
    CHECK_AND_RETURN_RET_LOG(UpdateEffectMode(fileAsset, effectMode) == E_OK, errCode, "Failed to update effect mode");
    ScanFile(assetPath, true, true, true);
    MEDIA_INFO_LOG("SubmitEffectModeExecute success.");
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SubmitCache(MediaLibraryCommand& cmd)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::SubmitCache");

    if (IsSetEffectMode(cmd)) {
        return SubmitEffectModeExecute(cmd);
    }

    const ValuesBucket& values = cmd.GetValueBucket();
    string fileName;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, CONST_CACHE_FILE_NAME, fileName),
        E_INVALID_VALUES, "Failed to get fileName");
    string cacheDir = GetAssetCacheDir();
    string cachePath = cacheDir + "/" + fileName;
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(cachePath), E_NO_SUCH_FILE,
        "cachePath: %{private}s does not exist!", cachePath.c_str());
    string movingPhotoVideoName;
    if (MediaValuesBucketUtils::GetString(values, CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, movingPhotoVideoName)) {
        CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(cacheDir + "/" + movingPhotoVideoName),
            E_NO_SUCH_FILE, "cahce moving video path: %{private}s does not exist!", cachePath.c_str());
    }

    int32_t id = 0;
    if (!MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, id)) {
        string displayName;
        CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, PhotoColumn::MEDIA_NAME, displayName),
            E_INVALID_VALUES, "Failed to get displayName");
        CHECK_AND_RETURN_RET_LOG(
            MediaFileUtils::GetExtensionFromPath(displayName) == MediaFileUtils::GetExtensionFromPath(fileName),
            E_INVALID_VALUES, "displayName mismatches extension of cache file name");
        ValuesBucket reservedValues = values;
        id = CreateV10(cmd);
        CHECK_AND_RETURN_RET_LOG(id > 0, E_FAIL, "Failed to create asset");
        cmd.SetValueBucket(reservedValues);
    }

    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::MEDIA_TIME_PENDING, PhotoColumn::MEDIA_DATE_TRASHED,
        PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_OWNER_ALBUM_ID,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, PhotoColumn::PHOTO_ID, PhotoColumn::PHOTO_IS_SHARED,
        PhotoColumn::LOCAL_ENHANCEMENT_ABILITY, PhotoColumn::LOCAL_ENHANCEMENT_STATUS };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(id), OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES,
        "Failed to getmapmanagerthread:: FileAsset, fileId=%{public}d", id);
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        E_INVALID_VALUES, "This operation is not supported for assets in shared albums");
    int32_t errCode = SubmitCacheExecute(cmd, fileAsset, cachePath);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to submit cache, fileId=%{public}d", id);
    return id;
}

int32_t MediaLibraryPhotoOperations::ProcessMultistagesPhoto(const std::shared_ptr<FileAsset> &fileAsset,
    const uint8_t *addr, const long bytes)
{
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("fileAsset is nullptr.");
        return E_ERR;
    }
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::ProcessMultistagesPhoto");
    std::string path = fileAsset->GetFilePath();
    string editDataSourcePath = MediaEditUtils::GetEditDataSourcePath(path);
    string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(path);

    // 图片编辑过或动态照片切换过效果模式, 只替换低质量裸图, 避免覆盖效果模式产物
    bool isEdited = fileAsset->GetPhotoEditTime() > 0 || fileAsset->GetMovingPhotoEffectMode() != 0;
    if (isEdited) {
        // 图片编辑过了只替换低质量裸图
        return FileUtils::SaveImage(editDataSourcePath, (void*)addr, bytes);
    } else {
        if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
            // 图片没编辑过且没有editdata_camera，只落盘在Photo目录
            return FileUtils::SaveImage(path, (void*)addr, bytes);
        } else {
            // 图片没编辑过且有editdata_camera
            MediaLibraryTracer tracer;
            tracer.Start("MediaLibraryPhotoOperations::ProcessMultistagesPhoto AddFiltersToPhoto");
            // (1) 先替换低质量裸图
            int ret = FileUtils::SaveImage(editDataSourcePath, (void*)addr, bytes);
            CHECK_AND_RETURN_RET(ret == E_OK, ret);
            // (2) 生成高质量水印滤镜图片
            string editData;
            CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataCameraPath, editData) == E_OK, E_HAS_FS_ERROR,
                "Failed to read editdata, path=%{public}s", editDataCameraPath.c_str());
            const string HIGH_QUALITY_PHOTO_STATUS = "high";
            EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataCameraPath)};
            FileUtils::SavePhotoWithFilters(editDataSourcePath, path, operation, HIGH_QUALITY_PHOTO_STATUS);
            MediaLibraryObjectUtils::ScanFileAsync(path, to_string(fileAsset->GetId()), MediaLibraryApi::API_10);
            return E_OK;
        }
    }
}

int32_t MediaLibraryPhotoOperations::ProcessMultistagesPhotoForPicture(const std::shared_ptr<FileAsset> &fileAsset,
    std::shared_ptr<Media::Picture> &picture, std::shared_ptr<Media::Picture> &resultPicture, bool &isTakeEffect)
{
    if (fileAsset == nullptr || picture == nullptr) {
        MEDIA_ERR_LOG("fileAsset or picture is nullptr");
        return E_ERR;
    }

    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::ProcessMultistagesPhoto");
    std::string path = fileAsset->GetFilePath();
    int32_t fileId = fileAsset->GetId();
    std::string imageId = fileAsset->GetPhotoId();
    std::string mime_type = fileAsset->GetMimeType();
    std::string editDataSourcePath = MediaEditUtils::GetEditDataSourcePath(path);
    std::string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(path);

    // 图片编辑过或动态照片切换过效果模式, 只替换低质量裸图, 避免覆盖效果模式产物
    bool isEdited = fileAsset->GetPhotoEditTime() > 0 || fileAsset->GetMovingPhotoEffectMode() != 0;
    if (isEdited) {
        // 图片编辑过了只替换低质量裸图
        resultPicture = nullptr;
        return FileUtils::SavePicture(editDataSourcePath, picture, mime_type, isEdited);
    } else {
        if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
            CHECK_AND_PRINT_LOG(EnableYuvAndNotify(fileAsset, picture, isEdited, isTakeEffect,
                imageId, fileId) == E_OK, "Enable YUV failed.");
            // 图片没编辑过且没有editdata_camera，只落盘在Photo目录
            resultPicture = picture;
            return FileUtils::SavePicture(path, picture, mime_type, isEdited);
        } else {
            // 图片没编辑过且有editdata_camera
            MediaLibraryTracer tracer;
            tracer.Start("MediaLibraryPhotoOperations::ProcessMultistagesPhoto AddFiltersToPhoto");
            // (1) 先替换低质量裸图
            int ret = FileUtils::SavePicture(editDataSourcePath, picture, mime_type, isEdited);
            CHECK_AND_RETURN_RET(ret == E_OK, ret);

            // (2) 生成高质量水印滤镜图片
            string editData;
            CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataCameraPath, editData) == E_OK, E_HAS_FS_ERROR,
                "Failed to read editdata, path=%{public}s", editDataCameraPath.c_str());
            // (3) 添加水印+落盘
            EditdataOperation operation {editData, true};
            FileUtils::SavePictureWithFilters(picture, path, operation, editDataSourcePath);
            resultPicture = picture;
            isTakeEffect = true;
            CHECK_AND_PRINT_LOG(EnableYuvAndNotify(fileAsset, picture, isEdited, isTakeEffect,
                imageId, fileId) == E_OK, "Enable YUV failed.");
            FileUtils::DealPicture(mime_type, path, picture, true);
            return E_OK;
        }
    }
}

int32_t MediaLibraryPhotoOperations::EnableYuvAndNotify(
    const std::shared_ptr<FileAsset> &fileAsset, std::shared_ptr<Media::Picture> &picture,
    bool isEdited, bool isTakeEffect, const std::string imageId, const int32_t fileId)
{
    if ("" == imageId) {
        return E_ERR;
    }
    MultiStagesPhotoCaptureManager::GetInstance().DealHighQualityPicture(
        imageId, fileId, picture, isEdited, isTakeEffect);
    MultistagesCaptureNotify::NotifyOnProcess(fileAsset, MultistagesCaptureNotifyType::YUV_READY);
    auto assetRefresh = make_shared<AccurateRefresh::AssetAccurateRefresh>(
        AccurateRefresh::YUV_READY_BUSSINESS_NAME);
    return assetRefresh->NotifyYuvReady(fileId);
}

static int32_t AddFiltersToPhotoByTakeEffect(const std::string &inputPath, const std::string &tempOutputPath,
    EditdataOperation &operation, const std::string &outputPath, bool isRevert)
{
    int32_t ret = E_OK;
    string mimeType = MimeTypeUtils::GetMimeTypeFromExtension(MediaFileUtils::GetExtensionFromPath(outputPath));
    int32_t quality = mimeType == MIME_TYPE_HEIF ? PACKOPTION_QUALITY_HEIF : PACKOPTION_QUALITY;
    if (isRevert) {
        ret = MediaChangeEffect::TakeEffectRevert(inputPath, tempOutputPath, operation, quality);
        // c2pa signature
        if (ret == E_OK) {
            C2paUtils::SignForRevert(inputPath, tempOutputPath);
        }
    } else {
        ret = MediaChangeEffect::TakeEffect(inputPath, tempOutputPath, operation, quality);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::ApplyCameraEditDataToFile(const std::string &assetPath,
    const std::string &filePath)
{
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty() && !filePath.empty(), E_INVALID_VALUES,
        "assetPath or filePath is empty");
    std::string editDataCameraPath = MediaEditUtils::GetEditDataCameraPath(assetPath);
    CHECK_AND_RETURN_RET_LOG(!editDataCameraPath.empty(), E_OK, "get editdata camera path failed");
    if (!MediaPureFileUtils::IsFileExists(editDataCameraPath)) {
        MEDIA_INFO_LOG("ApplyCameraEditDataToFile no camera editdata, skip, path: %{public}s",
            MediaPathUtils::DesensitizePath(editDataCameraPath).c_str());
        return E_OK;
    }
    std::string editData;
    CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataCameraPath, editData) == E_OK, E_HAS_FS_ERROR,
        "Failed to read editdata camera, path: %{public}s",
        MediaPathUtils::DesensitizePath(editDataCameraPath).c_str());
    MEDIA_INFO_LOG("ApplyCameraEditDataToFile apply camera editdata, assetPath: %{public}s, filePath: %{public}s",
        MediaPathUtils::DesensitizePath(assetPath).c_str(), MediaPathUtils::DesensitizePath(filePath).c_str());
    EditdataOperation operation {editData, true};
    return AddFiltersToPhoto(filePath, filePath, operation);
}

int32_t MediaLibraryPhotoOperations::AddFiltersToPhoto(const std::string &inputPath,
    const std::string &outputPath, EditdataOperation &operation, const std::string &photoStatus, bool isRevert)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::AddFiltersToPhoto");
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "MultistagesCapture inputPath: %{public}s, outputPath: %{public}s", MLOG_TAG, __FUNCTION__, __LINE__,
        MediaPathUtils::DesensitizePath(inputPath).c_str(), MediaPathUtils::DesensitizePath(outputPath).c_str());
    size_t lastSlash = outputPath.rfind('/');
    CHECK_AND_RETURN_RET_LOG(lastSlash != string::npos && outputPath.size() > (lastSlash + 1), E_INVALID_VALUES,
        "Failed to check outputPath: %{public}s", outputPath.c_str());
    string tempOutputPath = outputPath.substr(0, lastSlash) +
        "/filters_" + photoStatus + outputPath.substr(lastSlash + 1);
    int32_t ret = MediaFileUtils::CreateAsset(tempOutputPath);
    CHECK_AND_RETURN_RET_LOG(ret == E_SUCCESS || ret == E_FILE_EXIST, E_HAS_FS_ERROR,
        "Failed to create temp filters file %{private}s", tempOutputPath.c_str());
    tracer.Start("MediaChangeEffect::TakeEffect");
    ret = AddFiltersToPhotoByTakeEffect(inputPath, tempOutputPath, operation, outputPath, isRevert);
    tracer.Finish();
    if (ret != E_OK) {
        HILOG_COMM_ERROR("%{public}s:{%{public}s:%{public}d} MultistagesCapture, TakeEffect error. ret = %{public}d",
            MLOG_TAG, __FUNCTION__, __LINE__, ret);
        return E_ERR;
    }

    string editDataPath = MediaEditUtils::GetEditDataPath(outputPath);
    if (MediaPureFileUtils::IsFileExists(editDataPath)) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} Editdata path: %{private}s exists, cannot add filters"
            " to photo", MLOG_TAG, __FUNCTION__, __LINE__, editDataPath.c_str());
        CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(tempOutputPath),
            "Failed to delete temp filters file, errno: %{public}d", errno);
        return E_OK;
    }

    ret = rename(tempOutputPath.c_str(), outputPath.c_str());
    if (ret < 0) {
        MEDIA_ERR_LOG("Failed to rename temp filters file, ret: %{public}d, errno: %{public}d", ret, errno);
        CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(tempOutputPath),
            "Failed to delete temp filters file, errno: %{public}d", errno);
        return ret;
    }
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} MultistagesCapture finish",
        MLOG_TAG, __FUNCTION__, __LINE__);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::AddFiltersToPicture(std::shared_ptr<Media::Picture> &inPicture,
    const std::string &outputPath, EditdataOperation &operation)
{
    (inPicture != nullptr, E_ERR, "AddFiltersToPicture: picture is null");
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "AddFiltersToPicture outputPath: %{public}s, editdata: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__, outputPath.c_str(), operation.editdata.c_str());
    size_t lastSlash = outputPath.rfind('/');
    CHECK_AND_RETURN_RET_LOG(lastSlash != string::npos && outputPath.size() > (lastSlash + 1), E_INVALID_VALUES,
        "Failed to check outputPath: %{public}s", outputPath.c_str());
    int32_t ret = MediaChangeEffect::TakeEffectCloudEnhanceForPicture(inPicture, operation);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ProcessMultistagesVideo(const std::shared_ptr<FileAsset> &fileAsset)
{
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("fileAsset is nullptr.");
        return E_ERR;
    }
    bool isMovingPhoto = MovingPhotoFileUtils::IsMovingPhoto(fileAsset->GetPhotoSubType(),
        fileAsset->GetMovingPhotoEffectMode(), fileAsset->GetOriginalSubType());
    bool isEdited = (fileAsset->GetPhotoEditTime()) > 0;
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "ProcessMultistagesVideo path:%{public}s, isEdited: %{public}d, isMovingPhoto: %{public}d",
        MLOG_TAG, __FUNCTION__, __LINE__,
        DfxUtils::GetSafePath(fileAsset->GetFilePath()).c_str(), isEdited, isMovingPhoto);
    if (isMovingPhoto) {
        bool isMovingPhotoEffectMode = (fileAsset->GetMovingPhotoEffectMode()) > 0;
        return FileUtils::SaveMovingPhotoVideoShareCamera(fileAsset->GetFilePath(), isEdited, isMovingPhotoEffectMode);
    }
    return FileUtils::SaveVideoShareCamera(fileAsset->GetFilePath(), isEdited);
}

PhotoEditingRecord::PhotoEditingRecord()
{
}

shared_ptr<PhotoEditingRecord> PhotoEditingRecord::GetInstance()
{
    if (instance_ == nullptr) {
        lock_guard<mutex> lock(mutex_);
        if (instance_ == nullptr) {
            instance_ = make_shared<PhotoEditingRecord>();
        }
    }
    return instance_;
}

bool PhotoEditingRecord::StartCommitEdit(int32_t fileId)
{
    unique_lock<shared_mutex> lock(addMutex_);
    if (revertingPhotoSet_.count(fileId) > 0) {
        MEDIA_ERR_LOG("Photo %{public}d is reverting", fileId);
        return false;
    }
    editingPhotoSet_.insert(fileId);
    return true;
}

void PhotoEditingRecord::EndCommitEdit(int32_t fileId)
{
    unique_lock<shared_mutex> lock(addMutex_);
    editingPhotoSet_.erase(fileId);
}

bool PhotoEditingRecord::StartRevert(int32_t fileId)
{
    unique_lock<shared_mutex> lock(addMutex_);
    if (editingPhotoSet_.count(fileId) > 0) {
        MEDIA_ERR_LOG("Photo %{public}d is committing edit", fileId);
        return false;
    }
    revertingPhotoSet_.insert(fileId);
    return true;
}

void PhotoEditingRecord::EndRevert(int32_t fileId)
{
    unique_lock<shared_mutex> lock(addMutex_);
    revertingPhotoSet_.erase(fileId);
}

bool PhotoEditingRecord::IsInRevertOperation(int32_t fileId)
{
    shared_lock<shared_mutex> lock(addMutex_);
    return revertingPhotoSet_.count(fileId) > 0;
}

bool PhotoEditingRecord::IsInEditOperation(int32_t fileId)
{
    shared_lock<shared_mutex> lock(addMutex_);
    if (editingPhotoSet_.count(fileId) > 0 || revertingPhotoSet_.count(fileId) > 0) {
        return true;
    }
    return false;
}

void MediaLibraryPhotoOperations::StoreThumbnailSize(const string& photoId, const string& photoPath)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Medialibrary rdbStore is nullptr!");

    string thumbnailDir {photoPath};
    CHECK_AND_RETURN_LOG(ConvertPhotoPathToThumbnailDirPath(thumbnailDir),
        "Failed to get thumbnail dir path from photo path! file id: %{public}s", photoId.c_str());
    uint64_t photoThumbnailSize = GetFolderSize(thumbnailDir);
    string sql = "INSERT INTO " + PhotoExtColumn::PHOTOS_EXT_TABLE + " (" +
        PhotoExtColumn::PHOTO_ID + ", " + PhotoExtColumn::THUMBNAIL_SIZE +
        ") VALUES (" + photoId + ", " + to_string(photoThumbnailSize) + ")" +
        " ON CONFLICT(" + PhotoExtColumn::PHOTO_ID + ")" + " DO UPDATE SET " +
        PhotoExtColumn::THUMBNAIL_SIZE + " = " + to_string(photoThumbnailSize);
    int32_t ret = rdbStore->ExecuteSql(sql);
    CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK,
        "Failed to execute sql, photoId is %{public}s, error code is %{public}d", photoId.c_str(), ret);
}

void MediaLibraryPhotoOperations::StoreThumbnailSizeWithThumbAstc(const string& photoId,
    const string& photoPath, int32_t thumbAstc)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Medialibrary rdbStore is nullptr!");

    string thumbnailDir {photoPath};
    CHECK_AND_RETURN_LOG(ConvertPhotoPathToThumbnailDirPath(thumbnailDir),
        "Failed to get thumbnail dir path from photo path! file id: %{public}s", photoId.c_str());
    uint64_t photoThumbnailSize = GetFolderSize(thumbnailDir);
    string sql = "INSERT INTO " + PhotoExtColumn::PHOTOS_EXT_TABLE + " (" +
        PhotoExtColumn::PHOTO_ID + ", " + PhotoExtColumn::THUMBNAIL_SIZE + ", " +
        PhotoExtColumn::THUMB_ASTC +
        ") VALUES (" + photoId + ", " + to_string(photoThumbnailSize) + ", " + to_string(thumbAstc) + ")" +
        " ON CONFLICT(" + PhotoExtColumn::PHOTO_ID + ")" + " DO UPDATE SET " +
        PhotoExtColumn::THUMBNAIL_SIZE + " = " + to_string(photoThumbnailSize) + ", " +
        PhotoExtColumn::THUMB_ASTC + " = " + to_string(thumbAstc);
    int32_t ret = rdbStore->ExecuteSql(sql);
    CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK,
        "Failed to execute sql, photoId is %{public}s, error code is %{public}d", photoId.c_str(), ret);
}

void MediaLibraryPhotoOperations::StorePhotoExtInfo(const string& photoId,
    const string& photoPath, std::optional<int32_t> lcdUsingStatus, int32_t thumbAstc)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Medialibrary rdbStore is nullptr!");

    uint64_t editDataSize = 0;
    uint64_t attachmentSize = 0;
    uint64_t photoThumbnailSize = 0;
    CHECK_AND_RETURN_LOG(GetThumbnailAndAttachmentSizes(photoPath, photoId,
        photoThumbnailSize, editDataSize, attachmentSize), "Failed to calculate sizes");

    string insertColumns = PhotoExtColumn::PHOTO_ID + ", " + PhotoExtColumn::THUMBNAIL_SIZE +
        ", " + PhotoExtColumn::EDITDATA_SIZE + ", " + PhotoExtColumn::THUMB_ASTC;
    string insertValues = photoId + ", " + to_string(photoThumbnailSize) + ", " +
        to_string(editDataSize) + ", " + to_string(thumbAstc);
    string updateColumns = PhotoExtColumn::THUMBNAIL_SIZE + " = " + to_string(photoThumbnailSize) +
        ", " + PhotoExtColumn::EDITDATA_SIZE + " = " + to_string(editDataSize) +
        ", " + PhotoExtColumn::THUMB_ASTC + " = " + to_string(thumbAstc);
    if (lcdUsingStatus.has_value()) {
        insertColumns += ", " + PhotoExtColumn::LCD_USING_STATUS;
        insertValues += ", " + to_string(lcdUsingStatus.value());
        updateColumns += ", " + PhotoExtColumn::LCD_USING_STATUS + " = " + to_string(lcdUsingStatus.value());
    }
    string sql = "INSERT INTO " + PhotoExtColumn::PHOTOS_EXT_TABLE + " (" + insertColumns +
        ") VALUES (" + insertValues + ")" +
        " ON CONFLICT(" + PhotoExtColumn::PHOTO_ID + ")" + " DO UPDATE SET " + updateColumns;
    int32_t ret = rdbStore->ExecuteSql(sql);
    CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK,
        "Failed to execute sql, photoId is %{public}s, error code is %{public}d", photoId.c_str(), ret);
}

void MediaLibraryPhotoOperations::StoreThumbnailSizeAndTime(const string& photoId, const string& photoPath)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Medialibrary rdbStore is nullptr!");

    string thumbnailDir {photoPath};
    CHECK_AND_RETURN_LOG(ConvertPhotoPathToThumbnailDirPath(thumbnailDir),
        "Failed to get thumbnail dir path from photo path! file id: %{public}s", photoId.c_str());
    uint64_t photoThumbnailSize = GetFolderSize(thumbnailDir);
    int64_t currentTime = MediaFileUtils::UTCTimeSeconds();
    string sql = "INSERT INTO " + PhotoExtColumn::PHOTOS_EXT_TABLE + " (" +
        PhotoExtColumn::PHOTO_ID + ", " + PhotoExtColumn::THUMBNAIL_SIZE + ", " +
        PhotoExtColumn::LCD_FILE_MODIFY_TIME +
        ") VALUES (" + photoId + ", " + to_string(photoThumbnailSize) + ", " +
        to_string(currentTime) + ")" +
        " ON CONFLICT(" + PhotoExtColumn::PHOTO_ID + ")" + " DO UPDATE SET " +
        PhotoExtColumn::THUMBNAIL_SIZE + " = " + to_string(photoThumbnailSize) + ", " +
        PhotoExtColumn::LCD_FILE_MODIFY_TIME + " = " + to_string(currentTime);
    int32_t ret = rdbStore->ExecuteSql(sql);
    CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK,
        "Failed to execute sql, photoId is %{public}s, error code is %{public}d", photoId.c_str(), ret);
}

bool MediaLibraryPhotoOperations::HasDroppedThumbnailSize(const string& photoId)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false,
        "Medialibrary rdbStore is nullptr!");

    string sql = "UPDATE " + PhotoExtColumn::PHOTOS_EXT_TABLE + " SET " + PhotoExtColumn::THUMBNAIL_SIZE +
        " = 0 WHERE " + PhotoExtColumn::PHOTO_ID + " = " + photoId + ";";
    int32_t ret = rdbStore->ExecuteSql(sql);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, false,
        "Failed to execute sql, photoId is %{public}s, error code is %{public}d", photoId.c_str(), ret);
    return true;
}

bool DropThumbnailSize(const vector<string>& photoIds)
{
    if (photoIds.size() == 0) {
        return true;
    }

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "Medialibrary rdbStore is nullptr!");
    NativeRdb::RdbPredicates rdbPredicates(PhotoExtColumn::PHOTOS_EXT_TABLE);
    rdbPredicates.In(PhotoExtColumn::PHOTO_ID, photoIds);
    int32_t deletedRows = -1;
    auto ret = rdbStore->Delete(deletedRows, rdbPredicates);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK && deletedRows >= 0, false,
        "Delete thumbnail size failed, errCode = %{public}d, deletedRows = %{public}d",
        ret, deletedRows);
    MEDIA_INFO_LOG("Delete %{public}d rows in tab_photos_ext", deletedRows);
    return true;
}

bool MediaLibraryPhotoOperations::BatchDropThumbnailSize(const vector<string>& photoIds)
{
    if (photoIds.size() == 0) {
        return true;
    }

    constexpr int32_t ONE_BATCH_SIZE = 500;
    bool batchDropSuccess = true;
    for (size_t i = 0; i < photoIds.size(); i += ONE_BATCH_SIZE) {
        size_t endIndex = std::min(i + ONE_BATCH_SIZE, photoIds.size());
        vector<string> batchPhotoIds(photoIds.begin() + i, photoIds.begin() + endIndex);
        batchDropSuccess = DropThumbnailSize(batchPhotoIds) && batchDropSuccess;
    }
    return batchDropSuccess;
}

shared_ptr<NativeRdb::ResultSet> MediaLibraryPhotoOperations::ScanMovingPhoto(MediaLibraryCommand &cmd,
    const vector<string> &columns)
{
    if (columns.empty()) {
        MEDIA_ERR_LOG("column is empty");
        return nullptr;
    }
    string uri = columns[0]; // 0 in columns predicates uri
    string path = MediaFileUri::GetPathFromUri(uri, true);
    string fileId = MediaFileUri::GetPhotoId(uri);
    MediaLibraryObjectUtils::ScanFileAsync(path, fileId, MediaLibraryApi::API_10, true);
    return nullptr;
}

int32_t MediaLibraryPhotoOperations::ScanFileWithoutAlbumUpdate(MediaLibraryCommand &cmd)
{
    if (!PermissionUtils::IsNativeSAApp()) {
        MEDIA_DEBUG_LOG("do not have permission");
        return E_VIOLATION_PARAMETERS;
    }
    const ValuesBucket &values = cmd.GetValueBucket();
    string uriString;
    CHECK_AND_RETURN_RET(MediaValuesBucketUtils::GetString(values, CONST_MEDIA_DATA_DB_URI, uriString),
        E_INVALID_VALUES);

    string path = MediaFileUri::GetPathFromUri(uriString, true);
    string fileIdStr = MediaFileUri::GetPhotoId(uriString);
    int32_t fileId = 0;
    if (MediaLibraryDataManagerUtils::IsNumber(fileIdStr)) {
        fileId = atoi(fileIdStr.c_str());
    }
    MediaLibraryAssetOperations::ScanFileWithoutAlbumUpdateAndThumbGeneration(path, true, fileId);

    return E_OK;
}

static void UpdateDirty(int32_t fileId)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
    predicates.EqualTo(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
    predicates.EqualTo(PhotoColumn::PHOTO_IS_TEMP, 0);
    predicates.EqualTo(PhotoColumn::PHOTO_DIRTY, -1);
    ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyTypes::TYPE_NEW));
    int32_t updateDirtyRows = MediaLibraryRdbStore::UpdateWithDateTime(values, predicates);
    MEDIA_INFO_LOG("update dirty to 1, file_id:%{public}d, changedRows:%{public}d", fileId, updateDirtyRows);
}

int32_t MediaLibraryPhotoOperations::DegenerateMovingPhoto(MediaLibraryCommand &cmd)
{
    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_NAME, PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::PHOTO_EDIT_TIME };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(*(cmd.GetAbsRdbPredicates()),
        OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "failed to query fileAsset");
    if (fileAsset->GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
        MEDIA_INFO_LOG("fileAsset is not moving photo");
        return E_OK;
    }
    if (fileAsset->GetPhotoEditTime() > 0) {
        MEDIA_INFO_LOG("moving photo is edited");
        return E_OK;
    }
    string videoPath = MediaFileUtils::GetTempMovingPhotoVideoPath(fileAsset->GetFilePath());
    size_t videoSize = 0;
    if (MediaFileUtils::GetFileSize(videoPath, videoSize) && videoSize > 0) {
        MEDIA_INFO_LOG("no need to degenerate, video size:%{public}d", static_cast<int32_t>(videoSize));
        return E_OK;
    }

    if (MediaPureFileUtils::IsFileExists(videoPath)) {
        MEDIA_INFO_LOG("delete empty video file, size:%{public}d", static_cast<int32_t>(videoSize));
        (void)MediaFileUtils::DeleteFile(videoPath);
    }

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore");
    RdbPredicates predicates = RdbUtils::ToPredicates(cmd.GetDataSharePred(), PhotoColumn::PHOTOS_TABLE);
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(predicates);
    ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::DEFAULT));
    int32_t updatedRows = rdbStore->UpdateWithDateTime(values, predicates);
    CHECK_AND_RETURN_RET_LOG(updatedRows > 0, updatedRows,
        "Failed to update subtype, updatedRows=%{public}d", updatedRows);
    UpdateDirty(fileAsset->GetId());

    string extraUri = MediaFileUtils::GetExtraUri(fileAsset->GetDisplayName(), fileAsset->GetFilePath());
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    watch->Notify(
        MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, to_string(fileAsset->GetId()), extraUri),
        NotifyType::NOTIFY_UPDATE);
    return updatedRows;
}

int32_t MediaLibraryPhotoOperations::UpdateOwnerAlbumId(MediaLibraryCommand &cmd)
{
    const ValuesBucket &values = cmd.GetValueBucket();
    int32_t targetAlbumId = 0;
    CHECK_AND_RETURN_RET(
        MediaValuesBucketUtils::GetInt(values, PhotoColumn::PHOTO_OWNER_ALBUM_ID, targetAlbumId), E_HAS_DB_ERROR);
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::UPDATE_OWNER_ALBUMID_BUSSINESS_NAME);
    int32_t rowId = -1;
    assetRefresh.Update(cmd, rowId);
    CHECK_AND_RETURN_RET_LOG(rowId >= 0, rowId, "Update Photo In database failed, rowId=%{public}d", rowId);

    assetRefresh.RefreshAlbum();
    assetRefresh.Notify();
    return rowId;
}

int32_t MediaLibraryPhotoOperations::ProcessCustomRestore(MediaLibraryCommand& cmd)
{
    const ValuesBucket& values = cmd.GetValueBucket();
    string albumLpath;
    string keyPath;
    string isDeduplication;
    string bundleName;
    string appName;
    string appId;
    string dbPath;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, "albumLpath", albumLpath),
        E_INVALID_VALUES, "Failed to get albumLpath: %{public}s", albumLpath.c_str());
    CHECK_AND_RETURN_RET_LOG(albumLpath.find("..") == string::npos, E_INVALID_PATH, "albumLpath is crossing.");
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, "keyPath", keyPath),
        E_INVALID_VALUES, "Failed to get keyPath: %{public}s", keyPath.c_str());
    CHECK_AND_RETURN_RET_LOG(keyPath.find("..") == string::npos, E_INVALID_PATH, "keyPath is crossing.");
#ifdef MEDIALIBRARY_FEATURE_CUSTOM_RESTORE
    string dir = CUSTOM_RESTORE_DIR + "/" + keyPath;
    CHECK_AND_RETURN_RET_LOG(
        MediaPureFileUtils::IsFileExists(dir), E_NO_SUCH_FILE, "sourceDir: %{public}s does not exist!", dir.c_str());
#endif
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, "isDeduplication", isDeduplication),
        E_INVALID_VALUES, "Failed to get isDeduplication: %{public}s", isDeduplication.c_str());
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, "bundleName", bundleName),
        E_INVALID_VALUES, "Failed to get bundleName: %{public}s", bundleName.c_str());
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, "appName", appName),
        E_INVALID_VALUES, "Failed to get appName: %{public}s", appName.c_str());
    MediaValuesBucketUtils::GetString(values, "appId", appId);
    MediaValuesBucketUtils::GetString(values, "dbPath", dbPath);
    CHECK_AND_RETURN_RET_LOG(dbPath.find("..") == string::npos, E_INVALID_PATH, "dbPath is crossing.");
#ifdef MEDIALIBRARY_FEATURE_CUSTOM_RESTORE
    RestoreTaskInfo restoreTaskInfo = {.dbPath = dbPath,
        .albumLpath = albumLpath,
        .keyPath = keyPath,
        .isDeduplication = isDeduplication == "true",
        .bundleName = bundleName,
        .packageName = appName,
        .appId = appId,
        .sourceDir = dir};
    PhotoCustomRestoreOperation::GetInstance().AddTask(restoreTaskInfo).Start();
#endif
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::CancelCustomRestore(MediaLibraryCommand& cmd)
{
    const ValuesBucket& values = cmd.GetValueBucket();
    string keyPath;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, "keyPath", keyPath),
        E_INVALID_VALUES, "Failed to get keyPath: %{public}s", keyPath.c_str());
#ifdef MEDIALIBRARY_FEATURE_CUSTOM_RESTORE
    RestoreTaskInfo restoreTaskInfo = {.keyPath = keyPath};
    PhotoCustomRestoreOperation::GetInstance().CancelTask(restoreTaskInfo);
#endif
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::UpdateSupportedWatermarkType(MediaLibraryCommand &cmd)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore.");
    auto whereClause = cmd.GetAbsRdbPredicates()->GetWhereClause();
    auto args = cmd.GetAbsRdbPredicates()->GetWhereArgs();
    int32_t updateRows = -1;
    int32_t errCode = rdbStore->Update(updateRows, PhotoColumn::PHOTOS_TABLE, cmd.GetValueBucket(), whereClause, args);
    CHECK_AND_RETURN_RET_LOG(errCode == NativeRdb::E_OK, E_HAS_DB_ERROR,
        "Update subtype field failed. errCode:%{public}d,", errCode);
    return updateRows;
}

int32_t MediaLibraryPhotoOperations::UpdateAppLink(MediaLibraryCommand &cmd)
{
    auto rdbstore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbstore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore.");
    auto whereClause = cmd.GetAbsRdbPredicates()->GetWhereClause();
    auto args = cmd.GetAbsRdbPredicates()->GetWhereArgs();
    int32_t updateRows = -1;
    int32_t errCode = rdbstore->Update(updateRows, PhotoColumn::PHOTOS_TABLE, cmd.GetValueBucket(), whereClause, args);
    CHECK_AND_RETURN_RET_LOG(errCode == NativeRdb::E_OK, E_HAS_DB_ERROR,
        "Update subtype field failed. errCode:%{public}d.", errCode);
    return E_OK;
}

struct LSOperationFileInfo {
    std::string permissions;
    int links;
    std::string owner;
    std::string group;
    long size;
    std::string modTime;
    std::string fileName;
};

static std::string GetFilePermissions(struct stat& fileStat)
{
    std::ostringstream ss;
    ss << (S_ISDIR(fileStat.st_mode) ? 'd' : '-');
    ss << ((fileStat.st_mode & S_IRUSR) ? 'r' : '-');
    ss << ((fileStat.st_mode & S_IWUSR) ? 'w' : '-');
    ss << ((fileStat.st_mode & S_IXUSR) ? 'x' : '-');
    ss << ((fileStat.st_mode & S_IRGRP) ? 'r' : '-');
    ss << ((fileStat.st_mode & S_IWGRP) ? 'w' : '-');
    ss << ((fileStat.st_mode & S_IXGRP) ? 'x' : '-');
    ss << ((fileStat.st_mode & S_IROTH) ? 'r' : '-');
    ss << ((fileStat.st_mode & S_IWOTH) ? 'w' : '-');
    ss << ((fileStat.st_mode & S_IXOTH) ? 'x' : '-');
    return ss.str();
}

static void GetFileOwnerAndGroup(struct stat& fileStat, std::string& owner, std::string& group)
{
    struct passwd pwbuf;
    struct group grbuf;
    char pwbuffer[1024];
    char grbuffer[1024];
    struct passwd* pw = nullptr;
    struct group* gr = nullptr;
    getpwuid_r(fileStat.st_uid, &pwbuf, pwbuffer, sizeof(pwbuffer), &pw);
    getgrgid_r(fileStat.st_gid, &grbuf, grbuffer, sizeof(grbuffer), &gr);
    owner = pw ? pw->pw_name : std::to_string(fileStat.st_uid);
    group = gr ? gr->gr_name : std::to_string(fileStat.st_gid);
}

static std::string GetFileModificationTime(struct stat& fileStat)
{
    char modTime[20];
    struct tm* timeInfo = localtime(&fileStat.st_mtime);
    if (timeInfo == nullptr) {
        return "Error";
    }
    strftime(modTime, sizeof(modTime), "%Y-%m-%d %H:%M", timeInfo);
    return std::string(modTime);
}

static bool QueryHiddenFilesList(set<string>& hiddenFiles)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "rdbStore is nullptr!");
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_HIDDEN, 1);
    vector<string> columns;
    columns.push_back(MediaColumn::MEDIA_FILE_PATH);
    columns.push_back(PhotoColumn::PHOTO_SUBTYPE);
    shared_ptr<NativeRdb::ResultSet> result = rdbStore->QueryByStep(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(result != nullptr, false, "Query hidden files failed!");
    hiddenFiles.clear();
    while (result->GoToNextRow() == NativeRdb::E_OK) {
        string filePath = GetStringVal(MediaColumn::MEDIA_FILE_PATH, result);
        string fileName = MediaFileUtils::GetFileName(filePath);
        hiddenFiles.insert(fileName);
        int photoSubtype = GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, result);
        if (photoSubtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
            string movingPhotoVideoPath = MediaFileUtils::GetMovingPhotoVideoPath(filePath);
            string movingPhotoVideoName = MediaFileUtils::GetFileName(movingPhotoVideoPath);
            hiddenFiles.insert(movingPhotoVideoName);
        }
    }

    return true;
}

static int32_t ProcessFile(const string& filePath, const string fileName,
    std::vector<LSOperationFileInfo>& fileInfoList, bool excludeHiddenFiles, std::set<std::string>& hiddenFiles)
{
    struct stat fileStat;

    if (stat(filePath.c_str(), &fileStat) == -1) {
        MEDIA_ERR_LOG("stat failed. File path: %{public}s, err: %{public}s",
            MediaPathUtils::DesensitizePath(filePath).c_str(), strerror(errno));
        return E_FAIL;
    }

    if (std::string(fileName) == "." || std::string(fileName) == "..") {
        return E_OK;
    }

    if (excludeHiddenFiles && hiddenFiles.find(fileName) != hiddenFiles.end()) {
        return E_OK;
    }

    LSOperationFileInfo fileInfo;
    fileInfo.permissions = GetFilePermissions(fileStat);
    fileInfo.links = fileStat.st_nlink;
    GetFileOwnerAndGroup(fileStat, fileInfo.owner, fileInfo.group);
    fileInfo.size = fileStat.st_size;
    fileInfo.modTime = GetFileModificationTime(fileStat);
    fileInfo.fileName = fileName;

    fileInfoList.push_back(fileInfo);

    return E_OK;
}

static int32_t ListPhotoPath(const std::string& path, std::vector<LSOperationFileInfo>& fileInfoList)
{
    bool excludeHiddenFiles = PermissionUtils::IsRootShell() ? false : true;
    set<string> hiddenFiles;
    if (excludeHiddenFiles && !QueryHiddenFilesList(hiddenFiles)) {
        MEDIA_ERR_LOG("Query hidden files failed. dir path: %{public}s", path.c_str());
        return E_FAIL;
    }

    struct stat pathStat;
    if (stat(path.c_str(), &pathStat) == -1) {
        MEDIA_ERR_LOG("stat failed. Path: %{public}s, err: %{public}s", path.c_str(), strerror(errno));
        return E_INVALID_PATH;
    }

    if (S_ISREG(pathStat.st_mode)) {
        std::string fileName = MediaFileUtils::GetFileName(path);
        return ProcessFile(path, fileName, fileInfoList, excludeHiddenFiles, hiddenFiles);
    }

    DIR* dp = opendir(path.c_str());
    if (dp == nullptr) {
        MEDIA_ERR_LOG("opendir failed. Dir path: %{public}s, err: %{public}s", path.c_str(), strerror(errno));
        return E_INVALID_PATH;
    }

    struct dirent* entry;
    while ((entry = readdir(dp)) != nullptr) {
        ProcessFile(path + "/" + string(entry->d_name), string(entry->d_name),
            fileInfoList, excludeHiddenFiles, hiddenFiles);
    }

    closedir(dp);
    return E_OK;
}

static string BuildLSResult(const std::vector<LSOperationFileInfo>& fileInfoList)
{
    nlohmann::json result;

    for (const auto& file : fileInfoList) {
        nlohmann::json fileJson;
        fileJson["permissions"] = file.permissions;
        fileJson["links"] = file.links;
        fileJson["owner"] = file.owner;
        fileJson["group"] = file.group;
        fileJson["size"] = file.size;
        fileJson["modTime"] = file.modTime;
        fileJson["fileName"] = file.fileName;

        result["files"].push_back(fileJson);
    }

    return result.dump();
}

int32_t MediaLibraryPhotoOperations::LSMediaFiles(MediaLibraryCommand& cmd)
{
    string dirPath;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(cmd.GetValueBucket(),
        MediaColumn::MEDIA_FILE_PATH, dirPath), E_INVALID_VALUES, "Failed to get dirPath value");
    string inputRoot = MediaPathUtils::GetDir(MediaPathType::LOCAL_PHOTO, AdaptAccount::NO);
    CHECK_AND_RETURN_RET_LOG(!inputRoot.empty(), E_INVALID_PATH, "Local photo directory is empty");
    if (inputRoot.back() == '/') {
        inputRoot.pop_back();
    }
    const auto isWithinRoot = [](const string& path, const string& root) {
        return !root.empty() && (path == root || MediaStringUtils::StartsWith(path, root + "/"));
    };
    CHECK_AND_RETURN_RET_LOG(isWithinRoot(dirPath, inputRoot), E_INVALID_PATH,
        "Input path is not under the compatible photo directory");
    string targetRoot = inputRoot;
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    if (AccountEnableChecker::IsMultiAccountEnabled()) {
        int32_t accountId = -1;
        CHECK_AND_RETURN_RET_LOG(AccountManager::GetInstance().GetForegroundAccountId(accountId) && accountId > 0,
            E_ERR, "Failed to get foreground account for ls");
        targetRoot = MediaPathUtils::AppendAccountId(inputRoot, accountId);
        dirPath = MediaPathUtils::AppendAccountId(dirPath, accountId);
        CHECK_AND_RETURN_RET_LOG(!targetRoot.empty() && targetRoot != inputRoot, E_INVALID_PATH,
            "Failed to resolve account photo directory");
    }
#endif
    string realRoot;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(targetRoot, realRoot), E_INVALID_PATH,
        "Resolve photo directory failed, errno: %{public}d", errno);
    string realPath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(dirPath, realPath), E_INVALID_PATH,
        "Resolve input path failed, errno: %{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(isWithinRoot(realPath, realRoot), E_INVALID_PATH,
        "Resolved path is outside the photo directory");
    std::vector<LSOperationFileInfo> fileInfoList;
    int32_t ret = ListPhotoPath(realPath, fileInfoList);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to list photo directory");
    cmd.SetResult(BuildLSResult(fileInfoList));
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::WriteEditedDataToTlv(const std::string &assetPath, TlvFile tlv)
{
    MEDIA_INFO_LOG("WriteEditedDataToTlv start");
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_ERR, "assetPath is empty.");
    std::string editedDataPath = MediaEditUtils::GetEditDataPath(assetPath);
    if (MediaPureFileUtils::IsFileExists(editedDataPath)) {
        MEDIA_INFO_LOG("Edited data file exist");
        int32_t ret = TlvUtil::WriteEditDataToTlv(tlv, editedDataPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write edited data to tlv failed for editedDataPath %{public}s",
            DfxUtils::GetSafePath(editedDataPath).c_str());
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::WriteEditedDataCameraToTlv(const std::string &assetPath, TlvFile tlv)
{
    MEDIA_INFO_LOG("WriteEditedDataCameraToTlv start");
    CHECK_AND_RETURN_RET_LOG(!assetPath.empty(), E_ERR, "assetPath is empty.");
    std::string editedDataPath = MediaEditUtils::GetEditDataCameraPath(assetPath);
    if (MediaPureFileUtils::IsFileExists(editedDataPath)) {
        MEDIA_INFO_LOG("Edited data camera file exist");
        int32_t ret = TlvUtil::WriteCameraDataToTlv(tlv, editedDataPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
            "Write edited data to tlv failed for editedDataCameraPath %{public}s",
            DfxUtils::GetSafePath(editedDataPath).c_str());
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::OpenAssetCompress(MediaLibraryCommand &cmd, std::string &tlvPath,
    const int32_t &version, int32_t &fd)
{
    MEDIA_INFO_LOG("OpenAssetCompress start");
    string uriString = cmd.GetUriStringWithoutSegment();
    string id = MediaFileUtils::GetIdFromUri(uriString);
    CHECK_AND_RETURN_RET(!uriString.empty() && MediaLibraryDataManagerUtils::IsNumber(id), E_INVALID_URI);
    string pendingStatus = cmd.GetQuerySetParam(MediaColumn::MEDIA_TIME_PENDING);

    int32_t compressVersion = AssetCompressVersionManager::GetCompatibleCompressVersion(version);
    CHECK_AND_RETURN_RET_LOG(compressVersion != 0, E_INVALID_VALUES, "Invalid compress version: %{public}d", version);
    AssetCompressSpec compressSpec = AssetCompressVersionManager::GetAssetCompressSpec(compressVersion);
    std::vector<std::string> queryColumns = PHOTO_COLUMN_VECTOR;
    queryColumns.push_back(MediaColumn::MEDIA_ID);
    queryColumns.insert(queryColumns.end(), compressSpec.editedDataColumns.begin(),
        compressSpec.editedDataColumns.end());
    string cmdUri = cmd.GetUri().ToString();
    size_t pos = cmdUri.find(MULTI_USER_URI_FLAG);
    string userId = "";
    if (pos != std::string::npos) {
        userId = cmdUri.substr(pos + MULTI_USER_URI_FLAG.length());
        uriString = uriString + "?" + MULTI_USER_URI_FLAG + userId;
    }
    shared_ptr<FileAsset> fileAsset = GetFileAssetByUri(uriString, true, queryColumns, pendingStatus);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_URI, "Get FileAsset From Uri Failed");
    CHECK_AND_RETURN_RET_LOG(fileAsset->GetMediaType() != MediaType::MEDIA_TYPE_VIDEO, E_INVALID_ARGUMENTS,
        "video type not support compress open");
    CHECK_AND_RETURN_RET_LOG(CheckPermissionToOpenFileAsset(fileAsset), E_PERMISSION_DENIED, "Open not allowed");

    UpdateLastVisitTime(cmd, id);

    int32_t ret = MediaLibraryPhotoOperations::HandleOpenAssetCompress(fileAsset, compressSpec, tlvPath, cmd, fd);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Handle open asset compress failed, ret: %{public}d", ret);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::HandleOpenAssetCompress(const shared_ptr<FileAsset> &fileAsset,
    const AssetCompressSpec &compressSpec, std::string &tlvPath, MediaLibraryCommand &cmd, int32_t &fd)
{
    MEDIA_INFO_LOG("HandleOpenAssetCompress start");
    int32_t ret = E_OK;
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    tlvPath = MediaLibraryAssetOperations::GetAssetCompressCachePath(to_string(fileAsset->GetId()));
    MEDIA_DEBUG_LOG("HandleOpenAssetCompress tlvPath: %{public}s", DfxUtils::GetSafePath(tlvPath).c_str());
    CHECK_AND_RETURN_RET_LOG(!tlvPath.empty(), E_ERR, "Get tlv path failed for compress asset");
    int64_t startTime = MediaFileUtils::UTCTimeMilliSeconds();
    TlvFile tlv = TlvUtil::CreateTlvFile(tlvPath);
    UniqueFd tlvFdGuard(tlv);
    CHECK_AND_RETURN_RET_LOG(tlvFdGuard.Get() >= 0, E_ERR, "Create tlv file failed");
    bool isMovingPhoto = MovingPhotoFileUtils::IsMovingPhoto(fileAsset->GetPhotoSubType(),
        fileAsset->GetMovingPhotoEffectMode(), fileAsset->GetOriginalSubType());
    if (isMovingPhoto) {
        ret = MediaLibraryPhotoOperations::HandleMovingPhotoAsset(fileAsset, cmd, tlvFdGuard.Get());
    } else {
        ret = MediaLibraryPhotoOperations::HandleNormalPhotoAsset(fileAsset, cmd, tlvFdGuard.Get());
    }
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Handle asset failed");
    ret = MediaLibraryPhotoOperations::HandlePhotoEditData(fileAsset, compressSpec, cmd, tlvFdGuard.Get());
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Handle photo edit data failed");
    if (isMovingPhoto) {
        ret = MediaLibraryPhotoOperations::HandleMovingPhotoEditData(fileAsset, compressSpec, cmd, tlvFdGuard.Get());
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Handle moving photo edit data failed");
    }

    ret = TlvUtil::UpdateTlvHeadSize(tlvFdGuard.Get());
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Update tlv head size failed");
    char realPath[PATH_MAX] = {0};
    CHECK_AND_RETURN_RET_LOG(realpath(tlvPath.c_str(), realPath) != nullptr, E_ERR,
        "check dirPath fail, dirPath = %{private}s", tlvPath.c_str());
    int32_t tlvFd = open(realPath, O_RDONLY);
    CHECK_AND_RETURN_RET_LOG(tlvFd >= 0, E_ERR, "Open tlv file failed, errno: %{public}d", errno);
    int64_t endTime = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("Handle open tlv file success, time cost: %{public}ld ms", static_cast<long>(endTime - startTime));
    // ipc close fd after write to parcel
    fd = tlvFd;
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleMovingPhotoAsset(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleMovingPhotoAsset start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    int64_t movingPhotoSize = static_cast<int64_t>(MovingPhotoFileUtils::GetMovingPhotoSize(fileAsset->GetPath()));
    if (fileAsset->GetSize() != movingPhotoSize) {
        MEDIA_WARN_LOG("size of moving photo need scan from %{public}ld to %{public}ld",
            static_cast<long>(fileAsset->GetSize()), static_cast<long>(movingPhotoSize));
        MediaLibraryAssetOperations::ScanFileWithoutAlbumUpdate(fileAsset->GetPath(), false, false, true);
    }
    int32_t ret = E_OK;
    ret = MediaLibraryPhotoOperations::HandleNormalPhotoAsset(fileAsset, cmd, tlv);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Handle moving photo image failed");
    ret = MediaLibraryPhotoOperations::HandleMovingPhotoVideoFile(fileAsset, cmd, tlv);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Handle moving photo video file failed");
    ret = MediaLibraryPhotoOperations::HandleMovingPhotoExtraData(fileAsset, cmd, tlv);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Handle moving photo extra data failed");
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleMovingPhotoEditData(const shared_ptr<FileAsset> &fileAsset,
    const AssetCompressSpec &compressSpec, MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleMovingPhotoEditData start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    int32_t ret = E_OK;
    for (const auto &fileType : compressSpec.editedDataFiles) {
        switch (fileType) {
            case EditedDataType::EDIT_DATA_SOURCE_BACK:
                ret = MediaLibraryPhotoOperations::HandleOpenMovingPhotoVideoSourceBackFile(fileAsset, cmd, tlv);
                break;
            case EditedDataType::EDIT_DATA_SOURCE:
                ret = MediaLibraryPhotoOperations::HandleOpenMovingPhotoVideoSourceFile(fileAsset, cmd, tlv);
                break;
            default:
                MEDIA_DEBUG_LOG("no need to process, type: %{public}d", static_cast<int32_t>(fileType));
                break;
        }
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
            "Handle moving photo edited data file failed, type %{public}d", static_cast<int32_t>(fileType));
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleMovingPhotoVideoFile(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleMovingPhotoVideoFile start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    string videoPath = MovingPhotoFileUtils::GetMovingPhotoVideoPath(assetPath);
    int32_t ret = E_OK;
    if (MediaPureFileUtils::IsFileExists(videoPath)) {
        MEDIA_INFO_LOG("Moving photo video file exist");
        fileAsset->SetPath(videoPath);
        int32_t videoFd = MediaLibraryPhotoOperations::HandleOpenAsset(fileAsset, false, cmd);
        UniqueFd videoFdGuard(videoFd);
        CHECK_AND_RETURN_RET_LOG(videoFdGuard.Get() >= 0, E_ERR, "Open moving photo video file failed");
        ret = TlvUtil::WriteMovingPhotoVideoFileToTlv(tlv, videoFdGuard.Get());
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write moving photo video file to tlv failed");
        fileAsset->SetPath(assetPath);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleMovingPhotoExtraData(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleMovingPhotoExtraData start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    string extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(assetPath);
    int32_t ret = E_OK;
    if (MediaPureFileUtils::IsFileExists(extraDataPath)) {
        MEDIA_INFO_LOG("Moving photo extra file exist");
        ret = TlvUtil::WriteExtraDataFileToTlv(tlv, extraDataPath);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write moving photo extra file to tlv failed");
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandlePhotoEditData(const shared_ptr<FileAsset> &fileAsset,
    const AssetCompressSpec &compressSpec, MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandlePhotoEditData start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    int32_t ret = E_OK;
    for (const auto &fileType : compressSpec.editedDataFiles) {
        switch (fileType) {
            case EditedDataType::EDIT_DATA:
                ret = MediaLibraryPhotoOperations::WriteEditedDataToTlv(assetPath, tlv);
                break;
            case EditedDataType::EDIT_DATA_CAMERA:
                ret = MediaLibraryPhotoOperations::WriteEditedDataCameraToTlv(assetPath, tlv);
                break;
            case EditedDataType::EDIT_DATA_SOURCE_BACK:
                ret = MediaLibraryPhotoOperations::HandleOpenSourceBackFile(fileAsset, cmd, tlv);
                break;
            case EditedDataType::EDIT_DATA_SOURCE:
                ret = MediaLibraryPhotoOperations::HandleOpenSourceFile(fileAsset, cmd, tlv);
                break;
            case EditedDataType::EDIT_DATA_DB_JSON:
                ret = MediaLibraryPhotoOperations::HandleJsonFile(fileAsset, compressSpec.editedDataColumns, tlv);
                break;
            default:
                MEDIA_ERR_LOG("Unsupported edited data file type: %{public}d", static_cast<int32_t>(fileType));
                break;
        }
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
            "Handle edited data file type %{public}d failed", static_cast<int32_t>(fileType));
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleOpenAsset(const shared_ptr<FileAsset> &fileAsset, bool isMovingPhoto,
    MediaLibraryCommand &cmd)
{
    MEDIA_INFO_LOG("HandleOpenAsset start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    int32_t ret = E_ERR;
    string cmdUri = cmd.GetUri().ToString();
    int32_t type = -1;
    GetType(cmdUri, type);
    if (cmdUri.find(PhotoColumn::PHOTO_URI_PREFIX) != string::npos) {
        ret = OpenAsset(fileAsset, MEDIA_FILEMODE_READONLY, MediaLibraryApi::API_10, isMovingPhoto, type);
    } else {
        ret = OpenAsset(fileAsset, MEDIA_FILEMODE_READONLY, cmd.GetApi(), isMovingPhoto, type);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleNormalPhotoAsset(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleNormalPhotoAsset start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    string realPath = assetPath;
#if defined(MEDIALIBRARY_FILE_MGR_SUPPORT) || defined(MEDIALIBRARY_LAKE_SUPPORT)
    realPath = MediaFileAccessUtils::GetAssetRealPath(assetPath);
#endif
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::IsFileExists(realPath), E_ERR, "assetPath is not exist.");
    fileAsset->SetPath(realPath);
    MEDIA_INFO_LOG("Asset file exist");
    int32_t assetFd = MediaLibraryPhotoOperations::HandleOpenAsset(fileAsset, false, cmd);
    UniqueFd assetFdGuard(assetFd);
    CHECK_AND_RETURN_RET_LOG(assetFdGuard.Get() >= 0, E_ERR, "Open asset file failed");
    int32_t ret = TlvUtil::WriteOriginFileToTlv(tlv, realPath, assetFdGuard.Get());
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write asset file to tlv failed");
    fileAsset->SetPath(assetPath);
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleOpenSourceFile(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleOpenSourceFile start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    string sourcePath = MediaEditUtils::GetEditDataSourcePath(assetPath);
    int32_t ret = E_OK;
    if (MediaPureFileUtils::IsFileExists(sourcePath)) {
        MEDIA_INFO_LOG("source file exist");
        fileAsset->SetPath(sourcePath);
        int32_t sourceFd = MediaLibraryPhotoOperations::HandleOpenAsset(fileAsset, false, cmd);
        UniqueFd sourceFdGuard(sourceFd);
        CHECK_AND_RETURN_RET_LOG(sourceFdGuard.Get() > 0, E_ERR, "Open source file failed");
        ret = TlvUtil::WriteSourceFileToTlv(tlv, sourceFdGuard.Get());
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write source file to tlv failed");
        fileAsset->SetPath(assetPath);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleOpenMovingPhotoVideoSourceFile(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleOpenMovingPhotoVideoSourceFile start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    int32_t ret = E_OK;
    string assetPath = fileAsset->GetPath();
    string videoSourcePath = MovingPhotoFileUtils::GetSourceMovingPhotoVideoPath(assetPath);
    if (MediaPureFileUtils::IsFileExists(videoSourcePath)) {
        MEDIA_INFO_LOG("moving photo video source file exist");
        fileAsset->SetPath(videoSourcePath);
        int32_t videoSourceFd = MediaLibraryPhotoOperations::HandleOpenAsset(fileAsset, false, cmd);
        UniqueFd videoSourceFdGuard(videoSourceFd);
        CHECK_AND_RETURN_RET_LOG(videoSourceFdGuard.Get() >= 0, E_ERR, "Open moving photo video source file failed");
        ret = TlvUtil::WriteMovingPhotoVideoSourceFileToTlv(tlv, videoSourceFdGuard.Get());
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write moving photo video source file to tlv failed");
        fileAsset->SetPath(assetPath);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleOpenSourceBackFile(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleOpenSourceBackFile start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    string sourceBackPath = MediaEditUtils::GetEditDataSourceBackPath(assetPath);
    int32_t ret = E_OK;
    if (MediaPureFileUtils::IsFileExists(sourceBackPath)) {
        MEDIA_INFO_LOG("source back file exist");
        fileAsset->SetPath(sourceBackPath);
        int32_t sourceBackFd = MediaLibraryPhotoOperations::HandleOpenAsset(fileAsset, false, cmd);
        UniqueFd sourceBackFdGuard(sourceBackFd);
        CHECK_AND_RETURN_RET_LOG(sourceBackFdGuard.Get() >= 0, E_ERR, "Open source file failed");
        ret = TlvUtil::WriteSourceBackFileToTlv(tlv, sourceBackFdGuard.Get());
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write source back file to tlv failed");
        fileAsset->SetPath(assetPath);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::HandleOpenMovingPhotoVideoSourceBackFile(const shared_ptr<FileAsset> &fileAsset,
    MediaLibraryCommand &cmd, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleOpenMovingPhotoVideoSourceBackFile start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    string assetPath = fileAsset->GetPath();
    int32_t ret = E_OK;
    string videoSourceBackPath = MovingPhotoFileUtils::GetSourceBackMovingPhotoVideoPath(assetPath);
    if (MediaPureFileUtils::IsFileExists(videoSourceBackPath)) {
        MEDIA_INFO_LOG("moving photo video source back file exist");
        fileAsset->SetPath(videoSourceBackPath);
        int32_t videoSourceBackFd = MediaLibraryPhotoOperations::HandleOpenAsset(fileAsset, false, cmd);
        UniqueFd videoSourceFdGuard(videoSourceBackFd);
        CHECK_AND_RETURN_RET_LOG(videoSourceFdGuard.Get() >= 0, E_ERR,
            "Open moving photo video source back file failed");
        ret = TlvUtil::WriteMovingPhotoVideoSourceBackFileToTlv(tlv, videoSourceFdGuard.Get());
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write moving photo video source back file to tlv failed");
        fileAsset->SetPath(assetPath);
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::ProcessPhotoSubTypeForShare(const shared_ptr<FileAsset> &fileAsset)
{
    MEDIA_DEBUG_LOG("ProcessPhotoSubTypeForShare start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    // not support burst photo
    int32_t subtype = fileAsset->GetPhotoSubType();
    if (subtype == static_cast<int32_t>(PhotoSubType::BURST)) {
        fileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::DEFAULT));
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::HandleJsonFile(const shared_ptr<FileAsset> &fileAsset,
    const EditedDataColumn &editedDataColumns, TlvFile tlv)
{
    MEDIA_INFO_LOG("HandleJsonFile start");
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES, "fileAsset is nullptr");
    CHECK_AND_RETURN_RET_LOG(!editedDataColumns.empty(), E_INVALID_VALUES,
        "editedDataColumns is empty for compress asset");
    std::string jsonFilePath = GetAssetCompressJsonPath(to_string(fileAsset->GetId()));
    int32_t ret = ProcessPhotoSubTypeForShare(fileAsset);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Process photo subtype for share failed");
    ret = MediaJsonOperation::MapToJsonFile(fileAsset->GetMemberMap(), editedDataColumns, jsonFilePath);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Generate json file for compress asset failed");
    ret = TlvUtil::WriteJsonDataToTlv(tlv, jsonFilePath);
    bool deleteFileRet = MediaFileUtils::DeleteFileOrFolder(jsonFilePath, true);
    CHECK_AND_PRINT_LOG(deleteFileRet, "Clean json of compress asset file failed");
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Write json data to tlv failed");
    return ret;
}

bool MediaLibraryPhotoOperations::SafeAccumulateSize(int64_t add, int64_t &acc)
{
    CHECK_AND_RETURN_RET_LOG(add <= INT64_MAX - acc, false, "File size overflow");
    acc += add;
    return true;
}

int32_t MediaLibraryPhotoOperations::ProcessFileSizeWithResultSet(const shared_ptr<NativeRdb::ResultSet> &resultSet,
    FileSizeResult &result)
{
    MEDIA_DEBUG_LOG("ProcessFileSizeWithResultSet start");
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "resultSet is null.");
    bool hasDuplicateIds = !result.duplicateIdMap.empty();
    int64_t fileSize = 0;
    result.transcodeTotalSize = 0;
    int64_t transcodeSize = 0;
    string extraDataPath;
    string fileId;
    bool needProcessMovingPhoto = false;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        fileSize = GetInt64Val(MediaColumn::MEDIA_SIZE, resultSet);
        CHECK_AND_RETURN_RET_LOG(fileSize >= 0, E_ERR, "Invalid size value");
        CHECK_AND_RETURN_RET(SafeAccumulateSize(fileSize, result.size), E_ERR);
        fileId = to_string(GetInt32Val(MediaColumn::MEDIA_ID, resultSet));
        MEDIA_DEBUG_LOG("fileId: %{public}s, file size: %{public}" PRIu64 " bytes", fileId.c_str(), fileSize);
        if (GetInt32Val(PhotoColumn::MEDIA_TYPE, resultSet) == static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO)) {
            result.validIds.erase(std::remove(result.validIds.begin(), result.validIds.end(), fileId),
                result.validIds.end());
        }
        transcodeSize = GetInt64Val(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE, resultSet);
        CHECK_AND_RETURN_RET_LOG(transcodeSize >= 0, E_ERR, "Invalid transcode size value");
        CHECK_AND_RETURN_RET(SafeAccumulateSize(transcodeSize, result.transcodeTotalSize), E_ERR);
        needProcessMovingPhoto =
            GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet) == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
            GetInt32Val(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, resultSet) ==
            static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY);
        if (needProcessMovingPhoto) {
            extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(
                GetStringVal(PhotoColumn::MEDIA_FILE_PATH, resultSet));
            result.movingPhotoExtraDataFiles.push_back(extraDataPath);
        }
        CHECK_AND_CONTINUE(hasDuplicateIds);
        CHECK_AND_CONTINUE(result.duplicateIdMap.count(fileId) > 0);
        for (int32_t i = 0; i < result.duplicateIdMap.at(fileId); ++i) {
            CHECK_AND_RETURN_RET(SafeAccumulateSize(fileSize, result.size), E_ERR);
            CHECK_AND_RETURN_RET(SafeAccumulateSize(transcodeSize, result.transcodeTotalSize), E_ERR);
            CHECK_AND_EXECUTE(!needProcessMovingPhoto, result.movingPhotoExtraDataFiles.push_back(extraDataPath));
        }
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::GetFileSizeByIds(FileSizeResult &result)
{
    MEDIA_DEBUG_LOG("GetFileSizeByIds start");
    result.size = 0;
    CHECK_AND_RETURN_RET_LOG(!result.validIds.empty(), E_INVALID_VALUES, "validIds is empty");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "rdbStore is null");
    vector<string> queryColumns = { MediaColumn::MEDIA_SIZE, PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_TYPE,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE,
        MediaColumn::MEDIA_ID };
    AbsRdbPredicates predicates = AbsRdbPredicates(PhotoColumn::PHOTOS_TABLE);
    predicates.In(MediaColumn::MEDIA_ID, result.validIds);
    auto resultSet = rdbStore->Query(predicates, queryColumns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "resultSet is null.");
    int32_t ret = ProcessFileSizeWithResultSet(resultSet, result);
    if (ret != E_OK) {
        resultSet->Close();
        return ret;
    }
    resultSet->Close();
    MEDIA_INFO_LOG("GetFileSizeByIds end, total size: %{public}" PRIu64 " bytes", result.size);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ProcessEditDataSizeWithResultSet(const shared_ptr<NativeRdb::ResultSet> &resultSet,
    FileSizeResult &result)
{
    MEDIA_DEBUG_LOG("ProcessEditDataSizeWithResultSet start");
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "resultSet is null.");
    bool hasDuplicateIds = !result.duplicateIdMap.empty();
    int64_t editdataSize = 0;
    string fileId;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        editdataSize = GetInt64Val(PhotoExtColumn::EDITDATA_SIZE, resultSet);
        CHECK_AND_RETURN_RET_LOG(editdataSize >= 0, E_ERR, "Invalid size value");
        CHECK_AND_RETURN_RET(SafeAccumulateSize(editdataSize, result.totalEditDataSize), E_ERR);
        CHECK_AND_CONTINUE(hasDuplicateIds);
        fileId = to_string(GetInt32Val(PhotoExtColumn::PHOTO_ID, resultSet));
        MEDIA_DEBUG_LOG("fileId: %{public}s, editdataSize: %{public}" PRIu64 " bytes", fileId.c_str(), editdataSize);
        CHECK_AND_CONTINUE(result.duplicateIdMap.count(fileId) > 0);
        for (int32_t i = 0; i < result.duplicateIdMap.at(fileId); ++i) {
            CHECK_AND_RETURN_RET(SafeAccumulateSize(editdataSize, result.totalEditDataSize), E_ERR);
        }
    }
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::GetEditDataSizeByIds(FileSizeResult &result)
{
    MEDIA_DEBUG_LOG("GetEditDataSizeByIds start");
    result.totalEditDataSize = 0;
    CHECK_AND_RETURN_RET_INFO_LOG(!result.validIds.empty(), E_OK, "validIds is empty");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "RdbStore is null");

    NativeRdb::AbsRdbPredicates predicates(PhotoExtColumn::PHOTOS_EXT_TABLE);
    predicates.In(PhotoExtColumn::PHOTO_ID, result.validIds);
    std::vector<std::string> columns = { PhotoExtColumn::EDITDATA_SIZE, PhotoExtColumn::PHOTO_ID };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "resultSet is null.");
    int32_t ret = ProcessEditDataSizeWithResultSet(resultSet, result);
    if (ret != E_OK) {
        resultSet->Close();
        return ret;
    }
    resultSet->Close();
    MEDIA_INFO_LOG("GetEditDataSizeByIds end, size: %{public}" PRIu64 " bytes", result.totalEditDataSize);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::GetSizeByFiles(const std::vector<std::string> &filePaths, int64_t &size)
{
    MEDIA_DEBUG_LOG("GetSizeByFiles start");
    size = 0;
    CHECK_AND_RETURN_RET_LOG(!filePaths.empty(), E_INVALID_VALUES, "filePaths is empty");
    size_t fileSize = 0;
    for (const auto &filePath : filePaths) {
        CHECK_AND_CONTINUE_ERR_LOG(MediaPureFileUtils::IsFileExists(filePath), "File not exist: %{public}s",
            DfxUtils::GetSafePath(filePath).c_str());
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::GetFileSize(filePath, fileSize), E_ERR,
            "Get file size failed: %{public}s", DfxUtils::GetSafePath(filePath).c_str());
        CHECK_AND_RETURN_RET_LOG(fileSize <= INT64_MAX, E_ERR, "File size overflow");
        CHECK_AND_RETURN_RET(SafeAccumulateSize(static_cast<int64_t>(fileSize), size), E_ERR);
    }
    MEDIA_INFO_LOG("GetSizeByFiles end, total size: %{public}" PRIu64 " bytes", size);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::GetCompressAssetSize(const std::vector<std::string> &uris, int64_t &size)
{
    MEDIA_INFO_LOG("GetCompressAssetSize start");
    size = 0;
    CHECK_AND_RETURN_RET_LOG(!uris.empty(), E_INVALID_VALUES, "uris is empty");
    string id;
    FileSizeResult result;
    std::unordered_set<std::string> idSet;
    for (const auto &uri : uris) {
        id = MediaFileUtils::GetIdFromUri(uri);
        CHECK_AND_RETURN_RET_LOG(!uri.empty() && MediaLibraryDataManagerUtils::IsNumber(id), E_INVALID_URI,
            "Invalid uri: %{public}s", uri.c_str());
        result.validIds.push_back(id);
        CHECK_AND_EXECUTE(idSet.insert(id).second, result.duplicateIdMap[id]++);
    }
    int32_t ret = GetFileSizeByIds(result);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Get total file size by ids failed");

    ret = GetEditDataSizeByIds(result);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Get total edit data size by ids failed");

    // enable process transcode file size when it is included in editdata_size
    if (PROCESS_TRANSCODE_SIZE) {
        CHECK_AND_RETURN_RET_LOG(result.totalEditDataSize > result.transcodeTotalSize, E_ERR,
            "Invalid edit data size value");
        result.totalEditDataSize -= result.transcodeTotalSize;
    }
    CHECK_AND_RETURN_RET_LOG(result.validIds.size() <= INT64_MAX / FIXED_PADDING_BYTES, E_ERR,
        "Padding size overflow");
    int64_t sumSize = static_cast<int64_t>(FIXED_PADDING_BYTES * result.validIds.size());
    CHECK_AND_RETURN_RET(SafeAccumulateSize(result.totalEditDataSize, sumSize), E_ERR);
    CHECK_AND_RETURN_RET(SafeAccumulateSize(result.size, sumSize), E_ERR);
    size = sumSize;
    if (!result.movingPhotoExtraDataFiles.empty()) {
        int64_t totalExtraDataSize = 0;
        ret = GetSizeByFiles(result.movingPhotoExtraDataFiles, totalExtraDataSize);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Calculate moving photo extra data size failed");
        CHECK_AND_RETURN_RET_LOG(size > totalExtraDataSize, E_ERR, "Invalid size value");
        size -= totalExtraDataSize;
    }
    MEDIA_INFO_LOG("GetCompressAssetSize end, total size: %{public}" PRIu64 " bytes", size);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SetExtraDataVersion(const int32_t fileId, const uint32_t version)
{
    if (version < static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_8) ||
        version > static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_9)) {
        MEDIA_ERR_LOG("version: %{public}d is invalid.", version);
        return E_ERR;
    }
    MEDIA_INFO_LOG("livePhoto4d:start SetExtraDataVersion, fileId:%{public}d", fileId);

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "livePhoto4d:RdbStore is null");
    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
    std::vector<std::string> columns = {PhotoColumn::PHOTO_ID, PhotoColumn::PHOTO_SUBTYPE,
        PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_ORIGINAL_SUBTYPE,
        PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, MediaColumn::MEDIA_FILE_PATH, PhotoColumn::PHOTO_STORAGE_PATH};
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "livePhoto4d:failed to query photo.");
    CHECK_AND_RETURN_RET_LOG(resultSet->GoToNextRow() == NativeRdb::E_OK, E_ERR,
        "livePhoto4d:resultSet GoToNextRow failed.");
    int32_t subtype = GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet);
    int32_t effectMode = GetInt32Val(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, resultSet);
    int32_t originalSubtype = GetInt32Val(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, resultSet);
    bool isMovingPhoto = MovingPhotoFileUtils::IsMovingPhoto(subtype, effectMode, originalSubtype);
    MEDIA_INFO_LOG("livePhoto4d:SetExtraDataVersion isMovingPhoto:%{public}d", isMovingPhoto);

    if (!isMovingPhoto || MovingPhotoFileUtils::IsGraffiti(subtype, originalSubtype)) {
        MEDIA_ERR_LOG("The asset is not moving photo.");
        return E_ERR;
    }

    // 区分：moving photo && live photo
    auto filePath = GetStringVal(PhotoColumn::MEDIA_FILE_PATH, resultSet);
    auto storagePath = GetStringVal(PhotoColumn::PHOTO_STORAGE_PATH, resultSet);
    if (MovingPhotoFileUtils::IsLivePhotoAsset(storagePath)) {
        MEDIA_INFO_LOG("live photo begin.");
        return MovingPhotoFileUtils::ModifyExtraDataVersion(storagePath, version);
    }
    MEDIA_INFO_LOG("moving photo begin.");
    std::string extraPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(filePath);
    return MovingPhotoFileUtils::ModifyExtraDataVersion(extraPath, version);
}

static int32_t UpdateCmdAndRefreshAlbum(MediaLibraryCommand &cmd)
{
    int32_t updateRows = -1;
    AccurateRefresh::AssetAccurateRefresh assetRefresh;
    int32_t ret = assetRefresh.Update(cmd, updateRows);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK && updateRows > 0, E_HAS_DB_ERROR,
        "AssetRefresh update failed, ret:%{public}d, updateRows:%{public}d", ret, updateRows);
    assetRefresh.RefreshAlbum();
    assetRefresh.Notify();
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SetLivePhoto4dStatus(const int32_t fileId, const int32_t livePhoto4dStatus,
    const std::string &livePhoto4dLatestPair)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "RdbStore is null");

    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
    predicates.EqualTo(PhotoColumn::MEDIA_TYPE, static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE));
    auto resultSet = rdbStore->Query(predicates,
        {PhotoColumn::MEDIA_TYPE});
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "livePhoto4d:failed to query photo.");
    CHECK_AND_RETURN_RET_LOG(resultSet->GoToNextRow() == NativeRdb::E_OK, E_ERR,
        "livePhoto4d:the asset must be image type");

    NativeRdb::ValuesBucket values;
    values.Put(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, livePhoto4dStatus);
    if (!livePhoto4dLatestPair.empty()) {
        values.Put(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, livePhoto4dLatestPair);
    }
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(Media::MediaColumn::MEDIA_ID, to_string(fileId));
    int32_t ret = UpdateCmdAndRefreshAlbum(cmd);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "livePhoto4d:update live photo 4d status failed, ret:%{public}d", ret);
    if (MediaFileUtils::IsLivePhoto4dEffect(livePhoto4dStatus)) {
        ret = SetExtraDataVersion(fileId, static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_8));
    }
    return ret;
}

int32_t MediaLibraryPhotoOperations::UpdateAssetPathInSubmitExistFile(int32_t fileId, std::string &path)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
    ValuesBucket values;
    values.Put(MediaColumn::MEDIA_FILE_PATH, path);
    values.Put(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyType::TYPE_NEW));
    return MediaLibraryRdbStore::UpdateWithDateTime(values, predicates);
}

int32_t MediaLibraryPhotoOperations::SubmitExistFileDBRecordExecute(MediaLibraryCommand& cmd,
    const shared_ptr<FileAsset>& fileAsset, const string& cachePath)
{
    string assetPath;
    int32_t subtype;
    int32_t id;
    bool isEdit;
    (void)cachePath; // cachepath空判断
    int32_t checkResult = ValidateAndExtractFileAssetParams(cmd, fileAsset, assetPath, subtype, id, isEdit);
    CHECK_AND_RETURN_RET_LOG(checkResult == E_OK, E_FILE_OPER_FAIL,
        "Failed to ValidateAndExtractFileAssetParams, errCode: %{public}d", checkResult);
    // override path
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(cmd.GetValueBucket(), CONST_IMPORT_CACHE_FILE_PATH,
        assetPath), E_FAIL, "Failed to get cache asset path");

    std::string val = cmd.GetQuerySetParam(SET_LOCATION_KEY);
    bool isWriteGpsAdvanced = val == SET_LOCATION_VALUE;

    val = cmd.GetQuerySetParam(IS_ORIGINAL_IMAGE_RESOURCE);
    bool isOriginalImageResource = val == ORIGINAL_IMAGE_RESOURCE;
    // 更新数据库的bucketnum相关内容 避免遗漏

    UpdateAssetPathInSubmitExistFile(id, assetPath);
    if (isWriteGpsAdvanced) {
        MultiStagesPhotoCaptureManager::UpdateLocation(cmd.GetValueBucket(), true, assetPath, id);
    }
    ScanFile(assetPath, false, true, true);
    MEDIA_INFO_LOG("SubmitExistFileDBRecordExecute success, isWriteGpsAdvanced: %{public}d.", isWriteGpsAdvanced);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::SubmitExistFileDBRecord(MediaLibraryCommand& cmd)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::SubmitExistFileDBRecord");

    if (IsSetEffectMode(cmd)) {
        return SubmitEffectModeExecute(cmd);
    }
    const ValuesBucket& values = cmd.GetValueBucket();
    string fileName;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, CONST_CACHE_FILE_NAME, fileName),
        E_INVALID_VALUES, "Failed to get fileName");
    string assetPath;
    CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(cmd.GetValueBucket(), CONST_IMPORT_CACHE_FILE_PATH,
        assetPath), E_FAIL, "Failed to get cache asset path");
    int32_t fileIdDB = -1;
    int32_t ret = GetFileIdByPathFromDB(assetPath, fileIdDB);
    CHECK_AND_RETURN_RET_LOG(fileIdDB <= 0 && ret == E_OK, E_FAIL, "Already have asset record %{public}d", ret);

    int32_t id = 0;
    if (fileIdDB <= 0 && !MediaValuesBucketUtils::GetInt(values, PhotoColumn::MEDIA_ID, id)) {
        string displayName;
        CHECK_AND_RETURN_RET_LOG(MediaValuesBucketUtils::GetString(values, PhotoColumn::MEDIA_NAME, displayName),
            E_INVALID_VALUES, "Failed to get displayName");
        CHECK_AND_RETURN_RET_LOG(
            MediaFileUtils::GetExtensionFromPath(displayName) == MediaFileUtils::GetExtensionFromPath(fileName),
            E_INVALID_VALUES, "DisplayName Mismatches Extension Of Cache File Name");
        ValuesBucket reservedValues = values;
        id = CreateV10(cmd);
        CHECK_AND_RETURN_RET_LOG(id > 0, E_FAIL, "Failed to Create Asset");
        cmd.SetValueBucket(reservedValues);
    }
    if (fileIdDB > 0) {
        id = fileIdDB;
    }
    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::MEDIA_TIME_PENDING, PhotoColumn::MEDIA_DATE_TRASHED,
        PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_OWNER_ALBUM_ID,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, PhotoColumn::PHOTO_ID };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(id), OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES,
        "Failed to FileAsset, fileId=%{public}d", id);
    string cachePath = "";
    int32_t errCode = SubmitExistFileDBRecordExecute(cmd, fileAsset, cachePath);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "Failed to submit cache, fileId:%{public}d", id);
    return id;
}

int32_t MediaLibraryPhotoOperations::GetFileIdByPathFromDB(std::string &path, int32_t &fileId)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_RDB_STORE_NULL, "RdbStore is null.");
    NativeRdb::AbsRdbPredicates predicates = NativeRdb::AbsRdbPredicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_FILE_PATH, path);
    auto resultSet = rdbStore->Query(predicates, {PhotoColumn::MEDIA_ID});
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_RESULT_SET_NULL, "rs is null");
    if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        fileId = GetInt32Val(PhotoColumn::MEDIA_ID, resultSet);
        MEDIA_DEBUG_LOG("GetFileIdByPathFromDB fileId %{public}d", fileId);
    }
    resultSet->Close();
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::AddFiltersToExistPhoto(const std::string &inputPath,
    const std::string &outputPath, EditdataOperation &operation, const std::string &photoStatus)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::AddFiltersToExistPhoto");
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} "
        "AddFiltersToExistPhoto InputPath: %{public}s, OutputPath: %{public}s",
        MLOG_TAG, __FUNCTION__, __LINE__,
        MediaPathUtils::DesensitizePath(inputPath).c_str(), MediaPathUtils::DesensitizePath(outputPath).c_str());
    size_t lastSlash = outputPath.rfind('/');
    CHECK_AND_RETURN_RET_LOG(lastSlash != string::npos && outputPath.size() > (lastSlash + 1), E_INVALID_VALUES,
        "Failed to check outputPath: %{public}s", outputPath.c_str());
    string tempOutputPath = outputPath.substr(0, lastSlash) +
        "/filters_" + photoStatus + outputPath.substr(lastSlash + 1);
    int32_t ret = MediaFileUtils::CreateAsset(tempOutputPath);
    CHECK_AND_RETURN_RET_LOG(ret == E_SUCCESS || ret == E_FILE_EXIST, E_HAS_FS_ERROR,
        "Failed To Create Temp Filters File %{private}s", tempOutputPath.c_str());
    tracer.Start("MediaChangeEffect::TakeEffect");
    string mimeType = MimeTypeUtils::GetMimeTypeFromExtension(MediaFileUtils::GetExtensionFromPath(outputPath));
    ret = MediaChangeEffect::TakeEffect(inputPath, tempOutputPath, operation, PACKOPTION_FULL_QUALITY);
    tracer.Finish();
    size_t size = 0;
    if (ret != E_OK || (MediaFileUtils::GetFileSize(tempOutputPath, size) && size == 0)) {
        HILOG_COMM_ERROR("%{public}s:{%{public}s:%{public}d} ToExistPhoto, TakeEffect Error. ret = %{public}d",
            MLOG_TAG, __FUNCTION__, __LINE__, ret);
        CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(tempOutputPath),
            "Failed to delete temp filters file, errno: %{public}d", errno);
        return E_ERR;
    }

    if (MediaPureFileUtils::IsFileExists(outputPath)) {
        HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} org file path: %{private}s exists, replace photo",
            MLOG_TAG, __FUNCTION__, __LINE__, outputPath.c_str());
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::DeleteFile(outputPath), E_OK,
            "Failed to delete temp filters file, errno: %{public}d", errno);
    }

    ret = rename(tempOutputPath.c_str(), outputPath.c_str());
    if (ret < 0) {
        MEDIA_ERR_LOG("Failed To Rename Temp Filters File, Ret: %{public}d, errno: %{public}d", ret, errno);
        CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(tempOutputPath),
            "Failed to delete temp filters file, errno: %{public}d", errno);
        return ret;
    }
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} AddFiltersToExistPhoto Finish",
        MLOG_TAG, __FUNCTION__, __LINE__);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ApplyEditEffectToFile(int32_t curBucketNum, const std::string &fileName)
{
    const std::string ROOT_MEDIA_ORG_DIR = MediaPathUtils::GetDir(MediaPathType::CLOUD_PHOTO, AdaptAccount::YES);
    const std::string EDITDATA_FILE_NAME = "editdata";
    const std::string EDITDATA_CAMERA_FILE_NAME = "editdata_camera";
    const std::string SOURCE_FILE_PREFIX_NAME = "source";
    const std::string ROOT_MEDIA_EDIT_DIR =
        MediaPathUtils::GetDir(MediaPathType::CLOUD_EDIT_DATA_PHOTO, AdaptAccount::YES);

    // 基于原图、编辑数据生成效果图 此时原图恢复后需要重新直接不更名扫描
    std::string extension = MediaPathUtils::GetExtension(fileName);
    std::string effectFolder = ROOT_MEDIA_ORG_DIR + std::to_string(curBucketNum);
    std::string effectFolderFile = effectFolder + SLASH_STR + fileName; // 编辑过 原图目录放的效果图
    std::string editBucketFolder = ROOT_MEDIA_EDIT_DIR + std::to_string(curBucketNum) +
        SLASH_STR + fileName; // 编辑文件目录名 包含editdata extraData source.jpg~heic source.mp4
    std::string editDataFile = editBucketFolder + SLASH_STR + EDITDATA_FILE_NAME;
    std::string editCameraDataFile = editBucketFolder + SLASH_STR + EDITDATA_CAMERA_FILE_NAME;
    std::string editOriginFile = editBucketFolder + SLASH_STR + SOURCE_FILE_PREFIX_NAME + DOT_STR + extension;
    // std::string editOriginMovingPhotoVideo = editBucketFolder + SLASH_STR + SOURCE_FILE_VIDEO_NAME;
    if (MediaPureFileUtils::IsFileExists(editDataFile)) {
        string editData;
        CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editDataFile, editData) == E_OK, E_HAS_FS_ERROR,
            "Failed To Read editdata, Path:%{public}s", editDataFile.c_str());
        MEDIA_DEBUG_LOG("ApplyEditEffectToFile EDITDATA: %{public}s", editData.c_str());
        const string RESTORE_STATUS = "restore";
        EditdataOperation operation {editData, MediaEditUtils::IsCameraEditDataPath(editDataFile)};
        CHECK_AND_RETURN_RET_LOG(
            AddFiltersToExistPhoto(editOriginFile, effectFolderFile, operation, RESTORE_STATUS) == E_OK,
            E_FAIL, "Failed To Add Filters To Photo");
    } else if (MediaPureFileUtils::IsFileExists(editCameraDataFile)) {
        string editCameraData;
        CHECK_AND_RETURN_RET_LOG(ReadEditdataFromFile(editCameraDataFile, editCameraData) == E_OK, E_HAS_FS_ERROR,
            "Failed To Read editCameraData, Path:%{public}s", editCameraDataFile.c_str());
        MEDIA_DEBUG_LOG("ApplyEditEffectToFile EDITDATACAMERA: %{public}s", editCameraData.c_str());
        const string RESTORE_STATUS = "restore";
        EditdataOperation operation {editCameraData, MediaEditUtils::IsCameraEditDataPath(editCameraDataFile)};
        CHECK_AND_RETURN_RET_LOG(
            AddFiltersToExistPhoto(editOriginFile, effectFolderFile, operation, RESTORE_STATUS) == E_OK,
            E_FAIL, "Failed To Add Filters editCameraData To Photo");
    }

    int32_t fileId = -1;
    int32_t ret = GetFileIdByPathFromDB(effectFolderFile, fileId);
    CHECK_AND_RETURN_RET_LOG(fileId > 0 && ret == E_OK, E_FAIL, "Failed To Get Asset Record %{public}d", ret);
    vector<string> columns = { PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::MEDIA_TIME_PENDING, PhotoColumn::MEDIA_DATE_TRASHED,
        PhotoColumn::PHOTO_EDIT_TIME, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_OWNER_ALBUM_ID,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, PhotoColumn::PHOTO_ID };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(
        PhotoColumn::MEDIA_ID, to_string(fileId), OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, E_INVALID_VALUES,
        "Failed to FileAsset, FileId:%{public}d", fileId);
    MediaLibraryObjectUtils::ScanFileAsync(effectFolderFile, to_string(fileAsset->GetId()), MediaLibraryApi::API_10);
    return E_OK;
}

int32_t MediaLibraryPhotoOperations::ScanExistFileRecord(int32_t fileId, const std::string &path)
{
    ScanFile(path, false, true, true);
    return E_OK;
}
static void HandleThumbFiles(AsyncTaskData *data)
{
    CHECK_AND_RETURN_LOG(data != nullptr, "data is nullptr");
    auto *taskData = static_cast<DownloadThumbData *>(data);
    for (const auto &downloadThumbInfo : taskData->downloadThumbInfos_) {
        if (downloadThumbInfo.isDownloadLcd) {
            MediaLibraryPhotoOperations::StoreThumbnailSizeAndTime(downloadThumbInfo.fileId, downloadThumbInfo.path);
            continue;
        }
        MediaLibraryPhotoOperations::StoreThumbnailSize(downloadThumbInfo.fileId, downloadThumbInfo.path);
    }
}

void MediaLibraryPhotoOperations::StoreThumbnailInfoAsync(const std::vector<DownloadThumbInfo> &downloadThumbInfos)
{
    shared_ptr<MediaLibraryAsyncWorker> asyncWorker = MediaLibraryAsyncWorker::GetInstance();
    CHECK_AND_RETURN_LOG(asyncWorker != nullptr, "failed to get asyncWorker");
    auto *taskData = new (std::nothrow) DownloadThumbData(downloadThumbInfos);
    CHECK_AND_RETURN_LOG(taskData != nullptr, "failed to alloc async data forDownloadThumbData");
    auto thumbFilesTask = make_shared<MediaLibraryAsyncTask>(HandleThumbFiles, taskData);
    CHECK_AND_RETURN_LOG(thumbFilesTask != nullptr, "Failed to create async task");
    asyncWorker->AddTask(thumbFilesTask, true);
}

std::string MediaLibraryPhotoOperations::GetLivePhotoCachePathById(const std::string &fileId)
{
    MEDIA_DEBUG_LOG("GetLivePhotoCachePathById start, fileId: %{public}s", fileId.c_str());
    vector<string> columns = { PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::PHOTO_SUBTYPE,
        PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, PhotoColumn::MOVING_PHOTO_EFFECT_MODE };
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID, fileId,
        OperationObject::FILESYSTEM_PHOTO, columns);
    CHECK_AND_RETURN_RET_LOG(fileAsset != nullptr, "", "Failed to get FileAsset from db");
    bool isMovingPhoto = MovingPhotoFileUtils::IsMovingPhoto(fileAsset->GetPhotoSubType(),
        fileAsset->GetMovingPhotoEffectMode(), fileAsset->GetOriginalSubType());
    CHECK_AND_RETURN_RET_LOG(isMovingPhoto, "", "not moving photo");
    return MovingPhotoFileUtils::GetLivePhotoCachePath(fileAsset->GetPath());
}

static int32_t GetAlbumTypeSubTypeLPathById(const string &albumId, PhotoAlbumType &type, PhotoAlbumSubType &subType,
    std::string &lPath)
{
    MEDIA_DEBUG_LOG("GetAlbumTypeSubTypeLPathById start, albumId: %{public}s", albumId.c_str());
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, albumId);
    vector<string> columns = { PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumColumns::ALBUM_SUBTYPE,
        PhotoAlbumColumns::ALBUM_LPATH };
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_INVALID_ARGUMENTS, "QueryWithFilter resultSet is null");
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        resultSet->Close();
        MEDIA_ERR_LOG("album id is not exist, albumId: %{public}s", albumId.c_str());
        return E_INVALID_ARGUMENTS;
    }
    type = static_cast<PhotoAlbumType>(GetInt32Val(PhotoAlbumColumns::ALBUM_TYPE, resultSet));
    subType = static_cast<PhotoAlbumSubType>(GetInt32Val(PhotoAlbumColumns::ALBUM_SUBTYPE, resultSet));
    lPath = GetStringVal(PhotoAlbumColumns::ALBUM_LPATH, resultSet);
    resultSet->Close();
    return E_SUCCESS;
}

void MediaLibraryPhotoOperations::ProcessAlbumIdInCreate(FileAsset &fileAsset, MediaLibraryCommand &cmd)
{
    MEDIA_DEBUG_LOG("ProcessAlbumIdInCreate start");
    std::string albumId;
    ValuesBucket &values = cmd.GetValueBucket();
    MediaValuesBucketUtils::GetString(values, PhotoColumn::PHOTO_OWNER_ALBUM_ID, albumId);
    CHECK_AND_RETURN_LOG(!albumId.empty(), "AlbumId is empty");

    PhotoAlbumType type;
    PhotoAlbumSubType subType;
    std::string lPath;
    CHECK_AND_RETURN_LOG(GetAlbumTypeSubTypeLPathById(albumId, type, subType, lPath) == E_SUCCESS, "invalid album id");
    if (type == PhotoAlbumType::SOURCE && subType == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER) {
        std::string dir = PhotoFileUtils::GetFileManagerDirFromLPath(lPath);
        CHECK_AND_RETURN_LOG(!dir.empty(), "Failed to get file manager dir from lPath: %{public}s", lPath.c_str());
        std::string displayName = fileAsset.GetDisplayName();
        CHECK_AND_RETURN_LOG(!displayName.empty(), "DisplayName is empty");
        std::string storagePath = dir + displayName;
        MEDIA_INFO_LOG("Create photo in file manager album, storagePath: %{public}s",
            MediaPathUtils::DesensitizePath(storagePath).c_str());
        fileAsset.SetStoragePath(storagePath);
        fileAsset.SetFileSourceType(static_cast<int32_t>(FileSourceType::FILE_MANAGER));
    }
}

int32_t MediaLibraryPhotoOperations::NotifyAssetSended(const std::string &uri, ServiceShareType type)
{
    CHECK_AND_RETURN_RET_LOG(!uri.empty(), E_ERR, "Invalid uri");
    std::string id = MediaFileUtils::GetIdFromUri(uri);
    MEDIA_INFO_LOG("NotifyAssetSended id: %{public}s", id.c_str());
    std::string tempFilePath;
    switch (type) {
        case ServiceShareType::ASSET_LEVEL:
            tempFilePath = MediaLibraryAssetOperations::GetAssetCompressCachePath(id);
            break;
        case ServiceShareType::NON_ASSET_LEVEL:
            tempFilePath = MediaLibraryPhotoOperations::GetLivePhotoCachePathById(id);
            break;
        default:
            MEDIA_ERR_LOG("Unsupported type: %{public}d", static_cast<int32_t>(type));
            return E_ERR;
    }
    if (!tempFilePath.empty() && MediaPureFileUtils::IsFileExists(tempFilePath)) {
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::DeleteFile(tempFilePath), E_ERR,
            "NotifyAssetSended delete file failed, tempFilePath: %{public}s",
            DfxUtils::GetSafePath(tempFilePath).c_str());
        MEDIA_DEBUG_LOG("NotifyAssetSended delete file success, tempFilePath: %{public}s",
            DfxUtils::GetSafePath(tempFilePath).c_str());
    }
    return E_OK;
}

void MediaLibraryPhotoOperations::BatchStoreThumbnailSize(const vector<pair<string, string>>& photoIdPathList)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryPhotoOperations::BatchStoreThumbnailSize");
    CHECK_AND_RETURN_LOG(!photoIdPathList.empty(), "photoIdPathList is empty!");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Medialibrary rdbStore is nullptr!");

    string valuesSql;
    for (const auto& [photoId, photoPath] : photoIdPathList) {
        string thumbnailDir {photoPath};
        if (!ConvertPhotoPathToThumbnailDirPath(thumbnailDir)) {
            MEDIA_ERR_LOG("Failed to get thumbnail dir path! file id: %{public}s", photoId.c_str());
            continue;
        }
        uint64_t photoThumbnailSize = GetFolderSize(thumbnailDir);
        if (!valuesSql.empty()) {
            valuesSql += ", ";
        }
        valuesSql += "(" + photoId + ", " + to_string(photoThumbnailSize) + ")";
    }

    CHECK_AND_RETURN_LOG(!valuesSql.empty(), "valuesSql is empty!");
    string sql = "INSERT INTO " + PhotoExtColumn::PHOTOS_EXT_TABLE + " (" +
        PhotoExtColumn::PHOTO_ID + ", " + PhotoExtColumn::THUMBNAIL_SIZE + ") VALUES " + valuesSql +
        " ON CONFLICT(" + PhotoExtColumn::PHOTO_ID + ")" +
        " DO UPDATE SET " + PhotoExtColumn::THUMBNAIL_SIZE + " = excluded." + PhotoExtColumn::THUMBNAIL_SIZE;

    int32_t ret = rdbStore->ExecuteSql(sql);
    CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK,
        "Failed to execute batch sql, total size: %{public}zu, error code: %{public}d", photoIdPathList.size(), ret);
}

void MediaLibraryPhotoOperations::HandleIllegalKey(DataShare::DataSharePredicates &predicates)
{
    auto &items = predicates.GetOperationList();
    static const std::regex KEY_PATTERN("^[a-z_0-9]+$");
    for (auto &item : items) {
        CHECK_AND_CONTINUE_ERR_LOG(!item.singleParams.empty(), "SingeParams is empty");
        std::string key = static_cast<string>(item.GetSingle(0));
        if (key.empty()) {
            continue;
        }
        if (!std::regex_match(key, KEY_PATTERN)) {
            string bundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
            MEDIA_INFO_LOG("Invalid key, bundlename: %{public}s, key: %{public}s", bundleName.c_str(), key.c_str());
            DfxManager::GetInstance()->HandleInvalidKey(bundleName, key);
        }
    }
}

int32_t MediaLibraryPhotoOperations::FilterSharedAssets(std::vector<std::string> &fileIds, bool excludeShared)
{
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), E_ERR, "FilterSharedAssets fileIds is empty");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "FilterSharedAssets Failed to get rdbStore.");

    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.In(PhotoColumn::MEDIA_ID, fileIds);
    predicates.EqualTo(PhotoColumn::PHOTO_IS_SHARED,
        std::to_string(static_cast<int32_t>(excludeShared ? PhotoSharedType::NOT_SHARED : PhotoSharedType::SHARED)));

    std::vector<std::string> columns = { PhotoColumn::MEDIA_ID };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "FilterSharedAssets query failed");

    std::vector<std::string> filteredFileIds;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t fileId = GetInt32Val(PhotoColumn::MEDIA_ID, resultSet);
        filteredFileIds.push_back(std::to_string(fileId));
    }
    resultSet->Close();

    fileIds.swap(filteredFileIds);
    MEDIA_INFO_LOG("FilterSharedAssets excludeShared=%{public}d, after=%{public}zu",
        excludeShared, fileIds.size());
    return E_OK;
}
} // namespace Media
} // namespace OHOS
//LCOV_EXCL_STOP