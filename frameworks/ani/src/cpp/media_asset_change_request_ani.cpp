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

#include "media_asset_change_request_ani.h"
#include <array>
#include <fcntl.h>
#include <optional>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include "ability_context.h"
#include "access_token.h"
#include "accesstoken_kit.h"
#include "ani_class_name.h"
#include "ani_base_context.h"
#include "delete_callback.h"
#include "directory_ex.h"
#include "delete_permanently_operations_uri.h"
#include "file_uri.h"
#include "image_packer.h"
#include "ipc_skeleton.h"
#include "media_asset_edit_data_ani.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "medialibrary_ani_utils.h"
#include "medialibrary_tracer.h"
#include "permission_utils.h"
#include "photo_proxy_ani.h"
#ifdef HAS_ACE_ENGINE_PART
#include "ui_content.h"
#endif
#include "userfile_client.h"
#include "userfile_manager_types.h"
#include "want.h"
#include "user_define_ipc_client.h"
#include "asset_change_vo.h"
#include "medialibrary_business_code.h"
#include "delete_photos_completed_vo.h"
#include "trash_photos_vo.h"
#include "rdb_utils.h"
#include "result_set_utils.h"
#include "submit_cache_vo.h"
#include "save_camera_photo_vo.h"
#include "add_image_vo.h"
#include <charconv>
#include "moving_photo_file_utils.h"
#include "media_time_utils.h"
#include "single_file_moving_photo_utils.h"
#include "application_context.h"
#include "media_library_error_code.h"
#include "validate_latest_pair_vo.h"
#include "media_asset_rdbstore.h"
#include "userfilemgr_uri.h"
#include "delete_local_assets_and_get_uris_vo.h"
#include "recover_assets_and_get_uris_vo.h"

namespace OHOS::Media {
namespace {
static const string addResourceByFileUriSignature = "C{" + PAH_ANI_CLASS_ENUM_RESOURCE_TYPE + "}" +
    "C{std.core.String}:";
static const string addResourceByArrayBufferSignature = "C{" + PAH_ANI_CLASS_ENUM_RESOURCE_TYPE + "}" +
    "C{std.core.ArrayBuffer}:";
static const string addResourceByPhotoProxySignature = "C{" + PAH_ANI_CLASS_ENUM_RESOURCE_TYPE + "}" +
    "C{@ohos.file.photoAccessHelper.photoAccessHelper.PhotoProxy}:";
static const string saveCameraPhotoByImageFileTypeSignature = "C{" + PAH_ANI_CLASS_ENUM_IMAGEFILE_TYPE + "}:";
const std::array mediaAssetChangeMethods = {
    ani_native_function {"nativeConstructor", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::Constructor)},
    ani_native_function {"addResource", addResourceByFileUriSignature.c_str(),
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::AddResourceByFileUri)},
    ani_native_function {"addResource", addResourceByArrayBufferSignature.c_str(),
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::AddResourceByArrayBuffer)},
    ani_native_function {"addResource", addResourceByPhotoProxySignature.c_str(),
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::AddResourceByPhotoProxy)},
    ani_native_function {"getAsset", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::GetAsset)},
    ani_native_function {"setFavorite", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetFavorite)},
    ani_native_function {"setHidden", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetHidden)},
    ani_native_function {"setUserComment", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetUserComment)},
    ani_native_function {"setEffectMode", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetEffectMode)},
    ani_native_function {"setEditData", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetEditData)},
    ani_native_function {"setCameraEditData", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetCameraEditData)},
    ani_native_function {"setLocation", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetLocation)},
    ani_native_function {"setTitle", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetTitle)},
    ani_native_function {"setCameraShotKey", "C{std.core.String}:",
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetCameraShotKey)},
    ani_native_function {"saveCameraPhoto", ":",
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SaveCameraPhoto)},
    ani_native_function {"saveCameraPhoto", saveCameraPhotoByImageFileTypeSignature.c_str(),
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SaveCameraPhotoByImageFileType)},
    ani_native_function {"discardCameraPhoto", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::DiscardCameraPhoto)},
    ani_native_function {"setOrientation", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetOrientation)},
    ani_native_function {"setSupportedWatermarkType", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetSupportedWatermarkType)},
    ani_native_function {"setSupportedDeferredEffects", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetSupportedDeferredEffects)},
    ani_native_function {"setDeferredEffectsStatus", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetDeferredEffectsStatus)},
    ani_native_function {"setVideoEnhancementAttr", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetVideoEnhancementAttr)},
    ani_native_function {"getWriteCacheHandlerInner", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::GetWriteCacheHandler)},
    ani_native_function {"setHiddenAttribute", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetHiddenAttribute)},
    ani_native_function {"setTitleByFile", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetTitleByFile)},
    ani_native_function {"setLivePhoto4dStatus", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::SetLivePhoto4dStatus)},
};

std::array staticMethods = {
    ani_native_function {"createAssetRequestByPhotoCreateOptions", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::CreateAssetRequestByPhotoCreateOptions)},
    ani_native_function {"createAssetRequestByCreateOptions", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::CreateAssetRequestByCreateOptions)},
    ani_native_function {"createImageAssetRequest", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::CreateImageAssetRequest)},
    ani_native_function {"createVideoAssetRequest", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::CreateVideoAssetRequest)},
    ani_native_function {"deleteAssetsSync", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::DeleteAssets)},
    ani_native_function {"deleteLocalAssetsPermanentlySync", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::DeleteLocalAssetsPermanently)},
    ani_native_function {"deleteLocalAssetsPermanentlyWithUriSync", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::DeleteLocalAssetsPermanentlyWithUri)},
    ani_native_function {"deleteAssetsPermanentlyWithUriSync", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::DeleteAssetsPermanentlyWithUri)},
    ani_native_function {"deleteLocalAssetsAndGetUrisSync", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::DeleteLocalAssetsAndGetUris)},
    ani_native_function {"recoverAssetsAndGetUrisSync", nullptr,
        reinterpret_cast<void *>(MediaAssetChangeRequestAni::RecoverAssetsAndGetUris)},
};
} // namespace
std::atomic<uint32_t> MediaAssetChangeRequestAni::cacheFileId_ = 0;
const std::string SET_LOCATION_KEY = "set_location";
const std::string SET_LOCATION_VALUE = "1";
const std::string SET_USER_ID_VALUE = "1";

const std::string SET_DISPLAY_NAME_KEY = "set_displayName";
const std::string CAN_FALLBACK = "can_fallback";
const std::string OLD_DISPLAY_NAME = "old_displayName";
const std::string DEFAULT_MIME_TYPE = "application/octet-stream";
// 合一容器以文件形态落盘时使用的临时文件前缀、拆分产物中缀与默认后缀
const std::string SINGLE_FILE_TEMP_PREFIX = "sfsrc_";
const std::string SINGLE_FILE_DECODE_PREFIX = "sf_";
const std::string SINGLE_FILE_IMAGE_INFIX = "_img";
const std::string SINGLE_FILE_VIDEO_INFIX = "_video";
const std::string SINGLE_FILE_DEFAULT_EXTENSION = "jpg";
static const std::array<int, 4> ORIENTATION_ARRAY = {0, 90, 180, 270};
constexpr int64_t CREATE_ASSET_REQUEST_PENDING = -4;

constexpr int32_t YES = 1;
constexpr int32_t NO = 0;

constexpr int32_t USER_COMMENT_MAX_LEN = 420;
constexpr int32_t MAX_DELETE_NUMBER = 300;

const std::string PAH_SUBTYPE = "subtype";
const std::string CAMERA_SHOT_KEY = "cameraShotKey";
const std::string USER_ID = "userId";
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
static const std::string URI_TYPE = "uriType";
static const std::string TYPE_PHOTOS = "1";

int32_t MediaDataSource::ReadData(const shared_ptr<AVSharedMemory> &mem, uint32_t length)
{
    if (mem == nullptr || mem->GetBase() == nullptr) {
        ANI_ERR_LOG("mem or mem->GetBase() is nullptr");
        return SOURCE_ERROR_IO;
    }

    if (readPos_ >= size_) {
        ANI_ERR_LOG("Failed to check read position");
        return SOURCE_ERROR_EOF;
    }

    uint64_t newPos = static_cast<uint64_t>(readPos_) + static_cast<uint64_t>(length);
    if (newPos > static_cast<uint64_t>(size_)) {
        ANI_ERR_LOG("Source buffer overflow, readPos_=%{public}" PRId64 ", length=%{public}u, size_=%{public}" PRId64,
            readPos_, length, size_);
        return SOURCE_ERROR_EOF;
    }

    if (static_cast<size_t>(mem->GetSize()) < length) {
        ANI_ERR_LOG("mem buffer size %{public}d is less than required %{public}u", mem->GetSize(), length);
        return SOURCE_ERROR_IO;
    }

    if (memcpy_s(mem->GetBase(), mem->GetSize(), static_cast<const char*>(buffer_) + readPos_, length) != E_OK) {
        ANI_ERR_LOG("Failed to copy buffer to mem");
        return SOURCE_ERROR_IO;
    }
    readPos_ += static_cast<int64_t>(length);
    return static_cast<int32_t>(length);
}

int32_t MediaDataSource::ReadAt(const std::shared_ptr<AVSharedMemory> &mem, uint32_t length, int64_t pos)
{
    readPos_ = pos;
    return ReadData(mem, length);
}

int32_t MediaDataSource::ReadAt(int64_t pos, uint32_t length, const std::shared_ptr<AVSharedMemory> &mem)
{
    readPos_ = pos;
    return ReadData(mem, length);
}

int32_t MediaDataSource::ReadAt(uint32_t length, const std::shared_ptr<AVSharedMemory> &mem)
{
    return ReadData(mem, length);
}

int32_t MediaDataSource::GetSize(int64_t &size)
{
    size = size_;
    return E_OK;
}

void MediaAssetChangeRequestAni::SetIsWriteGpsAdvanced(bool val)
{
    isWriteGpsAdvanced_ = val;
}

bool MediaAssetChangeRequestAni::GetIsWriteGpsAdvanced()
{
    return isWriteGpsAdvanced_;
}

void MediaAssetChangeRequestAni::SetIsEditDisplayName(bool val)
{
    isEditDisplayName_ = val;
}

bool MediaAssetChangeRequestAni::GetIsEditDisplayName()
{
    return isEditDisplayName_;
}

void MediaAssetChangeRequestAni::SetOldDisplayName(const std::string &oldDisplayName)
{
    oldDisplayName_ = oldDisplayName;
}

std::string MediaAssetChangeRequestAni::GetOldDisplayName()
{
    return oldDisplayName_;
}

ani_status MediaAssetChangeRequestAni::Init(ani_env *env)
{
    CHECK_COND_RET(env != nullptr, ANI_ERROR, "env is nullptr");

    static const char *className = PAH_ANI_CLASS_MEDIA_ASSET_CHANGE_REQUEST.c_str();
    ani_class cls;
    ani_status status = env->FindClass(className, &cls);
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to find class: %{public}s", className);
        return status;
    }

    status = env->Class_BindNativeMethods(cls, mediaAssetChangeMethods.data(), mediaAssetChangeMethods.size());
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to bind native methods to: %{public}s", className);
        return status;
    }

    status = env->Class_BindStaticNativeMethods(cls, staticMethods.data(), staticMethods.size());
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to bind static native methods to: %{public}s", className);
        return status;
    }
    return ANI_OK;
}

ani_status MediaAssetChangeRequestAni::Constructor(ani_env *env, ani_object aniObject,
    ani_object fileAssetAni)
{
    CHECK_COND_RET(env != nullptr, ANI_ERROR, "env is nullptr");
    FileAssetAni* fileAssetAniPtr = FileAssetAni::Unwrap(env, fileAssetAni);
    CHECK_COND_RET(fileAssetAniPtr != nullptr, ANI_ERROR, "fileAssetAniPtr is nullptr");
    auto fileAssetPtr = fileAssetAniPtr->GetFileAssetInstance();
    CHECK_COND_RET(fileAssetPtr != nullptr, ANI_ERROR, "fileAssetPtr is nullptr");
    CHECK_COND_RET(fileAssetPtr->GetResultNapiType() == ResultNapiType::TYPE_PHOTOACCESS_HELPER &&
        (fileAssetPtr->GetMediaType() == MEDIA_TYPE_IMAGE || fileAssetPtr->GetMediaType() == MEDIA_TYPE_VIDEO),
        ANI_ERROR, "Unsupported type of fileAsset");

    auto nativeHandle = std::make_unique<MediaAssetChangeRequestAni>(fileAssetAniPtr);
    CHECK_COND_RET(nativeHandle != nullptr, ANI_ERROR, "nativeHandle is nullptr");
    nativeHandle->fileAsset_ = fileAssetPtr;

    CHECK_STATUS_RET(env->Object_CallMethodByName_Void(
        aniObject, "create", nullptr, reinterpret_cast<ani_long>(nativeHandle.get())),
        "Failed to call create method to construct MediaAssetChangeRequestAni!");
    (void)nativeHandle.release();
    return ANI_OK;
}

ani_object MediaAssetChangeRequestAni::Wrap(ani_env *env, std::unique_ptr<MediaAssetChangeRequestAni> &changeRequest)
{
    CHECK_COND_RET(env != nullptr, nullptr, "env is nullptr");
    static const char *className = PAH_ANI_CLASS_MEDIA_ASSET_CHANGE_REQUEST.c_str();
    ani_class cls;
    if (ANI_OK != env->FindClass(className, &cls)) {
        ANI_ERR_LOG("Failed to find class: %{public}s", className);
        return nullptr;
    }

    ani_method ctor;
    if (ANI_OK != env->Class_FindMethod(cls, "create", nullptr, &ctor)) {
        ANI_ERR_LOG("Failed to find method: %{public}s", "create");
        return nullptr;
    }

    // wrap nativeHandle to aniObject
    ani_object aniObject;
    if (ANI_OK != env->Object_New(cls, ctor, &aniObject, reinterpret_cast<ani_long>(changeRequest.get()))) {
        ANI_ERR_LOG("New MediaAssetChangeRequest Fail");
        return nullptr;
    }
    (void)changeRequest.release();
    return aniObject;
}

MediaAssetChangeRequestAni* MediaAssetChangeRequestAni::Unwrap(ani_env *env, ani_object aniObject)
{
    CHECK_COND_RET(env != nullptr, nullptr, "env is nullptr");
    ani_long context;
    if (ANI_OK != env->Object_GetFieldByName_Long(aniObject, "nativeHandle", &context)) {
        return nullptr;
    }
    return reinterpret_cast<MediaAssetChangeRequestAni*>(context);
}

MediaAssetChangeRequestAni::MediaAssetChangeRequestAni(FileAssetAni *fileAssetAni)
{
    if (fileAssetAni == nullptr) {
        ANI_ERR_LOG("fileAssetAni is nullptr");
        return;
    }
    auto fileAsset = fileAssetAni->GetFileAssetInstance();
    if (fileAsset == nullptr) {
        ANI_ERR_LOG("fileAsset is nullptr");
        return;
    }
    if (fileAsset->GetResultNapiType() != ResultNapiType::TYPE_PHOTOACCESS_HELPER ||
        (fileAsset->GetMediaType() != MEDIA_TYPE_IMAGE && fileAsset->GetMediaType() != MEDIA_TYPE_VIDEO)) {
        ANI_ERR_LOG("Unsupported type of fileAsset");
        return;
    }
    fileAsset_ = fileAsset;
    imageFileType_ = 0;
}

bool StrIsNumber(const string &str)
{
    if (str.empty()) {
        ANI_ERR_LOG("StrIsNumber input is empty");
        return false;
    }

    for (char const &c : str) {
        if (isdigit(c) == 0) {
            return false;
        }
    }
    return true;
}

static void DeleteCache(const std::string &cacheFileName)
{
    if (cacheFileName.empty()) {
        return;
    }

    std::string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + cacheFileName;
    MediaFileUtils::UriAppendKeyValue(uri, API_VERSION, std::to_string(MEDIA_API_VERSION_V10));
    Uri deleteCacheUri(uri);
    DataShare::DataSharePredicates predicates;
    int32_t ret = UserFileClient::Delete(deleteCacheUri, predicates);
    if (ret < 0) {
        ANI_ERR_LOG("Failed to delete cache: %{private}s, error: %{public}d", cacheFileName.c_str(), ret);
    }
}

MediaAssetChangeRequestAni::~MediaAssetChangeRequestAni()
{
    DeleteCache(cacheFileName_);
    DeleteCache(cacheMovingPhotoVideoName_);
    // 兜底清理：解析完成后未走到 AddResourceExecute 即析构时，临时容器文件需在此释放
    DeleteTmpContainerFile();
}

static bool CheckMovingPhotoCreationArgs(std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    ANI_CHECK_RETURN_RET_LOG(context != nullptr, false, "Input context is nullptr");
    bool isValid = false;
    int32_t mediaType = context->valuesBucket.Get(CONST_MEDIA_DATA_DB_MEDIA_TYPE, isValid);
    if (!isValid) {
        ANI_ERR_LOG("Failed to get media type");
        return false;
    }

    if (mediaType != static_cast<int32_t>(MEDIA_TYPE_IMAGE)) {
        ANI_ERR_LOG("Failed to check media type (%{public}d) for moving photo", mediaType);
        return false;
    }

    std::string extension = context->valuesBucket.Get(CONST_ASSET_EXTENTION, isValid);
    if (isValid) {
        return MediaFileUtils::CheckMovingPhotoExtension(extension);
    }

    std::string displayName = context->valuesBucket.Get(CONST_MEDIA_DATA_DB_NAME, isValid);
    return isValid && MediaFileUtils::CheckMovingPhotoExtension(MediaFileUtils::GetExtensionFromPath(displayName));
}

static ani_status CheckCreateOption(std::unique_ptr<MediaAssetChangeRequestAniContext> &context, bool isSystemApi)
{
    ANI_CHECK_RETURN_RET_LOG(context != nullptr, ANI_INVALID_ARGS, "context is null");
    bool isValid = false;
    int32_t subtype = context->valuesBucket.Get(PhotoColumn::PHOTO_SUBTYPE, isValid);
    if (isValid) {
        if (subtype < static_cast<int32_t>(PhotoSubType::DEFAULT) ||
            subtype >= static_cast<int32_t>(PhotoSubType::SUBTYPE_END)) {
            ANI_ERR_LOG("Failed to check subtype: %{public}d", subtype);
            return ANI_INVALID_ARGS;
        }

        // check media type and extension for moving photo
        if (subtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) &&
            !CheckMovingPhotoCreationArgs(context)) {
            ANI_ERR_LOG("Failed to check creation args for moving photo");
            return ANI_INVALID_ARGS;
        }

        // check subtype for public api
        if (!isSystemApi && subtype != static_cast<int32_t>(PhotoSubType::DEFAULT) &&
            subtype != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
            ANI_ERR_LOG("Failed to check subtype: %{public}d", subtype);
            return ANI_INVALID_ARGS;
        }
    }

    std::string cameraShotKey = context->valuesBucket.Get(PhotoColumn::CAMERA_SHOT_KEY, isValid);
    if (isValid) {
        if (cameraShotKey.size() < CAMERA_SHOT_KEY_SIZE) {
            ANI_ERR_LOG("cameraShotKey is not null but is less than CAMERA_SHOT_KEY_SIZE");
            return ANI_INVALID_ARGS;
        }
        if (subtype == static_cast<int32_t>(PhotoSubType::SCREENSHOT)) {
            ANI_ERR_LOG("cameraShotKey is not null with subtype is SCREENSHOT");
            return ANI_INVALID_ARGS;
        } else {
            context->valuesBucket.Put(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(PhotoSubType::CAMERA));
        }
    }
    return ANI_OK;
}

static ani_status ParseAssetCreateOptions(std::unique_ptr<MediaAssetChangeRequestAniContext> &context,
    const std::unordered_map<std::string, std::variant<int32_t, bool, std::string>> &optionsMap,
    const std::map<std::string, std::string> &createOptionsMap, bool isSystemApi)
{
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is nullptr");
    for (const auto& [key, column] : createOptionsMap) {
        auto iter = optionsMap.find(key);
        if (iter == optionsMap.end()) {
            ANI_WARN_LOG("key %{public}s not found in optionsMap", key.c_str());
            continue;
        }
        auto value = iter->second;
        if (std::holds_alternative<int32_t>(value)) {
            context->valuesBucket.Put(column, std::get<int32_t>(value));
        } else if (std::holds_alternative<bool>(value)) {
            context->valuesBucket.Put(column, std::get<bool>(value));
        } else if (std::holds_alternative<std::string>(value)) {
            context->valuesBucket.Put(column, std::get<std::string>(value));
        } else {
            ANI_ERR_LOG("value type of key: %{public}s not supported", key.c_str());
            continue;
        }
    }
    return CheckCreateOption(context, isSystemApi);
}

static ResourceType GetResourceType(int32_t value)
{
    ResourceType result = ResourceType::INVALID_RESOURCE;
    switch (value) {
        case static_cast<int32_t>(ResourceType::IMAGE_RESOURCE):
        case static_cast<int32_t>(ResourceType::VIDEO_RESOURCE):
        case static_cast<int32_t>(ResourceType::PHOTO_PROXY):
        case static_cast<int32_t>(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE):
            result = static_cast<ResourceType>(value);

            break;
        default:
            break;
    }
    return result;
}

static bool CheckWriteOperation(ani_env *env, MediaAssetChangeRequestAni *changeRequest,
    ResourceType resourceType = ResourceType::INVALID_RESOURCE)
{
    if (changeRequest == nullptr) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "changeRequest is null");
        return false;
    }

    if (changeRequest->IsMovingPhoto()) {
        if (!changeRequest->CheckMovingPhotoResource(resourceType)) {
            AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Failed to check resource to add for moving photo");
            return false;
        }
        return true;
    }

    if (changeRequest->Contains(AssetChangeOperation::CREATE_FROM_URI) ||
        changeRequest->Contains(AssetChangeOperation::GET_WRITE_CACHE_HANDLER) ||
        changeRequest->Contains(AssetChangeOperation::ADD_RESOURCE)) {
        AniError::ThrowError(env, JS_E_OPERATION_NOT_SUPPORT,
            "The previous asset creation/modification request has not been applied");
        return false;
    }
    return true;
}

static bool HasWritePermission()
{
    Security::AccessToken::AccessTokenID tokenCaller = IPCSkeleton::GetSelfTokenID();
    int result = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenCaller, PERM_WRITE_IMAGEVIDEO);
    return result == Security::AccessToken::PermissionState::PERMISSION_GRANTED;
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

bool MediaAssetChangeRequestAni::CheckEffectModeWriteOperation()
{
    if (fileAsset_ == nullptr) {
        ANI_ERR_LOG("fileAsset is nullptr");
        return false;
    }

    if (fileAsset_->GetTimePending() != 0) {
        ANI_ERR_LOG("Failed to check pending of fileAsset: %{public}" PRId64, fileAsset_->GetTimePending());
        return false;
    }

    MovingPhotoEffectMode effectMode = static_cast<MovingPhotoEffectMode>(fileAsset_->GetMovingPhotoEffectMode());
    auto iter = EFFECT_MODE_RESOURCE_CHECK.find(effectMode);
    if (iter == EFFECT_MODE_RESOURCE_CHECK.end()) {
        ANI_ERR_LOG("Failed to check effect mode: %{public}d", static_cast<int32_t>(effectMode));
        return false;
    }

    bool isImageExist = ContainsResource(ResourceType::IMAGE_RESOURCE);
    bool isVideoExist = ContainsResource(ResourceType::VIDEO_RESOURCE);
    if (iter->second.at(ResourceType::IMAGE_RESOURCE) && !isImageExist) {
        ANI_ERR_LOG("Failed to check image resource for effect mode: %{public}d", static_cast<int32_t>(effectMode));
        return false;
    }
    if (iter->second.at(ResourceType::VIDEO_RESOURCE) && !isVideoExist) {
        ANI_ERR_LOG("Failed to check video resource for effect mode: %{public}d", static_cast<int32_t>(effectMode));
        return false;
    }
    return true;
}

bool MediaAssetChangeRequestAni::CheckMovingPhotoWriteOperation()
{
    if (Contains(AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE)) {
        return CheckEffectModeWriteOperation();
    }

    bool containsAddResource = Contains(AssetChangeOperation::ADD_RESOURCE);
    if (!containsAddResource) {
        return true;
    }

    bool isCreation = Contains(AssetChangeOperation::CREATE_FROM_SCRATCH);
    if (!isCreation) {
        return true;
    }

    int addResourceTimes =
        std::count(assetChangeOperations_.begin(), assetChangeOperations_.end(), AssetChangeOperation::ADD_RESOURCE);
    bool isImageExist = ContainsResource(ResourceType::IMAGE_RESOURCE);
    bool isVideoExist = ContainsResource(ResourceType::VIDEO_RESOURCE);
    // The single-file resource expands into image and video resources internally
    if (ContainsResource(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE)) {
        return addResourceTimes == 1 && isImageExist && isVideoExist;
    }
    return addResourceTimes == 2 && isImageExist && isVideoExist; // must add resource 2 times with image and video
}

bool MediaAssetChangeRequestAni::CheckChangeOperations(ani_env *env,
    std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    if (assetChangeOperations_.empty()) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "None request to apply");
        return false;
    }

    bool isCreateFromScratch = Contains(AssetChangeOperation::CREATE_FROM_SCRATCH);
    bool isCreateFromUri = Contains(AssetChangeOperation::CREATE_FROM_URI);
    bool containsEdit = Contains(AssetChangeOperation::SET_EDIT_DATA) ||
        Contains(AssetChangeOperation::SET_CAMERA_EDIT_DATA);
    bool containsGetHandler = Contains(AssetChangeOperation::GET_WRITE_CACHE_HANDLER);
    bool containsAddResource = Contains(AssetChangeOperation::ADD_RESOURCE);
    bool isSaveCameraPhoto = Contains(AssetChangeOperation::SAVE_CAMERA_PHOTO);
    context->isCameraEditData = Contains(AssetChangeOperation::SET_CAMERA_EDIT_DATA);
    if ((isCreateFromScratch || containsEdit) && !containsGetHandler && !containsAddResource && !isSaveCameraPhoto) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Cannot create or edit asset without data to write");
        return false;
    }

    if (containsEdit && (isCreateFromScratch || isCreateFromUri)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Cannot create together with edit");
        return false;
    }

    auto fileAsset = GetFileAssetInstance();
    if (fileAsset == nullptr) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "fileAsset is null");
        return false;
    }

    AssetChangeOperation firstOperation = assetChangeOperations_.front();
    if (fileAsset->GetId() <= 0 && firstOperation != AssetChangeOperation::CREATE_FROM_SCRATCH &&
        firstOperation != AssetChangeOperation::CREATE_FROM_URI) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Invalid asset change request");
        return false;
    }

    bool isMovingPhoto = IsMovingPhoto();
    if (isMovingPhoto && !CheckMovingPhotoWriteOperation()) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Invalid write operation for moving photo");
        return false;
    }
    return true;
}

std::shared_ptr<FileAsset> MediaAssetChangeRequestAni::GetFileAssetInstance() const
{
    return fileAsset_;
}

sptr<PhotoProxy> MediaAssetChangeRequestAni::GetPhotoProxyObj()
{
    return photoProxy_;
}

void MediaAssetChangeRequestAni::ReleasePhotoProxyObj()
{
    if (photoProxy_ == nullptr) {
        return;
    }
    photoProxy_->Release();
    photoProxy_ = nullptr;
}

uint32_t MediaAssetChangeRequestAni::FetchAddCacheFileId()
{
    uint32_t id = cacheFileId_.fetch_add(1);
    return id;
}

void MediaAssetChangeRequestAni::SetCacheFileName(string &fileName)
{
    cacheFileName_ = fileName;
}

void MediaAssetChangeRequestAni::SetCacheMovingPhotoVideoName(string &fileName)
{
    cacheMovingPhotoVideoName_ = fileName;
}

string MediaAssetChangeRequestAni::GetFileRealPath() const
{
    return realPath_;
}
AddResourceMode MediaAssetChangeRequestAni::GetAddResourceMode() const
{
    return addResourceMode_;
}

void* MediaAssetChangeRequestAni::GetDataBuffer() const
{
    return dataBuffer_;
}

size_t MediaAssetChangeRequestAni::GetDataBufferSize() const
{
    return dataBufferSize_;
}

string MediaAssetChangeRequestAni::GetMovingPhotoVideoPath() const
{
    return movingPhotoVideoRealPath_;
}

AddResourceMode MediaAssetChangeRequestAni::GetMovingPhotoVideoMode() const
{
    return movingPhotoVideoResourceMode_;
}

void* MediaAssetChangeRequestAni::GetMovingPhotoVideoBuffer() const
{
    return movingPhotoVideoDataBuffer_;
}

size_t MediaAssetChangeRequestAni::GetMovingPhotoVideoSize() const
{
    return movingPhotoVideoBufferSize_;
}

void MediaAssetChangeRequestAni::SetImageFileType(int32_t imageFileType)
{
    imageFileType_ = imageFileType;
}

int32_t MediaAssetChangeRequestAni::GetImageFileType()
{
    return imageFileType_;
}

void MediaAssetChangeRequestAni::RecordChangeOperation(AssetChangeOperation changeOperation)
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

bool MediaAssetChangeRequestAni::Contains(AssetChangeOperation changeOperation) const
{
    return std::find(assetChangeOperations_.begin(), assetChangeOperations_.end(), changeOperation) !=
        assetChangeOperations_.end();
}

bool MediaAssetChangeRequestAni::ContainsResource(ResourceType resourceType) const
{
    return std::find(addResourceTypes_.begin(), addResourceTypes_.end(), resourceType) != addResourceTypes_.end();
}

bool MediaAssetChangeRequestAni::IsMovingPhoto() const
{
    return fileAsset_ != nullptr &&
        (fileAsset_->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
        (fileAsset_->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::DEFAULT) &&
        fileAsset_->GetMovingPhotoEffectMode() == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)));
}

bool MediaAssetChangeRequestAni::CheckMovingPhotoResource(ResourceType resourceType) const
{
    if (resourceType == ResourceType::INVALID_RESOURCE) {
        ANI_ERR_LOG("Invalid resource type");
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
        ANI_ERR_LOG("The single-file moving photo resource has already been added");
        return false;
    }
    bool isResourceTypeVaild = !ContainsResource(resourceType);
    return isResourceTypeVaild && addResourceTimes <= 1; // currently, add resource no more than once
}

static bool ParseArgsCreateAssetSystem(ani_env *env, ani_string displayName,
    ani_object photoCreateOptions, std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    ANI_CHECK_RETURN_RET_LOG(env != nullptr, ANI_ERROR, "env is null");
    ANI_CHECK_RETURN_RET_LOG(context != nullptr, ANI_ERROR, "context is null");
    std::string displayNameStr;
    CHECK_COND_WITH_RET_MESSAGE(env,
        MediaLibraryAniUtils::GetParamStringPathMax(env, displayName, displayNameStr) == ANI_OK, false,
        "Failed to get displayName");
    CHECK_COND_WITH_RET_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayNameStr) == E_OK, false,
        "Failed to check displayName");
    MediaType mediaType = MediaFileUtils::GetMediaType(displayNameStr);
    CHECK_COND_WITH_RET_MESSAGE(env, mediaType == MEDIA_TYPE_IMAGE || mediaType == MEDIA_TYPE_VIDEO, false,
        "Invalid file type");
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_NAME, displayNameStr);
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_MEDIA_TYPE, static_cast<int32_t>(mediaType));

    // Parse options if exists.
    ani_boolean isUndefined;
    env->Reference_IsUndefined(photoCreateOptions, &isUndefined);
    if (!isUndefined) {
        auto optionsMap = MediaLibraryAniUtils::GetPhotoCreateOptions(env, photoCreateOptions);
        CHECK_COND_WITH_RET_MESSAGE(env,
            ParseAssetCreateOptions(context, optionsMap, PHOTO_CREATE_OPTIONS_PARAM, true) == ANI_OK, false,
            "Parse PhotoCreateOptions failed");
    }
    return true;
}

static bool ParseArgsCreateAssetCommon(ani_env *env, ani_enum_item photoType, ani_string extension,
    ani_object createOptions, std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    ANI_CHECK_RETURN_RET_LOG(env != nullptr, ANI_ERROR, "env is null");
    ANI_CHECK_RETURN_RET_LOG(context != nullptr, ANI_ERROR, "context is null");
    // Parse photoType.
    MediaType mediaType;
    int32_t mediaTypeInt;
    CHECK_COND_WITH_RET_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env, photoType, mediaTypeInt) == ANI_OK,
        false, "Failed to get photoType");
    mediaType = static_cast<MediaType>(mediaTypeInt);
    CHECK_COND_WITH_RET_MESSAGE(env, mediaType == MEDIA_TYPE_IMAGE || mediaType == MEDIA_TYPE_VIDEO, false,
        "Invalid photoType");

    // Parse extension.
    std::string extensionStr;
    CHECK_COND_WITH_RET_MESSAGE(env,
        MediaLibraryAniUtils::GetParamStringPathMax(env, extension, extensionStr) == ANI_OK, false,
        "Failed to get extension");
    CHECK_COND_WITH_RET_MESSAGE(env, mediaType == MediaFileUtils::GetMediaTypeFromExtension(extensionStr), false,
        "Failed to check extension");
    context->valuesBucket.Put(CONST_ASSET_EXTENTION, extensionStr);
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_MEDIA_TYPE, static_cast<int32_t>(mediaType));

    // Parse options if exists.
    ani_boolean isUndefined;
    env->Reference_IsUndefined(createOptions, &isUndefined);
    if (!isUndefined) {
        auto optionsMap = MediaLibraryAniUtils::GetCreateOptions(env, createOptions);
        CHECK_COND_WITH_RET_MESSAGE(env,
            ParseAssetCreateOptions(context, optionsMap, CREATE_OPTIONS_PARAM, false) == ANI_OK, false,
            "Parse PhotoCreateOptions failed");
    }

    bool isValid = false;
    std::string title = context->valuesBucket.Get(PhotoColumn::MEDIA_TITLE, isValid);
    if (!isValid) {
        title = mediaType == MEDIA_TYPE_IMAGE ? DEFAULT_TITLE_IMG_PREFIX : DEFAULT_TITLE_VIDEO_PREFIX;
        title += MediaFileUtils::StrCreateTime(DEFAULT_TITLE_TIME_FORMAT, MediaFileUtils::UTCTimeSeconds());
        context->valuesBucket.Put(PhotoColumn::MEDIA_TITLE, title);
    }

    std::string displayName = title + "." + extensionStr;
    CHECK_COND_WITH_RET_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName) == E_OK, false,
        "Failed to check displayName");
    context->valuesBucket.Put(CONST_MEDIA_DATA_DB_NAME, displayName);
    return true;
}

ani_object MediaAssetChangeRequestAni::CreateAssetRequestInner(
    ani_env *env, std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    ANI_CHECK_RETURN_RET_LOG(context != nullptr, nullptr, "context is null");
    bool isValid = false;
    std::string displayName = context->valuesBucket.Get(CONST_MEDIA_DATA_DB_NAME, isValid);
    int32_t subtype = context->valuesBucket.Get(PhotoColumn::PHOTO_SUBTYPE, isValid); // default is 0
    auto emptyFileAsset = std::make_unique<FileAsset>();
    ANI_CHECK_RETURN_RET_LOG(emptyFileAsset != nullptr, nullptr, "emptyFileAsset is null");
    emptyFileAsset->SetDisplayName(displayName);
    emptyFileAsset->SetTitle(MediaFileUtils::GetTitleFromDisplayName(displayName));
    emptyFileAsset->SetMediaType(MediaFileUtils::GetMediaType(displayName));
    emptyFileAsset->SetPhotoSubType(subtype);
    emptyFileAsset->SetTimePending(CREATE_ASSET_REQUEST_PENDING);
    emptyFileAsset->SetResultNapiType(ResultNapiType::TYPE_PHOTOACCESS_HELPER);
    emptyFileAsset->SetUserId(context->userId_);
    FileAssetAni* fileAssetAni = FileAssetAni::CreateFileAsset(env, emptyFileAsset);
    CHECK_COND_WITH_RET_MESSAGE(env, fileAssetAni != nullptr, nullptr, "Failed to create file asset");

    auto changeRequest = std::make_unique<MediaAssetChangeRequestAni>(fileAssetAni);
    ANI_CHECK_RETURN_RET_LOG(changeRequest != nullptr, nullptr, "changeRequest is null");
    changeRequest->creationValuesBucket_ = std::move(context->valuesBucket);
    changeRequest->RecordChangeOperation(AssetChangeOperation::CREATE_FROM_SCRATCH);
    return Wrap(env, changeRequest);
}

ani_object MediaAssetChangeRequestAni::CreateAssetRequestByPhotoCreateOptions(ani_env *env,
    [[maybe_unused]] ani_class clazz, ani_object context, ani_string displayName, ani_object photoCreateOptions)
{
    CHECK_COND(env, MediaAssetChangeRequestAni::InitUserFileClient(env, context), JS_INNER_FAIL);
    CHECK_COND_WITH_RET_MESSAGE(env, MediaLibraryAniUtils::IsSystemApp(), nullptr,
        "This interface can be called only by system apps");
    auto aniContext = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_RET_MESSAGE(env, ParseArgsCreateAssetSystem(
        env, displayName, photoCreateOptions, aniContext), nullptr, "Failed to parse create options");
    return CreateAssetRequestInner(env, aniContext);
}

ani_object MediaAssetChangeRequestAni::CreateAssetRequestByCreateOptions(ani_env *env,
    [[maybe_unused]] ani_class clazz, ani_object context, ani_enum_item photoType, ani_string extension,
    ani_object createOptions)
{
    CHECK_COND(env, MediaAssetChangeRequestAni::InitUserFileClient(env, context), JS_INNER_FAIL);
    auto aniContext = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_RET_MESSAGE(env, ParseArgsCreateAssetCommon(
        env, photoType, extension, createOptions, aniContext), nullptr, "Failed to parse create options");
    return CreateAssetRequestInner(env, aniContext);
}

static ani_object ParseFileUri(ani_env *env, ani_object fileUriAni, MediaType mediaType,
    std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    ANI_CHECK_RETURN_RET_LOG(context != nullptr, nullptr, "context is null");
    std::string fileUriStr;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetParamStringPathMax(env, fileUriAni, fileUriStr) == ANI_OK,
        "Failed to get fileUri");
    OHOS::AppFileService::ModuleFileUri::FileUri fileUri(fileUriStr);
    std::string path = fileUri.GetRealPath();
    CHECK_COND(env, OHOS::PathToRealPath(path, context->realPath), JS_ERR_NO_SUCH_FILE);

    CHECK_COND_WITH_MESSAGE(env, mediaType == MediaFileUtils::GetMediaType(context->realPath), "Invalid file type");
    return reinterpret_cast<ani_object>(true);
}

// PRIVATE_MOVING_PHOTO_RESOURCE 专用的 URI 解析：参数形态与 URI 解析失败统一按参数错误(401)返回。
static ani_object ParseSingleFileUri(ani_env *env, ani_object fileUriAni,
    std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    ANI_CHECK_RETURN_RET_LOG(context != nullptr, nullptr, "context is null");
    std::string fileUriStr;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetParamStringPathMax(env, fileUriAni, fileUriStr) == ANI_OK,
        "Failed to get fileUri");
    OHOS::AppFileService::ModuleFileUri::FileUri fileUri(fileUriStr);
    std::string path = fileUri.GetRealPath();
    CHECK_COND_WITH_MESSAGE(env, OHOS::PathToRealPath(path, context->realPath),
        "The file corresponding to the URI is not in the app sandbox");

    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::GetMediaType(context->realPath) == MediaType::MEDIA_TYPE_IMAGE,
        "Invalid file type");
    return reinterpret_cast<ani_object>(true);
}

static ani_object ParseArgsCreateAssetFromFileUri(ani_env *env, ani_object context, ani_object fileUriAni,
    MediaType mediaType, std::unique_ptr<MediaAssetChangeRequestAniContext> &aniContext)
{
    CHECK_COND(env, MediaAssetChangeRequestAni::InitUserFileClient(env, context), JS_INNER_FAIL);
    return ParseFileUri(env, fileUriAni, mediaType, aniContext);
}

ani_object MediaAssetChangeRequestAni::CreateAssetRequestFromRealPath(ani_env *env, const std::string &realPath)
{
    std::string displayName = MediaFileUtils::GetFileName(realPath);
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName, true) == E_OK, "Invalid fileName");
    std::string title = MediaFileUtils::GetTitleFromDisplayName(displayName);
    MediaType mediaType = MediaFileUtils::GetMediaType(displayName);
    auto emptyFileAsset = std::make_unique<FileAsset>();
    ANI_CHECK_RETURN_RET_LOG(emptyFileAsset != nullptr, nullptr, "emptyFileAsset is null");
    emptyFileAsset->SetDisplayName(displayName);
    emptyFileAsset->SetTitle(title);
    emptyFileAsset->SetMediaType(mediaType);
    emptyFileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::DEFAULT));
    emptyFileAsset->SetTimePending(CREATE_ASSET_REQUEST_PENDING);
    emptyFileAsset->SetResultNapiType(ResultNapiType::TYPE_PHOTOACCESS_HELPER);
    FileAssetAni* fileAssetAni = FileAssetAni::CreateFileAsset(env, emptyFileAsset);
    ANI_CHECK_RETURN_RET_LOG(fileAssetAni != nullptr, nullptr, "context is null");
    auto changeRequest = std::make_unique<MediaAssetChangeRequestAni>(fileAssetAni);
    ANI_CHECK_RETURN_RET_LOG(changeRequest != nullptr, nullptr, "changeRequest is null");
    changeRequest->realPath_ = realPath;
    changeRequest->creationValuesBucket_.Put(CONST_MEDIA_DATA_DB_NAME, displayName);
    changeRequest->creationValuesBucket_.Put(CONST_ASSET_EXTENTION, MediaFileUtils::GetExtensionFromPath(displayName));
    changeRequest->creationValuesBucket_.Put(CONST_MEDIA_DATA_DB_MEDIA_TYPE, static_cast<int32_t>(mediaType));
    changeRequest->creationValuesBucket_.Put(PhotoColumn::MEDIA_TITLE, title);
    changeRequest->RecordChangeOperation(AssetChangeOperation::CREATE_FROM_URI);
    return Wrap(env, changeRequest);
}

ani_object MediaAssetChangeRequestAni::CreateImageAssetRequest(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_string fileUri)
{
    auto aniContext = std::make_unique<MediaAssetChangeRequestAniContext>();
    ANI_CHECK_RETURN_RET_LOG(aniContext != nullptr, nullptr, "aniContext is null");
    CHECK_COND_WITH_MESSAGE(env, ParseArgsCreateAssetFromFileUri(env,
        context, fileUri, MediaType::MEDIA_TYPE_IMAGE, aniContext), "Failed to parse args");
    return CreateAssetRequestFromRealPath(env, aniContext->realPath);
}

ani_object MediaAssetChangeRequestAni::CreateVideoAssetRequest(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_string fileUri)
{
    auto aniContext = std::make_unique<MediaAssetChangeRequestAniContext>();
    ANI_CHECK_RETURN_RET_LOG(aniContext != nullptr, nullptr, "aniContext is null");
    CHECK_COND_WITH_MESSAGE(env, ParseArgsCreateAssetFromFileUri(env,
        context, fileUri, MediaType::MEDIA_TYPE_VIDEO, aniContext), "Failed to parse args");
    return CreateAssetRequestFromRealPath(env, aniContext->realPath);
}

ani_object MediaAssetChangeRequestAni::GetAsset(ani_env *env, ani_object aniObject)
{
    ANI_CHECK_RETURN_RET_LOG(env != nullptr, nullptr, "env is null");
    auto aniContext = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    if (fileAsset->GetId() > 0) {
        auto fileAssetAni = FileAssetAni::CreatePhotoAsset(env, fileAsset);
        if (fileAssetAni == nullptr) {
            ANI_DEBUG_LOG("fileAssetAni is nullptr");
            return nullptr;
        }
        FileAssetAniMethod fileAssetAniMethod;
        if (ANI_OK != FileAssetAni::InitFileAssetAniMethod(env, fileAsset->GetResultNapiType(), fileAssetAniMethod)) {
            ANI_ERR_LOG("InitFileAssetAniMethod failed");
            return nullptr;
        }
        return FileAssetAni::Wrap(env, fileAssetAni, fileAssetAniMethod);
    }
    ani_ref nullValue;
    env->GetNull(&nullValue);
    return static_cast<ani_object>(nullValue);
}

static bool initDeleteRequest(ani_env *env, MediaAssetChangeRequestAniContext &context,
    OHOS::AAFwk::Want &request, shared_ptr<DeleteCallback> &callback)
{
    request.SetElementName(DELETE_UI_PACKAGE_NAME, DELETE_UI_EXT_ABILITY_NAME);
    request.SetParam(DELETE_UI_EXTENSION_TYPE, DELETE_UI_REQUEST_TYPE);

    CHECK_COND_RET(!context.appName.empty(), false, "Failed to check appName");
    request.SetParam(DELETE_UI_APPNAME, context.appName);

    request.SetParam(DELETE_UI_URIS, context.uris);
    CHECK_COND_RET(callback != nullptr, false, "callback is nullptr");
    callback->SetUris(context.uris);
    return true;
}

static void DeleteAssetsExecute(ani_env *env, std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    CHECK_IF_EQUAL(!context->uris.empty(), "uris is empty");
    MediaLibraryTracer tracer;
    tracer.Start("AniDeleteAssetsExecute");

    TrashPhotosReqBody reqBody;
    reqBody.uris = context->uris;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::PAH_SYS_TRASH_PHOTOS);
    int32_t changedRows = IPC::UserDefineIPCClient().SetUserId(context->userId_).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context->SaveError(changedRows);
        ANI_ERR_LOG("Failed to delete assets, err: %{public}d", changedRows);
    }
}

static ani_status ParseArgsDeleteAssets(ani_env *env, ani_object assets, std::vector<std::string> &uris)
{
    ANI_CHECK_RETURN_RET_LOG(env != nullptr, ANI_ERROR, "env is null");
    CHECK_COND_RET(MediaLibraryAniUtils::IsUndefined(env, assets) != ANI_TRUE, ANI_ERROR, "invalid property.");
    CHECK_COND_RET(MediaLibraryAniUtils::IsArray(env, assets) == ANI_TRUE, ANI_ERROR, "invalid parameter.");
    ani_int length;
    CHECK_STATUS_RET(env->Object_GetPropertyByName_Int(assets, "length", &length),
        "Call method <get>length failed.");
    if (length <= 0) {
        return ANI_ERROR;
    }
    ani_ref value {};
    ani_int index = 0;
    CHECK_STATUS_RET(env->Object_CallMethodByName_Ref(assets, "$_get", "i:Y", &value, index),
        "Failed to get reference.");

    ani_class stringClass;
    CHECK_STATUS_RET(env->FindClass("std.core.String", &stringClass), "Failed to find string class.");
    ani_class photoAssetClass;
    CHECK_STATUS_RET(env->FindClass(PAH_ANI_CLASS_PHOTO_ASSET.c_str(), &photoAssetClass),
        "Failed to find photoAsset class.");

    ani_boolean isString;
    env->Object_InstanceOf(static_cast<ani_object>(value), stringClass, &isString);
    if (isString) {
        return MediaLibraryAniUtils::GetStringArray(env, assets, uris);
    }

    ani_boolean isPhotoAsset;
    env->Object_InstanceOf(static_cast<ani_object>(value), photoAssetClass, &isPhotoAsset);
    if (isPhotoAsset) {
        return MediaLibraryAniUtils::GetUriArrayFromAssets(env, assets, uris);
    }

    AniError::ThrowError(env, JS_INNER_FAIL, "Failed to parse args");
    return ANI_ERROR;
}

static void DeleteAssetsComplete(ani_env *env, std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    ani_object errorObj {};
    if (context->error != ERR_DEFAULT) {
        context->HandleError(env, errorObj);
    }
    context.reset();
}

static bool HasSharedAssetInDeleteUris(const std::vector<std::string>& uris)
{
    vector<string> fileIds;
    for (const auto& uri : uris) {
        string fileId = MediaFileUtils::GetIdFromUri(uri);
        if (!fileId.empty()) {
            fileIds.push_back(fileId);
        }
    }
    if (fileIds.empty()) {
        return false;
    }

    return !fileIds.empty() && MediaLibraryAniUtils::HasSharedAlbumAsset(fileIds);
}

bool PrepareAssetDeletion(ani_env *env, const std::vector<std::string>& uris,
    MediaAssetChangeRequestAniContext& context)
{
    int32_t expectedUserId = -1;
    bool hasExpectedUserId = false;
    for (const auto& uri : uris) {
        if (uri.compare(0, PhotoColumn::PHOTO_URI_PREFIX.size(), PhotoColumn::PHOTO_URI_PREFIX) != 0) {
            ANI_INFO_LOG("uri error");
            return false;
        }
        std::string userId = MediaLibraryAniUtils::GetUserIdFromUri(uri);
        int32_t userIdInt = -1;
        auto [ptr, ec] = std::from_chars(userId.data(), userId.data() + userId.size(), userIdInt);
        if (ec != std::errc{} || ptr != userId.data() + userId.size()) {
            userIdInt = -1;
        }
        if (!hasExpectedUserId) {
            expectedUserId = userIdInt;
            hasExpectedUserId = true;
        } else if (userIdInt != expectedUserId) {
            ANI_ERR_LOG("uri userId is inconsistent, expected: %{private}d, actual: %{private}d",
                expectedUserId, userIdInt);
            AniError::ThrowError(env, JS_E_URI, "The userId of the uri is inconsistent");
            return false;
        }
    }
    context.userId_ = expectedUserId;

    ANI_INFO_LOG("DeleteAssetsExecute size:%{public}zu", uris.size());
    context.predicates.In(PhotoColumn::MEDIA_ID, uris);
    context.valuesBucket.Put(PhotoColumn::MEDIA_DATE_TRASHED, MediaFileUtils::UTCTimeSeconds());
    context.uris.assign(uris.begin(), uris.end());
    return true;
}

static bool CheckSharedAssetForDelete(ani_env *env, const std::vector<std::string>& uris)
{
    if (!HasSharedAssetInDeleteUris(uris)) {
        return true;
    }
    AniError::ThrowError(env, JS_E_PARAM_INVALID, "This operation is not supported for assets in shared albums");
    return false;
}

static ani_object DeleteAssetsForSystemApp(ani_env *env,
    std::unique_ptr<MediaAssetChangeRequestAniContext> &aniContext)
{
    DeleteAssetsExecute(env, aniContext);
    DeleteAssetsComplete(env, aniContext);
    return ReturnAniUndefined(env);
}

static ani_object DeleteAssetsByModalUIExtension(ani_env *env, ani_object context,
    std::unique_ptr<MediaAssetChangeRequestAniContext> &aniContext)
{
#ifdef HAS_ACE_ENGINE_PART
    // Deletion control by ui extension
    if (!HasWritePermission()) {
        AniError::ThrowError(env, OHOS_PERMISSION_DENIED_CODE,
            "The app lacks permission to write image and video assets. (Permission: "
            + string(PERM_WRITE_IMAGEVIDEO) + ")");
        return nullptr;
    }
    CHECK_COND(env, HasWritePermission(), OHOS_PERMISSION_DENIED_CODE);
    CHECK_COND_WITH_MESSAGE(
        env, aniContext->uris.size() <= MAX_DELETE_NUMBER, "No more than 300 assets can be deleted at one time");
    auto tmpContext = OHOS::AbilityRuntime::GetStageModeContext(env, context);
    CHECK_COND_WITH_MESSAGE(env, tmpContext != nullptr, "Failed to get stage mode context");
    auto abilityContext = OHOS::AbilityRuntime::Context::ConvertTo<OHOS::AbilityRuntime::AbilityContext>(tmpContext);
    CHECK_COND(env, abilityContext != nullptr, JS_INNER_FAIL);
    auto abilityInfo = abilityContext->GetAbilityInfo();
    CHECK_COND(env, abilityInfo != nullptr && abilityContext->GetResourceManager() != nullptr, JS_INNER_FAIL);
    abilityContext->GetResourceManager()->GetStringById(abilityInfo->labelId, aniContext->appName);
    auto uiContent = abilityContext->GetUIContent();
    CHECK_COND(env, uiContent != nullptr, JS_INNER_FAIL);

    auto callback = std::make_shared<DeleteCallback>(env, uiContent);
    CHECK_COND(env, callback != nullptr, JS_INNER_FAIL);
    OHOS::Ace::ModalUIExtensionCallbacks extensionCallback = {
        ([callback](auto arg) { callback->OnRelease(arg); }),
        ([callback](auto arg1, auto arg2) { callback->OnResult(arg1, arg2); }),
        ([callback](auto arg) { callback->OnReceive(arg); }),
        ([callback](auto arg1, auto arg2, auto arg3) { callback->OnError(arg1, arg2, arg3); }),
    };
    OHOS::Ace::ModalUIExtensionConfig config;
    config.isProhibitBack = true;
    OHOS::AAFwk::Want request;
    CHECK_COND(env, initDeleteRequest(env, *aniContext, request, callback), JS_INNER_FAIL);

    int32_t sessionId = uiContent->CreateModalUIExtension(request, extensionCallback, config);
    CHECK_COND(env, sessionId != 0, JS_INNER_FAIL);
    callback->SetSessionId(sessionId);
    return ReturnAniUndefined(env);
#else
    AniError::ThrowError(env, JS_INNER_FAIL, "ace_engine is not support");
    return nullptr;
#endif
}

ani_object MediaAssetChangeRequestAni::DeleteAssets(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object assets)
{
    ANI_CHECK_RETURN_RET_LOG(env != nullptr, nullptr, "env is null");
    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    ANI_CHECK_RETURN_RET_LOG(aniContext != nullptr, nullptr, "aniContext is null");
    std::vector<std::string> uris;
    CHECK_COND(env, MediaAssetChangeRequestAni::InitUserFileClient(env, context), JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, ParseArgsDeleteAssets(env, assets, uris) == ANI_OK, "Failed to parse args");
    CHECK_COND_WITH_MESSAGE(env, !uris.empty(), "Failed to check empty array");
    if (!CheckSharedAssetForDelete(env, uris)) {
        return nullptr;
    }
    if (!PrepareAssetDeletion(env, uris, *aniContext)) {
        return nullptr;
    }

    if (MediaLibraryAniUtils::IsSystemApp()) {
        return DeleteAssetsForSystemApp(env, aniContext);
    }
    return DeleteAssetsByModalUIExtension(env, context, aniContext);
}

ani_object MediaAssetChangeRequestAni::SetEditData(ani_env *env, ani_object aniObject, ani_object editData)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    ANI_CHECK_RETURN_RET_LOG(changeRequest != nullptr, nullptr, "changeRequest is null");
    MediaAssetEditDataAni* editDataAni = MediaAssetEditDataAni::Unwrap(env, editData);
    CHECK_COND_WITH_MESSAGE(env, editDataAni != nullptr, "Failed to get MediaAssetChangeRequestAni object");

    shared_ptr<MediaAssetEditData> editDataInner = editDataAni->GetMediaAssetEditData();
    CHECK_COND_WITH_MESSAGE(env, editDataInner != nullptr, "editData is null");
    CHECK_COND_WITH_MESSAGE(env, !editDataInner->GetCompatibleFormat().empty(), "Invalid compatibleFormat");
    CHECK_COND_WITH_MESSAGE(env, !editDataInner->GetFormatVersion().empty(), "Invalid formatVersion");
    CHECK_COND_WITH_MESSAGE(env, !editDataInner->GetData().empty(), "Invalid data");
    changeRequest->editData_ = editDataInner;
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_EDIT_DATA);
    if (changeRequest->Contains(AssetChangeOperation::SAVE_CAMERA_PHOTO) &&
        !changeRequest->Contains(AssetChangeOperation::ADD_FILTERS)) {
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_FILTERS);
    }
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetCameraEditData(ani_env *env, ani_object aniObject, ani_object editData)
{
    ANI_INFO_LOG("SetCameraEditData Start");
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_PARAMETER_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    ANI_CHECK_RETURN_RET_LOG(changeRequest != nullptr, nullptr, "changeRequest is null");
    MediaAssetEditDataAni* editDataAni = MediaAssetEditDataAni::Unwrap(env, editData);
    CHECK_PARAMETER_WITH_MESSAGE(env, editDataAni != nullptr, "Failed to get MediaAssetChangeRequestAni object");

    shared_ptr<MediaAssetEditData> editDataInner = editDataAni->GetMediaAssetEditData();
    CHECK_PARAMETER_WITH_MESSAGE(env, editDataInner != nullptr, "editData is null");
    CHECK_PARAMETER_WITH_MESSAGE(env, !editDataInner->GetCompatibleFormat().empty(), "Invalid compatibleFormat");
    CHECK_PARAMETER_WITH_MESSAGE(env, !editDataInner->GetFormatVersion().empty(), "Invalid formatVersion");
    CHECK_PARAMETER_WITH_MESSAGE(env, !editDataInner->GetData().empty(), "Invalid data");
    changeRequest->editData_ = editDataInner;
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_CAMERA_EDIT_DATA);
    if (changeRequest->Contains(AssetChangeOperation::SAVE_CAMERA_PHOTO) &&
        !changeRequest->Contains(AssetChangeOperation::ADD_FILTERS)) {
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_FILTERS);
    }
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetEffectMode(ani_env *env, ani_object aniObject, ani_enum_item mode)
{
    ANI_CHECK_RETURN_RET_LOG(env != nullptr, nullptr, "env is null");
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    ANI_CHECK_RETURN_RET_LOG(aniContext != nullptr, nullptr, "aniContext is null");
    aniContext->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    int32_t effectMode = -1;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env, mode, effectMode) == ANI_OK,
        "Failed to get effect mode");
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckMovingPhotoEffectMode(effectMode), "Failed to check effect mode");

    auto changeRequest = aniContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);

    if (fileAsset->GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) &&
        (fileAsset->GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::DEFAULT) ||
        fileAsset->GetMovingPhotoEffectMode() != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY))) {
        AniError::ThrowError(env, JS_E_OPERATION_NOT_SUPPORT, "Operation not support: the asset is not moving photo");
        return nullptr;
    }
    if (fileAsset->GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::DEFAULT) &&
        effectMode != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        fileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    fileAsset->SetMovingPhotoEffectMode(effectMode);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE);
    return ReturnAniUndefined(env);
}

static bool CheckMovingPhotoVideo(void* dataBuffer, size_t size)
{
    MediaLibraryTracer tracer;
    tracer.Start("CheckMovingPhotoVideo");

    auto dataSource = make_shared<MediaDataSource>(dataBuffer, static_cast<int64_t>(size));
    auto avMetadataHelper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    if (avMetadataHelper == nullptr) {
        ANI_WARN_LOG("Failed to create AVMetadataHelper, ignore checking duration of moving photo video");
        return true;
    }

    int32_t err = avMetadataHelper->SetSource(dataSource);
    if (err != E_OK) {
        ANI_ERR_LOG("SetSource failed for dataSource, err = %{public}d", err);
        return false;
    }

    unordered_map<int32_t, string> resultMap = avMetadataHelper->ResolveMetadata();
    if (resultMap.find(AV_KEY_DURATION) == resultMap.end()) {
        ANI_ERR_LOG("AV_KEY_DURATION does not exist");
        return false;
    }

    string durationStr = resultMap.at(AV_KEY_DURATION);
    int32_t duration = std::atoi(durationStr.c_str());
    if (!MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(duration)) {
        ANI_ERR_LOG("Failed to check duration of moving photo video: %{public}d ms", duration);
        return false;
    }
    return true;
}

ani_object MediaAssetChangeRequestAni::AddMovingPhotoVideoResourceByFileUri(ani_env *env, ani_object aniObject,
    ani_string fileUri)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddMovingPhotoVideoResource");

    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");

    CHECK_COND(env, ParseFileUri(env, fileUri, MediaType::MEDIA_TYPE_VIDEO, aniContext), OHOS_INVALID_PARAM_CODE);
    if (!MovingPhotoFileUtils::CheckMovingPhotoVideo(aniContext->realPath, false)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Failed to check video resource of moving photo");
        return nullptr;
    }
    int32_t duration = MovingPhotoFileUtils::GetMovingPhotoVideoDuration(aniContext->realPath);
    if (!MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(duration)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "Failed to check video resource of moving photo, moving photo video duration must be >0 and ≤10s");
        return nullptr;
    }
    changeRequest->movingPhotoVideoRealPath_ = aniContext->realPath;
    changeRequest->movingPhotoVideoResourceMode_ = AddResourceMode::FILE_URI;
    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::VIDEO_RESOURCE);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::AddMovingPhotoVideoResourceByArrayBuffer(ani_env *env, ani_object aniObject,
    ani_arraybuffer arrayBuffer)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddMovingPhotoVideoResource");

    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");

    void *buffer = nullptr;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetArrayBuffer(
        env, arrayBuffer, buffer, changeRequest->movingPhotoVideoBufferSize_) == ANI_OK, "Failed to get data buffer");
    changeRequest->movingPhotoVideoDataBuffer_ = buffer;
    CHECK_COND_WITH_MESSAGE(env, changeRequest->movingPhotoVideoBufferSize_ > 0,
        "Failed to check size of data buffer");
    if (!CheckMovingPhotoVideo(changeRequest->movingPhotoVideoDataBuffer_,
        changeRequest->movingPhotoVideoBufferSize_)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "Failed to check video resource of moving photo, moving photo video duration must be >0 and ≤10s");
        return nullptr;
    }
    changeRequest->movingPhotoVideoResourceMode_ = AddResourceMode::DATA_BUFFER;

    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::VIDEO_RESOURCE);
    return ReturnAniUndefined(env);
}

// 合一文件资源：解析 uri → 校验末尾整段 extraData → 落单文件状态与三类资源类型
ani_object MediaAssetChangeRequestAni::AddSingleFileResourceByFileUri(ani_env *env,
    MediaAssetChangeRequestAni *changeRequest, std::shared_ptr<FileAsset> fileAsset, ani_string fileUri)
{
    // 合一资源同时携带图片与视频，媒体类型只要求是图片资产；新建图片与已有动态照片均适用
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetMediaType() == MediaType::MEDIA_TYPE_IMAGE ||
        changeRequest->IsMovingPhoto(), "The resourceType does not match the media type of the asset");
    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    // 单文件分支的 URI 解析失败与其它参数错误统一按 401 返回
    CHECK_COND(env, ParseSingleFileUri(env, fileUri, aniContext), OHOS_INVALID_PARAM_CODE);
    // ParseSingleFileUri 已解析真实路径，这里统一复核路径合法性并归一化
    std::string normalizedPath;
    CHECK_COND_WITH_MESSAGE(env,
        SingleFileMovingPhotoUtils::NormalizeExistingFile(aniContext->realPath, normalizedPath) == E_OK,
        "The file corresponding to the URI is invalid");
    // 校验通过后再落状态，避免失败时残留半初始化的单文件标记
    if (!changeRequest->PrepareSingleFileExtraData(normalizedPath)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "The extra data of the single-file moving photo is invalid");
        return nullptr;
    }
    changeRequest->realPath_ = normalizedPath;
    changeRequest->addResourceMode_ = AddResourceMode::SINGLE_FILE_URI;
    changeRequest->SetIsSingleFileSource(true);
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
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::AddResourceByFileUri(ani_env *env, ani_object aniObject,
    ani_enum_item resourceTypeAni, ani_string fileUri)
{
    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::NOT_SHARED),
        "This operation is not supported for assets in shared albums");

    int32_t resourceType = static_cast<int32_t>(ResourceType::INVALID_RESOURCE);
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env, resourceTypeAni, resourceType) == ANI_OK,
        "Failed to get resourceType");
    CHECK_COND(env,
        CheckWriteOperation(env, changeRequest, GetResourceType(resourceType)), JS_E_OPERATION_NOT_SUPPORT);
    if (changeRequest->IsMovingPhoto() && resourceType == static_cast<int32_t>(ResourceType::VIDEO_RESOURCE)) {
        return AddMovingPhotoVideoResourceByFileUri(env, aniObject, fileUri);
    }
    if (resourceType == static_cast<int32_t>(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE)) {
        return AddSingleFileResourceByFileUri(env, changeRequest, fileAsset, fileUri);
    }
    CHECK_COND_WITH_MESSAGE(env, resourceType == static_cast<int32_t>(fileAsset->GetMediaType()),
        "Failed to check resourceType");

    CHECK_COND(env, ParseFileUri(env, fileUri, fileAsset->GetMediaType(), aniContext), OHOS_INVALID_PARAM_CODE);
    changeRequest->realPath_ = aniContext->realPath;
    changeRequest->addResourceMode_ = AddResourceMode::FILE_URI;
    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(GetResourceType(resourceType));
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::AddResourceByArrayBuffer(ani_env *env, ani_object aniObject,
    ani_enum_item resourceTypeAni, ani_arraybuffer arrayBuffer)
{
    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::NOT_SHARED),
        "This operation is not supported for assets in shared albums");

    int32_t resourceType = static_cast<int32_t>(ResourceType::INVALID_RESOURCE);
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env, resourceTypeAni, resourceType) == ANI_OK,
        "Failed to get resourceType");
    CHECK_COND(env,
        CheckWriteOperation(env, changeRequest, GetResourceType(resourceType)), JS_E_OPERATION_NOT_SUPPORT);
    if (changeRequest->IsMovingPhoto() && resourceType == static_cast<int32_t>(ResourceType::VIDEO_RESOURCE)) {
        return AddMovingPhotoVideoResourceByArrayBuffer(env, aniObject, arrayBuffer);
    }
    if (resourceType == static_cast<int32_t>(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE)) {
        return AddSingleFileResourceByArrayBuffer(env, changeRequest, fileAsset, arrayBuffer);
    }
    CHECK_COND_WITH_MESSAGE(env, resourceType == static_cast<int32_t>(fileAsset->GetMediaType()),
        "Failed to check resourceType");

    void *buffer = nullptr;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetArrayBuffer(
        env, arrayBuffer, buffer, changeRequest->dataBufferSize_) == ANI_OK, "Failed to get data buffer");
    changeRequest->dataBuffer_ = buffer;
    CHECK_COND_WITH_MESSAGE(env, changeRequest->dataBufferSize_ > 0, "Failed to check size of data buffer");
    changeRequest->addResourceMode_ = AddResourceMode::DATA_BUFFER;

    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(GetResourceType(resourceType));
    return ReturnAniUndefined(env);
}

// 单文件资源（ArrayBuffer 形态）：落临时容器文件后按 PRIVATE + IMAGE + VIDEO 三类登记
ani_object MediaAssetChangeRequestAni::AddSingleFileResourceByArrayBuffer(ani_env *env,
    MediaAssetChangeRequestAni *changeRequest, const std::shared_ptr<FileAsset> &fileAsset,
    ani_arraybuffer arrayBuffer)
{
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetMediaType() == MediaType::MEDIA_TYPE_IMAGE ||
        changeRequest->IsMovingPhoto(), "The resourceType does not match the media type of the asset");
    void *singleFileBuffer = nullptr;
    size_t singleFileSize = 0;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetArrayBuffer(
        env, arrayBuffer, singleFileBuffer, singleFileSize) == ANI_OK && singleFileSize > 0,
        "Failed to get data buffer");
    CHECK_COND_WITH_MESSAGE(env, changeRequest->ParseSingleFileArrayBuffer(singleFileBuffer, singleFileSize),
        "Failed to prepare the temp container file");
    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::PRIVATE_MOVING_PHOTO_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::IMAGE_RESOURCE);
    changeRequest->addResourceTypes_.push_back(ResourceType::VIDEO_RESOURCE);
    if (!changeRequest->IsMovingPhoto()) {
        fileAsset->SetPhotoSubType(static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
        changeRequest->creationValuesBucket_.Put(PhotoColumn::PHOTO_SUBTYPE,
            static_cast<int32_t>(PhotoSubType::MOVING_PHOTO));
    }
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::AddResourceByPhotoProxy(ani_env *env, ani_object aniObject,
    ani_enum_item resourceTypeAni, ani_object proxy)
{
    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, aniContext != nullptr, "aniContext is null");
    aniContext->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = aniContext->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetIsShared() == static_cast<int32_t>(PhotoSharedType::NOT_SHARED),
        "This operation is not supported for assets in shared albums");

    int32_t resourceType = static_cast<int32_t>(ResourceType::INVALID_RESOURCE);
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env, resourceTypeAni, resourceType) == ANI_OK,
        "Failed to get resourceType");
    CHECK_COND(env,
        CheckWriteOperation(env, changeRequest, GetResourceType(resourceType)), JS_E_OPERATION_NOT_SUPPORT);
    CHECK_COND_WITH_MESSAGE(env, resourceType == static_cast<int32_t>(ResourceType::PHOTO_PROXY),
        "Failed to check resourceType");
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto photoProxyAni = std::make_unique<PhotoProxyAni>();
    CHECK_COND_WITH_MESSAGE(env, photoProxyAni != nullptr, "photoProxyAni is null");
    changeRequest->photoProxy_ = photoProxyAni->photoProxy_;
    changeRequest->addResourceMode_ = AddResourceMode::PHOTO_PROXY;

    changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_RESOURCE);
    changeRequest->addResourceTypes_.push_back(GetResourceType(resourceType));
    return ReturnAniUndefined(env);
}

void MediaAssetChangeRequestAni::SetNewFileAsset(int32_t id, const string &uri)
{
    if (fileAsset_ == nullptr) {
        ANI_ERR_LOG("fileAsset_ is nullptr");
        return;
    }

    if (id <= 0 || uri.empty()) {
        ANI_ERR_LOG("Failed to check file_id: %{public}d and uri: %{public}s", id, uri.c_str());
        return;
    }
    fileAsset_->SetId(id);
    fileAsset_->SetUri(uri);
    fileAsset_->SetTimePending(0);
}

static bool IsCreation(MediaAssetChangeRequestAniContext &context)
{
    auto assetChangeOperations = context.assetChangeOperations;
    bool isCreateFromScratch = std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
                                         AssetChangeOperation::CREATE_FROM_SCRATCH) != assetChangeOperations.end();
    bool isCreateFromUri = std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
                                     AssetChangeOperation::CREATE_FROM_URI) != assetChangeOperations.end();
    return isCreateFromScratch || isCreateFromUri;
}

static bool IsSetEffectMode(MediaAssetChangeRequestAniContext &context)
{
    auto assetChangeOperations = context.assetChangeOperations;
    return std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
        AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE) != assetChangeOperations.end();
}

static int32_t SendFile(const UniqueFd &srcFd, const UniqueFd &destFd)
{
    if (srcFd.Get() < 0 || destFd.Get() < 0) {
        ANI_ERR_LOG("Failed to check srcFd: %{public}d and destFd: %{public}d", srcFd.Get(), destFd.Get());
        return E_ERR;
    }

    struct stat statSrc {};
    int32_t status = fstat(srcFd.Get(), &statSrc);
    if (status != 0) {
        ANI_ERR_LOG("Failed to get file stat, errno=%{public}d", errno);
        return status;
    }

    off_t offset = 0;
    off_t fileSize = statSrc.st_size;
    while (offset < fileSize) {
        ssize_t sent = sendfile(destFd.Get(), srcFd.Get(), &offset, fileSize - offset);
        if (sent < 0) {
            ANI_ERR_LOG("Failed to sendfile with errno=%{public}d, srcFd=%{private}d, destFd=%{private}d", errno,
                srcFd.Get(), destFd.Get());
            return sent;
        }
        if (sent == 0) {
            ANI_ERR_LOG("sendfile returned 0, source may be truncated (TOCTOU). offset=%{public}" PRId64
                ", fileSize=%{public}" PRId64, static_cast<int64_t>(offset), static_cast<int64_t>(fileSize));
            return E_ERR;
        }
    }
    return E_OK;
}

int32_t MediaAssetChangeRequestAni::CopyFileToMediaLibrary(const UniqueFd &destFd, bool isMovingPhotoVideo)
{
    string srcRealPath = isMovingPhotoVideo ? movingPhotoVideoRealPath_ : realPath_;
    CHECK_COND_RET(!srcRealPath.empty(), E_FAIL, "Failed to check real path of source");

    string absFilePath;
    CHECK_COND_RET(OHOS::PathToRealPath(srcRealPath, absFilePath), E_FAIL,
        "Not real path %{private}s", srcRealPath.c_str());
    UniqueFd srcFd(open(absFilePath.c_str(), O_RDONLY));
    if (srcFd.Get() < 0) {
        ANI_ERR_LOG("Failed to open %{private}s, errno=%{public}d", absFilePath.c_str(), errno);
        return srcFd.Get();
    }

    int32_t err = SendFile(srcFd, destFd);
    if (err != E_OK) {
        ANI_ERR_LOG("Failed to send file from %{public}d to %{public}d", srcFd.Get(), destFd.Get());
    }
    return err;
}

int32_t MediaAssetChangeRequestAni::CopyDataBufferToMediaLibrary(const UniqueFd &destFd, bool isMovingPhotoVideo)
{
    size_t offset = 0;
    size_t length = isMovingPhotoVideo ? movingPhotoVideoBufferSize_ : dataBufferSize_;
    void* dataBuffer = isMovingPhotoVideo ? movingPhotoVideoDataBuffer_ : dataBuffer_;
    while (offset < length) {
        ssize_t written = write(destFd.Get(), (char*)dataBuffer + offset, length - offset);
        if (written < 0) {
            ANI_ERR_LOG("Failed to copy data buffer, return %{public}d", static_cast<int>(written));
            return written;
        }
        offset += static_cast<size_t>(written);
    }
    return E_OK;
}

int32_t MediaAssetChangeRequestAni::CopyMovingPhotoVideo(const string &assetUri)
{
    if (assetUri.empty()) {
        ANI_ERR_LOG("Failed to check empty asset uri");
        return E_INVALID_URI;
    }

    string videoUri = assetUri;
    MediaFileUtils::UriAppendKeyValue(videoUri, CONST_MEDIA_MOVING_PHOTO_OPRN_KEYWORD, CONST_OPEN_MOVING_PHOTO_VIDEO);
    Uri uri(videoUri);
    int videoFd = UserFileClient::OpenFile(uri, MEDIA_FILEMODE_WRITETRUNCATE);
    if (videoFd < 0) {
        ANI_ERR_LOG("Failed to open video of moving photo with write-truncate mode");
        return videoFd;
    }

    int32_t ret = E_ERR;
    UniqueFd uniqueFd(videoFd);
    if (movingPhotoVideoResourceMode_ == AddResourceMode::FILE_URI) {
        ret = CopyFileToMediaLibrary(uniqueFd, true);
    } else if (movingPhotoVideoResourceMode_ == AddResourceMode::DATA_BUFFER) {
        ret = CopyDataBufferToMediaLibrary(uniqueFd, true);
    } else {
        ANI_ERR_LOG("Invalid mode: %{public}d", movingPhotoVideoResourceMode_);
        return E_INVALID_VALUES;
    }
    return ret;
}

int32_t MediaAssetChangeRequestAni::CreateAssetBySecurityComponent(string &assetUri)
{
    bool isValid = false;
    string title = creationValuesBucket_.Get(PhotoColumn::MEDIA_TITLE, isValid);
    CHECK_COND_RET(isValid, E_FAIL, "Failed to get title");
    string extension = creationValuesBucket_.Get(CONST_ASSET_EXTENTION, isValid);
    CHECK_COND_RET(isValid && MediaFileUtils::CheckDisplayName(title + "." + extension) == E_OK, E_FAIL,
        "Failed to check displayName");
    creationValuesBucket_.valuesMap.erase(CONST_MEDIA_DATA_DB_NAME);

    AssetChangeReqBody reqBody;
    reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(creationValuesBucket_);
    AssetChangeRespBody rspBody;
    // create asset by security component
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_CREATE_ASSET);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody, rspBody);
    CHECK_COND_RET(ret == E_OK, ret, "createAssetUri failed");
    assetUri = rspBody.outUri;
    return rspBody.fileId;
}

int32_t MediaAssetChangeRequestAni::CopyToMediaLibrary(bool isCreation, AddResourceMode mode)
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
            ANI_ERR_LOG("Failed to copy data to moving photo video with error: %{public}d", ret);
            return ret;
        }
    }

    Uri uri(assetUri);
    UniqueFd destFd(UserFileClient::OpenFile(uri, MEDIA_FILEMODE_WRITETRUNCATE));
    if (destFd.Get() < 0) {
        ANI_ERR_LOG("Failed to open %{private}s with error: %{public}d", assetUri.c_str(), destFd.Get());
        return destFd.Get();
    }

    if (mode == AddResourceMode::FILE_URI) {
        ret = CopyFileToMediaLibrary(destFd);
    } else if (mode == AddResourceMode::DATA_BUFFER) {
        ret = CopyDataBufferToMediaLibrary(destFd);
    } else {
        ANI_ERR_LOG("Invalid mode: %{public}d", mode);
        return E_INVALID_VALUES;
    }

    if (ret == E_OK && isCreation) {
        SetNewFileAsset(id, assetUri);
    }
    return ret;
}

static bool WriteBySecurityComponent(MediaAssetChangeRequestAniContext &context)
{
    bool isCreation = IsCreation(context);
    int32_t ret = E_FAIL;
    auto assetChangeOperations = context.assetChangeOperations;
    bool isCreateFromUri = std::find(assetChangeOperations.begin(), assetChangeOperations.end(),
                                     AssetChangeOperation::CREATE_FROM_URI) != assetChangeOperations.end();
    auto changeRequest = context.objectInfo;
    ANI_CHECK_RETURN_RET_LOG(changeRequest != nullptr, false, "changeRequest is null");
    if (isCreateFromUri) {
        ret = changeRequest->CopyToMediaLibrary(isCreation, AddResourceMode::FILE_URI);
    } else {
        ret = changeRequest->CopyToMediaLibrary(isCreation, changeRequest->GetAddResourceMode());
    }

    if (ret < 0) {
        context.SaveError(ret);
        ANI_ERR_LOG("Failed to write by security component, ret: %{public}d", ret);
        return false;
    }
    return true;
}

int32_t MediaAssetChangeRequestAni::PutMediaAssetEditData(DataShare::DataShareValuesBucket &valuesBucket)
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
        ANI_ERR_LOG("fileAsset is nullptr.");
        return;
    }
    if (isWriteGpsAdvanced) {
        ANI_ERR_LOG("Need to setLocationAdvanced, check uri is correct.");
        values.Put(PhotoColumn::PHOTO_LATITUDE, fileAsset->GetLatitude());
        values.Put(PhotoColumn::PHOTO_LONGITUDE, fileAsset->GetLongitude());
    }
}

// 合一文件缓存提交的公共字段：视频名、透传的整段 extraData、单文件标记，避免各处重复填充
void MediaAssetChangeRequestAni::PutSingleFileCacheFields(DataShare::DataShareValuesBucket &valuesBucket)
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

int32_t MediaAssetChangeRequestAni::SubmitCacheWithCreation(
    std::string &uri, std::string &assetUri, bool isWriteGpsAdvanced, const int32_t userId)
{
    bool isValid = false;
    std::string displayName = creationValuesBucket_.Get(CONST_MEDIA_DATA_DB_NAME, isValid);
    CHECK_COND_RET(
        isValid && MediaFileUtils::CheckDisplayName(displayName) == E_OK, E_FAIL, "Failed to check displayName");
    if (GetIsEditDisplayName()) {
        MediaLibraryAniUtils::UriAppendKeyValue(uri, SET_DISPLAY_NAME_KEY, displayName);
        MediaLibraryAniUtils::UriAppendKeyValue(uri, CAN_FALLBACK, "1");
        MediaLibraryAniUtils::UriAppendKeyValue(uri, OLD_DISPLAY_NAME, oldDisplayName_);
        SetIsEditDisplayName(false);
    }
    Uri submitCacheUri(uri);
    creationValuesBucket_.Put(CONST_CACHE_FILE_NAME, cacheFileName_);
    PutSingleFileCacheFields(creationValuesBucket_);
    HandleValueBucketForSetLocation(fileAsset_, creationValuesBucket_, isWriteGpsAdvanced);
    return UserFileClient::InsertExt(submitCacheUri, creationValuesBucket_, assetUri);
}

int32_t MediaAssetChangeRequestAni::SubmitCacheWithoutCreation(std::string &uri, bool isSetEffectMode,
    bool isWriteGpsAdvanced, const int32_t userId)
{
    if (fileAsset_ == nullptr) {
        ANI_ERR_LOG("fileAsset_ is nullptr.");
        return E_ERR;
    }
    DataShare::DataShareValuesBucket valuesBucket;
    if (GetIsEditDisplayName()) {
        MediaLibraryAniUtils::UriAppendKeyValue(uri, SET_DISPLAY_NAME_KEY, fileAsset_->GetDisplayName());
        MediaLibraryAniUtils::UriAppendKeyValue(uri, CAN_FALLBACK, "1");
        MediaLibraryAniUtils::UriAppendKeyValue(uri, OLD_DISPLAY_NAME, oldDisplayName_);
        SetIsEditDisplayName(false);
    }
    Uri submitCacheUri(uri);
    valuesBucket.Put(PhotoColumn::MEDIA_ID, fileAsset_->GetId());
    valuesBucket.Put(CONST_CACHE_FILE_NAME, cacheFileName_);
    int32_t ret = PutMediaAssetEditData(valuesBucket);
    CHECK_COND_RET(ret == E_OK, ret, "Failed to put editData");
    PutSingleFileCacheFields(valuesBucket);
    if (isSetEffectMode) {
        valuesBucket.Put(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, fileAsset_->GetMovingPhotoEffectMode());
        valuesBucket.Put(CONST_CACHE_MOVING_PHOTO_VIDEO_NAME, cacheMovingPhotoVideoName_);
    }
    HandleValueBucketForSetLocation(fileAsset_, valuesBucket, isWriteGpsAdvanced);
    return UserFileClient::Insert(submitCacheUri, valuesBucket);
}

DataShare::DataShareValuesBucket MediaAssetChangeRequestAni::GetSubmitCacheValuesBucket(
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

int32_t MediaAssetChangeRequestAni::SubmitCache(SubmitCacheConfig submitCacheConfig)
{
    CHECK_COND_RET(fileAsset_ != nullptr, E_FAIL, "Failed to check fileAsset_");
    CHECK_COND_RET(!cacheFileName_.empty() || !cacheMovingPhotoVideoName_.empty(), E_FAIL,
        "Failed to check cache file");

    ANI_INFO_LOG("Check SubmitCache isWriteGpsAdvanced: %{public}d", submitCacheConfig.isWriteGpsAdvanced);

    int32_t ret{E_FAIL};
    SubmitCacheReqBody reqBody;
    reqBody.isWriteGpsAdvanced = submitCacheConfig.isWriteGpsAdvanced;
    SubmitCacheRespBody rspBody;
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
        ret = IPC::UserDefineIPCClient().SetUserId(submitCacheConfig.userId).Call(businessCode, reqBody, rspBody);
    } else {
        DataShare::DataShareValuesBucket valuesBucket = GetSubmitCacheValuesBucket(submitCacheConfig);
        ret = PutMediaAssetEditData(valuesBucket);
        CHECK_COND_RET(ret == E_OK, ret, "Failed to put editData");
        reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(valuesBucket);
        std::unordered_map<std::string, std::string> headerMap{
            {MediaColumn::MEDIA_ID, to_string(fileAsset_->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
        ret = IPC::UserDefineIPCClient().SetUserId(submitCacheConfig.userId).SetHeader(headerMap).Call(businessCode,
            reqBody, rspBody);
    }
    if (rspBody.fileId > 0 && submitCacheConfig.isCreation) {
        SetNewFileAsset(rspBody.fileId, rspBody.outUri);
    }
    cacheFileName_.clear();
    cacheMovingPhotoVideoName_.clear();
    if (ret == E_OK) {
        // 合一文件的透传 extraData 是一次性的，提交成功后清空，避免同一请求二次 apply 时带上旧值
        singleFileExtraData_.clear();
        isSingleFileSource_ = false;
    }
    return ret == E_OK ? rspBody.fileId : ret;
}

static bool SubmitCacheExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SubmitCacheExecute");

    bool isCreation = IsCreation(context);
    bool isSetEffectMode = IsSetEffectMode(context);
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "Failed to get changeRequest");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "Failed to get fileAsset");
    bool isWriteGpsAdvanced = changeRequest->GetIsWriteGpsAdvanced();
    SubmitCacheConfig submitCacheConfig;
    submitCacheConfig.isCreation = isCreation;
    submitCacheConfig.isSetEffectMode = isSetEffectMode;
    submitCacheConfig.isWriteGpsAdvanced = isWriteGpsAdvanced;
    submitCacheConfig.userId = fileAsset->GetUserId();
    submitCacheConfig.isCameraEditData = context.isCameraEditData;
    int32_t ret = changeRequest->SubmitCache(submitCacheConfig);
    if (ret < 0) {
        context.SaveError(ret);
        ANI_ERR_LOG("Failed to write cache, ret: %{public}d", ret);
        return false;
    }
    return true;
}

static int SavePhotoProxyImage(const UniqueFd &destFd, sptr<PhotoProxy> photoProxyPtr)
{
    CHECK_COND_RET(photoProxyPtr != nullptr, E_ERR, "photoProxyPtr is nullptr");
    void* imageAddr = photoProxyPtr->GetFileDataAddr();
    size_t imageSize = photoProxyPtr->GetFileSize();
    if (imageAddr == nullptr || imageSize == 0) {
        ANI_ERR_LOG("imageAddr is nullptr or imageSize(%{public}zu)==0", imageSize);
        return E_ERR;
    }

    ANI_INFO_LOG("start pack PixelMap");
    Media::InitializationOptions opts;
    opts.pixelFormat = Media::PixelFormat::RGBA_8888;
    opts.size = {
        .width = photoProxyPtr->GetWidth(),
        .height = photoProxyPtr->GetHeight()
    };
    auto pixelMap = Media::PixelMap::Create(opts);
    if (pixelMap == nullptr) {
        ANI_ERR_LOG("Create pixelMap failed.");
        return E_ERR;
    }
    pixelMap->SetPixelsAddr(imageAddr, nullptr, imageSize, Media::AllocatorType::SHARE_MEM_ALLOC, nullptr);
    auto pixelSize = static_cast<uint32_t>(pixelMap->GetByteCount());

    // encode rgba to jpeg
    auto buffer = new (std::nothrow) uint8_t[pixelSize];
    if (buffer == nullptr) {
        ANI_ERR_LOG("Failed to alloc buffer for packing pixelMap, pixelSize: %{public}u", pixelSize);
        return E_ERR;
    }
    int64_t packedSize = 0L;
    Media::ImagePacker imagePacker;
    Media::PackOption packOption;
    packOption.format = "image/jpeg";
    imagePacker.StartPacking(buffer, pixelSize, packOption);
    imagePacker.AddImage(*pixelMap);
    int32_t packRet = imagePacker.FinalizePacking(packedSize);
    if (packRet != E_OK || packedSize <= 0 || packedSize > static_cast<int64_t>(pixelSize)) {
        ANI_ERR_LOG("packet pixelMap failed, ret: %{public}d, packedSize: %{public}" PRId64, packRet, packedSize);
        delete[] buffer;
        return E_ERR;
    }
    ANI_INFO_LOG("pack pixelMap success, packedSize: %{public}" PRId64, packedSize);

    int ret = write(destFd, buffer, packedSize);
    if (ret < 0) {
        ANI_ERR_LOG("Failed to write photo proxy to cache file, return %{public}d", ret);
    }
    delete[] buffer;
    buffer = nullptr;
    return ret;
}

static int32_t OpenWriteCacheHandler(MediaAssetChangeRequestAniContext &context, bool isMovingPhotoVideo = false)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, E_FAIL, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    if (fileAsset == nullptr) {
        context.SaveError(E_FAIL);
        ANI_ERR_LOG("fileAsset is null");
        return E_FAIL;
    }

    // specify mp4 extension for cache file of moving photo video
    std::string extension = "";
    extension = isMovingPhotoVideo ? MOVING_PHOTO_VIDEO_EXTENSION
                                   : MediaFileUtils::GetExtensionFromPath(fileAsset->GetDisplayName());
    int64_t currentTimestamp = MediaFileUtils::UTCTimeNanoSeconds();
    uint32_t cacheFileId = changeRequest->FetchAddCacheFileId();
    string cacheFileName = to_string(currentTimestamp) + "_" + to_string(cacheFileId) + "." + extension;
    string uri = PhotoColumn::PHOTO_CACHE_URI_PREFIX + cacheFileName;
    MediaFileUtils::UriAppendKeyValue(uri, API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri openCacheUri(uri);
    int32_t ret = UserFileClient::OpenFile(openCacheUri, MEDIA_FILEMODE_WRITEONLY, context.userId_);
    if (ret == E_PERMISSION_DENIED) {
        context.error = OHOS_PERMISSION_DENIED_CODE;
        ANI_ERR_LOG("Open cache file failed, permission denied");
        return ret;
    }
    if (ret < 0) {
        context.SaveError(ret);
        ANI_ERR_LOG("Open cache file failed, ret: %{public}d", ret);
    }

    if (isMovingPhotoVideo) {
        changeRequest->SetCacheMovingPhotoVideoName(cacheFileName);
    } else {
        changeRequest->SetCacheFileName(cacheFileName);
    }
    return ret;
}

static bool WriteCacheByArrayBuffer(MediaAssetChangeRequestAniContext &context,
    const UniqueFd &destFd, bool isMovingPhotoVideo = false)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, E_FAIL, "changeRequest is nullptr");
    size_t offset = 0;
    size_t length = isMovingPhotoVideo ? changeRequest->GetMovingPhotoVideoSize() : changeRequest->GetDataBufferSize();
    void* dataBuffer = isMovingPhotoVideo ? changeRequest->GetMovingPhotoVideoBuffer() : changeRequest->GetDataBuffer();
    if (dataBuffer == nullptr || length == 0) {
        ANI_ERR_LOG("dataBuffer is nullptr or length is 0");
        context.SaveError(E_ERR);
        return false;
    }
    while (offset < length) {
        ssize_t written = write(destFd.Get(), (char*)dataBuffer + offset, length - offset);
        if (written < 0) {
            context.SaveError(written);
            ANI_ERR_LOG("Failed to write data buffer to cache file, return %{public}d", static_cast<int>(written));
            return false;
        }
        if (written == 0) {
            context.SaveError(E_ERR);
            ANI_ERR_LOG("write returned 0, cannot make progress, offset=%{public}zu, length=%{public}zu",
                offset, length);
            return false;
        }
        offset += static_cast<size_t>(written);
    }
    return true;
}

static bool SendToCacheFile(MediaAssetChangeRequestAniContext &context,
    const UniqueFd &destFd, bool isMovingPhotoVideo = false)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    string realPath = isMovingPhotoVideo ? changeRequest->GetMovingPhotoVideoPath() : changeRequest->GetFileRealPath();

    string absFilePath;
    if (!OHOS::PathToRealPath(realPath, absFilePath)) {
        ANI_ERR_LOG("Not real path %{private}s, errno=%{public}d", realPath.c_str(), errno);
        return false;
    }

    UniqueFd srcFd(open(absFilePath.c_str(), O_RDONLY));
    if (srcFd.Get() < 0) {
        context.SaveError(srcFd.Get());
        ANI_ERR_LOG("Failed to open file, errno=%{public}d", errno);
        return false;
    }

    int32_t err = SendFile(srcFd, destFd);
    if (err != E_OK) {
        context.SaveError(err);
        ANI_ERR_LOG("Failed to send file from %{public}d to %{public}d", srcFd.Get(), destFd.Get());
        return false;
    }
    return true;
}

static bool CreateFromFileUriExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("CreateFromFileUriExecute");

    if (!HasWritePermission()) {
        return WriteBySecurityComponent(context);
    }

    int32_t cacheFd = OpenWriteCacheHandler(context);
    if (cacheFd < 0) {
        ANI_ERR_LOG("Failed to open write cache handler, err: %{public}d", cacheFd);
        return false;
    }

    UniqueFd uniqueFd(cacheFd);
    if (!SendToCacheFile(context, uniqueFd)) {
        ANI_ERR_LOG("Faild to write cache file");
        return false;
    }
    return SubmitCacheExecute(context);
}

static bool AddPhotoProxyResourceExecute(MediaAssetChangeRequestAniContext &context, const UniqueFd &destFd)
{
    auto objInfo = context.objectInfo;
    CHECK_COND_RET(objInfo != nullptr, false, "Failed to check objInfo");
    auto fileAsset = context.objectInfo->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    auto photoProxyObj = objInfo->GetPhotoProxyObj();
    CHECK_COND_RET(photoProxyObj != nullptr, false, "Failed to check photoProxyObj");
    AddImageReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.photoId = photoProxyObj->GetPhotoId();
    ANI_INFO_LOG("photoId: %{public}s", photoProxyObj->GetPhotoId().c_str());
    reqBody.deferredProcType = static_cast<int32_t>(photoProxyObj->GetDeferredProcType());
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_ADD_IMAGE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to set, err: %{public}d", changedRows);
        return false;
    }

    int err = SavePhotoProxyImage(destFd, objInfo->GetPhotoProxyObj());
    objInfo->ReleasePhotoProxyObj();
    if (err < 0) {
        context.SaveError(err);
        ANI_ERR_LOG("Failed to saveImage , err: %{public}d", err);
        return false;
    }
    return true;
}

static bool AddResourceByMode(MediaAssetChangeRequestAniContext &context,
    const UniqueFd &uniqueFd, AddResourceMode mode, bool isMovingPhotoVideo = false)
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
        ANI_ERR_LOG("Unsupported addResource mode");
    }
    return isWriteSuccess;
}

static bool AddMovingPhotoVideoExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddMovingPhotoVideoExecute");

    int32_t cacheVideoFd = OpenWriteCacheHandler(context, true);
    if (cacheVideoFd < 0) {
        ANI_ERR_LOG("Failed to open cache moving photo video, err: %{public}d", cacheVideoFd);
        return false;
    }
    CHECK_COND_RET(context.objectInfo != nullptr, false, "context.objectInfo is nullptr");

    UniqueFd uniqueFd(cacheVideoFd);
    AddResourceMode mode = context.objectInfo->GetMovingPhotoVideoMode();
    if (!AddResourceByMode(context, uniqueFd, mode, true)) {
        ANI_ERR_LOG("Faild to write cache file");
        return false;
    }
    return true;
}

static bool HasAddResource(MediaAssetChangeRequestAniContext &context, ResourceType resourceType)
{
    return std::find(context.addResourceTypes.begin(), context.addResourceTypes.end(), resourceType) !=
        context.addResourceTypes.end();
}

// 解析源合一文件布局并按真实内容决定产物后缀，拼出图片与视频两个临时产物路径
static int32_t ResolveDecodeTmpPaths(const int32_t srcFd, const std::string &cacheDir,
    const std::string &fileId, std::string &tmpImagePath, std::string &tmpVideoPath)
{
    SingleFileMovingPhotoInfo info;
    int32_t parseRet = SingleFileMovingPhotoUtils::ParseSingleFileMovingPhoto(srcFd, info);
    if (parseRet != E_OK) {
        ANI_ERR_LOG("Failed to parse single-file moving photo, err: %{public}d", parseRet);
        return parseRet == E_HAS_FS_ERROR ? E_HAS_FS_ERROR : E_INVALID_VALUES;
    }
    string imageExtension;
    if (SingleFileMovingPhotoUtils::ResolveOutputImageExtension(srcFd, imageExtension) != E_OK) {
        ANI_ERR_LOG("Failed to resolve image extension of single-file moving photo");
        return E_INVALID_VALUES;
    }
    string videoExtension;
    if (SingleFileMovingPhotoUtils::ResolveOutputVideoExtension(srcFd, info.videoOffset, info.videoSize,
        videoExtension) != E_OK) {
        ANI_ERR_LOG("Failed to resolve video extension of single-file moving photo");
        return E_INVALID_VALUES;
    }
    tmpImagePath = cacheDir + "/" + SINGLE_FILE_DECODE_PREFIX + fileId + SINGLE_FILE_IMAGE_INFIX +
        "." + imageExtension;
    tmpVideoPath = cacheDir + "/" + SINGLE_FILE_DECODE_PREFIX + fileId + SINGLE_FILE_VIDEO_INFIX +
        "." + videoExtension;
    return E_OK;
}

int32_t MediaAssetChangeRequestAni::DecodeSingleFileResources(std::string &tmpImagePath, std::string &tmpVideoPath)
{
    if (realPath_.empty()) {
        ANI_ERR_LOG("The single-file moving photo path is empty");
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
        ANI_ERR_LOG("Failed to decode single-file moving photo, err: %{public}d", err);
        // Invalid container is treated as a parameter error, others as file system errors
        bool isParamError = (err == E_INVALID_VALUES) || (err == E_INVALID_LIVE_PHOTO) ||
            (err == E_INVALID_MOVING_PHOTO) || (err == E_OPERATION_NOT_SUPPORT);
        return isParamError ? E_INVALID_VALUES : E_HAS_FS_ERROR;
    }
    // 产物后缀已按真实内容决定，这里只校验视频可解析且时长有效，不再按扩展名白名单限制
    if (MovingPhotoFileUtils::GetMovingPhotoVideoDuration(tmpVideoPath) <= 0) {
        ANI_ERR_LOG("The video of single-file moving photo is invalid");
        return E_INVALID_VALUES;
    }
    // The two decoded files are written through the existing addResource path and stored separately by the server
    realPath_ = tmpImagePath;
    addResourceMode_ = AddResourceMode::FILE_URI;
    movingPhotoVideoRealPath_ = tmpVideoPath;
    movingPhotoVideoResourceMode_ = AddResourceMode::FILE_URI;
    return E_OK;
}

// Writes the image and video resources through the existing double-cache path and then submits them
static bool WriteAddResourceCache(MediaAssetChangeRequestAniContext &context)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    if (changeRequest->IsMovingPhoto() && HasAddResource(context, ResourceType::VIDEO_RESOURCE) &&
        !AddMovingPhotoVideoExecute(context)) {
        ANI_ERR_LOG("Faild to write cache file for video of moving photo");
        return false;
    }

    // image resource is not mandatory when setting effect mode of moving photo
    if (changeRequest->IsMovingPhoto() && !HasAddResource(context, ResourceType::IMAGE_RESOURCE)) {
        return SubmitCacheExecute(context);
    }

    int32_t cacheFd = OpenWriteCacheHandler(context);
    if (cacheFd < 0) {
        ANI_ERR_LOG("Failed to open write cache handler, err: %{public}d", cacheFd);
        return false;
    }

    UniqueFd uniqueFd(cacheFd);
    AddResourceMode mode = changeRequest->GetAddResourceMode();
    if (!AddResourceByMode(context, uniqueFd, mode)) {
        ANI_ERR_LOG("Faild to write cache file");
        return false;
    }
    return SubmitCacheExecute(context);
}

// 将 ArrayBuffer 形态的合一容器落为临时文件，供后续统一按文件路径解码
bool MediaAssetChangeRequestAni::ParseSingleFileArrayBuffer(void *data, size_t size)
{
    CHECK_COND_RET(data != nullptr && size > 0, false, "Invalid data buffer");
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
    size_t offset = 0;
    while (offset < size) {
        ssize_t written = write(uniqueTmpFd.Get(), static_cast<char *>(data) + offset, size - offset);
        if (written < 0) {
            if (errno == EINTR) {  // 被信号中断时重试，不能当成写失败
                continue;
            }
            ANI_ERR_LOG("Failed to write temp container file, errno: %{public}d", errno);
            DeleteTmpContainerFile();
            return false;
        }
        offset += static_cast<size_t>(written);
    }
    // 落盘后再归一化，确保后续链路拿到的是解析过符号链接的绝对路径
    std::string normalizedContainerPath;
    if (SingleFileMovingPhotoUtils::NormalizeExistingFile(tmpContainerPath_, normalizedContainerPath) != E_OK) {
        DeleteTmpContainerFile();  // 归一化失败时清理临时容器文件，避免残留
        return false;
    }
    realPath_ = normalizedContainerPath;
    addResourceMode_ = AddResourceMode::SINGLE_FILE_URI;
    isSingleFileSource_ = true;
    return PrepareSingleFileExtraData(normalizedContainerPath);
}

void MediaAssetChangeRequestAni::SetSingleFileExtraData(const std::string &extraData)
{
    singleFileExtraData_ = extraData;
}

std::string MediaAssetChangeRequestAni::GetSingleFileExtraData()
{
    return singleFileExtraData_;
}

void MediaAssetChangeRequestAni::SetIsSingleFileSource(bool isSingleFileSource)
{
    isSingleFileSource_ = isSingleFileSource;
}

bool MediaAssetChangeRequestAni::GetIsSingleFileSource()
{
    return isSingleFileSource_;
}

// 读取并校验源合一文件末尾的整段 extraData（40B / 60B / 60B+N）；
// 文件过小或不是有效容器时不透传，交给解码阶段按容器非法统一上报
bool MediaAssetChangeRequestAni::PrepareSingleFileExtraData(const std::string &path)
{
    singleFileExtraData_.clear();
    // 打开前统一归一化并校验，拒绝空路径、../ 与目录
    std::string absPath;
    CHECK_COND_RET(SingleFileMovingPhotoUtils::NormalizeExistingFile(path, absPath) == E_OK, false,
        "Invalid path of single file moving photo");
    UniqueFd fd(open(absPath.c_str(), O_RDONLY));
    CHECK_COND_RET(fd.Get() >= 0, false, "Failed to open single file moving photo");
    int32_t readRet = MovingPhotoFileUtils::GetWholeExtraData(fd.Get(), singleFileExtraData_);
    if (readRet != E_OK) {
        ANI_INFO_LOG("Skip extra data of source file, ret:%{public}d", readRet);
        singleFileExtraData_.clear();
        return true;
    }
    if (MovingPhotoFileUtils::CheckExtraData(singleFileExtraData_) != E_OK) {
        ANI_ERR_LOG("Invalid extra data of single file moving photo, size:%{public}d",
            static_cast<int32_t>(singleFileExtraData_.size()));
        singleFileExtraData_.clear();
        return false;
    }
    return true;
}

void MediaAssetChangeRequestAni::DeleteTmpContainerFile()
{
    if (!tmpContainerPath_.empty()) {
        MediaFileUtils::DeleteFile(tmpContainerPath_);
        tmpContainerPath_.clear();
    }
}

static void DeleteTempResourceFiles(const std::string &tmpImagePath, const std::string &tmpVideoPath)
{
    if (!tmpImagePath.empty()) {
        MediaFileUtils::DeleteFile(tmpImagePath);
    }
    if (!tmpVideoPath.empty()) {
        MediaFileUtils::DeleteFile(tmpVideoPath);
    }
}

// Decodes the single-file moving photo into an image and a video, and fills the addResource paths
static bool PrepareSingleFileResources(MediaAssetChangeRequestAniContext &context,
    std::string &tmpImagePath, std::string &tmpVideoPath)
{
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    int32_t ret = changeRequest->DecodeSingleFileResources(tmpImagePath, tmpVideoPath);
    if (ret == E_OK) {
        return true;
    }
    DeleteTempResourceFiles(tmpImagePath, tmpVideoPath);
    // Invalid container or video longer than 10s is a parameter error, others are inner failures
    context.error = (ret == E_INVALID_VALUES) ? OHOS_INVALID_PARAM_CODE : JS_INNER_FAIL;
    return false;
}

static bool AddResourceExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("AddResourceExecute");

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
        result = WriteAddResourceCache(context);
    }
    DeleteTempResourceFiles(tmpImagePath, tmpVideoPath);
    changeRequest->DeleteTmpContainerFile();
    return result;
}

static bool SetEffectModeExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetEffectModeExecute");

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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to SetEffectModeExecute of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetFavoriteExecute(MediaAssetChangeRequestAniContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetFavoriteExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    ANI_INFO_LOG(
        "update asset %{public}d favorite to %{public}d", fileAsset->GetId(), fileAsset->IsFavorite() ? YES : NO);

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.favorite = fileAsset->IsFavorite();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_FAVORITE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetHiddenExecute(MediaAssetChangeRequestAniContext& context)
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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetHiddenAttributeExecute(MediaAssetChangeRequestAniContext& context)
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
        int32_t errCode = MediaLibraryAniUtils::TransErrorCode("SetHiddenAttributeExecute", changedRows);
        context.SaveError(errCode);
        ANI_ERR_LOG("SetHiddenAttributeExecute failed, err: %{public}d", errCode);
        return false;
    }
    return true;
}

static bool SetDisplayNameByFileExecute(MediaAssetChangeRequestAniContext &context)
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
        int32_t errCode = MediaLibraryAniUtils::TransErrorCode("SetDisplayNameByFileExecute", changedRows);
        context.SaveError(errCode);
        ANI_ERR_LOG("SetDisplayNameByFileExecute failed, err: %{public}d", errCode);
        return false;
    }
    return true;
}

static bool SetUserCommentExecute(MediaAssetChangeRequestAniContext& context)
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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetCameraShotKeyExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetCameraShotKeyExecute");

    auto changeOperations = context.assetChangeOperations;
    bool containsSaveCameraPhoto = std::find(changeOperations.begin(), changeOperations.end(),
        AssetChangeOperation::SAVE_CAMERA_PHOTO) != changeOperations.end();
    if (containsSaveCameraPhoto) {
        ANI_INFO_LOG("set camera shot key will execute by save camera photo.");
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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SaveCameraPhotoExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SaveCameraPhotoExecute");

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
    if (containsAddResource && !MediaLibraryAniUtils::IsSystemApp()) {
        // remove high quality photo
        // set dirty flag when third-party hap calling addResource to save camera photo
        ANI_INFO_LOG("discard high quality photo because add resource by third app");
        reqBody.discardHighQualityPhoto = true;
    }
    // The watermark will trigger the scan. If the watermark is turned on, there is no need to trigger the scan again.
    reqBody.needScan = std::find(changeOpreations.begin(), changeOpreations.end(), AssetChangeOperation::ADD_FILTERS) ==
                       changeOpreations.end();

    reqBody.path = fileAsset->GetUri();
    reqBody.photoSubType = fileAsset->GetPhotoSubType();
    reqBody.imageFileType = objInfo->GetImageFileType();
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
    int32_t ret = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (ret < 0) {
        ANI_ERR_LOG("save camera photo fail");
    }
    return true;
}

static bool DiscardCameraPhotoExecute(MediaAssetChangeRequestAniContext& context)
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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetOrientationExecute(MediaAssetChangeRequestAniContext& context)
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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetSupportedWatermarkTypeExecute(MediaAssetChangeRequestAniContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetSupportedWatermarkTypeExecute");

    auto changeOperations = context.assetChangeOperations;
    bool containsSaveCameraPhoto =
        std::find(changeOperations.begin(), changeOperations.end(), AssetChangeOperation::SAVE_CAMERA_PHOTO) !=
        changeOperations.end();
    if (containsSaveCameraPhoto) {
        ANI_INFO_LOG("set supported watermark type will execute by save camera photo.");
        return true;
    }

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    ANI_INFO_LOG("enter SetSupportedWatermarkTypeExecute: %{public}d", fileAsset->GetSupportedWatermarkType());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.watermarkType = fileAsset->GetSupportedWatermarkType();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_SUPPORTED_WATERMARK_TYPE);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update supported_watermark_type of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetVideoEnhancementAttrExecute(MediaAssetChangeRequestAniContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetVideoEnhancementAttrExecute");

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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to SetVideoEnhancementAttr of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetLocationExecute(MediaAssetChangeRequestAniContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetLocationExecute");
    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    if (changeRequest->GetIsWriteGpsAdvanced()) {
        ANI_INFO_LOG("SetLocation will execute by addResource.");
        return true;
    }

    ANI_INFO_LOG("SetLocation begin.");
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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetTitleExecute(MediaAssetChangeRequestAniContext& context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetTitleExecute");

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
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update property of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool AddFiltersExecute(MediaAssetChangeRequestAniContext &context)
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
    int ret = changeRequest->PutMediaAssetEditData(valuesBucket);
    CHECK_COND_RET(ret == E_OK, false, "Failed to put editData");
    AssetChangeReqBody reqBody;
    reqBody.values = RdbDataShareAdapter::RdbUtils::ToValuesBucket(valuesBucket);
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_EDIT_DATA);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    ret = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (ret < 0) {
        context.SaveError(ret);
        ANI_ERR_LOG("Failed to add filters, ret: %{public}d", ret);
        return false;
    }
    return true;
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
        ANI_ERR_LOG("ValidateLatestPair IPC failed, err:%{public}d", err);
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
        ANI_ERR_LOG("ValidateLatestPair: asset not found for uniqueId");
        return false;
    }
    return true;
}

static bool CheckLivePhoto4dEffectParams(ani_env *env, FileAsset *fileAsset,
    bool containsAddResource, int32_t subtype)
{
    if (!containsAddResource || subtype != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "livePhoto4d:set asset to live photo 4d, must be combined with the add moving photo");
        return false;
    }
    string latestPair = fileAsset->GetLivePhoto4dLatestPair();
    if (latestPair.empty()) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "livePhoto4d:livephoto_4d_latest_pair cannot be empty when setting effect type");
        return false;
    }
    if (!MediaFileUtils::IsValidUuid(latestPair)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "livePhoto4d:livephoto_4d_latest_pair is not a valid uuid");
        return false;
    }
    int32_t userId = fileAsset->GetUserId();
    if (!ValidateLatestPairAssetExists(latestPair, userId)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "livePhoto4d:livephoto_4d_latest_pair must have corresponding asset");
        return false;
    }
    return true;
}

bool MediaAssetChangeRequestAni::CheckSetLivePhoto4dStatus(ani_env *env)
{
    if (!Contains(AssetChangeOperation::SET_LIVEPHOTO_4D_STATUS)) {
        return true;
    }
    auto fileAsset = GetFileAssetInstance();
    if (fileAsset == nullptr) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "fileAsset is null");
        return false;
    }
    int32_t livePhoto4dStatus = fileAsset->GetLivePhoto4dStatus();
    if (!MediaFileUtils::CheckLivePhoto4dStatus(livePhoto4dStatus)) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "livePhoto4d:invalid live photo 4d status");
        return false;
    }
    if (MediaFileUtils::IsLivePhoto4dEffect(livePhoto4dStatus)) {
        bool containsAddResource = Contains(AssetChangeOperation::ADD_RESOURCE);
        int32_t subtype = 0;
        bool isValid = false;
        if (containsAddResource) {
            subtype = creationValuesBucket_.Get(PhotoColumn::PHOTO_SUBTYPE, isValid);
        }
        return CheckLivePhoto4dEffectParams(env, fileAsset.get(), containsAddResource, subtype);
    }
    string latestPair = fileAsset->GetLivePhoto4dLatestPair();
    if (!latestPair.empty()) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE,
            "livePhoto4d:livephoto_4d_latest_pair must be empty when setting non-effect type");
        return false;
    }
    return true;
}

static bool SetLivePhoto4dStatusExecute(MediaAssetChangeRequestAniContext &context)
{
    ANI_INFO_LOG("livePhoto4d:enter SetLivePhoto4dStatusExecute");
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
        ANI_ERR_LOG("livePhoto4d:Failed to update livephoto_4d_status of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetDeferredEffectsStatusExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetDeferredEffectsStatusExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    ANI_INFO_LOG("enter SetDeferredEffectsStatusExecute: %{public}d", fileAsset->GetDeferredEffectsStatus());

    AssetChangeReqBody reqBody;
    reqBody.fileId = fileAsset->GetId();
    reqBody.deferredEffectsStatus = fileAsset->GetDeferredEffectsStatus();
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_SET_DEFERRED_EFFECTS_STATUS);
    std::unordered_map<std::string, std::string> headerMap{
        {MediaColumn::MEDIA_ID, to_string(fileAsset->GetId())}, {URI_TYPE, TYPE_PHOTOS}};
    int32_t changedRows = IPC::UserDefineIPCClient().SetHeader(headerMap).Call(businessCode, reqBody);
    if (changedRows < 0) {
        context.SaveError(changedRows);
        ANI_ERR_LOG("Failed to update deferred_effects_status of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static bool SetSupportedDeferredEffectsExecute(MediaAssetChangeRequestAniContext &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("SetSupportedDeferredEffectsExecute");

    auto changeRequest = context.objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, false, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, false, "fileAsset is nullptr");
    ANI_INFO_LOG("enter SetSupportedDeferredEffectsExecute: %{public}d", fileAsset->GetSupportedDeferredEffects());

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
        ANI_ERR_LOG("Failed to update supported_deferred_effects of asset, err: %{public}d", changedRows);
        return false;
    }
    return true;
}

static const unordered_map<AssetChangeOperation, bool (*)(MediaAssetChangeRequestAniContext&)> EXECUTE_MAP = {
    { AssetChangeOperation::CREATE_FROM_URI, CreateFromFileUriExecute },
    { AssetChangeOperation::ADD_RESOURCE, AddResourceExecute },
    { AssetChangeOperation::SET_FAVORITE, SetFavoriteExecute },
    { AssetChangeOperation::SET_HIDDEN, SetHiddenExecute },
    { AssetChangeOperation::SET_USER_COMMENT, SetUserCommentExecute },
    { AssetChangeOperation::SET_MOVING_PHOTO_EFFECT_MODE, SetEffectModeExecute },
    { AssetChangeOperation::SET_CAMERA_SHOT_KEY, SetCameraShotKeyExecute },
    { AssetChangeOperation::SAVE_CAMERA_PHOTO, SaveCameraPhotoExecute },
    { AssetChangeOperation::GET_WRITE_CACHE_HANDLER, SubmitCacheExecute },
    { AssetChangeOperation::DISCARD_CAMERA_PHOTO, DiscardCameraPhotoExecute },
    { AssetChangeOperation::SET_ORIENTATION, SetOrientationExecute },
    { AssetChangeOperation::SET_SUPPORTED_WATERMARK_TYPE, SetSupportedWatermarkTypeExecute },
    { AssetChangeOperation::SET_VIDEO_ENHANCEMENT_ATTR, SetVideoEnhancementAttrExecute },
    { AssetChangeOperation::SET_LOCATION, SetLocationExecute },
    { AssetChangeOperation::SET_TITLE, SetTitleExecute },
    { AssetChangeOperation::ADD_FILTERS, AddFiltersExecute },
    { AssetChangeOperation::SET_HIDDEN_ATTRIBUTE, SetHiddenAttributeExecute },
    { AssetChangeOperation::SET_DISPLAY_NAME_BY_FILE, SetDisplayNameByFileExecute },
    { AssetChangeOperation::SET_LIVEPHOTO_4D_STATUS, SetLivePhoto4dStatusExecute },
    { AssetChangeOperation::SET_SUPPORTED_DEFERRED_EFFECTS, SetSupportedDeferredEffectsExecute },
    { AssetChangeOperation::SET_DEFERRED_EFFECTS_STATUS, SetDeferredEffectsStatusExecute },
};

static void ApplyAssetChangeRequestExecute(std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("ApplyAssetChangeRequestExecute");
    if (context == nullptr) {
        ANI_ERR_LOG("Failed to check becuase context is nullptr");
        return;
    }
    if (context->objectInfo == nullptr || context->objectInfo->GetFileAssetInstance() == nullptr) {
        context->SaveError(E_FAIL);
        ANI_ERR_LOG("Failed to check async context of MediaAssetChangeRequest object");
        return;
    }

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
            ANI_ERR_LOG("Invalid asset change operation: %{public}d", changeOperation);
            context->error = OHOS_INVALID_PARAM_CODE;
            return;
        }

        if (!valid) {
            ANI_ERR_LOG("Failed to apply asset change request, operation: %{public}d", changeOperation);
            return;
        }
        appliedOperations.insert(changeOperation);
    }
}

ani_status MediaAssetChangeRequestAni::ApplyChanges(ani_env *env)
{
    auto aniContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_RET_MESSAGE(env, aniContext != nullptr, ANI_INVALID_ARGS, "aniContext is nullptr");
    aniContext->objectInfo = this;
    CHECK_COND_WITH_RET_MESSAGE(env, aniContext->objectInfo != nullptr, ANI_INVALID_ARGS, "objectInfo is nullptr");
    CHECK_COND_WITH_RET_MESSAGE(env, CheckChangeOperations(env, aniContext), ANI_INVALID_ARGS,
        "Failed to check asset change request operations");
    CHECK_COND_WITH_RET_MESSAGE(env, CheckSetLivePhoto4dStatus(env), ANI_INVALID_ARGS,
        "Failed to check asset set live photo 4d status request operations");
    aniContext->assetChangeOperations = assetChangeOperations_;
    aniContext->addResourceTypes = addResourceTypes_;
    assetChangeOperations_.clear();
    addResourceTypes_.clear();
    ApplyAssetChangeRequestExecute(aniContext);

    ani_object err = {};
    aniContext->HandleError(env, err);
    return ANI_OK;
}

ani_object MediaAssetChangeRequestAni::SetCameraShotKey(ani_env *env, ani_object aniObject, ani_string shotKey)
{
    ANI_DEBUG_LOG("%{public}s is called", __func__);
    CHECK_COND_RET(env != nullptr, nullptr, "env is null");
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    std::string stdShotKey("");
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetString(env, shotKey, stdShotKey) == ANI_OK,
        "Failed to get shotKey");
    CHECK_COND_WITH_MESSAGE(env, stdShotKey.length() >= CAMERA_SHOT_KEY_SIZE, "Failed to check shotKey");

    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    CHECK_COND_WITH_MESSAGE(env, context->objectInfo != nullptr, "objectInfo is nullptr");

    auto changeRequest = context->objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is null");
    fileAsset->SetCameraShotKey(stdShotKey);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_CAMERA_SHOT_KEY);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SaveCameraPhoto(ani_env *env, ani_object aniObject)
{
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    CHECK_COND_WITH_MESSAGE(env, context->objectInfo != nullptr, "objectInfo is nullptr");

    auto changeRequest = context->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is null");

    if ((changeRequest->Contains(AssetChangeOperation::SET_EDIT_DATA) ||
        changeRequest->Contains(AssetChangeOperation::SET_CAMERA_EDIT_DATA)) &&
        !changeRequest->Contains(AssetChangeOperation::ADD_FILTERS)) {
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_FILTERS);
    }
    changeRequest->RecordChangeOperation(AssetChangeOperation::SAVE_CAMERA_PHOTO);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SaveCameraPhotoByImageFileType(ani_env *env, ani_object aniObject,
    ani_enum_item imageFileTypeAni)
{
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    int32_t imageFileType = 0;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env,
        imageFileTypeAni, imageFileType) == ANI_OK, "Failed to get imageFileType");
    changeRequest->SetImageFileType(imageFileType);
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is null");

    if ((changeRequest->Contains(AssetChangeOperation::SET_EDIT_DATA) ||
        changeRequest->Contains(AssetChangeOperation::SET_CAMERA_EDIT_DATA)) &&
        !changeRequest->Contains(AssetChangeOperation::ADD_FILTERS)) {
        changeRequest->RecordChangeOperation(AssetChangeOperation::ADD_FILTERS);
    }
    changeRequest->RecordChangeOperation(AssetChangeOperation::SAVE_CAMERA_PHOTO);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::DiscardCameraPhoto(ani_env *env, ani_object aniObject)
{
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");

    changeRequest->RecordChangeOperation(AssetChangeOperation::DISCARD_CAMERA_PHOTO);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetOrientation(ani_env *env, ani_object aniObject,
    ani_int orientation)
{
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is null");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    CHECK_COND_WITH_MESSAGE(env, context->objectInfo != nullptr, "objectInfo is null");
    int32_t orientationValue = 0;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetInt32(env, orientation, orientationValue) == ANI_OK,
        "Failed to get orientation");
    ANI_INFO_LOG("SetOrientation: %{public}d", orientationValue);
    if (std::find(ORIENTATION_ARRAY.begin(), ORIENTATION_ARRAY.end(), orientationValue) == ORIENTATION_ARRAY.end()) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Invalid orientation value");
        return nullptr;
    }
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();

    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is null");
    fileAsset->SetOrientation(orientationValue);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_ORIENTATION);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetSupportedWatermarkType(ani_env *env, ani_object aniObject,
    ani_enum_item watermarkTypeAni)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is null");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    int32_t watermarkType = 0;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env, watermarkTypeAni,
        watermarkType) == ANI_OK, "Failed to get watermarkType");
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckSupportedWatermarkType(watermarkType),
        "Failed to check watermark type");
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is null");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is null");
    fileAsset->SetSupportedWatermarkType(watermarkType);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_SUPPORTED_WATERMARK_TYPE);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetSupportedDeferredEffects(ani_env *env, ani_object aniObject,
    ani_int deferredEffects)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is null");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    CHECK_COND_WITH_MESSAGE(env, context->objectInfo != nullptr, "objectInfo is null");
    int32_t deferredEffectsValue = 0;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetInt32(env, deferredEffects, deferredEffectsValue) == ANI_OK,
        "Failed to get deferredEffects");
    ANI_INFO_LOG("SetSupportedDeferredEffects: %{public}d", deferredEffectsValue);
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckSupportedDeferredEffects(deferredEffectsValue),
        "Failed to check deferredEffects");
    auto changeRequest = context->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is null");
    fileAsset->SetSupportedDeferredEffects(deferredEffectsValue);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_SUPPORTED_DEFERRED_EFFECTS);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetDeferredEffectsStatus(ani_env *env, ani_object aniObject,
    ani_int deferredEffectStatus)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is null");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    CHECK_COND_WITH_MESSAGE(env, context->objectInfo != nullptr, "objectInfo is null");
    int32_t deferredEffectStatusValue = 0;
    CHECK_COND_WITH_MESSAGE(env,
        MediaLibraryAniUtils::GetInt32(env, deferredEffectStatus, deferredEffectStatusValue) == ANI_OK,
        "Failed to get deferredEffectStatus");
    ANI_INFO_LOG("SetDeferredEffectsStatus: %{public}d", deferredEffectStatusValue);
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDeferredEffectsStatus(deferredEffectStatusValue),
        "Failed to check deferredEffectStatus");
    auto changeRequest = context->objectInfo;
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is null");
    fileAsset->SetDeferredEffectsStatus(deferredEffectStatusValue);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_DEFERRED_EFFECTS_STATUS);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetVideoEnhancementAttr(ani_env *env, ani_object aniObject,
    ani_enum_item videoEnhancementType, ani_string photoId)
{
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is null");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    int32_t enhancementType = 0;
    string photoIdStr;
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryEnumAni::EnumGetValueInt32(env, videoEnhancementType,
        enhancementType) == ANI_OK, "Failed to get enhancementType");
    CHECK_COND_WITH_MESSAGE(env, MediaLibraryAniUtils::GetString(env, photoId, photoIdStr) == ANI_OK,
        "Failed to get photoId");
    auto changeRequest = context->objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, nullptr, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_RET(fileAsset != nullptr, nullptr, "fileAsset is nullptr");
    fileAsset->SetPhotoId(photoIdStr);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_VIDEO_ENHANCEMENT_ATTR);
    return ReturnAniUndefined(env);
}

static void GetWriteCacheHandlerExecute(std::unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    CHECK_NULL_PTR_RETURN_VOID(context->objectInfo, "objectInfo is null");
    int32_t ret = OpenWriteCacheHandler(*context);
    if (ret < 0) {
        ANI_ERR_LOG("Failed to open write cache handler, ret: %{public}d", ret);
        return;
    }
    context->fd = ret;
    context->objectInfo->RecordChangeOperation(AssetChangeOperation::GET_WRITE_CACHE_HANDLER);
}

static ani_int GetWriteCacheHandlerComplete(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext> &context)
{
    ani_int result {};
    CHECK_COND_RET(env != nullptr, result, "env is null");
    CHECK_COND_RET(context != nullptr, result, "objectInfo is null");
    ani_object errorObj {};
    if (context->error != ERR_DEFAULT || context->fd < 0) {
        ANI_ERR_LOG("GetWriteCacheHandler failed, error code: %{public}d, fd: %{public}d",
            context->error, context->fd);
        context->HandleError(env, errorObj);
    } else {
        if (MediaLibraryAniUtils::ToAniInt(env, context->fd, result) != ANI_OK) {
            ANI_ERR_LOG("ToAniInt fail");
        }
    }
    context.reset();
    return result;
}

ani_int MediaAssetChangeRequestAni::GetWriteCacheHandler(ani_env *env, ani_object aniObject)
{
    ANI_DEBUG_LOG("%{public}s is called", __func__);
    ani_double result {};
    CHECK_COND_RET(env != nullptr, result, "env is null");
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_RET(context != nullptr, result, "%{public}s: context is null", __func__);
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, aniObject);
    auto changeRequest = context->objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, result, "%{public}s: objectInfo is null", __func__);

    auto fileAsset = changeRequest->GetFileAssetInstance();
    if (fileAsset == nullptr) {
        AniError::ThrowError(env, JS_INNER_FAIL);
        return result;
    }
    if (changeRequest->IsMovingPhoto() || !CheckWriteOperation(env, changeRequest)) {
        AniError::ThrowError(env, JS_E_OPERATION_NOT_SUPPORT);
        return result;
    }
    GetWriteCacheHandlerExecute(context);
    return GetWriteCacheHandlerComplete(env, context);
}

static ani_object ParseArgsDeleteLocalAssetsPermanently(
    ani_env *env, ani_object aniContext, ani_object assets, unique_ptr<MediaAssetChangeRequestAniContext>& context,
    bool isUri = false)
{
    ANI_DEBUG_LOG("enter ParseArgsDeleteLocalAssetsPermanently.");
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    CHECK_COND(env, MediaAssetChangeRequestAni::InitUserFileClient(env, aniContext), JS_INNER_FAIL);

    ani_int length = 0;
    CHECK_COND_RET(MediaLibraryAniUtils::IsArray(env, assets) == ANI_TRUE, nullptr, "invalid parameter.");
    CHECK_COND_RET(env->Object_GetPropertyByName_Int(assets, "length", &length) == ANI_OK, nullptr,
        "Call method <get>length failed.");
    if (length > 0 && static_cast<size_t>(length) > BATCH_DELETE_MAX_NUMBER) {
        AniError::ThrowError(env, isUri ? JS_ERR_PARAMETER_INVALID : OHOS_INVALID_PARAM_CODE,
            "Exceeded the maximum batch output quantity, cannot be deleted.");
        return nullptr;
    }

    vector<ani_object> assetArray;
    CHECK_COND_RET(MediaLibraryAniUtils::GetAniValueArray(env, assets, assetArray) == ANI_OK, nullptr,
        "Failed to get uri array from assets");
    CHECK_COND_WITH_MESSAGE(env, !assetArray.empty(), "array is empty");

    if (assetArray.size() > BATCH_DELETE_MAX_NUMBER) {
        AniError::ThrowError(env, isUri ? JS_ERR_PARAMETER_INVALID : OHOS_INVALID_PARAM_CODE,
            "Exceeded the maximum batch output quantity, cannot be deleted.");
        return nullptr;
    }
    vector<string> deleteIds;
    for (const auto& asset : assetArray) {
        FileAssetAni *obj = FileAssetAni::Unwrap(env, static_cast<ani_object>(asset));
        CHECK_COND_WITH_MESSAGE(env, obj != nullptr, "Failed to get photo napi object");
        deleteIds.push_back(to_string(obj->GetFileId()));
    }
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    context->fileIds = deleteIds;
    context->predicates.In(PhotoColumn::MEDIA_ID, deleteIds);
    ani_object ret = nullptr;
    MediaLibraryAniUtils::ToAniBooleanObject(env, true, ret);
    return ret;
}

static void DeleteLocalAssetsPermanentlydExecute(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter DeleteLocalAssetsPermanentlydExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteLocalAssetsPermanentlydExecute");
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");

    CHECK_IF_EQUAL(!context->fileIds.empty(), "fileIds is empty");

    DeletePhotosCompletedReqBody reqBody;
    reqBody.fileIds = context->fileIds;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::DELETE_PHOTOS_COMPLETED);
    ANI_INFO_LOG("test before IPC::UserDefineIPCClient().Call");
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody);
    ANI_INFO_LOG("test after IPC::UserDefineIPCClient().Call");

    if (ret < 0) {
        context->SaveError(ret);
        ANI_ERR_LOG("Failed to delete assets from local album permanently, err: %{public}d", ret);
        return;
    }
}

static void DeleteLocalAssetsPermanentlyComplete(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter DeleteLocalAssetsPermanentlyCallback.");
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    ani_object errorObj {};
    if (context->error != ERR_DEFAULT) {
        context->HandleError(env, errorObj);
    }
    context.reset();
}

ani_object MediaAssetChangeRequestAni::DeleteLocalAssetsPermanently(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object assets)
{
    ANI_DEBUG_LOG("enter JSDeleteLocalAssetsPermanently.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsDeleteLocalAssetsPermanently(env, context, assets, asyncContext) != nullptr,
        "Failed to parse args");
    DeleteLocalAssetsPermanentlydExecute(env, asyncContext);
    DeleteLocalAssetsPermanentlyComplete(env, asyncContext);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::DeleteLocalAssetsPermanentlyWithUri(ani_env *env,
    [[maybe_unused]] ani_class clazz, ani_object context, ani_object assetUris)
{
    ANI_DEBUG_LOG("enter deleteLocalAssetsPermanentlyWithUri.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsDeleteLocalAssetsPermanently(
        env, context, assetUris, asyncContext, true) != nullptr, "Failed to parse args");
    DeleteLocalAssetsPermanentlydExecute(env, asyncContext);
    DeleteLocalAssetsPermanentlyComplete(env, asyncContext);
    return ReturnAniUndefined(env);
}

static ani_object ParseArgsDeleteAssetsPermanentlyWithUri(
    ani_env *env, ani_object aniContext, ani_object assetUris, unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter ParseArgsDeleteAssetsPermanentlyWithUri.");
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    CHECK_COND(env, MediaAssetChangeRequestAni::InitUserFileClient(env, aniContext), JS_E_INNER_FAIL);

    ani_int length = 0;
    CHECK_COND_RET(MediaLibraryAniUtils::IsArray(env, assetUris) == ANI_TRUE, nullptr, "invalid parameter.");
    CHECK_COND_RET(env->Object_GetPropertyByName_Int(assetUris, "length", &length) == ANI_OK, nullptr,
        "Call method <get>length failed.");
    if (length > 0 && static_cast<size_t>(length) > BATCH_DELETE_MAX_NUMBER) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID, "size of assetUris is 0 or over 500.");
        return nullptr;
    }

    vector<ani_object> uriArray;
    CHECK_COND_RET(MediaLibraryAniUtils::GetAniValueArray(env, assetUris, uriArray) == ANI_OK, nullptr,
        "Failed to get uri array from assetUris");
    CHECK_COND_WITH_MESSAGE(env, !uriArray.empty(), "array is empty");
 
    constexpr size_t sizeOfArray = 0;
    if (uriArray.size() > BATCH_DELETE_MAX_NUMBER || uriArray.size() == sizeOfArray) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID, "size of assetUris is 0 or over 500.");
        return nullptr;
    }
    vector<string> deleteIds;
    for (const auto& uri : uriArray) {
        FileAssetAni *obj = FileAssetAni::Unwrap(env, static_cast<ani_object>(uri));
        CHECK_COND_WITH_MESSAGE(env, obj != nullptr, "Failed to get photo napi object");
        deleteIds.push_back(to_string(obj->GetFileId()));
    }
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    context->fileIds = deleteIds;
    context->predicates.In(PhotoColumn::MEDIA_ID, deleteIds);
    ani_object ret = nullptr;
    MediaLibraryAniUtils::ToAniBooleanObject(env, true, ret);
    return ret;
}

static void DeleteAssetsPermanentlyWithUriExecute(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter DeleteAssetsPermanentlyWithUriExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteAssetsPermanentlyWithUriExecute");
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");

    CHECK_IF_EQUAL(!context->fileIds.empty(), "fileIds is empty");

    DeletePhotosCompletedReqBody reqBody;
    reqBody.fileIds = context->fileIds;
    uint32_t businessCode = static_cast<uint32_t>(MediaLibraryBusinessCode::DELETE_ASSETS_PERMANENTLY_WITH_URI);
    ANI_INFO_LOG("test before IPC::UserDefineIPCClient().Call");
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody);
    ANI_INFO_LOG("test after IPC::UserDefineIPCClient().Call");

    if (ret < 0) {
        if (ret == E_PERMISSION_DENIED || ret == -E_CHECK_SYSTEMAPP_FAIL) {
            context->SaveError(ret);
        } else {
            context->error = JS_E_INNER_FAIL;
        }
        ANI_ERR_LOG("Failed to delete assets from local album permanently, err: %{public}d", ret);
        return;
    }
}

static void DeleteAssetsPermanentlyWithUriComplete(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter DeleteAssetsPermanentlyWithUriComplete.");
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    ani_object errorObj {};
    if (context->error != ERR_DEFAULT) {
        context->HandleError(env, errorObj);
    }
    context.reset();
}

ani_object MediaAssetChangeRequestAni::DeleteAssetsPermanentlyWithUri(ani_env *env,
    [[maybe_unused]] ani_class clazz, ani_object context, ani_object assetUris)
{
    ANI_DEBUG_LOG("enter DeleteAssetsPermanentlyWithUri.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, ParseArgsDeleteAssetsPermanentlyWithUri(
        env, context, assetUris, asyncContext) != nullptr, "Failed to parse args");
    DeleteAssetsPermanentlyWithUriExecute(env, asyncContext);
    DeleteAssetsPermanentlyWithUriComplete(env, asyncContext);
    return ReturnAniUndefined(env);
}

static ani_object ParseArgsAssetsAndGetUris(ani_env *env, ani_object aniContext, ani_object assetUris,
    unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter ParseArgsAssetsAndGetUris.");
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    CHECK_COND(env, MediaAssetChangeRequestAni::InitUserFileClient(env, aniContext), JS_E_PARAM_INVALID);

    vector<string> uriArray;
    if (MediaLibraryAniUtils::GetStringArray(env, assetUris, uriArray) != ANI_OK) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID, "Argument must be array of strings");
        return nullptr;
    }
    if (uriArray.empty() || uriArray.size() > BATCH_DELETE_MAX_NUMBER) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID, "size of assetUris is 0 or over 500.");
        return nullptr;
    }

    vector<string> fileIds;
    fileIds.reserve(uriArray.size());
    for (const auto& uri : uriArray) {
        int32_t fileId = MediaLibraryAniUtils::GetFileIdFromPhotoUri(uri);
        if (fileId < 0) {
            AniError::ThrowError(env, JS_E_PARAM_INVALID, "Invalid URI format or empty fileId");
            return nullptr;
        }
        fileIds.push_back(to_string(fileId));
    }
    context->fileIds = move(fileIds);
    context->assetUris = move(uriArray);
    ani_object ret = nullptr;
    if (MediaLibraryAniUtils::ToAniBooleanObject(env, true, ret) != ANI_OK) {
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to create the parse result object");
        return nullptr;
    }
    return ret;
}

static void AlignResultsWithInputAssets(unique_ptr<MediaAssetChangeRequestAniContext>& context,
    const vector<AssetUriResult>& results)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    if (context->fileIds.size() != context->resultUris.size() ||
        context->fileIds.size() != context->resultSuccess.size()) {
        ANI_ERR_LOG("Result arrays are not aligned, fileIds: %{public}zu, resultUris: %{public}zu, "
            "resultSuccess: %{public}zu", context->fileIds.size(), context->resultUris.size(),
            context->resultSuccess.size());
        context->error = JS_E_INNER_FAIL;
        return;
    }
    // Align the per-item results with the input fileIds, so that each input uri has exactly one result.
    unordered_map<string, AssetUriResult> resultMap;
    resultMap.reserve(results.size());
    for (const auto& result : results) {
        resultMap[result.originalFileId] = result;
    }
    for (size_t i = 0; i < context->fileIds.size(); i++) {
        std::optional<AssetUriResult> result;
        if (i < results.size() && results[i].originalFileId == context->fileIds[i]) {
            result = results[i];
        } else {
            auto iter = resultMap.find(context->fileIds[i]);
            if (iter != resultMap.end()) {
                result = iter->second;
            }
        }
        if (!result.has_value() || !result->isSuccess || result->resultUri.empty()) {
            ANI_INFO_LOG("Failed to operate the asset, fileId: %{public}s, index: %{public}zu",
                context->fileIds[i].c_str(), i);
            continue;
        }
        context->resultUris[i] = result->resultUri;
        context->resultSuccess[i] = true;
    }
}

static void DeleteLocalAssetsAndGetUrisExecute(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter DeleteLocalAssetsAndGetUrisExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("DeleteLocalAssetsAndGetUrisExecute");
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    context->resultUris.assign(context->fileIds.size(), "");
    context->resultSuccess.assign(context->fileIds.size(), false);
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
        ANI_ERR_LOG("Failed to delete local assets, ret: %{public}d", ret);
        return;
    }
    AlignResultsWithInputAssets(context, respBody.results);
}

static void RecoverAssetsAndGetUrisExecute(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext>& context)
{
    ANI_DEBUG_LOG("enter RecoverAssetsAndGetUrisExecute.");
    MediaLibraryTracer tracer;
    tracer.Start("RecoverAssetsAndGetUrisExecute");
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    context->resultUris.assign(context->fileIds.size(), "");
    context->resultSuccess.assign(context->fileIds.size(), false);
    CHECK_IF_EQUAL(!context->assetUris.empty(), "assetUris is empty");

    RecoverAssetsAndGetUrisReqBody reqBody;
    reqBody.assets = context->assetUris;
    RecoverAssetsAndGetUrisRespBody respBody;
    uint32_t businessCode =
        static_cast<uint32_t>(MediaLibraryBusinessCode::ASSET_CHANGE_RECOVER_ASSETS_AND_GET_URIS);
    int32_t ret = IPC::UserDefineIPCClient().Call(businessCode, reqBody, respBody);
    if (ret < 0) {
        if (ret == E_PERMISSION_DENIED || ret == -E_CHECK_SYSTEMAPP_FAIL) {
            context->SaveError(ret);
        } else if (ret == -EINVAL) {
            context->error = JS_E_PARAM_INVALID;
        } else {
            context->error = JS_E_INNER_FAIL;
        }
        ANI_ERR_LOG("Failed to recover assets, ret: %{public}d", ret);
        return;
    }
    AlignResultsWithInputAssets(context, respBody.results);
}

static ani_object DeleteOrRecoverAssetsAndGetUrisComplete(ani_env *env, unique_ptr<MediaAssetChangeRequestAniContext>&
    context)
{
    ANI_DEBUG_LOG("enter DeleteOrRecoverAssetsAndGetUrisComplete.");
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "context is nullptr");
    if (context->error != ERR_DEFAULT) {
        ani_object errorObj {};
        context->HandleError(env, errorObj);
        return nullptr;
    }
    ani_object aniArray = nullptr;
    if (MediaLibraryAniUtils::ToAssetUriResultAniArray(env, context->assetUris,
        context->resultUris, context->resultSuccess, aniArray) != ANI_OK) {
        ANI_ERR_LOG("Failed to create the asset uri result array");
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to create the asset uri result array");
        return nullptr;
    }
    return aniArray;
}

ani_object MediaAssetChangeRequestAni::DeleteLocalAssetsAndGetUris(ani_env *env,
    [[maybe_unused]] ani_class clazz, ani_object context, ani_object assetUris)
{
    ANI_DEBUG_LOG("enter DeleteLocalAssetsAndGetUris.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAniContext>();
    if (ParseArgsAssetsAndGetUris(env, context, assetUris, asyncContext) == nullptr) {
        return nullptr;
    }
    DeleteLocalAssetsAndGetUrisExecute(env, asyncContext);
    return DeleteOrRecoverAssetsAndGetUrisComplete(env, asyncContext);
}

ani_object MediaAssetChangeRequestAni::RecoverAssetsAndGetUris(ani_env *env,
    [[maybe_unused]] ani_class clazz, ani_object context, ani_object assetUris)
{
    ANI_DEBUG_LOG("enter RecoverAssetsAndGetUris.");
    auto asyncContext = make_unique<MediaAssetChangeRequestAniContext>();
    if (ParseArgsAssetsAndGetUris(env, context, assetUris, asyncContext) == nullptr) {
        return nullptr;
    }
    RecoverAssetsAndGetUrisExecute(env, asyncContext);
    return DeleteOrRecoverAssetsAndGetUrisComplete(env, asyncContext);
}

ani_object MediaAssetChangeRequestAni::SetFavorite(ani_env *env, ani_object object, ani_boolean favoriteState)
{
    auto context = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "Failed to create asyncContext");
    bool isFavorite = static_cast<bool>(favoriteState);
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, object);
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    if (changeRequest->GetFileAssetInstance()->GetIsShared() == static_cast<int32_t>(PhotoSharedType::SHARED)) {
        AniError::ThrowError(env, JS_INNER_FAIL, "This operation is not supported for assets in shared albums");
        return nullptr;
    }
    changeRequest->GetFileAssetInstance()->SetFavorite(isFavorite);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_FAVORITE);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetHidden(ani_env *env, ani_object object, ani_boolean hiddenState)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto context = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "Failed to create asyncContext");
    bool isHidden = static_cast<bool>(hiddenState);
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, object);
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env,
        changeRequest->GetFileAssetInstance()->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    changeRequest->GetFileAssetInstance()->SetHidden(isHidden);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_HIDDEN);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetLivePhoto4dStatus(
    ani_env *env, ani_object object, ani_int livePhoto4dStatus, ani_string livePhoto4dLatestPair)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return ReturnAniUndefined(env);
    }
    auto changeRequest = MediaAssetChangeRequestAni::Unwrap(env, object);
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND(env, fileAsset != nullptr, JS_INNER_FAIL);
    fileAsset->SetLivePhoto4dStatus(static_cast<int32_t>(livePhoto4dStatus));
    std::string latestPair;
    MediaLibraryAniUtils::GetString(env, livePhoto4dLatestPair, latestPair);
    if (!latestPair.empty()) {
        fileAsset->SetLivePhoto4dLatestPair(latestPair);
    }
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_LIVEPHOTO_4D_STATUS);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetHiddenAttribute(ani_env *env, ani_object object, ani_boolean fileHiddenState)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "Failed to create asyncContext");
    bool isFileHidden = static_cast<bool>(fileHiddenState);
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, object);
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    changeRequest->GetFileAssetInstance()->SetFileHidden(isFileHidden);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_HIDDEN_ATTRIBUTE);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetTitleByFile(ani_env *env, ani_object object, ani_string name)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    std::string title;
    ani_status status = MediaLibraryAniUtils::GetParamStringPathMax(env, name, title);
    CHECK_COND_RET(status == ANI_OK, nullptr, "Failed to parse args");

    auto context = std::make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "Failed to create asyncContext");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, object);
    auto changeRequest = context->objectInfo;
    CHECK_COND_RET(changeRequest != nullptr, nullptr, "changeRequest is nullptr");
    CHECK_COND_RET(changeRequest->GetFileAssetInstance() != nullptr, nullptr, "fileAsset is nullptr");

    std::string extension = MediaFileUtils::SplitByChar(changeRequest->GetFileAssetInstance()->GetDisplayName(), '.');
    std::string displayName = title + "." + extension;
    CHECK_COND_WITH_RET_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName, false, false) == E_OK,
        nullptr, "Invalid display name.");

    changeRequest->GetFileAssetInstance()->SetDisplayName(displayName);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_DISPLAY_NAME_BY_FILE);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetUserComment(ani_env *env, ani_object object, ani_string userComment)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }

    auto context = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "Failed to create asyncContext");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, object);
    CHECK_COND_WITH_MESSAGE(env, context->objectInfo != nullptr, "Failed to parse args");
    string userCommentValue;
    ani_status status = MediaLibraryAniUtils::GetParamStringPathMax(env, userComment, userCommentValue);
    CHECK_COND_WITH_MESSAGE(env, status == ANI_OK, "Failed to parse args");
    CHECK_COND_WITH_MESSAGE(env, userCommentValue.length() <= USER_COMMENT_MAX_LEN, "user comment too long");
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env,
        changeRequest->GetFileAssetInstance()->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    changeRequest->GetFileAssetInstance()->SetUserComment(userCommentValue);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_USER_COMMENT);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetLocation(ani_env *env, ani_object object,
    ani_double longitude, ani_double latitude)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return nullptr;
    }
    auto context = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "Failed to create asyncContext");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, object);
    CHECK_COND_WITH_MESSAGE(env, context->objectInfo != nullptr, "Failed to parse args");
    double longitudeValue;
    double latitudeValue;
    ani_status status = MediaLibraryAniUtils::GetDouble(env, longitude, longitudeValue);
    CHECK_COND_WITH_MESSAGE(env, status == ANI_OK, "Failed to get Longitude");
    status = MediaLibraryAniUtils::GetDouble(env, latitude, latitudeValue);
    CHECK_COND_WITH_MESSAGE(env, status == ANI_OK, "Failed to get Latitude");
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    CHECK_COND(env, changeRequest->GetFileAssetInstance() != nullptr, JS_INNER_FAIL);
    CHECK_COND_WITH_MESSAGE(env,
        changeRequest->GetFileAssetInstance()->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    changeRequest->GetFileAssetInstance()->SetLongitude(longitudeValue);
    changeRequest->GetFileAssetInstance()->SetLatitude(latitudeValue);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_LOCATION);
    return ReturnAniUndefined(env);
}

ani_object MediaAssetChangeRequestAni::SetTitle(ani_env *env, ani_object object, ani_string title)
{
    string title_str;
    ani_status status = MediaLibraryAniUtils::GetParamStringPathMax(env, title, title_str);
    CHECK_COND_WITH_MESSAGE(env, status == ANI_OK, "Failed to parse args");
    CHECK_COND_WITH_MESSAGE(env, title_str.length() <= USER_COMMENT_MAX_LEN, "user comment too long");

    auto context = make_unique<MediaAssetChangeRequestAniContext>();
    CHECK_COND_WITH_MESSAGE(env, context != nullptr, "Failed to create context");
    context->objectInfo = MediaAssetChangeRequestAni::Unwrap(env, object);
    auto changeRequest = context->objectInfo;
    CHECK_COND_WITH_MESSAGE(env, changeRequest != nullptr, "changeRequest is nullptr");
    auto fileAsset = changeRequest->GetFileAssetInstance();
    CHECK_COND_WITH_MESSAGE(env, fileAsset != nullptr, "fileAsset is nullptr");
    CHECK_COND_WITH_MESSAGE(env, fileAsset->GetIsShared() != static_cast<int32_t>(PhotoSharedType::SHARED),
        "This operation is not supported for assets in shared albums");
    string extension = MediaFileUtils::SplitByChar(fileAsset->GetDisplayName(), '.');
    string displayName = title_str + "." + extension;
    CHECK_COND_WITH_MESSAGE(env, MediaFileUtils::CheckDisplayName(displayName, true) == E_OK, "Invalid title");
    fileAsset->SetTitle(title_str);
    fileAsset->SetDisplayName(displayName);
    changeRequest->RecordChangeOperation(AssetChangeOperation::SET_TITLE);
    // Merge the creation and SET_TITLE operations.
    if (changeRequest->Contains(AssetChangeOperation::CREATE_FROM_SCRATCH) ||
        changeRequest->Contains(AssetChangeOperation::CREATE_FROM_URI)) {
        changeRequest->creationValuesBucket_.valuesMap[CONST_MEDIA_DATA_DB_NAME] = displayName;
        changeRequest->creationValuesBucket_.valuesMap[PhotoColumn::MEDIA_TITLE] = title_str;
    }
    return ReturnAniUndefined(env);
}

void MediaAssetChangeRequestAni::PutStringToCreationValue(const std::string &columnName, const std::string &val)
{
    creationValuesBucket_.Put(columnName, val);
}
} // namespace OHOS::Media
