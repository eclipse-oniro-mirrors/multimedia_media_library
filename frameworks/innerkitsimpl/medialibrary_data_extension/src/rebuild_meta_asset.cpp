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
#define MLOG_TAG "MediaLibraryMetaRecovery"

#include "medialibrary_meta_recovery.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>
#include <type_traits>
#include <unistd.h>
#include <variant>

#include "acl.h"
#ifdef HAS_BATTERY_MANAGER_PART
#endif
#include "application_context.h"
#include "rdb_helper.h"
#include <fstream>
#include "dfx_utils.h"
#include "directory_ex.h"
#include "fdsan_fd.h"
#include "ipc_skeleton.h"
#include "media_asset_bucket_type.h"
#include "media_edit_utils.h"
#include "media_image_framework_utils.h"
#include "media_player_framework_utils.h"
#include "media_scanner_db.h"
#include "media_scanner_manager.h"
#include "global_scanner.h"
#include "media_unique_number_column.h"
#include "medialibrary_album_fusion_utils.h"
#include "medialibrary_db_const.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_tracer.h"
#include "metadata_extractor.h"
#include "mimetype_utils.h"
#include "moving_photo_file_utils.h"
#include "photo_file_utils.h"
#include "post_event_utils.h"
#include "permission_utils.h"
#include "rdb_sql_utils.h"
#include "result_set_utils.h"
#include "scanner_utils.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_utils.h"
#ifdef HAS_THERMAL_MANAGER_PART
#endif
#include "media_string_utils.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include <sstream>

#include "file_const.h"
#include "file_scan_utils.h"
#endif


#include "meta_backup_serializer.h"
#include "rebuild_meta_restorer.h"
#include "rebuild_staging_calibrator.h"
#include "rebuild_status_store.h"

#include "rebuild_original_metadata.h"
#include "rdb_table_strategy_manager.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

static void PutRecoveryNumericColumn(
    NativeRdb::ValuesBucket &values, const string &name, const json &value)
{
    if (value.is_number_integer()) {
        values.PutLong(name, value.get<int64_t>());
    } else if (value.is_number_float()) {
        const double val = value.get<double>();
        if (std::isfinite(val)) {
            values.PutDouble(name, val);
        }
    } else if (value.is_string()) {
        values.PutString(name, value.get_ref<const std::string &>());
    } else if (value.is_boolean()) {
        values.PutLong(name, value.get<bool>() ? 1 : 0);
    } else {
        MEDIA_WARN_LOG("Recovery numeric column %{public}s type mismatch, skip", name.c_str());
    }
}

static void RestoreRecoveryScalarColumn(NativeRdb::ValuesBucket &values,
    const RecoveryTableColumn &col, const json &value)
{
    switch (static_cast<ColumnAffinity>(col.affinity)) {
        case ColumnAffinity::INTEGER:
            if (value.is_number_integer()) {
                values.PutLong(col.name, value.get<int64_t>());
            } else if (value.is_boolean()) {
                values.PutLong(col.name, value.get<bool>() ? 1 : 0);
            } else {
                MEDIA_WARN_LOG("Recovery int column %{public}s type mismatch, skip", col.name.c_str());
            }
            break;
        case ColumnAffinity::REAL:
            if (value.is_number()) {
                const double val = value.get<double>();
                if (std::isfinite(val)) {
                    values.PutDouble(col.name, val);
                }
            } else {
                MEDIA_WARN_LOG("Recovery real column %{public}s type mismatch, skip", col.name.c_str());
            }
            break;
        case ColumnAffinity::TEXT:
            if (value.is_string()) {
                values.PutString(col.name, value.get_ref<const std::string &>());
            } else {
                MEDIA_WARN_LOG("Recovery text column %{public}s type mismatch, skip", col.name.c_str());
            }
            break;
        case ColumnAffinity::NUMERIC:
            PutRecoveryNumericColumn(values, col.name, value);
            break;
        default:
            MEDIA_WARN_LOG("Recovery skip unsupported column %{public}s", col.name.c_str());
            break;
    }
}

void PopulateValuesBucketFromJson(const json &j,
    const std::vector<RecoveryTableColumn> &schema,
    const std::unordered_set<std::string> &excludedColumns, NativeRdb::ValuesBucket &values)
{
    for (const auto &col : schema) {
        if (excludedColumns.count(col.name) > 0) {
            continue;
        }
        const auto it = j.find(col.name);
        if (it == j.end()) {
            continue;
        }
        if (it->is_null()) {
            if (!col.notNull) {
                values.PutNull(col.name);
            } else {
                MEDIA_WARN_LOG("Recovery column %{public}s is NOT NULL, skip null to use SQL default",
                    col.name.c_str());
            }
            continue;
        }
        RestoreRecoveryScalarColumn(values, col, *it);
    }
}

static int32_t ReadJsonInt32OrDefault(const json &j, const std::string &key, int32_t defaultVal = 0)
{
    const auto it = j.find(key);
    if (it != j.end() && it->is_number_integer()) {
        return static_cast<int32_t>(it->get<int64_t>());
    }
    return defaultVal;
}

static int64_t ReadJsonInt64OrDefault(const json &j, const std::string &key, int64_t defaultVal = 0)
{
    const auto it = j.find(key);
    if (it != j.end() && it->is_number_integer()) {
        return it->get<int64_t>();
    }
    return defaultVal;
}

std::string ReadJsonStringOrDefault(const json &j, const std::string &key)
{
    const auto it = j.find(key);
    if (it != j.end() && it->is_string()) {
        return it->get<std::string>();
    }
    return {};
}

bool HasRecoveryFieldMismatch(const json &jsonMetadata, const RecoveryValues &fields)
{
    for (const auto &[colName, varVal] : fields) {
        const bool isCheckedField = (colName == MediaColumn::MEDIA_SIZE ||
            colName == MediaColumn::MEDIA_DATE_MODIFIED ||
            colName == PhotoColumn::PHOTO_WIDTH ||
            colName == PhotoColumn::PHOTO_HEIGHT ||
            colName == MediaColumn::MEDIA_DURATION ||
            colName == PhotoColumn::PHOTO_ORIENTATION);
        if (!isCheckedField) {
            continue;
        }
        const auto it = jsonMetadata.find(colName);
        if (it == jsonMetadata.end() || it->is_null() || !it->is_number_integer()) {
            continue;
        }
        const int64_t metaVal = it->get<int64_t>();
        int64_t fileVal = 0;
        if (const auto *v32 = std::get_if<int32_t>(&varVal)) {
            fileVal = *v32;
        } else if (const auto *v64 = std::get_if<int64_t>(&varVal)) {
            fileVal = *v64;
        } else {
            continue;
        }
        if (colName == MediaColumn::MEDIA_DATE_MODIFIED) {
            if (std::llabs(metaVal - fileVal) > METADATA_MODIFIED_TOLERANCE_MS) {
                return true;
            }
        } else if (metaVal != fileVal) {
            return true;
        }
    }
    return false;
}

static int64_t GetRecoveryPolicyValue(const json &object, const string &key)
{
    const auto value = object.find(key);
    return value != object.end() && value->is_number_integer() ? value->get<int64_t>() : 0;
}

bool SkipRecoveryMeta(const json &asset)
{
    const auto cloudPosition = static_cast<int32_t>(PhotoPositionType::CLOUD);
    return GetRecoveryPolicyValue(asset, PhotoColumn::PHOTO_POSITION) == cloudPosition ||
        GetRecoveryPolicyValue(asset, MediaColumn::MEDIA_TIME_PENDING) != 0 ||
        GetRecoveryPolicyValue(asset, PhotoColumn::PHOTO_IS_SHARED) == static_cast<int32_t>(PhotoSharedType::SHARED);
}

#ifdef MEDIALIBRARY_LAKE_SUPPORT
static int32_t ResolveLakeRecoveryOriginal(const string &storagePath, string &originalPath,
    bool returnOnly = false)
{
    originalPath.clear();
    if (storagePath.empty() || (g_forceContext != nullptr && g_forceContext->skipLake)) {
        return E_SYSCALL;
    }
    const string prefix = LAKE_SCAN_DIR + "/";
    string realRoot;
    if (!PathToRealPath(LAKE_SCAN_DIR, realRoot)) {
        const int error = errno;
        MEDIA_ERR_LOG("Cannot resolve recovery lake root, errno=%{public}d", error);
        return E_HAS_FS_ERROR;
    }
    realRoot += "/";
    int32_t result = E_SYSCALL;
    for (const auto &path : GlobalScanner::GetLakeRecoveryPathForms(storagePath)) {
        if (path.compare(0, prefix.size(), prefix) != 0 || path.find('\0') != string::npos ||
            filesystem::path(path).lexically_normal() != path) {
            continue;
        }
        string realPath;
        if (returnOnly) {
            struct stat info {};
            if (lstat(path.c_str(), &info) != 0 && errno == ENOENT &&
                PathToRealPath(filesystem::path(path).parent_path().string(), realPath) &&
                (realPath + "/").compare(0, realRoot.size(), realRoot) == 0) {
                originalPath = path;
                return E_OK;
            }
            continue;
        }
        if (PathToRealPath(path, realPath)) {
            if (realPath.compare(0, realRoot.size(), realRoot) == 0) {
                originalPath = path;
                return E_OK;
            }
            continue;
        }
        const int error = errno;
        if (error == EACCES && g_forceContext != nullptr) {
            continue;
        }
        if (!IsRecoveryFileMissing(error)) {
            MEDIA_ERR_LOG("Cannot resolve recovery lake original, errno=%{public}d", error);
            result = E_HAS_FS_ERROR;
        }
    }
    return result;
}
#endif

std::optional<std::string> GetStringFromJson(const nlohmann::json &j, const std::string &key)
{
    if (j.contains(key) && j.at(key).is_string()) {
        std::string value = j.at(key);
        MEDIA_DEBUG_LOG("get string json ok, %{private}s: %{private}s", key.c_str(), value.c_str());
        return std::optional<std::string>(value);
    } else {
        MEDIA_ERR_LOG("get key: %{private}s failed", key.c_str());
        return std::nullopt;
    }
}

std::optional<int64_t> GetNumberFromJson(const nlohmann::json &j, const std::string &key)
{
    if (j.contains(key) && j.at(key).is_number_integer()) {
        int64_t value = j.at(key);
        MEDIA_DEBUG_LOG("get number json ok, %{private}s: %{private}" PRId64, key.c_str(), value);
        return std::optional<int64_t>(value);
    } else {
        MEDIA_ERR_LOG("get key: %{private}s failed", key.c_str());
        return std::nullopt;
    }
}

static std::optional<double> GetDoubleFromJson(const nlohmann::json &j, const std::string &key)
{
    if (j.contains(key) && j.at(key).is_number_float()) {
        double value = j[key].get<double>();
        MEDIA_DEBUG_LOG("get double json ok, %{private}s: %{private}f", key.c_str(), value);
        return std::optional<double>(value);
    } else {
        MEDIA_ERR_LOG("get key: %{private}s failed", key.c_str());
        return std::nullopt;
    }
}

bool MediaLibraryMetaRecovery::ReadJsonFile(const std::string &filePath, nlohmann::json &j)
{
    const string localPath = MediaStringUtils::StartsWith(filePath, ROOT_MEDIA_DIR) ?
        MediaPathUtils::ConvertCloudPathToLocalPath(filePath) : filePath;
    std::ifstream inFile(localPath);
    if (!inFile.is_open()) {
        MEDIA_ERR_LOG("open filePath: %{public}s failed", MediaPathUtils::DesensitizePath(filePath).c_str());
        return false;
    }
    std::string buffer = std::string((istreambuf_iterator<char>(inFile)), istreambuf_iterator<char>());
    j = json::parse(buffer, nullptr, false);
    inFile.close();
    return !j.is_discarded();
}

bool MediaLibraryMetaRecovery::GetMetadataFromJson(const nlohmann::json &j, FileAsset &fileAsset)
{
    std::unordered_set<string> presentColumns;
    return GetMetadataFromJson(j, fileAsset, presentColumns);
}

bool MediaLibraryMetaRecovery::GetMetadataFromJson(const nlohmann::json &j, FileAsset &fileAsset,
    std::unordered_set<std::string> &presentColumns)
{
    presentColumns.clear();
    std::unordered_map<std::string, ResultSetDataType> columnInfoMap = QueryRecoveryPhotosTableColumnInfo();
    if (columnInfoMap.empty()) {
        MEDIA_ERR_LOG("QueryRecoveryPhotosTableColumnInfo failed");
        return false;
    }
    bool ret = true;
    for (const auto &[name, type] : columnInfoMap) {
        if (type == TYPE_STRING) {
            optional<string> value = GetStringFromJson(j, name);
            if (value.has_value()) {
                fileAsset.SetMemberValue(name, value.value());
                presentColumns.insert(name);
            } else {
                ret = false;
            }
        } else if (type == TYPE_INT32) {
            optional<int64_t> value = GetNumberFromJson(j, name);
            if (value.has_value()) {
                fileAsset.SetMemberValue(name, (int32_t)value.value());
                presentColumns.insert(name);
            } else {
                ret = false;
            }
        } else if (type == TYPE_INT64) {
            optional<int64_t> value = GetNumberFromJson(j, name);
            if (value.has_value()) {
                fileAsset.SetMemberValue(name, (int64_t)value.value());
                presentColumns.insert(name);
            } else {
                ret = false;
            }
        } else if (type == TYPE_DOUBLE) {
            optional<double> value = GetDoubleFromJson(j, name);
            if (value.has_value()) {
                fileAsset.SetMemberValue(name, (double)value.value());
                presentColumns.insert(name);
            } else {
                ret = false;
            }
        } else {
            MEDIA_ERR_LOG("ReadFile: error %{public}d", type);
        }
    }
    return ret;
}

int32_t MediaLibraryMetaRecovery::ReadMetadataFromFile(const string &filePath, FileAsset &fileAsset)
{
    string path;
    string state;
    RecoveryValues fields;
    return ReadRecoveryMetaAsset(filePath, fileAsset, path, state, fields);
}

int32_t MediaLibraryMetaRecovery::ReadRecoveryMetaAsset(const string &filePath, FileAsset &fileAsset,
    string &originalPath, string &verifiedState, RecoveryValues &fields)
{
    std::unordered_set<string> presentColumns;
    return ReadRecoveryMetaAsset(filePath, fileAsset, originalPath, verifiedState, fields, presentColumns);
}

static int32_t StatRecoveryMetaAsset(const string &path, struct stat &info)
{
    if (lstat(path.c_str(), &info) != 0) {
        const int error = errno;
        MEDIA_ERR_LOG("ReadMetadataFromFile: stat syscall err %{public}d", error);
        return IsRecoveryFileMissing(error) ? E_SYSCALL : E_HAS_FS_ERROR;
    }
    return S_ISREG(info.st_mode) && info.st_size > 0 ? E_OK : E_INVALID_VALUES;
}

static string MediaPathFromMetaFile(const string &filePath)
{
    string mediaFilePath = filePath;
    size_t pos = mediaFilePath.find(META_RECOVERY_META_RELATIVE_PATH);
    if (pos != string::npos) {
        mediaFilePath.replace(pos, META_RECOVERY_META_RELATIVE_PATH.length(), META_RECOVERY_PHOTO_RELATIVE_PATH);
    }
    if (MediaStringUtils::EndsWith(mediaFilePath, META_RECOVERY_META_FILE_SUFFIX)) {
        mediaFilePath.erase(mediaFilePath.length() - META_RECOVERY_META_FILE_SUFFIX.length());
    }
    return mediaFilePath;
}

struct RecoveryOriginalHints {
    RecoveryMovingHints moving;
    int64_t editTime {0};
};

static int32_t ReadVerifiedMetaOriginal(const RecoveryOriginal &original, const struct stat &info,
    const RecoveryOriginalHints &hints, RecoveryValues &fields, string &stamp)
{
    stamp = RecoveryOriginalStamp(original);
    int64_t modified = 0;
    const int32_t rc = ReadVerifiedMediaValues(original, info, hints.moving, fields, modified);
    if (rc == E_OK) {
        ReadRecoveryAttachments(original.data, modified, hints.editTime, fields);
    }
    CHECK_AND_RETURN_RET_LOG(!stamp.empty() && RecoveryFileUnchanged(original.path, info) &&
        RecoveryOriginalStamp(original) == stamp, E_HAS_FS_ERROR,
        "Rebuild Meta original changed while being parsed, path=%{private}s", original.path.c_str());
    return rc;
}

int32_t MediaLibraryMetaRecovery::ReadRecoveryMetaAsset(const string &filePath, FileAsset &fileAsset,
    string &originalPath, string &verifiedState, RecoveryValues &fields,
    std::unordered_set<std::string> &presentColumns)
{
    json jsonMetadata;
    if (!ReadJsonFile(filePath, jsonMetadata) || !jsonMetadata.is_object()) {
        MEDIA_ERR_LOG("ReadJsonFile failed");
        return E_FILE_OPER_FAIL;
    }
    if (SkipRecoveryMeta(jsonMetadata)) {
        return E_INVALID_VALUES;
    }

    CHECK_AND_PRINT_LOG(GetMetadataFromJson(jsonMetadata, fileAsset, presentColumns),
        "GetMetadataFromJson not all right");

    const string mediaFilePath = MediaPathFromMetaFile(filePath);
    fileAsset.SetFilePath(mediaFilePath);
    presentColumns.insert(MediaColumn::MEDIA_FILE_PATH);

    struct stat statInfo {};
    const bool isLake = fileAsset.GetFileSourceType() == static_cast<int32_t>(FileSourceTypes::MEDIA_HO_LAKE);
    string localPath = MediaPathUtils::ConvertCloudPathToLocalPath(mediaFilePath);
    if (isLake) {
#ifdef MEDIALIBRARY_LAKE_SUPPORT
        const int32_t resolveResult = ResolveLakeRecoveryOriginal(fileAsset.GetStoragePath(), localPath);
        CHECK_AND_RETURN_RET(resolveResult == E_OK, resolveResult);
        fileAsset.SetStoragePath(localPath);
        presentColumns.insert(PhotoColumn::PHOTO_STORAGE_PATH);
#else
        if (stat(mediaFilePath.c_str(), &statInfo) == 0) {
            return E_OK;
        }
        const int error = errno;
        MEDIA_ERR_LOG("Cannot stat recovery lake original, errno=%{public}d", error);
        return IsRecoveryFileMissing(error) ? E_SYSCALL : E_HAS_FS_ERROR;
#endif
    }
    const int32_t statRc = StatRecoveryMetaAsset(localPath, statInfo);
    CHECK_AND_RETURN_RET(statRc == E_OK, statRc);

    const RecoveryOriginal original {localPath, mediaFilePath, isLake};
    const RecoveryOriginalHints hints {
        {fileAsset.GetPhotoSubType(), fileAsset.GetMovingPhotoEffectMode(), fileAsset.GetOriginalSubType(),
         fileAsset.GetDateTaken(), fileAsset.GetDetailTime()},
        fileAsset.GetPhotoEditTime()};
    const int32_t read = ReadVerifiedMetaOriginal(original, statInfo, hints, fields, verifiedState);
    CHECK_AND_RETURN_RET(read == E_OK, read);
    for (const auto &[name, value] : fields) {
        fileAsset.SetMemberValue(name, value);
    }
    originalPath = std::move(localPath);
    return E_OK;
}

struct RecoveryOriginalCandidate {
    string path;
    string lakeReturnPath;
    struct stat info {};
    bool exists {false};
};

static int32_t FindRecoveryOriginals(const string &mediaFilePath, [[maybe_unused]] const json &jsonMetadata,
    RecoveryOriginalCandidate &data, RecoveryOriginalCandidate &lake)
{
    data.path = MediaPathUtils::ConvertCloudPathToLocalPath(mediaFilePath);
    if (lstat(data.path.c_str(), &data.info) == 0) {
        data.exists = S_ISREG(data.info.st_mode) && data.info.st_size > 0;
    } else if (!IsRecoveryFileMissing(errno)) {
        MEDIA_ERR_LOG("ReadRecoveryMetaJson: lstat data.path failed, errno=%{public}d", errno);
        return E_HAS_FS_ERROR;
    }

#ifdef MEDIALIBRARY_LAKE_SUPPORT
    const string storagePath = ReadJsonStringOrDefault(jsonMetadata, PhotoColumn::PHOTO_STORAGE_PATH);
    if (!storagePath.empty()) {
        // After hiding or trashing a lake asset, only data identifies its original.
        if (g_forceContext != nullptr && ReadJsonInt64OrDefault(jsonMetadata,
            PhotoColumn::PHOTO_FILE_SOURCE_TYPE, -1) == static_cast<int32_t>(FileSourceTypes::MEDIA) &&
            (ReadJsonInt64OrDefault(jsonMetadata, MediaColumn::MEDIA_HIDDEN) == 1 ||
            ReadJsonInt64OrDefault(jsonMetadata, MediaColumn::MEDIA_DATE_TRASHED) > 0)) {
            return ResolveLakeRecoveryOriginal(storagePath, data.lakeReturnPath, true) == E_HAS_FS_ERROR ?
                E_HAS_FS_ERROR : E_OK;
        }
        const int32_t resolveResult = ResolveLakeRecoveryOriginal(storagePath, lake.path);
        if (resolveResult == E_HAS_FS_ERROR) {
            return E_HAS_FS_ERROR;
        }
        if (resolveResult == E_OK && !lake.path.empty()) {
            if (lstat(lake.path.c_str(), &lake.info) == 0) {
                lake.exists = S_ISREG(lake.info.st_mode) && lake.info.st_size > 0;
            } else if (!IsRecoveryFileMissing(errno)) {
                MEDIA_ERR_LOG("ReadRecoveryMetaJson: lstat lake.path failed, errno=%{public}d", errno);
                return E_HAS_FS_ERROR;
            }
        }
    }
#endif

    return E_OK;
}

static bool SelectLakeRecoveryOriginal(const RecoveryOriginalCandidate &data,
    const RecoveryOriginalCandidate &lake, const json &metadata)
{
    auto dataMetadata = make_unique<Metadata>();
    auto lakeMetadata = make_unique<Metadata>();
    const bool dataValid = ReadRecoveryFileMetadata(data.path, data.info, dataMetadata) == E_OK;
    const bool lakeValid = ReadRecoveryFileMetadata(lake.path, lake.info, lakeMetadata) == E_OK;
    const int64_t metaSize = ReadJsonInt64OrDefault(metadata, MediaColumn::MEDIA_SIZE);
    bool isLake = false;
    if (dataValid != lakeValid) {
        isLake = lakeValid;
    } else if (dataValid && lakeValid && metaSize > 0) {
        const bool dataSizeMatch = static_cast<int64_t>(data.info.st_size) == metaSize;
        const bool lakeSizeMatch = static_cast<int64_t>(lake.info.st_size) == metaSize;
        isLake = lakeSizeMatch && !dataSizeMatch;
    }
    MEDIA_INFO_LOG("[REBUILD] T10 choice dataValid=%{public}d lakeValid=%{public}d "
        "dataSize=%{public}lld lakeSize=%{public}lld metaSize=%{public}lld selected=%{public}s",
        dataValid, lakeValid, static_cast<long long>(data.info.st_size),
        static_cast<long long>(lake.info.st_size), static_cast<long long>(metaSize), isLake ? "lake" : "data");
    return isLake;
}

static int32_t ReadFormalMetaDocument(const string &path, json &metadata)
{
    const string localPath = MediaStringUtils::StartsWith(path, ROOT_MEDIA_DIR) ?
        MediaPathUtils::ConvertCloudPathToLocalPath(path) : path;
    ifstream input(localPath, ios::binary);
    if (!input.is_open()) {
        const int error = errno;
        return IsRecoveryFileMissing(error) ? E_FILE_OPER_FAIL : E_HAS_FS_ERROR;
    }
    constexpr size_t metaReadChunkSize = 8192;
    array<char, metaReadChunkSize> buffer;
    string bytes;
    do {
        input.read(buffer.data(), buffer.size());
        bytes.append(buffer.data(), input.gcount());
    } while (input);
    CHECK_AND_RETURN_RET(input.eof() && !input.bad(), E_HAS_FS_ERROR);
    metadata = json::parse(bytes, nullptr, false);
    return metadata.is_object() ? E_OK : E_FILE_OPER_FAIL;
}

int32_t MediaLibraryMetaRecovery::ReadRecoveryMetaJson(const string &filePath, json &jsonMetadata,
    string &mediaFilePath, string &excludedLakePath, RecoveryValues &fields)
{
    const int32_t read = g_forceContext != nullptr ? ReadFormalMetaDocument(filePath, jsonMetadata) :
        (ReadJsonFile(filePath, jsonMetadata) && jsonMetadata.is_object() ? E_OK : E_FILE_OPER_FAIL);
    CHECK_AND_RETURN_RET(read == E_OK, read);
    if (SkipRecoveryMeta(jsonMetadata)) {
        return E_INVALID_VALUES;
    }

    mediaFilePath = MediaPathFromMetaFile(filePath);
    jsonMetadata[MediaColumn::MEDIA_FILE_PATH] = mediaFilePath;

    // Dual-probe data.path + lake.path to converge T1-T15 lake/out-of-lake states cleanly.
    RecoveryOriginalCandidate data;
    RecoveryOriginalCandidate lake;
    const int32_t findRc = FindRecoveryOriginals(mediaFilePath, jsonMetadata, data, lake);
    CHECK_AND_RETURN_RET(findRc == E_OK, findRc);

    if (!data.exists && !lake.exists) {
        // T4/T9/T11: neither original exists; skip Meta without deleting the .meta JSON file.
        return E_SYSCALL;
    }

    // When both originals exist, prefer the valid one or the unique positive size match.
    const bool isLake = lake.exists && (!data.exists || SelectLakeRecoveryOriginal(data, lake, jsonMetadata));
    auto &chosen = isLake ? lake : data;
    jsonMetadata[PhotoColumn::PHOTO_FILE_SOURCE_TYPE] = static_cast<int32_t>(
        isLake ? FileSourceTypes::MEDIA_HO_LAKE : FileSourceTypes::MEDIA);
    jsonMetadata[PhotoColumn::PHOTO_STORAGE_PATH] = isLake ? chosen.path : data.lakeReturnPath;
    if (!isLake && lake.exists) { excludedLakePath = lake.path; }

    const RecoveryOriginal original {chosen.path, mediaFilePath, isLake};
    string stamp;
    const RecoveryOriginalHints hints {
        {ReadJsonInt32OrDefault(jsonMetadata, PhotoColumn::PHOTO_SUBTYPE, 0),
         ReadJsonInt32OrDefault(jsonMetadata, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 0),
         ReadJsonInt32OrDefault(jsonMetadata, PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, 0),
         ReadJsonInt64OrDefault(jsonMetadata, MediaColumn::MEDIA_DATE_TAKEN, 0),
         ReadJsonStringOrDefault(jsonMetadata, PhotoColumn::PHOTO_DETAIL_TIME)},
        ReadJsonInt64OrDefault(jsonMetadata, PhotoColumn::PHOTO_EDIT_TIME, 0)};
    return ReadVerifiedMetaOriginal(original, chosen.info, hints, fields, stamp);
}

int32_t MediaLibraryMetaRecovery::InsertMetadataJsonInDbRetry(const string &filePath, const json &jsonMetadata,
    const RecoveryValues &fields, const std::vector<RecoveryTableColumn> &photoSchema)
{
    int32_t retry_cnt = 0;
    do {
        if (InsertMetadataJsonInDb(filePath, jsonMetadata, fields, photoSchema) == E_OK) {
            break;
        }

        retry_cnt++;
        MEDIA_ERR_LOG("InsertMetadataJsonInDb failed, retry_cnt = %{public}d", retry_cnt);
        this_thread::sleep_for(chrono::milliseconds(META_RETRY_INTERVAL));
    } while (retry_cnt < META_RETRY_MAX_COUNTS);

    if (retry_cnt >= META_RETRY_MAX_COUNTS) {
        MEDIA_ERR_LOG("InsertMetadataJsonInDb finally failed, retry_cnt = %{public}d", retry_cnt);
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_DB_FAIL},
            {KEY_OPT_TYPE, OptType::CREATE}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::RECOVERY_ERR, map);
        return ERR_FAIL;
    }

    return E_OK;
}

static int32_t InsertStagingMetaPhoto(int64_t &fileId, NativeRdb::ValuesBucket &values)
{
    auto &stage = *g_forceContext->unitStore;
    TableStrategyConfig strategy = { .enableDefault = true, .enableAccountId = true };
    const int32_t rc = RdbTableStrategyManager::GetInstance().ExtendInsertValues(
        PhotoColumn::PHOTOS_TABLE, values, stage, strategy);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    // Preserve SQLite's row errors so the caller can distinguish them from transaction failures.
    return stage.Insert(fileId, PhotoColumn::PHOTOS_TABLE, values);
}

static void ApplyDefaultsForNullPhotoFields(const json &jsonMetadata, NativeRdb::ValuesBucket &valuesBucket)
{
    // Use the Photos column defaults for missing state, as in the original Meta recovery.
    static const string defaultOnNull[] = {
        PhotoColumn::PHOTO_CHECK_FLAG, PhotoColumn::PHOTO_CLEAN_FLAG, PhotoColumn::PHOTO_CLOUD_VERSION,
        MediaColumn::MEDIA_DATE_DELETED, MediaColumn::MEDIA_DATE_TRASHED, PhotoColumn::PHOTO_DEFERRED_PROC_TYPE,
        PhotoColumn::PHOTO_FIRST_VISIT_TIME, PhotoColumn::PHOTO_HAS_CLOUD_WATERMARK, MediaColumn::MEDIA_HIDDEN,
        PhotoColumn::PHOTO_HIDDEN_TIME, MediaColumn::MEDIA_IS_FAV, PhotoColumn::PHOTO_LAST_VISIT_TIME,
        MediaColumn::MEDIA_PARENT_ID,
    };
    for (const auto &name : defaultOnNull) {
        const auto it = jsonMetadata.find(name);
        if (it != jsonMetadata.end() && it->is_null()) {
            valuesBucket.Delete(name);
        }
    }
}

int32_t MediaLibraryMetaRecovery::InsertMetadataJsonInDb(const string &filePath, const json &jsonMetadata,
    const RecoveryValues &fields, const std::vector<RecoveryTableColumn> &photoSchema)
{
    MEDIA_DEBUG_LOG("InsertMetadataJsonInDb: photo filepath = %{public}s", DfxUtils::GetSafePath(filePath).c_str());
    if (g_forceContext == nullptr && MediaLibraryAssetOperations::CheckExist(filePath) == E_OK) {
        MEDIA_DEBUG_LOG("InsertMetadataJsonInDb: insert: photo is exist in db, ignore");
        return E_OK;
    }
    CHECK_AND_RETURN_RET_LOG(!photoSchema.empty(), E_ERR, "InsertMetadataJsonInDb: photoSchema is empty");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "GetRdbStore failed, return nullptr");

    NativeRdb::ValuesBucket valuesBucket;
    PopulateValuesBucketFromJson(jsonMetadata, photoSchema, EXCLUDED_COLUMNS, valuesBucket);
    if (g_forceContext != nullptr) {
        ApplyDefaultsForNullPhotoFields(jsonMetadata, valuesBucket);
    }
    valuesBucket.Put(MediaColumn::MEDIA_FILE_PATH, filePath);
    // Local-backed restored records start as LOCAL (1); cloud sync reconciles position later.
    valuesBucket.Put(PhotoColumn::PHOTO_POSITION, static_cast<int32_t>(PhotoPositionType::LOCAL));
    const bool fieldMismatch = HasRecoveryFieldMismatch(jsonMetadata, fields);
    for (const auto &field : fields) {
        visit([&](const auto &value) { valuesBucket.Put(field.first, value); }, field.second);
    }

    const OwnerAlbumIdUpdate ownerUpdate = ResolvePhotoOwnerAlbumId(valuesBucket);
    const MetadataFlags metaFlag = (ownerUpdate == OwnerAlbumIdUpdate::UNCHANGED && !fieldMismatch) ?
        MetadataFlags::TYPE_UPTODATE : MetadataFlags::TYPE_DIRTY;
    valuesBucket.Put(PhotoColumn::PHOTO_METADATA_FLAGS, static_cast<int>(metaFlag));

    int64_t outRowId = -1;
    const int32_t errCode = g_forceContext != nullptr ? InsertStagingMetaPhoto(outRowId, valuesBucket) :
        rdbStore->Insert(outRowId, PhotoColumn::PHOTOS_TABLE, valuesBucket);
    if (errCode != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Insert photo json failed, errCode = %{public}d", errCode);
        return errCode;
    }
    if (g_forceContext == nullptr) {
        if (fieldMismatch) {
            fieldMismatchCnt_.fetch_add(1);
        } else {
            consistentCnt_.fetch_add(1);
        }
    }

    MEDIA_DEBUG_LOG("InsertMetadataJsonInDb: photo insert done, rowId = %{public}" PRId64, outRowId);
    return E_OK;
}

} // namespace OHOS::Media
