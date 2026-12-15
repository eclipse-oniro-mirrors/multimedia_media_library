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

#include "media_library_napi.h"
#include "rebuild/media_rebuild_notify_info.h"

#include <nlohmann/json.hpp>

namespace OHOS::Media {
namespace {
constexpr int32_t REBUILD_COMPLETED_STATE = static_cast<int32_t>(Notification::RebuildState::COMPLETED);

static bool PutRebuildNumber(napi_env env, napi_value object, const nlohmann::json &data, const char *key)
{
    const auto item = data.find(key);
    if (item == data.end() || !item->is_number_integer()) { return false; }
    napi_value value = nullptr;
    return napi_create_int64(env, item->get<int64_t>(), &value) == napi_ok &&
        napi_set_named_property(env, object, key, value) == napi_ok;
}

} // namespace

napi_value MediaLibraryNapi::CreateRebuildProgressInfo(napi_env env, const std::string &payload)
{
    const auto data = nlohmann::json::parse(payload, nullptr, false);
    if (!data.is_object()) {
        return nullptr;
    }
    napi_value result = nullptr;
    if (napi_create_object(env, &result) != napi_ok) {
        return nullptr;
    }
    for (const char *name : {"state", "processedCount", "errorCode"}) {
        if (!PutRebuildNumber(env, result, data, name)) {
            return nullptr;
        }
    }
    if (data["state"] != REBUILD_COMPLETED_STATE) {
        return result;
    }
    const auto stats = data.find("rebuildInfo");
    if (stats == data.end() || !stats->is_object()) {
        return nullptr;
    }
    napi_value info = nullptr;
    if (napi_create_object(env, &info) != napi_ok) {
        return nullptr;
    }
    for (const char *name : {"metaSkippedCount", "recoveredFromScanCount", "fieldMismatchCount", "consistentCount"}) {
        if (!PutRebuildNumber(env, info, *stats, name)) {
            return nullptr;
        }
    }
    if (napi_set_named_property(env, result, "rebuildInfo", info) != napi_ok) {
        return nullptr;
    }
    return result;
}

} // namespace OHOS::Media
