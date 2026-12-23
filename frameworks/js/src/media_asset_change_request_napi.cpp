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

#define MLOG_TAG "MediaAssetChangeRequestNapi"

#include "media_asset_change_request_napi.h"
#include "media_library_napi.h"

#include <sys/sendfile.h>
#include <optional>

#include "ability_context.h"
#include "accesstoken_kit.h"
#include "delete_callback.h"
#include "directory_ex.h"
#include "file_uri.h"
#include "image_packer.h"
#include "ipc_skeleton.h"
#include "media_asset_edit_data_napi.h"
#include "media_file_utils.h"
#include "medialibrary_tracer.h"
#include "permission_utils.h"
#include "photo_proxy_napi.h"
#include "userfile_client.h"
#ifdef HAS_ACE_ENGINE_PART
#endif
#include "user_define_ipc_client.h"
#include "medialibrary_business_code.h"
#include "media_library_error_code.h"
#include "delete_photos_completed_vo.h"
#include "trash_photos_vo.h"
#include "asset_change_vo.h"
#include "rdb_utils.h"
#include "submit_cache_vo.h"
#include "add_image_vo.h"
#include "save_camera_photo_vo.h"
#include "thread_qos_utils.h"
#include "media_change_request_utils.h"
#include "media_time_utils.h"
#include "moving_photo_file_utils.h"
#include "single_file_moving_photo_utils.h"
#include "application_context.h"
#include "media_asset_rdbstore.h"
#include "userfilemgr_uri.h"
#include "validate_latest_pair_vo.h"
#include "delete_local_assets_and_get_uris_vo.h"
#include "recover_assets_and_get_uris_vo.h"

using namespace std;
using namespace OHOS::Security::AccessToken;

namespace OHOS::Media {
static const string MEDIA_ASSET_CHANGE_REQUEST_CLASS = "MediaAssetChangeRequest";
thread_local napi_ref MediaAssetChangeRequestNapi::constructor_ = nullptr;
std::atomic<uint32_t> MediaAssetChangeRequestNapi::cacheFileId_ = 0;
const std::string SET_USER_ID_VALUE = "1";

static const std::array<int, 4> ORIENTATION_ARRAY = {0, 90, 180, 270};

constexpr int64_t CREATE_ASSET_REQUEST_PENDING = -4;

constexpr int32_t YES = 1;
constexpr int32_t NO = 0;

constexpr int32_t USER_COMMENT_MAX_LEN = 420;
constexpr int32_t MAX_DELETE_NUMBER = 300;
constexpr int32_t MAX_PHOTO_ID_LEN = 32;

const std::string PAH_SUBTYPE = "subtype";
const std::string CAMERA_SHOT_KEY = "cameraShotKey";
const std::string USER_ID = "userId";
// 合一容器以文件形态落盘时使用的临时文件前缀、拆分产物中缀与默认后缀
const std::string SINGLE_FILE_TEMP_PREFIX = "sfsrc_";
const std::string SINGLE_FILE_DECODE_PREFIX = "sf_";
const std::string SINGLE_FILE_IMAGE_INFIX = "_img";
const std::string SINGLE_FILE_VIDEO_INFIX = "_video";
const std::string SINGLE_FILE_DEFAULT_EXTENSION = "jpg";
const std::map<std::string, std::string> PHOTO_CREATE_OPTIONS_PARAM = {
    { PAH_SUBTYPE, PhotoColumn::PHOTO_SUBTYPE },
    { CAMERA_SHOT_KEY, PhotoColumn::CAMERA_SHOT_KEY },
    { USER_ID, SET_USER_ID_VALUE },
};

const std::string TITLE = "title";
const std::map<std::string, std::string> CREATE_OPTIONS_PARAM = {
    { TITLE, PhotoColumn::MEDIA_TITLE },
    { PAH_SUBTYPE, PhotoColumn::PHOTO_SUBTYPE },
    { USER_ID, SET_USER_ID_VALUE },
};

const std::string DEFAULT_TITLE_TIME_FORMAT = "%Y%m%d_%H%M%S";
const std::string DEFAULT_TITLE_IMG_PREFIX = "IMG_";
const std::string DEFAULT_TITLE_VIDEO_PREFIX = "VID_";
const std::string MOVING_PHOTO_VIDEO_EXTENSION = "mp4";
static const size_t BATCH_DELETE_MAX_NUMBER = 500;
const std::string URI_TYPE = "uriType";
const std::string TYPE_PHOTOS = "1";

int32_t MediaDataSource::ReadData(const shared_ptr<AVSharedMemory>& mem, uint32_t length)
{
    if (mem == nullptr || mem->GetBase() == nullptr) {
        NAPI_ERR_LOG("mem or mem->GetBase() is nullptr");
        return SOURCE_ERROR_IO;
    }

    if (readPos_ >= size_) {
        NAPI_ERR_LOG("Failed to check read position");
        return SOURCE_ERROR_EOF;
    }

    uint64_t newPos = static_cast<uint64_t>(readPos_) + static_cast<uint64_t>(length);
    if (newPos > static_cast<uint64_t>(size_)) {
        NAPI_ERR_LOG("Source buffer overflow, readPos_=%{public}" PRId64 ", length=%{public}u, size_=%{public}" PRId64,
            readPos_, length, size_);
        return SOURCE_ERROR_EOF;
    }

    if (static_cast<size_t>(mem->GetSize()) < length) {
        NAPI_ERR_LOG("mem buffer size %{public}d is less than required %{public}u", mem->GetSize(), length);
        return SOURCE_ERROR_IO;
    }

    if (memcpy_s(mem->GetBase(), mem->GetSize(), static_cast<const char*>(buffer_) + readPos_, length) != E_OK) {
        NAPI_ERR_LOG("Failed to copy buffer to mem");
        return SOURCE_ERROR_IO;
    }
    readPos_ += static_cast<int64_t>(length);
    return static_cast<int32_t>(length);
}

int32_t MediaDataSource::ReadAt(const std::shared_ptr<AVSharedMemory>& mem, uint32_t length, int64_t pos)
{
    readPos_ = pos;
    return ReadData(mem, length);
}

int32_t MediaDataSource::ReadAt(int64_t pos, uint32_t length, const std::shared_ptr<AVSharedMemory>& mem)
{
    readPos_ = pos;
    return ReadData(mem, length);
}

int32_t MediaDataSource::ReadAt(uint32_t length, const std::shared_ptr<AVSharedMemory>& mem)
{
    return ReadData(mem, length);
}

int32_t MediaDataSource::GetSize(int64_t& size)
{
    size = size_;
    return E_OK;
}

napi_value MediaAssetChangeRequestNapi::Init(napi_env env, napi_value exports)
{
    NapiClassInfo info = { .name = MEDIA_ASSET_CHANGE_REQUEST_CLASS,
        .ref = &constructor_,
        .constructor = Constructor,
        .props = {
            DECLARE_NAPI_PROPERTY("comment", MediaChangeRequestUtils::CreateComment(env)),
            DECLARE_NAPI_STATIC_FUNCTION("deleteLocalAssetsPermanentlyWithUri", JSDeleteLocalAssetsPermanentlyWithUri),
            DECLARE_NAPI_STATIC_FUNCTION("createAssetRequest", JSCreateAssetRequest),
            DECLARE_NAPI_STATIC_FUNCTION("createImageAssetRequest", JSCreateImageAssetRequest),
            DECLARE_NAPI_STATIC_FUNCTION("createVideoAssetRequest", JSCreateVideoAssetRequest),
            DECLARE_NAPI_STATIC_FUNCTION("deleteLocalAssetsPermanently", JSDeleteLocalAssetsPermanently),
            DECLARE_NAPI_STATIC_FUNCTION("deleteAssets", JSDeleteAssets),
            DECLARE_NAPI_FUNCTION("getAsset", JSGetAsset),
            DECLARE_NAPI_FUNCTION("setEditData", JSSetEditData),
            DECLARE_NAPI_FUNCTION("setCameraEditData", JSSetCameraEditData),
            DECLARE_NAPI_FUNCTION("setFavorite", JSSetFavorite),
            DECLARE_NAPI_FUNCTION("setHidden", JSSetHidden),
            DECLARE_NAPI_FUNCTION("setTitle", JSSetTitle),
            DECLARE_NAPI_FUNCTION("setUserComment", JSSetUserComment),
            DECLARE_NAPI_FUNCTION("getWriteCacheHandler", JSGetWriteCacheHandler),
            DECLARE_NAPI_FUNCTION("setLocation", JSSetLocation),
            DECLARE_NAPI_FUNCTION("addResource", JSAddResource),
            DECLARE_NAPI_FUNCTION("setEffectMode", JSSetEffectMode),
            DECLARE_NAPI_FUNCTION("setCameraShotKey", JSSetCameraShotKey),
            DECLARE_NAPI_FUNCTION("saveCameraPhoto", JSSaveCameraPhoto),
            DECLARE_NAPI_FUNCTION("discardCameraPhoto", JSDiscardCameraPhoto),
            DECLARE_NAPI_FUNCTION("setOrientation", JSSetOrientation),
            DECLARE_NAPI_FUNCTION("setSupportedWatermarkType", JSSetSupportedWatermarkType),
            DECLARE_NAPI_FUNCTION("setSupportedDeferredEffects", JSSetSupportedDeferredEffects),
            DECLARE_NAPI_FUNCTION("setDeferredEffectsStatus", JSSetDeferredEffectsStatus),
            DECLARE_NAPI_FUNCTION("setVideoEnhancementAttr", JSSetVideoEnhancementAttr),
            DECLARE_NAPI_FUNCTION("setHasAppLink", JSSetHasAppLink),
            DECLARE_NAPI_FUNCTION("setAppLinkState", JSSetAppLinkState),
            DECLARE_NAPI_FUNCTION("setAppLinkInfo", JSSetAppLink),
            DECLARE_NAPI_FUNCTION("setCompositeDisplayMode", JSSetCompositeDisplayMode),
            DECLARE_NAPI_FUNCTION("addResourceForPicker", JSAddResourceForPicker),
            DECLARE_NAPI_STATIC_FUNCTION("deleteLocalAssetsWithUri", JSDeleteLocalAssetsWithUri),
            DECLARE_NAPI_STATIC_FUNCTION("deleteCloudAssetsWithUri", JSDeleteCloudAssetsWithUri),
            DECLARE_NAPI_FUNCTION("setHiddenAttribute", JSSetHiddenAttribute),
            DECLARE_NAPI_FUNCTION("setTitleByFile", JSSetTitleByFile),
            DECLARE_NAPI_STATIC_FUNCTION("deleteAssetsPermanentlyWithUri", JSDeleteAssetsPermanentlyWithUri),
            DECLARE_NAPI_FUNCTION("setLivePhoto4dStatus", JSSetLivePhoto4dStatus),
            DECLARE_NAPI_FUNCTION("setMovingPhotoVersion", JSSetMovingPhotoVersion),
            DECLARE_NAPI_STATIC_FUNCTION("deleteLocalAssetsAndGetUris", JSDeleteLocalAssetsAndGetUris),
            DECLARE_NAPI_STATIC_FUNCTION("recoverAssetsAndGetUris", JSRecoverAssetsAndGetUris),
        } };
    MediaLibraryNapiUtils::NapiDefineClass(env, exports, info);
    return exports;
}

napi_value MediaAssetChangeRequestNapi::Constructor(napi_env env, napi_callback_info info)
{
    napi_value newTarget = nullptr;
    CHECK_ARGS(env, napi_get_new_target(env, info, &newTarget), JS_INNER_FAIL);
    CHECK_COND_RET(newTarget != nullptr, nullptr, "Failed to check new.target");

    size_t argc = ARGS_ONE;
    napi_value argv[ARGS_ONE] = { 0 };
    napi_value thisVar = nullptr;
    napi_valuetype valueType;
    FileAssetNapi* fileAssetNapi;
    CHECK_ARGS(env, napi_get_cb_info(env, info, &argc, argv, &thisVar, nullptr), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, argc == ARGS_ONE, "The number of parameters must be 1");
    CHECK_ARGS(env, napi_typeof(env, argv[PARAM0], &valueType), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, valueType == napi_object, "The asset parameter must be of type PhotoAsset");
    CHECK_ARGS(env, napi_unwrap(env, argv[PARAM0], reinterpret_cast<void**>(&fileAssetNapi)), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, fileAssetNapi != nullptr, "The PhotoAsset object is not a valid PhotoAsset");

    auto fileAssetPtr = fileAssetNapi->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAssetPtr != nullptr, "The asset parameter is not a valid PhotoAsset object");
    CHECK_COND_WITH_MESSAGE(env,
        fileAssetPtr->GetResultNapiType() == ResultNapiType::TYPE_PHOTOACCESS_HELPER &&
        (fileAssetPtr->GetMediaType() == MEDIA_TYPE_IMAGE || fileAssetPtr->GetMediaType() == MEDIA_TYPE_VIDEO),
        "The object is not a PhotoAccessHelper type or the photoType is invalid or the subType is invalid");

    unique_ptr<MediaAssetChangeRequestNapi> obj = make_unique<MediaAssetChangeRequestNapi>();
    CHECK_COND(env, obj != nullptr, JS_INNER_FAIL);
    obj->fileAsset_ = fileAssetPtr;
    CHECK_ARGS(env,
        napi_wrap(env, thisVar, reinterpret_cast<void*>(obj.get()), MediaAssetChangeRequestNapi::Destructor, nullptr,
            nullptr),
        JS_INNER_FAIL);
    obj.release();
    return thisVar;
}

static void DeleteCache(const string& cacheFileName)
{
    if (cacheFileName.empty()) {
        return;
    }

    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + cacheFileName;
    MediaFileUtils::UriAppendKeyValue(uri, API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri deleteCacheUri(uri);
    DataShare::DataSharePredicates predicates;
    int32_t ret = UserFileClient::Delete(deleteCacheUri, predicates);
    if (ret < 0) {
        NAPI_WARN_LOG("Failed to delete cache: %{private}s, error: %{public}d", cacheFileName.c_str(), ret);
    }
}

void MediaAssetChangeRequestNapi::Destructor(napi_env env, void* nativeObject, void* finalizeHint)
{
    auto* assetChangeRequest = reinterpret_cast<MediaAssetChangeRequestNapi*>(nativeObject);
    if (assetChangeRequest == nullptr) {
        return;
    }

    DeleteCache(assetChangeRequest->cacheFileName_);
    DeleteCache(assetChangeRequest->cacheMovingPhotoVideoName_);
    // 兜底清理：解析完成后未走到 AddResourceExecute 即析构时，临时容器文件需在此释放
    assetChangeRequest->DeleteTmpContainerFile();

    delete assetChangeRequest;
    assetChangeRequest = nullptr;
}

shared_ptr<FileAsset> MediaAssetChangeRequestNapi::GetFileAssetInstance() const
{
    return fileAsset_;
}

sptr<PhotoProxy> MediaAssetChangeRequestNapi::GetPhotoProxyObj()
{
    return photoProxy_;
}

void MediaAssetChangeRequestNapi::ReleasePhotoProxyObj()
{
    photoProxy_->Release();
    photoProxy_ = nullptr;
}

void MediaAssetChangeRequestNapi::RecordChangeOperation(AssetChangeOperation changeOperation)
{
    if ((changeOperation == AssetChangeOperation::GET_WRITE_CACHE_HANDLER ||
            changeOperation == AssetChangeOperation::ADD_RESOURCE ||
            changeOperation == AssetChangeOperation::ADD_FILTERS) &&
        Contains(AssetChangeOperation::CREATE_FROM_SCRATCH)) {
        assetChangeOperations_.insert(assetChangeOperations_.begin() + 1, changeOperation);
        return;
    }
    if (changeOperation == AssetChangeOperation::ADD_RESOURCE &&
        Contains(AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE)) {
        assetChangeOperations_.insert(assetChangeOperations_.begin(), changeOperation);
        return;
    }
    assetChangeOperations_.push_back(changeOperation);
}

void MediaAssetChangeRequestNapi::RecordChangeOperationForPicker(AssetChangeOperation changeOperation)
{
    if ((changeOperation == AssetChangeOperation::GET_WRITE_CACHE_HANDLER ||
            changeOperation == AssetChangeOperation::ADD_RESOURCE_FOR_PICKER ||
            changeOperation == AssetChangeOperation::ADD_FILTERS) &&
        Contains(AssetChangeOperation::CREATE_FROM_SCRATCH)) {
        assetChangeOperations_.insert(assetChangeOperations_.begin() + 1, changeOperation);
        return;
    }
    if (changeOperation == AssetChangeOperation::ADD_RESOURCE_FOR_PICKER &&
        Contains(AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE)) {
        assetChangeOperations_.insert(assetChangeOperations_.begin(), changeOperation);
        return;
    }
    assetChangeOperations_.push_back(changeOperation);
}

bool MediaAssetChangeRequestNapi::Contains(AssetChangeOperation changeOperation) const
{
    return std::find(assetChangeOperations_.begin(), assetChangeOperations_.end(), changeOperation) !=
           assetChangeOperations_.end();
}

bool MediaAssetChangeRequestNapi::ContainsResource(ResourceType resourceType) const
{
    return std::find(addResourceTypes_.begin(), addResourceTypes_.end(), resourceType) != addResourceTypes_.end();
}

bool MediaAssetChangeRequestNapi::IsMovingPhoto() const
{
    return fileAsset_ != nullptr &&
        (fileAsset_->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
        (fileAsset_->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::DEFAULT) &&
        fileAsset_->GetMovingPhotoEffectMode() == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)));
}

bool MediaAssetChangeRequestNapi::IsCinematicVideo() const
{
    return fileAsset_ != nullptr &&
        (fileAsset_->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO) ||
         fileAsset_->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO_V2));
}

bool MediaAssetChangeRequestNapi::CheckMovingPhotoResource(ResourceType resourceType) const
{
    if (resourceType == ResourceType::INVALID_RESOURCE) {
        NAPI_ERR_LOG("Invalid resource type");
        return false;
    }

    int addResourceTimes =
        std::count(assetChangeOperations_.begin(), assetChangeOperations_.end(), AssetChangeOperation::ADD_RESOURCE);
    // The single-file resource can only be added alone and once
    if (resourceType == ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE) {
        return !ContainsResource(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE) &&
            !ContainsResource(ResourceType::IMAGE_RESOURCE) &&
            !ContainsResource(ResourceType::VIDEO_RESOURCE) && addResourceTimes == 0;
    }
    // No more image or video resource is allowed after the single-file resource is added
    if (ContainsResource(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE)) {
        NAPI_ERR_LOG("The single-file moving photo resource has already been added");
        return false;
    }
    bool isResourceTypeVaild = !ContainsResource(resourceType);
    return isResourceTypeVaild && addResourceTimes <= 1; // currently, add resource no more than once
}

static const unordered_map<MovingPhotoEffectMode, unordered_map<ResourceType, bool>> EFFECT_MODE_RESOURCE_CHECK = {
    { MovingPhotoEffectMode::DEFAULT,
        { { ResourceType::IMAGE_RESOURCE, false }, { ResourceType::VIDEO_RESOURCE, false } } },
    { MovingPhotoEffectMode::BOUNCE_PLAY,
        { { ResourceType::IMAGE_RESOURCE, false }, { ResourceType::VIDEO_RESOURCE, true } } },
    { MovingPhotoEffectMode::LOOP_PLAY,
        { { ResourceType::IMAGE_RESOURCE, false }, { ResourceType::VIDEO_RESOURCE, true } } },
    { MovingPhotoEffectMode::CINEMA_GRAPH,
        { { ResourceType::IMAGE_RESOURCE, false }, { ResourceType::VIDEO_RESOURCE, true } } },
    { MovingPhotoEffectMode::LONG_EXPOSURE,
        { { ResourceType::IMAGE_RESOURCE, true }, { ResourceType::VIDEO_RESOURCE, false } } },
    { MovingPhotoEffectMode::MULTI_EXPOSURE,
        { { ResourceType::IMAGE_RESOURCE, true }, { ResourceType::VIDEO_RESOURCE, false } } },
    { MovingPhotoEffectMode::IMAGE_ONLY,
        { { ResourceType::IMAGE_RESOURCE, false }, { ResourceType::VIDEO_RESOURCE, false } } },
};

bool MediaAssetChangeRequestNapi::CheckEffectModeWriteOperation()
{
    if (fileAsset_ == nullptr) {
        NAPI_ERR_LOG("fileAsset is nullptr");
        return false;
    }

    if (fileAsset_->GetTimePending() != 0) {
        NAPI_ERR_LOG("Failed to check pending of fileAsset: %{public}" PRId64, fileAsset_->GetTimePending());
        return false;
    }

    MovingPhotoEffectMode effectMode = static_cast<MovingPhotoEffectMode>(fileAsset_->GetMovingPhotoEffectMode());
    auto iter = EFFECT_MODE_RESOURCE_CHECK.find(effectMode);
    if (iter == EFFECT_MODE_RESOURCE_CHECK.end()) {
        NAPI_ERR_LOG("Failed to check effect mode: %{public}d", static_cast<int32_t>(effectMode));
        return false;
    }

    bool isImageExist = ContainsResource(ResourceType::IMAGE_RESOURCE);
    bool isVideoExist = ContainsResource(ResourceType::VIDEO_RESOURCE);
    if (iter->second.at(ResourceType::IMAGE_RESOURCE) && !isImageExist) {
        NAPI_ERR_LOG("Failed to check image resource for effect mode: %{public}d", static_cast<int32_t>(effectMode));
        return false;
    }
    if (iter->second.at(ResourceType::VIDEO_RESOURCE) && !isVideoExist) {
        NAPI_ERR_LOG("Failed to check video resource for effect mode: %{public}d", static_cast<int32_t>(effectMode));
        return false;
    }
    return true;
}

bool MediaAssetChangeRequestNapi::CheckMovingPhotoWriteOperation()
{
    if (Contains(AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE)) {
        return CheckEffectModeWriteOperation();
    }

    bool containsAddResource = Contains(AssetChangeOperation::ADD_RESOURCE);
    bool containsAddResourceForPicker = Contains(AssetChangeOperation::ADD_RESOURCE_FOR_PICKER);
    if (!containsAddResource && !containsAddResourceForPicker) {
        return true;
    }

    bool isCreation = Contains(AssetChangeOperation::CREATE_FROM_SCRATCH);
    if (!isCreation) {
        return true;
    }

    int addResourceTimes =
        std::count(assetChangeOperations_.begin(), assetChangeOperations_.end(), AssetChangeOperation::ADD_RESOURCE);
    int addResourceForPickerTimes =
        std::count(assetChangeOperations_.begin(), assetChangeOperations_.end(),
            AssetChangeOperation::ADD_RESOURCE_FOR_PICKER);
    bool isImageExist = ContainsResource(ResourceType::IMAGE_RESOURCE);
    bool isVideoExist = ContainsResource(ResourceType::VIDEO_RESOURCE);
    // The single-file resource expands into image and video resources internally.
    // It can be added only once, no matter through addResource or through addResourceForPicker.
    if (ContainsResource(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE)) {
        int singleFileTimes = addResourceTimes + addResourceForPickerTimes;
        return singleFileTimes == 1 && isImageExist && isVideoExist;
    }
    // must add resource 2 times with image and video
    int movingPhotoAddResourceTimes = 2;
    return (addResourceTimes == movingPhotoAddResourceTimes && isImageExist && isVideoExist) ||
        (addResourceForPickerTimes == movingPhotoAddResourceTimes && isImageExist && isVideoExist);
}

static int32_t ValidateLatestPairAssetExistsIPC(const string &uniqueId, int32_t userId, bool &assetExists)
{
    ValidateLatestPairReqBody reqBody;
    ValidateLatestPairRespBody respBody;
    reqBody.uniqueId = uniqueId;
    uint32_t businessCode = static_cast<uint32_t>(
        MediaLibraryBusinessCode::PAH_VALIDATE_LIVEPHOTO_4D_LATEST_PAIR);
    std::unordered_map<std::string, std::string> headerMap{
        {PhotoColumn::UNIQUE_ID, uniqueId}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t err = IPC::UserDefineIPCClient().SetUserId(userId).SetHeader(headerMap).Call(businessCode,
        reqBody, respBody);
    if (err != E_OK) {
        NAPI_ERR_LOG("ValidateLatestPair IPC failed, err:%{public}d", err);
        return E_ERR;
    }
    assetExists = respBody.assetExists;
    return E_OK;
}

static bool ValidateLatestPairAssetExists(const string &latestPair, int32_t userId = -1)
{
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::UNIQUE_ID, latestPair);
    std::vector<std::string> columns { MediaColumn::MEDIA_ID };
    Uri uri(CONST_PAH_QUERY_PHOTO);
    OperationObject object = OperationObject::UNKNOWN_OBJECT;
    if (!MediaAssetRdbStore::GetInstance()->IsQueryAccessibleViaSandBox(uri, object, predicates) || userId != -1) {
        bool assetExists = false;
        int32_t ret = ValidateLatestPairAssetExistsIPC(latestPair, userId, assetExists);
        return ret == E_OK && assetExists;
    }
    int errCode = 0;
    auto resultSet = UserFileClient::Query(uri, predicates, columns, errCode, userId);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != E_OK) {
        NAPI_ERR_LOG("ValidateLatestPair: asset not found for uniqueId");
        return false;
    }
    return true;
}

bool MediaAssetChangeRequestNapi::CheckSetLivePhoto4dStatus(
    napi_env env, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    bool containsSetLivePhoto4dStatus = Contains(AssetChangeOperation::SET_LIVEPHOTO_4D_STATUS);
    if (containsSetLivePhoto4dStatus) {
        NAPI_INFO_LOG("livePhoto4d:start CheckSetLivePhoto4dStatus");

        int32_t livePhoto4dStatus = fileAsset_->GetLivePhoto4dStatus();
        NAPI_INFO_LOG("livePhoto4d:livePhoto4dStatus is:%{public}d", livePhoto4dStatus);
        // 校验livePhoto4dStatus是否在枚举范围
        if (!MediaFileUtils::CheckLivePhoto4dStatus(livePhoto4dStatus)) {
            NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                "livePhoto4d:invalid live photo 4d status");
            return false;
        }
        if (MediaFileUtils::IsLivePhoto4dEffect(livePhoto4dStatus)) {
            // 子弹时刻效果设置
            bool isValid = false;
            int32_t subtype = creationValuesBucket_.Get(PhotoColumn::PHOTO_SUBTYPE, isValid);
            bool containsAddResource = Contains(AssetChangeOperation::ADD_RESOURCE);
            // 子弹时刻效果设置，必须和创建动态照片一起调用
            if (!containsAddResource || subtype != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
                NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                    "livePhoto4d:set asset to live photo 4d, must be combined with the add moving photo");
                return false;
            }
            // 子弹时刻效果设置，livephoto_4d_latest_pair必须非空
            string latestPair = fileAsset_->GetLivePhoto4dLatestPair();
            if (latestPair.empty()) {
                NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                    "livePhoto4d:livephoto_4d_latest_pair cannot be empty when setting effect type");
                return false;
            }
            // 子弹时刻效果设置，livephoto_4d_latest_pair必须为有效的unique_id
            if (!MediaFileUtils::IsValidUuid(latestPair)) {
                NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                    "livePhoto4d:livephoto_4d_latest_pair is not a valid uuid");
                return false;
            }
            int32_t userId = fileAsset_ != nullptr ? fileAsset_->GetUserId() : -1;
            // 子弹时刻效果设置，livephoto_4d_latest_pair必须存在对应的资产
            if (!ValidateLatestPairAssetExists(latestPair, userId)) {
                NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                    "livePhoto4d:livephoto_4d_latest_pair must have corresponding asset");
                return false;
            }
        } else {
            // 非子弹时刻效果设置，livephoto_4d_latest_pair必须为空
            string latestPair = fileAsset_->GetLivePhoto4dLatestPair();
            if (!latestPair.empty()) {
                NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                    "livePhoto4d:livephoto_4d_latest_pair must be empty when setting non-effect type");
                return false;
            }
        }
    }
    return true;
}

bool MediaAssetChangeRequestNapi::CheckChangeOperations(napi_env env,
    unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    if (assetChangeOperations_.empty()) {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "No pending change request to apply");
        return false;
    }

    bool isCreateFromScratch = Contains(AssetChangeOperation::CREATE_FROM_SCRATCH);
    bool isCreateFromUri = Contains(AssetChangeOperation::CREATE_FROM_URI);
    bool containsEdit = Contains(AssetChangeOperation::SET_EDIT_DATA) ||
        Contains(AssetChangeOperation::SET_CAMERA_EDIT_DATA);
    bool containsGetHandler = Contains(AssetChangeOperation::GET_WRITE_CACHE_HANDLER);
    bool containsAddResource = Contains(AssetChangeOperation::ADD_RESOURCE);
    bool containsAddResourceForPicker = Contains(AssetChangeOperation::ADD_RESOURCE_FOR_PICKER);
    bool isSaveCameraPhoto = Contains(AssetChangeOperation::SAVE_CAMERA_PHOTO);
    bool containsSetLivePhoto4dStatus = Contains(AssetChangeOperation::SET_LIVEPHOTO_4D_STATUS);
    context->isCameraEditData = Contains(AssetChangeOperation::SET_CAMERA_EDIT_DATA);
    if ((isCreateFromScratch || containsEdit) && !containsGetHandler && !containsAddResource &&
        !containsAddResourceForPicker && !isSaveCameraPhoto && !containsSetLivePhoto4dStatus) {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Cannot create or edit asset without data to write");
        return false;
    }

    if (containsEdit && (isCreateFromScratch || isCreateFromUri)) {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Cannot create and edit at the same time");
        return false;
    }

    auto fileAsset = GetFileAssetInstance();
    if (fileAsset == nullptr) {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "The PhotoAsset is not a valid PhotoAsset object");
        return false;
    }

    AssetChangeOperation firstOperation = assetChangeOperations_.front();
    if (fileAsset->GetId() <= 0 && firstOperation != AssetChangeOperation::CREATE_FROM_SCRATCH &&
        firstOperation != AssetChangeOperation::CREATE_FROM_URI) {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Invalid asset change request, the asset ID is invalid");
        return false;
    }

    bool isMovingPhoto = IsMovingPhoto();
    if (isMovingPhoto && !CheckMovingPhotoWriteOperation()) {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Invalid write operation for moving photo");
        return false;
    }

    return true;
}

uint32_t MediaAssetChangeRequestNapi::FetchAddCacheFileId()
{
    uint32_t id = cacheFileId_.fetch_add(1);
    return id;
}

void MediaAssetChangeRequestNapi::SetCacheFileName(string& fileName)
{
    cacheFileName_ = fileName;
}

void MediaAssetChangeRequestNapi::SetCacheMovingPhotoVideoName(string& fileName)
{
    cacheMovingPhotoVideoName_ = fileName;
}

string MediaAssetChangeRequestNapi::GetFileRealPath() const
{
    return realPath_;
}

AddResourceMode MediaAssetChangeRequestNapi::GetAddResourceMode() const
{
    return addResourceMode_;
}

void* MediaAssetChangeRequestNapi::GetDataBuffer() const
{
    return dataBuffer_;
}

size_t MediaAssetChangeRequestNapi::GetDataBufferSize() const
{
    return dataBufferSize_;
}

string MediaAssetChangeRequestNapi::GetMovingPhotoVideoPath() const
{
    return movingPhotoVideoRealPath_;
}

AddResourceMode MediaAssetChangeRequestNapi::GetMovingPhotoVideoMode() const
{
    return movingPhotoVideoResourceMode_;
}

void* MediaAssetChangeRequestNapi::GetMovingPhotoVideoBuffer() const
{
    return movingPhotoVideoDataBuffer_;
}

size_t MediaAssetChangeRequestNapi::GetMovingPhotoVideoSize() const
{
    return movingPhotoVideoBufferSize_;
}

string MediaAssetChangeRequestNapi::GetCacheMovingPhotoVideoName() const
{
    return cacheMovingPhotoVideoName_;
}

void MediaAssetChangeRequestNapi::SetImageFileType(int32_t imageFileType)
{
    imageFileType_ = imageFileType;
}

int32_t MediaAssetChangeRequestNapi::GetImageFileType()
{
    return imageFileType_;
}

void MediaAssetChangeRequestNapi::SetIsWriteGpsAdvanced(bool val)
{
    isWriteGpsAdvanced_ = val;
}

bool MediaAssetChangeRequestNapi::GetIsWriteGpsAdvanced()
{
    return isWriteGpsAdvanced_;
}

void MediaAssetChangeRequestNapi::SetCompositeDisplayMode(int32_t val)
{
    compositeDisplayMode_ = val;
}

int32_t MediaAssetChangeRequestNapi::GetCompositeDisplayMode()
{
    return compositeDisplayMode_;
}

void MediaAssetChangeRequestNapi::SetMovingPhotoVersion(uint32_t movingPhotoVersion)
{
    movingPhotoVersion_ = movingPhotoVersion;
}

uint32_t MediaAssetChangeRequestNapi::GetMovingPhotoVersion()
{
    return movingPhotoVersion_;
}

void MediaAssetChangeRequestNapi::SetSingleFileExtraData(const std::string &extraData)
{
    singleFileExtraData_ = extraData;
}

std::string MediaAssetChangeRequestNapi::GetSingleFileExtraData()
{
    return singleFileExtraData_;
}

void MediaAssetChangeRequestNapi::SetIsSingleFileSource(bool isSingleFileSource)
{
    isSingleFileSource_ = isSingleFileSource;
}

bool MediaAssetChangeRequestNapi::GetIsSingleFileSource()
{
    return isSingleFileSource_;
}

void MediaAssetChangeRequestNapi::SetIsOriginalImageResource(bool val)
{
    isOriginalImageResource_ = val;
}

bool MediaAssetChangeRequestNapi::GetIsOriginalImageResource()
{
    return isOriginalImageResource_;
}

napi_value MediaAssetChangeRequestNapi::JSGetAsset(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_ARGS_THROW_INVALID_PARAM(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_ZERO, ARGS_ZERO));

    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset != nullptr, JS_INNER_FAIL,
        "The asset parameter is not a valid PhotoAsset object");
    if (fileAsset->GetId() > 0) {
        return FileAssetNapi::CreatePhotoAsset(env, fileAsset);
    }

    // FileAsset object has not been actually created, return null.
    napi_value nullValue;
    napi_get_null(env, &nullValue);
    return nullValue;
}

static bool HasWritePermission()
{
    AccessTokenID tokenCaller = IPCSkeleton::GetSelfTokenID();
    int result = AccessTokenKit::VerifyAccessToken(tokenCaller, PERM_WRITE_IMAGEVIDEO);
    return result == PermissionState::PERMISSION_GRANTED;
}

static bool HasAccessMedialibThumbDbPermission()
{
    AccessTokenID tokenCaller = IPCSkeleton::GetSelfTokenID();
    int result = AccessTokenKit::VerifyAccessToken(tokenCaller, PERM_ACCESS_MEDIALIB_THUMB_DB);
    return result == PermissionState::PERMISSION_GRANTED;
}

static bool CheckMovingPhotoCreationArgs(MediaAssetChangeRequestAsyncContext& context)
{
    bool isValid = false;
    int32_t mediaType = context.valuesBucket.Get(CONST_MEDIA_DATA_DB_MEDIA_TYPE, isValid);
    if (!isValid) {
        NAPI_ERR_LOG("Failed to get media type");
        return false;
    }

    if (mediaType != static_cast<int32_t>(MEDIA_TYPE_IMAGE)) {
        NAPI_ERR_LOG("Failed to check media type (%{public}d) for moving photo", mediaType);
        return false;
    }

    string extension = context.valuesBucket.Get(CONST_ASSET_EXTENTION, isValid);
    if (isValid) {
        return MediaFileUtils::CheckMovingPhotoExtension(extension);
    }

    string displayName = context.valuesBucket.Get(CONST_MEDIA_DATA_DB_NAME, isValid);
    return isValid && MediaFileUtils::CheckMovingPhotoExtension(MediaFileUtils::GetExtensionFromPath(displayName));
}

static napi_status CheckCreateOption(MediaAssetChangeRequestAsyncContext& context, bool isSystemApi)
{
    bool isValid = false;
    int32_t subtype = context.valuesBucket.Get(PhotoColumn::PHOTO_SUBTYPE, isValid);
    if (isValid) {
        if (subtype < static_cast<int32_t>(PhotoSubType::DEFAULT) ||
            subtype >= static_cast<int32_t>(PhotoSubType::SUBTYPE_END)) {
            NAPI_ERR_LOG("Failed to check subtype: %{public}d", subtype);
            return napi_invalid_arg;
        }

        // check media type and extension for moving photo
        if (subtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) &&
            !CheckMovingPhotoCreationArgs(context)) {
            NAPI_ERR_LOG("Failed to check creation args for moving photo");
            return napi_invalid_arg;
        }

        // check subtype for public api
        if (!isSystemApi && subtype != static_cast<int32_t>(PhotoSubType::DEFAULT) &&
            subtype != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
            NAPI_ERR_LOG("Failed to check subtype: %{public}d", subtype);
            return napi_invalid_arg;
        }
    }

    string cameraShotKey = context.valuesBucket.Get(PhotoColumn::CAMERA_SHOT_KEY, isValid);
    if (isValid) {
        if (cameraShotKey.size() < CAMERA_SHOT_KEY_SIZE) {
            NAPI_ERR_LOG("cameraShotKey is not null but is less than CAMERA_SHOT_KEY_SIZE");
            return napi_invalid_arg;
        }
        if (subtype == static_cast<int32_t>(PhotoSubType::SCREENSHOT)) {
            NAPI_ERR_LOG("cameraShotKey is not null with subtype is SCREENSHOT");
            return napi_invalid_arg;
        } else {
            context.valuesBucket.Put(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::CAMERA));
        }
    }
    return napi_ok;
}

static napi_status ParseAssetCreateOptions(napi_env env, napi_value arg, MediaAssetChangeRequestAsyncContext& context,
    const map<string, string>& createOptionsMap, bool isSystemApi)
{
    for (const auto& iter : createOptionsMap) {
        string param = iter.first;
        bool present = false;
        napi_status result = napi_has_named_property(env, arg, param.c_str(), &present);
        CHECK_COND_RET(result == napi_ok, result, "Failed to check named property");
        if (!present) {
            continue;
        }
        napi_value value;
        result = napi_get_named_property(env, arg, param.c_str(), &value);
        CHECK_COND_RET(result == napi_ok, result, "Failed to get named property");
        napi_valuetype valueType = napi_undefined;
        result = napi_typeof(env, value, &valueType);
        CHECK_COND_RET(result == napi_ok, result, "Failed to get value type");
        if (param == USER_ID && valueType == napi_number) {
            int32_t number = -1;
            result = napi_get_value_int32(env, value, &number);
            CHECK_COND_RET(result == napi_ok, result, "Failed to get int32_t");
            context.userId_ = number;
        }
        if (valueType == napi_number) {
            int32_t number = 0;
            result = napi_get_value_int32(env, value, &number);
            CHECK_COND_RET(result == napi_ok, result, "Failed to get int32_t");
            context.valuesBucket.Put(iter.second, number);
        } else if (valueType == napi_boolean) {
            bool isTrue = false;
            result = napi_get_value_bool(env, value, &isTrue);
            CHECK_COND_RET(result == napi_ok, result, "Failed to get bool");
            context.valuesBucket.Put(iter.second, isTrue);
        } else if (valueType == napi_string) {
            char buffer[ARG_BUF_SIZE];
            size_t res = 0;
            result = napi_get_value_string_utf8(env, value, buffer, ARG_BUF_SIZE, &res);
            CHECK_COND_RET(result == napi_ok, result, "Failed to get string");
            context.valuesBucket.Put(iter.second, string(buffer));
        } else if (valueType == napi_undefined || valueType == napi_null) {
            continue;
        } else {
            NAPI_ERR_LOG("valueType %{public}d is unaccepted", static_cast<int>(valueType));
            return napi_invalid_arg;
        }
    }
    return CheckCreateOption(context, isSystemApi);
}

static napi_value ParseArgsCreateAssetSystem(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    // Parse displayName.
    string displayName;
    MediaType mediaType;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::GetParamStringPathMax(env, context->argv[PARAM1], displayName) == napi_ok,
        "The fileUri parameter must be a string and within length limit");
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName) == E_OK,
        "The file name is invalid (contains \"..\", empty title, or exceeds 255 characters)");
    mediaType = MediaFileUtils::GetMediaType(displayName);
    CHECK_COND_WITH_MESSAGE(env, mediaType == MEDIA_TYPE_IMAGE || mediaType == MEDIA_TYPE_VIDEO,
        "The file type is not IMAGE or VIDEO");
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_NAME, displayName);
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_MEDIA_TYPE, static_cast<int32_t>(mediaType));

    // Parse options if exists.
    if (context->argc == ARGS_THREE) {
        napi_valuetype valueType;
        napi_value createOptionsNapi = context->argv[PARAM2];
        CHECK_COND_WITH_MESSAGE(
            env, napi_typeof(env, createOptionsNapi, &valueType) == napi_ok, "The options parameter must be an object");
        if (valueType != napi_object) {
            NAPI_ERR_LOG("Napi type is wrong in PhotoCreateOptions");
            return nullptr;
        }

        CHECK_COND_WITH_MESSAGE(env,
            ParseAssetCreateOptions(env, createOptionsNapi, *context, PHOTO_CREATE_OPTIONS_PARAM, true) == napi_ok,
            "Invalid subtype value or the subtype is MOVING_PHOTO but mediaType is not IMAGE or extension is not "
            "a supported moving photo format");
    }
    RETURN_NAPI_TRUE(env);
}

static napi_value ParseArgsCreateAssetCommon(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    // Parse photoType.
    MediaType mediaType;
    int32_t type = 0;
    CHECK_COND_WITH_MESSAGE(
        env, napi_get_value_int32(env, context->argv[PARAM1], &type) == napi_ok,
        "The photoType parameter must be a number");
    mediaType = static_cast<MediaType>(type);
    CHECK_COND_WITH_MESSAGE(env, mediaType == MEDIA_TYPE_IMAGE || mediaType == MEDIA_TYPE_VIDEO,
        "The photoType must be IMAGE(1) or VIDEO(2)");

    // Parse extension.
    string extension;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::GetParamStringPathMax(env, context->argv[PARAM2], extension) == napi_ok,
        "The extension parameter must be a string and within 260 characters");
    CHECK_COND_WITH_MESSAGE(env, mediaType == MediaFileUtils::GetMediaTypeFromExtension(extension),
        "The extension does notmatch the photoType");
    context->valuesBucket.Put(CONST_ASSET_EXTENTION, extension);
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_MEDIA_TYPE, static_cast<int32_t>(mediaType));

    // Parse options if exists.
    if (context->argc == ARGS_FOUR) {
        napi_valuetype valueType;
        napi_value createOptionsNapi = context->argv[PARAM3];
        CHECK_COND_WITH_MESSAGE(
            env, napi_typeof(env, createOptionsNapi, &valueType) == napi_ok, "The options parameter must be an object");
        if (valueType != napi_object) {
            NAPI_ERR_LOG("Napi type is wrong in CreateOptions");
            return nullptr;
        }

        CHECK_COND_WITH_MESSAGE(env,
            ParseAssetCreateOptions(env, createOptionsNapi, *context, CREATE_OPTIONS_PARAM, false) == napi_ok,
            "Invalid subtype value or the subtype is MOVING_PHOTO but mediaType is not IMAGE or extension is not a "
            "supported moving photo format");
    }

    bool isValid = false;
    string title = context->valuesBucket.Get(PhotoColumn::MEDIA_TITLE, isValid);
    if (!isValid) {
        title = mediaType == MEDIA_TYPE_IMAGE ? DEFAULT_TITLE_IMG_PREFIX : DEFAULT_TITLE_VIDEO_PREFIX;
        title += MediaFileUtils::StrCreateTime(DEFAULT_TITLE_TIME_FORMAT, MediaFileUtils::UTCTimeSeconds());
        context->valuesBucket.Put(PhotoColumn::MEDIA_TITLE, title);
    }

    string displayName = title + "." + extension;
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName, true) == E_OK,
        "The generated file name is invalid or too long");
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_NAME, displayName);
    RETURN_NAPI_TRUE(env);
}

static napi_value ParseArgsCreateAsset(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    constexpr size_t minArgs = ARGS_TWO;
    constexpr size_t maxArgs = ARGS_FOUR;
    napi_value result = nullptr;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, context, minArgs, maxArgs) == napi_ok,
        "The number of parameters must be between 2 and 4");

    napi_valuetype valueType;
    CHECK_COND_WITH_MESSAGE(
        env, napi_typeof(env, context->argv[PARAM1], &valueType) == napi_ok,
        "The photoType parameter must be number or the fileUri parameter must be string");
    if (valueType == napi_string) {
        if (!MediaLibraryNapiUtils::IsSystemApp()) {
            NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
            return nullptr;
        }
        CHECK_COND_WITH_MESSAGE(env, context->argc <= ARGS_THREE, "The number of parameters must be between 2 and 3");
        result = ParseArgsCreateAssetSystem(env, info, context);
    } else if (valueType == napi_number) {
        result = ParseArgsCreateAssetCommon(env, info, context);
    } else {
        NAPI_ERR_LOG("param type %{public}d is invalid", static_cast<int32_t>(valueType));
        return nullptr;
    }
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaAssetChangeRequestNapi::InitUserFileClient(env, info, context->userId_),
        JS_INNER_FAIL, "User file service initialization failed, please check if the context is valid and retry");
    return result;
}

napi_value MediaAssetChangeRequestNapi::JSCreateAssetRequest(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("CreateAssetRequest Start");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsCreateAsset(env, info, asyncContext), "Failed to parse args");

    bool isValid = false;
    string displayName = asyncContext->valuesBucket.Get(CONST_MEDIA_DATA_DB_NAME, isValid);
    int32_t subtype = asyncContext->valuesBucket.Get(PhotoColumn::PHOTO_SUBTYPE, isValid); // default is 0
    auto emptyFileAsset = make_unique<FileAsset>();
    emptyFileAsset->SetDisplayName(displayName);
    emptyFileAsset->SetTitle(MediaFileUtils::GetTitleFromDisplayName(displayName));
    emptyFileAsset->SetMediaType(MediaFileUtils::GetMediaType(displayName));
    emptyFileAsset->SetPhotoSubType(subtype);
    emptyFileAsset->SetTimePending(CREATE_ASSET_REQUEST_PENDING);
    emptyFileAsset->SetResultNapiType(ResultNapiType::TYPE_PHOTOACCESS_HELPER);
    emptyFileAsset->SetUserId(asyncContext->userId_);
    napi_value fileAssetNapi = FileAssetNapi::CreateFileAsset(env, emptyFileAsset);
    CHECK_COND(env, fileAssetNapi != nullptr, JS_INNER_FAIL);

    napi_value constructor = nullptr;
    napi_value instance = nullptr;
    CHECK_ARGS(env, napi_get_reference_value(env, constructor_, &constructor), JS_INNER_FAIL);
    CHECK_ARGS(env, napi_new_instance(env, constructor, 1, &fileAssetNapi, &instance), JS_INNER_FAIL);
    CHECK_COND(env, instance != nullptr, JS_INNER_FAIL);

    MediaAssetChangeRequestNapi* changeRequest = nullptr;
    CHECK_ARGS(env, napi_unwrap(env, instance, reinterpret_cast<void**>(&changeRequest)), JS_INNER_FAIL);
    CHECK_COND(env, changeRequest != nullptr, JS_INNER_FAIL);
    changeRequest->creationValuesBucket_ = std::move(asyncContext->valuesBucket);
    changeRequest->RecordChangeOperation(AssetChangeOperation::CREATE_FROM_SCRATCH);
    return instance;
}

static napi_value ParseFileUri(napi_env env, napi_value arg, MediaType mediaType,
    unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    string fileUriStr;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::GetParamStringPathMax(env, arg, fileUriStr) == napi_ok,
        "The fileUri parameter must be a string and within length limit");
    AppFileService::ModuleFileUri::FileUri fileUri(fileUriStr);
    string path = fileUri.GetRealPath();
    CHECK_COND(env, PathToRealPath(path, context->realPath), JS_ERR_NO_SUCH_FILE);
    NAPI_INFO_LOG("ParseFileUri context->realPath %{public}d",
        static_cast<int32_t>(MediaFileUtils::GetMediaType(context->realPath)));
    NAPI_INFO_LOG("ParseFileUri input media type %{public}d", static_cast<int32_t>(mediaType));

    CHECK_COND_WITH_MESSAGE(env, mediaType == MediaFileUtils::GetMediaType(context->realPath),
        "The file type does not match the expected type");
    RETURN_NAPI_TRUE(env);
}

static napi_value ParseArgsCreateAssetFromFileUri(napi_env env, napi_callback_info info, MediaType mediaType,
    unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, context, ARGS_TWO, ARGS_TWO) == napi_ok,
        "The number of parameeters must be 2");
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaAssetChangeRequestNapi::InitUserFileClient(env, info), JS_INNER_FAIL,
        "The contxt parameter is invalid or not properly initialized, please pass a valid Context obtained from the "
        "application context");
    return ParseFileUri(env, context->argv[PARAM1], mediaType, context);
}

napi_value MediaAssetChangeRequestNapi::CreateAssetRequestFromRealPath(napi_env env, const string& realPath)
{
    string displayName = MediaFileUtils::GetFileName(realPath);
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName, true) == E_OK,
        "The file name is invalid (contains \"..\", empty title, or exceeds 255 characters)");
    string title = MediaFileUtils::GetTitleFromDisplayName(displayName);
    MediaType mediaType = MediaFileUtils::GetMediaType(displayName);
    auto emptyFileAsset = make_unique<FileAsset>();
    emptyFileAsset->SetDisplayName(displayName);
    emptyFileAsset->SetTitle(title);
    emptyFileAsset->SetMediaType(mediaType);
    emptyFileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::DEFAULT));
    emptyFileAsset->SetTimePending(CREATE_ASSET_REQUEST_PENDING);
    emptyFileAsset->SetResultNapiType(ResultNapiType::TYPE_PHOTOACCESS_HELPER);
    napi_value fileAssetNapi = FileAssetNapi::CreateFileAsset(env, emptyFileAsset);
    CHECK_COND(env, fileAssetNapi != nullptr, JS_INNER_FAIL);

    napi_value constructor = nullptr;
    napi_value instance = nullptr;
    CHECK_ARGS(env, napi_get_reference_value(env, constructor_, &constructor), JS_INNER_FAIL);
    CHECK_ARGS(env, napi_new_instance(env, constructor, 1, &fileAssetNapi, &instance), JS_INNER_FAIL);
    CHECK_COND(env, instance != nullptr, JS_INNER_FAIL);

    MediaAssetChangeRequestNapi* changeRequest = nullptr;
    CHECK_ARGS(env, napi_unwrap(env, instance, reinterpret_cast<void**>(&changeRequest)), JS_INNER_FAIL);
    CHECK_COND(env, changeRequest != nullptr, JS_INNER_FAIL);
    changeRequest->realPath_ = realPath;
    changeRequest->creationValuesBucket_.Put(CONST_MEDIA_DATA_DB_NAME, displayName);
    changeRequest->creationValuesBucket_.Put(CONST_ASSET_EXTENTION, MediaFileUtils::GetExtensionFromPath(displayName));
    changeRequest->creationValuesBucket_.Put(CONST_MEDIA_DATA_DB_MEDIA_TYPE, static_cast<int32_t>(mediaType));
    changeRequest->creationValuesBucket_.Put(PhotoColumn::MEDIA_TITLE, title);
    changeRequest->RecordChangeOperation(AssetChangeOperation::CREATE_FROM_URI);
    return instance;
}

napi_value MediaAssetChangeRequestNapi::JSCreateImageAssetRequest(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("CreateImageAssetRequest Start");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsCreateAssetFromFileUri(env, info, MediaType::MEDIA_TYPE_IMAGE, asyncContext),
        "Failed to parse args");
    return CreateAssetRequestFromRealPath(env, asyncContext->realPath);
}

napi_value MediaAssetChangeRequestNapi::JSCreateVideoAssetRequest(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("CreateVideoAssetRequest start");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsCreateAssetFromFileUri(env, info, MediaType::MEDIA_TYPE_VIDEO, asyncContext),
        "Failed to parse args");
    return CreateAssetRequestFromRealPath(env, asyncContext->realPath);
}

static napi_value initDeleteRequest(napi_env env, MediaAssetChangeRequestAsyncContext& context,
    OHOS::AAFwk::Want& request, shared_ptr<DeleteCallback>& callback)
{
    request.SetElementName(DELETE_UI_PACKAGE_NAME, DELETE_UI_EXT_ABILITY_NAME);
    request.SetParam(DELETE_UI_EXTENSION_TYPE, DELETE_UI_REQUEST_TYPE);

    CHECK_COND(env, !context.appName.empty(), JS_INNER_FAIL);
    request.SetParam(DELETE_UI_APPNAME, context.appName);

    request.SetParam(DELETE_UI_URIS, context.uris);
    callback->SetUris(context.uris);

    napi_valuetype valueType = napi_undefined;
    CHECK_COND_WITH_MESSAGE(env, context.argc >= ARGS_THREE && context.argc <= ARGS_FOUR, "Failed to check args");
    napi_value func = context.argv[PARAM1];
    CHECK_ARGS(env, napi_typeof(env, func, &valueType), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, valueType == napi_function, "Failed to check args");
    callback->SetFunc(func);
    RETURN_NAPI_TRUE(env);
}

bool StrIsNumber(const string &str)
{
    if (str.empty()) {
        NAPI_ERR_LOG("StrIsNumber input is empty");
        return false;
    }

    for (char const &c : str) {
        if (isdigit(c) == 0) {
            return false;
        }
    }
    return true;
}

static napi_value ParseArgsDeleteAssets(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    constexpr size_t minArgs = ARGS_THREE;
    constexpr size_t maxArgs = ARGS_FOUR;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, context, minArgs, maxArgs) == napi_ok,
        "The number of parameters is invalid, excepted 2parameters (context, assets)");
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaAssetChangeRequestNapi::InitUserFileClient(env, info), JS_INNER_FAIL,
        "User file service initialization failed, please check if the context is valid and retry");

    napi_valuetype valueType = napi_undefined;
    CHECK_ARGS(env, napi_typeof(env, context->argv[PARAM1], &valueType), JS_INNER_FAIL);
    CHECK_COND(env, valueType == napi_function, JS_INNER_FAIL);

    vector<string> uris;
    vector<napi_value> napiValues;
    CHECK_NULLPTR_RET(MediaLibraryNapiUtils::GetNapiValueArray(env, context->argv[PARAM2], napiValues));
    CHECK_COND_WITH_MESSAGE(env, !napiValues.empty(), "The assets array is empty");
    CHECK_ARGS(env, napi_typeof(env, napiValues.front(), &valueType), JS_INNER_FAIL);
    if (valueType == napi_string) { // array of asset uri
        CHECK_NULLPTR_RET(MediaLibraryNapiUtils::GetStringArray(env, napiValues, uris));
    } else if (valueType == napi_object) { // array of asset object
        CHECK_NULLPTR_RET(MediaLibraryNapiUtils::GetUriArrayFromAssets(env, napiValues, uris));
    } else {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "The array element type must be string (URI) or PhotoAsset object");
        return nullptr;
    }

    CHECK_COND_WITH_MESSAGE(env, !uris.empty(), "The assets array is empty");
    for (const auto& uri : uris) {
        std::string userId = MediaLibraryNapiUtils::GetUserIdFromUri(uri);
        context->userId_ = StrIsNumber(userId) ? stoi(userId) : -1;
        CHECK_COND_WITH_MSG(env, uri.find(PhotoColumn::PHOTO_URI_PREFIX) != string::npos, JS_E_URI,
            "The URI format is incorrect or the URI does not exit");
    }

    NAPI_INFO_LOG("DeleteAssetsExecute size:%{public}zu", uris.size());
    context->uris = uris;
    RETURN_NAPI_TRUE(env);
}

static void DeleteAssetsExecute(napi_env env, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("DeleteAssetsExecute");

    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_IF_EQUAL(!context->uris.empty(), "uris is empty");

    TrashPhotosReqBody reqBody;
    reqBody.uris = context->uris;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::PAH_SYS_TRASH_PHOTOS);
    int32_t changedRows = IPC::UserDefineIPCClient().SetUserId(context->userId_).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context->SaveError(changedRows);
        NAPI_ERR_LOG("Failed to delete assets, err: %{public}d", changedRows);
    }
}

static void DeleteAssetsCompleteCallback(napi_env env, napi_status status, void* data)
{
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        jsContext->status = true;
    } else {
        context->HandleError(env, jsContext->error);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
}

napi_value MediaAssetChangeRequestNapi::JSDeleteAssets(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("enter");
    MediaLibraryTracer tracer;
    tracer.Start("JSDeleteAssets");

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsDeleteAssets(env, info, asyncContext), "Failed to parse args");
    if (MediaLibraryNapiUtils::IsSystemApp()) {
        return MediaLibraryNapiUtils::NapiCreateAsyncWork(
            env, asyncContext, "ChangeRequestDeleteAssets", DeleteAssetsExecute, DeleteAssetsCompleteCallback);
    }

#ifdef HAS_ACE_ENGINE_PART
    // Deletion control by ui extension
    CHECK_COND_WITH_ERR_MESSAGE(env, HasWritePermission(), OHOS_PERMISSION_DENIED_CODE,
        "The app lacks permission to write image and video assets. (Permission: "
        + string(PERM_WRITE_IMAGEVIDEO) + ")");
    CHECK_COND_WITH_MESSAGE(
        env, asyncContext->uris.size() <= MAX_DELETE_NUMBER, "No more than 300 assets can be deleted at one time");
    auto context = OHOS::AbilityRuntime::GetStageModeContext(env, asyncContext->argv[PARAM0]);
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "The context parameter is invalid");
    auto abilityContext = OHOS::AbilityRuntime::Context::ConvertTo<OHOS::AbilityRuntime::AbilityContext>(context);
    CHECK_COND(env, abilityContext != nullptr, JS_INNER_FAIL);
    auto abilityInfo = abilityContext->GetAbilityInfo();
    abilityContext->GetResourceManager()->GetStringById(abilityInfo->labelId, asyncContext->appName);
    auto uiContent = abilityContext->GetUIContent();
    CHECK_COND(env, uiContent != nullptr, JS_INNER_FAIL);

    auto callback = std::make_shared<DeleteCallback>(env, uiContent);
    OHOS::Ace::ModalUIExtensionCallbacks extensionCallback = {
        ([callback](auto arg) { callback->OnRelease(arg); }),
        ([callback](auto arg1, auto arg2) { callback->OnResult(arg1, arg2); }),
        ([callback](auto arg) { callback->OnReceive(arg); }),
        ([callback](auto arg1, auto arg2, auto arg3) { callback->OnError(arg1, arg2, arg3); }),
    };
    OHOS::Ace::ModalUIExtensionConfig config;
    config.isProhibitBack = true;
    OHOS::AAFwk::Want request;
    CHECK_COND(env, initDeleteRequest(env, *asyncContext, request, callback), JS_INNER_FAIL);

    int32_t sessionId = uiContent->CreateModalUIExtension(request, extensionCallback, config);
    CHECK_COND(env, sessionId != 0, JS_INNER_FAIL);
    callback->SetSessionId(sessionId);
    RETURN_NAPI_UNDEFINED(env);
#else
    NapiError::ThrowError(env, JS_INNER_FAIL, "ace_engine is not support");
    return nullptr;
#endif
}

napi_value MediaAssetChangeRequestNapi::JSSetEditData(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("JSSetEditData enter");
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_ONE, ARGS_ONE) == napi_ok,
        "Failed to get object info");

    auto changeRequest = asyncContext->objectInfo;
    napi_value arg = asyncContext->argv[PARAM0];
    napi_valuetype valueType;
    MediaAssetEditDataNapi* editDataNapi;
    CHECK_ARGS(env, napi_typeof(env, arg, &valueType), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, valueType == napi_object, "Invalid argument type");
    CHECK_ARGS(env, napi_unwrap(env, arg, reinterpret_cast<void**>(&editDataNapi)), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, editDataNapi != nullptr, "Failed to get MediaAssetEditDataNapi object");

    shared_ptr<MediaAssetEditData> editData = editDataNapi->GetMediaAssetEditData();
    CHECK_COND_WITH_MESSAGE(env, editData != nullptr, "editData is null");
    CHECK_COND_WITH_MESSAGE(env, !editData->GetCompatibleFormat().empty(), "Invalid compatibleFormat");
    CHECK_COND_WITH_MESSAGE(env, !editData->GetFormatVersion().empty(), "Invalid formatVersion");
    CHECK_COND_WITH_MESSAGE(env, !editData->GetData().empty(), "Invalid data");
    changeRequest->editData_ = editData;
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_EDIT_DATA);
    if (changeRequest->Contains(AssetChangeOperation::SAVE_CAMERA_PHOTO) &&
        !changeRequest->Contains(AssetChangeOperation::ADD_FILTERS)) {
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_FILTERS);
    }
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetCameraEditData(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("JSSetCameraEditData begin.");
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowErrorWithIntCode(env, E_CHECK_SYSTEMAPP_FAIL,
            "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_PARAMETER_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_ONE, ARGS_ONE) == napi_ok,
        "Failed to get object info");

    auto changeRequest = asyncContext->objectInfo;
    napi_value arg = asyncContext->argv[PARAM0];
    napi_valuetype valueType;
    MediaAssetEditDataNapi* editDataNapi;
    CHECK_ARGS_WITH_CODE(env, napi_typeof(env, arg, &valueType), MEDIA_LIBRARY_INTERNAL_SYSTEM_ERROR);
    CHECK_PARAMETER_WITH_MESSAGE(env, valueType == napi_object, "Invalid argument type");
    CHECK_ARGS_WITH_CODE(env, napi_unwrap(env, arg, reinterpret_cast<void**>(&editDataNapi)),
        MEDIA_LIBRARY_INTERNAL_SYSTEM_ERROR);
    CHECK_PARAMETER_WITH_MESSAGE(env, editDataNapi != nullptr, "Failed to get MediaAssetEditDataNapi object");

    shared_ptr<MediaAssetEditData> editData = editDataNapi->GetMediaAssetEditData();
    CHECK_PARAMETER_WITH_MESSAGE(env, editData != nullptr, "editData is null");
    CHECK_PARAMETER_WITH_MESSAGE(env, !editData->GetCompatibleFormat().empty(), "Invalid compatibleFormat");
    CHECK_PARAMETER_WITH_MESSAGE(env, !editData->GetFormatVersion().empty(), "Invalid formatVersion");
    CHECK_PARAMETER_WITH_MESSAGE(env, !editData->GetData().empty(), "Invalid data");
    changeRequest->editData_ = editData;
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_CAMERA_EDIT_DATA);
    if (changeRequest->Contains(AssetChangeOperation::SAVE_CAMERA_PHOTO) &&
        !changeRequest->Contains(AssetChangeOperation::ADD_FILTERS)) {
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_FILTERS);
    }
    napi_value result = nullptr;
    CHECK_ARGS_WITH_CODE(env, napi_get_undefined(env, &result), MEDIA_LIBRARY_INTERNAL_SYSTEM_ERROR);
    return result;
}

napi_value MediaAssetChangeRequestNapi::JSSetFavorite(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    bool isFavorite;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsBoolCallBack(env, info, asyncContext, isFavorite) == napi_ok,
        "Failed to parse args");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    if (changeRequest->GetFileAssetInstance()->GetIsShared() == static_cast<int32_t>(PhotoSharedType::SHARED)) {
        NapiError::ThrowError(env, JS_INNER_FAIL, "This operation is not supported for assets in shared albums");
        return nullptr;
    }
    changeRequest->GetFileAssetInstance()->SetFavorite(isFavorite);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_FAVORITE);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetHidden(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    bool isHidden;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsBoolCallBack(env, info, asyncContext, isHidden) == napi_ok,
        "Failed to parse args");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env,
        changeRequest->GetFileAssetInstance()->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    changeRequest->GetFileAssetInstance()->SetHidden(isHidden);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_HIDDEN);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetHiddenAttribute(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = std::make_unique<MediaAssetChangeRequestAsyncContext>();
    bool hiddenState = false;
    napi_status status = MediaLibraryNapiUtils::ParseArgsBoolCallBack(env, info, asyncContext, hiddenState);
    CHECK_COND_WITH_ERR_MESSAGE(env, status == napi_ok && asyncContext->argc == 1,
        JS_E_PARAM_INVALID, "Scene parameters validate failed.");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest != nullptr && changeRequest->GetFileAssetInstance() != nullptr, JS_E_PARAM_INVALID);

    changeRequest->GetFileAssetInstance()->SetFileHidden(hiddenState);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_HIDDEN_ATTRIBUTE);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetTitleByFile(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = std::make_unique<MediaAssetChangeRequestAsyncContext>();
    std::string title;
    napi_status status = MediaLibraryNapiUtils::ParseArgsStringCallback(env, info, asyncContext, title);
    CHECK_COND_WITH_ERR_MESSAGE(env, status == napi_ok && asyncContext->argc == 1,
        JS_E_PARAM_INVALID, "Scene parameters validate failed.");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest != nullptr && changeRequest->GetFileAssetInstance() != nullptr, JS_E_PARAM_INVALID);

    std::string extension = MediaFileUtils::SplitByChar(changeRequest->GetFileAssetInstance()->GetDisplayName(), '.');
    std::string displayName = title + "." + extension;
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName, false, false) == E_OK,
        JS_E_PARAM_INVALID, "Invalid display name.");
    changeRequest->GetFileAssetInstance()->SetDisplayName(displayName);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_DISPLAY_NAME_BY_FILE);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetTitle(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    string title;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsStringCallback(env, info, asyncContext, title) == napi_ok,
        "The title parameter must be a string");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE,
        "The number of parameters is invalid, expected 1 parameter");

    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset != nullptr, JS_INNER_FAIL,
        "The asset parameter is not a valid PhotoAsset object");
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    string extension = MediaFileUtils::SplitByChar(fileAsset->GetDisplayName(), '.');
    string displayName = title + "." + extension;
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName, true) == E_OK,
        "The title contains unsupported characters or exceeds the length limit (max 255 characters)");

    fileAsset->SetTitle(title);
    fileAsset->SetDisplayName(displayName);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_TITLE);

    // Merge the creation and SET_TITLE operations.
    if (changeRequest->Contains(AssetChangeOperation::CREATE_FROM_SCRATCH) ||
        changeRequest->Contains(AssetChangeOperation::CREATE_FROM_URI)) {
        changeRequest->creationValuesBucket_.valuesMap[CONST_MEDIA_DATA_DB_NAME] = displayName;
        changeRequest->creationValuesBucket_.valuesMap[PhotoColumn::MEDIA_TITLE] = title;
    }
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetOrientation(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, asyncContext != nullptr, "asyncContext context is null");

    int orientationValue;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, orientationValue) == napi_ok,
        "The orientation parameter must be a number");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE,
        "The number of parameters is invalid, expected 1 parameter");
    if (std::find(ORIENTATION_ARRAY.begin(), ORIENTATION_ARRAY.end(), orientationValue) == ORIENTATION_ARRAY.end()) {
        napi_throw_range_error(env, nullptr, "The orientation value must be 0, 90, 180 or 270");
        return nullptr;
    }

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr,
        "The ChangeRequest is not a valid object created through the constructor or static factory methods");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "The PhotoAsset is not a valid PhotoAsset object");
    fileAsset->SetOrientation(orientationValue);

    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_ORIENTATION);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetVideoEnhancementAttr(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_TWO, ARGS_TWO) == napi_ok,
        "Failed to get object info");

    int32_t videoEnhancementType;
    string photoId;
    MediaLibraryNapiUtils::GetInt32(env, asyncContext->argv[0], videoEnhancementType);
    MediaLibraryNapiUtils::GetParamStringWithLength(env, asyncContext->argv[1], MAX_PHOTO_ID_LEN, photoId);

    auto changeRequest = asyncContext->objectInfo;
    changeRequest->fileAsset_->SetPhotoId(photoId);
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    if (fileAsset->GetMediaType() != MediaType::MEDIA_TYPE_VIDEO) {
        NapiError::ThrowError(env, JS_E_OPERATION_NOT_SUPPORT, "This type is not supported, because it is not video.");
        return nullptr;
    }
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_VIDEO_ENHANCEMENT_ATTR);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetHasAppLink(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    int32_t hasAppLink;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, hasAppLink) == napi_ok,
        "Failed to parse has appLink");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");
    CHECK_ARGS_WITH_MEG(env, MediaFileUtils::CheckHasAppLink(hasAppLink), JS_E_PARAM_INVALID,
        "Failed to check hasAppLink");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetHasAppLink(hasAppLink);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_HAS_APPLINK);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetAppLinkState(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    int32_t appLinkState;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, appLinkState) == napi_ok,
        "Failed to parse appLinkState");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");
    CHECK_ARGS_WITH_MEG(env, MediaFileUtils::CheckAppLinkState(appLinkState), JS_E_PARAM_INVALID,
        "Failed to check appLinkState");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetAppLinkState(appLinkState);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_APPLINK_STATE);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetAppLink(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    string appLink;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsStringCallback(env, info, asyncContext, appLink) == napi_ok,
        "Failed to parse appLink");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "String of args is invalid");
    CHECK_ARGS_WITH_MEG(env, MediaFileUtils::CheckAppLink(appLink) == E_OK, JS_E_PARAM_INVALID,
        "Failed to check appLink");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetAppLink(appLink);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_APPLINK);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetLocation(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    NAPI_INFO_LOG("JSSetLocation begin.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    double latitude;
    double longitude;
    MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_TWO, ARGS_TWO);
    MediaLibraryNapiUtils::GetDouble(env, asyncContext->argv[0], longitude);
    MediaLibraryNapiUtils::GetDouble(env, asyncContext->argv[1], latitude);
    auto fileAsset = asyncContext->objectInfo->fileAsset_;
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    asyncContext->objectInfo->fileAsset_->SetLongitude(longitude);
    asyncContext->objectInfo->fileAsset_->SetLatitude(latitude);
    asyncContext->objectInfo->assetChangeOperations_.push_back(AssetChangeOperation::SET_LOCATION);
    napi_value result = nullptr;
    CHECK_ARGS(env, napi_get_undefined(env, &result), JS_INNER_FAIL);
    return result;
}

static int SavePhotoProxyImage(const UniqueFd& destFd, sptr<PhotoProxy> photoProxyPtr)
{
    void* imageAddr = photoProxyPtr->GetFileDataAddr();
    size_t imageSize = photoProxyPtr->GetFileSize();
    if (imageAddr == nullptr || imageSize == 0) {
        NAPI_ERR_LOG("imageAddr is nullptr or imageSize(%{public}zu)==0", imageSize);
        return E_ERR;
    }

    NAPI_INFO_LOG("start pack PixelMap");
    Media::InitializationOptions opts;
    opts.pixelFormat = Media::PixelFormat::RGBA_8888;
    opts.size = {
        .width = photoProxyPtr->GetWidth(),
        .height = photoProxyPtr->GetHeight()
    };
    auto pixelMap = Media::PixelMap::Create(opts);
    if (pixelMap == nullptr) {
        NAPI_ERR_LOG("Create pixelMap failed.");
        return E_ERR;
    }
    pixelMap->SetPixelsAddr(imageAddr, nullptr, imageSize, Media::AllocatorType::SHARE_MEM_ALLOC, nullptr);
    auto pixelSize = static_cast<uint32_t>(pixelMap->GetByteCount());

    // encode rgba to jpeg
    auto buffer = new (std::nothrow) uint8_t[pixelSize];
    int64_t packedSize = 0L;
    Media::ImagePacker imagePacker;
    Media::PackOption packOption;
    packOption.format = "image/jpeg";
    imagePacker.StartPacking(buffer, pixelSize, packOption);
    imagePacker.AddImage(*pixelMap);
    imagePacker.FinalizePacking(packedSize);
    if (buffer == nullptr) {
        NAPI_ERR_LOG("packet pixelMap failed");
        return E_ERR;
    }
    NAPI_INFO_LOG("pack pixelMap success, packedSize: %{public}" PRId64, packedSize);

    int ret = write(destFd, buffer, packedSize);
    if (ret < 0) {
        NAPI_ERR_LOG("Failed to write photo proxy to cache file, return %{public}d", ret);
        delete[] buffer;
        return ret;
    }
    delete[] buffer;
    return ret;
}

napi_value MediaAssetChangeRequestNapi::JSSetUserComment(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    string userComment;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsStringCallback(env, info, asyncContext, userComment) == napi_ok,
        "Failed to parse args");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");
    CHECK_COND_WITH_MESSAGE(env, userComment.length() <= USER_COMMENT_MAX_LEN, "user comment too long");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env,
        changeRequest->GetFileAssetInstance()->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    changeRequest->GetFileAssetInstance()->SetUserComment(userComment);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_USER_COMMENT);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetEffectMode(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    int32_t effectMode;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, effectMode) == napi_ok,
        "Failed to parse effect mode");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckMovingPhotoEffectMode(effectMode), "Failed to check effect mode");

    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    if (fileAsset->GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) &&
        (fileAsset->GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::DEFAULT) ||
        fileAsset->GetMovingPhotoEffectMode() != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY))) {
        NapiError::ThrowError(env, JS_E_OPERATION_NOT_SUPPORT, "Operation not support: the asset is not moving photo");
        return nullptr;
    }
    if (fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::DEFAULT) &&
        effectMode != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        fileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    fileAsset->SetMovingPhotoEffectMode(effectMode);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetCameraShotKey(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    string cameraShotKey;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsStringCallback(env, info, asyncContext, cameraShotKey) == napi_ok,
        "Failed to parse args");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");
    CHECK_COND_WITH_MESSAGE(env, cameraShotKey.length() >= CAMERA_SHOT_KEY_SIZE, "Failed to check cameraShotKey");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetCameraShotKey(cameraShotKey);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_CAMERA_SHOT_KEY);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSaveCameraPhoto(napi_env env, napi_callback_info info)
{
    HILOG_COMM_INFO("%{public}s:{%{public}s:%{public}d} Begin MediaAssetChangeRequestNapi::JSSaveCameraPhoto",
        MLOG_TAG, __FUNCTION__, __LINE__);
    constexpr size_t minArgs = ARGS_ZERO;
    constexpr size_t maxArgs = ARGS_ONE;
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, minArgs, maxArgs) == napi_ok,
        "The object is not a valid instance");
    auto changeRequest = asyncContext->objectInfo;
    if (asyncContext->argc == ARGS_ONE) {
        int32_t fileType;
        MediaLibraryNapiUtils::GetInt32Arg(env, asyncContext->argv[PARAM0], fileType);
        NAPI_DEBUG_LOG("fileType: %{public}d", fileType);
        changeRequest->SetImageFileType(fileType);
    }
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset != nullptr, JS_INNER_FAIL,
        "The asset parameter is not a valid PhotoAsset object");
    if ((changeRequest->Contains(AssetChangeOperation::SET_EDIT_DATA) ||
        changeRequest->Contains(AssetChangeOperation::SET_CAMERA_EDIT_DATA)) &&
        !changeRequest->Contains(AssetChangeOperation::ADD_FILTERS)) {
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_FILTERS);
    }
    changeRequest->RecordChangeOperation(AssetChangeOperation::SAVE_CAMERA_PHOTO);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSDiscardCameraPhoto(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_ZERO, ARGS_ZERO) == napi_ok,
        "The object is not a valid instance");

    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset != nullptr, JS_INNER_FAIL,
        "The asset parameter is not a valid PhotoAsset object");
    changeRequest->RecordChangeOperation(AssetChangeOperation::DISCARD_CAMERA_PHOTO);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetSupportedWatermarkType(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    int32_t watermarkType;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, watermarkType) == napi_ok,
        "Failed to parse watermark type");
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid");
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckSupportedWatermarkType(watermarkType),
        "Failed to check watermark type");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetSupportedWatermarkType(watermarkType);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_SUPPORTED_WATERMARK_TYPE);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetCompositeDisplayMode(napi_env env, napi_callback_info info)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    int32_t compositeDisplayMode;
    CHECK_COND_WITH_ERR_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, compositeDisplayMode) == napi_ok,
        JS_E_PARAM_INVALID, "Failed to parse composite display mode");
    CHECK_COND_WITH_ERR_MESSAGE(env, asyncContext->argc == ARGS_ONE, JS_E_PARAM_INVALID, "Number of args is invalid");
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaFileUtils::CheckCompositeDisplayMode(compositeDisplayMode),
        JS_E_PARAM_INVALID, "Failed to check composite display mode");

    MEDIA_INFO_LOG("exchange enhancement photo : parse %{public}d ", compositeDisplayMode);
    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND_WITH_MSG(env, changeRequest->GetFileAssetInstance() != nullptr, JS_E_INNER_FAIL,
                        "Failed to create instance");
    changeRequest->SetCompositeDisplayMode(compositeDisplayMode);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_COMPOSITE_DISPLAY_MODE);
    // SET_COMPOSITE_DISPLAY_MODE
    napi_value result = nullptr;
    CHECK_ARGS_WITH_MSG(env, napi_get_undefined(env, &result), JS_E_INNER_FAIL,
                                "Failed to get undefined value");
    return result;
}

napi_value MediaAssetChangeRequestNapi::JSSetDeferredEffectsStatus(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("JSSetDeferredEffectsStatus enter");
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    int32_t deferredEffectStatus = 0;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, deferredEffectStatus) ==
        napi_ok,
        "Failed to parse deferredEffectStatus type");
    NAPI_INFO_LOG("JSSetDeferredEffectsStatus, deferredEffectStatus: %{public}d", deferredEffectStatus);
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid!");
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDeferredEffectsStatus(deferredEffectStatus),
        "Failed to check deferredEffectStatus type");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetDeferredEffectsStatus(deferredEffectStatus);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_DEFERRED_EFFECTS_STATUS);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetSupportedDeferredEffects(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("JSSetSupportedDeferredEffects enter");
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    int32_t deferredEffects = 0;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::ParseArgsNumberCallback(env, info, asyncContext, deferredEffects) == napi_ok,
        "Failed to parse deferredEffects type");
    NAPI_INFO_LOG("JSSetSupportedDeferredEffects, deferredEffects: %{public}d", deferredEffects);
    CHECK_COND_WITH_MESSAGE(env, asyncContext->argc == ARGS_ONE, "Number of args is invalid!");
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckSupportedDeferredEffects(deferredEffects),
        "Failed to check deferredEffects type");

    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetSupportedDeferredEffects(deferredEffects);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_SUPPORTED_DEFERRED_EFFECTS);
    RETURN_NAPI_UNDEFINED(env);
}

static int32_t OpenWriteCacheHandler(MediaAssetChangeRequestAsyncContext& context, bool isMovingPhotoVideo = false)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, E_FAIL, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    if (fileAsset == nullptr) {
        context.SaveError(E_FAIL);
        NAPI_ERR_LOG("fileAsset is null");
        return E_FAIL;
    }

    // specify mp4 extension for cache file of moving photo video
    string extension = isMovingPhotoVideo ? MOVING_PHOTO_VIDEO_EXTENSION
                                          : MediaFileUtils::GetExtensionFromPath(fileAsset->GetDisplayName());
    int64_t currentTimestamp = MediaFileUtils::UTCTimeNanoSeconds();
    uint32_t cacheFileId = changeRequest->FetchAddCacheFileId();
    string cacheFileName = to_string(currentTimestamp) + "_" + to_string(cacheFileId) + "." + extension;
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + cacheFileName;
    MediaFileUtils::UriAppendKeyValue(uri, API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);
    int32_t ret = UserFileClient::OpenFile(openCacheUri, MEDIA_FILEMODE_WRITEONLY, fileAsset->GetUserId());
    if (ret == E_PERMISSION_DENIED) {
        context.error = OHOS_PERMISSION_DENIED_CODE;
        NAPI_ERR_LOG("Open cache file failed, permission denied");
        return ret;
    }
    if (ret < 0) {
        context.SaveError(ret);
        NAPI_ERR_LOG("Open cache file failed, ret: %{public}d", ret);
    }

    if (isMovingPhotoVideo) {
        changeRequest->SetCacheMovingPhotoVideoName(cacheFileName);
    } else {
        changeRequest->SetCacheFileName(cacheFileName);
    }
    return ret;
}

static void GetWriteCacheHandlerExecute(napi_env env, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("GetWriteCacheHandlerExecute");

    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    int32_t ret = OpenWriteCacheHandler(*context);
    if (ret < 0) {
        NAPI_ERR_LOG("Failed to open write cache handler, ret: %{public}d", ret);
        return;
    }
    context->fd = ret;
    context->objectInfo->RecordChangeOperation(AssetChangeOperation::GET_WRITE_CACHE_HANDLER);
}

static void GetWriteCacheHandlerCompleteCallback(napi_env env, napi_status status, void* data)
{
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    if (context->error == ERR_DEFAULT) {
        napi_create_int32(env, context->fd, &jsContext->data);
        napi_get_undefined(env, &jsContext->error);
        jsContext->status = true;
    } else {
        context->HandleError(env, jsContext->error);
        napi_get_undefined(env, &jsContext->data);
        jsContext->status = false;
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
}

static ResourceType GetResourceType(int32_t value)
{
    ResourceType result = ResourceType::INVALID_RESOURCE;
    switch (value) {
        case static_cast<int32_t>(ResourceType::IMAGE_RESOURCE):
        case static_cast<int32_t>(ResourceType::VIDEO_RESOURCE):
        case static_cast<int32_t>(ResourceType::PHOTO_PROXY):
        case static_cast<int32_t>(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE):
        case static_cast<int32_t>(ResourceType::ORIGINAL_IMAGE_RESOURCE):
            result = static_cast<ResourceType>(value);
            break;
        default:
            break;
    }
    return result;
}

static napi_value CheckWriteOperation(napi_env env, MediaAssetChangeRequestNapi* changeRequest,
    ResourceType resourceType = ResourceType::INVALID_RESOURCE)
{
    if (changeRequest == nullptr) {
        NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "The ChangeRequest is invalid, the resource has already been added, or ADD_RESOURCE operation exceeds "
            "1 time");
        return nullptr;
    }

    if (changeRequest->IsMovingPhoto()) {
        if (!changeRequest->CheckMovingPhotoResource(resourceType)) {
            NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Failed to check resource to add for moving photo");
            return nullptr;
        }
        RETURN_NAPI_TRUE(env);
    }

    if (changeRequest->Contains(AssetChangeOperation::CREATE_FROM_URI) ||
        changeRequest->Contains(AssetChangeOperation::GET_WRITE_CACHE_HANDLER) ||
        changeRequest->Contains(AssetChangeOperation::ADD_RESOURCE)) {
        NapiError::ThrowError(env, JS_E_OPERATION_NOT_SUPPORT,
            "A previous asset creation or modification request has not been applied yet");
        return nullptr;
    }
    RETURN_NAPI_TRUE(env);
}

napi_value MediaAssetChangeRequestNapi::JSGetWriteCacheHandler(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_ZERO, ARGS_ONE) == napi_ok,
        "The object is not a valid instance");

    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset != nullptr, JS_INNER_FAIL,
        "The asset parameter is not a valid PhotoAsset object");
    CHECK_COND_WITH_ERR_MESSAGE(env, !changeRequest->IsMovingPhoto(), JS_E_OPERATION_NOT_SUPPORT,
        "The operation type is not supported, the asset is a moving photo which does not support this operation");
    CHECK_COND(env, CheckWriteOperation(env, changeRequest), JS_E_OPERATION_NOT_SUPPORT);
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(env, asyncContext, "ChangeRequestGetWriteCacheHandler",
        GetWriteCacheHandlerExecute, GetWriteCacheHandlerCompleteCallback);
}

static bool CheckMovingPhotoVideo(void* dataBuffer, size_t size)
{
    MediaLibraryTracer tracer;
    tracer.Start("CheckMovingPhotoVideo");

    auto dataSource = make_shared<MediaDataSource>(dataBuffer, static_cast<int64_t>(size));
    auto avMetadataHelper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    if (avMetadataHelper == nullptr) {
        NAPI_WARN_LOG("Failed to create AVMetadataHelper, ignore checking duration of moving photo video");
        return true;
    }

    int32_t err = avMetadataHelper->SetSource(dataSource);
    if (err != E_OK) {
        NAPI_ERR_LOG("SetSource failed for dataSource, err = %{public}d", err);
        return false;
    }

    unordered_map<int32_t, string> resultMap = avMetadataHelper->ResolveMetadata();
    if (resultMap.find(AV_KEY_DURATION) == resultMap.end()) {
        NAPI_ERR_LOG("AV_KEY_DURATION does not exist");
        return false;
    }

    string durationStr = resultMap.at(AV_KEY_DURATION);
    int32_t duration = std::atoi(durationStr.c_str());
    if (!MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(duration)) {
        NAPI_ERR_LOG("Failed to check duration of moving photo video: %{public}d ms", duration);
        return false;
    }
    return true;
}

napi_value MediaAssetChangeRequestNapi::AddMovingPhotoVideoResource(napi_env env, napi_callback_info info)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddMovingPhotoVideoResource");

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_TWO, ARGS_TWO) == napi_ok,
        "The object is not a valid instance");
    auto changeRequest = asyncContext->objectInfo;

    napi_valuetype valueType;
    napi_value value = asyncContext->argv[PARAM1];
    CHECK_COND_WITH_MESSAGE(env, napi_typeof(env, value, &valueType) == napi_ok,
        "The fileUri parameter must be a string or the data parameter must be of type ArrayBuffer");
    if (valueType == napi_string) { // addResource by file uri
        CHECK_COND(env, ParseFileUri(env, value, MediaType::MEDIA_TYPE_VIDEO, asyncContext), OHOS_INVALID_PARAM_CODE);
        if (!MovingPhotoFileUtils::CheckMovingPhotoVideo(asyncContext->realPath, false)) {
            NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                "The fileUri does not point to a valid moving photo video resource");
            return nullptr;
        }
        int32_t duration = MovingPhotoFileUtils::GetMovingPhotoVideoDuration(asyncContext->realPath);
        if (!MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(duration)) {
            NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                "The moving photo video duration must be > 0 and <= 10 seconds");
            return nullptr;
        }
        changeRequest->movingPhotoVideoRealPath_ = asyncContext->realPath;
        changeRequest->movingPhotoVideoResourceMode_ = AddResourceMode::FILE_URI;
    } else { // addResource by ArrayBuffer
        bool isArrayBuffer = false;
        CHECK_COND_WITH_MESSAGE(env, napi_is_arraybuffer(env, value, &isArrayBuffer) == napi_ok && isArrayBuffer,
            "The data parameter must be of type ArrayBuffer");
        CHECK_COND_WITH_MESSAGE(env,
            napi_get_arraybuffer_info(env, value, &(changeRequest->movingPhotoVideoDataBuffer_),
                &(changeRequest->movingPhotoVideoBufferSize_)) == napi_ok,
            "Failed to get data buffer");
        CHECK_COND_WITH_MESSAGE(env, changeRequest->movingPhotoVideoBufferSize_ > 0,
            "The ArrayBuffer length is 0, please provide valid data");
        if (!CheckMovingPhotoVideo(changeRequest->movingPhotoVideoDataBuffer_,
            changeRequest->movingPhotoVideoBufferSize_)) {
            NapiError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
                "The data in ArrayBuffer is not a valid moving photo video resource or the moving photo video duration "
                "must be > 0 and <= 10 seconds");
            return nullptr;
        }
        changeRequest->movingPhotoVideoResourceMode_ = AddResourceMode::DATA_BUFFER;
    }

    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::VIDEO_RESOURCE);
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::AddMovingPhotoVideoResourceForPicker(napi_env env, napi_callback_info info)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddMovingPhotoVideoResourceForPicker");

    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_ERR_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_TWO, ARGS_TWO) == napi_ok,
        JS_E_PARAM_INVALID,
        "Failed to get object info");
    auto changeRequest = asyncContext->objectInfo;

    napi_valuetype valueType;
    napi_value value = asyncContext->argv[PARAM1];
    CHECK_COND_WITH_ERR_MESSAGE(env, napi_typeof(env, value, &valueType) == napi_ok, JS_E_PARAM_INVALID,
        "Failed to get napi type");

    // addResource by file uri
    CHECK_COND(env, ParseFileUri(env, value, MediaType::MEDIA_TYPE_VIDEO, asyncContext), JS_E_PARAM_INVALID);
    if (!MovingPhotoFileUtils::CheckMovingPhotoVideo(asyncContext->realPath, false)) {
        NapiError::ThrowError(env, JS_E_PARAM_INVALID, "Failed to check video resource of moving photo");
        return nullptr;
    }
    int32_t duration = MovingPhotoFileUtils::GetMovingPhotoVideoDuration(asyncContext->realPath);
    if (!MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(duration)) {
        NapiError::ThrowError(env, JS_E_PARAM_INVALID,
            "Failed to check video resource of moving photo, moving photo video duration must be >0 and ≤10s");
        return nullptr;
    }
    changeRequest->movingPhotoVideoRealPath_ = asyncContext->realPath;
    changeRequest->movingPhotoVideoResourceMode_ = AddResourceMode::FILE_URI;

    changeRequest->RecordChangeOperationForPicker(AssetChangeOperation::ADD_RESOURCE_FOR_PICKER);
    changeRequest->addResourceTypes_.push_back(ResourceType::VIDEO_RESOURCE);
    RETURN_NAPI_UNDEFINED(env);
}

// 把 ArrayBuffer 形态的合一容器写成临时文件，并回填归一化后的真实路径
bool MediaAssetChangeRequestNapi::WriteTmpContainerFile(const void *dataBuffer, size_t dataSize,
    std::string &normalizedPath)
{
    auto abilityContext = AbilityRuntime::Context::GetApplicationContext();
    CHECK_COND_RET(abilityContext != nullptr, false, "abilityContext is nullptr");
    std::string cacheDir = abilityContext->GetCacheDir();
    CHECK_COND_RET(!cacheDir.empty(), false, "cacheDir is empty");
    // 写入前先归一化目录，避免用未校验的路径拼接并创建文件
    std::string normalizedCacheDir;
    CHECK_COND_RET(SingleFileMovingPhotoUtils::NormalizeOutputDir(cacheDir, normalizedCacheDir) == E_OK, false,
        "cacheDir is invalid");
    tmpContainerPath_ = normalizedCacheDir + "/" + SINGLE_FILE_TEMP_PREFIX +
        std::to_string(MediaTimeUtils::UTCTimeNanoSeconds()) + "_" +
        std::to_string(FetchAddCacheFileId()) + "." + SINGLE_FILE_DEFAULT_EXTENSION;
    int32_t tmpFd = open(tmpContainerPath_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    CHECK_COND_RET(tmpFd >= 0, false, "Failed to create temp container file");
    UniqueFd uniqueTmpFd(tmpFd);
    const char *buffer = static_cast<const char*>(dataBuffer);
    size_t offset = 0;
    while (offset < dataSize) {
        ssize_t written = write(uniqueTmpFd.Get(), buffer + offset, dataSize - offset);
        if (written < 0) {
            if (errno == EINTR) {  // 被信号中断时重试，不能当成写失败
                continue;
            }
            NAPI_ERR_LOG("Failed to write temp container file, errno: %{public}d", errno);
            DeleteTmpContainerFile();
            return false;
        }
        offset += static_cast<size_t>(written);
    }
    // 落盘后再归一化，确保后续链路拿到的是解析过符号链接的绝对路径
    if (SingleFileMovingPhotoUtils::NormalizeExistingFile(tmpContainerPath_, normalizedPath) == E_OK) {
        return true;
    }
    DeleteTmpContainerFile();  // 归一化失败时清理临时容器文件，避免残留
    return false;
}

// 读取并校验源合一文件末尾的整段 extraData（40B / 60B / 60B+N）；
// 文件过小或不是有效容器时不透传，交给解码阶段按容器非法统一上报
static bool PrepareSingleFileExtraData(napi_env env, const std::string &path, int32_t errCode,
    std::string &extraData)
{
    extraData.clear();
    // 打开前统一归一化并校验：拒绝空路径、../ 与目录；失败时必须抛异常，不能让调用方返回空值
    std::string absPath;
    if (SingleFileMovingPhotoUtils::NormalizeExistingFile(path, absPath) != E_OK) {
        NAPI_ERR_LOG("Invalid path of single file moving photo");
        NapiError::ThrowError(env, errCode, "The path of the single-file moving photo is invalid");
        return false;
    }
    UniqueFd fd(open(absPath.c_str(), O_RDONLY));
    CHECK_COND_RET(fd.Get() >= 0, false, "Failed to open single file moving photo");
    int32_t readRet = MovingPhotoFileUtils::GetWholeExtraData(fd.Get(), extraData);
    if (readRet != E_OK) {
        NAPI_INFO_LOG("Skip extra data of source file, ret:%{public}d", readRet);
        extraData.clear();
        return true;
    }
    if (MovingPhotoFileUtils::CheckExtraData(extraData) != E_OK) {
        NAPI_ERR_LOG("Invalid extra data of single file moving photo, size:%{public}d",
            static_cast<int32_t>(extraData.size()));
        NapiError::ThrowError(env, errCode, "The extra data of the single-file moving photo is invalid");
        return false;
    }
    return true;
}

// PRIVATE_MOVING_PHOTO_RESOURCE 专用的 URI 解析：参数形态/媒体类型失败用 paramErrCode，
// 只有 URI 无法解析到沙箱真实路径时才用 uriErrCode，避免影响非 PRIVATE 调用链。
static napi_value ParseSingleFileUri(napi_env env, napi_value arg,
    unique_ptr<MediaAssetChangeRequestAsyncContext>& context, int32_t uriErrCode, int32_t paramErrCode)
{
    string fileUriStr;
    CHECK_COND_WITH_ERR_MESSAGE(env,
        MediaLibraryNapiUtils::GetParamStringPathMax(env, arg, fileUriStr) == napi_ok, paramErrCode,
        "The fileUri parameter must be a string and within length limit");
    AppFileService::ModuleFileUri::FileUri fileUri(fileUriStr);
    string path = fileUri.GetRealPath();
    CHECK_COND_WITH_ERR_MESSAGE(env, PathToRealPath(path, context->realPath), uriErrCode,
        "The file corresponding to the URI is not in the app sandbox");

    CHECK_COND_WITH_ERR_MESSAGE(env, MediaFileUtils::GetMediaType(context->realPath) == MediaType::MEDIA_TYPE_IMAGE,
        paramErrCode, "The file type does not match the expected type");
    RETURN_NAPI_TRUE(env);
}

// 解析 PRIVATE_MOVING_PHOTO_RESOURCE 的 value：支持沙箱 file uri 与 ArrayBuffer 两种形态。
// uriErrCode 仅用于 URI 无法解析到沙箱真实路径；参数形态、文件类型、非普通文件、extraData 非法统一用 paramErrCode。
napi_value MediaAssetChangeRequestNapi::ParseSingleFileResource(napi_env env,
    unique_ptr<MediaAssetChangeRequestAsyncContext>& asyncContext, int32_t uriErrCode, int32_t paramErrCode)
{
    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, nullptr, "changeRequest is nullptr");
    napi_value value = asyncContext->argv[PARAM1];
    napi_valuetype valueType = napi_undefined;
    CHECK_COND_WITH_ERR_MESSAGE(env, napi_typeof(env, value, &valueType) == napi_ok, paramErrCode,
        "Failed to get napi type");
    std::string extraData;
    if (valueType == napi_string) {
        if (ParseSingleFileUri(env, value, asyncContext, uriErrCode, paramErrCode) == nullptr) {
            return nullptr;
        }
        // ParseSingleFileUri 已解析真实路径，这里统一复核路径合法性并归一化
        std::string normalizedPath;
        CHECK_COND_WITH_ERR_MESSAGE(env,
            SingleFileMovingPhotoUtils::NormalizeExistingFile(asyncContext->realPath, normalizedPath) == E_OK,
            paramErrCode, "The file corresponding to the URI is invalid");
        // extraData 内容非法属于参数校验失败，与 URI 解析失败区分错误码
        if (!PrepareSingleFileExtraData(env, normalizedPath, paramErrCode, extraData)) {
            return nullptr;
        }
        changeRequest->realPath_ = normalizedPath;
        changeRequest->addResourceMode_ = AddResourceMode::SINGLE_FILE_URI;
        changeRequest->SetIsSingleFileSource(true);
        changeRequest->SetSingleFileExtraData(extraData);
        RETURN_NAPI_TRUE(env);
    }
    bool isArrayBuffer = false;
    CHECK_COND_WITH_ERR_MESSAGE(env, napi_is_arraybuffer(env, value, &isArrayBuffer) == napi_ok, paramErrCode,
        "Failed to check type");
    CHECK_COND_WITH_ERR_MESSAGE(env, isArrayBuffer, paramErrCode,
        "The data parameter must be a file uri string or an ArrayBuffer");
    void* dataBuffer = nullptr;
    size_t dataSize = 0;
    CHECK_COND_WITH_ERR_MESSAGE(env,
        napi_get_arraybuffer_info(env, value, &dataBuffer, &dataSize) == napi_ok && dataSize > 0, paramErrCode,
        "Failed to get data buffer");
    // 合一容器需以文件形态解码：先落临时容器文件，再复用既有拆分链路
    std::string normalizedContainerPath;
    CHECK_COND_WITH_ERR_MESSAGE(env,
        changeRequest->WriteTmpContainerFile(dataBuffer, dataSize, normalizedContainerPath), paramErrCode,
        "Failed to prepare the temp container file");
    if (!PrepareSingleFileExtraData(env, normalizedContainerPath, paramErrCode, extraData)) {
        return nullptr;
    }
    changeRequest->realPath_ = normalizedContainerPath;
    changeRequest->addResourceMode_ = AddResourceMode::SINGLE_FILE_URI;
    changeRequest->SetIsSingleFileSource(true);
    changeRequest->SetSingleFileExtraData(extraData);
    RETURN_NAPI_TRUE(env);
}

napi_value MediaAssetChangeRequestNapi::ParseAddResourceValue(napi_env env,
    unique_ptr<MediaAssetChangeRequestAsyncContext>& asyncContext, const std::shared_ptr<FileAsset>& fileAsset)
{
    auto changeRequest = asyncContext->objectInfo;
    napi_valuetype valueType;
    napi_value value = asyncContext->argv[PARAM1];
    CHECK_COND_WITH_MESSAGE(env, napi_typeof(env, value, &valueType) == napi_ok, "Failed to get napi type");
    if (valueType == napi_string) {
        // addResource by file uri
        CHECK_COND(env, ParseFileUri(env, value, fileAsset->GetMediaType(), asyncContext), OHOS_INVALID_PARAM_CODE);
        changeRequest->realPath_ = asyncContext->realPath;
        changeRequest->addResourceMode_ = AddResourceMode::FILE_URI;
    } else {
        // addResource by data buffer
        bool isArrayBuffer = false;
        CHECK_COND_WITH_MESSAGE(env, napi_is_arraybuffer(env, value, &isArrayBuffer) == napi_ok,
            "Failed to check data type");
        if (isArrayBuffer) {
            CHECK_COND_WITH_MESSAGE(env, napi_get_arraybuffer_info(env, value, &(changeRequest->dataBuffer_),
                &(changeRequest->dataBufferSize_)) == napi_ok, "Failed to get data buffer");
            CHECK_COND_WITH_MESSAGE(env, changeRequest->dataBufferSize_ > 0, "Failed to check size of data buffer");
            changeRequest->addResourceMode_ = AddResourceMode::DATA_BUFFER;
        } else {
            // addResource by photoProxy
            if (!MediaLibraryNapiUtils::IsSystemApp()) {
                NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
                return nullptr;
            }
            PhotoProxyNapi* napiPhotoProxyPtr = nullptr;
            CHECK_ARGS(env, napi_unwrap(env, asyncContext->argv[PARAM1], reinterpret_cast<void**>(&napiPhotoProxyPtr)),
                JS_INNER_FAIL);
            changeRequest->photoProxy_ = napiPhotoProxyPtr->photoProxy_;
            changeRequest->addResourceMode_ = AddResourceMode::PHOTO_PROXY;
        }
    }
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSAddResource(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext,
        ARGS_TWO, ARGS_TWO) == napi_ok, "The object is not a valid instance");
    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset != nullptr, JS_INNER_FAIL,
        "The asset parameter is not a valid PhotoAsset object");
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::NOT_SHARED),
        "This operation is not supported for assets in shared albums");

    int32_t resourceType = static_cast<int32_t>(ResourceType::INVALID_RESOURCE);
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryNapiUtils::GetInt32(env, asyncContext->argv[PARAM0],
        resourceType) == napi_ok, "The type parameter must be a valid ResourceType enum value");
    CHECK_COND(env, CheckWriteOperation(env, changeRequest, GetResourceType(resourceType)), JS_E_OPERATION_NOT_SUPPORT);
    if (changeRequest->IsMovingPhoto() && resourceType == static_cast<int32_t>(ResourceType::VIDEO_RESOURCE)) {
        return AddMovingPhotoVideoResource(env, info);
    }
    // The single-file resource carries both image and video, so the media type check only requires an image asset.
    // It applies to a newly created image asset as well as an existing moving photo asset.
    if (resourceType == static_cast<int32_t>(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE)) {
        CHECK_COND_WITH_MESSAGE(env, fileAsset->GetMediaType() == MediaType::MEDIA_TYPE_IMAGE ||
            changeRequest->IsMovingPhoto(), "The resourceType does not match the media type of the asset");
        // 单文件分支的 URI 解析失败与其它参数错误统一按 401 返回
        if (ParseSingleFileResource(env, asyncContext, OHOS_INVALID_PARAM_CODE, OHOS_INVALID_PARAM_CODE) == nullptr) {
            return nullptr;
        }
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
        changeRequest->addResourceTypes_.push_back(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE);
        changeRequest->addResourceTypes_.push_back(ResourceType::IMAGE_RESOURCE);
        changeRequest->addResourceTypes_.push_back(ResourceType::VIDEO_RESOURCE);
        // 保存合一文件后资产必须是动态照片，后续 video 落库与缓存名下发都依赖该子类型
        if (!changeRequest->IsMovingPhoto()) {
            fileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
            changeRequest->creationValuesBucket_.Put(PhotoColumn::PHOTO_SUBTYPE,
                static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
        }
        RETURN_NAPI_UNDEFINED(env);
    }
    CHECK_COND_WITH_MESSAGE(env, resourceType == static_cast<int32_t>(fileAsset->GetMediaType()) ||
        resourceType == static_cast<int32_t>(ResourceType::PHOTO_PROXY),
        "The resourceType does not match the media type of the asset");

    if (ParseAddResourceValue(env, asyncContext, fileAsset) == nullptr) {
        return nullptr;
    }

    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(GetResourceType(resourceType));
    RETURN_NAPI_UNDEFINED(env);
}

// addResourceForPicker 的两条分支共用：根据已解析出的 displayName 补全创建资产所需的 title 与 extension
static void PreparePickerCreationFields(DataShare::DataShareValuesBucket &valuesBucket)
{
    bool isValid = false;
    string displayName = valuesBucket.Get(CONST_MEDIA_DATA_DB_NAME, isValid);
    valuesBucket.Put(CONST_MEDIA_DATA_DB_TITLE, MediaFileUtils::GetTitleFromDisplayName(displayName));
    valuesBucket.Put(CONST_ASSET_EXTENTION, MediaFileUtils::GetExtensionFromPath(displayName));
}

// addResourceForPicker 的合一文件分支：走与 addResource 相同的单文件链路，
// 由 AddResourceExecute 拆成图片 + 视频后落库（系统应用专用能力）
napi_value MediaAssetChangeRequestNapi::AddSingleFileResourceForPicker(napi_env env,
    unique_ptr<MediaAssetChangeRequestAsyncContext>& asyncContext)
{
    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND(env, changeRequest != nullptr, JS_E_INNER_FAIL);
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_E_INNER_FAIL);
    // 合一文件携带图片与视频两份资源，媒体类型只要求是图片资产（新建）或已是动图资产（已存在）
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset->GetMediaType() == MediaType::MEDIA_TYPE_IMAGE ||
        changeRequest->IsMovingPhoto(), JS_E_PARAM_INVALID,
        "The resourceType does not match the media type of the asset");
    if (ParseSingleFileResource(env, asyncContext, JS_E_PARAM_INVALID, JS_E_PARAM_INVALID) == nullptr) {
        return nullptr;
    }
    changeRequest->RecordChangeOperationForPicker(AssetChangeOperation::ADD_RESOURCE_FOR_PICKER);
    changeRequest->addResourceTypes_.push_back(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::IMAGE_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::VIDEO_RESOURCE);
    PreparePickerCreationFields(changeRequest->creationValuesBucket_);
    // 保存合一文件后资产必须是动态照片，后续 video 落库与缓存名下发都依赖该子类型
    if (!changeRequest->IsMovingPhoto()) {
        fileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
        changeRequest->creationValuesBucket_.Put(PhotoColumn::PHOTO_SUBTYPE,
            static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSAddResourceForPicker(napi_env env, napi_callback_info info)
{
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext,
        ARGS_TWO, ARGS_TWO) == napi_ok, JS_E_PARAM_INVALID, "Failed to get object info");
    auto changeRequest = asyncContext->objectInfo;
    CHECK_COND_WITH_ERR_MESSAGE(env, changeRequest != nullptr, JS_E_PARAM_INVALID, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_E_INNER_FAIL);

    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        RETURN_NAPI_UNDEFINED(env);
    }
    CHECK_COND_WITH_ERR_MESSAGE(env, HasAccessMedialibThumbDbPermission(), OHOS_PERMISSION_DENIED_CODE,
        "The app lacks permission to write image and video assets. (Permission: "
        + string(PERM_WRITE_IMAGEVIDEO) + ")");
    CHECK_COND_WITH_ERR_MESSAGE(env, fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::NOT_SHARED),
        JS_E_PARAM_INVALID, "This operation is not supported for assets in shared albums");

    int32_t resourceType = static_cast<int32_t>(ResourceType::INVALID_RESOURCE);
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaLibraryNapiUtils::GetInt32(env, asyncContext->argv[PARAM0],
        resourceType) == napi_ok, JS_E_PARAM_INVALID, "Failed to get resourceType");
    CHECK_COND(env, CheckWriteOperation(env, changeRequest, GetResourceType(resourceType)), JS_E_INNER_FAIL);
    if (changeRequest->IsMovingPhoto() && resourceType == static_cast<int32_t>(ResourceType::VIDEO_RESOURCE)) {
        return AddMovingPhotoVideoResourceForPicker(env, info);
    }
    // 合一文件：type 传 PRIVATE_MOVING_PHOTO_RESOURCE 时走与 addResource 相同的单文件链路
    if (resourceType == static_cast<int32_t>(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE)) {
        return AddSingleFileResourceForPicker(env, asyncContext);
    }
    CHECK_COND_WITH_ERR_MESSAGE(env, resourceType == static_cast<int32_t>(fileAsset->GetMediaType()),
        JS_E_PARAM_INVALID, "Failed to check resourceType");

    napi_valuetype valueType;
    napi_value value = asyncContext->argv[PARAM1];
    CHECK_COND_WITH_ERR_MESSAGE(env, napi_typeof(env, value, &valueType) == napi_ok, JS_E_PARAM_INVALID,
        "Failed to get napi type");
    
    // addResource by file uri
    CHECK_COND(env, ParseFileUri(env, value, fileAsset->GetMediaType(), asyncContext), JS_E_PARAM_INVALID);
    changeRequest->realPath_ = asyncContext->realPath;
    changeRequest->addResourceMode_ = AddResourceMode::FILE_URI;

    PreparePickerCreationFields(changeRequest->creationValuesBucket_);

    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE_FOR_PICKER);
    changeRequest->addResourceTypes_.push_back(GetResourceType(resourceType));
    RETURN_NAPI_UNDEFINED(env);
}

void MediaAssetChangeRequestNapi::SetNewFileAsset(int32_t id, const string& uri)
{
    if (fileAsset_ == nullptr) {
        NAPI_ERR_LOG("fileAsset_ is nullptr");
        return;
    }

    if (id <= 0 || uri.empty()) {
        NAPI_ERR_LOG("Failed to check file_id: %{public}d and uri: %{public}s", id, uri.c_str());
        return;
    }
    fileAsset_->SetId(id);
    fileAsset_->SetUri(uri);
    fileAsset_->SetTimePending(0);
}

static bool IsCreation(MediaAssetChangeRequestAsyncContext& context)
{
    auto assetChangeOperations = context.assetChangeOperations;
    bool isCreateFromScratch = std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
                                         AssetChangeOperation::CREATE_FROM_SCRATCH) != assetChangeOperations.end();
    bool isCreateFromUri = std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
                                     AssetChangeOperation::CREATE_FROM_URI) != assetChangeOperations.end();
    return isCreateFromScratch || isCreateFromUri;
}

static bool IsSetEffectMode(MediaAssetChangeRequestAsyncContext& context)
{
    auto assetChangeOperations = context.assetChangeOperations;
    return std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
        AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE) != assetChangeOperations.end();
}

static bool IsAddResourceForPicker(MediaAssetChangeRequestAsyncContext& context)
{
    auto assetChangeOperations = context.assetChangeOperations;
    return std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
        AssetChangeOperation::ADD_RESOURCE_FOR_PICKER) != assetChangeOperations.end();
}

static int32_t SendFile(const UniqueFd& srcFd, const UniqueFd& destFd)
{
    if (srcFd.Get() < 0 || destFd.Get() < 0) {
        NAPI_ERR_LOG("Failed to check srcFd: %{public}d and destFd: %{public}d", srcFd.Get(), destFd.Get());
        return E_ERR;
    }

    struct stat statSrc {};
    int32_t status = fstat(srcFd.Get(), &statSrc);
    if (status != 0) {
        NAPI_ERR_LOG("Failed to get file stat, errno=%{public}d", errno);
        return status;
    }

    off_t offset = 0;
    off_t fileSize = statSrc.st_size;
    while (offset < fileSize) {
        ssize_t sent = sendfile(destFd.Get(), srcFd.Get(), &offset, fileSize - offset);
        if (sent < 0) {
            NAPI_ERR_LOG("Failed to sendfile with errno=%{public}d, srcFd=%{private}d, destFd=%{private}d", errno,
                srcFd.Get(), destFd.Get());
            return sent;
        }
    }

    return E_OK;
}

int32_t MediaAssetChangeRequestNapi::CopyFileToMediaLibrary(const UniqueFd& destFd, bool isMovingPhotoVideo)
{
    string srcRealPath = isMovingPhotoVideo ? movingPhotoVideoRealPath_ : realPath_;
    CHECK_COND_RET(!srcRealPath.empty(), E_FAIL, "Failed to check real path of source");

    string absFilePath;
    CHECK_COND_RET(PathToRealPath(srcRealPath, absFilePath), E_FAIL, "Not real path %{private}s", srcRealPath.c_str());
    UniqueFd srcFd(open(absFilePath.c_str(), O_RDONLY));
    if (srcFd.Get() < 0) {
        NAPI_ERR_LOG("Failed to open %{private}s, errno=%{public}d", absFilePath.c_str(), errno);
        return srcFd.Get();
    }

    int32_t err = SendFile(srcFd, destFd);
    if (err != E_OK) {
        NAPI_ERR_LOG("Failed to send file from %{public}d to %{public}d", srcFd.Get(), destFd.Get());
    }
    return err;
}

int32_t MediaAssetChangeRequestNapi::CopyDataBufferToMediaLibrary(const UniqueFd& destFd, bool isMovingPhotoVideo)
{
    size_t offset = 0;
    size_t length = isMovingPhotoVideo ? movingPhotoVideoBufferSize_ : dataBufferSize_;
    void* dataBuffer = isMovingPhotoVideo ? movingPhotoVideoDataBuffer_ : dataBuffer_;
    while (offset < length) {
        ssize_t written = write(destFd.Get(), (char*)dataBuffer + offset, length - offset);
        if (written < 0) {
            NAPI_ERR_LOG("Failed to copy data buffer, return %{public}d", static_cast<int>(written));
            return written;
        }
        offset += static_cast<size_t>(written);
    }
    return E_OK;
}

int32_t MediaAssetChangeRequestNapi::CopyMovingPhotoVideo(const string& assetUri)
{
    if (assetUri.empty()) {
        NAPI_ERR_LOG("Failed to check empty asset uri");
        return E_INVALID_URI;
    }

    string videoUri = assetUri;
    MediaFileUtils::UriAppendKeyValue(videoUri, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD, CONST_OPEN_MOVING_PHOTO_VIDEO);
    Uri uri(videoUri);
    int videoFd = UserFileClient::OpenFile(uri, MEDIA_FILEMODE_WRITETRUNCATE);
    if (videoFd < 0) {
        NAPI_ERR_LOG("Failed to open video of moving photo with write-truncate mode");
        return videoFd;
    }

    int32_t ret = E_ERR;
    UniqueFd uniqueFd(videoFd);
    if (movingPhotoVideoResourceMode_ == AddResourceMode::FILE_URI) {
        ret = CopyFileToMediaLibrary(uniqueFd, true);
    } else if (movingPhotoVideoResourceMode_ == AddResourceMode::DATA_BUFFER) {
        ret = CopyDataBufferToMediaLibrary(uniqueFd, true);
    } else {
        NAPI_ERR_LOG("Invalid mode: %{public}d", movingPhotoVideoResourceMode_);
        return E_INVALID_VALUES;
    }
    return ret;
}

int32_t MediaAssetChangeRequestNapi::CreateAssetBySecurityComponent(string &assetUri)
{
    bool isValid = false;
    string title = creationValuesBucket_.Get(PhotoColumn::MEDIA_TITLE, isValid);
    CHECK_COND_RET(isValid, E_FAIL, "Failed to get title");
    string extension = creationValuesBucket_.Get(CONST_ASSET_EXTENTION, isValid);
    CHECK_COND_RET(isValid && MediaFileUtils::CheckDisplayName(title + "." + extension) == E_OK,
        E_FAIL,
        "Failed to check displayName");
    creationValuesBucket_.valuesMap.erase(CONST_MEDIA_DATA_DB_NAME);

    AssetChangeReqBody reqBody;
    reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(creationValuesBucket_);
    AssetChangeRespBody respBody;
    // create asset by security component
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_CREATE_ASSET);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody, respBody);
    CHECK_COND_RET(ret == E_OK, ret, "createAssetUri failed");
    assetUri = respBody.outUri;
    return respBody.fileId;
}

int32_t MediaAssetChangeRequestNapi::CopyToMediaLibrary(bool isCreation, AddResourceMode mode)
{
    CHECK_COND_RET(fileAsset_ != nullptr, E_FAIL, "Failed to check fileAsset_");
    int32_t ret = E_ERR;
    int32_t id = 0;
    string assetUri;
    if (isCreation) {
        ret = CreateAssetBySecurityComponent(assetUri);
        CHECK_COND_RET(ret > 0, (ret == 0 ? E_ERR : ret), "Failed to create asset by security component");
        id = ret;
    } else {
        assetUri = fileAsset_->GetUri();
    }
    CHECK_COND_RET(!assetUri.empty(), E_ERR, "Failed to check empty asset uri");

    if (IsMovingPhoto()) {
        ret = CopyMovingPhotoVideo(assetUri);
        if (ret != E_OK) {
            NAPI_ERR_LOG("Failed to copy data to moving photo video with error: %{public}d", ret);
            return ret;
        }
    }

    Uri uri(assetUri);
    UniqueFd destFd(UserFileClient::OpenFile(uri, MEDIA_FILEMODE_WRITETRUNCATE));
    if (destFd.Get() < 0) {
        NAPI_ERR_LOG("Failed to open %{private}s with error: %{public}d", assetUri.c_str(), destFd.Get());
        return destFd.Get();
    }

    if (mode == AddResourceMode::FILE_URI) {
        ret = CopyFileToMediaLibrary(destFd);
    } else if (mode == AddResourceMode::DATA_BUFFER) {
        ret = CopyDataBufferToMediaLibrary(destFd);
    } else {
        NAPI_ERR_LOG("Invalid mode: %{public}d", mode);
        return E_INVALID_VALUES;
    }

    if (ret == E_OK && isCreation) {
        SetNewFileAsset(id, assetUri);
    }
    return ret;
}

static bool WriteBySecurityComponent(MediaAssetChangeRequestAsyncContext& context)
{
    bool isCreation = IsCreation(context);
    int32_t ret = E_FAIL;
    auto assetChangeOperations = context.assetChangeOperations;
    bool isCreateFromUri = std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
                                     AssetChangeOperation::CREATE_FROM_URI) != assetChangeOperations.end();
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    if (isCreateFromUri) {
        ret = changeRequest->CopyToMediaLibrary(isCreation, AddResourceMode::FILE_URI);
    } else {
        ret = changeRequest->CopyToMediaLibrary(isCreation, changeRequest->GetAddResourceMode());
    }

    if (ret < 0) {
        context.SaveError(ret);
        NAPI_ERR_LOG("Failed to write by security component, ret: %{public}d", ret);
        return false;
    }
    return true;
}

int32_t MediaAssetChangeRequestNapi::PutMediaAssetEditData(DataShare::DataShareValuesBucket& valuesBucket)
{
    if (editData_ == nullptr) {
        return E_OK;
    }

    string compatibleFormat = editData_->GetCompatibleFormat();
    CHECK_COND_RET(!compatibleFormat.empty(), E_FAIL, "Failed to check compatibleFormat");
    string formatVersion = editData_->GetFormatVersion();
    CHECK_COND_RET(!formatVersion.empty(), E_FAIL, "Failed to check formatVersion");
    string data = editData_->GetData();
    CHECK_COND_RET(!data.empty(), E_FAIL, "Failed to check data");

    valuesBucket.Put(CONST_COMPATIBLE_FORMAT, compatibleFormat);
    valuesBucket.Put(CONST_FORMAT_VERSION, formatVersion);
    valuesBucket.Put(CONST_EDIT_DATA, data);
    return E_OK;
}

void HandleValueBucketForSetLocation(std::shared_ptr<FileAsset> fileAsset, DataShare::DataShareValuesBucket& values,
    bool isWriteGpsAdvanced)
{
    if (fileAsset == nullptr) {
        NAPI_ERR_LOG("fileAsset is nullptr.");
        return;
    }
    if (isWriteGpsAdvanced) {
        NAPI_INFO_LOG("Need to setLocationAdvanced, check uri is correct.");
        values.Put(PhotoColumn::PHOTO_LATITUDE, fileAsset->GetLatitude());
        values.Put(PhotoColumn::PHOTO_LONGITUDE, fileAsset->GetLongitude());
    }
}

// 合一文件缓存提交的公共字段：视频名、透传的整段 extraData、单文件标记，避免各处重复填充
void MediaAssetChangeRequestNapi::PutSingleFileCacheFields(DataShare::DataShareValuesBucket &valuesBucket)
{
    if (IsMovingPhoto()) {
        valuesBucket.Put(CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, cacheMovingPhotoVideoName_);
    }
    if (!singleFileExtraData_.empty()) {
        valuesBucket.Put(CONST_CACHE_MOVING_PHOTO_EXTRA_DATA, singleFileExtraData_);
    }
    if (isSingleFileSource_) {
        valuesBucket.Put(CONST_CACHE_IS_SINGLE_FILE, true);
    }
}

DataShare::DataShareValuesBucket MediaAssetChangeRequestNapi::GetSubmitCacheValueBucket(
    SubmitCacheConfig submitCacheConfig)
{
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::MEDIA_ID, fileAsset_->GetId());
    valuesBucket.Put(CONST_CACHE_FILE_NAME, cacheFileName_);
    PutSingleFileCacheFields(valuesBucket);
    if (submitCacheConfig.isSetEffectMode) {
        valuesBucket.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, fileAsset_->GetMovingPhotoEffectMode());
        valuesBucket.Put(CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, cacheMovingPhotoVideoName_);
    }
    valuesBucket.Put(CONST_IS_CAMERA_EDIT_DATA, submitCacheConfig.isCameraEditData);
    HandleValueBucketForSetLocation(fileAsset_, valuesBucket, submitCacheConfig.isWriteGpsAdvanced);
    return valuesBucket;
}

int32_t MediaAssetChangeRequestNapi::SubmitCache(SubmitCacheConfig submitCacheConfig)
{
    CHECK_COND_RET(fileAsset_ != nullptr, E_FAIL, "Failed to check fileAsset_");
    CHECK_COND_RET(
        !cacheFileName_.empty() || !cacheMovingPhotoVideoName_.empty(), E_FAIL, "Failed to check cache file");

    NAPI_INFO_LOG("Check SubmitCache isWriteGpsAdvanced: %{public}d", submitCacheConfig.isWriteGpsAdvanced);

    int32_t ret{E_FAIL};
    SubmitCacheReqBody reqBody;
    reqBody.isWriteGpsAdvanced = submitCacheConfig.isWriteGpsAdvanced;
    SubmitCacheRespBody respBody;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SUBMIT_CACHE);
    if (submitCacheConfig.isCreation) {
        bool isValid = false;
        string displayName = creationValuesBucket_.Get(CONST_MEDIA_DATA_DB_NAME, isValid);
        CHECK_COND_RET(
            isValid && MediaFileUtils::CheckDisplayName(displayName) == E_OK, E_FAIL, "Failed to check displayName");
        creationValuesBucket_.Put(CONST_CACHE_FILE_NAME, cacheFileName_);
        PutSingleFileCacheFields(creationValuesBucket_);
        HandleValueBucketForSetLocation(fileAsset_, creationValuesBucket_, submitCacheConfig.isWriteGpsAdvanced);
        reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(creationValuesBucket_);
        OHOS::Media::ThreadQosUtils::SetThreadQos();
        ret = IPC::UserDefineIPCClient().SetUserId(submitCacheConfig.userId).Call(businessCode, reqBody, respBody);
        OHOS::Media::ThreadQosUtils::ResetThreadQos();
    } else {
        DataShare::DataShareValuesBucket valuesBucket = GetSubmitCacheValueBucket(submitCacheConfig);
        ret = PutMediaAssetEditData(valuesBucket);
        CHECK_COND_RET(ret == E_OK, ret, "Failed to put editData");
        reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(valuesBucket);
        std::unordered_map<std::string, std::string> headerMap{
            {MediaColumn::MEDIA_ID, to_string(fileAsset_->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
        OHOS::Media::ThreadQosUtils::SetThreadQos();
        ret = IPC::UserDefineIPCClient().SetUserId(submitCacheConfig.userId).SetHeader(headerMap).Call(businessCode,
            reqBody, respBody);
        OHOS::Media::ThreadQosUtils::ResetThreadQos();
    }
    if (respBody.fileId > 0 && submitCacheConfig.isCreation) {
        SetNewFileAsset(respBody.fileId, respBody.outUri);
    }
    cacheFileName_.clear();
    cacheMovingPhotoVideoName_.clear();
    if (ret == E_OK) {
        // 合一文件的透传 extraData 是一次性的，提交成功后清空，避免同一请求二次 apply 时带上旧值
        singleFileExtraData_.clear();
        isSingleFileSource_ = false;
    }
    return ret == E_OK ? respBody.fileId : ret;
}

int32_t MediaAssetChangeRequestNapi::SubmitCacheForPicker(bool isCreation, const int32_t userId)
{
    CHECK_COND_RET(fileAsset_ != nullptr, E_FAIL, "Failed to check fileAsset_");
    CHECK_COND_RET(
        !cacheFileName_.empty() || !cacheMovingPhotoVideoName_.empty(), E_FAIL, "Failed to check cache file");

    int32_t ret{E_FAIL};
    SubmitCacheReqBody reqBody;
    SubmitCacheRespBody respBody;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SUBMIT_CACHE_FOR_PICKER);
    if (isCreation) {
        creationValuesBucket_.Put(CONST_CACHE_FILE_NAME, cacheFileName_);
        PutSingleFileCacheFields(creationValuesBucket_);
        creationValuesBucket_.Put(PhotoColumn::PHOTO_FILE_SOURCE_TYPE,
            static_cast<int32_t>(FileSourceTypes::TEMP_FILE_MANAGER));
        reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(creationValuesBucket_);
        OHOS::Media::ThreadQosUtils::SetThreadQos();
        ret = IPC::UserDefineIPCClient().SetUserId(userId).Call(businessCode, reqBody, respBody);
        OHOS::Media::ThreadQosUtils::ResetThreadQos();
    } else {
        DataShare::DataShareValuesBucket valuesBucket;
        valuesBucket.Put(PhotoColumn::MEDIA_ID, fileAsset_->GetId());
        valuesBucket.Put(CONST_CACHE_FILE_NAME, cacheFileName_);
        ret = PutMediaAssetEditData(valuesBucket);
        CHECK_COND_RET(ret == E_OK, ret, "Failed to put editData");
        PutSingleFileCacheFields(valuesBucket);
        valuesBucket.Put(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, static_cast<int64_t>(FileSourceTypes::TEMP_FILE_MANAGER));
        reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(valuesBucket);
        std::unordered_map<std::string, std::string> headerMap{
            {MediaColumn::MEDIA_ID, to_string(fileAsset_->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
        OHOS::Media::ThreadQosUtils::SetThreadQos();
        ret = IPC::UserDefineIPCClient().SetUserId(userId).SetHeader(headerMap).Call(businessCode, reqBody, respBody);
        OHOS::Media::ThreadQosUtils::ResetThreadQos();
    }
    if (respBody.fileId > 0 && isCreation) {
        SetNewFileAsset(respBody.fileId, respBody.outUri);
    }
    cacheFileName_.clear();
    cacheMovingPhotoVideoName_.clear();
    if (ret == E_OK) {
        // 合一文件的透传 extraData 是一次性的，提交成功后清空，避免同一请求二次 apply 时带上旧值
        singleFileExtraData_.clear();
        isSingleFileSource_ = false;
    }
    return ret == E_OK ? respBody.fileId : ret;
}

static bool SubmitCacheExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SubmitCacheExecute");

    bool isCreation = IsCreation(context);
    bool isSetEffectMode = IsSetEffectMode(context);
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    bool isWriteGpsAdvanced = changeRequest->GetIsWriteGpsAdvanced();
    bool isAddResourceForPicker = IsAddResourceForPicker(context);
    if (isAddResourceForPicker && !isSetEffectMode && !isWriteGpsAdvanced) {
        int32_t ret = changeRequest->SubmitCacheForPicker(isCreation, context.userId_);
        if (ret < 0) {
            context.SaveError(ret);
            NAPI_ERR_LOG("Failed to write cache, ret: %{public}d", ret);
            return false;
        }
    } else {
        SubmitCacheConfig submitCacheConfig;
        submitCacheConfig.isCreation = isCreation;
        submitCacheConfig.isSetEffectMode = isSetEffectMode;
        submitCacheConfig.isWriteGpsAdvanced = isWriteGpsAdvanced;
        submitCacheConfig.userId = context.userId_;
        submitCacheConfig.isCameraEditData = context.isCameraEditData;

        int32_t ret = changeRequest->SubmitCache(submitCacheConfig);
        if (ret < 0) {
            context.SaveError(ret);
            NAPI_ERR_LOG("Failed to write cache, ret: %{public}d", ret);
            return false;
        }
    }
    return true;
}

static bool WriteCacheByArrayBuffer(MediaAssetChangeRequestAsyncContext& context,
    const UniqueFd& destFd, bool isMovingPhotoVideo = false)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    size_t offset = 0;
    size_t length = isMovingPhotoVideo ? changeRequest->GetMovingPhotoVideoSize() : changeRequest->GetDataBufferSize();
    void* dataBuffer = isMovingPhotoVideo ? changeRequest->GetMovingPhotoVideoBuffer() : changeRequest->GetDataBuffer();
    while (offset < length) {
        ssize_t written = write(destFd.Get(), (char*)dataBuffer + offset, length - offset);
        if (written < 0) {
            context.SaveError(written);
            NAPI_ERR_LOG("Failed to write data buffer to cache file, return %{public}d", static_cast<int>(written));
            return false;
        }
        offset += static_cast<size_t>(written);
    }
    return true;
}

static bool SendToCacheFile(MediaAssetChangeRequestAsyncContext& context,
    const UniqueFd& destFd, bool isMovingPhotoVideo = false)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    string realPath = isMovingPhotoVideo ? changeRequest->GetMovingPhotoVideoPath() : changeRequest->GetFileRealPath();

    string absFilePath;
    if (!PathToRealPath(realPath, absFilePath)) {
        NAPI_ERR_LOG("Not real path %{private}s, errno=%{public}d", realPath.c_str(), errno);
        return false;
    }

    UniqueFd srcFd(open(absFilePath.c_str(), O_RDONLY));
    if (srcFd.Get() < 0) {
        context.SaveError(srcFd.Get());
        NAPI_ERR_LOG("Failed to open file, errno=%{public}d", errno);
        return false;
    }

    int32_t err = SendFile(srcFd, destFd);
    if (err != E_OK) {
        context.SaveError(err);
        NAPI_ERR_LOG("Failed to send file from %{public}d to %{public}d", srcFd.Get(), destFd.Get());
        return false;
    }
    return true;
}

static bool CreateFromFileUriExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("CreateFromFileUriExecute");

    if (!HasWritePermission()) {
        return WriteBySecurityComponent(context);
    }

    int32_t cacheFd = OpenWriteCacheHandler(context);
    if (cacheFd < 0) {
        NAPI_ERR_LOG("Failed to open write cache handler, err: %{public}d", cacheFd);
        return false;
    }

    UniqueFd uniqueFd(cacheFd);
    if (!SendToCacheFile(context, uniqueFd)) {
        NAPI_ERR_LOG("Faild to write cache file");
        return false;
    }
    return SubmitCacheExecute(context);
}

static bool AddPhotoProxyResourceExecute(MediaAssetChangeRequestAsyncContext &context, const UniqueFd &destFd)
{
    auto objInfo = context.objectInfo;
    CHECK_COND_RET(objInfo != nullptr, false, "Failed to check objInfo");

    auto fileAsset = objInfo->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "Failed to check fileAsset");

    auto photoProxyObj = objInfo->GetPhotoProxyObj();
    CHECK_COND_RET(photoProxyObj != nullptr, false, "Failed to check photoProxyObj");

    AddImageReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.photoId = photoProxyObj->GetPhotoId();
    NAPI_INFO_LOG("photoId: %{public}s", photoProxyObj->GetPhotoId().c_str());
    reqBody.deferredProcType = static_cast<int32_t>(photoProxyObj->GetDeferredProcType());
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_ADD_IMAGE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to set, err: %{public}d", changedRows);
        return false;
    }

    int err = SavePhotoProxyImage(destFd, photoProxyObj);
    objInfo->ReleasePhotoProxyObj();
    if (err < 0) {
        context.SaveError(err);
        NAPI_ERR_LOG("Failed to saveImage , err: %{public}d", err);
        return false;
    }
    return true;
}

static bool AddResourceByMode(MediaAssetChangeRequestAsyncContext& context,
    const UniqueFd& uniqueFd, AddResourceMode mode, bool isMovingPhotoVideo = false)
{
    bool isWriteSuccess = false;
    if (mode == AddResourceMode::DATA_BUFFER) {
        isWriteSuccess = WriteCacheByArrayBuffer(context, uniqueFd, isMovingPhotoVideo);
    } else if (mode == AddResourceMode::FILE_URI) {
        isWriteSuccess = SendToCacheFile(context, uniqueFd, isMovingPhotoVideo);
    } else if (mode == AddResourceMode::PHOTO_PROXY) {
        isWriteSuccess = AddPhotoProxyResourceExecute(context, uniqueFd);
    } else {
        context.SaveError(E_FAIL);
        NAPI_ERR_LOG("Unsupported addResource mode");
    }
    return isWriteSuccess;
}

static bool AddMovingPhotoVideoExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddMovingPhotoVideoExecute");

    int32_t cacheVideoFd = OpenWriteCacheHandler(context, true);
    if (cacheVideoFd < 0) {
        NAPI_ERR_LOG("Failed to open cache moving photo video, err: %{public}d", cacheVideoFd);
        return false;
    }

    UniqueFd uniqueFd(cacheVideoFd);
    AddResourceMode mode = context.objectInfo->GetMovingPhotoVideoMode();
    if (!AddResourceByMode(context, uniqueFd, mode, true)) {
        NAPI_ERR_LOG("Faild to write cache file");
        return false;
    }
    return true;
}

static bool HasAddResource(MediaAssetChangeRequestAsyncContext& context, ResourceType resourceType)
{
    return std::find(context.addResourceTypes.begin(), context.addResourceTypes.end(), resourceType) !=
        context.addResourceTypes.end();
}

static bool CancelProcessCinematicVideo(MediaAssetChangeRequestAsyncContext& context)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    int32_t fileId = fileAsset->GetId();

    string uriStr = CONST_PAH_CANCEL_PROCESS_VIDEO;
    MediaFileUtils::UriAppendKeyValue(uriStr, API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri uri(uriStr);
    DataShare::DataSharePredicates predicates;
    int errCode = 0;
    vector<string> columns { to_string(fileId) };
    UserFileClient::Query(uri, predicates, columns, errCode);
    NAPI_INFO_LOG("CancelProcessCinematicVideo, fileId: %{public}d", fileId);
    return true;
}

// 解析源合一文件布局并按真实内容决定产物后缀，拼出图片与视频两个临时产物路径
static int32_t ResolveDecodeTmpPaths(const int32_t srcFd, const std::string &cacheDir,
    const std::string &fileId, std::string &tmpImagePath, std::string &tmpVideoPath)
{
    SingleFileMovingPhotoInfo info;
    int32_t parseRet = SingleFileMovingPhotoUtils::ParseSingleFileMovingPhoto(srcFd, info);
    if (parseRet != E_OK) {
        NAPI_ERR_LOG("Failed to parse single-file moving photo, err: %{public}d", parseRet);
        return parseRet == E_HAS_FS_ERROR ? E_HAS_FS_ERROR : E_INVALID_VALUES;
    }
    string imageExtension;
    if (SingleFileMovingPhotoUtils::ResolveOutputImageExtension(srcFd, imageExtension) != E_OK) {
        NAPI_ERR_LOG("Failed to resolve image extension of single-file moving photo");
        return E_INVALID_VALUES;
    }
    string videoExtension;
    if (SingleFileMovingPhotoUtils::ResolveOutputVideoExtension(srcFd, info.videoOffset, info.videoSize,
        videoExtension) != E_OK) {
        NAPI_ERR_LOG("Failed to resolve video extension of single-file moving photo");
        return E_INVALID_VALUES;
    }
    tmpImagePath = cacheDir + "/" + SINGLE_FILE_DECODE_PREFIX + fileId + SINGLE_FILE_IMAGE_INFIX +
        "." + imageExtension;
    tmpVideoPath = cacheDir + "/" + SINGLE_FILE_DECODE_PREFIX + fileId + SINGLE_FILE_VIDEO_INFIX +
        "." + videoExtension;
    return E_OK;
}

int32_t MediaAssetChangeRequestNapi::DecodeSingleFileResources(std::string& tmpImagePath, std::string& tmpVideoPath)
{
    if (realPath_.empty()) {
        NAPI_ERR_LOG("The single-file moving photo path is empty");
        return E_INVALID_VALUES;
    }
    auto abilityContext = AbilityRuntime::Context::GetApplicationContext();
    CHECK_COND_RET(abilityContext != nullptr, E_ERR, "abilityContext is nullptr");
    string cacheDir = abilityContext->GetCacheDir();
    CHECK_COND_RET(!cacheDir.empty(), E_ERR, "cacheDir is empty");
    // 解析阶段与使用阶段之间路径可能被替换，打开前重新归一化并校验
    string absSrcPath;
    CHECK_COND_RET(SingleFileMovingPhotoUtils::NormalizeExistingFile(realPath_, absSrcPath) == E_OK,
        E_HAS_FS_ERROR, "Invalid path of single file moving photo");
    string normalizedCacheDir;
    CHECK_COND_RET(SingleFileMovingPhotoUtils::NormalizeOutputDir(cacheDir, normalizedCacheDir) == E_OK,
        E_HAS_FS_ERROR, "cacheDir is invalid");
    string fileId = to_string(MediaTimeUtils::UTCTimeNanoSeconds()) + "_" + to_string(FetchAddCacheFileId());
    UniqueFd srcFd(open(absSrcPath.c_str(), O_RDONLY));
    CHECK_COND_RET(srcFd.Get() >= 0, E_HAS_FS_ERROR, "Failed to open single-file moving photo");
    int32_t pathRet = ResolveDecodeTmpPaths(srcFd.Get(), normalizedCacheDir, fileId, tmpImagePath, tmpVideoPath);
    CHECK_COND_RET(pathRet == E_OK, pathRet, "Failed to resolve decode output paths");

    int32_t err = SingleFileMovingPhotoUtils::DecodeSingleFileMovingPhoto(absSrcPath, tmpImagePath, tmpVideoPath);
    if (err != E_OK) {
        NAPI_ERR_LOG("Failed to decode single-file moving photo, err: %{public}d", err);
        // Invalid container is treated as a parameter error, others as file system errors
        bool isParamError = (err == E_INVALID_VALUES) || (err == E_INVALID_LIVE_PHOTO) ||
            (err == E_INVALID_MOVING_PHOTO) || (err == E_OPERATION_NOT_SUPPORT);
        return isParamError ? E_INVALID_VALUES : E_HAS_FS_ERROR;
    }
    // 产物后缀已按真实内容决定，这里只校验视频可解析且时长有效，不再按扩展名白名单限制
    if (MovingPhotoFileUtils::GetMovingPhotoVideoDuration(tmpVideoPath) <= 0) {
        NAPI_ERR_LOG("The video of single-file moving photo is invalid");
        return E_INVALID_VALUES;
    }
    // The two decoded files are written through the existing addResource path and stored separately by the server
    realPath_ = tmpImagePath;
    addResourceMode_ = AddResourceMode::FILE_URI;
    movingPhotoVideoRealPath_ = tmpVideoPath;
    movingPhotoVideoResourceMode_ = AddResourceMode::FILE_URI;
    return E_OK;
}

void MediaAssetChangeRequestNapi::DeleteTmpContainerFile()
{
    if (!tmpContainerPath_.empty()) {
        MediaFileUtils::DeleteFile(tmpContainerPath_);
        tmpContainerPath_.clear();
    }
}

// Writes the image and video resources through the existing double-cache path and then submits them
static bool WriteAddResourceCache(MediaAssetChangeRequestAsyncContext& context)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    if (changeRequest->IsMovingPhoto() && HasAddResource(context, ResourceType::VIDEO_RESOURCE) &&
        !AddMovingPhotoVideoExecute(context)) {
        NAPI_ERR_LOG("Faild to write cache file for video of moving photo");
        return false;
    }

    // image resource is not mandatory when setting effect mode of moving photo
    if (changeRequest->IsMovingPhoto() && !HasAddResource(context, ResourceType::IMAGE_RESOURCE)) {
        return SubmitCacheExecute(context);
    }

    int32_t cacheFd = OpenWriteCacheHandler(context);
    if (cacheFd < 0) {
        NAPI_ERR_LOG("Failed to open write cache handler, err: %{public}d", cacheFd);
        return false;
    }

    UniqueFd uniqueFd(cacheFd);
    AddResourceMode mode = changeRequest->GetAddResourceMode();
    if (!AddResourceByMode(context, uniqueFd, mode)) {
        NAPI_ERR_LOG("Faild to write cache file");
        return false;
    }
    return SubmitCacheExecute(context);
}

static void DeleteTempResourceFiles(const std::string& tmpImagePath, const std::string& tmpVideoPath)
{
    if (!tmpImagePath.empty()) {
        MediaFileUtils::DeleteFile(tmpImagePath);
    }
    if (!tmpVideoPath.empty()) {
        MediaFileUtils::DeleteFile(tmpVideoPath);
    }
}

// Decodes the single-file moving photo into an image and a video, and fills the addResource paths
static bool PrepareSingleFileResources(MediaAssetChangeRequestAsyncContext& context,
    std::string& tmpImagePath, std::string& tmpVideoPath)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    int32_t ret = changeRequest->DecodeSingleFileResources(tmpImagePath, tmpVideoPath);
    if (ret == E_OK) {
        return true;
    }
    DeleteTempResourceFiles(tmpImagePath, tmpVideoPath);
    // addResourceForPicker 的 d.ts 只声明了 23800151（场景参数校验失败），需要与 addResource 的 401 区分
    int32_t paramErrCode = IsAddResourceForPicker(context) ? JS_E_PARAM_INVALID : OHOS_INVALID_PARAM_CODE;
    // Invalid container or invalid video is a parameter error, others are inner failures
    context.error = (ret == E_INVALID_VALUES) ? paramErrCode : JS_INNER_FAIL;
    return false;
}

static bool AddResourceExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddResourceExecute");
    NAPI_INFO_LOG("AddResourceExecute begin.");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");

    // 合一容器必须先拆成图片与视频：无论走有 WRITE 权限的缓存路径，还是三方应用的安全控件路径，
    // 后续 CopyToMediaLibrary / CopyMovingPhotoVideo 都只认 FILE_URI / DATA_BUFFER 两种模式。
    // DecodeSingleFileResources 会把 addResourceMode_ 改成 FILE_URI，并填好 movingPhotoVideo* 两个字段。
    std::string tmpImagePath;
    std::string tmpVideoPath;
    if (changeRequest->GetAddResourceMode() == AddResourceMode::SINGLE_FILE_URI &&
        !PrepareSingleFileResources(context, tmpImagePath, tmpVideoPath)) {
        return false;
    }

    bool result = false;
    if (!HasWritePermission()) {
        // 三方应用：SaveButton 安全控件临时授权后由服务端 ASSET_CHANGE_CREATE_ASSET 放行
        result = WriteBySecurityComponent(context);
    } else {
        if (changeRequest->IsCinematicVideo()) {
            CancelProcessCinematicVideo(context);
        }
        result = WriteAddResourceCache(context);
    }
    DeleteTempResourceFiles(tmpImagePath, tmpVideoPath);
    changeRequest->DeleteTmpContainerFile();
    return result;
}

static bool UpdateAssetProperty(MediaAssetChangeRequestAsyncContext& context, string uri,
    DataShare::DataSharePredicates& predicates, DataShare::DataShareValuesBucket& valuesBucket)
{
    MediaLibraryNapiUtils::UriAppendKeyValue(uri, API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri updateAssetUri(uri);
    int32_t userId = -1;
    if (context.objectInfo != nullptr && context.objectInfo->GetFileAssetInstance() != nullptr) {
        userId = context.objectInfo->GetFileAssetInstance()->GetUserId();
    }
    int32_t changedRows = UserFileClient::Update(updateAssetUri, predicates, valuesBucket, userId);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetFavoriteExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetFavoriteExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG(
        "update asset %{public}d favorite to %{public}d", fileAsset->GetId(), fileAsset->IsFavorite() ? YES : NO);

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.favorite = fileAsset->IsFavorite();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_FAVORITE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetHiddenExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetHiddenExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.uri = fileAsset->GetUri();
    reqBody.hidden = fileAsset->IsHidden();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_HIDDEN);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetTitleExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetTitleExecute");

    // In the scenario of creation, the new title will be applied when the asset is created.
    AssetChangeOperation firstOperation = context.assetChangeOperations.front();
    if (firstOperation == AssetChangeOperation::CREATE_FROM_SCRATCH ||
        firstOperation == AssetChangeOperation::CREATE_FROM_URI) {
        return true;
    }

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.title = fileAsset->GetTitle();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_TITLE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetLivePhoto4dStatusExecute(MediaAssetChangeRequestAsyncContext& context)
{
    NAPI_ERR_LOG("livePhoto4d:enter SetLivePhoto4dStatusExecute");
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "livePhoto4d:changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "livePhoto4d:fileAsset is nullptr");
    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.livePhoto4dStatus = fileAsset->GetLivePhoto4dStatus();
    reqBody.livePhoto4dLatestPair = fileAsset->GetLivePhoto4dLatestPair();

    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_LIVEPHOTO_4D_STATUS);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        if (changedRows == -1) {
            context.error = OHOS_INVALID_PARAM_CODE;
        } else {
            context.error = JS_E_INNER_FAIL;
        }
        NAPI_ERR_LOG("livePhoto4d:Failed to update livephoto_4d_status of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetOrientationExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetOrientationExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.orientation = fileAsset->GetOrientation();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_ORIENTATION);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetUserCommentExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetUserCommentExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.userComment = fileAsset->GetUserComment();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_USER_COMMENT);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetEffectModeExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetEffectModeExecute");

    // SET_MOVING_PHOTO_EFFECT_MODE will be applied together with ADD_RESOURCE
    if (std::find(context.assetChangeOperations.begin(), context.assetChangeOperations.end(),
        AssetChangeOperation::ADD_RESOURCE) != context.assetChangeOperations.end()) {
        return true;
    }

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.effectMode = fileAsset->GetMovingPhotoEffectMode();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_EFFECT_MODE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to SetEffectModeExecute of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetPhotoQualityExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetPhotoQualityExecute");

    DataShare::DataSharePredicates predicates;
    DataShare::DataShareValuesBucket valuesBucket;
    auto fileAsset = context.objectInfo->GetFileAssetInstance();
    predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(fileAsset->GetId()));
    std::pair<std::string, int> photoQuality = fileAsset->GetPhotoIdAndQuality();
    valuesBucket.Put(PhotoColumn::PHOTO_ID, photoQuality.first);
    valuesBucket.Put(PhotoColumn::PHOTO_QUALITY, photoQuality.second);
    return UpdateAssetProperty(context, CONST_PAH_SET_PHOTO_QUALITY, predicates, valuesBucket);
}

static bool SetLocationExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetLocationExecute");
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    if (changeRequest->GetIsWriteGpsAdvanced()) {
        NAPI_INFO_LOG("SetLocation will execute by addResource.");
        return true;
    }

    NAPI_INFO_LOG("SetLocation begin.");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.path = fileAsset->GetPath();
    reqBody.latitude = fileAsset->GetLatitude();
    reqBody.longitude = fileAsset->GetLongitude();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_LOCATION);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetCameraShotKeyExecute(MediaAssetChangeRequestAsyncContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetCameraShotKeyExecute");
    auto changeOperations = context.assetChangeOperations;
    bool containsSaveCameraPhoto = std::find(changeOperations.begin(), changeOperations.end(),
        AssetChangeOperation::SAVE_CAMERA_PHOTO) != changeOperations.end();
    if (containsSaveCameraPhoto) {
        NAPI_INFO_LOG("set camera shot key will execute by save camera photo.");
        return true;
    }

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.cameraShotKey = fileAsset->GetCameraShotKey();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_CAMERA_SHOT_KEY);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SaveCameraPhotoExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SaveCameraPhotoExecute");
    NAPI_INFO_LOG("Begin SaveCameraPhotoExecute");

    auto objInfo = context.objectInfo;
    CHECK_COND_RET(objInfo != nullptr, false, "Failed to check objInfo");

    auto fileAsset = objInfo->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "Failed to check fileAsset");

    auto changeOpreations = context.assetChangeOperations;
    bool containsAddResource =
        std::find(changeOpreations.begin(), changeOpreations.end(), AssetChangeOperation::ADD_RESOURCE) !=
        changeOpreations.end();
    SaveCameraPhotoReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.mediaType = static_cast<int32_t>(fileAsset->GetMediaType());
    if (containsAddResource && !MediaLibraryNapiUtils::IsSystemApp()) {
        // remove high quality photo
        // set dirty flag when third-party hap calling addResource to save camera photo
        NAPI_INFO_LOG("discard high quality photo because add resource by third app");
        reqBody.discardHighQualityPhoto = true;
    }
    // The watermark will trigger the scan. If the watermark is turned on, there is no need to trigger the scan again.
    reqBody.needScan = std::find(changeOpreations.begin(), changeOpreations.end(), AssetChangeOperation::ADD_FILTERS) ==
                       changeOpreations.end();

    reqBody.path = fileAsset->GetUri();
    reqBody.photoSubType = fileAsset->GetPhotoSubType();
    reqBody.imageFileType = objInfo->GetImageFileType();
    reqBody.containsAddResource = containsAddResource;
    bool iscontainsSetSupportedWatermarkType =
        std::find(changeOpreations.begin(),
            changeOpreations.end(),
            AssetChangeOperation::SET_SUPPORTED_WATERMARK_TYPE) != changeOpreations.end();
    if (iscontainsSetSupportedWatermarkType) {
        reqBody.supportedWatermarkType = fileAsset->GetSupportedWatermarkType();
    }
    bool iscontainsSetCameraShotKey =
        std::find(changeOpreations.begin(), changeOpreations.end(), AssetChangeOperation::SET_CAMERA_SHOT_KEY) !=
        changeOpreations.end();
    if (iscontainsSetCameraShotKey) {
        reqBody.cameraShotKey = fileAsset->GetCameraShotKey();
    }
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SAVE_CAMERA_PHOTO);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    OHOS::Media::ThreadQosUtils::SetThreadQos();
    int32_t ret =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    OHOS::Media::ThreadQosUtils::ResetThreadQos();
    if (ret < 0) {
        NAPI_ERR_LOG("save camera photo fail");
    }
    return true;
}

static bool SetVideoEnhancementAttr(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("setVideoEnhancementAttr");
    MEDIA_INFO_LOG("Enter SetVideoEnhancementAttr");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.photoId = fileAsset->GetPhotoId();
    reqBody.path = fileAsset->GetPath();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_VIDEO_ENHANCEMENT_ATTR);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to SetVideoEnhancementAttr of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetHasAppLinkExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetHasAppLinkExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG("enter SetHasAppLinkExecute: %{public}d", fileAsset->GetHasAppLink());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.hasAppLink = fileAsset->GetHasAppLink();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_HAS_APPLINK);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update has_appLink of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetAppLinkStateExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetAppLinkStateExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG("enter SetAppLinkStateExecute: %{public}d", fileAsset->GetAppLinkState());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.appLinkState = fileAsset->GetAppLinkState();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_APPLINK_STATE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update has_appLink of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetAppLinkExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetAppLinkExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG(
        "enter SetAppLinkExecute: %{public}s", MediaFileUtils::DesensitizeName(fileAsset->GetAppLink()).c_str());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.appLink = fileAsset->GetAppLink();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_APPLINK);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update appLink of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool AddFiltersExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddFiltersExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(PhotoColumn::MEDIA_ID, fileAsset->GetId());
    valuesBucket.Put(CONST_IS_CAMERA_EDIT_DATA, context.isCameraEditData);
    int ret = context.objectInfo->PutMediaAssetEditData(valuesBucket);
    CHECK_COND_RET(ret == E_OK, false, "Failed to put editData");
    AssetChangeReqBody reqBody;
    reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(valuesBucket);
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_EDIT_DATA);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    ret = IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (ret < 0) {
        context.SaveError(ret);
        NAPI_ERR_LOG("Failed to add filters, ret: %{public}d", ret);
        return false;
    }
    return true;
}

static bool DiscardCameraPhotoExecute(MediaAssetChangeRequestAsyncContext &context)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::DISCARD_CAMERA_PHOTO);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetSupportedWatermarkTypeExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetSupportedWatermarkTypeExecute");
    auto changeOperations = context.assetChangeOperations;
    bool containsSaveCameraPhoto =
        std::find(changeOperations.begin(), changeOperations.end(), AssetChangeOperation::SAVE_CAMERA_PHOTO) !=
        changeOperations.end();
    if (containsSaveCameraPhoto) {
        NAPI_INFO_LOG("set supported watermark type will execute by save camera photo.");
        return true;
    }

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG("enter SetSupportedWatermarkTypeExecute: %{public}d", fileAsset->GetSupportedWatermarkType());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.watermarkType = fileAsset->GetSupportedWatermarkType();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_SUPPORTED_WATERMARK_TYPE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update supported_watermark_type of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetCompositeDisplayModeExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetCompositeDisplayModeExecute");
    auto changeOperations = context.assetChangeOperations;

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG("enter SetCompositeDisplayModeExecute: %{public}d", changeRequest->GetCompositeDisplayMode());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.compositeDisplayMode = changeRequest->GetCompositeDisplayMode();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_COMPOSITE_DISPLAY_MODE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        if (changedRows == -1) {
            context.error = JS_E_PARAM_INVALID;
        } else {
            context.error = JS_E_INNER_FAIL;
        }
        NAPI_ERR_LOG("Failed to update composite_display_mode of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetHiddenAttributeExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetHiddenAttributeExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.uri = fileAsset->GetUri();
    reqBody.fileHidden = fileAsset->IsFileHidden();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_HIDDEN_ATTRIBUTE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, std::to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}
    };
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(fileAsset->GetUserId()).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        int32_t errCode = MediaLibraryNapiUtils::TransErrorCode("SetHiddenAttributeExecute", changedRows);
        context.SaveError(errCode);
        NAPI_ERR_LOG("SetHiddenAttributeExecute failed, err: %{public}d", errCode);
        return false;
    }
    return true;
}

static bool SetDisplayNameByFileExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetDisplayNameByFileExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.uri = fileAsset->GetUri();
    reqBody.displayName = fileAsset->GetDisplayName();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_DISPLAY_NAME_BY_FILE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, std::to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}
    };
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(fileAsset->GetUserId()).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        int32_t errCode = MediaLibraryNapiUtils::TransErrorCode("SetDisplayNameByFileExecute", changedRows);
        context.SaveError(errCode);
        NAPI_ERR_LOG("SetDisplayNameByFileExecute failed, err: %{public}d", errCode);
        return false;
    }
    return true;
}

static bool SetMovingPhotoVersionExecute(MediaAssetChangeRequestAsyncContext& context)
{
    NAPI_INFO_LOG("SetMovingPhotoVersionExecute enter");
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.movingPhotoVersion = changeRequest->GetMovingPhotoVersion();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_MOVING_PHOTO_VERSION);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows =
        IPC::UserDefineIPCClient().SetUserId(context.userId_).SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update moving photo version of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetDeferredEffectsStatusExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetDeferredEffectsStatusExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG("enter SetDeferredEffectsStatusExecute: %{public}d", fileAsset->GetDeferredEffectsStatus());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.deferredEffectsStatus = fileAsset->GetDeferredEffectsStatus();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_DEFERRED_EFFECTS_STATUS);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update deferred_effects_status of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetSupportedDeferredEffectsExecute(MediaAssetChangeRequestAsyncContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetSupportedDeferredEffectsExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    NAPI_INFO_LOG("enter SetSupportedDeferredEffectsExecute: %{public}d", fileAsset->GetSupportedDeferredEffects());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.deferredEffects = fileAsset->GetSupportedDeferredEffects();
    uint32_t businessCode = static_cast<uint32_t>(
        MediaLibraryBusinessCode::ASSET_CHANGE_SET_SUPPORTED_DEFERRED_EFFECTS);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        NAPI_ERR_LOG("Failed to update supported_deferred_effects of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static const unordered_map<AssetChangeOperation, bool (*)(MediaAssetChangeRequestAsyncContext&)> EXECUTE_MAP = {
    { AssetChangeOperation::CREATE_FROM_URI, CreateFromFileUriExecute },
    { AssetChangeOperation::GET_WRITE_CACHE_HANDLER, SubmitCacheExecute },
    { AssetChangeOperation::ADD_RESOURCE, AddResourceExecute },
    { AssetChangeOperation::SET_FAVORITE, SetFavoriteExecute },
    { AssetChangeOperation::SET_HIDDEN, SetHiddenExecute },
    { AssetChangeOperation::SET_TITLE, SetTitleExecute },
    { AssetChangeOperation::SET_ORIENTATION, SetOrientationExecute },
    { AssetChangeOperation::SET_USER_COMMENT, SetUserCommentExecute },
    { AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE, SetEffectModeExecute },
    { AssetChangeOperation::SET_PHOTO_QUALITY_AND_PHOTOID, SetPhotoQualityExecute },
    { AssetChangeOperation::SET_LOCATION, SetLocationExecute },
    { AssetChangeOperation::SET_CAMERA_SHOT_KEY, SetCameraShotKeyExecute },
    { AssetChangeOperation::SAVE_CAMERA_PHOTO, SaveCameraPhotoExecute },
    { AssetChangeOperation::ADD_FILTERS, AddFiltersExecute },
    { AssetChangeOperation::DISCARD_CAMERA_PHOTO, DiscardCameraPhotoExecute },
    { AssetChangeOperation::SET_SUPPORTED_WATERMARK_TYPE, SetSupportedWatermarkTypeExecute },
    { AssetChangeOperation::SET_VIDEO_ENHANCEMENT_ATTR, SetVideoEnhancementAttr },
    { AssetChangeOperation::SET_HAS_APPLINK, SetHasAppLinkExecute },
    { AssetChangeOperation::SET_APPLINK_STATE, SetAppLinkStateExecute },
    { AssetChangeOperation::SET_APPLINK, SetAppLinkExecute },
    { AssetChangeOperation::SET_COMPOSITE_DISPLAY_MODE, SetCompositeDisplayModeExecute },
    { AssetChangeOperation::ADD_RESOURCE_FOR_PICKER, AddResourceExecute },
    { AssetChangeOperation::SET_LIVEPHOTO_4D_STATUS, SetLivePhoto4dStatusExecute },
    { AssetChangeOperation::SET_HIDDEN_ATTRIBUTE, SetHiddenAttributeExecute },
    { AssetChangeOperation::SET_DISPLAY_NAME_BY_FILE, SetDisplayNameByFileExecute },
    { AssetChangeOperation::SET_MOVING_PHOTO_VERSION, SetMovingPhotoVersionExecute },
    { AssetChangeOperation::SET_SUPPORTED_DEFERRED_EFFECTS, SetSupportedDeferredEffectsExecute },
    { AssetChangeOperation::SET_DEFERRED_EFFECTS_STATUS, SetDeferredEffectsStatusExecute },
};

static void RecordAddResourceAndSetLocation(MediaAssetChangeRequestAsyncContext& context)
{
    std::vector<AssetChangeOperation> operations = context.assetChangeOperations;
    bool isAddResource =
        std::find(operations.begin(), operations.end(), AssetChangeOperation::ADD_RESOURCE) != operations.end();
    bool isSetLocation =
        std::find(operations.begin(), operations.end(), AssetChangeOperation::SET_LOCATION) != operations.end();
    if (isAddResource && isSetLocation) {
        context.objectInfo->SetIsWriteGpsAdvanced(true);
    }
    NAPI_INFO_LOG("Check addResource and setLocation, isAddResource: %{public}d, isSetLocation: %{public}d",
        isAddResource, isSetLocation);
}

static void ApplyAssetChangeRequestExecute(napi_env env, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("ApplyAssetChangeRequestExecute");

    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    if (context == nullptr) {
        NAPI_ERR_LOG("Failed to check because context is nullptr");
        return;
    }
    if (context->objectInfo == nullptr || context->objectInfo->GetFileAssetInstance() == nullptr) {
        context->SaveError(E_FAIL);
        NAPI_ERR_LOG("Failed to check async context of MediaAssetChangeRequest object");
        return;
    }
    RecordAddResourceAndSetLocation(*context);
    unordered_set<AssetChangeOperation> appliedOperations;
    for (const auto& changeOperation : context->assetChangeOperations) {
        // Keep the final result of each operation, and commit it only once.
        if (appliedOperations.find(changeOperation) != appliedOperations.end()) {
            continue;
        }

        bool valid = false;
        auto iter = EXECUTE_MAP.find(changeOperation);
        if (iter != EXECUTE_MAP.end()) {
            tracer.Start("ApplyAssetChangeRequestExecute " + to_string(static_cast<int32_t>(changeOperation)));
            valid = iter->second(*context);
            tracer.Finish();
        } else if (changeOperation == AssetChangeOperation::CREATE_FROM_SCRATCH ||
            changeOperation == AssetChangeOperation::SET_EDIT_DATA ||
            changeOperation == AssetChangeOperation::SET_CAMERA_EDIT_DATA) {
            // Perform CREATE_FROM_SCRATCH and SET_EDIT_DATA during GET_WRITE_CACHE_HANDLER or ADD_RESOURCE.
            valid = true;
        } else {
            NAPI_ERR_LOG("Invalid asset change operation: %{public}d", changeOperation);
            context->error = OHOS_INVALID_PARAM_CODE;
            return;
        }

        if (!valid) {
            NAPI_ERR_LOG("Failed to apply asset change request, operation: %{public}d", changeOperation);
            return;
        }
        appliedOperations.insert(changeOperation);
    }
}

static void ApplyAssetChangeRequestCompleteCallback(napi_env env, napi_status status, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("ApplyAssetChangeRequestCompleteCallback");

    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        jsContext->status = true;
    } else {
        context->HandleError(env, jsContext->error);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    MediaLibraryNapiUtils::DeleteAsyncContextWithRef(env, context);
    delete context;
}

napi_value MediaAssetChangeRequestNapi::ApplyChanges(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("Begin MediaAssetChangeRequestNapi::ApplyChanges");
    constexpr size_t minArgs = ARGS_ONE;
    constexpr size_t maxArgs = ARGS_TWO;
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, asyncContext, minArgs, maxArgs) == napi_ok,
        "Failed to get args");
    asyncContext->objectInfo = this;
    if (fileAsset_ != nullptr &&
        fileAsset_->GetIsShared() == static_cast<int32_t>(PhotoSharedType::SHARED)) {
        NapiError::ThrowError(env, JS_E_OPERATION_NOT_SUPPORT,
            "This operation is not supported for assets in shared albums");
        return nullptr;
    }
    CHECK_COND_WITH_MESSAGE(env, napi_create_reference(env, asyncContext->argv[PARAM0], NAPI_INIT_REF_COUNT,
        &asyncContext->objectInfoRef) == napi_ok, "Failed to create objectInfo reference");
    CHECK_COND_WITH_MESSAGE(env, CheckChangeOperations(env, asyncContext),
        "Failed to check asset change request operations");
    CHECK_COND_WITH_MESSAGE(env, CheckSetLivePhoto4dStatus(env, asyncContext),
        "livePhoto4d:Failed to check asset set live photo 4d status request operations");
    asyncContext->assetChangeOperations = assetChangeOperations_;
    asyncContext->addResourceTypes = addResourceTypes_;
    if (fileAsset_ != nullptr) {
        asyncContext->userId_ = fileAsset_->GetUserId();
    }
    assetChangeOperations_.clear();
    addResourceTypes_.clear();
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(env, asyncContext, "ApplyMediaAssetChangeRequest",
        ApplyAssetChangeRequestExecute, ApplyAssetChangeRequestCompleteCallback);
}

static napi_value ParseArgsDeleteLocalAssetsPermanently(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context, bool isUri = false)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    constexpr size_t minArgs = ARGS_TWO;
    constexpr size_t maxArgs = ARGS_THREE;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, context, minArgs, maxArgs) == napi_ok,
        "Failed to get args");
    CHECK_COND(env, MediaAssetChangeRequestNapi::InitUserFileClient(env, info), JS_INNER_FAIL);

    vector<napi_value> napiValues;
    napi_valuetype valueType = napi_undefined;
    CHECK_NULLPTR_RET(MediaLibraryNapiUtils::GetNapiValueArray(env, context->argv[PARAM1], napiValues));
    if (isUri) {
        CHECK_ARGS_WITH_MESSAGE(env, !napiValues.empty(), "array is empty");
    } else {
        CHECK_COND_WITH_MESSAGE(env, !napiValues.empty(), "array is empty");
    }
    CHECK_ARGS(env, napi_typeof(env, napiValues.front(), &valueType), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, valueType == napi_object || valueType == napi_string,
        "Argument must be array of strings of PhotoAsset object");

    if (napiValues.size() > BATCH_DELETE_MAX_NUMBER) {
        NapiError::ThrowError(env, isUri ? JS_ERR_PARAMETER_INVALID : OHOS_INVALID_PARAM_CODE,
            "Exceeded the maximum batch output quantity, cannot be deleted.");
        return nullptr;
    }
    context->fileIds.clear();
    for (const auto& napiValue : napiValues) {
        if (valueType == napi_string) {
            size_t str_length = 0;
            CHECK_COND_WITH_MESSAGE(env, napi_get_value_string_utf8(env, napiValue, nullptr, 0, &str_length) == napi_ok,
                "Failed to get string length");
            std::vector<char> uriBuffer(str_length + 1);
            CHECK_COND_WITH_MESSAGE(env,
                napi_get_value_string_utf8(env, napiValue, uriBuffer.data(), uriBuffer.size(), nullptr) == napi_ok,
                "Failed to copy string");
            int32_t fileId = MediaLibraryNapiUtils::GetFileIdFromPhotoUri(std::string(uriBuffer.data()));
            CHECK_ARGS_WITH_MESSAGE(env, fileId >= 0, "Invalid URI format or empty fileId");
            context->fileIds.push_back(std::to_string(fileId));
        } else {
            FileAssetNapi* obj = nullptr;
            CHECK_ARGS(env, napi_unwrap(env, napiValue, reinterpret_cast<void**>(&obj)), JS_INNER_FAIL);
            CHECK_COND_WITH_MESSAGE(env, obj != nullptr, "Failed to get photo napi object");
            context->fileIds.push_back(to_string(obj->GetFileId()));
        }
    }
    MEDIA_INFO_LOG("DeleteLocalAssetsPermanently fileIds size: %{public}zu", context->fileIds.size());
    RETURN_NAPI_TRUE(env);
}

static void DeleteLocalAssetsPermanentlydExecute(napi_env env, void *data)
{
    NAPI_INFO_LOG("enter DeleteLocalAssetsPermanentlydExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteLocalAssetsPermanentlydExecute");

    auto *context = static_cast<MediaAssetChangeRequestAsyncContext *>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_IF_EQUAL(!context->fileIds.empty(), "fileIds is empty");

    DeletePhotosCompletedReqBody reqBody;
    reqBody.fileIds = context->fileIds;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::DELETE_PHOTOS_COMPLETED);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody);
    if (ret < 0) {
        context->SaveError(ret);
        NAPI_ERR_LOG("Failed to delete assets from local album permanently, err: %{public}d", ret);
        return;
    }
}

static void DeleteLocalAssetsPermanentlyCallback(napi_env env, napi_status status, void* data)
{
    NAPI_DEBUG_LOG("enter DeleteLocalAssetsPermanentlyCallback.");
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        jsContext->status = true;
    } else {
        context->HandleError(env, jsContext->error);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
}

napi_value MediaAssetChangeRequestNapi::JSDeleteLocalAssetsPermanently(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("enter JSDeleteLocalAssetsPermanently.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsDeleteLocalAssetsPermanently(env, info, asyncContext),
        "Failed to parse args");
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(
        env, asyncContext, "ChangeRequestDeleteLocalAssetsPermanently",
        DeleteLocalAssetsPermanentlydExecute, DeleteLocalAssetsPermanentlyCallback);
}

napi_value MediaAssetChangeRequestNapi::JSDeleteLocalAssetsPermanentlyWithUri(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("enter JSDeleteLocalAssetsPermanentlyWithUri.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsDeleteLocalAssetsPermanently(env, info, asyncContext, true),
        "Failed to parse args");
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(
        env, asyncContext, "ChangeRequestDeleteLocalAssetsPermanently",
        DeleteLocalAssetsPermanentlydExecute, DeleteLocalAssetsPermanentlyCallback);
}

static napi_value ParseArgsDeleteLocalOrCloudAssets(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    constexpr size_t jsArgs = ARGS_TWO;
    CHECK_COND_WITH_ERR_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, context, jsArgs, jsArgs) == napi_ok, JS_E_PARAM_INVALID,
        "Failed to get args");
    CHECK_COND(env, MediaAssetChangeRequestNapi::InitUserFileClient(env, info), JS_E_INNER_FAIL);

    napi_valuetype valueType = napi_undefined;
    if (napi_typeof(env, context->argv[PARAM0], &valueType) != napi_ok || valueType != napi_object) {
        NapiError::ThrowError(env, JS_E_PARAM_INVALID, "invalid context");
        return nullptr;
    }

    vector<napi_value> napiValues;
    valueType = napi_undefined;
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaLibraryNapiUtils::GetNapiValueArray(env, context->argv[PARAM1], napiValues),
        JS_E_PARAM_INVALID, "Failed to get array");
    CHECK_COND_WITH_ERR_MESSAGE(env, !napiValues.empty(), JS_E_PARAM_INVALID, "array is empty");

    CHECK_ARGS(env, napi_typeof(env, napiValues.front(), &valueType), JS_E_PARAM_INVALID);
    CHECK_COND_WITH_ERR_MESSAGE(env, valueType == napi_string, JS_E_PARAM_INVALID, "Argument must be array of strings");
 
    constexpr size_t sizeOfArray = 0;
    if (napiValues.size() > BATCH_DELETE_MAX_NUMBER || napiValues.size() == sizeOfArray) {
        NapiError::ThrowError(env, JS_E_PARAM_INVALID, "size of assetUris is 0 or over 500.");
        return nullptr;
    }
    vector<string> deleteIds;
    for (const auto& napiValue : napiValues) {
        size_t str_length = 0;
        CHECK_COND_WITH_ERR_MESSAGE(env, napi_get_value_string_utf8(env, napiValue, nullptr, 0, &str_length) == napi_ok,
            JS_E_PARAM_INVALID, "Failed to get string length");
        std::vector<char> uriBuffer(str_length + 1);
        CHECK_COND_WITH_ERR_MESSAGE(env,
            napi_get_value_string_utf8(env, napiValue, uriBuffer.data(), uriBuffer.size(), nullptr) == napi_ok,
            JS_E_PARAM_INVALID, "Failed to copy string");
        int32_t fileId = MediaLibraryNapiUtils::GetFileIdFromPhotoUri(std::string(uriBuffer.data()));
        CHECK_COND_WITH_ERR_MESSAGE(env, fileId >= 0, JS_E_PARAM_INVALID, "Invalid URI format or empty fileId");
        deleteIds.push_back(std::to_string(fileId));
    }
    context->fileIds = deleteIds;
    RETURN_NAPI_TRUE(env);
}

static void DeleteLocalAssetsWithUriExecute(napi_env env, void *data)
{
    NAPI_INFO_LOG("enter DeleteLocalAssetsWithUriExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteLocalAssetsWithUriExecute");

    auto *context = static_cast<MediaAssetChangeRequestAsyncContext *>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_IF_EQUAL(!context->fileIds.empty(), "fileIds is empty");

    DeletePhotosCompletedReqBody reqBody;
    reqBody.fileIds = context->fileIds;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_DELETE_LOCAL_ASSETS_WITH_URI);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody);
    if (ret < 0) {
        if (ret == E_PERMISSION_DENIED || ret == -E_CHECK_SYSTEMAPP_FAIL) {
            context->SaveError(ret);
        } else {
            context->error = JS_E_INNER_FAIL;
        }
        NAPI_ERR_LOG("Failed to delete local assets, err: %{public}d", ret);
        return;
    }
}

static void DeleteLocalAssetsWithUriCallback(napi_env env, napi_status status, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("DeleteLocalAssetsWithUriCallback");
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        jsContext->status = true;
    } else {
        context->HandleError(env, jsContext->error);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
}

napi_value MediaAssetChangeRequestNapi::JSDeleteLocalAssetsWithUri(napi_env env, napi_callback_info info)
{
    NAPI_DEBUG_LOG("enter JSDeleteLocalAssetsWithUri.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    if (!ParseArgsDeleteLocalOrCloudAssets(env, info, asyncContext)) {
        NAPI_ERR_LOG("Failed to parse args");
        return nullptr;
    }
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(env, asyncContext, "ChangeRequestDeleteLocalAssetsWithUri",
        DeleteLocalAssetsWithUriExecute, DeleteLocalAssetsWithUriCallback);
}

static napi_value ParseArgsDeleteLocalAssetsAndGetUris(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowErrorWithIntCode(env, E_CHECK_SYSTEMAPP_FAIL,
            "This interface can be called only by system apps");
        return nullptr;
    }
    constexpr size_t jsArgs = ARGS_TWO;
    CHECK_WITH_INT_ERR_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, context, jsArgs, jsArgs) == napi_ok, JS_E_PARAM_INVALID,
        "Failed to get args");
    CHECK_COND_WITH_INT(env, MediaAssetChangeRequestNapi::InitUserFileClient(env, info), JS_E_PARAM_INVALID);

    napi_valuetype valueType = napi_undefined;
    if (napi_typeof(env, context->argv[PARAM0], &valueType) != napi_ok || valueType != napi_object) {
        NapiError::ThrowErrorWithIntCode(env, JS_E_PARAM_INVALID, "invalid context");
        return nullptr;
    }

    vector<napi_value> napiValues;
    CHECK_WITH_INT_ERR_MESSAGE(env, MediaLibraryNapiUtils::GetNapiValueArray(env, context->argv[PARAM1], napiValues),
        JS_E_PARAM_INVALID, "Failed to get array");
    CHECK_WITH_INT_ERR_MESSAGE(env, !napiValues.empty() && napiValues.size() <= BATCH_DELETE_MAX_NUMBER,
        JS_E_PARAM_INVALID, "size of assetUris is 0 or over 500.");

    vector<string> deleteIds;
    vector<string> assetUris;
    for (const auto& napiValue : napiValues) {
        valueType = napi_undefined;
        CHECK_ARGS_WITH_CODE(env, napi_typeof(env, napiValue, &valueType), JS_E_PARAM_INVALID);
        CHECK_WITH_INT_ERR_MESSAGE(env, valueType == napi_string, JS_E_PARAM_INVALID,
            "Argument must be array of strings");
        size_t strLength = 0;
        CHECK_WITH_INT_ERR_MESSAGE(env, napi_get_value_string_utf8(env, napiValue, nullptr, 0, &strLength) == napi_ok,
            JS_E_PARAM_INVALID, "Failed to get string length");
        std::vector<char> uriBuffer(strLength + 1);
        CHECK_WITH_INT_ERR_MESSAGE(env,
            napi_get_value_string_utf8(env, napiValue, uriBuffer.data(), uriBuffer.size(), nullptr) == napi_ok,
            JS_E_PARAM_INVALID, "Failed to copy string");
        int32_t fileId = MediaLibraryNapiUtils::GetFileIdFromPhotoUri(std::string(uriBuffer.data()));
        CHECK_WITH_INT_ERR_MESSAGE(env, fileId >= 0, JS_E_PARAM_INVALID, "Invalid URI format or empty fileId");
        deleteIds.emplace_back(std::to_string(fileId));
        assetUris.emplace_back(uriBuffer.data());
    }
    context->fileIds = deleteIds;
    context->assetUris = assetUris;
    RETURN_NAPI_TRUE(env);
}

static void DeleteLocalAssetsAndGetUrisExecute(napi_env env, void *data)
{
    NAPI_INFO_LOG("enter DeleteLocalAssetsAndGetUrisExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteLocalAssetsAndGetUrisExecute");

    auto *context = static_cast<MediaAssetChangeRequestAsyncContext *>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_IF_EQUAL(!context->fileIds.empty(), "fileIds is empty");

    DeleteLocalAssetsAndGetUrisReqBody reqBody;
    reqBody.fileIds = context->fileIds;
    DeleteLocalAssetsAndGetUrisRespBody respBody;
    uint32_t businessCode =
        static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_DELETE_LOCAL_ASSETS_AND_GET_URIS);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody, respBody);
    if (ret < 0) {
        if (ret == E_PERMISSION_DENIED || ret == -E_CHECK_SYSTEMAPP_FAIL) {
            context->SaveError(ret);
        } else if (ret == -EINVAL) {
            context->error = JS_E_PARAM_INVALID;
        } else {
            context->error = JS_E_INNER_FAIL;
        }
        NAPI_ERR_LOG("Failed to delete local assets, err: %{public}d", ret);
        return;
    }
    // Align the per-item results with the input fileIds, so that each input uri has exactly one result.
    std::unordered_map<std::string, AssetUriResult> resultMap;
    resultMap.reserve(respBody.results.size());
    for (const auto &item : respBody.results) {
        resultMap[item.originalFileId] = item;
    }
    context->resultUris.assign(context->fileIds.size(), "");
    context->resultSuccess.assign(context->fileIds.size(), false);
    for (size_t i = 0; i < context->fileIds.size(); i++) {
        std::optional<AssetUriResult> result;
        if (i < respBody.results.size() && respBody.results[i].originalFileId == context->fileIds[i]) {
            result = respBody.results[i];
        } else {
            auto it = resultMap.find(context->fileIds[i]);
            if (it != resultMap.end()) {
                result = it->second;
            }
        }
        if (!result.has_value() || !result->isSuccess || result->resultUri.empty()) {
            NAPI_INFO_LOG("Failed to delete the local asset, fileId: %{public}s, index: %{public}zu",
                context->fileIds[i].c_str(), i);
            continue;
        }
        context->resultUris[i] = result->resultUri;
        context->resultSuccess[i] = true;
    }
}

// Builds one AssetUriResult object, returns nullptr when any NAPI call fails.
static napi_value BuildAssetUriResult(napi_env env, const std::string &originalUri,
    const std::string &resultUri, bool isSuccess)
{
    napi_value resultObj = nullptr;
    if (napi_create_object(env, &resultObj) != napi_ok) {
        NAPI_ERR_LOG("Failed to create the asset uri result object");
        return nullptr;
    }
    napi_value value = nullptr;
    if (napi_create_string_utf8(env, originalUri.c_str(), NAPI_AUTO_LENGTH, &value) != napi_ok ||
        napi_set_named_property(env, resultObj, "originalUri", value) != napi_ok) {
        NAPI_ERR_LOG("Failed to set originalUri");
        return nullptr;
    }
    if (napi_create_string_utf8(env, resultUri.c_str(), NAPI_AUTO_LENGTH, &value) != napi_ok ||
        napi_set_named_property(env, resultObj, "resultUri", value) != napi_ok) {
        NAPI_ERR_LOG("Failed to set resultUri");
        return nullptr;
    }
    if (napi_get_boolean(env, isSuccess, &value) != napi_ok ||
        napi_set_named_property(env, resultObj, "isSuccess", value) != napi_ok) {
        NAPI_ERR_LOG("Failed to set isSuccess");
        return nullptr;
    }
    return resultObj;
}

// Builds the AssetUriResult array aligned with the input assetUris, returns nullptr when any NAPI call fails.
static napi_value BuildAssetUriResultArray(napi_env env, const MediaAssetChangeRequestAsyncContext &context)
{
    napi_value resultArray = nullptr;
    if (napi_create_array_with_length(env, context.resultUris.size(), &resultArray) != napi_ok) {
        NAPI_ERR_LOG("Failed to create the asset uri result array");
        return nullptr;
    }
    for (size_t i = 0; i < context.resultUris.size(); i++) {
        std::string originalUri = i < context.assetUris.size() ? context.assetUris[i] : std::string();
        bool isSuccess = i < context.resultSuccess.size() ? context.resultSuccess[i] : false;
        napi_value item = BuildAssetUriResult(env, originalUri, context.resultUris[i], isSuccess);
        if (item == nullptr || napi_set_element(env, resultArray, i, item) != napi_ok) {
            NAPI_ERR_LOG("Failed to build the asset uri result, index: %{public}zu", i);
            return nullptr;
        }
    }
    return resultArray;
}

static void DeleteLocalAssetsAndGetUrisCallback(napi_env env, napi_status status, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("DeleteLocalAssetsAndGetUrisCallback");
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        napi_value resultArray = BuildAssetUriResultArray(env, *context);
        if (resultArray != nullptr) {
            jsContext->data = resultArray;
            jsContext->status = true;
        } else {
            MediaLibraryNapiUtils::CreateNapiErrorObject(env, jsContext->error, JS_E_INNER_FAIL,
                "Failed to create asset uri result array", true);
        }
    } else {
        context->HandleError(env, jsContext->error, true);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
}

napi_value MediaAssetChangeRequestNapi::JSDeleteLocalAssetsAndGetUris(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("enter JSDeleteLocalAssetsAndGetUris.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    if (!ParseArgsDeleteLocalAssetsAndGetUris(env, info, asyncContext)) {
        NAPI_ERR_LOG("Failed to parse args");
        return nullptr;
    }
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(env, asyncContext, "ChangeRequestDeleteLocalAssetsAndGetUris",
        DeleteLocalAssetsAndGetUrisExecute, DeleteLocalAssetsAndGetUrisCallback);
}

static napi_value ParseArgsRecoverAssetsAndGetUris(
    napi_env env, napi_callback_info info, unique_ptr<MediaAssetChangeRequestAsyncContext>& context)
{
    NAPI_INFO_LOG("enter ParseArgsRecoverAssetsAndGetUris.");
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowErrorWithIntCode(env, E_CHECK_SYSTEMAPP_FAIL,
            "This interface can be called only by system apps");
        return nullptr;
    }
    constexpr size_t jsArgs = ARGS_TWO;
    CHECK_WITH_INT_ERR_MESSAGE(env,
        MediaLibraryNapiUtils::AsyncContextGetArgs(env, info, context, jsArgs, jsArgs) == napi_ok, JS_E_PARAM_INVALID,
        "Failed to get args");
    CHECK_COND_WITH_INT(env, MediaAssetChangeRequestNapi::InitUserFileClient(env, info), JS_E_PARAM_INVALID);

    napi_valuetype valueType = napi_undefined;
    if (napi_typeof(env, context->argv[PARAM0], &valueType) != napi_ok || valueType != napi_object) {
        NapiError::ThrowErrorWithIntCode(env, JS_E_PARAM_INVALID, "invalid context");
        return nullptr;
    }

    vector<napi_value> napiValues;
    CHECK_WITH_INT_ERR_MESSAGE(env, MediaLibraryNapiUtils::GetNapiValueArray(env, context->argv[PARAM1], napiValues),
        JS_E_PARAM_INVALID, "Failed to get array");
    CHECK_WITH_INT_ERR_MESSAGE(env, !napiValues.empty() && napiValues.size() <= BATCH_DELETE_MAX_NUMBER,
        JS_E_PARAM_INVALID, "size of assetUris is 0 or over 500.");

    vector<string> fileIds;
    vector<string> assetUris;
    fileIds.reserve(napiValues.size());
    assetUris.reserve(napiValues.size());
    for (const auto& napiValue : napiValues) {
        valueType = napi_undefined;
        CHECK_ARGS_WITH_CODE(env, napi_typeof(env, napiValue, &valueType), JS_E_PARAM_INVALID);
        CHECK_WITH_INT_ERR_MESSAGE(env, valueType == napi_string, JS_E_PARAM_INVALID,
            "Argument must be array of strings");
        size_t strLength = 0;
        CHECK_WITH_INT_ERR_MESSAGE(env, napi_get_value_string_utf8(env, napiValue, nullptr, 0, &strLength) == napi_ok,
            JS_E_PARAM_INVALID, "Failed to get string length");
        std::vector<char> uriBuffer(strLength + 1);
        CHECK_WITH_INT_ERR_MESSAGE(env,
            napi_get_value_string_utf8(env, napiValue, uriBuffer.data(), uriBuffer.size(), nullptr) == napi_ok,
            JS_E_PARAM_INVALID, "Failed to copy string");
        int32_t fileId = MediaLibraryNapiUtils::GetFileIdFromPhotoUri(std::string(uriBuffer.data()));
        CHECK_WITH_INT_ERR_MESSAGE(env, fileId >= 0, JS_E_PARAM_INVALID, "Invalid URI format or empty fileId");
        fileIds.emplace_back(std::to_string(fileId));
        assetUris.emplace_back(uriBuffer.data());
    }
    context->fileIds = std::move(fileIds);
    context->assetUris = std::move(assetUris);
    NAPI_INFO_LOG("ParseArgsRecoverAssetsAndGetUris completed, size: %{public}zu", context->fileIds.size());
    RETURN_NAPI_TRUE(env);
}

static void RecoverAssetsAndGetUrisExecute(napi_env env, void *data)
{
    NAPI_INFO_LOG("enter RecoverAssetsAndGetUrisExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("RecoverAssetsAndGetUrisExecute");

    auto *context = static_cast<MediaAssetChangeRequestAsyncContext *>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_IF_EQUAL(!context->assetUris.empty(), "assetUris is empty");

    RecoverAssetsAndGetUrisReqBody reqBody;
    reqBody.assets = context->assetUris;
    RecoverAssetsAndGetUrisRespBody respBody;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_RECOVER_ASSETS_AND_GET_URIS);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody, respBody);
    if (ret < 0) {
        if (ret == E_PERMISSION_DENIED || ret == -E_CHECK_SYSTEMAPP_FAIL) {
            context->SaveError(ret);
        } else if (ret == -EINVAL) {
            context->error = JS_E_PARAM_INVALID;
        } else {
            context->error = JS_E_INNER_FAIL;
        }
        NAPI_ERR_LOG("Failed to recover assets, err: %{public}d", ret);
        return;
    }
    // Align the per-item results with the input fileIds, so that each input uri has exactly one result.
    std::unordered_map<std::string, AssetUriResult> resultMap;
    resultMap.reserve(respBody.results.size());
    for (const auto &item : respBody.results) {
        resultMap[item.originalFileId] = item;
    }
    context->resultUris.assign(context->fileIds.size(), "");
    context->resultSuccess.assign(context->fileIds.size(), false);
    for (size_t i = 0; i < context->fileIds.size(); i++) {
        std::optional<AssetUriResult> result;
        if (i < respBody.results.size() && respBody.results[i].originalFileId == context->fileIds[i]) {
            result = respBody.results[i];
        } else {
            auto it = resultMap.find(context->fileIds[i]);
            if (it != resultMap.end()) {
                result = it->second;
            }
        }
        if (!result.has_value() || !result->isSuccess || result->resultUri.empty()) {
            NAPI_DEBUG_LOG("Failed to recover the asset, fileId: %{public}s, index: %{public}zu",
                context->fileIds[i].c_str(), i);
            continue;
        }
        context->resultUris[i] = result->resultUri;
        context->resultSuccess[i] = true;
    }
    NAPI_INFO_LOG("RecoverAssetsAndGetUrisExecute completed, results: %{public}zu", respBody.results.size());
}

static void RecoverAssetsAndGetUrisCallback(napi_env env, napi_status status, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("RecoverAssetsAndGetUrisCallback");
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        napi_value resultArray = BuildAssetUriResultArray(env, *context);
        if (resultArray != nullptr) {
            jsContext->data = resultArray;
            jsContext->status = true;
        } else {
            MediaLibraryNapiUtils::CreateNapiErrorObject(env, jsContext->error, JS_E_INNER_FAIL,
                "Failed to create asset uri result array", true);
        }
    } else {
        context->HandleError(env, jsContext->error, true);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
    NAPI_INFO_LOG("RecoverAssetsAndGetUrisCallback completed.");
}

napi_value MediaAssetChangeRequestNapi::JSRecoverAssetsAndGetUris(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("enter JSRecoverAssetsAndGetUris.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    if (!ParseArgsRecoverAssetsAndGetUris(env, info, asyncContext)) {
        NAPI_ERR_LOG("Failed to parse args");
        return nullptr;
    }
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(env, asyncContext, "ChangeRequestRecoverAssetsAndGetUris",
        RecoverAssetsAndGetUrisExecute, RecoverAssetsAndGetUrisCallback);
}

static void DeleteCloudAssetsWithUriExecute(napi_env env, void *data)
{
    NAPI_INFO_LOG("enter DeleteCloudAssetsWithUriExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteCloudAssetsWithUriExecute");

    auto *context = static_cast<MediaAssetChangeRequestAsyncContext *>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_IF_EQUAL(!context->fileIds.empty(), "fileIds is empty");

    DeletePhotosCompletedReqBody reqBody;
    reqBody.fileIds = context->fileIds;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_DELETE_CLOUD_ASSETS_WITH_URI);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody);
    if (ret < 0) {
        if (ret == E_PERMISSION_DENIED || ret == -E_CHECK_SYSTEMAPP_FAIL) {
            context->SaveError(ret);
        } else {
            context->error = JS_E_INNER_FAIL;
        }
        NAPI_ERR_LOG("Failed to delete cloud assets, err: %{public}d", ret);
        return;
    }
}

static void DeleteCloudAssetsWithUriCallback(napi_env env, napi_status status, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("DeleteCloudAssetsWithUriCallback");
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        jsContext->status = true;
    } else {
        context->HandleError(env, jsContext->error);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
}

napi_value MediaAssetChangeRequestNapi::JSDeleteCloudAssetsWithUri(napi_env env, napi_callback_info info)
{
    NAPI_DEBUG_LOG("enter JSDeleteCloudAssetsWithUri.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    if (!ParseArgsDeleteLocalOrCloudAssets(env, info, asyncContext)) {
        NAPI_ERR_LOG("Failed to parse args");
        return nullptr;
    }
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(env, asyncContext, "ChangeRequestDeleteCloudAssetsWithUri",
        DeleteCloudAssetsWithUriExecute, DeleteCloudAssetsWithUriCallback);
}

static void DeleteAssetsPermanentlyWithUriExecute(napi_env env, void *data)
{
    NAPI_INFO_LOG("enter DeleteAssetsPermanentlyWithUriExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteAssetsPermanentlyWithUriExecute");

    auto *context = static_cast<MediaAssetChangeRequestAsyncContext *>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_IF_EQUAL(!context->fileIds.empty(), "fileIds is empty");

    DeletePhotosCompletedReqBody reqBody;
    reqBody.fileIds = context->fileIds;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::DELETE_ASSETS_PERMANENTLY_WITH_URI);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody);
    CHECK_AND_RETURN(ret < 0);
    if (ret == E_PERMISSION_DENIED || ret == -E_CHECK_SYSTEMAPP_FAIL) {
        context->SaveError(ret);
    } else {
        context->error = JS_E_INNER_FAIL;
    }
    NAPI_ERR_LOG("Failed to delete cloud assets, err: %{public}d", ret);
    return;
}

static void DeleteAssetsPermanentlyWithUriCallback(napi_env env, napi_status status, void* data)
{
    MediaLibraryTracer tracer;
    tracer.Start("DeleteAssetsPermanentlyWithUriCallback");
    auto* context = static_cast<MediaAssetChangeRequestAsyncContext*>(data);
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    auto jsContext = make_unique<JSAsyncContextOutput>();
    jsContext->status = false;
    napi_get_undefined(env, &jsContext->data);
    napi_get_undefined(env, &jsContext->error);
    if (context->error == ERR_DEFAULT) {
        jsContext->status = true;
    } else {
        context->HandleError(env, jsContext->error);
    }

    if (context->work != nullptr) {
        MediaLibraryNapiUtils::InvokeJSAsyncMethod(
            env, context->deferred, context->callbackRef, context->work, *jsContext);
    }
    delete context;
}

napi_value MediaAssetChangeRequestNapi::JSDeleteAssetsPermanentlyWithUri(napi_env env, napi_callback_info info)
{
    NAPI_DEBUG_LOG("enter JSDeleteAssetsPermanentlyWithUri.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    if (!ParseArgsDeleteLocalOrCloudAssets(env, info, asyncContext)) {
        NAPI_ERR_LOG("Failed to parse args");
        return nullptr;
    }
    return MediaLibraryNapiUtils::NapiCreateAsyncWork(env, asyncContext, "ChangeRequestDeleteAssetsPermanentlyWithUri",
        DeleteAssetsPermanentlyWithUriExecute, DeleteAssetsPermanentlyWithUriCallback);
}

napi_value MediaAssetChangeRequestNapi::JSSetLivePhoto4dStatus(napi_env env, napi_callback_info info)
{
    NAPI_DEBUG_LOG("livePhoto4d:enter JSSetLivePhoto4dStatus");
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    CHECK_COND_WITH_ERR_MESSAGE(env, MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext,
        ARGS_ONE, ARGS_TWO) == napi_ok, JS_E_PARAM_INVALID, "Failed to get object info");
    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    int32_t livePhoto4dStatus;
    CHECK_COND_WITH_ERR_MESSAGE(env,
        MediaLibraryNapiUtils::GetInt32(env, asyncContext->argv[PARAM0], livePhoto4dStatus) == napi_ok,
        JS_E_PARAM_INVALID, "livePhoto4d:Failed to parse live photo 4d status");
 
    NAPI_DEBUG_LOG("livePhoto4d:set live photo 4d status : %{public}d ", livePhoto4dStatus);
    fileAsset->SetLivePhoto4dStatus(livePhoto4dStatus);

    string livePhoto4dLatestPair;
    if (asyncContext->argc == ARGS_TWO) {
        CHECK_COND_WITH_MESSAGE(
            env, MediaLibraryNapiUtils::GetParamStringPathMax(env, asyncContext->argv[ARGS_ONE],
            livePhoto4dLatestPair) == napi_ok, "Failed to get livePhoto4dLatestPair");
        fileAsset->SetLivePhoto4dLatestPair(livePhoto4dLatestPair);
    }
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_LIVEPHOTO_4D_STATUS);

    RETURN_NAPI_UNDEFINED(env);
}

napi_value MediaAssetChangeRequestNapi::JSSetMovingPhotoVersion(napi_env env, napi_callback_info info)
{
    NAPI_INFO_LOG("JSSetMovingPhotoVersion enter");
    if (!MediaLibraryNapiUtils::IsSystemApp()) {
        NapiError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto asyncContext = make_unique<MediaAssetChangeRequestAsyncContext>();
    if (MediaLibraryNapiUtils::AsyncContextSetObjectInfo(env, info, asyncContext, ARGS_ONE, ARGS_ONE) != napi_ok) {
        NapiError::ThrowError(env, MEDIA_LIBRARY_INVALID_PARAMETER_ERROR, "Failed to get object info");
        return nullptr;
    }

    auto changeRequest = asyncContext->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, MEDIA_LIBRARY_INTERNAL_SYSTEM_ERROR);

    uint32_t movingPhotoVersion = 0;
    if (MediaLibraryNapiUtils::GetUInt32(env, asyncContext->argv[PARAM0], movingPhotoVersion) != napi_ok) {
        NapiError::ThrowError(env, MEDIA_LIBRARY_INVALID_PARAMETER_ERROR, "Failed to parse moving photo version");
        return nullptr;
    }

    NAPI_INFO_LOG("set moving photo version: %{public}d", movingPhotoVersion);
    if (movingPhotoVersion != static_cast<uint32_t>(MOVING_PHOTO_VERSION::MOVING_PHOTO_VERSION_9)) {
        NapiError::ThrowError(env, MEDIA_LIBRARY_INVALID_PARAMETER_ERROR,
            "movingPhotoVersion: %{public}d is invalid, only version 9 is allowed.", movingPhotoVersion);
        return nullptr;
    }

    changeRequest->SetMovingPhotoVersion(movingPhotoVersion);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_MOVING_PHOTO_VERSION);

    RETURN_NAPI_UNDEFINED(env);
}
} // namespace OHOS::Media