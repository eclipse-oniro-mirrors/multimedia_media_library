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
#ifndef OHOS_MEDIA_REBUILD_META_RESTORER_H
#define OHOS_MEDIA_REBUILD_META_RESTORER_H

#include "rebuild_session.h"
#include <filesystem>
#include <optional>

namespace OHOS::Media {
struct RecoveryTableColumn;

std::optional<int64_t> GetNumberFromJson(const nlohmann::json &j, const std::string &key);
std::optional<std::string> GetStringFromJson(const nlohmann::json &j, const std::string &key);
void PopulateValuesBucketFromJson(const nlohmann::json &j, const std::vector<RecoveryTableColumn> &schema,
    const std::unordered_set<std::string> &excludedColumns, NativeRdb::ValuesBucket &values);
std::string ReadJsonStringOrDefault(const nlohmann::json &j, const std::string &key);
bool IsNormalPhotoBucket(std::string_view name);
bool SkipRecoveryMeta(const nlohmann::json &asset);
int32_t GetTotalBackupFileCount();
int32_t ScanOutOfLakeOriginals(const std::string &cloudFilesDir, const std::string &taskId,
    const std::function<void(int32_t)> &onScanInserted);

#ifdef MEDIALIBRARY_LAKE_SUPPORT
bool IsLakeRecoveryRequired();
bool IsLakeRecoveryMounted();
#endif
bool WaitForceSourcesReady(RebuildSessionContext &context);
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REBUILD_META_RESTORER_H
