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

#include <mutex>
#include <set>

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

std::string OperationPersistence::Serialize(const std::vector<std::string> &fileIds)
{
    std::string result;
    for (size_t i = 0; i < fileIds.size(); i++) {
        result += (i > 0 ? "," + fileIds[i] : fileIds[i]);
    }
    return result;
}

std::vector<std::string> OperationPersistence::Deserialize(const std::string &str)
{
    std::vector<std::string> fileIds;
    CHECK_AND_RETURN_RET(!str.empty(), fileIds);
    size_t start = 0;
    size_t pos;
    while ((pos = str.find(',', start)) != std::string::npos) {
        fileIds.push_back(str.substr(start, pos - start));
        start = pos + 1;
    }
    fileIds.push_back(str.substr(start));
    return fileIds;
}

int32_t OperationPersistence::Save(const std::string &scene, const std::vector<std::string> &fileIds)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto prefs = GetPrefs();
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, E_ERR, "GetPreferences failed");
    auto existing = Deserialize(prefs->GetString(scene, ""));
    existing.insert(existing.end(), fileIds.begin(), fileIds.end());
    prefs->PutString(scene, Serialize(existing));
    prefs->FlushSync();
    MEDIA_INFO_LOG("Save: scene=%{public}s, append=%{public}zu, total=%{public}zu",
        scene.c_str(), fileIds.size(), existing.size());
    return E_OK;
}

int32_t OperationPersistence::Remove(const std::string &scene, const std::vector<std::string> &fileIds)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto prefs = GetPrefs();
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, E_ERR, "GetPreferences failed");
    auto existing = Deserialize(prefs->GetString(scene, ""));
    std::set<std::string> toRemove(fileIds.begin(), fileIds.end());
    std::vector<std::string> remaining;
    for (const auto &id : existing) {
        CHECK_AND_CONTINUE(toRemove.find(id) != toRemove.end());
        remaining.push_back(id);
    }
    if (remaining.empty()) {
        prefs->Delete(scene);
    } else {
        prefs->PutString(scene, Serialize(remaining));
    }
    prefs->FlushSync();
    MEDIA_INFO_LOG("Remove: scene=%{public}s, remove=%{public}zu, remaining=%{public}zu",
        scene.c_str(), fileIds.size(), remaining.size());
    return E_OK;
}

std::vector<std::string> OperationPersistence::Load(const std::string &scene)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto prefs = GetPrefs();
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, {}, "GetPreferences failed");
    auto fileIds = Deserialize(prefs->GetString(scene, ""));
    MEDIA_INFO_LOG("Load: scene=%{public}s, count=%{public}zu", scene.c_str(), fileIds.size());
    return fileIds;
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
