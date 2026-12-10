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
#ifndef OPERATION_PERSISTENCE_H
#define OPERATION_PERSISTENCE_H

#include <mutex>
#include <string>
#include <vector>

namespace OHOS::Media {
/*
 * Generic persistence for batch operation file IDs.
 * Persists to NativePreferences, keyed by scene string.
 * One Preferences file shared across all scenes; scene is the key.
 * Usage: Save at operation start, Clear on full success.
 *        Load at startup to recover interrupted operations.
 */
class OperationPersistence {
public:
    static int32_t Save(const std::string &scene, const std::vector<std::string> &fileIds);
    static int32_t Remove(const std::string &scene, const std::vector<std::string> &fileIds);
    static std::vector<std::string> Load(const std::string &scene);
    static int32_t Clear(const std::string &scene);

private:
    OperationPersistence() = default;
    static std::string Serialize(const std::vector<std::string> &fileIds);
    static std::vector<std::string> Deserialize(const std::string &str);
    static std::mutex mutex_;
};
} // namespace OHOS::Media
#endif // OPERATION_PERSISTENCE_H
