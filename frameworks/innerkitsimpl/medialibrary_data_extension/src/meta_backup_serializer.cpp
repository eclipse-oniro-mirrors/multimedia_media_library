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

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

#include "cloud_sync_utils.h"
#include "dfx_utils.h"
#include "medialibrary_asset_operations.h"
#include "medialibrary_db_const.h"
#include "medialibrary_meta_recovery.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_tracer.h"
#include "medialibrary_unistore_manager.h"
#include "media_file_utils.h"
#include "media_asset_bucket_type.h"
#include "media_path_utils.h"
#include "media_pure_file_utils.h"
#include "photo_file_utils.h"
#include "parameters.h"
#include "medialibrary_async_worker.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#include "account_scope.h"
#endif
#ifdef HAS_BATTERY_MANAGER_PART
#include "battery_srv_client.h"
#endif
#ifdef HAS_THERMAL_MANAGER_PART
#include "thermal_mgr_client.h"
#endif

#include "meta_backup_serializer.h"
#include "rebuild_status_store.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

class WriteJsonAsyncTaskData : public AsyncTaskData {
public:
    WriteJsonAsyncTaskData() = default;
    ~WriteJsonAsyncTaskData() override = default;
    int32_t fileId;
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    int32_t accountId;
#endif
};

ColumnAffinity MediaLibraryMetaRecovery::ParseSqliteColumnAffinity(const std::string &declaredType)
{
    std::string upper;
    upper.reserve(declaredType.size());
    for (unsigned char ch : declaredType) {
        upper.push_back(static_cast<char>(std::toupper(ch)));
    }
    if (upper.find("INT") != std::string::npos) {
        return ColumnAffinity::INTEGER;
    }
    if (upper.find("CHAR") != std::string::npos || upper.find("CLOB") != std::string::npos ||
        upper.find("TEXT") != std::string::npos) {
        return ColumnAffinity::TEXT;
    }
    if (upper.empty() || upper.find("BLOB") != std::string::npos) {
        return ColumnAffinity::BLOB;
    }
    if (upper.find("REAL") != std::string::npos || upper.find("FLOA") != std::string::npos ||
        upper.find("DOUB") != std::string::npos) {
        return ColumnAffinity::REAL;
    }
    return ColumnAffinity::NUMERIC;
}

std::vector<RecoveryTableColumn> MediaLibraryMetaRecovery::QueryTableColumnSchema(const std::string &tableName)
{
    std::vector<RecoveryTableColumn> schema;
    if (tableName != PhotoColumn::PHOTOS_TABLE && tableName != PhotoAlbumColumns::TABLE) {
        MEDIA_ERR_LOG("Unsupported table schema query: %{public}s", tableName.c_str());
        return schema;
    }
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, schema, "QueryTableColumnSchema: rdbStore is nullptr");

    constexpr int32_t notNullColumn = 2;
    const std::string querySql = "SELECT name, type, \"notnull\" FROM pragma_table_info('" + tableName + "')";
    auto resultSet = rdbStore->QuerySql(querySql);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, schema, "QueryTableColumnSchema: resultSet is nullptr");

    int32_t rowCount = 0;
    CHECK_AND_RETURN_RET_LOG(resultSet->GetRowCount(rowCount) == NativeRdb::E_OK, std::vector<RecoveryTableColumn>(),
        "Cannot obtain schema row count");
    for (int32_t row = 0; row < rowCount; ++row) {
        std::string name;
        std::string declaredType;
        int32_t notNull = 0;
        if (resultSet->GoToRow(row) != NativeRdb::E_OK || resultSet->GetString(0, name) != NativeRdb::E_OK ||
            resultSet->GetString(1, declaredType) != NativeRdb::E_OK ||
            resultSet->GetInt(notNullColumn, notNull) != NativeRdb::E_OK || name.empty()) {
            MEDIA_ERR_LOG("Cannot read schema row %{public}d", row);
            return {};
        }
        schema.push_back({
            std::move(name),
            static_cast<uint8_t>(ParseSqliteColumnAffinity(declaredType)),
            notNull != 0,
        });
    }
    resultSet->Close();
    return schema;
}

static bool IsLegacyRequiredAlbumStringCol(const std::string &name)
{
    return name == PhotoAlbumColumns::ALBUM_NAME || name == PhotoAlbumColumns::ALBUM_BUNDLE_NAME ||
        name == PhotoAlbumColumns::ALBUM_LOCAL_LANGUAGE || name == PhotoAlbumColumns::ALBUM_LPATH;
}

static bool IsLegacyRequiredAlbumIntCol(const std::string &name)
{
    return name == PhotoAlbumColumns::ALBUM_ID || name == PhotoAlbumColumns::ALBUM_TYPE ||
        name == PhotoAlbumColumns::ALBUM_SUBTYPE || name == PhotoAlbumColumns::ALBUM_DATE_MODIFIED ||
        name == PhotoAlbumColumns::CONTAINS_HIDDEN || name == PhotoAlbumColumns::ALBUM_ORDER ||
        name == PhotoAlbumColumns::ALBUM_DATE_ADDED || name == PhotoAlbumColumns::ALBUM_IS_LOCAL ||
        name == PhotoAlbumColumns::ALBUM_PRIORITY || name == PhotoAlbumColumns::UPLOAD_STATUS;
}

std::vector<std::string> MediaLibraryMetaRecovery::SelectDynamicBackupColumns(
    const std::vector<RecoveryTableColumn> &schema)
{
    std::vector<std::string> cols;
    cols.reserve(schema.size());
    for (const auto &col : schema) {
        if (col.affinity == static_cast<uint8_t>(ColumnAffinity::BLOB)) {
            continue;
        }
        cols.emplace_back(col.name);
    }
    return cols;
}

static bool ReadBackupColumn(NativeRdb::ResultSet &rs, int32_t index, const std::string &name,
    bool compatAlbumNulls, json &item)
{
    NativeRdb::ValueObject value;
    if (rs.Get(index, value) != NativeRdb::E_OK) {
        return false;
    }
    switch (value.GetType()) {
        case NativeRdb::ValueObject::TYPE_INT:
            item[name] = static_cast<int64_t>(value);
            return true;
        case NativeRdb::ValueObject::TYPE_DOUBLE: {
            const double number = static_cast<double>(value);
            if (!std::isfinite(number)) { return false; }
            item[name] = number;
            return true;
        }
        case NativeRdb::ValueObject::TYPE_STRING:
            item[name] = static_cast<std::string>(value);
            return true;
        case NativeRdb::ValueObject::TYPE_NULL:
            if (compatAlbumNulls && IsLegacyRequiredAlbumStringCol(name)) {
                item[name] = "";
            } else if (compatAlbumNulls && IsLegacyRequiredAlbumIntCol(name)) {
                item[name] = 0;
            } else {
                item[name] = nullptr;
            }
            return true;
        default:
            return false;
    }
}

static std::optional<json> BuildBackupJsonFromResultSet(NativeRdb::ResultSet &rs,
    const std::vector<std::string> &columns, bool compatAlbumNulls)
{
    json item = json::object();
    for (size_t idx = 0; idx < columns.size(); ++idx) {
        if (!ReadBackupColumn(rs, static_cast<int32_t>(idx), columns[idx], compatAlbumNulls, item)) {
            MEDIA_ERR_LOG("Cannot back up metadata column %{public}s", columns[idx].c_str());
            return std::nullopt;
        }
    }
    return item;
}

int32_t MediaLibraryMetaRecovery::WritePhotoBackupJson(const json &photoJson)
{
    std::string metaPath;
    const auto &filePath = photoJson.at(MediaColumn::MEDIA_FILE_PATH);
    if (!filePath.is_string()) {
        return E_INVALID_PATH;
    }
    const int32_t rc = PhotoFileUtils::GetMetaPathFromOrignalPath(filePath.get_ref<const std::string &>(), metaPath);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    CHECK_AND_RETURN_RET(WriteJsonFile(metaPath, photoJson), E_FILE_OPER_FAIL);
    return UpdateMetadataFlagInDb(PhotoColumn::PHOTOS_TABLE, MediaColumn::MEDIA_ID,
        photoJson.at(MediaColumn::MEDIA_ID).get<int32_t>(), MetadataFlags::TYPE_UPTODATE);
}

int32_t MediaLibraryMetaRecovery::WriteSingleMetaDataByRowId(int32_t rowId)
{
    const auto cols = SelectDynamicBackupColumns(QueryTableColumnSchema(PhotoColumn::PHOTOS_TABLE));
    CHECK_AND_RETURN_RET_LOG(!cols.empty(), E_HAS_DB_ERROR, "No backup photo columns");
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, rowId);
    predicates.NotEqualTo(PhotoColumn::PHOTO_FILE_SOURCE_TYPE,
        to_string(static_cast<int32_t>(FileSourceTypes::TEMP_FILE_MANAGER)));
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, cols);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK, E_ERR,
        "Cannot read photo metadata row %{public}d", rowId);
    auto photo = BuildBackupJsonFromResultSet(*resultSet, cols, false);
    resultSet->Close();
    return photo ? WritePhotoBackupJson(*photo) : E_HAS_DB_ERROR;
}

int32_t MediaLibraryMetaRecovery::WriteSingleMetaDataById(int32_t rowId)
{
    if (IsForceRebuildBlockingTasks()) {
        return E_OK;
    }
    MediaLibraryTracer tracer;
    tracer.Start("WriteSingleMetaDataById");
    int ret = E_OK;

    shared_ptr<MediaLibraryAsyncWorker> asyncWorker = MediaLibraryAsyncWorker::GetInstance();
    if (asyncWorker == nullptr) {
        MEDIA_ERR_LOG("Can not get asyncWorker");
        return E_ERR;
    }
    WriteJsonAsyncTaskData* taskData = new (std::nothrow) WriteJsonAsyncTaskData();
    if (taskData == nullptr) {
        MEDIA_ERR_LOG("Failed to new taskData");
        return E_ERR;
    }
    taskData->fileId = rowId;
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    taskData->accountId = ResolveRecoveryAccountId();
#endif
    auto backup = [](AsyncTaskData *data) {
        auto *task = static_cast<WriteJsonAsyncTaskData *>(data);
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
        const AccountScope scope(task->accountId);
#endif
        auto &recovery = MediaLibraryMetaRecovery::GetInstance();
        if (recovery.IsForceRebuildBlockingTasks()) {
            return;
        }
        const int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
        const int32_t rc = recovery.WriteSingleMetaDataByRowId(task->fileId);
        if (rc == E_OK) {
            ++recovery.backupSuccCnt_;
        }
        recovery.backupCostTime_ += MediaFileUtils::UTCTimeMilliSeconds() - start;
    };
    shared_ptr<MediaLibraryAsyncTask> jsonAsyncTask = make_shared<MediaLibraryAsyncTask>(backup, taskData);
    if (jsonAsyncTask != nullptr) {
        asyncWorker->AddTask(jsonAsyncTask, true);
    } else {
        MEDIA_ERR_LOG("Start WriteSingleMetaDataAsync failed");
    }
    return ret;
}

int32_t MediaLibraryMetaRecovery::WriteSingleMetaData(const FileAsset &asset, int64_t backupStart)
{
    auto ret = WriteSingleMetaData(asset);
    if (ret == E_OK) {
        backupSuccCnt_++;
    }
    backupCostTime_ += MediaFileUtils::UTCTimeMilliSeconds() - backupStart;
    return ret;
}

int32_t MediaLibraryMetaRecovery::WriteSingleMetaData(const FileAsset &asset)
{
    string metaFilePath;
    int32_t ret = E_OK;
    MediaLibraryTracer tracer;
    tracer.Start("WriteSingleMetaData");
    ret = PhotoFileUtils::GetMetaPathFromOrignalPath(asset.GetPath(), metaFilePath);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("invalid photo path, path = %{public}s", DfxUtils::GetSafePath(asset.GetPath()).c_str());
        return ret;
    }

    // Create direcotry
    const string metaParentPath = MediaPathUtils::GetParentPath(metaFilePath);
    if (!MediaPureFileUtils::CreateDirectory(metaParentPath)) {
        MEDIA_ERR_LOG("photo: CreateDirectory failed, filePath = %{public}s",
            DfxUtils::GetSafePath(metaParentPath).c_str());
        return E_HAS_FS_ERROR;
    }

    // Create metadata file
    ret = WriteMetadataToFile(metaFilePath, asset);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("photo: WriteMetadataToFile failed, filePath = %{public}s",
            DfxUtils::GetSafePath(metaFilePath).c_str());
        return ret;
    }

    // Up to date
    ret = UpdateMetadataFlagInDb(PhotoColumn::PHOTOS_TABLE, MediaColumn::MEDIA_ID, asset.GetId(),
        MetadataFlags::TYPE_UPTODATE);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("photo: Up to date failed, filePath = %{public}s", DfxUtils::GetSafePath(metaFilePath).c_str());
        return ret;
    }

    return ret;
}

void MediaLibraryMetaRecovery::DoBackupMetadata()
{
    if (recoveryState_.load() == MediaLibraryMetaRecoveryState::STATE_RECOVERING || HasPendingForceRebuild()) {
        return;
    }
    int32_t temp = 0;
    int32_t tempLevel = 0;
    int32_t batteryCapacity = 0;

#ifdef HAS_THERMAL_MANAGER_PART
    auto& thermalMgrClient = PowerMgr::ThermalMgrClient::GetInstance();
    temp = static_cast<int32_t>(thermalMgrClient.GetThermalSensorTemp(PowerMgr::SensorType::SHELL));
    tempLevel = static_cast<int32_t>(thermalMgrClient.GetThermalLevel());
#endif
#ifdef HAS_BATTERY_MANAGER_PART
    batteryCapacity = PowerMgr::BatterySrvClient::GetInstance().GetCapacity();
#endif
    MEDIA_INFO_LOG("Start backing up, batteryCap = %{public}d, temp = %{public}d(%{public}d)",
        batteryCapacity, temp, tempLevel);

    // Backing up photo albums
    AlbumBackup();

    // Backing up photos
    PhotoBackupBatch();
}

void MediaLibraryMetaRecovery::AlbumBackup()
{
    const auto columns = SelectDynamicBackupColumns(QueryTableColumnSchema(PhotoAlbumColumns::TABLE));
    CHECK_AND_RETURN_LOG(!columns.empty(), "No backup album columns");
    NativeRdb::RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    auto rows = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_LOG(rows != nullptr, "Cannot query albums for backup");
    int32_t rowCount = 0;
    CHECK_AND_RETURN_LOG(rows->GetRowCount(rowCount) == E_OK, "Cannot count albums for backup");
    if (rowCount == 0) {
        return;
    }
    json albums = json::array();
    for (int32_t row = 0; row < rowCount; ++row) {
        CHECK_AND_RETURN_LOG(rows->GoToRow(row) == E_OK, "Cannot read album row %{public}d", row);
        auto album = BuildBackupJsonFromResultSet(*rows, columns, true);
        CHECK_AND_RETURN(album.has_value());
        albums.push_back(std::move(*album));
    }
    rows->Close();
    const string albumPath = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES) +
        ".meta/album.json";
    CHECK_AND_RETURN_LOG(WriteJsonFile(albumPath, albums), "Cannot write album metadata backup");
    for (const auto &album : albums) {
        const int32_t albumId = album.at(PhotoAlbumColumns::ALBUM_ID).get<int32_t>();
        const int32_t rc = UpdateMetadataFlagInDb(PhotoAlbumColumns::TABLE, PhotoAlbumColumns::ALBUM_ID, albumId,
            MetadataFlags::TYPE_UPTODATE);
        CHECK_AND_PRINT_LOG(rc == E_OK, "Cannot mark album %{public}d backed up, rc=%{public}d", albumId, rc);
    }
}

static std::shared_ptr<NativeRdb::ResultSet> QueryPhotoBackupBatch(const vector<string> &columns,
    int32_t lastFileId)
{
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.BeginWrap()->EqualTo(PhotoColumn::PHOTO_METADATA_FLAGS, static_cast<int>(MetadataFlags::TYPE_NEW))
        ->Or()->EqualTo(PhotoColumn::PHOTO_METADATA_FLAGS, static_cast<int>(MetadataFlags::TYPE_DIRTY))
        ->Or()->IsNull(PhotoColumn::PHOTO_METADATA_FLAGS)->EndWrap();
    predicates.And()->BeginWrap()->EqualTo(PhotoColumn::PHOTO_POSITION, "1")->Or()
        ->EqualTo(PhotoColumn::PHOTO_POSITION, "3")->EndWrap();
    predicates.And()->GreaterThan(MediaColumn::MEDIA_ID, lastFileId);
    predicates.OrderByAsc(MediaColumn::MEDIA_ID)->Limit(0, QUERY_BATCH_SIZE);
    return MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
}

void MediaLibraryMetaRecovery::PhotoBackupBatch()
{
    const auto columns = SelectDynamicBackupColumns(QueryTableColumnSchema(PhotoColumn::PHOTOS_TABLE));
    CHECK_AND_RETURN_LOG(!columns.empty(), "No backup photo columns");
    int32_t lastFileId = 0;
    int32_t processed = 0;
    int32_t saved = 0;
    while (recoveryState_.load() == MediaLibraryMetaRecoveryState::STATE_BACKING_UP) {
        auto rows = QueryPhotoBackupBatch(columns, lastFileId);
        CHECK_AND_BREAK_ERR_LOG(rows != nullptr, "Cannot query photo backup batch");
        int32_t rowCount = 0;
        int32_t fileIdIndex = -1;
        if (rows->GetRowCount(rowCount) != E_OK || rows->GetColumnIndex(MediaColumn::MEDIA_ID, fileIdIndex) != E_OK) {
            MEDIA_ERR_LOG("Cannot read photo backup batch metadata");
            break;
        }
        std::vector<json> photos;
        photos.reserve(rowCount);
        for (int32_t row = 0; row < rowCount; ++row) {
            if (recoveryState_.load() != MediaLibraryMetaRecoveryState::STATE_BACKING_UP) {
                break;
            }
            if (rows->GoToRow(row) != E_OK || rows->GetInt(fileIdIndex, lastFileId) != E_OK) {
                MEDIA_ERR_LOG("Cannot read photo backup row %{public}d", row);
                return;
            }
            ++processed;
            if (auto photo = BuildBackupJsonFromResultSet(*rows, columns, false)) {
                photos.push_back(std::move(*photo));
            }
        }
        rows->Close();
        for (const auto &photo : photos) {
            if (recoveryState_.load() != MediaLibraryMetaRecoveryState::STATE_BACKING_UP) {
                break;
            }
            const int32_t rc = WritePhotoBackupJson(photo);
            if (rc == E_OK) {
                ++saved;
            } else {
                MEDIA_WARN_LOG("Cannot persist photo backup, fileId=%{public}s rc=%{public}d",
                    photo.at(MediaColumn::MEDIA_ID).dump().c_str(), rc);
            }
        }
        CHECK_AND_BREAK(rowCount >= QUERY_BATCH_SIZE);
    }
    backupSuccCnt_ += saved;
    MEDIA_INFO_LOG("Photo backup end, count=%{public}d/%{public}d", saved, processed);
}

bool MediaLibraryMetaRecovery::WriteJsonFile(const std::string &filePath, const nlohmann::json &j)
{
    const string parentDir = MediaPathUtils::GetParentPath(filePath);
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(parentDir), false,
        "Cannot create metadata directory, path=%{private}s", parentDir.c_str());
    const string data = j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
    static atomic<uint64_t> sequence {0};
    const string tempPath = filePath + ".tmp." + to_string(getpid()) + "." +
        to_string(sequence.fetch_add(1, memory_order_relaxed));
    const int fd = open(tempPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0640);
    CHECK_AND_RETURN_RET_LOG(fd >= 0, false, "Cannot open metadata temporary file, errno=%{public}d", errno);
    size_t offset = 0;
    while (offset < data.size()) {
        const ssize_t written = write(fd, data.data() + offset, data.size() - offset);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            break;
        }
        offset += static_cast<size_t>(written);
    }
    const bool syncAlbum = filesystem::path(filePath).filename() == "album.json";
    const bool complete = offset == data.size() && (!syncAlbum || fsync(fd) == 0);
    const int closeRc = close(fd);
    if (!complete || closeRc != 0 || rename(tempPath.c_str(), filePath.c_str()) != 0) {
        const int error = errno;
        (void)unlink(tempPath.c_str());
        MEDIA_ERR_LOG("Cannot replace metadata file, errno=%{public}d bytes=%{public}zu", error, offset);
        return false;
    }
    return !syncAlbum || SyncRecoveryDirectory(parentDir);
}

int32_t MediaLibraryMetaRecovery::WriteMetadataToFile(const string &filePath, const FileAsset &fileAsset)
{
    MediaLibraryTracer WriteMeta;
    WriteMeta.Start("WriteMetadataToFile");
    json jsonMetadata;
    AddMetadataToJson(jsonMetadata, fileAsset);
    CHECK_AND_RETURN_RET(jsonMetadata.is_object(), E_HAS_DB_ERROR);
    if (!WriteJsonFile(filePath, jsonMetadata)) {
        MEDIA_ERR_LOG("WriteJsonFile failed");
        return E_FILE_OPER_FAIL;
    }
    return E_OK;
}

void MediaLibraryMetaRecovery::AddMetadataToJson(nlohmann::json &j, const FileAsset &fileAsset)
{
    std::unordered_map<std::string, ResultSetDataType> columnInfoMap = QueryRecoveryPhotosTableColumnInfo();
    if (columnInfoMap.empty()) {
        MEDIA_ERR_LOG("QueryRecoveryPhotosTableColumnInfo failed");
        return;
    }

    for (const auto &[key, type] : columnInfoMap) {
        if (type == TYPE_STRING) {
            string value = fileAsset.GetStrMember(key);
            MEDIA_DEBUG_LOG("Writejson string: %{private}s: %{private}s", key.c_str(), value.c_str());
            j[key] = json::string_t(value);
        } else if (type == TYPE_INT32) {
            int32_t value = fileAsset.GetInt32Member(key);
            MEDIA_DEBUG_LOG("Writejson int32_t: %{private}s: %{public}d", key.c_str(), value);
            j[key] = json::number_integer_t(value);
        } else if (type == TYPE_INT64) {
            int64_t value = fileAsset.GetInt64Member(key);
            MEDIA_DEBUG_LOG("Writejson int64_t: %{private}s: %{public}" PRId64, key.c_str(), value);
            j[key] = json::number_integer_t(value);
        } else if (type == TYPE_DOUBLE) {
            double value = fileAsset.GetDoubleMember(key);
            MEDIA_DEBUG_LOG("Writejson double: %{private}s: %{public}f", key.c_str(), value);
            j[key] = json::number_float_t(value);
        } else {
            MEDIA_ERR_LOG("WriteFile: error type: %{public}d", type);
        }
    }
}

void MediaLibraryMetaRecovery::AddPhotoAlbumToJson(nlohmann::json &j, const PhotoAlbum &photoAlbum)
{
    j = json {
        {PhotoAlbumColumns::ALBUM_ID, json::number_integer_t(photoAlbum.GetAlbumId())},
        {PhotoAlbumColumns::ALBUM_TYPE, json::number_integer_t(photoAlbum.GetPhotoAlbumType())},
        {PhotoAlbumColumns::ALBUM_SUBTYPE, json::number_integer_t(photoAlbum.GetPhotoAlbumSubType())},
        {PhotoAlbumColumns::ALBUM_NAME, json::string_t(photoAlbum.GetAlbumName())},
        {PhotoAlbumColumns::ALBUM_DATE_MODIFIED, json::number_integer_t(photoAlbum.GetDateModified())},
        {PhotoAlbumColumns::CONTAINS_HIDDEN, json::number_integer_t(photoAlbum.GetContainsHidden())},
        {PhotoAlbumColumns::ALBUM_ORDER, json::number_integer_t(photoAlbum.GetOrder())},
        {PhotoAlbumColumns::ALBUM_BUNDLE_NAME, json::string_t(photoAlbum.GetBundleName())},
        {PhotoAlbumColumns::ALBUM_LOCAL_LANGUAGE, json::string_t(photoAlbum.GetLocalLanguage())},
        {PhotoAlbumColumns::ALBUM_DATE_ADDED, json::number_integer_t(photoAlbum.GetDateAdded())},
        {PhotoAlbumColumns::ALBUM_IS_LOCAL, json::number_integer_t(photoAlbum.GetIsLocal())},
        {PhotoAlbumColumns::ALBUM_LPATH, json::string_t(photoAlbum.GetLPath())},
        {PhotoAlbumColumns::ALBUM_PRIORITY, json::number_integer_t(photoAlbum.GetPriority())},
        {PhotoAlbumColumns::UPLOAD_STATUS, json::number_integer_t(photoAlbum.GetUploadStatus())}
    };
}

int32_t MediaLibraryMetaRecovery::WritePhotoAlbumToFile(const string &filePath,
                                                        const vector<shared_ptr<PhotoAlbum>> &vecPhotoAlbum)
{
    MEDIA_DEBUG_LOG("WritePhotoAlbumToFile start\n");

    const string parentDir = MediaPathUtils::GetParentPath(filePath);
    if (!MediaPureFileUtils::CreateDirectory(parentDir)) {
        MEDIA_ERR_LOG("CreateDirectory failed, dir = %{public}s", DfxUtils::GetSafePath(parentDir).c_str());
        return E_HAS_FS_ERROR;
    }

    json jsonArray = json::array();
    for (auto &album : vecPhotoAlbum) {
        if (album == nullptr) {
            MEDIA_ERR_LOG("album == nullptr");
            continue;
        }

        json jsonPhotoAlbumItem;
        OHOS::Media::PhotoAlbum &photoAlbumRef = *album.get();
        AddPhotoAlbumToJson(jsonPhotoAlbumItem, photoAlbumRef);

        jsonArray.push_back(jsonPhotoAlbumItem);
    }

    if (!WriteJsonFile(filePath, jsonArray)) {
        MEDIA_ERR_LOG("WriteJsonFile failed");
        return E_FILE_OPER_FAIL;
    }

    MEDIA_DEBUG_LOG("WritePhotoAlbumToFile end\n");
    return E_OK;
}

int32_t MediaLibraryMetaRecovery::UpdateMetadataFlagInDb(const std::string &tableName, const std::string &fieldName,
    const int32_t fieldId, const MetadataFlags &flag)
{
    MediaLibraryTracer UpdateMeta;
    UpdateMeta.Start("UpdateMetadataFlagInDb");
    int32_t errCode = E_OK;

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (!rdbStore) {
        MEDIA_ERR_LOG("GetRdbStore failed");
        return E_HAS_DB_ERROR;
    }

    NativeRdb::RdbPredicates predicates(tableName);
    predicates.EqualTo(fieldName, fieldId);

    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_METADATA_FLAGS, static_cast<int>(flag));

    int32_t changedRows = -1;
    errCode = rdbStore->Update(changedRows, values, predicates);
    if (errCode != E_OK) {
        MEDIA_ERR_LOG("Database update failed, err = %{public}d", errCode);
        return E_HAS_DB_ERROR;
    }
    return E_OK;
}

ResultSetDataType MediaLibraryMetaRecovery::GetDataType(const std::string &name)
{
    auto it = GetFileAssetMemberMap().find(name);
    if (it == GetFileAssetMemberMap().end()) {
        MEDIA_ERR_LOG("FILEASSET_MEMBER_MAP not find name: %{public}s", name.c_str());
        return TYPE_NULL;
    }

    switch (it->second) {
        case MEMBER_TYPE_INT32: {
            return TYPE_INT32;
            break;
        }
        case MEMBER_TYPE_INT64: {
            return TYPE_INT64;
            break;
        }
        case MEMBER_TYPE_STRING: {
            return TYPE_STRING;
            break;
        }
        case MEMBER_TYPE_DOUBLE: {
            return TYPE_DOUBLE;
            break;
        }
        default: {
            return TYPE_NULL;
            break;
        }
    }
}

std::unordered_map<std::string, ResultSetDataType> MediaLibraryMetaRecovery::QueryRecoveryPhotosTableColumnInfo()
{
    MEDIA_DEBUG_LOG("QueryRecoveryPhotosTableColumnInfo");
    std::unordered_map<std::string, ResultSetDataType> columnInfoMap;
    std::vector<std::string> columnInfo = MediaLibraryAssetOperations::QueryPhotosTableColumnInfo();
    if (columnInfo.empty()) {
        MEDIA_ERR_LOG("QueryPhotosTableColumnInfo failed");
        return columnInfoMap;
    }

    for (const std::string &name : columnInfo) {
        if (EXCLUDED_COLUMNS.count(name) > 0) {
            continue;
        }
        ResultSetDataType type = GetDataType(name);
        columnInfoMap.emplace(name, type);
        MEDIA_DEBUG_LOG("photos table name: %{public}s, type: %{public}d", name.c_str(), type);
    }

    MEDIA_DEBUG_LOG("QueryRecoveryPhotosTableColumnInfo ok, size: %{public}zu", columnInfoMap.size());
    return columnInfoMap;
}

int32_t MediaLibraryMetaRecovery::ResetAllMetaDirty()
{
    const std::string RESET_ALL_META_DIRTY_SQL =
        " UPDATE " + PhotoColumn::PHOTOS_TABLE + " SET " + PhotoColumn::PHOTO_METADATA_FLAGS +
        " = 0 WHERE " + PhotoColumn::PHOTO_METADATA_FLAGS + " = 2;";

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        return E_HAS_DB_ERROR;
    }

    int32_t err = rdbStore->ExecuteSql(RESET_ALL_META_DIRTY_SQL);
    if (err != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Fatal error! Failed to exec: %{public}s", RESET_ALL_META_DIRTY_SQL.c_str());
    }
    return err;
}
} // namespace OHOS::Media
