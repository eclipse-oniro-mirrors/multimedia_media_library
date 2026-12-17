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
#include "default_album_name_callback_ani.h"

#include "media_library_ani.h"
#include "medialibrary_ani_log.h"
#include "media_file_utils.h"
#include "userfile_client.h"
#include "medialibrary_ani_utils.h"

using namespace std;

namespace OHOS {
namespace Media {
namespace {
static constexpr int32_t DEFAULT_ALBUM_NAME_CODE_SUCCESS = 0;
static const string DEFAULT_ALBUM_NAME_KEY = "defaultAlbumName";
static const string RESULT_PARAM = "result";
static const string DATA_PARAM = "data";
// Error sentinel routed through the result callback: a native ThrowError inside this
// asynchronous callback escapes arkts try/catch on the static VM and kills the whole
// host process (same defect fixed in ConfirmCallback/ShortTermCallback::SendMessageBack).
static const string ERR_RESULT_SENTINEL_PREFIX = "__MEDIA_LIBRARY_ERROR__:";
}

DefaultAlbumNameCallback::DefaultAlbumNameCallback(ani_env *env, Ace::UIContent *uiContent)
{
    this->env_ = env;
    this->uiContent = uiContent;
    ani_vm *aniVm = nullptr;
    if (env != nullptr && env->GetVM(&aniVm) == ANI_OK && aniVm != nullptr) {
        this->etsVm_ = aniVm;
    }
}

void DefaultAlbumNameCallback::OnRelease(int32_t releaseCode)
{
    CloseModalUIExtension();
}

void DefaultAlbumNameCallback::OnResult(int32_t resultCode, const OHOS::AAFwk::Want &want)
{
    ani_env *etsEnv {};
    CHECK_IF_EQUAL(this->etsVm_ != nullptr, "etsVm_ is nullptr");
    CHECK_IF_EQUAL(this->etsVm_->GetEnv(ANI_VERSION_1, &etsEnv) == ANI_OK, "GetEnv fail");
    string defaultAlbumName;
    if (resultCode == DEFAULT_ALBUM_NAME_CODE_SUCCESS) {
        this->resultCode_ = resultCode;
        if (!want.HasParameter(DEFAULT_ALBUM_NAME_KEY)) {
            // Do NOT ThrowError here: an uncaught native exception in this asynchronous
            // callback terminates the whole host process on the static VM. Mark the
            // failure and let SendMessageBack route it as an error sentinel instead.
            ANI_ERR_LOG("Can't get string from want.");
            this->resultCode_ = JS_INNER_FAIL;
            SendMessageBack(defaultAlbumName);
            return;
        }
        defaultAlbumName = want.GetStringParam(DEFAULT_ALBUM_NAME_KEY);
    } else {
        this->resultCode_ = JS_INNER_FAIL;
    }
    SendMessageBack(defaultAlbumName);
}

void DefaultAlbumNameCallback::OnError(int32_t code, const std::string &name, const std::string &message)
{
    ANI_INFO_LOG("Code is %{public}d, name is %{public}s, message is %{public}s.", code, name.c_str(),
        message.c_str());
    this->resultCode_ = JS_INNER_FAIL;
    string defaultAlbumName;
    SendMessageBack(defaultAlbumName);
}

void DefaultAlbumNameCallback::OnReceive(const OHOS::AAFwk::WantParams &request)
{
    ANI_INFO_LOG("OnReceive enter.");
}

void DefaultAlbumNameCallback::SetSessionId(int32_t sessionId)
{
    this->sessionId_ = sessionId;
}

void DefaultAlbumNameCallback::SetFunc(ani_fn_object func)
{
    ani_ref cbOnRef {};
    if (this->env_ == nullptr) {
        ANI_ERR_LOG("env_ is nullptr");
        AniError::ThrowError(this->env_, JS_INNER_FAIL, __FUNCTION__, __LINE__);
        return;
    }
    this->env_->GlobalReference_Create(static_cast<ani_ref>(func), &cbOnRef);
    this->callbackRef = cbOnRef;
}

void DefaultAlbumNameCallback::SendMessageBack(const string &defaultAlbumName)
{
    CloseModalUIExtension();

    ani_env *etsEnv {};
    CHECK_IF_EQUAL(this->etsVm_ != nullptr, "etsVm_ is nullptr");
    CHECK_IF_EQUAL(this->etsVm_->GetEnv(ANI_VERSION_1, &etsEnv) == ANI_OK, "GetEnv fail");

    if (etsEnv == nullptr || this->callbackRef == nullptr) {
        // Do NOT ThrowError here: an uncaught native exception in this asynchronous
        // callback terminates the whole host process on the static VM.
        ANI_ERR_LOG("env_ or callbackRef is nullptr");
        return;
    }
    if (this->resultCode_ != 0) {
        ANI_ERR_LOG("resultCode_ = %{public}d", this->resultCode_);
        // Do NOT ThrowError here: on the static VM an uncaught native exception terminates
        // the whole host process. Route the error code through the result callback as a
        // sentinel string and let the ets layer reject the pending Promise instead.
        string errResult = ERR_RESULT_SENTINEL_PREFIX + to_string(this->resultCode_);
        ani_string errArg = nullptr;
        if (etsEnv->String_NewUTF8(errResult.c_str(), errResult.size(), &errArg) != ANI_OK ||
            errArg == nullptr) {
            ANI_ERR_LOG("Failed to build error sentinel string");
            return;
        }
        ani_fn_object errCallback = static_cast<ani_fn_object>(this->callbackRef);
        vector<ani_ref> errArgs = {reinterpret_cast<ani_ref>(errArg)};
        ani_ref errRetVal;
        if (etsEnv->FunctionalObject_Call(errCallback, errArgs.size(), errArgs.data(), &errRetVal) != ANI_OK) {
            ANI_ERR_LOG("Failed to invoke result callback with error sentinel");
        }
        return;
    }
    ani_string arg = nullptr;
    if (MediaLibraryAniUtils::ToAniString(etsEnv, defaultAlbumName, arg) != ANI_OK || arg == nullptr) {
        ANI_ERR_LOG("Failed to build result string");
        return;
    }
    ani_fn_object aniCallback = static_cast<ani_fn_object>(this->callbackRef);
    vector<ani_ref> args = {reinterpret_cast<ani_ref>(arg)};
    ani_ref returnVal;
    if (etsEnv->FunctionalObject_Call(aniCallback, args.size(), args.data(), &returnVal) != ANI_OK) {
        ANI_ERR_LOG("Failed to invoke result callback");
    }
}

void DefaultAlbumNameCallback::CloseModalUIExtension()
{
    ANI_INFO_LOG("Called.");

#ifdef HAS_ACE_ENGINE_PART
    if (this->uiContent != nullptr) {
        uiContent->CloseModalUIExtension(this->sessionId_);
    }
#endif
}
}
}
