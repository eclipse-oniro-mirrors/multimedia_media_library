/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
 
#define MLOG_TAG "MediaAssetsRdbOperations"
 
#include "media_assets_rdb_operations.h"

#include "map_operation_flag.h"
#include "form_map.h"
#include "medialibrary_formmap_operations.h"
#ifdef MEDIALIBRARY_FACARD_SUPPORT
#include "media_facard_photos_column.h"
#include "medialibrary_facard_operations.h"
#endif
#include "medialibrary_photo_operations.h"
#include "vision_column.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_tracer.h"
#include "photo_album_column.h"
#include "rdb_utils.h"
#include "result_set_utils.h"
#include "dfx_manager.h"
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
#include "enhancement_manager.h"
#endif
#include "media_app_uri_permission_column.h"
#include "thumbnail_service.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_app_uri_sensitive_operations.h"
#include "medialibrary_app_uri_permission_operations.h"
#include "medialibrary_urisensitive_operations.h"
#include "medialibrary_uripermission_operations.h"
#include "medialibrary_asset_operations.h"
#include "medialibrary_transcode_data_aging_operation.h"
#include "medialibrary_data_manager_utils.h"
#include "media_file_utils.h"

using namespace std;
using namespace OHOS::NativeRdb;
using namespace OHOS::RdbDataShareAdapter;

namespace OHOS::Media {
constexpr int32_t PHOTO_HIDDEN_FLAG = 1;
constexpr int32_t POSITION_CLOUD_FLAG = 2;
constexpr int32_t CLOUD_COPY_DIRTY_FLAG = 7;
constexpr int32_t SHARED_ASSET_FLAG = 1;

std::mutex MediaAssetsRdbOperations::facardMutex_;
MediaAssetsRdbOperations::MediaAssetsRdbOperations() {}
bool MediaAssetsRdbOperations::QueryFileIdIfExists(const string& fileId)
{
    NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
    rdbPredicate.EqualTo(MediaColumn::MEDIA_ID, fileId);
    vector<string> columns = { MediaColumn::MEDIA_ID };
    auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
    if (resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        MEDIA_INFO_LOG("file id queried already exists!");
        return true;
    }
    return false;
}

bool MediaAssetsRdbOperations::QueryFormIdIfExists(const string& formId)
{
    NativeRdb::RdbPredicates rdbPredicate(FormMap::FORM_MAP_TABLE);
    rdbPredicate.EqualTo(FormMap::FORMMAP_FORM_ID, formId);
    vector<string> columns = { FormMap::FORMMAP_FORM_ID };
    auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
    if (resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        MEDIA_INFO_LOG("form id queried already exists!");
        return true;
    }
    return false;
}

int32_t MediaAssetsRdbOperations::RemoveFormInfo(const string& formId)
{
    MEDIA_INFO_LOG("MediaAssetsRdbOperation::RemoveFormInfo enter");
    NativeRdb::RdbPredicates formPredicate(FormMap::FORM_MAP_TABLE);
    formPredicate.EqualTo(FormMap::FORMMAP_FORM_ID, formId);
    vector<string> formColumns = { FormMap::FORMMAP_URI };
    auto formResultSet = MediaLibraryRdbStore::Query(formPredicate, formColumns);
    do {
        CHECK_AND_BREAK(formResultSet != nullptr && formResultSet->GoToFirstRow() == NativeRdb::E_OK);
        string uri = GetStringVal(FormMap::FORMMAP_URI, formResultSet);
        CHECK_AND_BREAK(!uri.empty());
        MediaFileUri mediaUri(uri);
        string fileId = mediaUri.GetFileId();
        CHECK_AND_BREAK(!fileId.empty());
        NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
        rdbPredicate.EqualTo(MediaColumn::MEDIA_ID, fileId);
        vector<string> columns = { PhotoColumn::PHOTO_IS_SHARED };
        auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
        CHECK_AND_BREAK(resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK);
        int32_t isShared = GetInt32Val(PhotoColumn::PHOTO_IS_SHARED, resultSet);
        if (isShared == SHARED_ASSET_FLAG) {
            MEDIA_ERR_LOG("RemoveFormInfo does not support shared album asset");
            return E_OPERATION_NOT_SUPPORT;
        }
    } while (false);

    MAP_OPERATION_FLAG = true;
    MEDIA_INFO_LOG("Set map operation flag, flag is true");

    NativeRdb::RdbPredicates rdbPredicate(FormMap::FORM_MAP_TABLE);
    rdbPredicate.EqualTo(FormMap::FORMMAP_FORM_ID, formId);
    int32_t deleteRows = MediaLibraryRdbStore::Delete(rdbPredicate);
    CHECK_AND_RETURN_RET_WARN_LOG(deleteRows > 0, deleteRows, "deleteRows: %{public}d", deleteRows);
    return deleteRows;
}

int32_t MediaAssetsRdbOperations::RemoveGalleryFormInfo(const string& formId)
{
#ifdef MEDIALIBRARY_FACARD_SUPPORT
    lock_guard<mutex> lock(facardMutex_);
    NativeRdb::RdbPredicates assetPredicate(TabFaCardPhotosColumn::FACARD_PHOTOS_TABLE);
    assetPredicate.EqualTo(TabFaCardPhotosColumn::FACARD_PHOTOS_FORM_ID, formId);
    vector<string> assetColumns = { TabFaCardPhotosColumn::FACARD_PHOTOS_ASSET_URI };
    auto assetResultSet = MediaLibraryRdbStore::Query(assetPredicate, assetColumns);
    if (assetResultSet != nullptr) {
        while (assetResultSet->GoToNextRow() == NativeRdb::E_OK) {
            string assetUri = GetStringVal(TabFaCardPhotosColumn::FACARD_PHOTOS_ASSET_URI, assetResultSet);
            int32_t isShared = 0;
            do {
                CHECK_AND_BREAK(!assetUri.empty());
                MediaFileUri mediaUri(assetUri);
                string fileId = mediaUri.GetFileId();
                CHECK_AND_BREAK(!fileId.empty());
                NativeRdb::RdbPredicates sharedPredicate(PhotoColumn::PHOTOS_TABLE);
                sharedPredicate.EqualTo(MediaColumn::MEDIA_ID, fileId);
                vector<string> columns = { PhotoColumn::PHOTO_IS_SHARED };
                auto resultSet = MediaLibraryRdbStore::Query(sharedPredicate, columns);
                CHECK_AND_BREAK(resultSet != nullptr);
                CHECK_AND_EXECUTE(resultSet->GoToFirstRow() != NativeRdb::E_OK,
                    isShared = GetInt32Val(PhotoColumn::PHOTO_IS_SHARED, resultSet));
                resultSet->Close();
            } while (false);
            CHECK_AND_RETURN_RET_LOG(isShared != SHARED_ASSET_FLAG, E_OPERATION_NOT_SUPPORT,
                "does not support shared album asset");
        }
        assetResultSet->Close();
    }
    NativeRdb::RdbPredicates rdbPredicate(TabFaCardPhotosColumn::FACARD_PHOTOS_TABLE);
    rdbPredicate.EqualTo(TabFaCardPhotosColumn::FACARD_PHOTOS_FORM_ID, formId);
    MediaLibraryFaCardOperations::UnregisterObserver(formId);
    return MediaLibraryRdbStore::Delete(rdbPredicate);
#else
    MEDIA_ERR_LOG("unsupported operation, formId: %{public}s", formId.c_str());
    return E_FAIL;
#endif
}

int32_t MediaAssetsRdbOperations::SaveFormInfo(const string& formId, const string& uri)
{
    MAP_OPERATION_FLAG = true;
    MEDIA_INFO_LOG("Set map operation flag, flag is true");

    ValuesBucket value;
    value.PutString(FormMap::FORMMAP_URI, uri);

    if (!uri.empty()) {
        MediaFileUri mediaUri(uri);
        string fileId = mediaUri.GetFileId();
        CHECK_AND_RETURN_RET_LOG(QueryFileIdIfExists(fileId),
            E_GET_PRAMS_FAIL, "the fileId is not exist");
        NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
        rdbPredicate.EqualTo(MediaColumn::MEDIA_ID, fileId);
        vector<string> columns = { PhotoColumn::PHOTO_IS_SHARED };
        auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
        if (resultSet != nullptr && resultSet->GoToFirstRow() == NativeRdb::E_OK) {
            int32_t isShared = GetInt32Val(PhotoColumn::PHOTO_IS_SHARED, resultSet);
            if (isShared == SHARED_ASSET_FLAG) {
                MEDIA_ERR_LOG("SaveFormInfo does not support shared album asset");
                return E_OPERATION_NOT_SUPPORT;
            }
        }
        if (MediaLibraryDataManagerUtils::IsNumber(formId)) {
            vector<int64_t> formIds = { std::stoll(formId) };
            MediaLibraryFormMapOperations::PublishedChange(uri, formIds, true);
        }
    }
    if (QueryFormIdIfExists(formId)) {
        lock_guard<mutex> lock(facardMutex_);
        RdbPredicates predicates(FormMap::FORM_MAP_TABLE);
        predicates.EqualTo(FormMap::FORMMAP_FORM_ID, formId);
        return MediaLibraryRdbStore::UpdateWithDateTime(value, predicates);
    }

    value.PutString(FormMap::FORMMAP_FORM_ID, formId);
    int64_t outRowId = -1;
    lock_guard<mutex> lock(facardMutex_);
    int32_t errCode = MediaLibraryRdbStore::Insert(outRowId, FormMap::FORM_MAP_TABLE, value);
    bool cond = (errCode != NativeRdb::E_OK || outRowId < 0);
    CHECK_AND_RETURN_RET_LOG(!cond, E_HAS_DB_ERROR, "Insert into db failed, errCode = %{public}d", errCode);
    return static_cast<int32_t>(outRowId);
}

#ifdef MEDIALIBRARY_FACARD_SUPPORT
int32_t CheckSharedFileUrisNotSupported(const vector<string>& fileUris)
{
    vector<string> fileIds;
    for (const auto& uri : fileUris) {
        if (!uri.empty()) {
            MediaFileUri mediaUri(uri);
            string fileId = mediaUri.GetFileId();
            CHECK_AND_EXECUTE(fileId.empty(), fileIds.push_back(fileId));
        }
    }
    if (!fileIds.empty()) {
        NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
        rdbPredicate.In(MediaColumn::MEDIA_ID, fileIds);
        vector<string> columns = { PhotoColumn::PHOTO_IS_SHARED };
        auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
        if (resultSet != nullptr) {
            while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
                int32_t isShared = GetInt32Val(PhotoColumn::PHOTO_IS_SHARED, resultSet);
                CHECK_AND_RETURN_RET_LOG(isShared != SHARED_ASSET_FLAG, E_OPERATION_NOT_SUPPORT,
                    "not support shared album asset");
            }
            resultSet->Close();
        }
    }
    return E_OK;
}
#endif

int32_t MediaAssetsRdbOperations::SaveGalleryFormInfo(const vector<string>& formIds,
    const vector<string>& fileUris)
{
#ifdef MEDIALIBRARY_FACARD_SUPPORT
    int32_t sharedRet = CheckSharedFileUrisNotSupported(fileUris);
    if (sharedRet != E_OK) {
        return sharedRet;
    }
    lock_guard<mutex> lock(facardMutex_);
    vector<ValuesBucket> values;
    for (size_t i = 0; i < formIds.size(); i++) {
        ValuesBucket value;
        value.PutString(TabFaCardPhotosColumn::FACARD_PHOTOS_FORM_ID, formIds[i]);
        value.PutString(TabFaCardPhotosColumn::FACARD_PHOTOS_ASSET_URI, fileUris[i]);
        values.emplace_back(value);
    }
    int64_t outRowId = 0;
    int32_t errCode = MediaLibraryRdbStore::BatchInsert(outRowId, TabFaCardPhotosColumn::FACARD_PHOTOS_TABLE,
        values);
    bool cond = (errCode != NativeRdb::E_OK || outRowId < 0);
    CHECK_AND_RETURN_RET_LOG(!cond, E_HAS_DB_ERROR, "Batch Insert into db failed, errCode = %{public}d", errCode);
    for (size_t i = 0; i < formIds.size(); i++) {
        MEDIA_INFO_LOG("formId = %{public}s, assetRegisterUri = %{public}s", formIds[i].c_str(),
            fileUris[i].c_str());
        MediaLibraryFaCardOperations::RegisterObserver(formIds[i], fileUris[i]);
    }
    return static_cast<int32_t>(outRowId);
#else
    MEDIA_ERR_LOG("unsupported operation, formIds size: %{public}zu", formIds.size());
    return E_FAIL;
#endif
}

int32_t MediaAssetsRdbOperations::CommitEditInsert(const string& editData, int32_t fileId)
{
    NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
    rdbPredicate.EqualTo(MediaColumn::MEDIA_ID, to_string(fileId));
    vector<string> columns = {
        PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_EDIT_TIME,
        PhotoColumn::MEDIA_TIME_PENDING,
        PhotoColumn::MEDIA_DATE_TRASHED,
        PhotoColumn::PHOTO_SUBTYPE,
        PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
        PhotoColumn::PHOTO_ORIGINAL_SUBTYPE,
        MediaColumn::MEDIA_DATE_TAKEN,
        PhotoColumn::PHOTO_OWNER_ALBUM_ID,
        PhotoColumn::MEDIA_TYPE,
        PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE,
    };
    auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_INVALID_VALUES);
    
    shared_ptr<FileAsset> fileAsset = MediaLibraryAssetOperations::GetAssetFromResultSet(resultSet, columns);
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("Get FileAsset Failed, fileId=%{public}d", fileId);
        PhotoEditingRecord::GetInstance()->EndCommitEdit(fileId);
        return E_INVALID_VALUES;
    }
    fileAsset->SetId(fileId);
    int32_t ret = MediaLibraryPhotoOperations::CommitEditInsertExecute(fileAsset, editData);
    PhotoEditingRecord::GetInstance()->EndCommitEdit(fileId);
    MEDIA_INFO_LOG("commit edit finished, fileId=%{public}d", fileId);
    return ret;
}

bool MediaAssetsRdbOperations::QueryAlbumIdIfExists(const std::string& albumId)
{
    int32_t count = 0;
    NativeRdb::RdbPredicates rdbPredicate(PhotoAlbumColumns::TABLE);
    rdbPredicate.EqualTo(PhotoAlbumColumns::ALBUM_ID, albumId);
    vector<string> columns = { PhotoAlbumColumns::ALBUM_ID };
    auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
    if (resultSet != nullptr) {
        resultSet->GetRowCount(count);
        resultSet->Close();
    }
    return count == 1;
}

int32_t MediaAssetsRdbOperations::GrantPhotoUrisPermissionInner(MediaLibraryCommand &cmd,
    const std::vector<DataShare::DataShareValuesBucket> &values)
{
    int32_t ret = UriSensitiveOperations::GrantUriSensitive(cmd, values);
    CHECK_AND_RETURN_RET(ret >= 0, ret);
    return UriPermissionOperations::GrantUriPermission(cmd, values);
}

int32_t MediaAssetsRdbOperations::CancelPhotoUrisPermissionInner(MediaLibraryCommand &cmd,
    const DataShare::DataSharePredicates &values)
{
    NativeRdb::RdbPredicates rdbPredicate = RdbUtils::ToPredicates(values,
        cmd.GetTableName());
    int32_t errCode = MediaLibraryAppUriPermissionOperations::DeleteOperation(rdbPredicate);
    MEDIA_INFO_LOG("MediaAssetsService::CancelPhotoUriPermissionInner ret:%{public}d", errCode);
    return errCode;
}

int32_t MediaAssetsRdbOperations::GetPhotoUriPersistPermission(uint32_t tokenId,
    std::vector<int32_t> &permissionTypes)
{
    MEDIA_INFO_LOG("GetPhotoUriPersistPermission tokenId:%{public}u", tokenId);
    std::vector<std::string> persistTypeStrs;
    for (int persistType : AppUriPermissionColumn::PERMISSION_TYPES_PERSIST) {
        persistTypeStrs.push_back(to_string(persistType));
    }
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(AppUriPermissionColumn::TARGET_TOKENID, static_cast<int64_t>(tokenId));
    predicates.And()->In(AppUriPermissionColumn::PERMISSION_TYPE, persistTypeStrs);
    std::vector<std::string> columns = { AppUriPermissionColumn::PERMISSION_TYPE };
    auto resultSet = MediaLibraryAppUriPermissionOperations::QueryOperation(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("GetPhotoUriPersistPermission query failed");
        return E_ERR;
    }
    std::set<int32_t> typeSet;
    do {
        int32_t permType = 0;
        resultSet->GetInt(0, permType);
        typeSet.insert(permType);
    } while (resultSet->GoToNextRow() == NativeRdb::E_OK);
    resultSet->Close();
    bool hasRead = typeSet.count(AppUriPermissionColumn::PERMISSION_PERSIST_READ) > 0;
    bool hasWrite = typeSet.count(AppUriPermissionColumn::PERMISSION_PERSIST_WRITE) > 0;
    bool hasReadWrite = typeSet.count(AppUriPermissionColumn::PERMISSION_PERSIST_READ_WRITE) > 0;
    permissionTypes.clear();
    for (int32_t t : typeSet) {
        permissionTypes.push_back(t);
    }
    if (hasRead && hasWrite && !hasReadWrite) {
        permissionTypes.push_back(AppUriPermissionColumn::PERMISSION_PERSIST_READ_WRITE);
    }
    return E_SUCCESS;
}

int32_t MediaAssetsRdbOperations::CancelPhotoUriPersistPermission(uint32_t tokenId)
{
    MEDIA_INFO_LOG("CancelPhotoUriPersistPermission tokenId:%{public}u", tokenId);
    std::vector<std::string> persistTypeStrs;
    for (int persistType : AppUriPermissionColumn::PERMISSION_TYPES_PERSIST) {
        persistTypeStrs.push_back(to_string(persistType));
    }
    NativeRdb::RdbPredicates rdbPredicate(AppUriPermissionColumn::APP_URI_PERMISSION_TABLE);
    rdbPredicate.EqualTo(AppUriPermissionColumn::TARGET_TOKENID, static_cast<int64_t>(tokenId));
    rdbPredicate.In(AppUriPermissionColumn::PERMISSION_TYPE, persistTypeStrs);
    int32_t deletedRows = MediaLibraryAppUriPermissionOperations::DeleteOperation(rdbPredicate);
    MEDIA_INFO_LOG("CancelPhotoUriPersistPermission deleted rows:%{public}d", deletedRows);
    return (deletedRows >= 0) ? E_SUCCESS : E_ERR;
}

int32_t MediaAssetsRdbOperations::CheckPhotoUriPermissionInner(MediaLibraryCommand &cmd,
    const DataShare::DataSharePredicates &predicates, const std::vector<std::string> &columns,
    std::vector<std::string> &outFileIds, std::vector<int32_t> &permissionTypes)
{
    cmd.SetDataSharePred(predicates);
    int errCode = 0;
    auto queryResultSet = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    if (queryResultSet == nullptr) {
        MEDIA_ERR_LOG("queryResultSet is nullptr! errCode: %{public}d", errCode);
        return errCode;
    }
    shared_ptr<DataShareResultSet> dataShareResultSet = make_shared<DataShareResultSet>(queryResultSet);
    while (dataShareResultSet->GoToNextRow() == NativeRdb::E_OK) {
        outFileIds.emplace_back(GetStringVal(AppUriPermissionColumn::FILE_ID, dataShareResultSet));
        permissionTypes.emplace_back(GetInt32Val(AppUriPermissionColumn::PERMISSION_TYPE, dataShareResultSet));
    }
    return errCode;
}

int32_t MediaAssetsRdbOperations::QueryPhotoAssetsReadState(const std::vector<std::string> &fileIds,
    std::vector<std::string> &validFileIds)
{
    validFileIds.clear();
    CHECK_AND_RETURN_RET(!fileIds.empty(), E_OK);

    std::vector<std::string> columns = {
        MediaColumn::MEDIA_ID
    };

    NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
    rdbPredicate.In(MediaColumn::MEDIA_ID, fileIds);
    rdbPredicate.EqualTo(MediaColumn::MEDIA_HIDDEN, 0);
    rdbPredicate.EqualTo(MediaColumn::MEDIA_DATE_TRASHED, 0);
    auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "failed to query photo assets read state");

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string fileId = GetStringVal(MediaColumn::MEDIA_ID, resultSet);
        validFileIds.push_back(fileId);
    }
    resultSet->Close();
    return E_OK;
}

void MediaAssetsRdbOperations::QueryAssetsUri(const std::vector<std::string> &fileIds,
    std::vector<std::string> &uris)
{
    NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
    rdbPredicate.In(MediaColumn::MEDIA_ID, fileIds);

    std::vector<std::string> columns = {
        MediaColumn::MEDIA_ID,
        MediaColumn::MEDIA_NAME,
        MediaColumn::MEDIA_FILE_PATH
    };
    auto resultSet = MediaLibraryRdbStore::Query(rdbPredicate, columns);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "resultSet is nullptr");

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string fileId = GetStringVal(MediaColumn::MEDIA_ID, resultSet);
        std::string displayName = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
        std::string assetPath = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);

        string extrUri = MediaFileUtils::GetExtraUri(displayName, assetPath);
        uris.push_back(MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, fileId, extrUri));
    }
    resultSet->Close();
}

static bool CheckOprnObject(OperationObject object)
{
    const set<OperationObject> validOprnObjectet = {
        OperationObject::FILESYSTEM_PHOTO,
        OperationObject::FILESYSTEM_AUDIO
    };
    if (validOprnObjectet.find(object) == validOprnObjectet.end()) {
        MEDIA_ERR_LOG("input OperationObject %{public}d error!", object);
        return false;
    }
    return true;
}

static shared_ptr<FileAsset> FetchFileAssetFromResultSet(
    const shared_ptr<NativeRdb::ResultSet> &resultSet, const vector<string> &columns)
{
    int32_t count = 0;
    int32_t currentRowIndex = 0;
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, nullptr, "resultSet is nullptr");
    CHECK_AND_RETURN_RET_LOG(
        resultSet->GetRowCount(count) == NativeRdb::E_OK, nullptr, "Cannot get row count of resultset");
    CHECK_AND_RETURN_RET_LOG(
        resultSet->GetRowIndex(currentRowIndex) == NativeRdb::E_OK, nullptr, "Cannot get row index of resultset");
    CHECK_AND_RETURN_RET_LOG(currentRowIndex >= 0 && currentRowIndex < count, nullptr, "Invalid row index");

    auto fileAsset = make_shared<FileAsset>();
    auto &map = fileAsset->GetMemberMap();
    for (const auto &column : columns) {
        int32_t columnIndex = 0;
        CHECK_AND_RETURN_RET_LOG(resultSet->GetColumnIndex(column, columnIndex) == NativeRdb::E_OK,
            nullptr, "Can not get column %{private}s index", column.c_str());
        CHECK_AND_RETURN_RET_LOG(GetFileAssetMemberMap().find(column) != GetFileAssetMemberMap().end(), nullptr,
            "Can not find column %{private}s from member map", column.c_str());
        switch (GetFileAssetMemberMap().at(column)) {
            case MEMBER_TYPE_INT32: {
                int32_t value = 0;
                CHECK_AND_RETURN_RET_LOG(resultSet->GetInt(columnIndex, value) == NativeRdb::E_OK, nullptr,
                    "Can not get int value from column %{private}s", column.c_str());
                map[column] = value;
                break;
            }
            case MEMBER_TYPE_INT64: {
                int64_t value = 0;
                CHECK_AND_RETURN_RET_LOG(resultSet->GetLong(columnIndex, value) == NativeRdb::E_OK, nullptr,
                    "Can not get long value from column %{private}s", column.c_str());
                map[column] = value;
                break;
            }
            case MEMBER_TYPE_STRING: {
                string value;
                CHECK_AND_RETURN_RET_LOG(resultSet->GetString(columnIndex, value) == NativeRdb::E_OK, nullptr,
                    "Can not get string value from column %{private}s", column.c_str());
                map[column] = value;
                break;
            }
            case MEMBER_TYPE_DOUBLE: {
                double value;
                CHECK_AND_RETURN_RET_LOG(resultSet->GetDouble(columnIndex, value) == NativeRdb::E_OK, nullptr,
                    "Can not get double value from column %{private}s", column.c_str());
                map[column] = value;
                break;
            }
        }
    }
    return fileAsset;
}

static shared_ptr<FileAsset> GetAssetFromResultSet(
    const shared_ptr<NativeRdb::ResultSet> &resultSet, const vector<string> &columns)
{
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, nullptr, "resultSet is nullptr");
    int32_t count = 0;
    CHECK_AND_RETURN_RET_LOG(resultSet->GetRowCount(count) == NativeRdb::E_OK, nullptr,
        "Cannot get row count of resultset");
    CHECK_AND_RETURN_RET_LOG(count == 1, nullptr, "ResultSet count is %{public}d, not 1", count);
    CHECK_AND_RETURN_RET_LOG(resultSet->GoToFirstRow() == NativeRdb::E_OK, nullptr, "Cannot go to first row");
    return FetchFileAssetFromResultSet(resultSet, columns);
}

shared_ptr<FileAsset> MediaAssetsRdbOperations::GetFileAssetFromDb(const string &column,
    const string &value, OperationObject oprnObject, const vector<string> &columns, const string &networkId)
{
    MediaLibraryTracer tracer;
    tracer.Start("MediaLibraryAssetOperations::GetFileAssetFromDb");
    if (!CheckOprnObject(oprnObject) || column.empty() || value.empty()) {
        return nullptr;
    }

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        return nullptr;
    }

    MediaLibraryCommand cmd(oprnObject, OperationType::QUERY, networkId);
    cmd.GetAbsRdbPredicates()->EqualTo(column, value);

    auto resultSet = rdbStore->Query(cmd, columns);
    if (resultSet == nullptr) {
        return nullptr;
    }
    return GetAssetFromResultSet(resultSet, columns);
}

const static vector<string> EDITED_COLUMN_VECTOR = {
    PhotoColumn::MEDIA_FILE_PATH,
    PhotoColumn::MEDIA_NAME,
    PhotoColumn::PHOTO_EDIT_TIME,
    PhotoColumn::MEDIA_TIME_PENDING,
    PhotoColumn::MEDIA_DATE_TRASHED,
    PhotoColumn::PHOTO_SUBTYPE,
    PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
    PhotoColumn::PHOTO_ORIGINAL_SUBTYPE,
    MediaColumn::MEDIA_DATE_TAKEN,
    PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE,
    PhotoColumn::PHOTO_STORAGE_PATH,
    PhotoColumn::PHOTO_FILE_SOURCE_TYPE,
    PhotoColumn::PHOTO_EDIT_DATA_EXIST,
    PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
    PhotoColumn::UNIQUE_ID,
    PhotoColumn::LOCAL_ENHANCEMENT_ABILITY,
    PhotoColumn::LOCAL_ENHANCEMENT_STATUS,
    PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE,
};

// 图库编辑还原
int32_t MediaAssetsRdbOperations::RevertToOrigin(const int32_t &fileId)
{
    shared_ptr<FileAsset> fileAsset = GetFileAssetFromDb(PhotoColumn::MEDIA_ID,
        to_string(fileId), OperationObject::FILESYSTEM_PHOTO, EDITED_COLUMN_VECTOR);
    if (fileAsset == nullptr) {
        MEDIA_ERR_LOG("Get FileAsset From Uri Failed, fileId:%{public}d", fileId);
        return E_INVALID_VALUES;
    }
    fileAsset->SetId(fileId);
    CHECK_AND_RETURN_RET(PhotoEditingRecord::GetInstance()->StartRevert(fileId), E_IS_IN_COMMIT);

    int32_t errCode = MediaLibraryPhotoOperations::DoRevertEdit(fileAsset);
    if (fileAsset->GetExistCompatibleDuplicate() != 0) {
        MediaLibraryTranscodeDataAgingOperation::DeleteTransCodeInfo(fileAsset->GetFilePath(),
            to_string(fileId), __func__);
    }
    // 编辑还原后资产内容回退，子弹时间 4D 兜底视频基于还原前内容生成，需同步清理
    if (fileAsset->GetExistLivePhoto4dCompatibleDuplicate() != 0) {
        MediaLibraryAssetOperations::DeleteLivePhoto4dTranscodeInfo(fileAsset->GetFilePath(),
            fileId, __func__);
    }
    PhotoEditingRecord::GetInstance()->EndRevert(fileId);
    return errCode;
}

int32_t MediaAssetsRdbOperations::GrantPhotoUriPermission(MediaLibraryCommand &cmd)
{
    int32_t ret = MediaLibraryAppUriSensitiveOperations::HandleInsertOperation(cmd);
    CHECK_AND_RETURN_RET(ret == MediaLibraryAppUriSensitiveOperations::SUCCEED, ret);
    return MediaLibraryAppUriPermissionOperations::HandleInsertOperation(cmd);
}

int32_t MediaAssetsRdbOperations::GrantPhotoUrisPermission(
    MediaLibraryCommand &cmd, const std::vector<DataShare::DataShareValuesBucket> &values)
{
    int32_t ret = MediaLibraryAppUriSensitiveOperations::BatchInsert(cmd, values);
    CHECK_AND_RETURN_RET(ret == MediaLibraryAppUriSensitiveOperations::SUCCEED, ret);
    CHECK_AND_RETURN_RET(!MediaLibraryAppUriSensitiveOperations::BeForceSensitive(cmd, values), ret);
    return MediaLibraryAppUriPermissionOperations::BatchInsert(cmd, values);
}

int32_t MediaAssetsRdbOperations::CancelPhotoUriPermission(NativeRdb::RdbPredicates &rdbPredicate)
{
    return MediaLibraryAppUriPermissionOperations::DeleteOperation(rdbPredicate);
}

int32_t MediaAssetsRdbOperations::StartThumbnailCreationTask(NativeRdb::RdbPredicates &rdbPredicate, int32_t requestId,
    pid_t pid)
{
    MEDIA_INFO_LOG("MediaAssetsRdbOperations::StartThumbnailCreationTask requestId:%{public}d", requestId);
    return ThumbnailService::GetInstance()->CreateAstcBatchOnDemand(rdbPredicate, requestId, pid);
}

int32_t MediaAssetsRdbOperations::StopThumbnailCreationTask(int32_t requestId, pid_t pid)
{
    MEDIA_INFO_LOG("MediaAssetsRdbOperations::StopThumbnailCreationTask requestId:%{public}d", requestId);
    ThumbnailService::GetInstance()->CancelAstcBatchTask(requestId, pid);
    return E_OK;
}

int32_t MediaAssetsRdbOperations::QueryEnhancementTaskState(const string& photoUri,
    QueryCloudEnhancementTaskStateDto& dto)
{
    vector<string> columns = {
        MediaColumn::MEDIA_ID, PhotoColumn::PHOTO_ID,
        PhotoColumn::PHOTO_CE_AVAILABLE, PhotoColumn::PHOTO_CE_STATUS_CODE
    };
    MediaLibraryCommand cmd(PhotoColumn::PHOTOS_TABLE);
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoUri);
    cmd.SetDataSharePred(predicates);
#ifdef MEDIALIBRARY_FEATURE_CLOUD_ENHANCEMENT
    auto resultSet = EnhancementManager::GetInstance().HandleQueryOperation(cmd, columns);
    bool cond = (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK);
    CHECK_AND_RETURN_RET_LOG(!cond, -E_HAS_DB_ERROR, "Failed to query album!");
    dto.fileId = GetInt32Val(MediaColumn::MEDIA_ID, resultSet);
    dto.photoId = GetStringVal(PhotoColumn::PHOTO_ID, resultSet);
    dto.ceAvailable = GetInt32Val(PhotoColumn::PHOTO_CE_AVAILABLE, resultSet);
    dto.ceErrorCode = GetInt32Val(PhotoColumn::PHOTO_CE_STATUS_CODE, resultSet);
    resultSet->Close();
#endif
    return E_OK;
}

int32_t MediaAssetsRdbOperations::UpdateTmpCompatibleDup(int32_t fileId, size_t size, bool validate)
{
    int64_t curTime = MediaFileUtils::UTCTimeMilliSeconds();
    int64_t dupSize = static_cast<int64_t>(size);
    MEDIA_INFO_LOG("dupfile info: time[%{public}" PRId64 "] size[%{public}" PRId64 "]", curTime, dupSize);
    ValuesBucket value;
    value.PutLong(PhotoColumn::PHOTO_TRANSCODE_TIME, curTime);
    value.PutLong(PhotoColumn::PHOTO_TRANS_CODE_FILE_SIZE, dupSize);
    value.PutInt(PhotoColumn::PHOTO_EXIST_COMPATIBLE_DUPLICATE, static_cast<int>(validate));

    NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
    rdbPredicate.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_INNER_FAIL, "Can not get rdbstore");

    int32_t changeRows = 0;
    int32_t err = rdbStore->Update(changeRows, value, rdbPredicate);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, E_INNER_FAIL, "Failed to UpdateTmpCompatibleDup[%{public}d]", err);
    return E_OK;
}

std::shared_ptr<DataShare::DataShareResultSet> MediaAssetsRdbOperations::GetUrisByOldUrisInner(MediaLibraryCommand &cmd,
    const DataShare::DataSharePredicates &predicates, const std::vector<std::string> &columns)
{
    cmd.SetDataSharePred(predicates);
    int errCode = 0;
    auto queryResultSet = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    if (queryResultSet == nullptr) {
        MEDIA_ERR_LOG("queryResultSet is nullptr! errCode: %{public}d", errCode);
        return nullptr;
    }
    shared_ptr<DataShareResultSet> dataShareResultSet = make_shared<DataShareResultSet>(queryResultSet);
    return dataShareResultSet;
}

std::shared_ptr<DataShare::DataShareResultSet> MediaAssetsRdbOperations::QueryAssetByStoragePath(
    const string &path)
{
    CHECK_AND_RETURN_RET_LOG(!path.empty(), nullptr, "Empty path.");
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, nullptr, "Failed to get rdbStore.");
    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::PHOTO_STORAGE_PATH, path);
    auto resultSet = rdbStore->Query(predicates, {});
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("queryResultSet is nullptr! ");
        return nullptr;
    }
    MEDIA_INFO_LOG("QueryAssetByStoragePath, path: %{private}s", MediaPathUtils::DesensitizePath(path).c_str());
    auto resultSetBridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(resultSet);
    shared_ptr<DataShareResultSet> dataShareResultSet = make_shared<DataShareResultSet>(resultSetBridge);
    return dataShareResultSet;
}

int32_t MediaAssetsRdbOperations::BatchUpdateMetaDataModified(const std::vector<std::string> &fileIds)
{
    MEDIA_INFO_LOG("BatchUpdateMetaDataModified enter, fileIds size: %{public}zu", fileIds.size());
    CHECK_AND_RETURN_RET_LOG(!fileIds.empty(), E_INVALID_VALUES, "fileIds is empty");
    
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_DB_FAIL, "Failed to get rdbStore.");
    
    NativeRdb::ValuesBucket values;
    values.PutLong(PhotoColumn::PHOTO_META_DATE_MODIFIED, MediaFileUtils::UTCTimeMilliSeconds());
    
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.In(MediaColumn::MEDIA_ID, fileIds);
    predicates.NotEqualTo(PhotoColumn::PHOTO_IS_SHARED, std::to_string(static_cast<int32_t>(PhotoSharedType::SHARED)));
        
    int32_t updatedRows = 0;
    int32_t ret = rdbStore->Update(updatedRows, values, predicates);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("BatchUpdateMetaDataModified failed, ret: %{public}d", ret);
        return E_DB_FAIL;
    }
    
    MEDIA_INFO_LOG("BatchUpdateMetaDataModified completed, updatedRows: %{public}d", updatedRows);
    return E_OK;
}

int32_t MediaAssetsRdbOperations::SetPhotoCritical(int32_t fileId, int32_t photoRiskStatus, int32_t isCritical)
{
    MEDIA_INFO_LOG("SetPhotoCritical enter, fileId: %{public}d, photoRiskStatus: %{public}d, isCritical: %{public}d",
        fileId, photoRiskStatus, isCritical);
    CHECK_AND_RETURN_RET_LOG(fileId > 0, E_INVALID_VALUES, "invalid fileId");
    CHECK_AND_RETURN_RET_LOG(photoRiskStatus >= static_cast<int32_t>(PhotoRiskStatus::UNIDENTIFIED) &&
        photoRiskStatus <= static_cast<int32_t>(PhotoRiskStatus::REJECTED), E_INVALID_VALUES,
        "invalid photoRiskStatus: %{public}d", photoRiskStatus);
    CHECK_AND_RETURN_RET_LOG(isCritical == 0 || isCritical == 1, E_INVALID_VALUES,
        "invalid isCritical: %{public}d", isCritical);
    int32_t expectedCritical = (photoRiskStatus >= static_cast<int32_t>(PhotoRiskStatus::SUSPICIOUS)) ? 1 : 0;
    CHECK_AND_RETURN_RET_LOG(isCritical == expectedCritical, E_INVALID_VALUES,
        "isCritical does not match photoRiskStatus %{public}d, expected isCritical: %{public}d",
        photoRiskStatus, expectedCritical);

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_DB_FAIL, "Failed to get rdbStore.");
 
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_RISK_STATUS, photoRiskStatus);
    values.PutInt(PhotoColumn::PHOTO_IS_CRITICAL, isCritical);

    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    predicates.NotEqualTo(PhotoColumn::PHOTO_IS_SHARED, std::to_string(static_cast<int32_t>(PhotoSharedType::SHARED)));
        
    int32_t updatedRows = 0;
    int32_t ret = rdbStore->Update(updatedRows, values, predicates);
    if (ret != NativeRdb::E_OK || updatedRows <= 0) {
        MEDIA_ERR_LOG("SetPhotoCritical failed, ret: %{public}d, updatedRows: %{public}d", ret, updatedRows);
        return E_HAS_DB_ERROR;
    }
 
    MEDIA_INFO_LOG("SetPhotoCritical completed, updatedRows: %{public}d", updatedRows);
    return E_OK;
}

int32_t MediaAssetsRdbOperations::UpdateSupportedDeferredEffects(const int32_t fileId, const int32_t deferredEffects)
{
    // 更新一拍多得字段值
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    NativeRdb::ValuesBucket values;
    MEDIA_INFO_LOG("UpdateSupportedDeferredEffects, deferredEffects: %{public}d ", deferredEffects);
    values.PutInt(PhotoColumn::SUPPORTED_DEFERRED_EFFECTS, deferredEffects);

    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, E_DB_FAIL, "uniStore is nullptr! failed update for set album name");
    int32_t changedRows = E_ERR;
    auto ret = uniStore->Update(changedRows, values, predicates);
    if (ret != NativeRdb::E_OK || changedRows <= 0) {
        MEDIA_ERR_LOG("Update DB failed. ret: %{public}d changedRows: %{public}d", ret, changedRows);
        return E_HAS_DB_ERROR;
    }

    return changedRows;
}

int32_t MediaAssetsRdbOperations::UpdateDeferredEffectsStatus(const int32_t fileId, const int32_t deferredEffectStatus)
{
    // 更新一拍多得字段值
    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    NativeRdb::ValuesBucket values;
    MEDIA_INFO_LOG("UpdateDeferredEffectsStatus, deferredEffectStatus: %{public}d ", deferredEffectStatus);
    values.PutInt(PhotoColumn::DEFERRED_EFFECT_STATUS, deferredEffectStatus);

    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, E_DB_FAIL, "uniStore is nullptr! failed update for set album name");
    int32_t changedRows = E_ERR;
    auto ret = uniStore->Update(changedRows, values, predicates);
    if (ret != NativeRdb::E_OK || changedRows <= 0) {
        MEDIA_ERR_LOG("Update DB failed. ret: %{public}d changedRows: %{public}d", ret, changedRows);
        return E_HAS_DB_ERROR;
    }

    return changedRows;
}
} // namespace OHOS::Media
