/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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

#include "media_library_ani.h"
#include "media_library_rebuild_ani.h"
#include "rebuild/media_rebuild_notify_info.h"

#include <algorithm>
#include <limits>
#include <nlohmann/json.hpp>

#include "ani_class_name.h"
#include "ani_error.h"
#include "media_library_error_code.h"
#include "medialibrary_business_code.h"
#include "medialibrary_client_errno.h"
#include "medialibrary_errno.h"
#include "user_define_ipc_client.h"
#include "rebuild_vo.h"

namespace OHOS::Media {
namespace {
constexpr int32_t REBUILD_OPERATION_FAILED = 23800310;
const std::string REBUILD_STATE_CLASS = PAH_CLASS_SPACE + "RebuildState";
const std::string REBUILD_PROGRESS_CLASS = PAH_CLASS_SPACE + "RebuildProgressInfoHandle";
const std::string REBUILD_INFO_CLASS = PAH_CLASS_SPACE + "RebuildInfoHandle";
using Json = nlohmann::json;

int32_t CallRebuildService(ani_env *env, ani_object object, MediaLibraryBusinessCode command,
    std::string *payload = nullptr)
{
    auto *helper = MediaLibraryAni::Unwrap(env, object);
    if (helper == nullptr) { return MEDIA_LIBRARY_INVALID_PARAMETER_ERROR; }
    IPC::MediaEmptyObjVo request;
    IPC::UserDefineIPCClient client;
    client.SetUserId(helper->GetUserId());
    const auto operation = static_cast<uint32_t>(command);
    if (payload == nullptr) { return MediaRebuildAni::NormalizeRebuildError(client.Call(operation, request)); }

    RebuildProgressRespBody response;
    const int32_t error = MediaRebuildAni::NormalizeRebuildError(client.Call(operation, request, response));
    *payload = std::move(response.progressJson);
    return error;
}

template<typename... Args>
ani_object NewRebuildObject(ani_env *env, const std::string &name, Args... args)
{
    ani_class type {};
    ani_method ctor {};
    ani_object result {};
    if (env->FindClass(name.c_str(), &type) != ANI_OK ||
        env->Class_FindMethod(type, "<ctor>", nullptr, &ctor) != ANI_OK ||
        env->Object_New(type, ctor, &result, args...) != ANI_OK) {
        return nullptr;
    }
    return result;
}

bool ReadInt64(const Json &object, const char *key, int64_t &value)
{
    const auto field = object.find(key);
    if (field == object.end() || !field->is_number_integer()) { return false; }
    value = field->get<int64_t>();
    return true;
}

ani_int ClampToAniInt(int64_t value)
{
    constexpr int64_t minValue = std::numeric_limits<int32_t>::min();
    constexpr int64_t maxValue = std::numeric_limits<int32_t>::max();
    return static_cast<ani_int>(std::clamp(value, minValue, maxValue));
}

ani_object BuildRebuildInfo(ani_env *env, const Json &data)
{
    const auto stats = data.find("rebuildInfo");
    if (stats == data.end() || !stats->is_object()) { return nullptr; }
    int64_t skipped;
    int64_t recovered;
    int64_t mismatch;
    int64_t consistent;
    if (!ReadInt64(*stats, "metaSkippedCount", skipped) || !ReadInt64(*stats, "recoveredFromScanCount", recovered) ||
        !ReadInt64(*stats, "fieldMismatchCount", mismatch) || !ReadInt64(*stats, "consistentCount", consistent)) {
        return nullptr;
    }
    return NewRebuildObject(env, REBUILD_INFO_CLASS, ClampToAniInt(skipped),
        ClampToAniInt(recovered), ClampToAniInt(mismatch), ClampToAniInt(consistent));
}
}

int32_t MediaRebuildAni::NormalizeRebuildError(int32_t error)
{
    if (error == -E_CHECK_SYSTEMAPP_FAIL) { return E_CHECK_SYSTEMAPP_FAIL; }
    if (error == E_PERMISSION_DENIED || error == E_IPC_PERMISSION_DENIED) { return OHOS_PERMISSION_DENIED_CODE; }
    return error < 0 ? REBUILD_OPERATION_FAILED : error;
}

ani_object MediaRebuildAni::CreateRebuildProgressInfo(ani_env *env, const std::string &payload)
{
    const auto data = Json::parse(payload, nullptr, false);
    int64_t state;
    int64_t count;
    int64_t error;
    if (!data.is_object() || !ReadInt64(data, "state", state) || !ReadInt64(data, "processedCount", count) ||
        !ReadInt64(data, "errorCode", error)) {
        return nullptr;
    }
    ani_enum type {};
    ani_enum_item value {};
    if (state < 0 || state > static_cast<int32_t>(Notification::RebuildState::FAILED) ||
        env->FindEnum(REBUILD_STATE_CLASS.c_str(), &type) != ANI_OK ||
        env->Enum_GetEnumItemByIndex(type, static_cast<ani_size>(state), &value) != ANI_OK) {
        return nullptr;
    }

    ani_ref stats {};
    if (state == static_cast<int32_t>(Notification::RebuildState::COMPLETED)) {
        stats = BuildRebuildInfo(env, data);
        if (stats == nullptr) { return nullptr; }
    } else if (env->GetUndefined(&stats) != ANI_OK) {
        return nullptr;
    }
    return NewRebuildObject(env, REBUILD_PROGRESS_CLASS, value, ClampToAniInt(count),
        ClampToAniInt(error), stats);
}

void MediaRebuildAni::Rebuild(ani_env *env, ani_object object)
{
    const int32_t error = CallRebuildService(env, object, MediaLibraryBusinessCode::PAH_REBUILD);
    if (error != E_OK) { AniError::ThrowError(env, error, "Media database rebuild request failed"); }
}

int32_t MediaRebuildAni::ReadRebuildProgress(ani_env *env, ani_object object, std::string &payload)
{
    return CallRebuildService(env, object, MediaLibraryBusinessCode::PAH_GET_REBUILD_INFO, &payload);
}

ani_object MediaRebuildAni::GetRebuildInfo(ani_env *env, ani_object object)
{
    std::string payload;
    const int32_t error = ReadRebuildProgress(env, object, payload);
    auto result = error == E_OK ? CreateRebuildProgressInfo(env, payload) : nullptr;
    if (result == nullptr) {
        AniError::ThrowError(env, error == E_OK ? REBUILD_OPERATION_FAILED : error, "Read rebuild state failed");
    }
    return result;
}

void MediaRebuildAni::ClearRebuildInfo(ani_env *env, ani_object object)
{
    const int32_t error = CallRebuildService(env, object, MediaLibraryBusinessCode::PAH_CLEAR_REBUILD_INFO);
    if (error != E_OK) { AniError::ThrowError(env, error, "Clear rebuild completion failed"); }
}

} // namespace OHOS::Media
