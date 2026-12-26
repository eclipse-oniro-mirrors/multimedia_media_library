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
#define MLOG_TAG "OperationPersistence"

#include "operation_persistence.h"

#include <nlohmann/json.hpp>
#include <utility>

#include "media_log.h"
#include "medialibrary_errno.h"
#include "preferences_helper.h"

namespace OHOS::Media {
static constexpr const char *PREFERENCES_PATH = "/data/storage/el2/base/preferences/operation_persistence.xml";
std::mutex OperationPersistence::mutex_;

static std::shared_ptr<NativePreferences::Preferences> GetPrefs()
{
    int32_t errCode;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(PREFERENCES_PATH, errCode);
    CHECK_AND_PRINT_LOG(prefs != nullptr, "GetPreferences failed, err: %{public}d", errCode);
    return prefs;
}

std::string OperationPersistence::Serialize(const TaskFileIdsMap &map)
{
    nlohmann::json taskFileIdsJson = nlohmann::json::object();
    for (const auto &[taskId, fileIds] : map) {
        taskFileIdsJson[taskId] = fileIds;
    }
    return taskFileIdsJson.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

OperationPersistence::TaskFileIdsMap OperationPersistence::Deserialize(const std::string &str)
{
    TaskFileIdsMap map;
    CHECK_AND_RETURN_RET(!str.empty(), map);
    nlohmann::json taskFileIdsJson = nlohmann::json::parse(str, nullptr, false);
    CHECK_AND_RETURN_RET_LOG(!taskFileIdsJson.is_discarded() && taskFileIdsJson.is_object(), map,
        "Deserialize: invalid JSON");
    for (auto it = taskFileIdsJson.begin(); it != taskFileIdsJson.end(); ++it) {
        const auto &value = it.value();
        CHECK_AND_CONTINUE_INFO_LOG(value.is_array(),
            "Deserialize: taskId %{public}s value is not an array, skip", it.key().c_str());
        std::vector<std::string> elements;
        for (const auto &element : value) {
            CHECK_AND_BREAK_INFO_LOG(element.is_string(),
                "Deserialize: taskId %{public}s value is not a string array, skip", it.key().c_str());
            elements.push_back(element.get<std::string>());
        }
        CHECK_AND_CONTINUE(elements.size() == value.size());
        map[it.key()] = std::move(elements);
    }
    return map;
}

int32_t OperationPersistence::Save(const std::string &scene, const std::string &taskId,
    const std::vector<std::string> &fileIds)
{
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), E_OK, "Save: empty fileIds, skip");
    std::lock_guard<std::mutex> lock(mutex_);
    auto prefs = GetPrefs();
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, E_ERR, "GetPreferences failed");
    auto map = Deserialize(prefs->GetString(scene, ""));
    map[taskId] = fileIds;
    CHECK_AND_RETURN_RET_LOG(prefs->PutString(scene, Serialize(map)) == NativePreferences::E_OK, E_ERR,
        "Save: PutString failed, scene=%{public}s, taskId=%{public}s, fileIds=%{public}zu, tasks=%{public}zu",
        scene.c_str(), taskId.c_str(), fileIds.size(), map.size());
    CHECK_AND_RETURN_RET_LOG(prefs->FlushSync() == NativePreferences::E_OK, E_ERR,
        "Save: FlushSync failed, scene=%{public}s, taskId=%{public}s, fileIds=%{public}zu, tasks=%{public}zu",
        scene.c_str(), taskId.c_str(), fileIds.size(), map.size());
    MEDIA_INFO_LOG("Save: scene=%{public}s, taskId=%{public}s, fileIds=%{public}zu, tasks=%{public}zu",
        scene.c_str(), taskId.c_str(), fileIds.size(), map.size());
    return E_OK;
}

int32_t OperationPersistence::Remove(const std::string &scene, const std::string &taskId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto prefs = GetPrefs();
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, E_ERR, "GetPreferences failed");
    auto map = Deserialize(prefs->GetString(scene, ""));
    auto erased = map.erase(taskId);
    int32_t errorCode = map.empty() ? prefs->Delete(scene) : prefs->PutString(scene, Serialize(map));
    CHECK_AND_RETURN_RET_LOG(errorCode == NativePreferences::E_OK, E_ERR,
        "Remove: Delete/PutString failed, scene=%{public}s, taskId=%{public}s, erased=%{public}zu, tasks=%{public}zu",
        scene.c_str(), taskId.c_str(), erased, map.size());
    errorCode = prefs->FlushSync();
    CHECK_AND_RETURN_RET_LOG(errorCode == NativePreferences::E_OK, E_ERR,
        "Remove: FlushSync failed, scene=%{public}s, taskId=%{public}s, erased=%{public}zu, tasks=%{public}zu",
        scene.c_str(), taskId.c_str(), erased, map.size());
    MEDIA_INFO_LOG("Remove: scene=%{public}s, taskId=%{public}s, erased=%{public}zu, tasks=%{public}zu",
        scene.c_str(), taskId.c_str(), erased, map.size());
    return E_OK;
}

OperationPersistence::TaskFileIdsMap OperationPersistence::LoadAll(const std::string &scene)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto prefs = GetPrefs();
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, {}, "GetPreferences failed");
    auto map = Deserialize(prefs->GetString(scene, ""));
    size_t total = 0;
    for (const auto &[taskId, fileIds] : map) {
        total += fileIds.size();
    }
    MEDIA_INFO_LOG("LoadAll: scene=%{public}s, tasks=%{public}zu, totalFileIds=%{public}zu",
        scene.c_str(), map.size(), total);
    return map;
}

int32_t OperationPersistence::Clear(const std::string &scene)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto prefs = GetPrefs();
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, E_ERR, "GetPreferences failed");
    prefs->Delete(scene);
    prefs->FlushSync();
    MEDIA_INFO_LOG("Clear: scene=%{public}s", scene.c_str());
    return E_OK;
}
} // namespace OHOS::Media
