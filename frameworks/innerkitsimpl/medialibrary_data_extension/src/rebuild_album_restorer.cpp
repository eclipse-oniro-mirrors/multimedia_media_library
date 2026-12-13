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

#include <array>
#include <cerrno>
#include <cinttypes>
#include <fstream>
#include <limits>
#include <map>
#include <tuple>

#include "global_scanner.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_path_utils.h"
#include "medialibrary_errno.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_rdb_transaction.h"
#include "medialibrary_unistore_manager.h"
#include "photo_album.h"
#include "photo_album_column.h"
#include "rebuild_meta_restorer.h"
#include "rdb_errno.h"

namespace OHOS::Media {

using namespace std;
using json = nlohmann::json;

static bool GetPhotoAlbumFromJsonPart1(const nlohmann::json &j, PhotoAlbum &photoAlbum)
{
    const auto bundleName = GetStringFromJson(j, PhotoAlbumColumns::ALBUM_BUNDLE_NAME);
    const auto localLanguage = GetStringFromJson(j, PhotoAlbumColumns::ALBUM_LOCAL_LANGUAGE);
    const auto dateAdded = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_DATE_ADDED);
    const auto isLocal = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_IS_LOCAL);
    const auto lPath = GetStringFromJson(j, PhotoAlbumColumns::ALBUM_LPATH);
    const auto priority = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_PRIORITY);
    const auto uploadStatus = GetNumberFromJson(j, PhotoAlbumColumns::UPLOAD_STATUS);
    if (bundleName) {
        photoAlbum.SetBundleName(*bundleName);
    }
    if (localLanguage) {
        photoAlbum.SetLocalLanguage(*localLanguage);
    }
    if (dateAdded) {
        photoAlbum.SetDateAdded(*dateAdded);
    }
    if (isLocal) {
        photoAlbum.SetIsLocal(static_cast<int32_t>(*isLocal));
    }
    if (lPath) {
        photoAlbum.SetLPath(*lPath);
    }
    if (priority) {
        photoAlbum.SetPriority(static_cast<int32_t>(*priority));
    }
    if (uploadStatus) {
        photoAlbum.SetUploadStatus(static_cast<int32_t>(*uploadStatus));
    }
    return bundleName && localLanguage && dateAdded && isLocal && lPath && priority && uploadStatus;
}

static string NormalizeRecoveryLpath(string path)
{
    for (char &c : path) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
    }
    return path;
}

struct RecoveryAlbumKey {
    int32_t type;
    int32_t subtype;
    string lpath;
    string name;
};

static optional<RecoveryAlbumKey> ParseRecoveryAlbumKey(const json &item)
{
    const auto type = GetNumberFromJson(item, PhotoAlbumColumns::ALBUM_TYPE);
    const auto subtype = GetNumberFromJson(item, PhotoAlbumColumns::ALBUM_SUBTYPE);
    if (!type || !subtype || *type < 0 || *type > std::numeric_limits<int32_t>::max() ||
        *subtype < 0 || *subtype > std::numeric_limits<int32_t>::max()) {
        return nullopt;
    }
    const string lpath = ReadJsonStringOrDefault(item, PhotoAlbumColumns::ALBUM_LPATH);
    if (*type == PhotoAlbumType::SHARE || *subtype == PhotoAlbumSubType::SHARE_GENERIC ||
        (*subtype != PhotoAlbumSubType::USER_GENERIC && lpath.empty())) {
        return nullopt;
    }
    return RecoveryAlbumKey{static_cast<int32_t>(*type), static_cast<int32_t>(*subtype), lpath,
        ReadJsonStringOrDefault(item, PhotoAlbumColumns::ALBUM_NAME)};
}

static int32_t ReadRecoveryAlbumArray(const string &path, json &albums)
{
    const string local = MediaPathUtils::ConvertCloudPathToLocalPath(path);
    std::ifstream input(local);
    if (!input.is_open()) {
        const int error = errno;
        MEDIA_WARN_LOG("Album backup unavailable, errno=%{public}d", error);
        return error == ENOENT || error == ENOTDIR ? E_OK : E_HAS_FS_ERROR;
    }
    string contents;
    constexpr size_t readBufferSize = 4096;
    std::array<char, readBufferSize> data {};
    do {
        input.read(data.data(), data.size());
        contents.append(data.data(), static_cast<size_t>(input.gcount()));
    } while (input);
    CHECK_AND_RETURN_RET(input.eof() && !input.bad(), E_HAS_FS_ERROR);
    albums = json::parse(contents, nullptr, false);
    if (!albums.is_array()) {
        MEDIA_WARN_LOG("Invalid album backup; original-file recovery will supply albums");
        albums = json::array();
    }
    return E_OK;
}

enum AlbumColumnIndex {
    RECOVERY_ALBUM_ID,
    RECOVERY_ALBUM_LPATH,
    RECOVERY_ALBUM_TYPE,
    RECOVERY_ALBUM_SUBTYPE,
    RECOVERY_ALBUM_NAME,
};

static int32_t ReadOptionalAlbumString(NativeRdb::ResultSet &rows, int32_t index, string &value)
{
    bool isNull = false;
    const int32_t rc = rows.IsColumnNull(index, isNull);
    return rc == E_OK && !isNull ? rows.GetString(index, value) : rc;
}

static int32_t ReadStagingAlbumKey(NativeRdb::ResultSet &rows, int32_t &id, RecoveryAlbumKey &key)
{
    int32_t rc = rows.GetInt(RECOVERY_ALBUM_ID, id);
    if (rc == E_OK) {
        rc = rows.GetInt(RECOVERY_ALBUM_TYPE, key.type);
    }
    if (rc == E_OK) {
        rc = rows.GetInt(RECOVERY_ALBUM_SUBTYPE, key.subtype);
    }
    if (rc == E_OK) {
        rc = ReadOptionalAlbumString(rows, RECOVERY_ALBUM_LPATH, key.lpath);
    }
    if (rc == E_OK) {
        rc = ReadOptionalAlbumString(rows, RECOVERY_ALBUM_NAME, key.name);
    }
    return rc;
}

using UserAlbumKey = tuple<int32_t, int32_t, string>;

template<typename Index, typename Key>
static void IndexRecoveryAlbum(Index &index, const Key &key, int32_t id, const char *field)
{
    const auto [existing, inserted] = index.emplace(key, id);
    if (!inserted && existing->second != id) {
        existing->second = 0;
        MEDIA_WARN_LOG("Ambiguous recovery album %{public}s", field);
    }
}

static int32_t LoadStagingAlbumIndex(map<string, int32_t> &idsByPath, map<UserAlbumKey, int32_t> &usersByName)
{
    NativeRdb::RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.NotEqualTo(PhotoAlbumColumns::ALBUM_DIRTY, static_cast<int32_t>(DirtyTypes::TYPE_DELETED));
    vector<string> columns = {PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_LPATH,
        PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumColumns::ALBUM_NAME};
    auto rows = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(rows != nullptr, E_HAS_DB_ERROR, "LoadAlbumMaps: cannot query albums");
    int32_t cursorRc;
    while ((cursorRc = rows->GoToNextRow()) == NativeRdb::E_OK) {
        int32_t id = 0;
        RecoveryAlbumKey key {};
        const int32_t readRc = ReadStagingAlbumKey(*rows, id, key);
        if (readRc != E_OK) {
            rows->Close();
            MEDIA_ERR_LOG("LoadAlbumMaps: cannot read album row, rc=%{public}d", readRc);
            return readRc;
        }
        if (!key.lpath.empty()) {
            IndexRecoveryAlbum(idsByPath, NormalizeRecoveryLpath(key.lpath), id, "path");
        }
        if (key.subtype == PhotoAlbumSubType::USER_GENERIC && !key.name.empty()) {
            IndexRecoveryAlbum(usersByName, UserAlbumKey{key.type, key.subtype, key.name}, id, "name");
        }
    }
    rows->Close();
    CHECK_AND_RETURN_RET_LOG(cursorRc == NativeRdb::E_ROW_OUT_RANGE, cursorRc,
        "LoadAlbumMaps: album cursor failed, rc=%{public}d", cursorRc);
    return E_OK;
}

static int32_t ReadFormalAlbumKeys(const string &path, vector<pair<int32_t, RecoveryAlbumKey>> &oldAlbums)
{
    json albums = json::array();
    const int32_t rc = ReadRecoveryAlbumArray(path, albums);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    for (const auto &item : albums) {
        auto key = ParseRecoveryAlbumKey(item);
        if (!key) {
            continue;
        }
        const auto id = GetNumberFromJson(item, PhotoAlbumColumns::ALBUM_ID);
        if (id && *id > 0 && *id <= std::numeric_limits<int32_t>::max()) {
            oldAlbums.emplace_back(static_cast<int32_t>(*id), std::move(*key));
        }
    }
    return E_OK;
}

int32_t MediaLibraryMetaRecovery::LoadAlbumMaps(const string &path)
{
    oldAlbumIdToLpath.clear();
    lpathToNewAlbumId.clear();
    emptyLpathUserAlbumIds_.clear();
    vector<pair<int32_t, RecoveryAlbumKey>> oldAlbums;
    if (g_forceContext != nullptr) {
        const int32_t rc = ReadFormalAlbumKeys(path, oldAlbums);
        CHECK_AND_RETURN_RET(rc == E_OK, rc);
    } else {
        vector<shared_ptr<PhotoAlbum>> albums;
        const int32_t rc = ReadPhotoAlbumFromFile(path, albums);
        CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "Cannot read legacy album map");
        for (const auto &album : albums) {
            oldAlbums.emplace_back(album->GetAlbumId(), RecoveryAlbumKey{
                static_cast<int32_t>(album->GetPhotoAlbumType()), static_cast<int32_t>(album->GetPhotoAlbumSubType()),
                album->GetLPath(), album->GetAlbumName()});
        }
    }
    CHECK_AND_RETURN_RET(!oldAlbums.empty(), E_OK);

    map<UserAlbumKey, int32_t> usersByName;
    const int32_t rc = LoadStagingAlbumIndex(lpathToNewAlbumId, usersByName);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    for (const auto &[id, key] : oldAlbums) {
        if (!key.lpath.empty()) {
            oldAlbumIdToLpath[id] = NormalizeRecoveryLpath(key.lpath);
        } else if (key.subtype == PhotoAlbumSubType::USER_GENERIC && !key.name.empty()) {
            const auto current = usersByName.find(UserAlbumKey{key.type, key.subtype, key.name});
            if (current != usersByName.end() && current->second > 0) {
                emptyLpathUserAlbumIds_[id] = current->second;
            }
        }
    }
    MEDIA_INFO_LOG("Recovery album maps loaded paths=%{public}zu emptyLpathUsers=%{public}zu",
        oldAlbumIdToLpath.size(), emptyLpathUserAlbumIds_.size());
    return E_OK;
}

int32_t MediaLibraryMetaRecovery::AlbumRecovery(const string &path)
{
    json albums = json::array();
    const int32_t rc = ReadRecoveryAlbumArray(path, albums);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    CHECK_AND_RETURN_RET(!albums.empty(), E_OK);
    const auto schema = QueryTableColumnSchema(PhotoAlbumColumns::TABLE);
    CHECK_AND_RETURN_RET(!schema.empty(), E_HAS_DB_ERROR);
    return InsertAlbumJsonInDb(albums, schema);
}

bool MediaLibraryMetaRecovery::GetPhotoAlbumFromJson(const nlohmann::json &j, PhotoAlbum &photoAlbum)
{
    bool ret = true;
    optional<int64_t> albumId = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_ID);
    if (albumId.has_value()) {
        photoAlbum.SetAlbumId((int32_t)albumId.value());
    } else {
        ret = false;
    }

    optional<int64_t> albumType = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_TYPE);
    if (albumType.has_value()) {
        int32_t type = (int32_t)albumType.value();
        photoAlbum.SetPhotoAlbumType(static_cast<PhotoAlbumType>(type));
    } else {
        ret = false;
    }

    optional<int64_t> albumSubType = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_SUBTYPE);
    if (albumSubType.has_value()) {
        int32_t type = (int32_t)albumSubType.value();
        photoAlbum.SetPhotoAlbumSubType(static_cast<PhotoAlbumSubType>(type));
    } else {
        ret = false;
    }

    optional<string> albumName = GetStringFromJson(j, PhotoAlbumColumns::ALBUM_NAME);
    if (albumName.has_value()) {
        photoAlbum.SetAlbumName(albumName.value());
    } else {
        ret = false;
    }

    optional<int64_t> dateModified = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_DATE_MODIFIED);
    if (dateModified.has_value()) {
        photoAlbum.SetDateModified(dateModified.value());
    } else {
        ret = false;
    }

    optional<int64_t> containsHidden = GetNumberFromJson(j, PhotoAlbumColumns::CONTAINS_HIDDEN);
    if (containsHidden.has_value()) {
        photoAlbum.SetContainsHidden((int32_t)containsHidden.value());
    } else {
        ret = false;
    }

    optional<int64_t> order = GetNumberFromJson(j, PhotoAlbumColumns::ALBUM_ORDER);
    if (order.has_value()) {
        photoAlbum.SetOrder((int32_t)order.value());
    } else {
        ret = false;
    }

    return (ret && GetPhotoAlbumFromJsonPart1(j, photoAlbum));
    // !! Do not add upgrade code here !!
}

int32_t MediaLibraryMetaRecovery::ReadPhotoAlbumFromFile(const string &filePath,
                                                         vector<shared_ptr<PhotoAlbum>> &photoAlbumVector)
{
    json jsonArray;
    if (!ReadJsonFile(filePath, jsonArray)) {
        MEDIA_ERR_LOG("ReadJsonFile failed");
        return E_FILE_OPER_FAIL;
    }
    if (!jsonArray.is_array()) {
        MEDIA_ERR_LOG("json not is array");
        return E_ERR;
    }

    for (const json &j : jsonArray) {
        if (!j.is_object() || !j.contains(PhotoAlbumColumns::ALBUM_TYPE) ||
            !j.at(PhotoAlbumColumns::ALBUM_TYPE).is_number_integer() ||
            !j.contains(PhotoAlbumColumns::ALBUM_SUBTYPE) ||
            !j.at(PhotoAlbumColumns::ALBUM_SUBTYPE).is_number_integer()) {
            MEDIA_WARN_LOG("Skip recovery album with invalid type or subtype");
            continue;
        }
        PhotoAlbum photoAlbum;
        if (!GetPhotoAlbumFromJson(j, photoAlbum)) {
            MEDIA_WARN_LOG("Recovery album has missing or invalid fields, use PhotoAlbum defaults");
        }
        if (photoAlbum.GetPhotoAlbumSubType() != PhotoAlbumSubType::USER_GENERIC &&
            photoAlbum.GetLPath() == "") {
            continue;
        }
        photoAlbumVector.emplace_back(make_shared<PhotoAlbum>(photoAlbum));
    }

    return E_OK;
}

MediaLibraryMetaRecovery::OwnerAlbumIdUpdate MediaLibraryMetaRecovery::ResolvePhotoOwnerAlbumId(
    NativeRdb::ValuesBucket &values)
{
    NativeRdb::ValueObject value;
    int32_t oldId = 0;
    if (values.GetObject(PhotoColumn::PHOTO_OWNER_ALBUM_ID, value)) {
        (void)value.GetInt(oldId);
    }
    int32_t mappedId = 0;
    const auto old = oldAlbumIdToLpath.find(oldId);
    if (oldId > 0 && old != oldAlbumIdToLpath.end() && !old->second.empty()) {
        const auto current = lpathToNewAlbumId.find(NormalizeRecoveryLpath(old->second));
        if (current != lpathToNewAlbumId.end()) { mappedId = current->second; }
    }
    if (mappedId <= 0) {
        const auto user = emptyLpathUserAlbumIds_.find(oldId);
        if (user != emptyLpathUserAlbumIds_.end()) { mappedId = user->second; }
    }
    if (mappedId > 0) {
        if (mappedId == oldId) { return OwnerAlbumIdUpdate::UNCHANGED; }
        values.Delete(PhotoColumn::PHOTO_OWNER_ALBUM_ID);
        values.PutInt(PhotoColumn::PHOTO_OWNER_ALBUM_ID, mappedId);
        return OwnerAlbumIdUpdate::UPDATED;
    }
    int32_t other = 0;
    auto store = MediaLibraryRdbStore::GetRawChecked();
    if (store == nullptr || GlobalScanner::EnsureRecoveryOtherAlbum(*store, other) != E_OK) {
        MEDIA_ERR_LOG("[REBUILD] other album unavailable, fallback owner=0, old=%{public}d", oldId);
    }
    values.Delete(PhotoColumn::PHOTO_OWNER_ALBUM_ID);
    values.PutInt(PhotoColumn::PHOTO_OWNER_ALBUM_ID, other);
    MEDIA_WARN_LOG("[REBUILD] remap missing album old=%{public}d to other=%{public}d", oldId, other);
    return OwnerAlbumIdUpdate::UNMAPPED;
}

static int32_t LookupRecoveryAlbum(const RecoveryAlbumKey &key, bool &exists)
{
    if (key.lpath.empty() && key.name.empty()) {
        return E_OK;
    }
    const auto &[albumType, albumSubType, lpath, albumName] = key;
    NativeRdb::RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    if (!lpath.empty() && g_forceContext != nullptr) {
        predicates.SetWhereClause(PhotoAlbumColumns::ALBUM_LPATH + " COLLATE NOCASE = ?");
        predicates.SetWhereArgs({NormalizeRecoveryLpath(lpath)});
    } else if (!lpath.empty()) {
        predicates.IsNotNull(PhotoAlbumColumns::ALBUM_LPATH)->And()
            ->EqualTo(PhotoAlbumColumns::ALBUM_LPATH, lpath);
    } else {
        predicates.EqualTo(PhotoAlbumColumns::ALBUM_TYPE, albumType)->And()
            ->EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, albumSubType)->And()
            ->EqualTo(PhotoAlbumColumns::ALBUM_NAME, albumName);
    }
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, {PhotoAlbumColumns::ALBUM_ID});
    int32_t lookupRc = E_HAS_DB_ERROR;
    if (resultSet != nullptr) {
        int32_t rowCount = 0;
        lookupRc = resultSet->GetRowCount(rowCount);
        exists = lookupRc == E_OK && rowCount > 0;
        resultSet->Close();
    }
    if (lookupRc != E_OK) {
        MEDIA_ERR_LOG("Cannot check recovery album duplicate, rc=%{public}d", lookupRc);
        if (g_forceContext != nullptr) {
            g_forceContext->retryableFailure = true;
        }
        return lookupRc;
    }
    return E_OK;
}

static int32_t InsertRecoveryAlbum(const json &item, const vector<RecoveryTableColumn> &albumSchema,
    const unordered_set<string> &excludedColumns)
{
    const auto orderIt = item.find(PhotoAlbumColumns::ALBUM_ORDER);
    const bool hasOrder = orderIt != item.end() && orderIt->is_number_integer();
    const int32_t albumOrder = hasOrder ? static_cast<int32_t>(orderIt->get<int64_t>()) : 0;

    std::shared_ptr<TransactionOperations> trans = make_shared<TransactionOperations>("InsertAlbumJsonInDb");
    std::function<int()> insertAlbum = [&trans, &item, &albumSchema, &excludedColumns, hasOrder, albumOrder]() {
        NativeRdb::ValuesBucket valuesBucket;
        PopulateValuesBucketFromJson(item, albumSchema, excludedColumns, valuesBucket);
        int64_t outRowId = -1;
        int32_t errCode = trans->Insert(outRowId, PhotoAlbumColumns::TABLE, valuesBucket);
        if (errCode != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("InsertAlbumJsonInDb: insert album failed, errCode = %{public}d", errCode);
            return errCode;
        }
        if (!hasOrder) {
            return E_OK;
        }

        int32_t changedRows = -1;
        NativeRdb::RdbPredicates predicatesOrder(PhotoAlbumColumns::TABLE);
        predicatesOrder.And()->EqualTo(PhotoAlbumColumns::ALBUM_ID, outRowId)
            ->And()->NotEqualTo(PhotoAlbumColumns::ALBUM_ORDER, albumOrder);
        valuesBucket.Clear();
        valuesBucket.PutInt(PhotoAlbumColumns::ALBUM_ORDER, albumOrder);
        errCode = trans->Update(changedRows, valuesBucket, predicatesOrder);
        if (errCode != E_OK) {
            MEDIA_ERR_LOG("Update album order failed, err = %{public}d", errCode);
            return E_HAS_DB_ERROR;
        }
        if (changedRows > 0) {
            MEDIA_INFO_LOG("update album order, id = %{public}" PRId64 ", order = %{public}d", outRowId, albumOrder);
        }
        return errCode;
    };
    return trans->RetryTrans(insertAlbum);
}

int32_t MediaLibraryMetaRecovery::InsertAlbumJsonInDb(const json &jsonArray,
    const std::vector<RecoveryTableColumn> &albumSchema)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("GetRdbStore failed, return nullptr");
        return E_HAS_DB_ERROR;
    }
    if (albumSchema.empty()) {
        MEDIA_ERR_LOG("InsertAlbumJsonInDb: albumSchema is empty");
        return E_ERR;
    }

    int32_t inserted = 0;
    int32_t skipped = 0;
    for (const json &item : jsonArray) {
        const auto key = ParseRecoveryAlbumKey(item);
        if (!key) {
            ++skipped;
            continue;
        }
        MEDIA_INFO_LOG("InsertAlbumJsonInDb: album name = %{private}s", key->name.c_str());

        bool exists = false;
        const int32_t lookupRc = LookupRecoveryAlbum(*key, exists);
        CHECK_AND_RETURN_RET(lookupRc == E_OK, lookupRc);
        if (exists) {
            ++skipped;
            continue;
        }

        const int32_t errCode = InsertRecoveryAlbum(item, albumSchema, RECOVERY_ALBUM_EXCLUDED_COLUMNS);
        if (errCode != E_OK) {
            MEDIA_ERR_LOG("InsertAlbumJsonInDb: trans retry fail!, ret:%{public}d", errCode);
            MEDIA_INFO_LOG("[REBUILD] album recovery summary inserted=%{public}d skipped=%{public}d rc=%{public}d",
                inserted, skipped, errCode);
            return errCode;
        }
        ++inserted;
    }

    MEDIA_INFO_LOG("[REBUILD] album recovery summary inserted=%{public}d skipped=%{public}d rc=0", inserted, skipped);
    return E_OK;
}

} // namespace OHOS::Media
