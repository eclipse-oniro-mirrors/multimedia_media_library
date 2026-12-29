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
#ifndef OHOS_MEDIA_REBUILD_STATUS_STORE_H
#define OHOS_MEDIA_REBUILD_STATUS_STORE_H

#include "rebuild_session.h"
#include <filesystem>

namespace OHOS::Media {
bool IsRecoveryFileMissing(int error);
std::string GetLegacyMetaStatusPath();
bool SyncRecoveryDirectory(const std::string &parent);
ForceStatusRead ReadForceStatus(const std::string &path, nlohmann::json &status);
nlohmann::json ReadRecoveryFileIdentity(const std::string &path, bool privateFile = false, int *statError = nullptr);
std::string GetRecoveryRdbDirectory();
nlohmann::json EmptyForceStats();
bool IsFutureForceStatus(const nlohmann::json &status);
nlohmann::json EncodeForceProgress(const nlohmann::json &progress);
void DecodeForceProgress(nlohmann::json &progress);
int64_t ForceBucketTotal(const nlohmann::json &progress, const char *mapName, size_t index);
void RestoreForceCounters(const nlohmann::json &progress);
void RollbackForceUnit();
int32_t BeginForceUnit(const std::string &phase, const std::string &unit, ForceUnitStats &counts, bool &replay);
int32_t CommitForceUnit(const std::string &phase, const std::string &unit, const ForceUnitStats &counts);
bool RefreshForceLedger(nlohmann::json &progress);
int32_t ForceStateForPhase(const std::string &phase);
nlohmann::json ForcePublicProgress(const nlohmann::json &status);
void CacheForceProgress(const std::string &path, const nlohmann::json &progress);
void PublishForceProgress(const nlohmann::json &status, bool tick = false);
void CountForceCheckedFile();
bool WriteRecoveryStatus(const std::string &path, const nlohmann::json &status);
bool RemoveRecoveryStatus(const std::string &path);
bool HasRecoveryStatus(const std::string &path);
int32_t PublishForceLedger();
int32_t FinishForceUnit(const std::string &phase, const std::string &unit, const ForceUnitStats &counts,
    ForceUnitGuard &guard);
std::filesystem::path GetRecoveryStageDirectory(const std::string &mainPath, const std::string &taskId);
bool IsRecoveryTaskId(const std::string &taskId);
bool IsRecoveryStageDirectory(const std::filesystem::path &directory, int *statError = nullptr,
    bool requirePrivateMode = false);
bool PrepareRecoveryProgress(nlohmann::json &progress, std::string &statusPath);
void PublishForcePendingState(bool pending);
bool HasActiveForceStatus(const nlohmann::json &status);
bool HasStoredForceRebuild();
std::string ReadStoredForceRebuildInfo(const std::string &statusPath = "");
nlohmann::json BuildCompletedForceProgress(const nlohmann::json &progress, int64_t count);
std::string GetForcePostPath(const std::string &statusPath);
bool IsValidForcePost(const nlohmann::json &post);
bool SaveForcePost(const std::string &path, const nlohmann::json &post);
bool PersistCompletedForceRebuild(const std::string &statusPath, const nlohmann::json &progress, int64_t count);
bool RemoveCompletedForceRebuild(const std::string &statusPath);
bool RemoveForceStaging(const std::string &mainPath, const nlohmann::json &progress, bool failedBeforeImport = false);
ForceDatabaseMatch MatchForceDatabase(const std::string &path, nlohmann::json &progress, bool rebuilt);
bool ClearOwnedForceFlag();
bool CleanInvalidForceStatus(const std::string &path, const nlohmann::json &progress);
ForceDatabaseMatch ReloadForceProgress(const std::string &path, nlohmann::json &active);

#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
int32_t ResolveRecoveryAccountId();
#endif
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REBUILD_STATUS_STORE_H
