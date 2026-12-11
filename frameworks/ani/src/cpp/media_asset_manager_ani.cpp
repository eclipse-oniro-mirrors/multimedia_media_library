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
#define MLOG_TAG "MediaAssetManagerAni"
#include "media_asset_manager_ani.h"

#include <sys/sendfile.h>
#include <uuid.h>

#include "access_token.h"
#include "accesstoken_kit.h"
#include "adapted_vo.h"
#include "ani_class_name.h"
#include "directory_ex.h"
#include "file_uri.h"
#include "ipc_skeleton.h"
#include "media_asset_rdbstore.h"
#include "media_call_transcode.h"
#include "media_file_uri.h"
#include "media_file_utils.h"
#include "media_uri_utils.h"
#include "media_library_ani.h"
#include "media_pure_file_utils.h"
#include "medialibrary_ani_utils.h"
#include "medialibrary_ani_utils_ext.h"
#include "medialibrary_business_code.h"
#include "medialibrary_client_errno.h"
#include "medialibrary_errno.h"
#include "medialibrary_tracer.h"
#include "medialibrary_operation.h"
#include "moving_photo_ani.h"
#include "moving_photo_file_utils.h"
#include "moving_photo_call_transcoder.h"
#include "permission_utils.h"
#include "picture_handle_client.h"
#include "query_photo_vo.h"
#include "query_composite_auxiliary_image_vo.h"
#include "result_set_utils.h"
#include "userfile_client.h"
#include "image_source_taihe_ani.h"
#include "picture_taihe_ani.h"
#include "user_define_ipc_client.h"

namespace OHOS::Media {
static std::mutex multiStagesCaptureLock;
static std::mutex registerTaskLock;
static std::mutex inProcessUriMapMutex;
static std::mutex multiStagesObserverMapMutex;

const int32_t LOW_QUALITY_IMAGE = 1;
const int32_t HIGH_QUALITY_IMAGE = 0;

const int32_t UUID_STR_LENGTH = 37;
const int32_t MAX_URI_SIZE = 384; // 256 for display name and 128 for relative path
const int32_t REQUEST_ID_MAX_LEN = 64;

const std::string HIGH_TEMPERATURE = "high_temperature";

static const std::string URI_TYPE = "uriType";
static const std::string TYPE_PHOTOS = "1";

static std::map<std::string, std::shared_ptr<MultiStagesTaskObserver>> multiStagesObserverMap;
static std::map<std::string, std::map<std::string, AssetHandler*>> inProcessUriMap;
static SafeMap<std::string, AssetHandler*> inProcessFastRequests;
static SafeMap<std::string, AssetHandler*> onPreparedResult_;
static SafeMap<std::string, ani_object> onPreparedResultValue_;
static SafeMap<std::string, bool> isTranscoderMap_;

ani_status MediaAssetManagerAni::Init(ani_env *env)
{
    static const char *className = PAH_ANI_CLASS_MEDIA_MANAGER.c_str();
    ani_class cls;
    CHECK_COND_RET(env != nullptr, ANI_ERROR, "env is null");
    ani_status status = env->FindClass(className, &cls);
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to find class: %{public}s", className);
        return status;
    }

    std::array staticMethods = {
        ani_native_function {"requestImageInner", nullptr, reinterpret_cast<void *>(RequestImage)},
        ani_native_function {"requestImageDataInner", nullptr, reinterpret_cast<void *>(RequestImageData)},
        ani_native_function {"requestCompositeAuxiliaryImageDataInner", nullptr,
            reinterpret_cast<void *>(RequestCompositeAuxiliaryImageData)},
        ani_native_function {"requestMovingPhotoInner", nullptr, reinterpret_cast<void *>(RequestMovingPhoto)},
        ani_native_function {"cancelRequestInner", nullptr, reinterpret_cast<void *>(CancelRequest)},
        ani_native_function {"quickRequestImageInner", nullptr, reinterpret_cast<void *>(RequestEfficientImage)},
        ani_native_function {"requestVideoFileInner", nullptr, reinterpret_cast<void *>(RequestVideoFile)},
        ani_native_function {"loadMovingPhotoInner", nullptr, reinterpret_cast<void *>(LoadMovingPhoto)},
        ani_native_function {"loadSingleFileMovingPhotoInner", nullptr,
            reinterpret_cast<void *>(LoadSingleFileMovingPhoto)},
    };

    status = env->Class_BindStaticNativeMethods(cls, staticMethods.data(), staticMethods.size());
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to bind native staticMethods to: %{public}s", className);
        return status;
    }
    return ANI_OK;
}

static bool HasReadPermission()
{
    Security::AccessToken::AccessTokenID tokenCaller = IPCSkeleton::GetSelfTokenID();
    int result = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenCaller, PERM_READ_IMAGEVIDEO);
    return result == Security::AccessToken::PermissionState::PERMISSION_GRANTED;
}

static AssetHandler* CreateAssetHandler(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context,
    const std::shared_ptr<AniMediaAssetDataHandler> &handler, ThreadFunctionOnData func)
{
    CHECK_COND_RET(context != nullptr, nullptr, "context is null");
    CHECK_COND_RET(env != nullptr, nullptr, "env is null");
    ani_vm *etsVm = nullptr;
    CHECK_COND_RET(env->GetVM(&etsVm) == ANI_OK && etsVm != nullptr, nullptr, "Failed to get ani_vm");

    AssetHandler *assetHandler =
        new AssetHandler(etsVm, context->photoId, context->requestId, context->photoUri, handler, func);
    CHECK_COND_RET(assetHandler != nullptr, nullptr, "assetHandler is null");
    ANI_DEBUG_LOG("[AssetHandler create] request created");
    return assetHandler;
}

static void DeleteAssetHandlerSafe(AssetHandler *handler, ani_env *env)
{
    if (handler != nullptr) {
        if (handler->dataHandler != nullptr) {
            handler->dataHandler->DeleteAniReference(env);
        }
        if (handler->threadSafeFunc != nullptr) {
            handler->threadSafeFunc = nullptr;
        }
        delete handler;
        handler = nullptr;
    }
}

static void DeleteProcessHandlerSafe(ProgressHandler *handler, ani_env *env)
{
    if (handler == nullptr) {
        return;
    }
    if (handler->progressRef != nullptr) {
        ani_env *cleanupEnv = env;
        bool attached = false;
        if (cleanupEnv == nullptr && handler->etsVm != nullptr &&
            handler->etsVm->AttachCurrentThread(nullptr, ANI_VERSION_1, &cleanupEnv) == ANI_OK) {
            attached = true;
        }
        if (cleanupEnv != nullptr) {
            cleanupEnv->GlobalReference_Delete(handler->progressRef);
        }
        handler->progressRef = nullptr;
        if (attached) {
            handler->etsVm->DetachCurrentThread();
        }
    }
    delete handler;
    handler = nullptr;
}

static void InsertInProcessMapRecord(const std::string &requestUri, const std::string &requestId,
    AssetHandler *handler)
{
    std::lock_guard<std::mutex> lock(multiStagesCaptureLock);
    std::map<std::string, AssetHandler*> assetHandler;
    auto uriLocal = MediaFileUtils::GetUriWithoutDisplayname(requestUri);
    if (inProcessUriMap.find(uriLocal) != inProcessUriMap.end()) {
        assetHandler = inProcessUriMap[uriLocal];
        assetHandler[requestId] = handler;
        inProcessUriMap[uriLocal] = assetHandler;
    } else {
        assetHandler[requestId] = handler;
        inProcessUriMap[uriLocal] = assetHandler;
    }
}

// Do not use directly
static void DeleteRecordNoLock(const std::string &requestUri, const std::string &requestId)
{
    auto uriLocal = MediaFileUtils::GetUriWithoutDisplayname(requestUri);
    auto uriHightemp = uriLocal + HIGH_TEMPERATURE;

    std::lock_guard<std::mutex> uriMapLock(inProcessUriMapMutex);
    if (inProcessUriMap.find(uriLocal) == inProcessUriMap.end()) {
        return;
    }

    std::map<std::string, AssetHandler*> assetHandlers = inProcessUriMap[uriLocal];
    if (assetHandlers.find(requestId) == assetHandlers.end()) {
        return;
    }

    assetHandlers.erase(requestId);
    if (!assetHandlers.empty()) {
        inProcessUriMap[uriLocal] = assetHandlers;
        return;
    }

    inProcessUriMap.erase(uriLocal);

    std::lock_guard<std::mutex> observerMapLock(multiStagesObserverMapMutex);
    if (multiStagesObserverMap.find(uriLocal) != multiStagesObserverMap.end()) {
        UserFileClient::UnregisterObserverExt(Uri(uriLocal),
            static_cast<std::shared_ptr<DataShare::DataShareObserver>>(multiStagesObserverMap[uriLocal]));
    }
    if (multiStagesObserverMap.find(uriHightemp) != multiStagesObserverMap.end()) {
        UserFileClient::UnregisterObserverExt(Uri(uriHightemp),
            static_cast<std::shared_ptr<DataShare::DataShareObserver>>(multiStagesObserverMap[uriHightemp]));
    }
    multiStagesObserverMap.erase(uriLocal);
    multiStagesObserverMap.erase(uriHightemp);
}

static void DeleteInProcessMapRecord(const std::string &requestUri, const std::string &requestId)
{
    DeleteRecordNoLock(requestUri, requestId);
}

static int32_t IsInProcessInMapRecord(const std::string &requestId, AssetHandler* &handler)
{
    for (auto record : inProcessUriMap) {
        if (record.second.find(requestId) != record.second.end()) {
            handler = record.second[requestId];
            return true;
        }
    }

    return false;
}

static AssetHandler* InsertDataHandler(NotifyMode notifyMode, ani_env *env,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(context != nullptr, nullptr, "context is null");
    ani_ref dataHandlerRef;
    ThreadFunctionOnData threadSafeFunc;
    if (notifyMode == NotifyMode::FAST_NOTIFY) {
        dataHandlerRef = context->dataHandlerRef;
        context->dataHandlerRef = nullptr;
        threadSafeFunc = context->onDataPreparedPtr;
    } else {
        dataHandlerRef = context->dataHandlerRef2;
        context->dataHandlerRef2 = nullptr;
        threadSafeFunc = context->onDataPreparedPtr2;
    }
    std::shared_ptr<AniMediaAssetDataHandler> mediaAssetDataHandler = make_shared<AniMediaAssetDataHandler>(
        env, dataHandlerRef, context->returnDataType, context->photoUri, context->destUri,
        context->sourceMode);
    CHECK_COND_RET(mediaAssetDataHandler != nullptr, nullptr, "mediaAssetDataHandler is null");
    mediaAssetDataHandler->SetCompatibleMode(context->compatibleMode);
    mediaAssetDataHandler->SetNotifyMode(notifyMode);
    mediaAssetDataHandler->SetCompositeAuxiliary(context->isCompositeAuxiliary);
    mediaAssetDataHandler->SetCompositeFd(context->compositeFd);
    mediaAssetDataHandler->SetRequestId(context->requestId);
    mediaAssetDataHandler->SetProgressHandlerRef(context->progressHandlerRef);
    mediaAssetDataHandler->SetThreadsafeFunction(context->onProgressPtr);

    AssetHandler *assetHandler = CreateAssetHandler(env, context, mediaAssetDataHandler, threadSafeFunc);
    CHECK_COND_RET(assetHandler != nullptr, nullptr, "assetHandler is null");
    assetHandler->photoQuality = context->photoQuality;
    assetHandler->needsExtraInfo = context->needsExtraInfo;
    ANI_INFO_LOG("Add %{public}d, %{public}s, %{public}s", notifyMode,
        MediaFileUtils::DesensitizeUri(context->photoUri).c_str(), context->requestId.c_str());

    switch (notifyMode) {
        case NotifyMode::FAST_NOTIFY: {
            inProcessFastRequests.EnsureInsert(context->requestId, assetHandler);
            break;
        }
        case NotifyMode::WAIT_FOR_HIGH_QUALITY: {
            InsertInProcessMapRecord(context->photoUri, context->requestId, assetHandler);
            break;
        }
        default:
            break;
    }
    return assetHandler;
}

static void DeleteDataHandler(NotifyMode notifyMode, const std::string &requestUri, const std::string &requestId)
{
    std::lock_guard<std::mutex> lock(multiStagesCaptureLock);
    auto uriLocal = MediaFileUtils::GetUriWithoutDisplayname(requestUri);
    ANI_INFO_LOG("Rmv %{public}d, %{public}s, %{public}s", notifyMode,
        MediaFileUtils::DesensitizeUri(requestUri).c_str(), requestId.c_str());
    if (notifyMode == NotifyMode::WAIT_FOR_HIGH_QUALITY) {
        DeleteInProcessMapRecord(uriLocal, requestId);
    }
    inProcessFastRequests.Erase(requestId);
}

static bool IsMovingPhoto(int32_t photoSubType, int32_t effectMode, int32_t sourceMode)
{
    return photoSubType == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
        (MediaLibraryAniUtils::IsSystemApp() && sourceMode == static_cast<int32_t>(SourceMode::ORIGINAL_MODE) &&
        effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY));
}

static ani_status ParseArgGetPhotoAsset(ani_env *env, ani_object photoAsset,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_WITH_RET_MESSAGE(env, photoAsset != nullptr, ANI_INVALID_ARGS,
        "ParseArgGetPhotoAsset failed to get photoAsset");
    CHECK_COND_WITH_RET_MESSAGE(env, context != nullptr, ANI_INVALID_ARGS, "context is nullptr");

    FileAssetAni *obj = FileAssetAni::Unwrap(env, photoAsset);
    CHECK_COND_WITH_RET_MESSAGE(env, obj != nullptr, ANI_INVALID_ARGS, "Failed to parse photo asset");
    context->fileId = obj->GetFileId();
    context->photoUri = obj->GetFileUri();
    context->displayName = obj->GetFileDisplayName();
    CHECK_COND_WITH_RET_MESSAGE(env, obj->GetFileAssetInstance() != nullptr, ANI_INVALID_ARGS,
        "FileAssetInstance is null");
    context->userId = obj->GetFileAssetInstance()->GetUserId();
    return ANI_OK;
}

static ani_status GetDeliveryMode(ani_env *env, ani_object requestOptions, DeliveryMode &deliveryMode)
{
    ani_object deliveryModeAni {};
    CHECK_STATUS_RET(MediaLibraryAniUtils::GetProperty(env, requestOptions, "deliveryMode", deliveryModeAni),
        "Failed to check deliveryMode");
    if (MediaLibraryAniUtils::IsUndefined(env, deliveryModeAni) == ANI_TRUE) {
        ANI_ERR_LOG("No delivery mode specified");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "No delivery mode specified");
        return ANI_INVALID_ARGS;
    }
    int mode = -1;
    CHECK_STATUS_RET(MediaLibraryEnumAni::EnumGetValueInt32(env, static_cast<ani_enum_item>(deliveryModeAni), mode),
        "Failed to parse deliveryMode argument value");

    // source mode's valid range is 0 - 2
    if (mode < 0 || mode > 2) {
        ANI_ERR_LOG("delivery mode invalid argument");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "delivery mode invalid argument");
        return ANI_INVALID_ARGS;
    }
    deliveryMode = static_cast<DeliveryMode>(mode);
    return ANI_OK;
}

static ani_status GetSourceMode(ani_env *env, ani_object requestOptions, SourceMode &sourceMode)
{
    ani_object sourceModeAni {};
    CHECK_STATUS_RET(MediaLibraryAniUtils::GetProperty(env, requestOptions, "sourceMode", sourceModeAni),
        "Failed to check sourceMode");
    if (MediaLibraryAniUtils::IsUndefined(env, sourceModeAni) == ANI_TRUE) {
        // use default source mode
        sourceMode = SourceMode::EDITED_MODE;
        return ANI_OK;
    } else if (!MediaLibraryAniUtils::IsSystemApp()) {
        ANI_ERR_LOG("Source mode is only available to system apps");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "Source mode is only available to system apps");
        return ANI_INVALID_ARGS;
    }
    int mode = -1;
    CHECK_STATUS_RET(MediaLibraryEnumAni::EnumGetValueInt32(env, static_cast<ani_enum_item>(sourceModeAni), mode),
        "Failed to parse sourceMode argument value");

    // source mode's valid range is 0 - 1
    if (mode < 0 || mode > 1) {
        ANI_ERR_LOG("source mode invalid");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "invalid source mode value");
        return ANI_INVALID_ARGS;
    }
    sourceMode = static_cast<SourceMode>(mode);
    return ANI_OK;
}

static ani_status ParseArgGetRequestOption(ani_env *env, ani_object requestOptions,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    CHECK_STATUS_RET(GetDeliveryMode(env, requestOptions, context->deliveryMode), "Failed to parse deliveryMode");
    CHECK_STATUS_RET(GetSourceMode(env, requestOptions, context->sourceMode), "Failed to parse sourceMode");
    return ANI_OK;
}

static ani_status ParseArgGetDestPath(ani_env *env, ani_object param,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    if (param == nullptr) {
        ANI_ERR_LOG("destPath arg is invalid");
        return ANI_INVALID_ARGS;
    }
    std::string destPath;
    CHECK_STATUS_RET(MediaLibraryAniUtils::GetProperty(env, param, "fileUri", destPath), "parse fileUri fail");
    if (destPath.empty()) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "failed to get destPath napi object");
        return ANI_INVALID_ARGS;
    }
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    context->destUri = destPath;
    return ANI_OK;
}

static ani_status GetCompatibleMode(ani_env *env, ani_object requestOptions, CompatibleMode& compatibleMode)
{
    ani_object compatibleModeAni {};
    CHECK_STATUS_RET(MediaLibraryAniUtils::GetProperty(env, requestOptions, "compatibleMode", compatibleModeAni),
        "Failed to check compatibleMode");
    if (MediaLibraryAniUtils::IsUndefined(env, compatibleModeAni) == ANI_TRUE) {
        ANI_INFO_LOG("compatible mode is null");
        compatibleMode = CompatibleMode::ORIGINAL_FORMAT_MODE;
        return ANI_OK;
    }
    int mode = static_cast<int>(CompatibleMode::ORIGINAL_FORMAT_MODE);
    CHECK_STATUS_RET(MediaLibraryEnumAni::EnumGetValueInt32(env, static_cast<ani_enum_item>(compatibleModeAni), mode),
        "Failed to parse compatibleMode argument value");

    if (static_cast<CompatibleMode>(mode) < CompatibleMode::ORIGINAL_FORMAT_MODE ||
        static_cast<CompatibleMode>(mode) > CompatibleMode::COMPATIBLE_FORMAT_MODE) {
        ANI_ERR_LOG("compatible mode invalid argument ");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "invalid compatible mode value");
        return ANI_INVALID_ARGS;
    }
#if !defined(USE_VIDEO_PROCESSING_ENGINE) || !defined(USE_VIDEO_PROCESSING_ENGINE_EXT)
    if (static_cast<CompatibleMode>(mode) == CompatibleMode::COMPATIBLE_FORMAT_MODE) {
        ANI_ERR_LOG("current environment not support transcoder");
        AniError::ThrowError(env, OHOS_NOT_SUPPORT_TRANSCODER_CODE, "not support transcoder");
        return ANI_INVALID_ARGS;
    }
#endif
    compatibleMode = static_cast<CompatibleMode>(mode);
    return ANI_OK;
}

static ani_status GetMediaAssetProgressHandler(ani_env *env, ani_object requestOptions,
    ani_object &mediaAssetProgressHandler)
{
    CHECK_COND_LOG_THROW_RETURN_RET(env, requestOptions != nullptr, OHOS_INVALID_PARAM_CODE,
        "MediaAssetProgressHandler invalid argument", ANI_INVALID_ARGS, "MediaAssetProgressHandler is nullptr");

    ani_object progressHandlerAni {};
    ani_status status =
        MediaLibraryAniUtils::GetProperty(env, requestOptions, "mediaAssetProgressHandler", progressHandlerAni);
    CHECK_COND_LOG_THROW_RETURN_RET(env, status == ANI_OK, OHOS_INVALID_PARAM_CODE,
        "failed to get mediaAssetProgressHandler ", ANI_INVALID_ARGS,
        "failed to get mediaAssetProgressHandler, ani status: %{public}d", static_cast<int>(status));
    if (MediaLibraryAniUtils::IsUndefined(env, progressHandlerAni) == ANI_TRUE) {
        ANI_INFO_LOG("MediaAssetProgressHandler is null");
        mediaAssetProgressHandler = nullptr;
        return ANI_OK;
    }

    ani_method onProgress {};
    status = MediaLibraryAniUtils::FindClassMethod(env, PAH_ANI_CLASS_MEDIA_PROGRESS_HANDLER,
        std::string(ON_PROGRESS_FUNC), &onProgress);
    CHECK_COND_LOG_THROW_RETURN_RET(env, status == ANI_OK, OHOS_INVALID_PARAM_CODE,
        "unable to get onProgress function", ANI_INVALID_ARGS,
        "failed to get onProgress function, ani status: %{public}d", static_cast<int>(status));
    CHECK_COND_LOG_THROW_RETURN_RET(env, onProgress != nullptr, OHOS_INVALID_PARAM_CODE,
        "invalid onProgress", ANI_INVALID_ARGS, "onProgress is nullptr");
    mediaAssetProgressHandler = progressHandlerAni;
    return ANI_OK;
}

static ani_status ParseArgGetRequestOptionMore(ani_env *env, ani_object requestOptions,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    CHECK_STATUS_RET(GetCompatibleMode(env, requestOptions, context->compatibleMode),
        "Failed to parse compatibleMode");
    if (GetMediaAssetProgressHandler(env, requestOptions, context->mediaAssetProgressHandler) != ANI_OK) {
        ANI_ERR_LOG("requestMedia GetMediaAssetProgressHandler error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia GetMediaAssetProgressHandler error");
        return ANI_INVALID_ARGS;
    }
    return ANI_OK;
}

static ani_status ParseArgGetDataHandler(ani_env *env, ani_object dataHandler,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(context != nullptr, ANI_INVALID_ARGS, "context is null");
    CHECK_COND_LOG_THROW_RETURN_RET(env, MediaLibraryAniUtils::IsUndefined(env, dataHandler) == ANI_FALSE,
        OHOS_INVALID_PARAM_CODE, "invalid data handler", ANI_INVALID_ARGS, "data handler is nullptr");
    context->dataHandler = dataHandler;

    ani_method onDataPrepared {};
    ani_status status = MediaLibraryAniUtils::FindClassMethod(env, PAH_ANI_CLASS_MEDIA_DATA_HANDLER,
        std::string(ON_DATA_PREPARED_FUNC), &onDataPrepared);
    CHECK_COND_LOG_THROW_RETURN_RET(env, status == ANI_OK, OHOS_INVALID_PARAM_CODE,
        "unable to get onDataPrepared function", ANI_INVALID_ARGS,
        "failed to get property onDataPrepared, ani status: %{public}d", static_cast<int>(status));
    CHECK_COND_LOG_THROW_RETURN_RET(env, onDataPrepared != nullptr, OHOS_INVALID_PARAM_CODE,
        "invalid onDataPrepared", ANI_INVALID_ARGS, "onDataPrepared is nullptr");
    context->needsExtraInfo = true;
    return ANI_OK;
}

static ani_status ParseArgGetEfficientImageDataHandler(ani_env *env, ani_object dataHandler,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    CHECK_COND_LOG_THROW_RETURN_RET(env, MediaLibraryAniUtils::IsUndefined(env, dataHandler) == ANI_FALSE,
        OHOS_INVALID_PARAM_CODE, "efficient data handler invalid argument",
        ANI_INVALID_ARGS, "efficient data handler is nullptr");
    context->dataHandler = dataHandler;

    ani_method onDataPrepared {};
    ani_status status = MediaLibraryAniUtils::FindClassMethod(env, PAH_ANI_CLASS_MEDIA_DATA_HANDLER,
        std::string(ON_DATA_PREPARED_FUNC), &onDataPrepared);
    CHECK_COND_LOG_THROW_RETURN_RET(env, status == ANI_OK, OHOS_INVALID_PARAM_CODE,
        "unable to get onDataPrepared function", ANI_INVALID_ARGS,
        "failed to get type of efficient data handler, ani status: %{public}d", static_cast<int>(status));
    CHECK_COND_LOG_THROW_RETURN_RET(env, onDataPrepared != nullptr, OHOS_INVALID_PARAM_CODE,
        "invalid onDataPrepared", ANI_INVALID_ARGS, "onDataPrepared is nullptr");
    context->needsExtraInfo = true;
    return ANI_OK;
}

static ani_status ParseArgsForRequestMovingPhoto(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context,
    ani_object asset, ani_object requestOptions, ani_object dataHandler)
{
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    FileAssetAni *fileAssetAni = FileAssetAni::Unwrap(env, asset);
    CHECK_COND_WITH_RET_MESSAGE(env, fileAssetAni != nullptr, ANI_INVALID_ARGS, "Failed to parse photo asset");
    auto fileAssetPtr = fileAssetAni->GetFileAssetInstance();
    CHECK_COND_RET(fileAssetPtr != nullptr, ANI_ERROR, "fileAssetPtr is null");
    CHECK_COND_WITH_RET_MESSAGE(env, fileAssetPtr != nullptr, ANI_INVALID_ARGS, "fileAsset is null");
    context->photoUri = fileAssetPtr->GetUri();
    context->fileId = fileAssetPtr->GetId();
    context->returnDataType = ReturnDataType::TYPE_MOVING_PHOTO;
    context->hasReadPermission = HasReadPermission();
    context->subType = PhotoSubType::MOVING_PHOTO;
    context->userId = fileAssetPtr->GetUserId();

    CHECK_COND_WITH_RET_MESSAGE(env, ParseArgGetRequestOption(env, requestOptions, context) == ANI_OK,
        ANI_INVALID_ARGS, "Failed to parse request option");
    CHECK_COND_WITH_RET_MESSAGE(env, ParseArgGetRequestOptionMore(env, requestOptions, context) == ANI_OK,
        ANI_INVALID_ARGS, "Failed to parse request option more");
    CHECK_COND_WITH_RET_MESSAGE(env, IsMovingPhoto(fileAssetPtr->GetPhotoSubType(),
        fileAssetPtr->GetMovingPhotoEffectMode(), static_cast<int32_t>(context->sourceMode)),
        ANI_INVALID_ARGS, "Asset is not a moving photo");
    if (fileAssetPtr->GetUserId() != -1) {
        MediaFileUtils::UriAppendKeyValue(context->photoUri, "user", to_string(fileAssetPtr->GetUserId()));
    }
    CHECK_COND_WITH_RET_MESSAGE(env, ParseArgGetDataHandler(env, dataHandler, context) == ANI_OK,
        ANI_INVALID_ARGS, "requestMovingPhoto ParseArgGetDataHandler error");
    return ANI_OK;
}

bool MediaAssetManagerAni::InitUserFileClient(ani_env *env, ani_object context, const int32_t userId)
{
    if (UserFileClient::IsValid(userId)) {
        return true;
    }

    std::unique_lock<std::mutex> helperLock(MediaLibraryAni::sUserFileClientMutex_);
    if (!UserFileClient::IsValid(userId)) {
        UserFileClient::Init(env, context, userId);
    }
    helperLock.unlock();
    return UserFileClient::IsValid(userId);
}

static int32_t GetPhotoSubtype(ani_env *env, ani_object photoAssetArg)
{
    if (photoAssetArg == nullptr) {
        ANI_ERR_LOG(
            "Dfx adaptation to moving photo collector error: failed to get photo subtype, photo asset is null");
        return -1;
    }
    FileAssetAni *obj = FileAssetAni::Unwrap(env, photoAssetArg);
    if (obj == nullptr || obj->GetFileAssetInstance() == nullptr) {
        ANI_ERR_LOG("Dfx adaptation to moving photo collector error: failed to unwrap file asset");
        return -1;
    }
    return obj->GetFileAssetInstance()->GetPhotoSubType();
}

ani_status MediaAssetManagerAni::CreateDataHandlerRef(ani_env *env,
    const unique_ptr<MediaAssetManagerAniContext> &context, ani_ref &dataHandlerRef)
{
    CHECK_COND_RET(env != nullptr, ANI_ERROR, "env is null");
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    ani_status status = env->GlobalReference_Create(static_cast<ani_ref>(context->dataHandler), &dataHandlerRef);
    if (status != ANI_OK) {
        dataHandlerRef = nullptr;
        ANI_ERR_LOG("GlobalReference_Create failed");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "GlobalReference_Create fail");
    }
    return status;
}

ani_status MediaAssetManagerAni::CreateProgressHandlerRef(ani_env *env,
    const unique_ptr<MediaAssetManagerAniContext> &context, ani_ref &dataHandlerRef)
{
    CHECK_COND_RET(env != nullptr, ANI_ERROR, "env is null");
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    ani_status status =
        env->GlobalReference_Create(static_cast<ani_ref>(context->mediaAssetProgressHandler), &dataHandlerRef);
    if (status != ANI_OK) {
        dataHandlerRef = nullptr;
        ANI_ERR_LOG("GlobalReference_Create failed");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "GlobalReference_Create fail");
    }
    return status;
}

ani_status MediaAssetManagerAni::CreateOnDataPreparedThreadSafeFunc(ThreadFunctionOnData &threadSafeFunc)
{
    threadSafeFunc = [](AssetHandler* assetHandler) {
        CHECK_IF_EQUAL(assetHandler != nullptr, "assetHandler is null");
        CHECK_IF_EQUAL(assetHandler->etsVm != nullptr, "assetHandler etsVm is null");

        ani_env *etsEnv {};
        auto tmpEtsVm = assetHandler->etsVm;
        ani_option interopEnabled {"--interop=disable", nullptr};
        ani_options aniArgs {1, &interopEnabled};
        CHECK_IF_EQUAL(assetHandler->etsVm->AttachCurrentThread(&aniArgs, ANI_VERSION_1, &etsEnv) == ANI_OK,
            "AttachCurrentThread fail");

        // Do OnDataPrepared in thread
        MediaAssetManagerAni::OnDataPrepared(etsEnv, assetHandler);

        CHECK_IF_EQUAL(tmpEtsVm->DetachCurrentThread() == ANI_OK, "DetachCurrentThread fail");
    };
    return ANI_OK;
}

ani_status MediaAssetManagerAni::CreateOnProgressThreadSafeFunc(ThreadFunctionOnProgress &progressFunc)
{
    progressFunc = [](ProgressHandler* progressHandler) {
        CHECK_IF_EQUAL(progressHandler != nullptr, "progressHandler is null");
        CHECK_IF_EQUAL(progressHandler->etsVm != nullptr, "progressHandler etsVm is null");

        ani_env *etsEnv {};
        ani_vm *etsVm = progressHandler->etsVm;
        ani_option interopEnabled {"--interop=disable", nullptr};
        ani_options aniArgs {1, &interopEnabled};
        CHECK_IF_EQUAL(progressHandler->etsVm->AttachCurrentThread(&aniArgs, ANI_VERSION_1, &etsEnv) == ANI_OK,
            "AttachCurrentThread fail");

        // Do OnProgress in thread
        MediaAssetManagerAni::OnProgress(etsEnv, progressHandler);
        CHECK_IF_EQUAL(etsVm != nullptr, "etsVm is null");

        CHECK_IF_EQUAL(etsVm->DetachCurrentThread() == ANI_OK, "DetachCurrentThread fail");
    };
    return ANI_OK;
}

bool MediaAssetManagerAni::CreateOnProgressHandlerInfo(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(context != nullptr, false, "context is null");
    if (context->compatibleMode != CompatibleMode::COMPATIBLE_FORMAT_MODE) {
        return true;
    }
    if (context->mediaAssetProgressHandler == nullptr) {
        if (CreateOnProgressThreadSafeFunc(context->onProgressPtr) != ANI_OK) {
            ANI_ERR_LOG("CreateOnProgressThreadSafeFunc failed");
            return false;
        }
        return true;
    }
    if (CreateProgressHandlerRef(env, context, context->progressHandlerRef) != ANI_OK ||
        CreateOnProgressThreadSafeFunc(context->onProgressPtr) != ANI_OK) {
        ANI_ERR_LOG("CreateProgressHandlerRef or CreateOnProgressThreadSafeFunc failed");
        return false;
    }
    return true;
}

static string PhotoQualityToString(MultiStagesCapturePhotoStatus photoQuality)
{
    static const string HIGH_QUALITY_STRING = "high";
    static const string LOW_QUALITY_STRING = "low";
    if (photoQuality != MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS &&
        photoQuality != MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS) {
        ANI_ERR_LOG("Invalid photo quality: %{public}d", static_cast<int>(photoQuality));
        return HIGH_QUALITY_STRING;
    }

    return (photoQuality == MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS) ? HIGH_QUALITY_STRING :
        LOW_QUALITY_STRING;
}

static ani_object GetInfoMapAniValue(ani_env *env, AssetHandler *assetHandler)
{
    CHECK_COND_RET(assetHandler != nullptr, nullptr, "assetHandler is null");
    std::map<std::string, std::string> infoMap;
    infoMap.insert({"quality", PhotoQualityToString(assetHandler->photoQuality)});

    ani_object mapAniValue {};
    if (MediaLibraryAniUtils::ToAniMap(env, infoMap, mapAniValue) != ANI_OK) {
        ANI_ERR_LOG("InfoMap ToAniMap fail");
        return nullptr;
    }
    return mapAniValue;
}

void MediaAssetManagerAni::GetImageSourceAniObject(const std::string &fileUri, ani_object &imageSourceAniObj,
    bool isSource, ani_env *env)
{
    if (env == nullptr) {
        ANI_ERR_LOG(" create image source object failed, need to initialize env");
        return;
    }
    std::string tmpUri = fileUri;
    if (isSource) {
        MediaFileUtils::UriAppendKeyValue(tmpUri, CONST_MEDIA_OPERN_KEYWORD, CONST_SOURCE_REQUEST);
        ANI_INFO_LOG("request source image's imageSource");
    }
    Uri uri(tmpUri);
    int fd = UserFileClient::OpenFile(uri, "r");
    if (fd < 0) {
        ANI_ERR_LOG("get image fd failed, errno: %{public}d", errno);
        return;
    }

    SourceOptions opts;
    uint32_t errCode = 0;
    auto nativeImageSourcePtr = ImageSource::CreateImageSource(fd, opts, errCode);
    close(fd);
    if (nativeImageSourcePtr == nullptr) {
        ANI_ERR_LOG("get ImageSource::CreateImageSource failed nullptr, errCode:%{public}d", errCode);
        return;
    }
    std::shared_ptr<ImageSource> imageSourcePtr = std::move(nativeImageSourcePtr);
    ani_object tempImageSourceAni = OHOS::Media::ImageSourceTaiheAni::CreateEtsImageSource(env, imageSourcePtr);
    if (tempImageSourceAni == nullptr) {
        ANI_ERR_LOG("Create imageSource ani object failed");
        return;
    }
    imageSourceAniObj = tempImageSourceAni;
}

void MediaAssetManagerAni::GetPictureAniObject(const std::string &fileUri, ani_object &pictureAniObj,
    bool isSource, ani_env *env, bool& isPicture, MultiStagesCapturePhotoStatus &photoQuality)
{
    if (env == nullptr) {
        ANI_ERR_LOG(" create image source object failed, need to initialize env");
        return;
    }
    ANI_DEBUG_LOG("GetPictureAniObject");

    std::string tempStr = fileUri.substr(PhotoColumn::PHOTO_URI_PREFIX.length());
    std::size_t index = tempStr.find("/");
    std::string fileId = tempStr.substr(0, index);
    bool isHighQuality = false;
    auto pic = PictureHandlerClient::RequestPicture(std::atoi(fileId.c_str()), isHighQuality);
    if (pic == nullptr) {
        ANI_ERR_LOG("picture is null");
        isPicture = false;
        GetImageSourceAniObject(fileUri, pictureAniObj, isSource, env);
        return;
    }
    photoQuality = isHighQuality ? MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS
                                 : MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS;

    ANI_INFO_LOG("picture is not null");
    pictureAniObj = OHOS::Media::PictureTaiheAni::CreateEtsPicture(env, pic);
}

void MediaAssetManagerAni::GetByteArrayAniObjectByFd(ani_object &arrayBuffer, int imageFd, ani_env *env)
{
    if (env == nullptr) {
        ANI_ERR_LOG("create byte array object failed, need to initialize env");
        return;
    }
    if (imageFd < 0) {
        ANI_ERR_LOG("get image fd failed, %{public}d", errno);
        return;
    }
    ssize_t imgLen = lseek(imageFd, 0, SEEK_END);
    void* buffer = nullptr;
    ani_arraybuffer aniArrayBuffer {};
    if (env->CreateArrayBuffer(static_cast<size_t>(imgLen), &buffer, &aniArrayBuffer) != ANI_OK) {
        ANI_ERR_LOG("create arraybuffer failed");
        close(imageFd);
        return;
    }
    lseek(imageFd, 0, SEEK_SET);
    ssize_t readRet = read(imageFd, buffer, imgLen);
    close(imageFd);
    if (readRet != imgLen) {
        ANI_ERR_LOG("read image failed");
        return;
    }
    arrayBuffer = static_cast<ani_object>(aniArrayBuffer);
}

void MediaAssetManagerAni::GetByteArrayAniObject(const std::string &requestUri, ani_object &arrayBuffer,
    bool isSource, ani_env *env)
{
    std::string tmpUri = requestUri;
    if (isSource) {
        MediaFileUtils::UriAppendKeyValue(tmpUri, CONST_MEDIA_OPERN_KEYWORD, CONST_SOURCE_REQUEST);
    }
    Uri uri(tmpUri);
    int imageFd = UserFileClient::OpenFile(uri, MEDIA_FILEMODE_READONLY);
    GetByteArrayAniObjectByFd(arrayBuffer, imageFd, env);
}

void MediaAssetManagerAni::WriteDataToDestPath(WriteData &writeData, ani_object &resultAniValue,
    std::string requestId)
{
    if (writeData.env == nullptr) {
        ANI_ERR_LOG("create byte array object failed, need to initialize env");
        return;
    }
    if (writeData.requestUri.empty() || writeData.destUri.empty()) {
        MediaLibraryAniUtils::ToAniBooleanObject(writeData.env, false, resultAniValue);
        ANI_ERR_LOG("requestUri or responseUri is nullptr");
        return;
    }
    std::string tmpUri = writeData.requestUri;
    if (writeData.isSource) {
        MediaFileUtils::UriAppendKeyValue(tmpUri, CONST_MEDIA_OPERN_KEYWORD, CONST_SOURCE_REQUEST);
    }
    Uri srcUri(tmpUri);
    int srcFd = UserFileClient::OpenFile(srcUri, MEDIA_FILEMODE_READONLY);
    if (srcFd < 0) {
        MediaLibraryAniUtils::ToAniBooleanObject(writeData.env, false, resultAniValue);
        ANI_ERR_LOG("get source file fd failed %{public}d", srcFd);
        return;
    }
    UniqueFd uniqueSrcFd(srcFd);
    struct stat statSrc;
    if (fstat(uniqueSrcFd.Get(), &statSrc) == -1) {
        MediaLibraryAniUtils::ToAniBooleanObject(writeData.env, false, resultAniValue);
        ANI_ERR_LOG("File get stat failed, %{public}d", errno);
        return;
    }
    int destFd = GetFdFromSandBoxUri(writeData.destUri);
    if (destFd < 0) {
        MediaLibraryAniUtils::ToAniBooleanObject(writeData.env, false, resultAniValue);
        ANI_ERR_LOG("get dest fd failed %{public}d", destFd);
        return;
    }
    UniqueFd uniqueDestFd(destFd);
    ANI_INFO_LOG("WriteDataToDestPath compatibleMode %{public}d", writeData.compatibleMode);
    if (writeData.compatibleMode == CompatibleMode::COMPATIBLE_FORMAT_MODE) {
        isTranscoderMap_.Insert(requestId, true);
        MediaCallTranscode::RegisterCallback(NotifyOnProgress);
        auto ret = MediaCallTranscode::DoTranscode(uniqueSrcFd, uniqueDestFd, statSrc.st_size, requestId);
        MediaLibraryAniUtils::ToAniBooleanObject(writeData.env, ret, resultAniValue);
    } else {
        SendFile(writeData.env, uniqueSrcFd.Get(), uniqueDestFd.Get(), resultAniValue, statSrc.st_size);
    }
    return;
}

void MediaAssetManagerAni::SendFile(ani_env *env, int srcFd, int destFd, ani_object &result, off_t fileSize)
{
    if (srcFd < 0 || destFd < 0) {
        ANI_ERR_LOG("srcFd or destFd is invalid");
        MediaLibraryAniUtils::ToAniBooleanObject(env, false, result);
        return;
    }
    if (sendfile(destFd, srcFd, nullptr, fileSize) == -1) {
        MediaLibraryAniUtils::ToAniBooleanObject(env, false, result);
        ANI_ERR_LOG("send file failed, %{public}d", errno);
        return;
    }
    MediaLibraryAniUtils::ToAniBooleanObject(env, true, result);
}

int32_t MediaAssetManagerAni::GetFdFromSandBoxUri(const std::string &sandBoxUri)
{
    AppFileService::ModuleFileUri::FileUri destUri(sandBoxUri);
    string destPath = destUri.GetRealPath();
    if (destPath.empty() || destPath.find("..") != std::string::npos) {
        ANI_DEBUG_LOG("Invalid sandbox path");
        return E_ERR;
    }
    string absDestPath;
    if (MediaPureFileUtils::IsFileExists(destPath) && !PathToRealPath(destPath, absDestPath)) {
        return E_ERR;
    }
    if (!MediaPureFileUtils::IsFileExists(destPath) && !MediaFileUtils::CreateFile(destPath)) {
        ANI_DEBUG_LOG("Create empty dest file in sandbox failed, path:%{private}s", destPath.c_str());
        return E_ERR;
    }
    if (!PathToRealPath(destPath, absDestPath)) {
        ANI_DEBUG_LOG("PathToRealPath failed, path:%{private}s", destPath.c_str());
        return E_ERR;
    }
    return MediaFileUtils::OpenFile(absDestPath, MEDIA_FILEMODE_WRITETRUNCATE);
}

static void GetCompositeAuxiliaryByteArrayAniObject(ani_env *env,
    const std::shared_ptr<AniMediaAssetDataHandler> &dataHandler, ani_object &aniValueOfMedia)
{
    MediaAssetManagerAni::GetByteArrayAniObjectByFd(aniValueOfMedia, dataHandler->GetCompositeFd(), env);
    dataHandler->SetCompositeFd(-1);
}

static ani_object GetAniValueOfMedia(ani_env *env, const std::shared_ptr<AniMediaAssetDataHandler>& dataHandler,
    bool& isPicture, MultiStagesCapturePhotoStatus &photoQuality)
{
    CHECK_COND_RET(dataHandler != nullptr, nullptr, "dataHandler is null");
    ANI_DEBUG_LOG("GetAniValueOfMedia");
    ani_object aniValueOfMedia {};
    if (dataHandler->GetReturnDataType() == ReturnDataType::TYPE_ARRAY_BUFFER) {
        if (dataHandler->IsCompositeAuxiliary()) {
            GetCompositeAuxiliaryByteArrayAniObject(env, dataHandler, aniValueOfMedia);
        } else {
            MediaAssetManagerAni::GetByteArrayAniObject(dataHandler->GetRequestUri(), aniValueOfMedia,
                dataHandler->GetSourceMode() == SourceMode::ORIGINAL_MODE, env);
        }
    } else if (dataHandler->GetReturnDataType() == ReturnDataType::TYPE_IMAGE_SOURCE) {
        MediaAssetManagerAni::GetImageSourceAniObject(dataHandler->GetRequestUri(), aniValueOfMedia,
            dataHandler->GetSourceMode() == SourceMode::ORIGINAL_MODE, env);
    } else if (dataHandler->GetReturnDataType() == ReturnDataType::TYPE_TARGET_PATH) {
        WriteData param;
        param.compatibleMode = dataHandler->GetCompatibleMode();
        param.destUri = dataHandler->GetDestUri();
        param.requestUri = dataHandler->GetRequestUri();
        param.env = env;
        param.isSource = dataHandler->GetSourceMode() == SourceMode::ORIGINAL_MODE;
        MediaAssetManagerAni::WriteDataToDestPath(param, aniValueOfMedia, dataHandler->GetRequestId());
    } else if (dataHandler->GetReturnDataType() == ReturnDataType::TYPE_MOVING_PHOTO) {
        MovingPhotoParam movingPhotoParam;
        movingPhotoParam.compatibleMode = dataHandler->GetCompatibleMode();
        movingPhotoParam.requestId = dataHandler->GetRequestId();
        movingPhotoParam.progressHandlerRef = dataHandler->GetProgressHandlerRef();
        movingPhotoParam.threadsafeFunction = dataHandler->GetThreadsafeFunction();
        aniValueOfMedia = MovingPhotoAni::NewMovingPhotoAni(env, dataHandler->GetRequestUri(),
            dataHandler->GetSourceMode(), movingPhotoParam);
    } else if (dataHandler->GetReturnDataType() == ReturnDataType::TYPE_PICTURE) {
        MediaAssetManagerAni::GetPictureAniObject(dataHandler->GetRequestUri(), aniValueOfMedia,
            dataHandler->GetSourceMode() == SourceMode::ORIGINAL_MODE, env, isPicture, photoQuality);
    } else {
        ANI_ERR_LOG("source mode type invalid");
    }
    return aniValueOfMedia;
}

static bool IsSaveCallbackInfoByTranscoder(ani_object aniValueOfMedia, ani_env *env, AssetHandler *assetHandler,
    ani_object aniValueOfInfoMap)
{
    CHECK_COND_RET(assetHandler != nullptr, false, "assetHandler is null");
    auto dataHandler = assetHandler->dataHandler;
    if (dataHandler == nullptr) {
        ANI_ERR_LOG("data handler is nullptr");
        return false;
    }
    if (aniValueOfMedia == nullptr) {
        MediaLibraryAniUtils::GetUndefinedObject(env, aniValueOfInfoMap);
    }
    bool isTranscoder;
    if (!isTranscoderMap_.Find(assetHandler->requestId, isTranscoder)) {
        ANI_INFO_LOG("not find key from map");
        isTranscoder = false;
    }
    ANI_INFO_LOG("IsSaveCallbackInfoByTranscoder isTranscoder_ %{public}d", isTranscoder);
    if (isTranscoder) {
        onPreparedResult_.EnsureInsert(assetHandler->requestId, assetHandler);
        onPreparedResultValue_.EnsureInsert(assetHandler->requestId, aniValueOfMedia);
        return true;
    }
    dataHandler->EtsOnDataPrepared(env, aniValueOfMedia, aniValueOfInfoMap);
    return false;
}

void MediaAssetManagerAni::OnDataPrepared(ani_env *env, AssetHandler *assetHandler)
{
    CHECK_NULL_PTR_RETURN_VOID(assetHandler, "assetHandler is nullptr");
    auto dataHandler = assetHandler->dataHandler;
    if (dataHandler == nullptr) {
        ANI_ERR_LOG("data handler is nullptr");
        DeleteAssetHandlerSafe(assetHandler, env);
        return;
    }

    NotifyMode notifyMode = dataHandler->GetNotifyMode();
    if (notifyMode == NotifyMode::FAST_NOTIFY) {
        AssetHandler *tmp;
        if (!inProcessFastRequests.Find(assetHandler->requestId, tmp)) {
            ANI_ERR_LOG("The request has been canceled");
            DeleteAssetHandlerSafe(assetHandler, env);
            return;
        }
    }

    bool isPicture = true;
    ani_object aniValueOfMedia = assetHandler->isError ? nullptr : GetAniValueOfMedia(env, dataHandler, isPicture,
        assetHandler->photoQuality);
    ani_object aniValueOfInfoMap = nullptr;
    if (assetHandler->needsExtraInfo) {
        aniValueOfInfoMap = GetInfoMapAniValue(env, assetHandler);
        if (aniValueOfInfoMap == nullptr) {
            ANI_ERR_LOG("Failed to get info map");
            MediaLibraryAniUtils::GetUndefinedObject(env, aniValueOfInfoMap);
        }
    }
    if (dataHandler->GetReturnDataType() == ReturnDataType::TYPE_PICTURE) {
        if (isPicture) {
            dataHandler->EtsOnDataPrepared(env, aniValueOfMedia, nullptr, aniValueOfInfoMap);
        } else {
            if (aniValueOfMedia == nullptr) {
                MediaLibraryAniUtils::GetUndefinedObject(env, aniValueOfMedia);
            }
            dataHandler->EtsOnDataPrepared(env, nullptr, aniValueOfMedia, aniValueOfInfoMap);
        }
    } else if (IsSaveCallbackInfoByTranscoder(aniValueOfMedia, env, assetHandler, aniValueOfInfoMap)) {
        return;
    }
    DeleteDataHandler(notifyMode, assetHandler->requestUri, assetHandler->requestId);
    DeleteAssetHandlerSafe(assetHandler, env);
}

void CallPreparedCallbackAfterProgress(ani_env *env, ProgressHandler *progressHandler, ani_object aniValueOfMedia)
{
    CHECK_NULL_PTR_RETURN_VOID(progressHandler, "progressHandler is nullptr");
    MediaCallTranscode::CallTranscodeRelease(progressHandler->requestId);
    MediaAssetManagerAni::progressHandlerMap_.Erase(progressHandler->requestId);
    AssetHandler *assetHandler = nullptr;
    if (!onPreparedResult_.Find(progressHandler->requestId, assetHandler)) {
        ANI_ERR_LOG("not find key from map");
        return;
    }
    onPreparedResult_.Erase(progressHandler->requestId);
    CHECK_NULL_PTR_RETURN_VOID(assetHandler, "assetHandler is nullptr");
    auto dataHandler = assetHandler->dataHandler;
    if (dataHandler == nullptr) {
        ANI_ERR_LOG("data handler is nullptr");
        DeleteAssetHandlerSafe(assetHandler, env);
        return;
    }

    NotifyMode notifyMode = dataHandler->GetNotifyMode();
    ani_object aniValueOfInfoMap = nullptr;
    if (assetHandler->needsExtraInfo) {
        aniValueOfInfoMap = GetInfoMapAniValue(env, assetHandler);
        if (aniValueOfInfoMap == nullptr) {
            ANI_ERR_LOG("Failed to get info map");
            MediaLibraryAniUtils::GetUndefinedObject(env, aniValueOfInfoMap);
        }
    }
    dataHandler->EtsOnDataPrepared(env, aniValueOfMedia, aniValueOfInfoMap);
    DeleteProcessHandlerSafe(progressHandler, env);
    DeleteDataHandler(notifyMode, assetHandler->requestUri, assetHandler->requestId);
    DeleteAssetHandlerSafe(assetHandler, env);
}

void CallProgressCallback(ani_env *env, ProgressHandler *progressHandler, int32_t process)
{
    CHECK_NULL_PTR_RETURN_VOID(env, "env is nullptr");
    ani_double processAni = static_cast<ani_double>(process);
    CHECK_NULL_PTR_RETURN_VOID(progressHandler, "progressHandler is nullptr");

    if (progressHandler->progressRef == nullptr) {
        ANI_ERR_LOG("Ets processHandler reference is null");
        DeleteProcessHandlerSafe(progressHandler, env);
        return;
    }
    ani_object progressHandlerAni = static_cast<ani_object>(progressHandler->progressRef);
    ani_method onProgressRef {};
    ani_status status = MediaLibraryAniUtils::FindClassMethod(env, PAH_ANI_CLASS_MEDIA_PROGRESS_HANDLER,
        std::string(ON_PROGRESS_FUNC), &onProgressRef);
    if (status != ANI_OK) {
        ANI_ERR_LOG("onProgressRef Object_GetPropertyByName_Ref fail, ani status: %{public}d",
            static_cast<int>(status));
        DeleteProcessHandlerSafe(progressHandler, env);
        return;
    }

    static const char *className = PAH_ANI_CLASS_MEDIA_MANAGER.c_str();
    ani_class cls {};
    status = env->FindClass(className, &cls);
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to find class: %{public}s, ani status: %{public}d", className, static_cast<int>(status));
        return;
    }
    static const char *methodName = ON_MEDIA_ASSET_PROGRESS_FUNC;
    ani_static_method etsOnProgress {};
    status = env->Class_FindStaticMethod(cls, methodName, nullptr, &etsOnProgress);
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to find static method: %{public}s, ani status: %{public}d",
            methodName, static_cast<int>(status));
        return;
    }

    status = env->Class_CallStaticMethod_Void(cls, etsOnProgress, processAni, progressHandlerAni);
    if (status != ANI_OK) {
        ANI_ERR_LOG("Failed to execure static method: %{public}s, ani status: %{public}d",
            methodName, static_cast<int>(status));
        AniError::ThrowError(env, JS_INNER_FAIL, "calling onDataPrepared failed");
        return;
    }
}

void MediaAssetManagerAni::OnProgress(ani_env *env, ProgressHandler *progressHandler)
{
    if (progressHandler == nullptr) {
        ANI_ERR_LOG("progressHandler handler is nullptr");
        DeleteProcessHandlerSafe(progressHandler, env);
        return;
    }
    int32_t process = progressHandler->retProgressValue.progress;
    int32_t type = progressHandler->retProgressValue.type;

    if (type == INFO_TYPE_TRANSCODER_COMPLETED || type == INFO_TYPE_ERROR) {
        bool isTranscoder;
        if (isTranscoderMap_.Find(progressHandler->requestId, isTranscoder)) {
            isTranscoderMap_.Erase(progressHandler->requestId);
        }

        ani_object aniValueOfMedia;
        if (onPreparedResultValue_.Find(progressHandler->requestId, aniValueOfMedia)) {
            onPreparedResultValue_.Erase(progressHandler->requestId);
        }
        if (type == INFO_TYPE_ERROR) {
            MediaLibraryAniUtils::ToAniBooleanObject(env, false, aniValueOfMedia);
        }
        ANI_INFO_LOG("CallPreparedCallbackAfterProgress type %{public}d", type);
        CallPreparedCallbackAfterProgress(env, progressHandler, aniValueOfMedia);
        return;
    }
    if (progressHandler->progressRef == nullptr) {
        ANI_INFO_LOG("progressHandler->progressRef == nullptr");
        return;
    }
    CallProgressCallback(env, progressHandler, process);
}

static MultiStagesCapturePhotoStatus QueryViaSandBox(int fileId,
    const string& photoUri, std::string &photoId, bool hasReadPermission, int32_t userId)
{
    photoId = "";
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    std::vector<std::string> fetchColumn { PhotoColumn::PHOTO_QUALITY, PhotoColumn::PHOTO_ID};
    string queryUri;
    if (hasReadPermission) {
        queryUri = CONST_PAH_QUERY_PHOTO;
    } else {
        queryUri = photoUri;
        MediaFileUri::RemoveAllFragment(queryUri);
    }
    Uri uri(queryUri);
    int errCode = 0;
    OperationObject object = OperationObject::UNKNOWN_OBJECT;
    auto mediaAssetRdbStore = MediaAssetRdbStore::GetInstance();
    CHECK_AND_RETURN_RET_LOG(mediaAssetRdbStore != nullptr, MultiStagesCapturePhotoStatus::QUERY_INNER_FAIL,
        "mediaAssetRdbStore is null");
    if (mediaAssetRdbStore->IsQueryAccessibleViaSandBox(uri, object, predicates) && userId == DEFAULT_USER_ID) {
        shared_ptr<DataShare::DataShareResultSet> resultSet = mediaAssetRdbStore->Query(
            predicates, fetchColumn, object, errCode);
        if (resultSet == nullptr || resultSet->GoToFirstRow() != E_OK) {
            ANI_ERR_LOG("query resultSet is nullptr");
            return MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS;
        }
        int indexOfPhotoId = -1;
        resultSet->GetColumnIndex(PhotoColumn::PHOTO_ID, indexOfPhotoId);
        resultSet->GetString(indexOfPhotoId, photoId);

        int columnIndexQuality = -1;
        resultSet->GetColumnIndex(PhotoColumn::PHOTO_QUALITY, columnIndexQuality);
        int currentPhotoQuality = HIGH_QUALITY_IMAGE;
        resultSet->GetInt(columnIndexQuality, currentPhotoQuality);
        if (currentPhotoQuality == LOW_QUALITY_IMAGE) {
            ANI_INFO_LOG("query photo status : lowQuality");
            return MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS;
        }
        ANI_INFO_LOG("query photo status quality: %{public}d", currentPhotoQuality);
        return MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS;
    }
    return MultiStagesCapturePhotoStatus::QUERY_INNER_FAIL;
}

void MediaAssetManagerAni::ProcessImage(const int fileId, const int deliveryMode)
{
    std::string uriStr = CONST_PAH_PROCESS_IMAGE;
    MediaLibraryAniUtils::UriAppendKeyValue(uriStr, API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri uri(uriStr);
    DataShare::DataSharePredicates predicates;
    int errCode = 0;
    std::vector<std::string> columns {std::to_string(fileId), std::to_string(deliveryMode)};
    UserFileClient::Query(uri, predicates, columns, errCode);
}

void MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(ani_env *env,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    AssetHandler *assetHandler = InsertDataHandler(NotifyMode::FAST_NOTIFY, env, context);
    if (assetHandler == nullptr) {
        ANI_ERR_LOG("assetHandler is nullptr");
        return;
    }
    context->assetHandler = assetHandler;
}

static ProgressHandler* InsertProgressHandler(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(context != nullptr, nullptr, "context is null");
    ani_ref dataHandlerRef = context->progressHandlerRef;
    ThreadFunctionOnProgress threadSafeFunc = context->onProgressPtr;
    ani_vm *etsVm {};
    CHECK_COND_RET(env != nullptr && env->GetVM(&etsVm) == ANI_OK, nullptr, "Get etsVm fail");
    ProgressHandler *progressHandler = new ProgressHandler(etsVm, threadSafeFunc, context->requestId,
        dataHandlerRef);
    CHECK_COND_RET(progressHandler != nullptr, nullptr, "progressHandler is null");
    MediaAssetManagerAni::progressHandlerMap_.EnsureInsert(context->requestId, progressHandler);
    ANI_DEBUG_LOG("InsertProgressHandler");
    return progressHandler;
}

void MediaAssetManagerAni::OnHandleProgress(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    ProgressHandler *progressHandler = InsertProgressHandler(env, context);
    if (progressHandler == nullptr) {
        ANI_ERR_LOG("progressHandler is nullptr");
        return;
    }
    context->progressHandler = progressHandler;
}

void MediaAssetManagerAni::RegisterTaskObserver(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    auto dataObserver = std::make_shared<MultiStagesTaskObserver>(context->fileId);
    auto uriLocal = MediaFileUtils::GetUriWithoutDisplayname(context->photoUri);
    auto uriHightemp = uriLocal + HIGH_TEMPERATURE;
    ANI_INFO_LOG("MultistagesCapture, uri: %{public}s, %{public}s, uriHighTemp: %{public}s.",
        context->photoUri.c_str(), uriLocal.c_str(), uriHightemp.c_str());
    Uri uri(context->photoUri);
    std::unique_lock<std::mutex> registerLock(registerTaskLock);
    if (multiStagesObserverMap.find(uriLocal) == multiStagesObserverMap.end()) {
        UserFileClient::RegisterObserverExt(Uri(uriLocal),
            static_cast<std::shared_ptr<DataShare::DataShareObserver>>(dataObserver), false);
        multiStagesObserverMap.insert(std::make_pair(uriLocal, dataObserver));
    }
    if (multiStagesObserverMap.find(uriHightemp) == multiStagesObserverMap.end()) {
        UserFileClient::RegisterObserverExt(Uri(uriHightemp),
            static_cast<std::shared_ptr<DataShare::DataShareObserver>>(dataObserver), false);
        multiStagesObserverMap.insert(std::make_pair(uriHightemp, dataObserver));
    }
    registerLock.unlock();

    InsertDataHandler(NotifyMode::WAIT_FOR_HIGH_QUALITY, env, context);
    MediaAssetManagerAni::ProcessImage(context->fileId, static_cast<int32_t>(context->deliveryMode));
}

MultiStagesCapturePhotoStatus MediaAssetManagerAni::QueryPhotoStatus(int fileId,
    const string& photoUri, std::string &photoId, bool hasReadPermission, int32_t userId)
{
    MultiStagesCapturePhotoStatus status = QueryViaSandBox(fileId, photoUri, photoId, hasReadPermission, userId);
    if (status != MultiStagesCapturePhotoStatus::QUERY_INNER_FAIL) {
        return status;
    }
    QueryPhotoReqBody reqBody;
    reqBody.fileId = std::to_string(fileId);
    QueryPhotoRespBody rspBody;
    std::unordered_map<std::string, std::string> headerMap {
        {MediaColumn::MEDIA_ID, reqBody.fileId }, {URI_TYPE, TYPE_PHOTOS}};
    int ret = IPC::UserDefineIPCClient().SetUserId(userId).SetHeader(headerMap).Call(
        static_cast<uint32_t>(MediaLibraryBusinessCode::QUERY_PHOTO_STATUS), reqBody, rspBody);
    if (ret < 0) {
        ANI_ERR_LOG("ret = %{public}d", ret);
        return MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS;
    }
    photoId = rspBody.photoId;
    if (rspBody.photoQuality == LOW_QUALITY_IMAGE) {
        ANI_INFO_LOG("query photo status : lowQuality");
        return MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS;
    }
    ANI_INFO_LOG("query photo status quality: %{public}d", rspBody.photoQuality);
    return MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS;
}

void MediaAssetManagerAni::OnHandleRequestImage(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    ANI_INFO_LOG("OnHandleRequestImage mode: %{public}d.", static_cast<int32_t>(context->deliveryMode));
    MultiStagesCapturePhotoStatus status = MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS;
    switch (context->deliveryMode) {
        case DeliveryMode::FAST:
            if (context->needsExtraInfo) {
                context->photoQuality =
                    MediaAssetManagerAni::QueryPhotoStatus(context->fileId, context->photoUri,
                    context->photoId, context->hasReadPermission, context->userId);
            }
            MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(env, context);
            context->onDataPreparedPtr2 = nullptr;
            break;
        case DeliveryMode::HIGH_QUALITY:
            status = MediaAssetManagerAni::QueryPhotoStatus(context->fileId,
                context->photoUri, context->photoId, context->hasReadPermission, context->userId);
            context->photoQuality = status;
            if (status == MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS) {
                MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(env, context);
                context->onDataPreparedPtr2 = nullptr;
            } else {
                RegisterTaskObserver(env, context);
                context->onDataPreparedPtr = nullptr;
            }
            break;
        case DeliveryMode::BALANCED_MODE:
            status = MediaAssetManagerAni::QueryPhotoStatus(context->fileId,
                context->photoUri, context->photoId, context->hasReadPermission, context->userId);
            context->photoQuality = status;
            MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(env, context);
            if (status == MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS) {
                RegisterTaskObserver(env, context);
            } else {
                context->onDataPreparedPtr2 = nullptr;
            }
            break;
        default: {
            ANI_ERR_LOG("invalid delivery mode");
            return;
        }
    }
}

void MediaAssetManagerAni::RequestExecute(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("RequestExecute");

    CHECK_NULL_PTR_RETURN_VOID(context, "context is null");
    OnHandleRequestImage(env, context);
    if (context->subType == PhotoSubType::MOVING_PHOTO) {
        DataShare::DataShareValuesBucket valuesBucket;
        string result;
        valuesBucket.Put("adapted", context->returnDataType == ReturnDataType::TYPE_MOVING_PHOTO);
        AdaptedReqBody reqBody;
        reqBody.adapted = context->returnDataType == ReturnDataType::TYPE_MOVING_PHOTO;
        IPC::UserDefineIPCClient().SetUserId(context->userId).Call(
            static_cast<uint32_t>(MediaLibraryBusinessCode::LOG_MOVING_PHOTO), reqBody);
    }
}

void MediaAssetManagerAni::NotifyMediaDataPrepared(AssetHandler *assetHandler)
{
    CHECK_NULL_PTR_RETURN_VOID(assetHandler, "assetHandler is nullptr");
    auto t = std::thread(assetHandler->threadSafeFunc, assetHandler);
    t.join();
}

void MultiStagesTaskObserver::OnChange(const ChangeInfo &changeInfo)
{
    if (changeInfo.changeType_ != static_cast<int32_t>(NotifyType::NOTIFY_UPDATE)) {
        ANI_DEBUG_LOG("ignore notify change, type: %{public}d", changeInfo.changeType_);
        return;
    }
    for (auto &uri : changeInfo.uris_) {
        string uriString = uri.ToString();
        ANI_INFO_LOG("Onchange, before onDataPrepared, uri: %{public}s", uriString.c_str());
        std::string photoId = "";
        std::string uriHightemp = uriString;
        auto index = uriString.find(HIGH_TEMPERATURE);
        if (index == std::string::npos) {
            if (MediaAssetManagerAni::QueryPhotoStatus(fileId_, uriString, photoId, true, -1) !=
                MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS) {
                ANI_ERR_LOG("requested data not prepared");
                continue;
            }
        } else {
            uriString = uriString.substr(0, index);
        }

        std::vector<AssetHandler*> assetHandlers;
        {
            std::lock_guard<std::mutex> lock(multiStagesCaptureLock);
            if (inProcessUriMap.find(uriString) == inProcessUriMap.end()) {
                ANI_INFO_LOG("current uri does not in process, uri: %{public}s", uriString.c_str());
                return;
            }
            for (const auto &handler : inProcessUriMap[uriString]) {
                if (handler.second != nullptr) {
                    assetHandlers.push_back(handler.second);
                    DeleteRecordNoLock(handler.second->requestUri, handler.second->requestId);
                }
            }
        }
        for (auto assetHandler : assetHandlers) {
            if (uriHightemp.find(HIGH_TEMPERATURE) != std::string::npos) {
                ANI_INFO_LOG("OnChange receive high_temperature");
                assetHandler->isError = true;
            }
            assetHandler->photoQuality = MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS;
            MediaAssetManagerAni::NotifyMediaDataPrepared(assetHandler);
        }
    }
}

void MediaAssetManagerAni::NotifyOnProgress(int32_t type, int32_t progress, std::string requestId)
{
    ANI_DEBUG_LOG("NotifyOnProgress start %{public}d, type:%{public}d, requestId:%{public}s", progress, type,
        requestId.c_str());
    ProgressHandler *progressHandler = nullptr;
    if (!MediaAssetManagerAni::progressHandlerMap_.Find(requestId, progressHandler)) {
        ANI_ERR_LOG("not find key from map");
        return;
    }
    if (progressHandler == nullptr) {
        ANI_ERR_LOG("ProgressHandler is nullptr.");
        return;
    }
    progressHandler->retProgressValue.progress = progress;
    progressHandler->retProgressValue.type = type;

    auto t = std::thread(progressHandler->progressFunc, progressHandler);
    t.join();
}

ani_string MediaAssetManagerAni::RequestComplete(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(env, nullptr, "env is null");
    CHECK_COND_RET(context, nullptr, "context is null");
    if (context->dataHandlerRef != nullptr) {
        env->GlobalReference_Delete(context->dataHandlerRef);
        context->dataHandlerRef = nullptr;
    }
    if (context->dataHandlerRef2 != nullptr) {
        env->GlobalReference_Delete(context->dataHandlerRef2);
        context->dataHandlerRef2 = nullptr;
    }

    if (context->assetHandler) {
        NotifyMediaDataPrepared(context->assetHandler);
        context->assetHandler = nullptr;
    }
    ani_string result {};
    ani_object errorObj {};
    if (context->error == ERR_DEFAULT) {
        CHECK_COND_RET(MediaLibraryAniUtils::ToAniString(env, context->requestId, result) == ANI_OK, nullptr,
            "ToAniString faceTag fail");
    } else {
        context->HandleError(env, errorObj);
    }
    context.reset();
    return result;
}

void MediaAssetManagerAni::OnHandleRequestVideo(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    switch (context->deliveryMode) {
        case DeliveryMode::FAST:
            MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(env, context);
            break;
        case DeliveryMode::HIGH_QUALITY:
            MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(env, context);
            break;
        case DeliveryMode::BALANCED_MODE:
            MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(env, context);
            break;
        default: {
            ANI_ERR_LOG("invalid delivery mode");
            return;
        }
    }
}

void MediaAssetManagerAni::RequestVideoFileExecute(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    MediaLibraryTracer tracer;
    tracer.Start("JSRequestVideoFileExecute");
    CHECK_NULL_PTR_RETURN_VOID(context, "Async context is null");
    OnHandleRequestVideo(env, context);
    OnHandleProgress(env, context);
}

static std::string GenerateRequestId()
{
    uuid_t uuid;
    uuid_generate(uuid);
    char str[UUID_STR_LENGTH] = {};
    uuid_unparse(uuid, str);
    return str;
}

ani_status MediaAssetManagerAni::CreateMovingPhotoHandlerInfo(ani_env *env,
    std::unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_COND_RET(env != nullptr, ANI_ERROR, "env is nullptr");
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is nullptr");

    if (context->compatibleMode != CompatibleMode::COMPATIBLE_FORMAT_MODE) {
        return ANI_OK;
    }
    context->onProgressPtr = [](ProgressHandler* progressHandler) {
        CHECK_IF_EQUAL(progressHandler != nullptr, "progressHandler is null");
        CHECK_IF_EQUAL(progressHandler->etsVm != nullptr, "progressHandler etsVm is null");

        ani_env *etsEnv {};
        ani_option interopEnabled {"--interop=disable", nullptr};
        ani_options aniArgs {1, &interopEnabled};
        CHECK_IF_EQUAL(progressHandler->etsVm->AttachCurrentThread(&aniArgs, ANI_VERSION_1, &etsEnv) == ANI_OK,
            "AttachCurrentThread fail");

        MovingPhotoCallTranscoder::OnProgress(etsEnv, progressHandler);
        CHECK_IF_EQUAL(progressHandler != nullptr, "progressHandler is null");
        CHECK_IF_EQUAL(progressHandler->etsVm != nullptr, "progressHandler etsVm is null");
        CHECK_IF_EQUAL(progressHandler->etsVm->DetachCurrentThread() == ANI_OK, "DetachCurrentThread fail");
    };
    if (context->mediaAssetProgressHandler != nullptr) {
        CHECK_COND_RET(CreateProgressHandlerRef(env, context, context->progressHandlerRef) == ANI_OK, ANI_ERROR,
            "CreateProgressHandlerRef failed");
    }
    return ANI_OK;
}

ani_string MediaAssetManagerAni::RequestMovingPhoto(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object asset, ani_object requestOptions, ani_object dataHandler)
{
    MediaLibraryTracer tracer;
    tracer.Start("RequestMovingPhoto");

    unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
    CHECK_COND_RET(aniContext != nullptr, nullptr, "aniContext is null");
    CHECK_COND_RET(ParseArgsForRequestMovingPhoto(env, aniContext, asset, requestOptions, dataHandler) == ANI_OK,
        nullptr, "ParseArgsForRequestMovingPhoto fail");
    CHECK_COND(env, InitUserFileClient(env, context, aniContext->userId), JS_INNER_FAIL);
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef2) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr2) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    if (CreateMovingPhotoHandlerInfo(env, aniContext) != ANI_OK) {
        ANI_ERR_LOG("CreateMovingPhotoHandlerInfo failed");
        return nullptr;
    }
    aniContext->requestId = GenerateRequestId();

    RequestExecute(env, aniContext);
    return RequestComplete(env, aniContext);
}

ani_status MediaAssetManagerAni::ParseRequestMediaArgs(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context,
    ani_object asset, ani_object requestOptions, ani_object dataHandler)
{
    if (ParseArgGetPhotoAsset(env, asset, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetPhotoAsset error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetPhotoAsset error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetRequestOption(env, requestOptions, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetRequestOption error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetRequestOption error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetRequestOptionMore(env, requestOptions, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetRequestOptionMore error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetRequestOptionMore error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetDataHandler(env, dataHandler, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetDataHandler error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetDataHandler error");
        return ANI_INVALID_ARGS;
    }
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    context->hasReadPermission = HasReadPermission();
    return ANI_OK;
}

ani_status MediaAssetManagerAni::ParseRequestMediaArgs(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context,
    ani_object param)
{
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    ani_object asset = {};
    ani_object requestOptions = {};
    ani_object dataHandler = {};
    std::string fileUri = "";
    CHECK_STATUS_RET(MediaLibraryAniUtils::GetProperty(env, param, "asset", asset), "parse asset fail");
    CHECK_STATUS_RET(MediaLibraryAniUtils::GetProperty(env, param, "requestOptions", requestOptions),
        "parse requestOptions fail");
    CHECK_STATUS_RET(MediaLibraryAniUtils::GetProperty(env, param, "dataHandler", dataHandler),
        "parse dataHandler fail");
    if (ParseArgGetPhotoAsset(env, asset, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetPhotoAsset error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetPhotoAsset error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetRequestOption(env, requestOptions, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetRequestOption error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetRequestOption error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetRequestOptionMore(env, requestOptions, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetRequestOptionMore error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetRequestOptionMore error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetDestPath(env, param, context) != ANI_OK) {
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetDestPath error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetDataHandler(env, dataHandler, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetDataHandler error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetDataHandler error");
        return ANI_INVALID_ARGS;
    }
    return ANI_OK;
}

ani_string MediaAssetManagerAni::RequestImageData(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object asset, ani_object requestOptions, ani_object dataHandler)
{
    MediaLibraryTracer tracer;
    tracer.Start("RequestImageData");

    unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
    CHECK_COND_RET(aniContext != nullptr, nullptr, "aniContext is null");
    aniContext->returnDataType = ReturnDataType::TYPE_ARRAY_BUFFER;
    CHECK_COND_RET(ParseRequestMediaArgs(env, aniContext, asset, requestOptions, dataHandler) == ANI_OK,
        nullptr, "ParseRequestMediaArgs fail");
    CHECK_COND(env, InitUserFileClient(env, context, aniContext->userId), JS_INNER_FAIL);
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef2) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr2) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    aniContext->requestId = GenerateRequestId();
    aniContext->subType = static_cast<PhotoSubType>(GetPhotoSubtype(env, asset));

    RequestExecute(env, aniContext);
    return RequestComplete(env, aniContext);
}

static bool IsAniParamNullish(ani_env *env, ani_object arg)
{
    if (arg == nullptr) {
        return true;
    }
    return MediaLibraryAniUtils::IsUndefined(env, arg) == ANI_TRUE;
}

static bool ValidateCompositeAssetAniParam(ani_env *env, ani_object asset,
    unique_ptr<MediaAssetManagerAniContext> &aniContext)
{
    FileAssetAni *obj = FileAssetAni::Unwrap(env, asset);
    if (obj == nullptr || obj->GetFileAssetInstance() == nullptr) {
        ANI_ERR_LOG("requestCompositeAuxiliaryImageData asset is invalid");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "invalid asset");
        return false;
    }
    aniContext->fileId = obj->GetFileId();
    aniContext->photoUri = obj->GetFileUri();
    aniContext->displayName = obj->GetFileDisplayName();
    aniContext->userId = obj->GetFileAssetInstance()->GetUserId();
    return true;
}

static bool ValidateCompositeDataHandlerAniParam(ani_env *env, ani_object dataHandler,
    unique_ptr<MediaAssetManagerAniContext> &aniContext)
{
    aniContext->dataHandler = dataHandler;

    ani_method onDataPrepared {};
    ani_status status = MediaLibraryAniUtils::FindClassMethod(env, PAH_ANI_CLASS_MEDIA_DATA_HANDLER,
        std::string(ON_DATA_PREPARED_FUNC), &onDataPrepared);
    if (status != ANI_OK || onDataPrepared == nullptr) {
        ANI_ERR_LOG("requestCompositeAuxiliaryImageData onDataPrepared is invalid");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "invalid onDataPrepared");
        return false;
    }
    aniContext->needsExtraInfo = true;
    return true;
}

bool MediaAssetManagerAni::ParseAndValidateCompositeAuxiliaryArgs(ani_env *env, ani_object context,
    ani_object asset, ani_object dataHandler, unique_ptr<MediaAssetManagerAniContext> &aniContext)
{
    if (IsAniParamNullish(env, context) ||
        IsAniParamNullish(env, asset) ||
        IsAniParamNullish(env, dataHandler)) {
        ANI_ERR_LOG("requestCompositeAuxiliaryImageData param is null or undefined");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "param is null or undefined");
        return false;
    }
    if (!ValidateCompositeAssetAniParam(env, asset, aniContext)) {
        return false;
    }
    if (MediaFileUtils::GetMediaType(aniContext->displayName) == MEDIA_TYPE_VIDEO) {
        ANI_ERR_LOG("requestCompositeAuxiliaryImageData video not supported");
        AniError::ThrowError(env, JS_E_NO_COMPOSITE_AUXILIARY_IMAGE,
            "The asset has no composite auxiliary image");
        return false;
    }
    if (!ValidateCompositeDataHandlerAniParam(env, dataHandler, aniContext)) {
        return false;
    }
    if (!HasReadPermission()) {
        ANI_ERR_LOG("requestCompositeAuxiliaryImageData no read permission");
        AniError::ThrowError(env, OHOS_PERMISSION_DENIED_CODE,
            "The app lacks permission to read image and video assets. (Permission: "
            + string(PERM_WRITE_IMAGEVIDEO) + ")");
        return false;
    }
    aniContext->hasReadPermission = true;
    if (!InitUserFileClient(env, context, aniContext->userId)) {
        ANI_ERR_LOG("requestCompositeAuxiliaryImageData InitUserFileClient failed");
        AniError::ThrowError(env, JS_E_INNER_FAIL, "InitUserFileClient failed");
        return false;
    }
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to create data handler");
        return false;
    }
    return true;
}

static ani_string RequestCompositeAuxiliaryImageDataByIpc(ani_env *env,
    unique_ptr<MediaAssetManagerAniContext> &aniContext)
{
    // Query composite auxiliary image via IPC control-plane, get fd directly.
    QueryCompositeAuxiliaryImageReqBody req;
    req.fileId = aniContext->fileId;
    QueryCompositeAuxiliaryImageRespBody resp;
    std::unordered_map<std::string, std::string> headerMap = {
        {MediaColumn::MEDIA_ID, std::to_string(aniContext->fileId)},
        {URI_TYPE, TYPE_PHOTOS},
    };
    int ret = IPC::UserDefineIPCClient().SetUserId(aniContext->userId).SetHeader(headerMap)
        .Call(static_cast<uint32_t>(MediaLibraryBusinessCode::QUERY_COMPOSITE_AUXILIARY_IMAGE_DATA), req, resp);
    if (ret != E_OK || resp.fd < 0) {
        ANI_ERR_LOG("No composite auxiliary image, fileId: %{public}d, ret: %{public}d",
            aniContext->fileId, ret);
        if (aniContext->dataHandlerRef != nullptr) {
            env->GlobalReference_Delete(aniContext->dataHandlerRef);
            aniContext->dataHandlerRef = nullptr;
        }
        AniError::ThrowError(env, JS_E_NO_COMPOSITE_AUXILIARY_IMAGE,
            "The asset has no composite auxiliary image");
        return nullptr;
    }
    aniContext->compositeFd = resp.fd;

    MediaAssetManagerAni::NotifyDataPreparedWithoutRegister(env, aniContext);
    AssetHandler *assetHandler = aniContext->assetHandler;
    aniContext->assetHandler = nullptr;
    if (assetHandler == nullptr) {
        ANI_ERR_LOG("create asset handler failed, fileId: %{public}d", aniContext->fileId);
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to create asset handler");
        return nullptr;
    }
    if (aniContext->dataHandlerRef != nullptr) {
        env->GlobalReference_Delete(aniContext->dataHandlerRef);
        aniContext->dataHandlerRef = nullptr;
    }
    // 先返回 requestId，数据交付异步化，保证 cancelRequest 可在交付前命中。
    std::thread(assetHandler->threadSafeFunc, assetHandler).detach();
    ani_string result {};
    if (MediaLibraryAniUtils::ToAniString(env, aniContext->requestId, result) != ANI_OK) {
        ANI_ERR_LOG("ToAniString requestId fail");
        return nullptr;
    }
    return result;
}

ani_string MediaAssetManagerAni::RequestCompositeAuxiliaryImageData(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object asset, ani_object dataHandler)
{
    MediaLibraryTracer tracer;
    tracer.Start("RequestCompositeAuxiliaryImageData");

    unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
    CHECK_COND_RET(aniContext != nullptr, nullptr, "aniContext is null");
    aniContext->returnDataType = ReturnDataType::TYPE_ARRAY_BUFFER;
    aniContext->isCompositeAuxiliary = true;
    aniContext->sourceMode = SourceMode::EDITED_MODE;
    aniContext->compatibleMode = CompatibleMode::ORIGINAL_FORMAT_MODE;

    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL,
            "This interface can be called only by system apps");
        return nullptr;
    }

    if (!ParseAndValidateCompositeAuxiliaryArgs(env, context, asset, dataHandler, aniContext)) {
        return nullptr;
    }

    aniContext->requestId = GenerateRequestId();
    return RequestCompositeAuxiliaryImageDataByIpc(env, aniContext);
}

ani_string MediaAssetManagerAni::RequestImage(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object asset, ani_object requestOptions, ani_object dataHandler)
{
    MediaLibraryTracer tracer;
    tracer.Start("RequestImage");

    unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
    CHECK_COND_RET(aniContext != nullptr, nullptr, "aniContext is null");
    aniContext->returnDataType = ReturnDataType::TYPE_IMAGE_SOURCE;
    CHECK_COND_RET(ParseRequestMediaArgs(env, aniContext, asset, requestOptions, dataHandler) == ANI_OK,
        nullptr, "ParseRequestMediaArgs fail");
    CHECK_COND(env, InitUserFileClient(env, context, aniContext->userId), JS_INNER_FAIL);
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef2) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr2) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    aniContext->requestId = GenerateRequestId();
    aniContext->subType = static_cast<PhotoSubType>(GetPhotoSubtype(env, asset));

    RequestExecute(env, aniContext);
    return RequestComplete(env, aniContext);
}

ani_status MediaAssetManagerAni::ParseEfficentRequestMediaArgs(ani_env *env,
    unique_ptr<MediaAssetManagerAniContext> &context,
    ani_object asset, ani_object requestOptions, ani_object dataHandler)
{
    CHECK_COND_RET(context != nullptr, ANI_INVALID_ARGS, "context is null");
    if (ParseArgGetPhotoAsset(env, asset, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetPhotoAsset error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetPhotoAsset error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetRequestOption(env, requestOptions, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetRequestOption error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetRequestOption error");
        return ANI_INVALID_ARGS;
    }
    if (ParseArgGetEfficientImageDataHandler(env, dataHandler, context) != ANI_OK) {
        ANI_ERR_LOG("requestMedia ParseArgGetEfficientImageDataHandler error");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestMedia ParseArgGetEfficientImageDataHandler error");
        return ANI_INVALID_ARGS;
    }
    context->hasReadPermission = HasReadPermission();
    return ANI_OK;
}

ani_string MediaAssetManagerAni::RequestEfficientImage(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object asset, ani_object requestOptions, ani_object dataHandler)
{
    MediaLibraryTracer tracer;
    tracer.Start("RequestEfficientImage");

    unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
    CHECK_COND_RET(aniContext != nullptr, nullptr, "aniContext is null");
    aniContext->returnDataType = ReturnDataType::TYPE_PICTURE;
    CHECK_COND_RET(ParseEfficentRequestMediaArgs(env, aniContext, asset, requestOptions, dataHandler) == ANI_OK,
        nullptr, "ParseEfficentRequestMediaArgs fail");
    CHECK_COND(env, InitUserFileClient(env, context, aniContext->userId), JS_INNER_FAIL);
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef2) != ANI_OK ||
        CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr2) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    aniContext->requestId = GenerateRequestId();
    aniContext->subType = static_cast<PhotoSubType>(GetPhotoSubtype(env, asset));

    RequestExecute(env, aniContext);
    return RequestComplete(env, aniContext);
}

static bool IsFastRequestCanceled(const std::string &requestId, std::string &photoId)
{
    AssetHandler *assetHandler = nullptr;
    if (!inProcessFastRequests.Find(requestId, assetHandler)) {
        ANI_ERR_LOG("requestId(%{public}s) not in progress.", requestId.c_str());
        return false;
    }

    if (assetHandler == nullptr) {
        ANI_ERR_LOG("assetHandler is nullptr.");
        return false;
    }
    photoId = assetHandler->photoId;
    inProcessFastRequests.Erase(requestId);
    return true;
}

static bool IsMapRecordCanceled(const std::string &requestId, std::string &photoId, ani_env *env)
{
    AssetHandler *assetHandler = nullptr;
    if (!IsInProcessInMapRecord(requestId, assetHandler)) {
        ANI_ERR_LOG("requestId(%{public}s) not in progress.", requestId.c_str());
        return false;
    }

    if (assetHandler == nullptr) {
        ANI_ERR_LOG("assetHandler is nullptr.");
        return false;
    }
    photoId = assetHandler->photoId;
    DeleteInProcessMapRecord(assetHandler->requestUri, assetHandler->requestId);
    DeleteAssetHandlerSafe(assetHandler, env);
    return true;
}

void MediaAssetManagerAni::CancelProcessImage(const std::string &photoId)
{
    std::string uriStr = CONST_PAH_CANCEL_PROCESS_IMAGE;
    MediaLibraryAniUtils::UriAppendKeyValue(uriStr, API_VERSION, to_string(MEDIA_API_VERSION_V10));
    Uri uri(uriStr);
    DataShare::DataSharePredicates predicates;
    int errCode = 0;
    std::vector<std::string> columns { photoId };
    UserFileClient::Query(uri, predicates, columns, errCode);
}

void MediaAssetManagerAni::CancelRequestExecute(unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "Ani context is null");
    MediaAssetManagerAni::CancelProcessImage(context->photoId);
}

void MediaAssetManagerAni::CancelRequestComplete(ani_env *env, unique_ptr<MediaAssetManagerAniContext> &context)
{
    CHECK_NULL_PTR_RETURN_VOID(context, "context is nullptr");
    ani_object errorObj {};
    if (context->error != ERR_DEFAULT) {
        context->HandleError(env, errorObj);
    }
    context.reset();
}

void MediaAssetManagerAni::CancelRequest(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_string requestIdAni)
{
    string requestId;
    CHECK_ARGS_RET_VOID(env,
        MediaLibraryAniUtils::GetParamStringWithLength(env, requestIdAni, REQUEST_ID_MAX_LEN, requestId),
        OHOS_INVALID_PARAM_CODE);
    std::string photoId = "";
    bool hasFastRequestInProcess = IsFastRequestCanceled(requestId, photoId);
    bool hasMapRecordInProcess = false;
    if (!hasFastRequestInProcess) {
        hasMapRecordInProcess = IsMapRecordCanceled(requestId, photoId, env);
    }
    if (hasFastRequestInProcess || hasMapRecordInProcess) {
        unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
        CHECK_NULL_PTR_RETURN_VOID(aniContext, "aniContext is nullptr");
        aniContext->photoId = photoId;
        CancelRequestExecute(aniContext);
        CancelRequestComplete(env, aniContext);
        return;
    }
    AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "requestId is invalid");
}

ani_string MediaAssetManagerAni::RequestVideoFile(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_object param)
{
    if (env == nullptr) {
        ANI_ERR_LOG("JSRequestVideoFile js arg invalid");
        AniError::ThrowError(env, JS_INNER_FAIL, "JSRequestVideoFile js arg invalid");
        return nullptr;
    }
    MediaLibraryTracer tracer;
    tracer.Start("JSRequestVideoFile");

    unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
    CHECK_COND_RET(aniContext != nullptr, nullptr, "aniContext is null");
    aniContext->returnDataType = ReturnDataType::TYPE_TARGET_PATH;
    if (ParseRequestMediaArgs(env, aniContext, param) != ANI_OK) {
        ANI_ERR_LOG("failed to parse requestVideo args");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "failed to parse requestVideo args");
        return nullptr;
    }
    if (!InitUserFileClient(env, context, aniContext->userId)) {
        ANI_ERR_LOG("JSRequestEfficientIImage init user file client failed");
        AniError::ThrowError(env, JS_INNER_FAIL, "handler is invalid");
        return nullptr;
    }
    if (aniContext->photoUri.length() > MAX_URI_SIZE || aniContext->destUri.length() > MAX_URI_SIZE) {
        ANI_ERR_LOG("request video file uri lens out of limit photoUri lens: %{public}zu, destUri lens: %{public}zu",
            aniContext->photoUri.length(), aniContext->destUri.length());
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "request video file uri lens out of limit");
        return nullptr;
    }
    if (MediaFileUtils::GetMediaType(aniContext->displayName) != MEDIA_TYPE_VIDEO ||
        MediaFileUtils::GetMediaType(MediaFileUtils::GetFileName(aniContext->destUri)) != MEDIA_TYPE_VIDEO) {
        ANI_ERR_LOG("request video file type invalid");
        AniError::ThrowError(env, OHOS_INVALID_PARAM_CODE, "request video file type invalid");
        return nullptr;
    }
    if (CreateDataHandlerRef(env, aniContext, aniContext->dataHandlerRef) != ANI_OK
            || CreateOnDataPreparedThreadSafeFunc(aniContext->onDataPreparedPtr) != ANI_OK) {
        ANI_ERR_LOG("CreateDataHandlerRef or CreateOnDataPreparedThreadSafeFunc failed");
        return nullptr;
    }
    if (!CreateOnProgressHandlerInfo(env, aniContext)) {
        ANI_ERR_LOG("CreateOnProgressHandlerInfo failed");
        return nullptr;
    }

    aniContext->requestId = GenerateRequestId();
    RequestVideoFileExecute(env, aniContext);
    return RequestComplete(env, aniContext);
}

static ani_status ParseArgsForLoadMovingPhoto(ani_env *env, ani_string aniImageFileUri, ani_string aniVideoFileUri,
    unique_ptr<MediaAssetManagerAniContext> &context)
{
    std::string imageFileUri;
    CHECK_STATUS_RET(
        MediaLibraryAniUtils::GetParamStringPathMax(env, aniImageFileUri, imageFileUri),
        "Failed to parse image file uri");
    std::string videoFileUri;
    CHECK_STATUS_RET(
        MediaLibraryAniUtils::GetParamStringPathMax(env, aniVideoFileUri, videoFileUri),
        "Failed to parse video file uri");
    CHECK_COND_RET(context != nullptr, ANI_ERROR, "context is null");
    std::string uri(imageFileUri + MOVING_PHOTO_URI_SPLIT + videoFileUri);
    context->photoUri = uri;
    return ANI_OK;
}

static ani_object LoadMovingPhotoComplete(ani_env *env, unique_ptr<MediaAssetManagerAniContext>& context)
{
    CHECK_COND_RET(context, nullptr, "context is null");

    MediaLibraryTracer tracer;
    tracer.Start("JSLoadMovingPhotoComplete");

    ani_object errorObj = nullptr;
    ani_object movingPhoto = nullptr;
    if (context->error == ERR_DEFAULT) {
        MovingPhotoParam movingPhotoParam;
        movingPhotoParam.compatibleMode = CompatibleMode::ORIGINAL_FORMAT_MODE;
        movingPhotoParam.requestId = context->requestId;
        movingPhoto = MovingPhotoAni::NewMovingPhotoAni(env, context->photoUri,
            SourceMode::EDITED_MODE, movingPhotoParam);
    } else {
        context->HandleError(env, errorObj);
    }

    tracer.Finish();
    context.reset();
    return movingPhoto;
}

ani_object MediaAssetManagerAni::LoadMovingPhoto(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_object context, ani_string imageFileUri, ani_string videoFileUri)
{
    unique_ptr<MediaAssetManagerAniContext> aniContext = make_unique<MediaAssetManagerAniContext>();
    if (ParseArgsForLoadMovingPhoto(env, imageFileUri, videoFileUri, aniContext) != ANI_OK) {
        return nullptr;
    }
    std::string movingPhotoUri = aniContext->photoUri;
    std::size_t splitPos = movingPhotoUri.find(MOVING_PHOTO_URI_SPLIT);
    if (splitPos != std::string::npos) {
        movingPhotoUri = movingPhotoUri.substr(0, splitPos);
    }
    int32_t fileId = MediaLibraryAniUtils::GetFileIdFromPhotoUri(movingPhotoUri);
    CHECK_COND_WITH_MESSAGE(env, !MediaLibraryAniUtils::HasSharedAlbumAsset({ std::to_string(fileId) }),
        "This operation is not supported for assets in shared albums");
    return LoadMovingPhotoComplete(env, aniContext);
}

// 同步接口：从应用沙箱中的合一文件加载 MovingPhoto，不依赖 context，也不初始化媒体库单例
ani_object MediaAssetManagerAni::LoadSingleFileMovingPhoto(ani_env *env, [[maybe_unused]] ani_class clazz,
    ani_string singleFileMovingPhotoUri)
{
    MediaLibraryTracer tracer;
    tracer.Start("LoadSingleFileMovingPhoto");

    std::string uriStr;
    if (MediaLibraryAniUtils::GetParamStringPathMax(env, singleFileMovingPhotoUri, uriStr) != ANI_OK ||
        uriStr.empty()) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID,
            "The singleFileMovingPhotoUri is invalid");
        return nullptr;
    }
    // 合一文件只支持应用沙箱文件，媒体库 uri 一律拒绝。
    // 沙箱单文件 uri 天然不含分隔符会被误判为媒体库 uri，必须按 scheme + authority 判定。
    if (MediaUriUtils::IsLibraryUri(uriStr)) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID,
            "The singleFileMovingPhotoUri is belonging to MediaLibrary");
        return nullptr;
    }
    AppFileService::ModuleFileUri::FileUri fileUri(uriStr);
    std::string realPath = fileUri.GetRealPath();
    if (realPath.empty()) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID,
            "Failed to resolve the real path of the singleFileMovingPhotoUri");
        return nullptr;
    }
    if (!MediaPureFileUtils::IsFileExists(realPath)) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID,
            "Failed to open the single-file moving photo");
        return nullptr;
    }
    if (!MovingPhotoFileUtils::IsLivePhotoAsset(realPath)) {
        AniError::ThrowError(env, JS_E_FILE_FORMAT_ERROR,
            "The file specified by singleFileMovingPhotoUri is not a valid single-file moving photo");
        return nullptr;
    }
    ani_object movingPhoto = MovingPhotoAni::NewSingleFileMovingPhotoAni(env, uriStr);
    CHECK_COND_RET(movingPhoto != nullptr, nullptr, "Failed to create ani object for single-file moving photo");
    tracer.Finish();
    return movingPhoto;
}
} // namespace OHOS::Media
