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

#define MLOG_TAG "Media_Reverse_Clone_Marker"

#include "reverse_clone_restore_marker.h"

#include "acl.h"

#include "media_log.h"
#ifdef META_RECOVERY_SUPPORT
#include "medialibrary_meta_recovery.h"
#endif
#include "media_pure_file_utils.h"
#include "media_time_utils.h"
#include "preferences.h"
#include "preferences_helper.h"
#include "application_context.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_manager.h"
#include "account_scope.h"
#endif

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <string>

namespace OHOS {
namespace Media {
namespace {
const std::string REVERSE_CLONE_RESTORE_RDB_MARKER_XML =
    "/data/storage/el2/database/rdb/media_library_reverse_restore_marker.xml";
const std::string REVERSE_CLONE_RESTORE_KVDB_MARKER_XML =
#ifdef MEDIALIBRARY_KVDB_TEST_ROOT
    MEDIALIBRARY_KVDB_TEST_ROOT "/kvdb/kvdb_reverse_restore_marker.xml";
#else
    "/data/storage/el2/database/kvdb/kvdb_reverse_restore_marker.xml";
#endif
const std::string REVERSE_CLONE_RESTORE_MARKER_TIME = "reverse_restore_marker_time";
std::mutex g_rebuildMarkerMutex;
const std::string REBUILD_MARKER_FILE = "media_library_rebuild_marker.xml";
const std::string REBUILD_MARKER_TIME = "rebuild_marker_time";
constexpr int64_t MILLISECONDS_PER_SECOND = 1000;
constexpr int64_t NANOSECONDS_PER_MILLISECOND = 1000000;
constexpr int64_t REVERSE_CLONE_RESTORE_MARKER_TTL_MILLISECONDS = 48 * 60 * 60 * MILLISECONDS_PER_SECOND;
} // namespace

std::string ReverseCloneRestoreMarker::GetMarkerPath(ReverseCloneMarkerType type)
{
    return type == ReverseCloneMarkerType::RDB ? REVERSE_CLONE_RESTORE_RDB_MARKER_XML :
        REVERSE_CLONE_RESTORE_KVDB_MARKER_XML;
}

bool ReverseCloneRestoreMarker::GetRecordTime(ReverseCloneMarkerType type, int64_t &recordTimeMilliseconds)
{
    std::string markerPath = GetMarkerPath(type);
    CHECK_AND_RETURN_RET_INFO_LOG(MediaPureFileUtils::IsFileExists(markerPath), false,
        "reverse clone restore marker does not exist, type=%{public}d", static_cast<int>(type));
    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(markerPath, errCode);
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, false,
        "get reverse clone marker prefs failed, type=%{public}d, err=%{public}d", static_cast<int>(type), errCode);

    recordTimeMilliseconds = prefs->GetLong(REVERSE_CLONE_RESTORE_MARKER_TIME, 0);
    return recordTimeMilliseconds > 0;
}

bool ReverseCloneRestoreMarker::Exists(ReverseCloneMarkerType type)
{
    return MediaPureFileUtils::IsFileExists(GetMarkerPath(type));
}

bool ReverseCloneRestoreMarker::Delete(ReverseCloneMarkerType type)
{
    std::string markerPath = GetMarkerPath(type);
    CHECK_AND_RETURN_RET_INFO_LOG(MediaPureFileUtils::IsFileExists(markerPath), true,
        "reverse clone restore marker does not exist, type=%{public}d", static_cast<int>(type));
    int32_t errCode = NativePreferences::PreferencesHelper::DeletePreferences(markerPath);
    CHECK_AND_RETURN_RET_LOG(errCode == 0, false,
        "delete reverse clone restore marker failed, type=%{public}d, err=%{public}d",
        static_cast<int>(type), errCode);
    MEDIA_INFO_LOG("reverse clone restore marker deleted, type=%{public}d", static_cast<int>(type));
    return true;
}

bool ReverseCloneRestoreMarker::Recreate(ReverseCloneMarkerType type)
{
    CHECK_AND_RETURN_RET(Delete(type), false);

    std::string markerPath = GetMarkerPath(type);
    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(markerPath, errCode);
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, false,
        "get reverse clone marker prefs failed, type=%{public}d, err=%{public}d",
        static_cast<int>(type), errCode);

    int64_t currentTime = MediaTimeUtils::UTCTimeMilliSeconds();
    int32_t ret = prefs->PutLong(REVERSE_CLONE_RESTORE_MARKER_TIME, currentTime);
    CHECK_AND_RETURN_RET_LOG(ret == NativePreferences::E_OK, false,
        "put reverse clone restore marker failed, type=%{public}d, ret=%{public}d",
        static_cast<int>(type), ret);
    ret = prefs->FlushSync();
    CHECK_AND_RETURN_RET_LOG(ret == NativePreferences::E_OK, false,
        "flush reverse clone restore marker failed, type=%{public}d, ret=%{public}d",
        static_cast<int>(type), ret);
    MEDIA_INFO_LOG("reverse clone restore marker recreated, type=%{public}d, timeMs=%{public}" PRId64,
        static_cast<int>(type), currentTime);
    return true;
}

bool ReverseCloneRestoreMarker::RecreateRebuildMarker(const std::string &rdbDirectory)
{
    std::lock_guard<std::mutex> lock(g_rebuildMarkerMutex);
    const std::string markerPath = rdbDirectory + "/" + REBUILD_MARKER_FILE;
    int64_t oldModifiedTime = 0;
    struct stat markerInfo {};
    if (stat(markerPath.c_str(), &markerInfo) == 0) {
        oldModifiedTime = static_cast<int64_t>(markerInfo.st_mtim.tv_sec) * MILLISECONDS_PER_SECOND +
            markerInfo.st_mtim.tv_nsec / NANOSECONDS_PER_MILLISECOND;
    } else if (errno != ENOENT) {
        MEDIA_ERR_LOG("stat rebuild marker failed, errno=%{public}d", errno);
        return false;
    }
    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(markerPath, errCode);
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, false, "get rebuild marker failed, rc=%{public}d", errCode);
    const int64_t oldRecordTime = prefs->GetLong(REBUILD_MARKER_TIME, 0);
    const int64_t now = MediaTimeUtils::UTCTimeMilliSeconds();
    const int64_t recordTime = std::max(now, std::max(oldRecordTime, oldModifiedTime) + 1);
    int32_t result = prefs->PutLong(REBUILD_MARKER_TIME, recordTime);
    CHECK_AND_RETURN_RET_LOG(result == NativePreferences::E_OK, false,
        "put rebuild marker failed, rc=%{public}d", result);
    result = prefs->FlushSync();
    CHECK_AND_RETURN_RET_LOG(result == NativePreferences::E_OK, false,
        "flush rebuild marker failed, rc=%{public}d", result);
    const timespec timestamp = {recordTime / MILLISECONDS_PER_SECOND,
        (recordTime % MILLISECONDS_PER_SECOND) * NANOSECONDS_PER_MILLISECOND};
    const timespec times[] = {timestamp, timestamp};
    CHECK_AND_RETURN_RET_LOG(utimensat(AT_FDCWD, markerPath.c_str(), times, 0) == 0, false,
        "update rebuild marker time failed, errno=%{public}d", errno);
    result = Acl::EnableAcl(markerPath, ACL_XATTR_ACCESS,
        ACL_PERM::Value::READ | ACL_PERM::Value::EXECUTE, MEDIA_DB_ACL_GROUP);
    CHECK_AND_RETURN_RET_LOG(result == 0, false, "set rebuild marker ACL failed, rc=%{public}d", result);
    MEDIA_INFO_LOG("rebuild marker updated, timeMs=%{public}" PRId64, recordTime);
    return true;
}

bool ReverseCloneRestoreMarker::DeleteRebuildMarkerIfExpired(const std::string &rdbDirectory,
    int64_t currentTimeMilliseconds)
{
    CHECK_AND_RETURN_RET(!rdbDirectory.empty(), false);
    std::lock_guard<std::mutex> lock(g_rebuildMarkerMutex);
    const std::string markerPath = rdbDirectory + "/" + REBUILD_MARKER_FILE;
    CHECK_AND_RETURN_RET(MediaPureFileUtils::IsFileExists(markerPath), false);
    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(markerPath, errCode);
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, false, "get rebuild marker failed, rc=%{public}d", errCode);
    const int64_t recordTime = prefs->GetLong(REBUILD_MARKER_TIME, 0);
    if (recordTime > 0 && (currentTimeMilliseconds < recordTime ||
        currentTimeMilliseconds - recordTime < REVERSE_CLONE_RESTORE_MARKER_TTL_MILLISECONDS)) {
        return false;
    }
#ifdef META_RECOVERY_SUPPORT
    CHECK_AND_RETURN_RET(!MediaLibraryMetaRecovery::GetInstance().IsForceRebuildBlockingTasks(), false);
#endif
    CHECK_AND_RETURN_RET(prefs->GetLong(REBUILD_MARKER_TIME, 0) == recordTime, false);
    errCode = NativePreferences::PreferencesHelper::DeletePreferences(markerPath);
    CHECK_AND_RETURN_RET_LOG(errCode == 0, false, "delete expired rebuild marker failed, rc=%{public}d",
        errCode);
    MEDIA_INFO_LOG("rebuild marker expired and deleted");
    return true;
}

bool ReverseCloneRestoreMarker::DeleteRebuildMarkerIfExpired(int64_t currentTimeMilliseconds)
{
    std::string rdbDirectory = "/data/storage/el2/database/rdb";
    auto context = AbilityRuntime::Context::GetApplicationContext();
    if (context != nullptr && !context->GetDatabaseDir().empty()) {
        std::string dir = context->GetDatabaseDir();
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        int32_t accountId = AccountScope::Get();
        if (accountId == INVALID_ACCOUNT_ID) {
            AccountManager::GetInstance().GetForegroundAccountId(accountId);
        }
        if (accountId != INVALID_ACCOUNT_ID) {
            dir += "/" + std::to_string(accountId);
        }
#endif
        rdbDirectory = dir + "/rdb";
    }
    return DeleteRebuildMarkerIfExpired(rdbDirectory, currentTimeMilliseconds);
}

bool ReverseCloneRestoreMarker::IsExpired(ReverseCloneMarkerType type, int64_t currentTimeMilliseconds)
{
    int64_t recordTime = 0;
    CHECK_AND_RETURN_RET(GetRecordTime(type, recordTime), false);
    return currentTimeMilliseconds - recordTime >= REVERSE_CLONE_RESTORE_MARKER_TTL_MILLISECONDS;
}

bool ReverseCloneRestoreMarker::DeleteIfExpired(ReverseCloneMarkerType type, int64_t currentTimeMilliseconds)
{
    std::string markerPath = GetMarkerPath(type);
    int64_t recordTime = 0;
    CHECK_AND_RETURN_RET_INFO_LOG(MediaPureFileUtils::IsFileExists(markerPath), false,
        "reverse clone restore marker does not exist, type=%{public}d", static_cast<int>(type));
    if (!GetRecordTime(type, recordTime)) {
        MEDIA_WARN_LOG("reverse clone restore marker is invalid, delete it, type=%{public}d", static_cast<int>(type));
        return Delete(type);
    }
    CHECK_AND_RETURN_RET(currentTimeMilliseconds - recordTime >= REVERSE_CLONE_RESTORE_MARKER_TTL_MILLISECONDS, false);

    int64_t latestRecordTime = 0;
    if (!GetRecordTime(type, latestRecordTime)) {
        MEDIA_WARN_LOG("reverse clone restore marker is invalid before delete, delete it, type=%{public}d",
            static_cast<int>(type));
        return Delete(type);
    }
    CHECK_AND_RETURN_RET_LOG(latestRecordTime == recordTime, false,
        "reverse clone restore marker changed, type=%{public}d, oldTimeMs=%{public}" PRId64
        ", latestTimeMs=%{public}" PRId64,
        static_cast<int>(type), recordTime, latestRecordTime);
    return Delete(type);
}
} // namespace Media
} // namespace OHOS
// LCOV_EXCL_STOP
