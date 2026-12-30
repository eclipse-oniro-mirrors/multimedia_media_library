/*
 * Copyright (C) 2021-2024 Huawei Device Co., Ltd.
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

#define MLOG_TAG "MediaLibraryManager"

#include "media_library_manager.h"

#include <charconv>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <map>
#include <unordered_set>
#include <unistd.h>

#include "accesstoken_kit.h"
#include "directory_ex.h"
#include "iservice_registry.h"
#include "os_account_manager.h"
#include "media_asset_rdbstore.h"
#include "media_common_client.h"
#include "media_file_uri.h"
#include "media_file_utils.h"
#include "media_string_utils.h"
#include "media_uri_utils.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "medialibrary_manager_notify_observer_manager.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_tracer.h"
#include "medialibrary_type_const.h"
#include "media_app_uri_permission_column.h"
#include "media_app_uri_sensitive_column.h"
#include "media_library_tab_old_photos_client.h"
#include "post_proc.h"
#include "permission_utils.h"
#include "result_set_utils.h"
#include "system_ability_definition.h"
#include "thumbnail_const.h"
#include "userfilemgr_uri.h"
#include "data_secondary_directory_uri.h"
#include "medialibrary_business_code.h"
#include "user_inner_ipc_client.h"
#include "photo_album_column.h"
#include "add_visit_count_vo.h"
#include "create_asset_vo.h"
#include "get_result_set_from_db_vo.h"
#include "get_moving_photo_date_modified_vo.h"
#include "get_uri_from_filepath_vo.h"
#include "get_filepath_from_uri_vo.h"
#include "close_asset_vo.h"
#include "get_result_set_from_photos_extend_vo.h"
#include "get_albums_lpath_by_ids_vo.h"
#include "query_albums_vo.h"
#include "retain_cloud_media_asset_vo.h"
#include "delete_albums_vo.h"
#include "create_album_vo.h"
#include "trash_photos_vo.h"
#include "delete_photos_vo.h"
#include "change_request_move_assets_vo.h"
#include "album_get_assets_vo.h"
#include "image_source.h"
#include "js_interface_helper.h"
#include "media_path_utils.h"
#include "thumbnail_manager.h"
#include "moving_photo_file_utils.h"
#include "single_file_moving_photo_utils.h"
#include "get_assets_vo.h"
#include "batch_update_metadata_modified_vo.h"
#include "set_photo_critical_vo.h"
#include "get_assets_analysis_metadata_vo.h"
#include "fetch_result.h"
#include "userfilemgr_uri.h"

#ifdef IMAGE_PURGEABLE_PIXELMAP
#include "purgeable_pixelmap_builder.h"
#endif

using namespace std;
using namespace OHOS::NativeRdb;
using namespace OHOS::Security::AccessToken;

namespace OHOS {
namespace Media {
shared_ptr<DataShare::DataShareHelper> MediaLibraryManager::sDataShareHelper_ = nullptr;
sptr<IRemoteObject> MediaLibraryManager::token_ = nullptr;
shared_ptr<DataShare::DataShareHelper> MediaLibraryManager::currentDataShareHelper_ = nullptr;
int32_t MediaLibraryManager::userId_ = -1;
constexpr int32_t DEFAULT_THUMBNAIL_SIZE = 256;
constexpr int32_t MAX_DEFAULT_THUMBNAIL_SIZE = 768;
constexpr int32_t DEFAULT_MONTH_THUMBNAIL_SIZE = 128;
constexpr int32_t DEFAULT_YEAR_THUMBNAIL_SIZE = 64;
constexpr int32_t URI_MAX_SIZE = 1000;
constexpr int32_t DEFAULT_USER_ID = 100;

const std::string PENDING_STATUS_INNER = "pending";
const std::string MULTI_USER_URI_FLAG = "user=";
static const string SINGLE_FILE_MOVING_PHOTO_KEY = "SingleFileMovingPhoto";
static const string SINGLE_FILE_MOVING_PHOTO_VALUE = "true";

struct UriParams {
    string path;
    string fileUri;
    Size size;
    bool isAstc;
    DecodeDynamicRange dynamicRange;
    string user;
};

MediaLibraryManager *MediaLibraryManager::GetMediaLibraryManager()
{
    static MediaLibraryManager mediaLibMgr;
    return &mediaLibMgr;
}

void MediaLibraryManager::InitMediaLibraryManager(const sptr<IRemoteObject> &token)
{
    token_ = token;
    auto &client = IPC::MediaCommonClient::GetInstance();
    client.Init(token);
    sDataShareHelper_ = client.GetDataShareHelper(-1);
}

sptr<IRemoteObject> MediaLibraryManager::InitToken()
{
    auto saManager = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    CHECK_AND_RETURN_RET_LOG(saManager != nullptr, nullptr, "get system ability mgr failed.");
    auto remoteObj = saManager->GetSystemAbility(STORAGE_MANAGER_MANAGER_ID);
    CHECK_AND_RETURN_RET_LOG(remoteObj != nullptr, nullptr, "GetSystemAbility Service failed.");
    return remoteObj;
}

void MediaLibraryManager::InitMediaLibraryManager()
{
    token_ = InitToken();
    if (token_ != nullptr) {
        auto &client = IPC::MediaCommonClient::GetInstance();
        client.Init(token_);
        sDataShareHelper_ = client.GetDataShareHelper(-1);
    }
}

static int32_t GetCurrentAccountId()
{
    int32_t activeUserId = DEFAULT_USER_ID;
    ErrCode ret = OHOS::AccountSA::OsAccountManager::GetForegroundOsAccountLocalId(activeUserId);
    if (ret != ERR_OK) {
        MEDIA_ERR_LOG("fail to get activeUser:%{public}d", ret);
    }
    return activeUserId;
}

shared_ptr<DataShare::DataShareHelper> MediaLibraryManager::GetDataShareHelper()
{
    std::lock_guard<std::mutex> lock(mutex_);
    int32_t activeUser = GetCurrentAccountId();
    if (currentDataShareHelper_ == nullptr || activeUser != userId_) {
        MEDIA_INFO_LOG("GetDataShareHelper userid has changed, userId_: %{public}d -> activeUser: %{public}d", userId_,
            activeUser);
        if (token_ == nullptr) {
            token_ = InitToken();
        }
        if (token_ == nullptr) {
            MEDIA_ERR_LOG("fail to get token, activeUser: %{public}d, userId_: %{public}d", activeUser, userId_);
            return nullptr;
        }
        auto &client = IPC::MediaCommonClient::GetInstance();
        client.Init(token_, activeUser);
        currentDataShareHelper_ = client.GetDataShareHelper(activeUser);
        if (currentDataShareHelper_ != nullptr) {
            userId_ = activeUser;
        } else {
            MEDIA_ERR_LOG(
                "dataShareHelper Creator failed, activeUser: %{public}d, userId_: %{public}d", activeUser, userId_);
        }
    }
    return currentDataShareHelper_;
}

int32_t MediaLibraryManager::RegisterPhotoChange(std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::PHOTO_URI, callback);
}

int32_t MediaLibraryManager::UnregisterPhotoChange(std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::PHOTO_URI, callback);
}

int32_t MediaLibraryManager::RegisterPhotoAlbumCallback(std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::PHOTO_ALBUM_URI, callback);
}

int32_t MediaLibraryManager::UnregisterPhotoAlbumCallback(std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::PHOTO_ALBUM_URI, callback);
}

int32_t MediaLibraryManager::RegisterSinglePhotoChange(const std::string &assetUri,
    std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterSingleAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::SINGLE_PHOTO_URI, assetUri, callback);
}

int32_t MediaLibraryManager::UnregisterSinglePhotoChange(const std::string &assetUri,
    std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterSingleAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::SINGLE_PHOTO_URI, assetUri, callback);
}

int32_t MediaLibraryManager::RegisterSinglePhotoAlbumChange(const std::string &albumUri,
    std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterSingleAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::SINGLE_PHOTO_ALBUM_URI, albumUri, callback);
}

int32_t MediaLibraryManager::UnregisterSinglePhotoAlbumChange(const std::string &albumUri,
    std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterSingleAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::SINGLE_PHOTO_ALBUM_URI, albumUri, callback);
}

int32_t MediaLibraryManager::RegisterTrashedPhotoChange(std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::TRASH_PHOTO_URI, callback);
}

int32_t MediaLibraryManager::UnregisterTrashedPhotoChange(std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::TRASH_PHOTO_URI, callback);
}

int32_t MediaLibraryManager::RegisterTrashedAlbumChange(std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::TRASH_ALBUM_URI, callback);
}

int32_t MediaLibraryManager::UnregisterTrashedAlbumChange(std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::TRASH_ALBUM_URI, callback);
}

int32_t MediaLibraryManager::RegisterHiddenPhotoChange(std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::HIDDEN_PHOTO_URI, callback);
}

int32_t MediaLibraryManager::UnregisterHiddenPhotoChange(std::shared_ptr<PhotoAssetChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterAssetCallback(
        GetDataShareHelper(), Notification::NotifyUriType::HIDDEN_PHOTO_URI, callback);
}

int32_t MediaLibraryManager::RegisterHiddenAlbumChange(std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().RegisterAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::HIDDEN_ALBUM_URI, callback);
}

int32_t MediaLibraryManager::UnregisterHiddenAlbumChange(std::shared_ptr<PhotoAlbumChangeCallback> callback)
{
    return MediaLibraryManagerNotifyObserverManager::GetInstance().UnregisterAlbumCallback(
        GetDataShareHelper(), Notification::NotifyUriType::HIDDEN_ALBUM_URI, callback);
}

string MediaLibraryManager::CreateAsset(const string &displayName)
{
    MediaType mediaType = MediaFileUtils::GetMediaType(displayName);
    CHECK_AND_RETURN_RET_LOG((mediaType == MEDIA_TYPE_IMAGE || mediaType == MEDIA_TYPE_VIDEO),
        "", "Failed to create Asset, invalid file type.");
    CreateAssetReqBody reqBody;
    reqBody.mediaType = static_cast<int32_t>(mediaType);
    reqBody.photoSubtype = static_cast<int32_t>(PhotoSubType::DEFAULT);
    reqBody.displayName = displayName;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_CREATE_ASSET);
    CreateAssetRespBody respBody;
    int32_t errCode =
        IPC::UserInnerIPCClient().Call(businessCode, reqBody, respBody);
    if (errCode != 0) {
        MEDIA_ERR_LOG("after IPC::UserDefineIPCClient().Call, errCode: %{public}d.", errCode);
        return "";
    }
    string outUri = respBody.outUri;
    return outUri;
}

std::vector<std::string> MediaLibraryManager::GetSupportedPhotoFormats(PhotoType photoType)
{
    int32_t mediaType = static_cast<int32_t>(photoType);
    if (mediaType != MEDIA_TYPE_IMAGE && mediaType != MEDIA_TYPE_VIDEO) {
        MEDIA_ERR_LOG("Invalid mediaType: %{public}d", mediaType);
        return {};
    }
    return MediaFileUtils::GetAllTypes(mediaType);
}

static bool CheckUri(string &uri)
{
    if (uri.find("../") != string::npos) {
        return false;
    }
    string uriprex = "file://media";
    return uri.substr(0, uriprex.size()) == uriprex;
}

static bool CheckPhotoUri(const string &uri)
{
    if (uri.find("../") != string::npos) {
        return false;
    }
    string photoUriPrefix = "file://media/Photo/";
    return MediaStringUtils::StartsWith(uri, photoUriPrefix);
}

int32_t MediaLibraryManager::OpenAsset(string &uri, const string openMode)
{
    CHECK_AND_RETURN_RET(!openMode.empty(), E_ERR);
    CHECK_AND_RETURN_RET_LOG(CheckUri(uri), E_ERR, "invalid uri");
    string originOpenMode = openMode;
    std::transform(originOpenMode.begin(), originOpenMode.end(),
        originOpenMode.begin(), [](unsigned char c) {return std::tolower(c);});
    if (!MEDIA_OPEN_MODES.count(originOpenMode)) {
        return E_ERR;
    }
    auto currentDataShareHelper = GetDataShareHelper();
    if (currentDataShareHelper == nullptr) {
        MEDIA_ERR_LOG("Failed to open Asset, datashareHelper is nullptr");
        return E_ERR;
    }
    MediaUriUtils::AppendKeyValue(uri, CONST_CALLER, CONST_MEDIA_LIBRARY);
    Uri openUri(uri);
    return currentDataShareHelper->OpenFile(openUri, openMode);
}

int32_t MediaLibraryManager::CloseAsset(const string &uri, const int32_t fd)
{
    int32_t retVal = E_FAIL;

    if (close(fd) == E_SUCCESS) {
        CloseAssetReqBody reqBody;
        reqBody.uri = uri;
        retVal = IPC::UserInnerIPCClient().Call(
            static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_CLOSE_ASSET), reqBody);
    }
    if (retVal == E_FAIL) {
        MEDIA_ERR_LOG("Failed to close the file");
    }

    return retVal;
}

int32_t MediaLibraryManager::GetAstcYearAndMonth(const std::vector<string> &uris)
{
    if ((uris.empty()) || (uris.size() > URI_MAX_SIZE)) {
        MEDIA_ERR_LOG("Failed to check uri size");
        return E_ERR;
    }

    if (sDataShareHelper_ == nullptr) {
        MEDIA_ERR_LOG("Failed to GetAstcYearAndMonth, datashareHelper is nullptr");
        return E_ERR;
    }
    string abilityUri = MEDIALIBRARY_DATA_URI;
    Uri astcUri(abilityUri + "/" + CONST_MTH_AND_YEAR_ASTC + "/" + CONST_MTH_AND_YEAR_ASTC);
    DataShareValuesBucket bucket;
    for (auto uri : uris) {
        bucket.Put(uri, false);
    }
    vector<DataShareValuesBucket> values;
    values.emplace_back(bucket);
    return sDataShareHelper_->BatchInsert(astcUri, values);
}

int32_t MediaLibraryManager::QueryTotalSize(MediaVolume &outMediaVolume)
{
    vector<string> columns;
    Uri uri(MEDIALIBRARY_DATA_URI + "/" + CONST_MEDIA_QUERYOPRN_QUERYVOLUME + "/" + CONST_MEDIA_QUERYOPRN_QUERYVOLUME);
    DataSharePredicates predicates;
    auto &client = IPC::MediaCommonClient::GetInstance();
    int errCode = 0;
    auto queryResultSet = client.Query(uri, predicates, columns, errCode);
    CHECK_AND_RETURN_RET_LOG(queryResultSet != nullptr, E_FAIL, "queryResultSet is null!");
    auto count = 0;
    auto ret = queryResultSet->GetRowCount(count);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, E_HAS_DB_ERROR, "get rdbstore failed");
    MEDIA_INFO_LOG("QueryTotalSize count = %{public}d", (int)count);

    if (count >= 0) {
        int thumbnailType = -1;
        while (queryResultSet->GoToNextRow() == NativeRdb::E_OK) {
            int mediatype = get<int32_t>(ResultSetUtils::GetValFromColumn(CONST_MEDIA_DATA_DB_MEDIA_TYPE,
                queryResultSet, TYPE_INT32));
            int64_t size = get<int64_t>(ResultSetUtils::GetValFromColumn(CONST_MEDIA_DATA_DB_SIZE,
                queryResultSet, TYPE_INT64));
            MEDIA_INFO_LOG("media_type: %{public}d, size: %{public}lld", mediatype, static_cast<long long>(size));
            if (mediatype == static_cast<int32_t>(MEDIA_TYPE_IMAGE) || mediatype == thumbnailType) {
                outMediaVolume.SetSize(MEDIA_TYPE_IMAGE, outMediaVolume.GetImagesSize() + size);
            } else {
                outMediaVolume.SetSize(mediatype, size);
            }
        }
    }
    MEDIA_INFO_LOG("Size: Files:%{public}lld, Videos:%{public}lld, Images:%{public}lld, Audio:%{public}lld",
        static_cast<long long>(outMediaVolume.GetFilesSize()),
        static_cast<long long>(outMediaVolume.GetVideosSize()),
        static_cast<long long>(outMediaVolume.GetImagesSize()),
        static_cast<long long>(outMediaVolume.GetAudiosSize())
    );
    return E_SUCCESS;
}

std::shared_ptr<DataShareResultSet> GetResultSetFromPhotos(const string &value, vector<string> &columns,
    sptr<IRemoteObject> &token, shared_ptr<DataShare::DataShareHelper> &dataShareHelper)
{
    CHECK_AND_RETURN_RET_LOG(CheckPhotoUri(value),
        nullptr,
        "Failed to check invalid uri: %{public}s",
        MediaFileUtils::DesensitizeUri(value).c_str());
    CHECK_AND_RETURN_RET_LOG(dataShareHelper != nullptr, nullptr, "datashareHelper is nullptr");

    GetResultSetFromPhotosExtendReqBody reqBody;
    reqBody.value = value;
    reqBody.columns = columns;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_RESULT_SET_FROM_PHOTOS);
    GetResultSetFromDbRespBody respBody;
    int32_t errCode =
        IPC::UserInnerIPCClient().SetDataShareHelper(dataShareHelper).Call(businessCode, reqBody, respBody);
    if (errCode != E_OK) {
        MEDIA_ERR_LOG("errCode: %{public}d", errCode);
        return nullptr;
    }
    return respBody.resultSet;
}

std::shared_ptr<DataShareResultSet> MediaLibraryManager::GetResultSetFromDb(string columnName, const string &value,
    vector<string> &columns)
{
    if (columnName == CONST_MEDIA_DATA_DB_URI) {
        auto resultSet = GetResultSetFromPhotos(value, columns, token_, sDataShareHelper_);
        if (resultSet == nullptr) {
            MEDIA_ERR_LOG("resultset is null, reconnect and retry");
            shared_ptr<DataShare::DataShareHelper> dataShareHelper =
                DataShare::DataShareHelper::Creator(token_, MEDIALIBRARY_DATA_URI);
            return GetResultSetFromPhotos(value, columns, token_, dataShareHelper);
        } else {
            return resultSet;
        }
    }

    GetResultSetFromDbReqBody reqBody;
    reqBody.columnName = columnName;
    reqBody.value = value;
    reqBody.columns = columns;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_RESULT_SET_FROM_DB);
    GetResultSetFromDbRespBody respBody;
    int32_t errCode =
        IPC::UserInnerIPCClient().Call(businessCode, reqBody, respBody);
    if (errCode != 0) {
        MEDIA_ERR_LOG("after IPC::UserDefineIPCClient().Call, errCode: %{public}d.", errCode);
        return nullptr;
    }
    return respBody.resultSet;
}

static int32_t SolvePath(const string &filePath, string &tempPath, string &userId)
{
    CHECK_AND_RETURN_RET(!filePath.empty(), E_INVALID_PATH);
    string prePath = MediaPathUtils::GetDir(MediaPathType::CLOUD_ROOT);         // todo: accountId
    if (filePath.find(prePath) != 0) {
        return E_CHECK_ROOT_DIR_FAIL;
    }
    string postpath = filePath.substr(prePath.length());
    auto pos = postpath.find('/');
    CHECK_AND_RETURN_RET(pos != string::npos, E_INVALID_ARGUMENTS);
    userId = postpath.substr(0, pos);
    postpath = postpath.substr(pos + 1);
    tempPath = prePath + postpath;
    return E_SUCCESS;
}

int32_t MediaLibraryManager::CheckResultSet(std::shared_ptr<DataShareResultSet> &resultSet)
{
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("Input resultset is nullptr");
        return E_FAIL;
    }
    int count = 0;
    auto ret = resultSet->GetRowCount(count);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Failed to get resultset row count, ret: %{public}d", ret);
        return ret;
    }
    if (count <= 0) {
        MEDIA_ERR_LOG("Failed to get count, count: %{public}d", count);
        return E_FAIL;
    }
    ret = resultSet->GoToFirstRow();
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Failed to go to first row, ret: %{public}d", ret);
        return ret;
    }
    return E_SUCCESS;
}

static std::shared_ptr<DataShareResultSet> GetFilePathResultSetFromDb(const string &virId)
{
    GetFilePathFromUriReqBody reqBody;
    GetFilePathFromUriRespBody respBody;
    reqBody.virtualId = virId;

    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_FILEPATH_FROM_URI);
    int32_t errCode =
        IPC::UserInnerIPCClient().Call(businessCode, reqBody, respBody);
    if (errCode != 0) {
        MEDIA_ERR_LOG("after IPC::UserDefineIPCClient().Call, errCode: %{public}d.", errCode);
    }
    return respBody.resultSet;
}

int32_t MediaLibraryManager::GetFilePathFromUri(const Uri &fileUri, string &filePath, string userId)
{
    string uri = fileUri.ToString();
    MediaFileUri virtualUri(uri);
    CHECK_AND_RETURN_RET(virtualUri.IsValid(), E_URI_INVALID);
    string virtualId = virtualUri.GetFileId();
#ifdef MEDIALIBRARY_COMPATIBILITY
    if (MediaFileUtils::GetTableFromVirtualUri(uri) != CONST_MEDIALIBRARY_TABLE) {
        MEDIA_INFO_LOG("uri:%{private}s does not match Files Table", uri.c_str());
        return E_URI_INVALID;
    }
#endif
    vector<string> columns = { CONST_MEDIA_DATA_DB_FILE_PATH };
    auto resultSet = GetFilePathResultSetFromDb(virtualId);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_INVALID_URI,
        "GetFilePathFromUri::uri is not correct: %{private}s", uri.c_str());
    if (CheckResultSet(resultSet) != E_SUCCESS) {
        return E_FAIL;
    }

    std::string tempPath = ResultSetUtils::GetStringValFromColumn(1, resultSet);
    if (!MediaPathUtils::CheckFilesPath(MediaPathType::CLOUD_FILES, tempPath)) {
        return E_CHECK_ROOT_DIR_FAIL;
    }
    string relativePath = tempPath.substr(MediaPathUtils::GetDir(MediaPathType::CLOUD_DOCS).length());
    auto pos = relativePath.find('/');
    if (pos == string::npos) {
        return E_INVALID_ARGUMENTS;
    }
    relativePath = relativePath.substr(0, pos + 1);
    if ((relativePath != DOC_DIR_VALUES) && (relativePath != DOWNLOAD_DIR_VALUES)) {
        return E_DIR_CHECK_DIR_FAIL;
    }

    string prePath = MediaPathUtils::GetDir(MediaPathType::CLOUD_ROOT);         // todo: accountId
    string postpath = tempPath.substr(prePath.length());
    tempPath = prePath + userId + "/" + postpath;
    filePath = tempPath;
    return E_SUCCESS;
}

static std::shared_ptr<DataShareResultSet> GetUriResultSetFromDb(
    const string &tempPath, sptr<IRemoteObject> token)
{
    GetUriFromFilePathReqBody reqBody;
    GetUriFromFilePathRespBody respBody;
    reqBody.tempPath = tempPath;

    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_URI_FROM_FILEPATH);
    int32_t errCode =
        IPC::UserInnerIPCClient().Call(businessCode, reqBody, respBody);
    if (errCode != 0) {
        MEDIA_ERR_LOG("after IPC::UserDefineIPCClient().Call, errCode: %{public}d.", errCode);
    }
    return respBody.resultSet;
}

int32_t MediaLibraryManager::GetUriFromFilePath(const string &filePath, Uri &fileUri, string &userId)
{
    if (filePath.empty()) {
        return E_INVALID_PATH;
    }

    string tempPath;
    SolvePath(filePath, tempPath, userId);
    if (!MediaPathUtils::CheckFilesPath(MediaPathType::CLOUD_FILES, tempPath)) {
        return E_CHECK_ROOT_DIR_FAIL;
    }
    string relativePath = tempPath.substr(MediaPathUtils::GetDir(MediaPathType::CLOUD_DOCS).length());
    auto pos = relativePath.find('/');
    if (pos == string::npos) {
        return E_INVALID_ARGUMENTS;
    }
    relativePath = relativePath.substr(0, pos + 1);
    if ((relativePath != DOC_DIR_VALUES) && (relativePath != DOWNLOAD_DIR_VALUES)) {
        return E_DIR_CHECK_DIR_FAIL;
    }

    vector<string> columns = { CONST_MEDIA_DATA_DB_ID};
    auto resultSet = GetUriResultSetFromDb(tempPath, token_);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_INVALID_URI,
        "GetUriFromFilePath::tempPath is not correct: %{private}s", tempPath.c_str());
    if (CheckResultSet(resultSet) != E_SUCCESS) {
        return E_FAIL;
    }

    int32_t fileId = ResultSetUtils::GetIntValFromColumn(0, resultSet);
#ifdef MEDIALIBRARY_COMPATIBILITY
    int64_t virtualId = MediaFileUtils::GetVirtualIdByType(fileId, MediaType::MEDIA_TYPE_FILE);
    fileUri = MediaFileUri(MediaType::MEDIA_TYPE_FILE, to_string(virtualId), "", MEDIA_API_VERSION_V9);
#else
    fileUri = MediaFileUri(MediaType::MEDIA_TYPE_FILE, to_string(fileId), "", MEDIA_API_VERSION_V9);
#endif
    return E_SUCCESS;
}

std::string MediaLibraryManager::GetSandboxPath(const std::string &path, const Size &size, bool isAstc)
{
    std::string cloudFilesDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES);
    if (path.length() < cloudFilesDir.length()) {
        return "";
    }
    int min = std::min(size.width, size.height);
    int max = std::max(size.width, size.height);
    std::string suffixStr = path.substr(cloudFilesDir.length()) + "/";
    if (min == DEFAULT_ORIGINAL && max == DEFAULT_ORIGINAL) {
        suffixStr += "LCD.jpg";
    } else if (min <= DEFAULT_THUMBNAIL_SIZE && max <= MAX_DEFAULT_THUMBNAIL_SIZE) {
        suffixStr += isAstc ? "THM_ASTC.astc" : "THM.jpg";
    } else {
        suffixStr += "LCD.jpg";
    }

    return ROOT_SANDBOX_DIR + ".thumbs/" + suffixStr;
}

static int32_t GetFdFromSandbox(const string &path, string &sandboxPath, bool isAstc)
{
    int32_t fd = -1;
    CHECK_AND_RETURN_RET_LOG(!sandboxPath.empty(), fd, "OpenThumbnail sandboxPath is empty, path :%{public}s",
        MediaPathUtils::DesensitizePath(path).c_str());
    string absFilePath;
    CHECK_AND_RETURN_RET(!PathToRealPath(sandboxPath, absFilePath), open(absFilePath.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET(isAstc, fd);
    string suffixStr = "THM_ASTC.astc";
    size_t thmIdx = sandboxPath.find(suffixStr);
    CHECK_AND_RETURN_RET(thmIdx != std::string::npos, fd);
    sandboxPath.replace(thmIdx, suffixStr.length(), "THM.jpg");
    CHECK_AND_RETURN_RET(PathToRealPath(sandboxPath, absFilePath), fd);
    return open(absFilePath.c_str(), O_RDONLY);
}

void MediaLibraryManager::UpdateAssetVisitCount(shared_ptr<DataShare::DataShareHelper> dataShareHelper,
    const string &fileIdStr)
{
    MEDIA_INFO_LOG("UpdateAssetVisitCount fileIdStr :%{public}s", fileIdStr.c_str());
    AddAssetVisitCountReqBody reqBody;
    reqBody.fileId = fileIdStr.empty() ? -1 : atoi(fileIdStr.c_str());
    reqBody.visitType = 1; // LCD

    int32_t businessCode = static_cast<int32_t>(MediaLibraryBusinessCode::INNER_ADD_ASSET_VISIT_COUNT);
    int32_t errCode = IPC::UserInnerIPCClient().SetDataShareHelper(dataShareHelper).Call(businessCode, reqBody);
    if (errCode < 0) {
        MEDIA_ERR_LOG("after IPC::UserDefineIPCClient().Call, errCode: %{public}d.", errCode);
    }
}

int MediaLibraryManager::OpenThumbnail(string &uriStr, const string &path, const Size &size, bool isAstc)
{
    // To ensure performance.
    std::string str = uriStr;
    size_t pos = str.find(MULTI_USER_URI_FLAG);
    std::string userId = "";
    if (pos != std::string::npos) {
        pos += MULTI_USER_URI_FLAG.length();
        size_t end = str.find_first_of("&?", pos);
        CHECK_AND_EXECUTE(end != std::string::npos, end = str.length());
        userId = str.substr(pos, end - pos);
        MEDIA_ERR_LOG("OpenThumbnail for other user is %{public}s", userId.c_str());
    }
    shared_ptr<DataShare::DataShareHelper> dataShareHelper;
    if (userId != "") {
        auto &client = IPC::MediaCommonClient::GetInstance();
        int32_t userIdNum = -1;
        MediaStringUtils::ConvertToInt(userId, userIdNum);
        client.Init(token_, userIdNum);
        dataShareHelper = client.GetDataShareHelper(userIdNum);
    } else {
        dataShareHelper = sDataShareHelper_;
    }
    CHECK_AND_RETURN_RET_LOG(dataShareHelper != nullptr, E_ERR, "Failed to open thumbnail, dataShareHelper is nullptr");
    if (path.empty()) {
        MEDIA_ERR_LOG("OpenThumbnail path is empty");
        MediaUriUtils::AppendKeyValue(uriStr, CONST_CALLER, CONST_MEDIA_LIBRARY);
        Uri openUri(uriStr);
        return dataShareHelper->OpenFile(openUri, "R");
    }
    string sandboxPath = GetSandboxPath(path, size, isAstc);
    if ((sandboxPath.find("LCD.jpg") != std::string::npos) && MediaPathUtils::CheckIsCloudFile(sandboxPath)) {
        MediaUriUtils::AppendKeyValue(uriStr, CONST_CALLER, CONST_MEDIA_LIBRARY);
        Uri openUri(uriStr);
        return dataShareHelper->OpenFile(openUri, "R");
    }
    int32_t fd = GetFdFromSandbox(path, sandboxPath, isAstc);
    if (fd > 0 && sandboxPath.find("LCD.jpg") != std::string::npos) {
        UpdateAssetVisitCount(dataShareHelper, MediaFileUtils::GetIdFromUri(uriStr));
    }
    CHECK_AND_RETURN_RET(fd <= 0, fd);
    MEDIA_INFO_LOG("OpenThumbnail from andboxPath failed, errno %{public}d path :%{public}s fd %{public}d",
        errno, MediaPathUtils::DesensitizePath(path).c_str(), fd);
    CHECK_AND_EXECUTE(!IsAsciiString(path), uriStr += "&" + THUMBNAIL_PATH + "=" + path);
    MediaUriUtils::AppendKeyValue(uriStr, CONST_CALLER, CONST_MEDIA_LIBRARY);
    Uri openUri(uriStr);
    return dataShareHelper->OpenFile(openUri, "R");
}

/**
 * Get the file uri prefix with id
 * eg. Input: file://media/Photo/10/IMG_xxx/01.jpg
 *     Output: file://media/Photo/10
 */
void MediaLibraryManager::GetUriIdPrefix(std::string &fileUri)
{
    MediaFileUri mediaUri(fileUri);
    CHECK_AND_RETURN(mediaUri.IsApi10());
    auto slashIdx = fileUri.rfind('/');
    if (slashIdx == std::string::npos) {
        return;
    }
    auto tmpUri = fileUri.substr(0, slashIdx);
    slashIdx = tmpUri.rfind('/');
    if (slashIdx == std::string::npos) {
        return;
    }
    fileUri = tmpUri.substr(0, slashIdx);
}

static void GetUriParamsFromQueryKey(UriParams& uriParams,
    std::unordered_map<std::string, std::string>& queryKey)
{
    if (queryKey.count(THUMBNAIL_PATH) != 0) {
        uriParams.path = queryKey[THUMBNAIL_PATH];
    }
    if (queryKey.count(THUMBNAIL_WIDTH) != 0) {
        if (MediaStringUtils::IsValidInteger(queryKey[THUMBNAIL_WIDTH])) {
            uriParams.size.width = stoi(queryKey[THUMBNAIL_WIDTH]);
        }
    }
    if (queryKey.count(THUMBNAIL_HEIGHT) != 0) {
        if (MediaStringUtils::IsValidInteger(queryKey[THUMBNAIL_HEIGHT])) {
            uriParams.size.height = stoi(queryKey[THUMBNAIL_HEIGHT]);
        }
    }
    if (queryKey.count(THUMBNAIL_OPER) != 0) {
        uriParams.isAstc = queryKey[THUMBNAIL_OPER] == CONST_MEDIA_DATA_DB_THUMB_ASTC;
    }
    if (queryKey.count(THUMBNAIL_USER) != 0) {
        uriParams.user = queryKey[THUMBNAIL_USER];
    }
    uriParams.dynamicRange = DecodeDynamicRange::AUTO;
    if (queryKey.count(DYNAMIC_RANGE) != 0) {
        if (MediaStringUtils::IsValidInteger(queryKey[DYNAMIC_RANGE])) {
            uriParams.dynamicRange = static_cast<DecodeDynamicRange>(stoi(queryKey[DYNAMIC_RANGE]));
        }
    }
}

static bool GetParamsFromUri(const string &uri, const bool isOldVer, UriParams &uriParams)
{
    MediaFileUri mediaUri(uri);
    CHECK_AND_RETURN_RET(mediaUri.IsValid(), false);
    if (isOldVer) {
        auto index = uri.find("thumbnail");
        if (index == string::npos || index == 0) {
            return false;
        }
        uriParams.fileUri = uri.substr(0, index - 1);
        MediaLibraryManager::GetUriIdPrefix(uriParams.fileUri);
        index += strlen("thumbnail");
        index = uri.find('/', index);
        CHECK_AND_RETURN_RET(index != string::npos, false);

        index += 1;
        auto tmpIdx = uri.find('/', index);
        CHECK_AND_RETURN_RET(tmpIdx != string::npos, false);

        int32_t width = 0;
        StrToInt(uri.substr(index, tmpIdx - index), width);
        int32_t height = 0;
        StrToInt(uri.substr(tmpIdx + 1), height);
        uriParams.size = { .width = width, .height = height };
    } else {
        auto qIdx = uri.find('?');
        if (qIdx == string::npos) {
            return false;
        }
        uriParams.fileUri = uri.substr(0, qIdx);
        MediaLibraryManager::GetUriIdPrefix(uriParams.fileUri);
        auto &queryKey = mediaUri.GetQueryKeys();
        GetUriParamsFromQueryKey(uriParams, queryKey);
    }
    return true;
}

bool MediaLibraryManager::IfSizeEqualsRatio(const Size &imageSize, const Size &targetSize)
{
    bool cond = (imageSize.height <= 0 || targetSize.height <= 0);
    CHECK_AND_RETURN_RET(!cond, false);
    float imageSizeScale = static_cast<float>(imageSize.width) / static_cast<float>(imageSize.height);
    float targetSizeScale = static_cast<float>(targetSize.width) / static_cast<float>(targetSize.height);
    if (imageSizeScale - targetSizeScale > FLOAT_EPSILON || targetSizeScale - imageSizeScale > FLOAT_EPSILON) {
        return false;
    } else {
        return true;
    }
}

unique_ptr<PixelMap> MediaLibraryManager::DecodeThumbnail(UniqueFd& uniqueFd, const Size& size,
    DecodeDynamicRange dynamicRange)
{
    MediaLibraryTracer tracer;
    tracer.Start("ImageSource::CreateImageSource");
    SourceOptions opts;
    uint32_t err = 0;
    unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(uniqueFd.Get(), opts, err);
    CHECK_AND_RETURN_RET_LOG(imageSource != nullptr, nullptr, "CreateImageSource err %{public}d", err);

    ImageInfo imageInfo;
    err = imageSource->GetImageInfo(0, imageInfo);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, nullptr, "GetImageInfo err %{public}d", err);

    bool isEqualsRatio = IfSizeEqualsRatio(imageInfo.size, size);
    DecodeOptions decodeOpts;
    decodeOpts.desiredSize = isEqualsRatio ? size : imageInfo.size;
    decodeOpts.desiredDynamicRange = dynamicRange;
    unique_ptr<PixelMap> pixelMap = imageSource->CreatePixelMap(decodeOpts, err);
    CHECK_AND_RETURN_RET_LOG(pixelMap != nullptr, nullptr, "CreatePixelMap err %{public}d", err);

    PostProc postProc;
    bool cond = (size.width != 0 && size.width != DEFAULT_ORIGINAL && !isEqualsRatio &&
        !postProc.CenterScale(size, *pixelMap));
    CHECK_AND_RETURN_RET_LOG(!cond, nullptr, "CenterScale failed, size: %{public}d * %{public}d,"
        " imageInfo size: %{public}d * %{public}d", size.width, size.height,
        imageInfo.size.width, imageInfo.size.height);

    return pixelMap;
}

unique_ptr<PixelMap> MediaLibraryManager::QueryThumbnail(UriParams& params)
{
    MediaLibraryTracer tracer;
    tracer.Start("QueryThumbnail uri:" + params.fileUri);

    string oper = params.isAstc ? CONST_MEDIA_DATA_DB_THUMB_ASTC : CONST_MEDIA_DATA_DB_THUMBNAIL;
    string openUriStr = params.fileUri + "?" + CONST_MEDIA_OPERN_KEYWORD + "=" + oper +
        "&" + CONST_MEDIA_DATA_DB_WIDTH +
        "=" + to_string(params.size.width) + "&" + CONST_MEDIA_DATA_DB_HEIGHT + "=" + to_string(params.size.height);
    if (params.user != "") {
        openUriStr = openUriStr + "&" + THUMBNAIL_USER + "=" + params.user;
        bool cond = (!params.path.empty() && !params.path.find(MULTI_USER_URI_FLAG));
        CHECK_AND_EXECUTE(!cond, params.path = params.path + "&" + THUMBNAIL_USER + "=" + params.user);
    }
    tracer.Start("DataShare::OpenThumbnail");
    UniqueFd uniqueFd(MediaLibraryManager::OpenThumbnail(openUriStr, params.path, params.size, params.isAstc));
    CHECK_AND_RETURN_RET_LOG(uniqueFd.Get() >= 0, nullptr, "queryThumb is null, errCode is %{public}d", uniqueFd.Get());
    tracer.Finish();
    return DecodeThumbnail(uniqueFd, params.size, params.dynamicRange);
}

std::unique_ptr<PixelMap> MediaLibraryManager::GetThumbnail(const Uri &uri)
{
    // uri is dataability:///media/image/<id>/thumbnail/<width>/<height>
    string uriStr = uri.ToString();
    auto thumbLatIdx = uriStr.find("thumbnail");
    bool isAstc = false;
    if (thumbLatIdx == string::npos || thumbLatIdx > uriStr.length()) {
        thumbLatIdx = uriStr.find("astc");
        if (thumbLatIdx == string::npos || thumbLatIdx > uriStr.length()) {
            MEDIA_ERR_LOG("GetThumbnail failed, oper is invalid");
            return nullptr;
        }
        isAstc = true;
    }
    thumbLatIdx += isAstc ? strlen("astc") : strlen("thumbnail");
    bool isOldVersion = uriStr[thumbLatIdx] == '/';
    UriParams uriParams;
    if (!GetParamsFromUri(uriStr, isOldVersion, uriParams)) {
        MEDIA_ERR_LOG("GetThumbnail failed, get params from uri failed, uri :%{public}s", uriStr.c_str());
        return nullptr;
    }
    auto pixelmap = QueryThumbnail(uriParams);
    if (pixelmap == nullptr) {
        MEDIA_ERR_LOG("pixelmap is null, uri :%{public}s, path :%{public}s",
            uriParams.fileUri.c_str(), MediaPathUtils::DesensitizePath(uriParams.path).c_str());
    }
    return pixelmap;
}

static int32_t GetAstcsByOffset(const vector<string> &uriBatch, vector<vector<uint8_t>> &astcBatch)
{
    UriParams uriParams;
    if (!GetParamsFromUri(uriBatch.at(0), false, uriParams)) {
        MEDIA_ERR_LOG("GetParamsFromUri failed in GetAstcsByOffset");
        return E_INVALID_URI;
    }
    vector<string> timeIdBatch;
    int32_t start = 0;
    int32_t count = 0;
    MediaFileUri::GetTimeIdFromUri(uriBatch, timeIdBatch, start, count);
    CHECK_AND_RETURN_RET_LOG(!timeIdBatch.empty(), E_INVALID_URI, "GetTimeIdFromUri failed");
    MEDIA_INFO_LOG("GetAstcsByOffset image batch size: %{public}zu, begin: %{public}s, end: %{public}s,"
        "start: %{public}d, count: %{public}d", uriBatch.size(), timeIdBatch.back().c_str(),
        timeIdBatch.front().c_str(), start, count);

    KvStoreValueType valueType;
    if (uriParams.size.width == DEFAULT_MONTH_THUMBNAIL_SIZE && uriParams.size.height == DEFAULT_MONTH_THUMBNAIL_SIZE) {
        valueType = KvStoreValueType::MONTH_ASTC;
    } else if (uriParams.size.width == DEFAULT_YEAR_THUMBNAIL_SIZE &&
        uriParams.size.height == DEFAULT_YEAR_THUMBNAIL_SIZE) {
        valueType = KvStoreValueType::YEAR_ASTC;
    } else {
        MEDIA_ERR_LOG("GetAstcsByOffset invalid image size");
        return E_INVALID_URI;
    }

    vector<string> newTimeIdBatch;
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    int32_t accountId = -1;
    int32_t queryStatus = MediaAssetRdbStore::GetInstance()->QueryTimeIdBatch(start, count, newTimeIdBatch,
        accountId);
    CHECK_AND_RETURN_RET_LOG(queryStatus == E_OK, queryStatus, "Query ASTC time ids failed");
    const MediaLibraryKvStoreRoute route {accountId > 0, accountId};
    MediaLibraryKvStoreManager::GetInstance().EnsureKvStoreFresh(KvStoreRoleType::VISITOR, valueType);
    auto kvStore = MediaLibraryKvStoreManager::GetInstance().GetKvStore(KvStoreRoleType::VISITOR, valueType, route);
#else
    MediaAssetRdbStore::GetInstance()->QueryTimeIdBatch(start, count, newTimeIdBatch);
    MediaLibraryKvStoreManager::GetInstance().EnsureKvStoreFresh(KvStoreRoleType::VISITOR, valueType);
    auto kvStore = MediaLibraryKvStoreManager::GetInstance().GetKvStore(KvStoreRoleType::VISITOR, valueType);
#endif
    if (kvStore == nullptr) {
        MEDIA_ERR_LOG("GetAstcsByOffset kvStore is nullptr");
        return E_DB_FAIL;
    }
    int32_t status = kvStore->BatchQuery(newTimeIdBatch, astcBatch);
    if (status != E_OK) {
        MEDIA_ERR_LOG("GetAstcsByOffset failed, status %{public}d", status);
        return status;
    }
    return E_OK;
}

static int32_t GetAstcsBatch(const vector<string> &uriBatch, vector<vector<uint8_t>> &astcBatch)
{
    UriParams uriParams;
    if (!GetParamsFromUri(uriBatch.at(0), false, uriParams)) {
        MEDIA_ERR_LOG("GetParamsFromUri failed in GetAstcsBatch");
        return E_INVALID_URI;
    }
    vector<string> timeIdBatch;
    MediaFileUri::GetTimeIdFromUri(uriBatch, timeIdBatch);
    CHECK_AND_RETURN_RET_LOG(!timeIdBatch.empty(), E_INVALID_URI, "GetTimeIdFromUri failed");
    MEDIA_INFO_LOG("GetAstcsBatch image batch size: %{public}zu, begin: %{public}s, end: %{public}s",
        uriBatch.size(), timeIdBatch.back().c_str(), timeIdBatch.front().c_str());

    KvStoreValueType valueType;
    if (uriParams.size.width == DEFAULT_MONTH_THUMBNAIL_SIZE && uriParams.size.height == DEFAULT_MONTH_THUMBNAIL_SIZE) {
        valueType = KvStoreValueType::MONTH_ASTC;
    } else if (uriParams.size.width == DEFAULT_YEAR_THUMBNAIL_SIZE &&
        uriParams.size.height == DEFAULT_YEAR_THUMBNAIL_SIZE) {
        valueType = KvStoreValueType::YEAR_ASTC;
    } else {
        MEDIA_ERR_LOG("GetAstcsBatch invalid image size");
        return E_INVALID_URI;
    }

    MediaLibraryKvStoreManager::GetInstance().EnsureKvStoreFresh(KvStoreRoleType::VISITOR, valueType);
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    int32_t accountId = -1;
    CHECK_AND_RETURN_RET_LOG(MediaAssetRdbStore::GetInstance()->GetKvStoreAccountId(accountId), E_DB_FAIL,
        "Cannot acquire ASTC account from visitor RDB");
    const MediaLibraryKvStoreRoute route {accountId > 0, accountId};
    auto kvStore = MediaLibraryKvStoreManager::GetInstance().GetKvStore(KvStoreRoleType::VISITOR, valueType, route);
#else
    auto kvStore = MediaLibraryKvStoreManager::GetInstance().GetKvStore(KvStoreRoleType::VISITOR, valueType);
#endif
    CHECK_AND_RETURN_RET_LOG(kvStore != nullptr, E_DB_FAIL, "GetAstcsBatch kvStore is nullptr");
    int32_t status = kvStore->BatchQuery(timeIdBatch, astcBatch);
    CHECK_AND_RETURN_RET_LOG(status == E_OK, status, "GetAstcsBatch failed, status %{public}d", status);
    return E_OK;
}

int32_t MediaLibraryManager::GetBatchAstcs(const vector<string> &uriBatch, vector<vector<uint8_t>> &astcBatch)
{
    if (uriBatch.empty()) {
        MEDIA_INFO_LOG("GetBatchAstcs uriBatch is empty");
        return E_INVALID_URI;
    }
    if (uriBatch.at(0).find(CONST_ML_URI_OFFSET) != std::string::npos) {
        return GetAstcsByOffset(uriBatch, astcBatch);
    } else {
        return GetAstcsBatch(uriBatch, astcBatch);
    }
}

unique_ptr<PixelMap> MediaLibraryManager::DecodeAstc(UniqueFd &uniqueFd)
{
    if (uniqueFd.Get() < 0) {
        MEDIA_ERR_LOG("Fd is invalid, errCode is %{public}d", uniqueFd.Get());
        return nullptr;
    }
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryManager::DecodeAstc");
    SourceOptions opts;
    uint32_t err = 0;
    unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(uniqueFd.Get(), opts, err);
    CHECK_AND_RETURN_RET_LOG(imageSource != nullptr, nullptr, "CreateImageSource err %{public}d", err);

    DecodeOptions decodeOpts;
    decodeOpts.fastAstc = true;
    decodeOpts.allocatorType = AllocatorType::SHARE_MEM_ALLOC;
    unique_ptr<PixelMap> pixelMap = imageSource->CreatePixelMap(decodeOpts, err);
    CHECK_AND_RETURN_RET_LOG(pixelMap != nullptr, nullptr, "CreatePixelMap err %{public}d", err);
    return pixelMap;
}

std::unique_ptr<PixelMap> MediaLibraryManager::GetAstc(const Uri &uri)
{
    // uri is file://media/image/<id>&oper=astc&width=<width>&height=<height>&path=<path>
    MediaLibraryTracer tracer;
    string uriStr = uri.ToString();
    if (uriStr.empty()) {
        MEDIA_ERR_LOG("GetAstc failed, uri is empty");
        return nullptr;
    }
    auto astcIndex = uriStr.find("astc");
    if (astcIndex == string::npos || astcIndex > uriStr.length()) {
        MEDIA_ERR_LOG("GetAstc failed, oper is invalid");
        return nullptr;
    }
    UriParams uriParams;
    if (!GetParamsFromUri(uriStr, false, uriParams)) {
        MEDIA_ERR_LOG("GetAstc failed, get params from uri failed, uri :%{public}s", uriStr.c_str());
        return nullptr;
    }
    tracer.Start("GetAstc uri:" + uriParams.fileUri);
    string openUriStr = uriParams.fileUri + "?" + CONST_MEDIA_OPERN_KEYWORD + "=" +
        CONST_MEDIA_DATA_DB_THUMB_ASTC + "&" + CONST_MEDIA_DATA_DB_WIDTH + "=" + to_string(uriParams.size.width) +
            "&" + CONST_MEDIA_DATA_DB_HEIGHT + "=" + to_string(uriParams.size.height);
    if (uriParams.user != "") {
        openUriStr = openUriStr + "&" + THUMBNAIL_USER + "=" + uriParams.user;
        if (!uriParams.path.empty() && !uriParams.path.find(MULTI_USER_URI_FLAG)) {
            uriParams.path = uriParams.path + "&" + THUMBNAIL_USER + "=" + uriParams.user;
        }
    }
    tracer.Start("MediaLibraryManager::OpenThumbnail");
    UniqueFd uniqueFd(MediaLibraryManager::OpenThumbnail(openUriStr, uriParams.path, uriParams.size, true));
    if (uniqueFd.Get() < 0) {
        MEDIA_ERR_LOG("OpenThumbnail failed, errCode is %{public}d, uri :%{public}s, path :%{public}s",
            uniqueFd.Get(), uriParams.fileUri.c_str(), MediaPathUtils::DesensitizePath(uriParams.path).c_str());
        return nullptr;
    }
    tracer.Finish();
    auto pixelmap = DecodeAstc(uniqueFd);
    if (pixelmap == nullptr) {
        MEDIA_ERR_LOG("pixelmap is null, uri :%{public}s, path :%{public}s",
            uriParams.fileUri.c_str(), MediaPathUtils::DesensitizePath(uriParams.path).c_str());
    }
    return pixelmap;
}

int32_t MediaLibraryManager::OpenReadOnlyAppSandboxVideo(const string& uri)
{
    std::vector<std::string> uris;
    if (!MediaFileUtils::SplitMovingPhotoUri(uri, uris)) {
        return -1;
    }
    AppFileService::ModuleFileUri::FileUri fileUri(uris[MOVING_PHOTO_VIDEO_POS]);
    std::string realPath = fileUri.GetRealPath();
    int32_t fd = open(realPath.c_str(), O_RDONLY);
    if (fd < 0) {
        MEDIA_ERR_LOG("Failed to open read only video file, errno: %{public}d", errno);
        return -1;
    }
    return fd;
}

int32_t MediaLibraryManager::OpenReadOnlyAppSandboxImage(const string& uri)
{
    std::vector<std::string> uris;
    if (!MediaFileUtils::SplitMovingPhotoUri(uri, uris)) {
        return -1;
    }
    AppFileService::ModuleFileUri::FileUri fileUri(uris[MOVING_PHOTO_IMAGE_POS]);
    std::string realPath = fileUri.GetRealPath();
    int32_t fd = open(realPath.c_str(), O_RDONLY);
    if (fd < 0) {
        MEDIA_ERR_LOG("Failed to open read only image file, errno: %{public}d", errno);
        return -1;
    }
    return fd;
}

static bool IsSingleFileMovingPhotoUri(const string &uri)
{
    MediaFileUri mediaFileUri(uri);
    auto &queryKeys = mediaFileUri.GetQueryKeys();
    auto iter = queryKeys.find(SINGLE_FILE_MOVING_PHOTO_KEY);
    return iter != queryKeys.end() && iter->second == SINGLE_FILE_MOVING_PHOTO_VALUE;
}

static int32_t OpenSingleFileMovingPhoto(const string &uri)
{
    string filePath = uri;
    size_t queryPos = filePath.find('?');
    if (queryPos != string::npos) {
        filePath = filePath.substr(0, queryPos);
    }
    AppFileService::ModuleFileUri::FileUri fileUri(filePath);
    string realPath = fileUri.GetRealPath();
    int32_t fd = open(realPath.c_str(), O_RDONLY);
    if (fd < 0) {
        MEDIA_ERR_LOG("Failed to open single file moving photo, errno: %{public}d", errno);
        return -1;
    }
    return fd;
}

int32_t MediaLibraryManager::ReadMovingPhotoVideo(const string &uri, const string &option)
{
    // 单文件动态照片（应用沙箱合一文件）直接打开，不走媒体库鉴权与 uri 拆分逻辑
    if (IsSingleFileMovingPhotoUri(uri)) {
        return OpenSingleFileMovingPhoto(uri);
    }

    std::string str = uri;
    size_t pos = str.find(MULTI_USER_URI_FLAG);
    std::string userId = "";
    if (pos != std::string::npos) {
        pos += MULTI_USER_URI_FLAG.length();
        size_t end = str.find_first_of("&?", pos);
        if (end == std::string::npos) {
            end = str.length();
        }
        userId = str.substr(pos, end - pos);
        MEDIA_INFO_LOG(
            "ReadMovingPhotoVideo for other user is %{public}s", MediaFileUtils::DesensitizeName(userId).c_str());
    }
    shared_ptr<DataShare::DataShareHelper> dataShareHelper;
    if (userId != "") {
        auto &client = IPC::MediaCommonClient::GetInstance();
        int32_t userIdNum = -1;
        MediaStringUtils::ConvertToInt(userId, userIdNum);
        client.Init(token_, userIdNum);
        dataShareHelper = client.GetDataShareHelper(userIdNum);
    } else {
        dataShareHelper = sDataShareHelper_;
    }
    if (!MediaFileUtils::IsMediaLibraryUri(uri)) {
        return OpenReadOnlyAppSandboxVideo(uri);
    }
    CHECK_AND_RETURN_RET_LOG(CheckPhotoUri(uri), E_ERR, "invalid uri: %{public}s", uri.c_str());

    CHECK_AND_RETURN_RET_LOG(dataShareHelper != nullptr, E_ERR,
        "Failed to read video of moving photo, datashareHelper is nullptr");
    string videoUri = uri;
    MediaFileUtils::UriAppendKeyValue(videoUri, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD, option);
    MediaUriUtils::AppendKeyValue(videoUri, CONST_CALLER, CONST_MEDIA_LIBRARY);
    Uri openVideoUri(videoUri);
    int32_t fd = dataShareHelper->OpenFile(openVideoUri, MEDIA_FILEMODE_READONLY);

    int64_t liveSize = 0;
    
    struct stat st;
    if (MovingPhotoFileUtils::IsLivePhoto(fd)) {
        if (MovingPhotoFileUtils::GetLivePhotoSize(fd, liveSize) != E_OK) {
            return E_ERR;
        }
        if (fstat(fd, &st) != E_OK) {
            MEDIA_ERR_LOG("fstat failed, errno: %{public}d", errno);
            close(fd);
            return E_ERR;
        }
        off_t videoOffset = st.st_size - liveSize - PLAY_INFO_LEN - LIVE_TAG_LEN;
        lseek(fd, videoOffset, SEEK_SET);
    }
    return fd;
}

int32_t MediaLibraryManager::ReadMovingPhotoVideo(const string &uri)
{
    return ReadMovingPhotoVideo(uri, CONST_OPEN_MOVING_PHOTO_VIDEO);
}

int32_t MediaLibraryManager::ReadMovingPhotoVideo(const string &uri, off_t &offset)
{
    int32_t fd = ReadMovingPhotoVideo(uri, CONST_OPEN_MOVING_PHOTO_VIDEO_CLOUD);
    if (fd < 0) {
        MEDIA_ERR_LOG("Failed to open video of moving photo: %{public}d", fd);
        return E_ERR;
    }

    if (!MediaFileUtils::IsMediaLibraryUri(uri)) {
        return fd;
    }

    int64_t liveSize = 0;
    if (MovingPhotoFileUtils::GetLivePhotoSize(fd, liveSize) != E_OK) {
        return fd;
    }

    struct stat st;
    if (fstat(fd, &st) != E_OK || st.st_size < liveSize + PLAY_INFO_LEN + LIVE_TAG_LEN) {
        MEDIA_ERR_LOG("video size is wrong");
        return E_ERR;
    }
    offset = st.st_size - liveSize - PLAY_INFO_LEN - LIVE_TAG_LEN;
    MEDIA_DEBUG_LOG("offset is %{public}" PRId64, offset);
    return fd;
}

int32_t MediaLibraryManager::ReadMovingPhotoVideo(const std::string &uri, off_t &offset, int32_t sourceMode)
{
    MEDIA_DEBUG_LOG("ReadMovingPhotoVideo sourceMode: %{public}d", sourceMode);
    int32_t fd = ReadMovingPhotoVideo(uri);
    if (fd < 0) {
        MEDIA_ERR_LOG("Failed to read video of single file moving photo: %{public}d", fd);
        return fd;
    }
    if (IsSingleFileMovingPhotoUri(uri)) {
        MEDIA_INFO_LOG("single file moving photo type");
        int64_t videoOffset = 0;
        if (SingleFileMovingPhotoUtils::GetVideoOffset(fd, videoOffset) != E_OK) {
            MEDIA_ERR_LOG("Failed to get video offset of single file moving photo");
            close(fd);
            return E_ERR;
        }
        offset = static_cast<off_t>(videoOffset);
        MEDIA_DEBUG_LOG("single file moving photo offset is %{public}" PRId64, static_cast<int64_t>(offset));
        return fd;
    }

    if (!MediaFileUtils::IsMediaLibraryUri(uri)) {
        return fd;
    }

    int64_t liveSize = 0;
    if (MovingPhotoFileUtils::GetLivePhotoSize(fd, liveSize) != E_OK) {
        return fd;
    }

    struct stat st;
    if (fstat(fd, &st) != E_OK || st.st_size < liveSize + PLAY_INFO_LEN + LIVE_TAG_LEN) {
        MEDIA_ERR_LOG("video size is wrong");
        return E_ERR;
    }
    offset = st.st_size - liveSize - PLAY_INFO_LEN - LIVE_TAG_LEN;
    MEDIA_DEBUG_LOG("offset is %{public}" PRId64, offset);
    return fd;
}

int32_t MediaLibraryManager::ReadMovingPhotoImage(const string &uri, size_t &size, int32_t sourceMode)
{
    // 单文件动态照片仅含一份静态图，sourceMode 暂不参与选择，保留参数以对齐视频接口语义
    MEDIA_DEBUG_LOG("ReadMovingPhotoImage sourceMode: %{public}d", sourceMode);
    if (IsSingleFileMovingPhotoUri(uri)) {
        int32_t fd = OpenSingleFileMovingPhoto(uri);
        CHECK_AND_RETURN_RET_LOG(fd >= 0, E_ERR,
            "Failed to open single file moving photo, errno: %{public}d", errno);
        SingleFileMovingPhotoInfo info;
        int32_t ret = SingleFileMovingPhotoUtils::ParseSingleFileMovingPhoto(fd, info);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("Failed to parse single file moving photo, ret: %{public}d", ret);
            close(fd);
            return E_ERR;
        }
        // 合一文件中静态图位于文件头，imageSize 即视频起始偏移量，也就是图片字节大小
        size = static_cast<size_t>(info.imageSize);
        MEDIA_DEBUG_LOG("single file moving photo image size: %{public}zu", size);
        return fd;
    }

    // 其他（媒体库）uri 不在此处解析图片大小，size 置为无效值
    size = static_cast<size_t>(-1);
    if (!MediaFileUtils::IsMediaLibraryUri(uri)) {
        int32_t fd = OpenReadOnlyAppSandboxImage(uri);
        CHECK_AND_RETURN_RET_LOG(fd >= 0, E_ERR,
            "Failed to open read only app sandbox image, errno: %{public}d", errno);
        return fd;
    }

    string openUri = uri;
    return OpenAsset(openUri, MEDIA_FILEMODE_READONLY);
}

int32_t MediaLibraryManager::ReadPrivateMovingPhoto(const string &uri)
{
    if (!CheckPhotoUri(uri)) {
        MEDIA_ERR_LOG("invalid uri: %{public}s", uri.c_str());
        return E_ERR;
    }
    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, E_ERR,
        "Failed to read video of moving photo, datashareHelper is nullptr");
    string movingPhotoUri = uri;
    MediaFileUtils::UriAppendKeyValue(movingPhotoUri, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD,
        CONST_OPEN_PRIVATE_LIVE_PHOTO);
    MediaUriUtils::AppendKeyValue(movingPhotoUri, CONST_CALLER, CONST_MEDIA_LIBRARY);
    Uri openMovingPhotoUri(movingPhotoUri);
    return sDataShareHelper_->OpenFile(openMovingPhotoUri, MEDIA_FILEMODE_READONLY);
}

std::string MediaLibraryManager::GetMovingPhotoImageUri(const string &uri)
{
    if (uri.empty()) {
        MEDIA_ERR_LOG("invalid uri: %{public}s", uri.c_str());
        return "";
    }
    if (MediaFileUtils::IsMediaLibraryUri(uri)) {
        return uri;
    }
    std::vector<std::string> uris;
    CHECK_AND_RETURN_RET(MediaFileUtils::SplitMovingPhotoUri(uri, uris), "");
    return uris[MOVING_PHOTO_IMAGE_POS];
}

int64_t MediaLibraryManager::GetSandboxMovingPhotoTime(const string& uri)
{
    vector<string> uris;
    CHECK_AND_RETURN_RET(MediaFileUtils::SplitMovingPhotoUri(uri, uris), E_ERR);
    AppFileService::ModuleFileUri::FileUri imageFileUri(uris[MOVING_PHOTO_IMAGE_POS]);
    string imageRealPath = imageFileUri.GetRealPath();
    struct stat imageStatInfo {};
    CHECK_AND_RETURN_RET_LOG(stat(imageRealPath.c_str(), &imageStatInfo) == 0, E_ERR, "stat image error");

    int64_t imageDateModified = static_cast<int64_t>(MediaFileUtils::Timespec2Millisecond(imageStatInfo.st_mtim));
    AppFileService::ModuleFileUri::FileUri videoFileUri(uris[MOVING_PHOTO_VIDEO_POS]);
    string videoRealPath = videoFileUri.GetRealPath();
    struct stat videoStatInfo {};
    CHECK_AND_RETURN_RET_LOG(stat(videoRealPath.c_str(), &videoStatInfo) == 0, E_ERR, "stat video error");
    int64_t videoDateModified = static_cast<int64_t>(MediaFileUtils::Timespec2Millisecond(videoStatInfo.st_mtim));
    return imageDateModified >= videoDateModified ? imageDateModified : videoDateModified;
}

static int64_t GetMovingPhotoDateModifiedIPCExecute(
    const std::shared_ptr<DataShare::DataShareHelper> &helper, const string &fileId)
{
    GetMovingPhotoDateModifiedReqBody reqBody;
    GetMovingPhotoDateModifiedRespBody respBody;
    reqBody.fileId = fileId;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_MOVING_PHOTO_DATE_MODIFIED);

    int32_t err = IPC::UserInnerIPCClient().SetDataShareHelper(helper).Call(businessCode, reqBody, respBody);
    if (err != E_OK) {
        MEDIA_ERR_LOG("get position fail. err:%{public}d", err);
        return E_ERR;
    }

    return respBody.dateModified;
}

int64_t MediaLibraryManager::GetMovingPhotoDateModified(const string &uri)
{
    CHECK_AND_RETURN_RET_LOG(!uri.empty(), E_ERR, "Failed to check empty uri");
    if (!MediaFileUtils::IsMediaLibraryUri(uri)) {
        return GetSandboxMovingPhotoTime(uri);
    }

    CHECK_AND_RETURN_RET_LOG(CheckPhotoUri(uri), E_ERR, "Failed to check invalid uri: %{public}s", uri.c_str());
    Uri queryUri(CONST_PAH_QUERY_PHOTO);
    DataSharePredicates predicates;
    string fileId = MediaFileUtils::GetIdFromUri(uri);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);

    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, E_ERR, "sDataShareHelper_ is null");
    OperationObject object = OperationObject::UNKNOWN_OBJECT;
    if (!MediaAssetRdbStore::GetInstance()->IsQueryAccessibleViaSandBox(queryUri, object, predicates)) {
        return GetMovingPhotoDateModifiedIPCExecute(sDataShareHelper_, fileId);
    }

    DatashareBusinessError businessError;
    vector<string> columns = {
        MediaColumn::MEDIA_DATE_MODIFIED,
    };
    auto queryResultSet = sDataShareHelper_->Query(queryUri, predicates, columns, &businessError);
    CHECK_AND_RETURN_RET_LOG(queryResultSet != nullptr, E_ERR, "queryResultSet is null");
    CHECK_AND_RETURN_RET_LOG(queryResultSet->GoToNextRow() == NativeRdb::E_OK, E_ERR, "Failed to GoToNextRow");
    return GetInt64Val(MediaColumn::MEDIA_DATE_MODIFIED, queryResultSet);
}

std::unordered_map<std::string, std::string> MediaLibraryManager::GetUrisByOldUris(std::vector<std::string> uris)
{
    MEDIA_INFO_LOG("Start request uris by old uris, size: %{public}zu", uris.size());
    return TabOldPhotosClient().GetUrisByOldUris(uris);
}

int32_t MediaLibraryManager::GetClonedAssetUris(const std::vector<std::string> &oldUris,
    std::map<std::string, std::string> &clonedUris)
{
    MEDIA_INFO_LOG("Start GetClonedAssetUris, size: %{public}zu", oldUris.size());
    return TabOldPhotosClient().GetClonedAssetUrisInner(oldUris, clonedUris);
}

int32_t MediaLibraryManager::GetAlbumLpath(uint32_t ownerAlbumId, std::string &lpath)
{
    MEDIA_DEBUG_LOG("MediaLibraryManager::GetAlbumLpath Start.");
    shared_ptr<DataShare::DataShareHelper> dataShareHelper =
        DataShare::DataShareHelper::Creator(token_, MEDIALIBRARY_DATA_URI);
    CHECK_AND_RETURN_RET_LOG(dataShareHelper != nullptr, E_FAIL, "dataShareHelper is nullptr");

    GetAlbumsLpathByIdsReqBody reqBody;
    reqBody.albumId = ownerAlbumId;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_PAH_QUERY_GET_ALBUMS_BY_IDS);
    GetAlbumsLpathByIdsRespBody respBody;
    int32_t errCode =
        IPC::UserInnerIPCClient().SetDataShareHelper(dataShareHelper).Call(businessCode, reqBody, respBody);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "after IPC::UserDefineIPCClient().Call, errCode: %{public}d.",
        errCode);
    lpath = respBody.lpath;
    MEDIA_DEBUG_LOG("MediaLibraryManager::GetAlbumLpath End. lpath: %{public}s", lpath.c_str());
    return errCode;
}

int32_t MediaLibraryManager::GetAlbumLpaths(uint32_t albumType, std::shared_ptr<DataShare::ResultSet> &resultSet)
{
    MEDIA_DEBUG_LOG("MediaLibraryManager::GetAlbumLpaths Start.");
    CHECK_AND_RETURN_RET_LOG(albumType == PhotoAlbumType::USER || albumType == PhotoAlbumType::SOURCE, E_FAIL,
        "GetAlbumLpaths albumType not support");

    QueryAlbumsReqBody reqBody;
    reqBody.albumType = static_cast<int32_t>(albumType);
    reqBody.albumSubType =
        (albumType == PhotoAlbumType::SOURCE ? PhotoAlbumSubType::SOURCE_GENERIC : PhotoAlbumSubType::USER_GENERIC);
    reqBody.columns = { PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_LPATH};
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_PAH_QUERY_PHOTO_ALBUMS);
    QueryAlbumsRespBody respBody;
    int32_t errCode =
        IPC::UserInnerIPCClient().Call(businessCode, reqBody, respBody);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "after IPC::UserDefineIPCClient().Call, errCode: %{public}d.",
        errCode);
    resultSet = respBody.resultSet;
    MEDIA_DEBUG_LOG("MediaLibraryManager::GetAlbumLpaths End.");
    return errCode;
}

int32_t MediaLibraryManager::RetainCloudMediaAsset(CloudMediaRetainType retainType)
{
    MEDIA_DEBUG_LOG("MediaLibraryManager::RetainCloudMediaAsset Start.");

    RetainCloudMediaAssetReqBody reqBody;
    reqBody.cloudMediaRetainType = static_cast<int32_t>(retainType);
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_RETAIN_CLOUDMEDIA_ASSET);
    int32_t errCode = IPC::UserInnerIPCClient().Call(businessCode, reqBody);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode, "after IPC::UserDefineIPCClient().Call, errCode: %{public}d.",
        errCode);
    MEDIA_DEBUG_LOG("MediaLibraryManager::RetainCloudMediaAsset End.");
    return errCode;
}

FetchResult<PhotoAlbum> MediaLibraryManager::GetAlbums(const std::vector<std::string> &fetchColumns,
    const DataShare::DataSharePredicates *predicate)
{
    MEDIA_DEBUG_LOG("GetAlbums Start.");
    FetchResult<PhotoAlbum> emptyPhotoAlbum;
    CHECK_AND_RETURN_RET_LOG(predicate != nullptr, emptyPhotoAlbum, "predicate is nullptr");
    auto currentsDataShareHelper = GetDataShareHelper();
    CHECK_AND_RETURN_RET_LOG(currentsDataShareHelper != nullptr, emptyPhotoAlbum, "dataShareHelper is nullptr");

    QueryAlbumsReqBody reqBody;
    QueryAlbumsRespBody respBody;
    reqBody.albumType = PhotoAlbumType::INVALID;
    reqBody.albumSubType = PhotoAlbumSubType::ANY;
    reqBody.columns = fetchColumns;
    reqBody.predicates = *predicate;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_ALBUMS);
    int32_t errCode = IPC::UserInnerIPCClient().SetDataShareHelper(currentsDataShareHelper)
        .Call(businessCode, reqBody, respBody);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, emptyPhotoAlbum,
        "after IPC::UserInnerIPCClient().Call, errCode: %{public}d.",
        errCode);
    if (respBody.resultSet == nullptr) {
        MEDIA_ERR_LOG("respBody.resultSet is nullptr, errCode is %{public}d", errCode);
        return emptyPhotoAlbum;
    }
    MEDIA_DEBUG_LOG("GetAlbums End.");
    return FetchResult<PhotoAlbum>(std::move(respBody.resultSet));
}

int32_t MediaLibraryManager::DeleteAlbums(const std::vector<std::unique_ptr<PhotoAlbum>> &albums)
{
    MEDIA_DEBUG_LOG("DeleteAlbums Start.");
    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, E_FAIL, "dataShareHelper is nullptr");
    vector<string> deleteAlbumIds;
    for (const auto &album : albums) {
        if (!PhotoAlbum::IsUserPhotoAlbum(album->GetPhotoAlbumType(), album->GetPhotoAlbumSubType())) {
            MEDIA_ERR_LOG("albumType not support, albumId: %{public}d", album->GetAlbumId());
            return E_FAIL;
        }
        deleteAlbumIds.push_back(to_string(album->GetAlbumId()));
    }
    if (deleteAlbumIds.empty()) {
        MEDIA_ERR_LOG("deleteAlbumIds empty");
        return E_FAIL;
    }

    DeleteAlbumsReqBody reqBody;
    reqBody.albumIds = deleteAlbumIds;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_DELETE_ALBUMS);
    int32_t ret = IPC::UserInnerIPCClient().SetDataShareHelper(sDataShareHelper_).Call(businessCode, reqBody);
    CHECK_AND_RETURN_RET_LOG(ret >= 0, ret, "after IPC::UserInnerIPCClient().Call, errCode: %{public}d.",
        ret);
    MEDIA_DEBUG_LOG("DeleteAlbums End. ret = %{public}d", ret);
    return ret;
}

int32_t MediaLibraryManager::CreateAlbum(const std::string &albumName)
{
    MEDIA_DEBUG_LOG("CreateAlbum Start.");
    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, E_FAIL, "dataShareHelper is nullptr");
    if (MediaFileUtils::CheckAlbumName(albumName) < 0) {
        MEDIA_ERR_LOG("CreateAlbum albumName is invalid, albumName: %{public}s",
            MediaFileUtils::DesensitizeName(albumName).c_str());
        return E_FAIL;
    }

    CreateAlbumReqBody reqBody;
    reqBody.albumName = albumName;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_CREATE_ALBUM);
    int32_t ret = IPC::UserInnerIPCClient().SetDataShareHelper(sDataShareHelper_).Call(businessCode, reqBody);
    CHECK_AND_RETURN_RET_LOG(ret >= 0, ret, "after IPC::UserInnerIPCClient().Call, errCode: %{public}d.",
        ret);
    MEDIA_DEBUG_LOG("CreateAlbum End. ret = %{public}d", ret);
    return ret;
}

int32_t MediaLibraryManager::DeleteAssets(const std::vector<std::unique_ptr<FileAsset>> &assets)
{
    MEDIA_DEBUG_LOG("DeleteAssets Start.");
    if (assets.empty()) {
        MEDIA_ERR_LOG("DeleteAssets assets empty");
        return E_FAIL;
    }
    vector<string> assetsUriList;
    for (const auto &asset : assets) {
        if ((asset->GetMediaType() != MEDIA_TYPE_IMAGE && asset->GetMediaType() != MEDIA_TYPE_VIDEO)) {
            MEDIA_INFO_LOG("Skip invalid asset, mediaType: %{public}d", asset->GetMediaType());
            continue;
        }
        string displayName = asset->GetDisplayName();
        string filePath = asset->GetPath();
        std::string uri = MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX,
            to_string(asset->GetId()), MediaFileUtils::GetExtraUri(displayName, filePath));
        assetsUriList.push_back(uri);
    }
    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, E_FAIL, "dataShareHelper is nullptr");

    TrashPhotosReqBody reqBody;
    reqBody.uris = assetsUriList;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_TRASH_ASSETS);
    int32_t ret = IPC::UserInnerIPCClient().SetDataShareHelper(sDataShareHelper_).Call(businessCode, reqBody);
    CHECK_AND_RETURN_RET_LOG(ret >= 0, ret, "after INNER_TRASH_ASSETS, ret: %{public}d.", ret);

    DeletePhotosReqBody deleteReqBody;
    deleteReqBody.uris = assetsUriList;
    uint32_t deleteBusinessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_DELETE_ASSETS);
    int32_t changedRows = IPC::UserInnerIPCClient().SetDataShareHelper(sDataShareHelper_)
        .Call(deleteBusinessCode, deleteReqBody);
    CHECK_AND_RETURN_RET_LOG(changedRows >= 0, changedRows, "after INNER_DELETE_ASSETS, changedRows: %{public}d.",
        changedRows);
    MEDIA_INFO_LOG("DeleteAssets End. ret = %{public}d, changedRows = %{public}d",
        ret, changedRows);
    return changedRows;
}

int32_t MediaLibraryManager::MoveAssets(const std::vector<std::unique_ptr<FileAsset>> &assets, PhotoAlbum &srcAlbum,
    PhotoAlbum &targetAlbum)
{
    MEDIA_DEBUG_LOG("MoveAssets Start.");
    CHECK_AND_RETURN_RET_LOG(!assets.empty(), E_FAIL, "assets is empty");
    CHECK_AND_RETURN_RET_LOG(PhotoAlbum::IsUserPhotoAlbum(targetAlbum.GetPhotoAlbumType(),
        targetAlbum.GetPhotoAlbumSubType()) || PhotoAlbum::IsSourceAlbum(targetAlbum.GetPhotoAlbumType(),
        targetAlbum.GetPhotoAlbumSubType()), E_FAIL, "Only user and source albums can be set as target album.");
    int32_t targetAlbumId = targetAlbum.GetAlbumId();
    int32_t albumId = srcAlbum.GetAlbumId();
    CHECK_AND_RETURN_RET_LOG(albumId != targetAlbumId, E_FAIL, "targetAlbum cannot be self");
    bool isTargetHiddenOnly = targetAlbum.GetHiddenOnly();
    vector<string> assetUriArray;

    ChangeRequestMoveAssetsReqBody reqBody;
    ChangeRequestMoveAssetsRespBody respBody;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_MOVE_ASSETS);
    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, E_FAIL, "dataShareHelper is nullptr");
    for (const auto &asset : assets) {
        if ((asset->GetMediaType() != MEDIA_TYPE_IMAGE && asset->GetMediaType() != MEDIA_TYPE_VIDEO)) {
            MEDIA_INFO_LOG("Skip invalid asset, mediaType: %{public}d", asset->GetMediaType());
            continue;
        }
        string displayName = asset->GetStrMember(CONST_MEDIA_DATA_DB_NAME);
        string filePath = asset->GetStrMember(CONST_MEDIA_DATA_DB_FILE_PATH);
        string uri = MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX,
            to_string(asset->GetInt32Member(CONST_MEDIA_DATA_DB_ID)),
            MediaFileUtils::GetExtraUri(displayName, filePath));
        reqBody.assets.push_back(uri);
    }
    reqBody.albumId = albumId;
    reqBody.targetAlbumId = targetAlbumId;
    int32_t ret = IPC::UserInnerIPCClient().SetDataShareHelper(sDataShareHelper_).Call(businessCode, reqBody, respBody);
    CHECK_AND_RETURN_RET_LOG(ret >= 0, E_FAIL, "Failed to move assets into album %{public}d, err: %{public}d",
        targetAlbumId, ret);
    MEDIA_INFO_LOG("Move %{public}d asset into album %{public}d", ret, targetAlbumId);
    targetAlbum.SetVideoCount(isTargetHiddenOnly ? -1 : respBody.targetAlbumVideoCount);
    targetAlbum.SetImageCount(isTargetHiddenOnly ? -1 : respBody.targetAlbumImageCount);
    targetAlbum.SetCount(respBody.targetAlbumCount);
    bool isHiddenOnly = srcAlbum.GetHiddenOnly();
    srcAlbum.SetVideoCount(isHiddenOnly ? -1 : respBody.albumVideoCount);
    srcAlbum.SetImageCount(isHiddenOnly ? -1 : respBody.albumImageCount);
    srcAlbum.SetCount(respBody.albumCount);
    MEDIA_INFO_LOG("origin album video count: %{public}d, image count: %{public}d, count: %{public}d",
        respBody.albumVideoCount, respBody.albumImageCount, respBody.albumCount);
    MEDIA_DEBUG_LOG("MoveAssets End.");
    return ret;
}

inline void SetDefaultPredicatesCondition(DataSharePredicates &predicates, const int32_t dateTrashed,
    const bool isHidden, const int32_t timePending, const bool isTemp)
{
    predicates.EqualTo(MediaColumn::MEDIA_DATE_TRASHED, to_string(dateTrashed));
    predicates.EqualTo(MediaColumn::MEDIA_HIDDEN, to_string(isHidden));
    predicates.EqualTo(MediaColumn::MEDIA_TIME_PENDING, to_string(timePending));
    predicates.EqualTo(PhotoColumn::PHOTO_IS_TEMP, to_string(isTemp));
    predicates.EqualTo(PhotoColumn::PHOTO_BURST_COVER_LEVEL,
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)));
}

static void SetFavoriteSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    constexpr int32_t isFavorite = 1;
    predicates.BeginWrap();
    predicates.EqualTo(MediaColumn::MEDIA_IS_FAV, to_string(isFavorite));
    SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
    predicates.EndWrap();
}

static void SetVideoSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    predicates.EqualTo(MediaColumn::MEDIA_TYPE, to_string(MEDIA_TYPE_VIDEO));
    SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
    predicates.EndWrap();
}

static void SetHiddenSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    SetDefaultPredicatesCondition(predicates, 0, 1, 0, false);
    predicates.EndWrap();
}

static void SetTrashSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    predicates.GreaterThan(MediaColumn::MEDIA_DATE_TRASHED, to_string(0));
    predicates.EqualTo(PhotoColumn::PHOTO_BURST_COVER_LEVEL,
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)));
    predicates.EndWrap();
}

static void SetScreenshotSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    predicates.EqualTo(PhotoColumn::PHOTO_SUBTYPE, to_string(static_cast<int32_t>(PhotoSubType::SCREENSHOT)));
    SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
    predicates.EndWrap();
}

static void SetCameraSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    predicates.EqualTo(PhotoColumn::PHOTO_SUBTYPE, to_string(static_cast<int32_t>(PhotoSubType::CAMERA)));
    SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
    predicates.EndWrap();
}

static void SetImageSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    predicates.EqualTo(MediaColumn::MEDIA_TYPE, to_string(MEDIA_TYPE_IMAGE));
    SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
    predicates.EndWrap();
}

static void SetCloudSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    predicates.EqualTo(MediaColumn::MEDIA_TYPE, to_string(MEDIA_TYPE_IMAGE));
    predicates.EqualTo(PhotoColumn::PHOTO_STRONG_ASSOCIATION,
        to_string(static_cast<int32_t>(StrongAssociationType::CLOUD_ENHANCEMENT)));
    SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
    predicates.EndWrap();
}

static void SetLivePhoto4DSubTypeDefaultPredicates(DataSharePredicates &predicates, bool hiddenOnly)
{
    predicates.BeginWrap();
    SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
    predicates.EqualTo(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D));
    predicates.EndWrap();
}

int32_t GetSystemAlbumPredicatesForInner(const PhotoAlbumSubType subType, DataSharePredicates &predicates,
    const bool hiddenOnly)
{
    switch (subType) {
        case PhotoAlbumSubType::FAVORITE: {
            SetFavoriteSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::VIDEO: {
            SetVideoSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::HIDDEN: {
            SetHiddenSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::TRASH: {
            SetTrashSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::SCREENSHOT: {
            SetScreenshotSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::CAMERA: {
            SetCameraSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::IMAGE: {
            SetImageSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::CLOUD_ENHANCEMENT: {
            SetCloudSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        case PhotoAlbumSubType::LIVEPHOTO_4D: {
            SetLivePhoto4DSubTypeDefaultPredicates(predicates, hiddenOnly);
            break;
        }
        default: {
            MEDIA_ERR_LOG("Unsupported photo album subtype: %{public}d", subType);
            return E_INVALID_ARGUMENTS;
        }
    }
    return E_SUCCESS;
}

int32_t GetPredicatesByAlbumTypesForInner(const PhotoAlbum &photoAlbum, DataSharePredicates &predicates,
    const bool hiddenOnly)
{
    int32_t albumId = photoAlbum.GetAlbumId();
    PhotoAlbumSubType subType = photoAlbum.GetPhotoAlbumSubType();
    bool isLocationAlbum = subType == PhotoAlbumSubType::GEOGRAPHY_LOCATION;
    if (albumId <= 0 && !isLocationAlbum) {
        MEDIA_ERR_LOG("Invalid album ID");
        return E_INVALID_ARGUMENTS;
    }
    PhotoAlbumType type = photoAlbum.GetPhotoAlbumType();
    if ((!PhotoAlbum::CheckPhotoAlbumType(type)) || (!PhotoAlbum::CheckPhotoAlbumSubType(subType))) {
        MEDIA_ERR_LOG("Invalid album type or subtype: type=%{public}d, subType=%{public}d", static_cast<int>(type),
            static_cast<int>(subType));
        return E_INVALID_ARGUMENTS;
    }
    if (PhotoAlbum::IsUserPhotoAlbum(type, subType)) {
        predicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(albumId));
        SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
        return E_SUCCESS;
    }
    if (PhotoAlbum::IsSourceAlbum(type, subType)) {
        predicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(albumId));
        predicates.EqualTo(PhotoColumn::PHOTO_SYNC_STATUS,
            to_string(static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE)));
        SetDefaultPredicatesCondition(predicates, 0, hiddenOnly, 0, false);
        return E_SUCCESS;
    }
    if (type == PhotoAlbumType::SYSTEM) {
        return GetSystemAlbumPredicatesForInner(subType, predicates, hiddenOnly);
    }
    MEDIA_ERR_LOG("Invalid album type and subtype: type=%{public}d, subType=%{public}d", static_cast<int>(type),
        static_cast<int>(subType));
    return E_INVALID_ARGUMENTS;
}

static bool AddDefaultAssetColumnsForInner(vector<string> &fetchColumn,
    function<bool(const string &columnName)> isValidColumn)
{
    auto validFetchColumns = MediaColumn::DEFAULT_FETCH_COLUMNS;
    validFetchColumns.insert(
        PhotoColumn::DEFAULT_FETCH_COLUMNS.begin(), PhotoColumn::DEFAULT_FETCH_COLUMNS.end());
    for (const auto &column : fetchColumn) {
        if (column == PENDING_STATUS_INNER) {
            validFetchColumns.insert(MediaColumn::MEDIA_TIME_PENDING);
        } else if (isValidColumn(column) || (column == CONST_MEDIA_SUM_SIZE)) {
            validFetchColumns.insert(column);
        } else if (column == CONST_MEDIA_DATA_DB_URI) {
            continue;
        } else if (DATE_TRANSITION_MAP.count(column) != 0) {
            validFetchColumns.insert(DATE_TRANSITION_MAP.at(column));
        } else {
            MEDIA_ERR_LOG("input parameter invalid");
            return false;
        }
    }
    fetchColumn.assign(validFetchColumns.begin(), validFetchColumns.end());
    return true;
}

bool IsFeaturedSinglePortraitAlbum(const PhotoAlbum &photoAlbum)
{
    constexpr int portraitAlbumId = 0;
    return photoAlbum.GetPhotoAlbumSubType() == PhotoAlbumSubType::CLASSIFY &&
        photoAlbum.GetAlbumName().compare(to_string(portraitAlbumId)) == 0;
}

FetchResult<FileAsset> MediaLibraryManager::GetAssets(const PhotoAlbum &album,
    const std::vector<std::string> &fetchColumns, const DataShare::DataSharePredicates *predicate)
{
    MEDIA_DEBUG_LOG("GetAssets Start.");
    FetchResult<FileAsset> fileAsset;
    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, fileAsset, "dataShareHelper is nullptr");
    CHECK_AND_RETURN_RET_LOG(predicate != nullptr, fileAsset, "predicate is nullptr");
    std::vector<std::string> fetchColumnsForChange = fetchColumns;
    DataShare::DataSharePredicates predicateForChange = *predicate;
    auto err = GetPredicatesByAlbumTypesForInner(album, predicateForChange, album.GetHiddenOnly());
    CHECK_AND_RETURN_RET_LOG(err == E_SUCCESS, fileAsset, "input parameter invalid");
    CHECK_AND_RETURN_RET_LOG(AddDefaultAssetColumnsForInner(fetchColumnsForChange, PhotoColumn::IsPhotoColumn),
        fileAsset, "AddDefaultAssetColumnsForInner invalid");
    if (album.GetHiddenOnly() || album.GetPhotoAlbumSubType() == PhotoAlbumSubType::HIDDEN) {
        if (!JsInterfaceHelper::PredicatesHasOrderClause(predicateForChange)) {
            predicateForChange.OrderByDesc(PhotoColumn::PHOTO_HIDDEN_TIME);
        }
    }
    if (album.GetPhotoAlbumSubType() != PhotoAlbumSubType::PORTRAIT &&
        album.GetPhotoAlbumSubType() != PhotoAlbumSubType::GROUP_PHOTO && !IsFeaturedSinglePortraitAlbum(album)) {
    } else {
        for (size_t i = 0; i < fetchColumnsForChange.size(); i++) {
            if (fetchColumnsForChange[i] != "count(*)") {
                fetchColumnsForChange[i] = PhotoColumn::PHOTOS_TABLE + "." + fetchColumnsForChange[i];
            }
        }
    }

    AlbumGetAssetsReqBody reqBody;
    reqBody.predicates = predicateForChange;
    reqBody.columns = fetchColumnsForChange;
    AlbumGetAssetsRespBody respBody;
    std::shared_ptr<DataShare::DataShareResultSet> resultSet = nullptr;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_ASSETS);
    int32_t ret = IPC::UserInnerIPCClient().SetDataShareHelper(sDataShareHelper_).Call(businessCode, reqBody, respBody);
    if (ret == E_OK) {
        resultSet = respBody.resultSet;
    } else {
        MEDIA_ERR_LOG("UserInnerIPCClient Call failed, errCode is %{public}d", ret);
        return fileAsset;
    }
    return FetchResult<FileAsset>(std::move(resultSet));
}

FetchResult<FileAsset> MediaLibraryManager::GetAssets(const std::vector<std::string> &fetchColumns,
    const DataShare::DataSharePredicates *predicate)
{
    MEDIA_DEBUG_LOG("GetAssets Start.");
    FetchResult<FileAsset> fileAsset;
    CHECK_AND_RETURN_RET_LOG(sDataShareHelper_ != nullptr, fileAsset, "dataShareHelper is nullptr");
    CHECK_AND_RETURN_RET_LOG(predicate != nullptr, fileAsset, "predicate is nullptr");
    std::vector<std::string> fetchColumnsForChange = fetchColumns;
    DataShare::DataSharePredicates predicateForChange = *predicate;
    CHECK_AND_RETURN_RET_LOG(AddDefaultAssetColumnsForInner(fetchColumnsForChange, PhotoColumn::IsPhotoColumn),
        fileAsset, "AddDefaultAssetColumnsForInner invalid");

    for (size_t i = 0; i < fetchColumnsForChange.size(); i++) {
        if (fetchColumnsForChange[i] != "count(*)") {
            fetchColumnsForChange[i] = PhotoColumn::PHOTOS_TABLE + "." + fetchColumnsForChange[i];
        }
    }

    GetAssetsReqBody reqBody;
    reqBody.predicates = predicateForChange;
    reqBody.columns = fetchColumnsForChange;
    GetAssetsRespBody respBody;
    std::shared_ptr<DataShare::DataShareResultSet> resultSet = nullptr;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::PAH_GET_ASSETS);
    int32_t ret = IPC::UserInnerIPCClient().SetDataShareHelper(sDataShareHelper_).Call(businessCode, reqBody, respBody);
    if (ret == E_OK) {
        resultSet = respBody.resultSet;
    } else {
        MEDIA_ERR_LOG("UserInnerIPCClient Call failed, errCode is %{public}d", ret);
        return fileAsset;
    }
    return FetchResult<FileAsset>(std::move(resultSet));
}

void MediaLibraryManager::BatchUpdateMetaDataModified(const std::vector<std::string> &fileIds)
{
    MEDIA_INFO_LOG("BatchUpdateMetaDataModified fileIds size: %{public}zu", fileIds.size());
    CHECK_AND_RETURN_LOG(!fileIds.empty(), "fileIds is empty");

    constexpr size_t BATCH_SIZE = 500;
    size_t totalSize = fileIds.size();
    size_t batchCount = (totalSize + BATCH_SIZE - 1) / BATCH_SIZE;
    
    for (size_t batchIndex = 0; batchIndex < batchCount; batchIndex++) {
        size_t startIndex = batchIndex * BATCH_SIZE;
        size_t endIndex = std::min(startIndex + BATCH_SIZE, totalSize);
        
        std::vector<std::string> batchIds(fileIds.begin() + startIndex, fileIds.begin() + endIndex);
        
        BatchUpdateMetaDataModifiedReqBody reqBody;
        reqBody.fileIds = batchIds;
        uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::BATCH_UPDATE_METADATA_MODIFIED);
        int32_t errCode = IPC::UserInnerIPCClient().Call(businessCode, reqBody);
        if (errCode < 0) {
            MEDIA_ERR_LOG("BatchUpdateMetaDataModified batch %{public}zu failed, errCode: %{public}d",
                batchIndex, errCode);
        }
    }
}

int32_t MediaLibraryManager::SetPhotoCritical(int32_t fileId, int32_t photoRiskStatus, int32_t isCritical)
{
    MEDIA_INFO_LOG("SetPhotoCritical fileId: %{public}d, photoRiskStatus: %{public}d, isCritical: %{public}d",
        fileId, photoRiskStatus, isCritical);
    CHECK_AND_RETURN_RET_LOG(fileId > 0, E_INVALID_VALUES, "invalid fileId");
    CHECK_AND_RETURN_RET_LOG(photoRiskStatus >= static_cast<int32_t>(PhotoRiskStatus::UNIDENTIFIED) &&
        photoRiskStatus <= static_cast<int32_t>(PhotoRiskStatus::REJECTED), E_INVALID_VALUES,
        "invalid photoRiskStatus: %{public}d", photoRiskStatus);
    CHECK_AND_RETURN_RET_LOG(isCritical == 0 || isCritical == 1, E_INVALID_VALUES,
        "invalid isCritical: %{public}d", isCritical);
    int32_t expectedCritical = (photoRiskStatus >= static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS)) ? 1 : 0;
    CHECK_AND_RETURN_RET_LOG(isCritical == expectedCritical, E_INVALID_VALUES,
        "isCritical does not match photoRiskStatus %{public}d, expected isCritical: %{public}d",
        photoRiskStatus, expectedCritical);

    SetPhotoCriticalReqBody reqBody;
    reqBody.fileId = fileId;
    reqBody.photoRiskStatus = photoRiskStatus;
    reqBody.isCritical = isCritical;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_PHOTO_CRITICAL);
    int32_t errCode = IPC::UserInnerIPCClient().Call(businessCode, reqBody);
    if (errCode < 0) {
        MEDIA_ERR_LOG("SetPhotoCritical failed, errCode: %{public}d", errCode);
        return errCode;
    }
    return E_OK;
}

static bool GetAnalysisAssetFileId(const std::string &uri, int32_t &fileId)
{
    std::string fileIdString = MediaFileUtils::GetIdFromUri(uri);
    CHECK_AND_RETURN_RET_LOG(!fileIdString.empty(), false, "Analysis asset file id is empty");
    constexpr size_t fileIdOffset = sizeof("file://media/Photo/") - 1;
    CHECK_AND_RETURN_RET_LOG(uri.size() > fileIdOffset && fileIdString.front() >= '1' &&
        fileIdString.front() <= '9', false, "Non-canonical analysis asset file id");
    const size_t delimiter = uri.find_first_of("/?#", fileIdOffset);
    const size_t rawIdLength = (delimiter == std::string::npos ? uri.size() : delimiter) - fileIdOffset;
    CHECK_AND_RETURN_RET_LOG(rawIdLength == fileIdString.size() &&
        uri.compare(fileIdOffset, rawIdLength, fileIdString) == 0, false, "Encoded analysis asset file id");
    const char *end = fileIdString.data() + fileIdString.size();
    auto [parseEnd, parseError] = std::from_chars(fileIdString.data(), end, fileId);
    CHECK_AND_RETURN_RET_LOG(parseError == std::errc() && parseEnd == end && fileId > 0, false,
        "Invalid analysis asset file id");
    return true;
}

bool MediaLibraryManager::BuildAssetsAnalysisMetadataQuery(const std::vector<std::string> &uris,
    AssetsAnalysisMetadataQuery &query)
{
    CHECK_AND_RETURN_RET_LOG(!uris.empty() && uris.size() <= ANALYSIS_METADATA_MAX_BATCH_SIZE, false,
        "Invalid analysis metadata URI count: %{public}zu", uris.size());
    std::unordered_set<std::string> seenUris;
    for (const auto &uri : uris) {
        if (!seenUris.emplace(uri).second) {
            continue;
        }
        // Remote, cross-user and non-photo URIs must not be resolved as local file IDs.
        CHECK_AND_RETURN_RET_LOG(CheckPhotoUri(uri) && MediaFileUtils::GetNetworkIdFromUri(uri).empty() &&
            uri.find(MULTI_USER_URI_FLAG) == std::string::npos, false, "Invalid photo URI for analysis metadata query");
        int32_t fileId = 0;
        CHECK_AND_RETURN_RET_LOG(GetAnalysisAssetFileId(uri, fileId), false, "Failed to parse analysis asset file id");
        auto [fileIdIt, inserted] = query.urisByFileId.emplace(fileId, std::vector<std::string>());
        fileIdIt->second.emplace_back(uri);
        if (inserted) {
            query.fileIds.emplace_back(fileId);
        }
    }
    CHECK_AND_RETURN_RET_LOG(!query.fileIds.empty(), false, "No analysis asset file ids");
    return true;
}

static int32_t QueryAssetsAnalysisMetadata(const std::vector<int32_t> &fileIds,
    const std::shared_ptr<DataShare::DataShareHelper> &dataShareHelper, uint32_t businessCode,
    GetAssetsAnalysisMetadataRespBody &respBody)
{
    CHECK_AND_RETURN_RET_LOG(dataShareHelper != nullptr, E_FAIL,
        "Failed to create dataShareHelper for analysis metadata query");
    GetAssetsAnalysisMetadataReqBody reqBody;
    reqBody.fileIds = fileIds;
    int32_t errCode = IPC::UserInnerIPCClient().SetDataShareHelper(dataShareHelper)
        .Call(businessCode, reqBody, respBody);
    CHECK_AND_RETURN_RET_LOG(errCode == E_OK, errCode,
        "Analysis metadata IPC failed, businessCode: %{public}u, errCode: %{public}d", businessCode, errCode);
    CHECK_AND_RETURN_RET_LOG(respBody.IsValid(), E_FAIL,
        "Analysis metadata IPC response invalid, businessCode: %{public}u", businessCode);
    return E_OK;
}

int32_t MediaLibraryManager::GetAssetsLabel(const std::vector<std::string> &uris,
    std::unordered_map<std::string, std::vector<std::string>> &result)
{
    result.clear();
    MEDIA_INFO_LOG("GetAssetsLabel start, uri count: %{public}zu", uris.size());
    AssetsAnalysisMetadataQuery query;
    CHECK_AND_RETURN_RET_LOG(BuildAssetsAnalysisMetadataQuery(uris, query), E_INVALID_ARGUMENTS,
        "GetAssetsLabel rejected input, uri count: %{public}zu", uris.size());

    std::shared_ptr<DataShare::DataShareHelper> dataShareHelper = GetDataShareHelper();
    GetAssetsAnalysisMetadataRespBody respBody;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_ASSETS_LABEL);
    MEDIA_INFO_LOG("GetAssetsLabel IPC request, unique file count: %{public}zu", query.fileIds.size());
    int32_t ret = QueryAssetsAnalysisMetadata(query.fileIds, dataShareHelper, businessCode, respBody);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "GetAssetsLabel IPC failed, ret: %{public}d", ret);
    std::unordered_map<std::string, std::vector<std::string>> queryResult;
    for (const auto &uri : uris) {
        queryResult.emplace(uri, std::vector<std::string>());
    }

    for (size_t index = 0; index < respBody.fileIds.size(); ++index) {
        auto uriIt = query.urisByFileId.find(respBody.fileIds[index]);
        CHECK_AND_RETURN_RET_LOG(uriIt != query.urisByFileId.end(), E_FAIL, "Label query returned unknown file id");
        for (const auto &uri : uriIt->second) {
            queryResult[uri].emplace_back(respBody.values[index]);
        }
    }
    result.swap(queryResult);
    MEDIA_INFO_LOG("GetAssetsLabel completed, uri count: %{public}zu, response row count: %{public}zu",
        result.size(), respBody.fileIds.size());
    return E_OK;
}

int32_t MediaLibraryManager::GetAssetsCaption(const std::vector<std::string> &uris,
    std::unordered_map<std::string, std::string> &result)
{
    result.clear();
    const uid_t callingUid = getuid();
    MEDIA_INFO_LOG("GetAssetsCaption start, getuid: %{public}u, uri count: %{public}zu",
        callingUid, uris.size());
    AssetsAnalysisMetadataQuery query;
    CHECK_AND_RETURN_RET_LOG(BuildAssetsAnalysisMetadataQuery(uris, query), E_INVALID_ARGUMENTS,
        "GetAssetsCaption rejected input, uri count: %{public}zu", uris.size());
    constexpr uid_t CAPTION_QUERY_ALLOWED_UID = 3553;
    CHECK_AND_RETURN_RET_LOG(callingUid == CAPTION_QUERY_ALLOWED_UID, E_PERMISSION_DENIED,
        "GetAssetsCaption denied, callingUid: %{public}u", callingUid);

    std::shared_ptr<DataShare::DataShareHelper> dataShareHelper = GetDataShareHelper();
    GetAssetsAnalysisMetadataRespBody respBody;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_ASSETS_CAPTION);
    MEDIA_INFO_LOG("GetAssetsCaption IPC request, unique file count: %{public}zu", query.fileIds.size());
    int32_t ret = QueryAssetsAnalysisMetadata(query.fileIds, dataShareHelper, businessCode, respBody);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "GetAssetsCaption IPC failed, ret: %{public}d", ret);

    std::unordered_map<std::string, std::string> queryResult;
    for (const auto &uri : uris) {
        queryResult.emplace(uri, "");
    }
    for (size_t index = 0; index < respBody.fileIds.size(); ++index) {
        auto uriIt = query.urisByFileId.find(respBody.fileIds[index]);
        CHECK_AND_RETURN_RET_LOG(uriIt != query.urisByFileId.end(), E_FAIL, "Caption query returned unknown file id");
        for (const auto &uri : uriIt->second) {
            queryResult[uri] = respBody.values[index];
        }
    }
    result.swap(queryResult);
    MEDIA_INFO_LOG("GetAssetsCaption completed, uri count: %{public}zu, response row count: %{public}zu",
        result.size(), respBody.fileIds.size());
    return E_OK;
}

} // namespace Media
} // namespace OHOS
// LCOV_EXCL_STOP