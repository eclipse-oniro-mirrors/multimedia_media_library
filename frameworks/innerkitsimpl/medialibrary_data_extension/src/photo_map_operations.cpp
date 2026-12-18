/*
 * Copyright (C) 2023 Huawei Device Co., Ltd.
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
#define MLOG_TAG "PhotoMapOperation"

#include "photo_map_operations.h"

#include "accurate_common_data.h"
#include "analysis_album_accurate_refresh.h"
#include "media_analysis_helper.h"
#include "media_column.h"
#include "media_file_uri.h"
#include "media_file_utils.h"
#include "media_string_utils.h"
#include "medialibrary_album_operations.h"
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
#include "medialibrary_analysis_album_operations.h"
#endif
#include "medialibrary_asset_operations.h"
#include "medialibrary_db_const.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_errno.h"
#include "medialibrary_notify.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdb_helper.h"
#include "medialibrary_rdb_transaction.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unistore_manager.h"
#include "photo_album_column.h"
#include "photo_map_column.h"
#include "value_object.h"
#include "vision_column.h"
#include "rdb_utils.h"
#include "result_set_utils.h"
#include "vision_album_column.h"
#include "vision_face_tag_column.h"
#include "vision_image_face_column.h"
#include "vision_pet_face_column.h"
#include "vision_photo_map_column.h"
#include "dfx_manager.h"
#include "dfx_const.h"
#include "asset_accurate_refresh.h"
#include "refresh_business_name.h"
#include "medialibrary_analysis_album_operations.h"

namespace OHOS::Media {
using namespace std;
using namespace OHOS::NativeRdb;
using namespace OHOS::DataShare;

constexpr int32_t USER_OPERATION_MODIFYED = 1;
unordered_map<string, string> dateTypeSecondsMap = {
    {CONST_MEDIA_DATA_DB_DATE_ADDED_TO_SECOND, "CAST(P.date_added / 1000 AS BIGINT) AS date_added_s"},
    {CONST_MEDIA_DATA_DB_DATE_TRASHED_TO_SECOND, "CAST(P.date_trashed / 1000 AS BIGINT) AS date_trashed_s"},
    {CONST_MEDIA_DATA_DB_DATE_MODIFIED_TO_SECOND, "CAST(P.date_modified / 1000 AS BIGINT) AS date_modified_s"},
    {CONST_MEDIA_DATA_DB_DATE_TAKEN_TO_SECOND, "CAST(P.date_taken / 1000 AS BIGINT) AS date_taken_s"}
};

static int32_t InsertAnalysisAsset(const DataShareValuesBucket &value,
    std::shared_ptr<TransactionOperations> trans)
{
    CHECK_AND_RETURN_RET_LOG(trans != nullptr, -EINVAL, "transactionOperations is null");
    /**
     * Build insert sql:
     * INSERT INTO AnalysisPhotoMap (map_album, map_asset, order_position) SELECT
     * ?, ?, ?
     * WHERE
     *     (NOT EXISTS (SELECT * FROM AnalysisPhotoMap WHERE map_album = ? AND map_asset = ?))
     *     AND (EXISTS (SELECT file_id FROM Photos WHERE file_id = ?))
     *     AND (EXISTS (SELECT album_id FROM AnalysisAlbum WHERE album_id = ?));
     */
    static const std::string INSERT_MAP_SQL = "INSERT OR IGNORE INTO " + ANALYSIS_PHOTO_MAP_TABLE +
        " (" + PhotoMap::ALBUM_ID + ", " + PhotoMap::ASSET_ID + ", " + ORDER_POSITION + ") " +
        "SELECT ?, ?, ? WHERE " +
        "(NOT EXISTS (SELECT 1 FROM " + ANALYSIS_PHOTO_MAP_TABLE + " WHERE " +
            PhotoMap::ALBUM_ID + " = ? AND " + PhotoMap::ASSET_ID + " = ?)) " +
        "AND (EXISTS (SELECT 1 FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
            MediaColumn::MEDIA_ID + " = ?)) " +
        "AND (EXISTS (SELECT 1 FROM " + ANALYSIS_ALBUM_TABLE +
            " WHERE " + PhotoAlbumColumns::ALBUM_ID + " = ? ));";
    bool isValid = false;
    int32_t albumId = value.Get(PhotoMap::ALBUM_ID, isValid);
    CHECK_AND_RETURN_RET(isValid, -EINVAL);
    int32_t assetId = value.Get(PhotoMap::ASSET_ID, isValid);
    CHECK_AND_RETURN_RET(isValid, -EINVAL);
    const int defaultValue = -1;
    int32_t orderPosition = value.Get(ORDER_POSITION, isValid);
    if (!isValid) {
        orderPosition = defaultValue;
    }

    vector<ValueObject> bindArgs = { albumId, assetId, orderPosition, albumId, assetId, assetId, albumId};
    return trans->ExecuteForLastInsertedRowId(INSERT_MAP_SQL, bindArgs);
}

int32_t PhotoMapOperations::AddPhotoAssets(const vector<DataShareValuesBucket> &values)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        return E_HAS_DB_ERROR;
    }

    int32_t changedRows = 0;
    vector<int32_t> updateIds;
    if (!values.empty()) {
        bool isValid = false;
        int32_t albumId = values[0].Get(PhotoColumn::PHOTO_OWNER_ALBUM_ID, isValid);
        if (!isValid || albumId <= 0) {
            MEDIA_WARN_LOG("Ignore failure on get album id when add assets. isValid: %{public}d, albumId: %{public}d",
                isValid, albumId);
            return changedRows;
        }
        bool hidden = false;
        changedRows = MediaLibraryRdbUtils::UpdateOwnerAlbumId(rdbStore, values, updateIds, hidden);
        MediaLibraryRdbUtils::UpdateUserAlbumInternal(rdbStore, { to_string(albumId) }, false, !hidden);
        MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore, {
            to_string(PhotoAlbumSubType::IMAGE), to_string(PhotoAlbumSubType::VIDEO),
            to_string(PhotoAlbumSubType::FAVORITE), to_string(PhotoAlbumSubType::CLOUD_ENHANCEMENT)
        });

        MEDIA_INFO_LOG("AddPhotoAssets idToUpdateIndex size: %{public}zu", updateIds.size());
        if (!updateIds.empty()) {
            vector<string> idToUpdateIndex;
            for (size_t i = 0; i < updateIds.size(); i++) {
                idToUpdateIndex.push_back(to_string(updateIds[i]));
            }
            MediaAnalysisHelper::AsyncStartMediaAnalysisService(
                static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), idToUpdateIndex);
        }

        auto watch = MediaLibraryNotify::GetInstance();
        CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
        for (const auto &id : updateIds) {
            string notifyUri = PhotoColumn::PHOTO_URI_PREFIX + to_string(id);
            watch->Notify(MediaFileUtils::Encode(notifyUri), NotifyType::NOTIFY_ALBUM_ADD_ASSET, albumId);
            watch->Notify(MediaFileUtils::Encode(notifyUri), NotifyType::NOTIFY_ALBUM_ADD_ASSET,
                watch->GetAlbumIdBySubType(PhotoAlbumSubType::IMAGE));
            watch->Notify(MediaFileUtils::Encode(notifyUri), NotifyType::NOTIFY_ALBUM_ADD_ASSET,
                watch->GetAlbumIdBySubType(PhotoAlbumSubType::VIDEO));
            watch->Notify(MediaFileUtils::Encode(notifyUri), NotifyType::NOTIFY_ALBUM_ADD_ASSET,
                watch->GetAlbumIdBySubType(PhotoAlbumSubType::FAVORITE));
            watch->Notify(MediaFileUtils::Encode(notifyUri), NotifyType::NOTIFY_ADD);
        }
    }
    return changedRows;
}

static int32_t GetPortraitAlbumIds(const string &albumId, vector<string> &portraitAlbumIds)
{
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, E_HAS_DB_ERROR, "uniStore is nullptr! failed query album order");
    const std::string queryPortraitAlbumIds = "SELECT " + ALBUM_ID + " FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE " + GROUP_TAG + " IN(SELECT " + GROUP_TAG + " FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE " + ALBUM_ID + " = " + albumId + " AND " + ALBUM_SUBTYPE + " IN (" + to_string(PORTRAIT) +
        "," + to_string(PET) + ")) AND " + ALBUM_SUBTYPE + " = (SELECT " + ALBUM_SUBTYPE + " FROM " +
        ANALYSIS_ALBUM_TABLE + " WHERE " + ALBUM_ID + " = " + albumId + ")";
    auto resultSet = uniStore->QuerySql(queryPortraitAlbumIds);
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_DB_FAIL);
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        portraitAlbumIds.push_back(to_string(GetInt32Val(ALBUM_ID, resultSet)));
    }
    return E_OK;
}

int32_t PhotoMapOperations::AddHighlightPhotoAssets(const vector<DataShareValuesBucket> &values)
{
    MEDIA_INFO_LOG("Add highlight assets start");
    CHECK_AND_RETURN_RET(!values.empty(), E_DB_FAIL);

    bool isValid = false;
    int32_t albumId = values[0].Get(PhotoMap::ALBUM_ID, isValid);
    bool cond = (!isValid || albumId <= 0);
    CHECK_AND_RETURN_RET(!cond, E_DB_FAIL);

    MEDIA_INFO_LOG("Add highlight assets, id is %{public}d", albumId);
    vector<string> uris;
    std::vector<ValuesBucket> insertValues;
    std::vector<int32_t> photoIds;
    int32_t insertCount = 0;
    for (auto value : values) {
        bool isValidValue = false;
        std::string assetUri = value.Get(PhotoMap::ASSET_ID, isValidValue);
        if (MediaLibraryDataManagerUtils::IsNumber(MediaFileUri::GetPhotoId(assetUri))) {
            MEDIA_INFO_LOG("invalid photo id: %{public}s", MediaFileUri::GetPhotoId(assetUri).c_str());
            continue;
        }
        uris.push_back(assetUri);
        int32_t photoId = std::stoi(MediaFileUri::GetPhotoId(assetUri));
        DataShare::DataShareValuesBucket pair;
        pair.Put(PhotoMap::ALBUM_ID, albumId);
        pair.Put(PhotoMap::ASSET_ID, photoId);
        photoIds.emplace_back(photoId);
        insertCount++;
        ValuesBucket valueInsert = RdbDataShareAdapter::RdbUtils::ToValuesBucket(pair);
        insertValues.push_back(valueInsert);
    }

    int64_t outRowId = -1;
    int32_t ret = MediaLibraryRdbStore::BatchInsert(outRowId, ANALYSIS_PHOTO_MAP_TABLE, insertValues);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, ret, "Batch insert highlight assets fail, err = %{public}d", ret);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(rdbStore != nullptr, E_HAS_DB_ERROR);

    int32_t updateHighlight = MediaLibraryRdbUtils::UpdateHighlightPlayInfo(rdbStore, std::to_string(albumId));
    CHECK_AND_PRINT_LOG(updateHighlight >= 0, "Update highlight playinfo fail");

    AccurateRefresh::AnalysisAlbumAccurateRefresh albumRefresh;
    albumRefresh.CustomUpdateAlbumsWithDeltaCount(insertCount, std::vector<string>{to_string(albumId)});
    albumRefresh.NotifyAnalysisAssetChange(photoIds, AccurateRefresh::RDB_OPERATION_ADD_ANALYSIS);
    albumRefresh.Notify();
    MediaLibraryRdbUtils::UpdateAnalysisAlbumInternal(rdbStore, { to_string(albumId) });
    auto watch = MediaLibraryNotify::GetInstance();
    for (auto uri : uris) {
        watch->Notify(MediaFileUtils::Encode(uri), NotifyType::NOTIFY_ALBUM_ADD_ASSET, albumId);
    }
    return ret;
}

int32_t PhotoMapOperations::AddAnaLysisPhotoAssets(const vector<DataShareValuesBucket> &values)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(rdbStore != nullptr, E_HAS_DB_ERROR);
    if (values.empty()) {
        return 0;
    }
    std::shared_ptr<TransactionOperations> trans = make_shared<TransactionOperations>(__func__);
    int32_t changedRows = 0;
    int32_t err = NativeRdb::E_OK;
    std::function<int(void)> func = [&]()->int {
        for (const auto &value : values) {
            int ret =  InsertAnalysisAsset(value, trans);
            if (ret == E_HAS_DB_ERROR) {
                MEDIA_WARN_LOG("InsertAnalysisAsset for db error, changedRows now: %{public}d", changedRows);
                return ret;
            }
            if (ret > 0) {
                changedRows++;
            }
        }
        return NativeRdb::E_OK;
    };
    err = trans->RetryTrans(func);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "AddAnaLysisPhotoAssets: trans retry fail!, ret:%{public}d", err);

    bool isValid = false;
    std::vector<string> albumIdList;
    for (const auto &value : values) {
        int32_t albumId = value.Get(PhotoMap::ALBUM_ID, isValid);
        if (!isValid || albumId <= 0) {
            MEDIA_WARN_LOG("Ignore failure on get album id when add assets. isValid: %{public}d, albumId: %{public}d",
                isValid, albumId);
            continue;
        }
        albumIdList.push_back(to_string(albumId));
    }
    MediaLibraryRdbUtils::UpdateAnalysisAlbumInternal(rdbStore, albumIdList);
    return changedRows;
}


int32_t handleSqlParam(string &sqlParam, const vector<string> &assetsArray)
{
    CHECK_AND_RETURN_RET_LOG(!assetsArray.empty(), E_ERR, "assetsArray is empty ! ");
    for (size_t i = 0; i < assetsArray.size(); i++) {
        CHECK_AND_CONTINUE(MediaStringUtils::IsValidInteger(assetsArray[i]));
        sqlParam += assetsArray[i];
        if (i < assetsArray.size() - 1) {
            sqlParam +=",";
        }
    }
    CHECK_AND_RETURN_RET_LOG(!sqlParam.empty(), E_ERR, "sqlParam is empty ! ");
    return E_OK;
}

static int32_t QueryTagID(vector<string> albumIds, vector<string> &tagId,
    const string &targetAlbumId, bool isTargetAlbumId)
{
    MEDIA_INFO_LOG("QueryTagID begin ");
    string sql;
    if (isTargetAlbumId) {
        sql = "SELECT " + TAG_ID + " FROM " + ANALYSIS_ALBUM_TABLE + " WHERE " +
        ALBUM_ID + " = " + targetAlbumId;
    } else {
        string albumIdParams;
        CHECK_AND_RETURN_RET_LOG(handleSqlParam(albumIdParams, albumIds) == E_OK,
            E_ERR, "handleSqlParam QueryTagID fail ! ");
        sql = "SELECT " + TAG_ID + " FROM " + ANALYSIS_ALBUM_TABLE + " WHERE " +
        ALBUM_ID + " IN(" + albumIdParams + ")";
    }

    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, E_HAS_DB_ERROR, "uniStore is nullptr!");
    auto resultSet = uniStore->QuerySql(sql);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "resultSet is nullptr!");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        tagId.push_back(GetStringVal(TAG_ID, resultSet));
    }
    resultSet->Close();
    CHECK_AND_RETURN_RET_LOG(!tagId.empty(), E_ERR, "QueryTagID fail. tagId is empty ! ");
    return E_OK;
}

static int32_t GetSmartMoveSubtype(const string &albumId)
{
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(ALBUM_ID, albumId)->EqualTo(ALBUM_TYPE, to_string(SMART));
    auto result = MediaLibraryRdbStore::QueryWithFilter(predicates, {ALBUM_SUBTYPE});
    CHECK_AND_RETURN_RET(result != nullptr && result->GoToFirstRow() == E_OK, E_INVALID_VALUES);
    return GetInt32Val(ALBUM_SUBTYPE, result);
}

static int32_t ClassfiyAssets(const vector<string> &assetsArray, MergedAlbumInfo &mergedAlbumInfo)
{
    string allSourceAlbumIdsParam = "";
    string allTargetAlbumIdsParam = "";
    string allAssetParam = "";
    CHECK_AND_RETURN_RET_LOG(handleSqlParam(allSourceAlbumIdsParam, mergedAlbumInfo.sourceAlbumIds) == E_OK,
        E_ERR, "handleSqlParam allSourceAlbumIdsParam fail ! ");
    CHECK_AND_RETURN_RET_LOG(handleSqlParam(allTargetAlbumIdsParam, mergedAlbumInfo.targetAlbumIds) == E_OK,
        E_ERR, "handleSqlParam allTargetAlbumIdsParam fail ! ");
    CHECK_AND_RETURN_RET_LOG(handleSqlParam(allAssetParam, assetsArray) == E_OK,
        E_ERR, "handleSqlParam allAssetParam fail ! ");

    const std::string queryPortraitAlbumIds = "SELECT " + MAP_ASSET +
        " FROM ( SELECT " + MAP_ASSET + " FROM " + ANALYSIS_PHOTO_MAP_TABLE + " WHERE " + MAP_ALBUM +
        " IN(" + allSourceAlbumIdsParam + ") AND " + MAP_ASSET + " IN( " + allAssetParam + " ) " +
        " INTERSECT " +
        " SELECT " + MAP_ASSET + " FROM " + ANALYSIS_PHOTO_MAP_TABLE + " WHERE " + MAP_ALBUM +
        " IN(" + allTargetAlbumIdsParam + ") AND " + MAP_ASSET + " IN( " + allAssetParam + " )) ";
    auto uniStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(uniStore != nullptr, E_HAS_DB_ERROR, "uniStore is nullptr! ");
    auto resultSet = uniStore->QuerySql(queryPortraitAlbumIds);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "resultSet is nullptr! ");

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        mergedAlbumInfo.commonAssets.push_back(GetStringVal(MAP_ASSET, resultSet));
    }
    resultSet->Close();
    for (const auto &item : assetsArray) {
        if (find(mergedAlbumInfo.commonAssets.begin(),
        mergedAlbumInfo.commonAssets.end(), item) == mergedAlbumInfo.commonAssets.end()) {
            mergedAlbumInfo.unCommonAssets.push_back(item);
        }
    }
    return E_OK;
}


static int32_t HandleImageFaceMoveAsset(const string &albumId, const string &targetAlbumId,
    const vector<string> &assetIds, MergedAlbumInfo &mergedAlbumInfo)
{
    MEDIA_INFO_LOG("HandleImageFaceMoveAsset start");
    vector<string> targetTagId;
    vector<string> tagId;
    QueryTagID(mergedAlbumInfo.targetAlbumIds, targetTagId, targetAlbumId, true);
    QueryTagID(mergedAlbumInfo.sourceAlbumIds, tagId, albumId, false);

    NativeRdb::RdbPredicates rdbPredicate { VISION_IMAGE_FACE_TABLE };
    rdbPredicate.In(TAG_ID, tagId);
    rdbPredicate.And()->In(MediaColumn::MEDIA_ID, assetIds);
    ValuesBucket values;
    CHECK_AND_RETURN_RET_LOG(!targetTagId.empty(), E_ERR, "targetTagId is empty ! ");
    values.PutString(TAG_ID, targetTagId[0]);
    int32_t changedRows = -1;

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_RDB_STORE_NULL, "HandleImageFace Failed to get rdbStore.");
    rdbStore->Update(changedRows, values, rdbPredicate);
    return changedRows;
}

static int32_t HandlePetFaceMoveAsset(const string &albumId, const string &targetAlbumId,
    const vector<string> &assetIds, MergedAlbumInfo &mergedAlbumInfo)
{
    MEDIA_INFO_LOG("HandlePetFaceMoveAsset start");
    vector<string> targetTagId;
    vector<string> tagId;
    CHECK_AND_RETURN_RET_LOG(QueryTagID(mergedAlbumInfo.targetAlbumIds, targetTagId, targetAlbumId, true) == E_OK,
        E_ERR, "QueryTagID TargetTagId fail ! ");
    CHECK_AND_RETURN_RET_LOG(QueryTagID(mergedAlbumInfo.sourceAlbumIds, tagId, albumId, false) == E_OK,
        E_ERR, "QueryTagID TagId fail ! ");
    NativeRdb::RdbPredicates rdbPredicate { VISION_PET_FACE_TABLE };
    rdbPredicate.In(PET_TAG_ID, tagId);
    rdbPredicate.And()->In(FILE_ID, assetIds);
    ValuesBucket values;
    CHECK_AND_RETURN_RET_LOG(!targetTagId.empty(), E_ERR, "targetTagId is empty ! ");
    values.PutString(PET_TAG_ID, targetTagId[0]);
    int32_t changedRows = -1;
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_RDB_STORE_NULL, "HandlePetFace Failed to get rdbStore.");
    rdbStore->Update(changedRows, values, rdbPredicate);
    return changedRows;
}
static int32_t HandleAnalysisEditOperationMoveAsset(MergedAlbumInfo &mergedAlbumInfo)
{
    ValuesBucket value;
    int32_t changedRows = -1;

    NativeRdb::RdbPredicates rdbPredicate { ANALYSIS_ALBUM_TABLE };
    vector<string> updateAlbumIds = mergedAlbumInfo.sourceAlbumIds;
    for (auto idItem : mergedAlbumInfo.targetAlbumIds) {
        updateAlbumIds.emplace_back(idItem);
    }
    rdbPredicate.In(ALBUM_ID, updateAlbumIds);
    value.PutInt(EDIT_OPERATION, USER_OPERATION_MODIFYED);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    rdbStore->Update(changedRows, value, rdbPredicate);
    CHECK_AND_RETURN_RET_LOG(changedRows > 0, E_ERR, "EditOperationMoveAsset fail.row %{public}d ", changedRows);
    return changedRows;
}

static int32_t HandleCommonAsset(MergedAlbumInfo &mergedAlbumInfo)
{
    MEDIA_INFO_LOG("HandleCommonAsset start");
    vector<std::string> updateMapAlbumIds;
    int32_t deleteRow = -1;
    NativeRdb::RdbPredicates rdbPredicate { ANALYSIS_PHOTO_MAP_TABLE };
    rdbPredicate.In(MAP_ALBUM, mergedAlbumInfo.sourceAlbumIds);
    rdbPredicate.And()->In(MAP_ASSET, mergedAlbumInfo.commonAssets);
    deleteRow = MediaLibraryRdbStore::Delete(rdbPredicate);
    return deleteRow;
}

static int32_t UpdateSingleAlbum(const string &targetAlbumId, MergedAlbumInfo &mergedAlbumInfo)
{
    MEDIA_INFO_LOG("HandleUnCommonAsset UpdateSingleAlbum start");
    ValuesBucket value;
    int32_t changedRows = -1;
    NativeRdb::RdbPredicates rdbPredicate { ANALYSIS_PHOTO_MAP_TABLE };
    rdbPredicate.In(MAP_ALBUM, mergedAlbumInfo.sourceAlbumIds);
    rdbPredicate.And()->In(MAP_ASSET, mergedAlbumInfo.unCommonAssets);
    value.PutString(MAP_ALBUM, targetAlbumId);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_RDB_STORE_NULL,
        "UpdateSingleAlbum rdbStore is nullptr!");
    rdbStore->Update(changedRows, value, rdbPredicate);
    return changedRows;
}

static int32_t HandleUnCommonAsset(const string &targetAlbumId, MergedAlbumInfo &mergedAlbumInfo)
{
    MEDIA_INFO_LOG("HandleUnCommonAsset start");
    string albumIdsStr = "";
    string unCommonAssetsStr = "";
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_RDB_STORE_NULL, "RdbStore is nullptr!");
    CHECK_AND_RETURN_RET_LOG(handleSqlParam(albumIdsStr, mergedAlbumInfo.sourceAlbumIds) == E_OK,
        E_ERR, "handleSqlParam sourceAlbumIds fail!");
    CHECK_AND_RETURN_RET_LOG(handleSqlParam(unCommonAssetsStr, mergedAlbumInfo.unCommonAssets) == E_OK,
        E_ERR, "handleSqlParam unCommonAssets fail!");
    //单个相册直接更新
    if (mergedAlbumInfo.sourceAlbumIds.size() == 1) {
        CHECK_AND_RETURN_RET_LOG(UpdateSingleAlbum(targetAlbumId, mergedAlbumInfo) >= 0,
            E_ERR, "handleSqlParam unCommonAssets fail!");
        return E_OK;
    }
    // 合并相册创建事务 先增后删
    std::shared_ptr<TransactionOperations> trans = make_shared<TransactionOperations>(__func__);
    std::function<int(void)> func = [&]() -> int {
        const std::string insertAssetsIntoTargetAlbum =
            "INSERT OR IGNORE INTO AnalysisPhotoMap (map_album, map_asset, order_position) "
            "SELECT " + targetAlbumId + " AS map_album, map_asset, order_position "
            "FROM AnalysisPhotoMap WHERE map_album IN (" + albumIdsStr + ") AND map_asset IN ( " +
            unCommonAssetsStr + " );";
        CHECK_AND_RETURN_RET_LOG(trans->ExecuteSql(insertAssetsIntoTargetAlbum) == E_OK, E_ERR,
            "insertAssetsIntoTargetAlbum failed");
        const std::string cleanSourceAlbum =
            "DELETE FROM AnalysisPhotoMap WHERE map_album IN (" + albumIdsStr + ") AND map_asset IN ("
            + unCommonAssetsStr + ");";
        CHECK_AND_RETURN_RET_LOG(trans->ExecuteSql(cleanSourceAlbum) == E_OK, E_ERR,
            "cleanSourceAlbum failed");
        return E_OK;
    };
    CHECK_AND_RETURN_RET_LOG(trans->RetryTrans(func) == E_OK, E_ERR,
        "Failed to UpdateMergedAlbum");
    return E_OK;
}

static bool HavePortraitCover(const shared_ptr<MediaLibraryRdbStore>& rdbStore, const string targetAlbumId)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "rdbStore is nullptr! failed GetRdbStore");
    const std::string queryPortraitAlbumCoverUri = "SELECT " + COVER_URI + " FROM " +
        ANALYSIS_ALBUM_TABLE + " WHERE " + ALBUM_ID + " = " + targetAlbumId +
        " AND " + ALBUM_SUBTYPE + " = " + to_string(PORTRAIT) + " ;";
    auto resultSet = rdbStore->QuerySql(queryPortraitAlbumCoverUri);
    CHECK_AND_RETURN_RET(resultSet != nullptr, false);
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        std::string coverUri = GetStringVal(COVER_URI, resultSet);
        MEDIA_INFO_LOG("Get coverUri Success : %{public}s", MediaFileUtils::DesensitizeUri(coverUri).c_str());
        CHECK_AND_RETURN_RET_LOG(!coverUri.empty(), false, "Get coverUri is empty");
        return true;
    }
    return false;
}

static std::string GetBackupPortraitCoverUri(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const string &albumIds)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, "", "RdbStore is nullptr!");
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);

    // INNER JOIN AnalysisPhotoMap ON AnalysisPhotoMap.map_asset = Photos.file_id
    string anaPhotoMapAsset = ANALYSIS_PHOTO_MAP_TABLE + "." + MAP_ASSET;
    string photosFileId = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_ID;
    string clause = anaPhotoMapAsset + " = " + photosFileId;
    predicates.InnerJoin(ANALYSIS_PHOTO_MAP_TABLE)->On({ clause });

    // INNER JOIN AnalysisAlbum ON AnalysisAlbum.album_id = AnalysisPhotoMap.map_album
    string anaAlbumId = ANALYSIS_ALBUM_TABLE + "." + ALBUM_ID;
    string anaPhotoMapAlbum = ANALYSIS_PHOTO_MAP_TABLE + "." + MAP_ALBUM;
    clause = anaAlbumId + " = " + anaPhotoMapAlbum;
    predicates.InnerJoin(ANALYSIS_ALBUM_TABLE)->On({ clause });

    clause = "Photos.sync_status = 0 "
        "AND Photos.clean_flag = 0 "
        "AND Photos.date_trashed = 0 "
        "AND Photos.hidden = 0 "
        "AND Photos.time_pending = 0 "
        "AND Photos.is_temp = 0 "
        "AND Photos.burst_cover_level = 1 ";
    clause += "AND AnalysisAlbum.album_id IN ( " + albumIds + " )";
    predicates.SetWhereClause(clause);

    predicates.OrderByDesc(PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_DATE_ADDED);
    predicates.Limit(1);
    const string columnFileId = PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_ID;
    const string columnDisplayName = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_NAME;
    const string columnData = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_FILE_PATH;
    const vector<string> columns = { columnFileId, columnDisplayName, columnData };
    auto resultSet = rdbStore->QueryByStepWithoutCount(predicates, columns, true);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, "", "QueryByStepWithoutCount failed");
    int32_t err = resultSet->GoToFirstRow();
    CHECK_AND_RETURN_RET_LOG(err == E_OK, "", "GoToFirstRow failed");
    string filePath = GetStringVal(MediaColumn::MEDIA_FILE_PATH, resultSet);
    string fileId = GetStringVal(MediaColumn::MEDIA_ID, resultSet);
    string fileDisplayName = GetStringVal(MediaColumn::MEDIA_NAME, resultSet);
    string assetUri = MediaFileUri::GetPhotoUri(fileId, filePath, fileDisplayName);
    return assetUri;
}

static bool SetPortraitCoverByUri(const shared_ptr<MediaLibraryRdbStore>& rdbStore, string coverUri,
    const string albumIds, vector<string> targetAlbumIds)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "RdbStore is nullptr!");
    vector<int32_t> updateAlbumIds;
    for (const auto &albumId : targetAlbumIds) {
        CHECK_AND_CONTINUE(MediaStringUtils::IsValidInteger(albumId));
            updateAlbumIds.push_back(std::stoi(albumId));
    }
    std::string updateCoverUri = "UPDATE " + ANALYSIS_ALBUM_TABLE + " SET " + COVER_URI + " = '" + coverUri +
        "' WHERE " + ALBUM_ID + " IN ( " + albumIds + " ) AND " + ALBUM_SUBTYPE + " = " + to_string(PORTRAIT) + " ;";
    int32_t ret = MediaLibraryAnalysisAlbumOperations::UpdateAnalysisAlbum(std::vector<string>{updateCoverUri},
        updateAlbumIds);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, false, "UpdateCoverUri failed, ret = %{public}d", ret);
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, false, "Can not get MediaLibraryNotify Instance");
    for (int32_t albumId : updateAlbumIds) {
        watch->Notify(MediaFileUtils::GetUriByExtrConditions(
            PhotoAlbumColumns::ANALYSIS_ALBUM_URI_PREFIX, to_string(albumId)), NotifyType::NOTIFY_UPDATE);
    }
    return true;
}

static int32_t HandleAlbumMapMoveAsset(const string &targetAlbumId,
    const vector<string> &assetIds, MergedAlbumInfo &mergedAlbumInfo)
{
    if (!mergedAlbumInfo.commonAssets.empty()) {
        int32_t changedRows = HandleCommonAsset(mergedAlbumInfo);
        CHECK_AND_RETURN_RET_LOG(changedRows >= 0, E_ERR, "HandleCommonAsset fail ");
    }
    if (!mergedAlbumInfo.unCommonAssets.empty()) {
        int32_t changedRet = HandleUnCommonAsset(targetAlbumId, mergedAlbumInfo);
        CHECK_AND_RETURN_RET_LOG(changedRet == E_OK, E_ERR, "HandleUnCommonAsset fail ");
    }
    return E_OK;
}

static int32_t AccurateRefreshNotifyChangedAssets(const vector<string>& AddAssetsArray,
    const vector<string>& RemoveAssetsArray, const string &sourceAlbumId,
    const string &targetAlbumId)
{
    vector<int32_t> AddAssetIdIntegers;
    vector<int32_t> RemoveAssetIdIntegers;
    vector<string> RemoveAssetIdStrings;

    for (const auto &id : AddAssetsArray) {
        CHECK_AND_CONTINUE(MediaStringUtils::IsValidInteger(id));
        AddAssetIdIntegers.emplace_back(stoi(id));
        MEDIA_INFO_LOG("HandleAlbumMapMoveAsset add id = %{public}d", stoi(id));
    }

    for (const auto &id : RemoveAssetsArray) {
        CHECK_AND_CONTINUE(MediaStringUtils::IsValidInteger(id));
        RemoveAssetIdIntegers.emplace_back(stoi(id));
        RemoveAssetIdStrings.emplace_back(id);
        MEDIA_INFO_LOG("HandleAlbumMapMoveAsset removed id = %{public}d", stoi(id));
    }

    if (AddAssetIdIntegers.size() > 0) {
        AccurateRefresh::AnalysisAlbumAccurateRefresh AddAlbumRefresh;
        AddAlbumRefresh.CustomUpdateAlbumsWithDeltaCount(AddAssetIdIntegers.size(), std::vector<string>{targetAlbumId});
        AddAlbumRefresh.NotifyAnalysisAssetChange(AddAssetIdIntegers, AccurateRefresh::RDB_OPERATION_ADD_ANALYSIS);
        AddAlbumRefresh.Notify();
    }

    if (RemoveAssetIdIntegers.size() > 0) {
        AccurateRefresh::AnalysisAlbumAccurateRefresh RemoveAlbumRefresh;
        int32_t deltaCount = 0 - static_cast<int32_t>(RemoveAssetIdIntegers.size());
        RemoveAlbumRefresh.CustomUpdateAlbumsWithDeltaCount(deltaCount,
            std::vector<string>{sourceAlbumId}, RemoveAssetIdStrings);
        RemoveAlbumRefresh.NotifyAnalysisAssetChange(RemoveAssetIdIntegers,
            AccurateRefresh::RDB_OPERATION_REMOVE_ANALYSIS);
        RemoveAlbumRefresh.Notify();
    }

    return E_OK;
}

static int32_t DoSmartMovePetAssets(const string &albumId, const string &targetAlbumId,
    const vector<string> &assetIds, MergedAlbumInfo &mergedAlbumInfo)
{
    MEDIA_INFO_LOG("DoSmartMovePetAssets start albumId = %{public}s", targetAlbumId.c_str());
    int32_t changedPetFaceRows = HandlePetFaceMoveAsset(albumId, targetAlbumId, assetIds, mergedAlbumInfo);
    CHECK_AND_RETURN_RET_LOG(changedPetFaceRows >= 0, E_ERR, "HandlePetFaceMoveAsset fail ");

    int32_t changedAlbumMapRet = HandleAlbumMapMoveAsset(targetAlbumId, assetIds, mergedAlbumInfo);
    CHECK_AND_RETURN_RET_LOG(changedAlbumMapRet == E_OK, E_ERR, "HandleAlbumMapMoveAsset fail ");

    int32_t changedAnalysisAlbumRows = HandleAnalysisEditOperationMoveAsset(mergedAlbumInfo);
    CHECK_AND_RETURN_RET_LOG(changedAnalysisAlbumRows >= 0, E_ERR, "HandleAnalysisEditOperationMoveAsset fail ");
    CHECK_AND_RETURN_RET_LOG(
        AccurateRefreshNotifyChangedAssets(mergedAlbumInfo.unCommonAssets, assetIds, albumId, targetAlbumId) == E_OK,
        E_ERR, "AccurateRefreshNotifyChangedAssets fail");
    return E_OK;
}

int32_t DoSmartMoveAssets(const string &albumId, const string targetAlbumId,
    const vector<string> &assetIds, MergedAlbumInfo &mergedAlbumInfo)
{
    MEDIA_INFO_LOG("DoSmartMoveAssets start albumId = %{public}s", targetAlbumId.c_str());
    int32_t changedImageFaceRows = HandleImageFaceMoveAsset(albumId, targetAlbumId, assetIds, mergedAlbumInfo);
    CHECK_AND_RETURN_RET_LOG(changedImageFaceRows >= 0, E_ERR, "HandleImageFaceMoveAsset fail ");

    int32_t changedAlbumMapRet = HandleAlbumMapMoveAsset(targetAlbumId, assetIds, mergedAlbumInfo);
    CHECK_AND_RETURN_RET_LOG(changedAlbumMapRet == E_OK, E_ERR, "HandleAlbumMapMoveAsset fail ");

    int32_t changedAnalysisAlbumRows = HandleAnalysisEditOperationMoveAsset(mergedAlbumInfo);
    CHECK_AND_RETURN_RET_LOG(changedAnalysisAlbumRows >= 0, E_ERR, "HandleAnalysisEditOperationMoveAsset fail ");

    vector<string> updateMapAlbumIds = mergedAlbumInfo.sourceAlbumIds;
    for (auto idItem : mergedAlbumInfo.targetAlbumIds) {
        updateMapAlbumIds.emplace_back(idItem);
    }
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "GetRdbStore fail");
    CHECK_AND_RETURN_RET_LOG(
        AccurateRefreshNotifyChangedAssets(mergedAlbumInfo.unCommonAssets, assetIds, albumId, targetAlbumId) == E_OK,
        E_ERR, "AccurateRefreshNotifyChangedAssets fail");
    if (!HavePortraitCover(rdbStore, targetAlbumId)) {
        MEDIA_INFO_LOG("AlbumId = %{public}s do not have portrait cover", targetAlbumId.c_str());
        string albumIdsStr = "";
        CHECK_AND_RETURN_RET_LOG(handleSqlParam(albumIdsStr, mergedAlbumInfo.targetAlbumIds) == E_OK,
            E_ERR, "handleSqlParam targetAlbumIds fail ! ");
        std::string backupCoverUri = GetBackupPortraitCoverUri(rdbStore, albumIdsStr);
        CHECK_AND_RETURN_RET_LOG(!backupCoverUri.empty(), E_ERR, "GetBackupPortraitCoverUri fail");
        CHECK_AND_RETURN_RET_LOG(SetPortraitCoverByUri(rdbStore, backupCoverUri, albumIdsStr,
            mergedAlbumInfo.targetAlbumIds), E_ERR, "SetPortraitCoverByUri fail");
    }
    return E_OK;
}

int32_t NotifyChangedAssets(const vector<string> &AddAssetsArray, const vector<string> &RemoveAssetsArray,
    const string &sourceAlbumId, const string &targetAlbumId)
{
    auto watch = MediaLibraryNotify::GetInstance();
    CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
    for (size_t i = 0; i < AddAssetsArray.size(); i++) {
        CHECK_AND_CONTINUE(MediaStringUtils::IsValidInteger(AddAssetsArray[i]));
        std::string UpdateUri = PhotoColumn::PHOTO_URI_PREFIX + AddAssetsArray[i];
        watch->Notify(MediaFileUtils::Encode(UpdateUri),
            NotifyType::NOTIFY_ALBUM_ADD_ASSET, std::stoi(targetAlbumId));
    }
    for (size_t i = 0; i < RemoveAssetsArray.size(); i++) {
        CHECK_AND_CONTINUE(MediaStringUtils::IsValidInteger(RemoveAssetsArray[i]));
        std::string UpdateUri = PhotoColumn::PHOTO_URI_PREFIX + RemoveAssetsArray[i];
        watch->Notify(MediaFileUtils::Encode(UpdateUri),
            NotifyType::NOTIFY_ALBUM_DISMISS_ASSET, std::stoi(sourceAlbumId));
    }
    return E_OK;
}

int32_t PhotoMapOperations::SmartMoveAssets(const string &albumId,
    const string &targetAlbumId, const vector<std::string> &assetsArray)
{
    MEDIA_INFO_LOG("SmartMoveAssets start ");
    CHECK_AND_RETURN_RET_LOG(MediaStringUtils::IsValidInteger(albumId), E_ERR, "albumId is invail");
    CHECK_AND_RETURN_RET_LOG(MediaStringUtils::IsValidInteger(targetAlbumId), E_ERR, "targetAlbumId is invail");
    CHECK_AND_RETURN_RET(!assetsArray.empty(), E_INVALID_VALUES);
    for (const auto &asset : assetsArray) {
        CHECK_AND_RETURN_RET(MediaStringUtils::IsValidInteger(asset) && stoi(asset) > 0, E_INVALID_VALUES);
    }
    int32_t subtype = GetSmartMoveSubtype(albumId);
    CHECK_AND_RETURN_RET((subtype == PORTRAIT || subtype == PET) &&
        subtype == GetSmartMoveSubtype(targetAlbumId), E_INVALID_VALUES);
    MergedAlbumInfo mergedAlbumInfo;
    CHECK_AND_RETURN_RET(GetPortraitAlbumIds(albumId, mergedAlbumInfo.sourceAlbumIds) == E_OK, E_ERR);
    CHECK_AND_RETURN_RET(GetPortraitAlbumIds(targetAlbumId, mergedAlbumInfo.targetAlbumIds) == E_OK, E_ERR);
    const auto &sourceIds = mergedAlbumInfo.sourceAlbumIds;
    CHECK_AND_RETURN_RET(find(sourceIds.begin(), sourceIds.end(), targetAlbumId) == sourceIds.end(), E_INVALID_VALUES);
    CHECK_AND_RETURN_RET(ClassfiyAssets(assetsArray, mergedAlbumInfo) == E_OK, E_ERR);

    int32_t ret;
    if (subtype == PET) {
        ret = DoSmartMovePetAssets(albumId, targetAlbumId, assetsArray, mergedAlbumInfo);
    } else {
        ret = DoSmartMoveAssets(albumId, targetAlbumId, assetsArray, mergedAlbumInfo);
    }
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, E_ERR, "SmartMoveAssets Fail ");
    CHECK_AND_RETURN_RET_LOG(NotifyChangedAssets(mergedAlbumInfo.unCommonAssets, assetsArray,
        albumId, targetAlbumId) == E_OK, E_ERR, "NotifyChangedAssets Fail ");
    return ret;
}

static void GetDismissAssetsPredicates(NativeRdb::RdbPredicates &rdbPredicate, vector<string> &updateAlbumIds,
    PhotoAlbumSubType subtype, const string &albumId, const vector<string> &assetsArray)
{
    if (subtype == PhotoAlbumSubType::PORTRAIT || subtype == PhotoAlbumSubType::PET) {
        GetPortraitAlbumIds(albumId, updateAlbumIds);
        rdbPredicate.In(MAP_ALBUM, updateAlbumIds);
        rdbPredicate.And()->In(MAP_ASSET, assetsArray);
    } else {
        rdbPredicate.EqualTo(MAP_ALBUM, albumId);
        rdbPredicate.And()->In(MAP_ASSET, assetsArray);
        updateAlbumIds.push_back(albumId);
    }
}

static int32_t GetVisibleDismissAssetCount(const NativeRdb::RdbPredicates &mapPredicate)
{
    auto mapResultSet = MediaLibraryRdbStore::QueryWithFilter(mapPredicate, { PhotoMap::ASSET_ID });
    CHECK_AND_RETURN_RET_LOG(mapResultSet != nullptr, 0, "Query dismiss assets failed");

    vector<string> assetIds;
    while (mapResultSet->GoToNextRow() == NativeRdb::E_OK) {
        assetIds.emplace_back(to_string(GetInt32Val(PhotoMap::ASSET_ID, mapResultSet)));
    }
    mapResultSet->Close();
    CHECK_AND_RETURN_RET(!assetIds.empty(), 0);

    NativeRdb::RdbPredicates photoPredicate(PhotoColumn::PHOTOS_TABLE);
    photoPredicate.In(MediaColumn::MEDIA_ID, assetIds);
    photoPredicate.EqualTo(PhotoColumn::PHOTO_SYNC_STATUS,
        to_string(static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE)));
    photoPredicate.EqualTo(PhotoColumn::PHOTO_CLEAN_FLAG,
        to_string(static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN)));
    photoPredicate.EqualTo(MediaColumn::MEDIA_DATE_TRASHED, to_string(0));
    photoPredicate.EqualTo(MediaColumn::MEDIA_HIDDEN, to_string(0));
    photoPredicate.EqualTo(MediaColumn::MEDIA_TIME_PENDING, to_string(0));
    photoPredicate.EqualTo(PhotoColumn::PHOTO_IS_TEMP, to_string(0));
    photoPredicate.EqualTo(PhotoColumn::PHOTO_IS_SHARED, to_string(0));
    photoPredicate.EqualTo(PhotoColumn::PHOTO_BURST_COVER_LEVEL,
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)));

    auto photoResultSet = MediaLibraryRdbStore::QueryWithFilter(photoPredicate, { MediaColumn::MEDIA_ID });
    CHECK_AND_RETURN_RET_LOG(photoResultSet != nullptr, 0, "Query visible dismiss assets failed");
    int32_t visibleAssetCount = 0;
    int32_t ret = photoResultSet->GetRowCount(visibleAssetCount);
    photoResultSet->Close();
    CHECK_AND_RETURN_RET(ret == NativeRdb::E_OK, 0);
    return visibleAssetCount;
}

static int32_t DoDismissAssetsForGroupPhoto(const string &albumId, const vector<string> &assetIds)
{
    int32_t deleteRow = 0;
    vector<int32_t> assetIdIntegers;
    for (auto id : assetIds) {
        CHECK_AND_CONTINUE(MediaLibraryDataManagerUtils::IsNumber(id));
        assetIdIntegers.emplace_back(stoi(id));
    }
    NativeRdb::RdbPredicates mapTablePredicate { ANALYSIS_PHOTO_MAP_TABLE };
    mapTablePredicate.EqualTo(MAP_ALBUM, albumId);
    mapTablePredicate.And()->In(MAP_ASSET, assetIds);
    int32_t visibleDeleteCount = GetVisibleDismissAssetCount(mapTablePredicate);
    deleteRow = MediaLibraryRdbStore::Delete(mapTablePredicate);
    if (deleteRow != 0 && visibleDeleteCount > 0 && MediaLibraryDataManagerUtils::IsNumber(albumId)) {
        AccurateRefresh::AnalysisAlbumAccurateRefresh albumRefresh;
        albumRefresh.CustomUpdateAlbumsWithDeltaCount(0 - visibleDeleteCount, std::vector<string>{albumId}, assetIds);
        albumRefresh.NotifyAnalysisAssetChange(assetIdIntegers, AccurateRefresh::RDB_OPERATION_REMOVE_ANALYSIS);
        albumRefresh.Notify();
    }
    return deleteRow;
}

static int32_t DismissPetAssetsInTrans(const shared_ptr<TransactionOperations> &trans,
    const RdbPredicates &mapPredicate, const vector<string> &tagIds, const vector<string> &mappedAssetIds)
{
    RdbPredicates facePredicate(VISION_PET_FACE_TABLE);
    facePredicate.In(PET_TAG_ID, tagIds)->In(FILE_ID, mappedAssetIds);
    ValuesBucket values;
    values.PutString(PET_TAG_ID, "-3");
    int32_t changedRows = 0;
    int32_t ret = trans->Update(changedRows, values, facePredicate);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    vector<NativeRdb::ValueObject> args;
    for (const auto &arg : mapPredicate.GetWhereArgs()) {
        args.emplace_back(arg);
    }
    ret = trans->ExecuteSql("DELETE FROM " + ANALYSIS_PHOTO_MAP_TABLE + " WHERE " +
        mapPredicate.GetWhereClause(), args);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    return E_OK;
}
static int32_t DismissPetAssets(const string &albumId, const vector<string> &assetIds)
{
    vector<string> albumIds;
    CHECK_AND_RETURN_RET(GetPortraitAlbumIds(albumId, albumIds) == E_OK && !albumIds.empty(), E_INVALID_VALUES);
    vector<string> tagIds;
    CHECK_AND_RETURN_RET(QueryTagID(albumIds, tagIds, albumId, false) == E_OK && !tagIds.empty(),
        E_HAS_DB_ERROR);
    RdbPredicates mapPredicate(ANALYSIS_PHOTO_MAP_TABLE);
    mapPredicate.In(MAP_ALBUM, albumIds)->In(MAP_ASSET, assetIds);
    auto maps = MediaLibraryRdbStore::QueryWithFilter(mapPredicate, { MAP_ASSET });
    CHECK_AND_RETURN_RET(maps != nullptr, E_HAS_DB_ERROR);
    int32_t mappedRows = 0;
    CHECK_AND_RETURN_RET(maps->GetRowCount(mappedRows) == E_OK, E_HAS_DB_ERROR);
    vector<string> mappedAssetIds;
    unordered_set<string> mappedAssetSet;
    while (maps->GoToNextRow() == NativeRdb::E_OK) {
        const string id = to_string(GetInt32Val(MAP_ASSET, maps));
        if (mappedAssetSet.insert(id).second) {
            mappedAssetIds.emplace_back(id);
        }
    }
    maps->Close();
    CHECK_AND_RETURN_RET(mappedRows > 0, mappedRows);
    int32_t visibleCount = GetVisibleDismissAssetCount(mapPredicate);

    auto trans = make_shared<TransactionOperations>(__func__);
    std::function<int32_t(void)> update = [&]() -> int32_t {
        return DismissPetAssetsInTrans(trans, mapPredicate, tagIds, mappedAssetIds);
    };
    int32_t ret = trans->RetryTrans(update);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    vector<int32_t> fileIds;
    for (const auto &assetId : mappedAssetIds) {
        fileIds.emplace_back(stoi(assetId));
    }
    AccurateRefresh::AnalysisAlbumAccurateRefresh refresh;
    CHECK_AND_RETURN_RET(refresh.CustomUpdateAlbumsWithDeltaCount(-visibleCount, albumIds, mappedAssetIds) == E_OK,
        E_HAS_DB_ERROR);
    refresh.NotifyAnalysisAssetChange(fileIds, AccurateRefresh::RDB_OPERATION_REMOVE_ANALYSIS);
    refresh.Notify();
    return mappedRows;
}
int32_t DoDismissAssets(int32_t subtype, const string &albumId, const vector<string> &assetIds)
{
    if (subtype == PhotoAlbumSubType::PET) {
        CHECK_AND_RETURN_RET(GetSmartMoveSubtype(albumId) == PET, E_INVALID_VALUES);
        for (const auto &assetId : assetIds) {
            CHECK_AND_RETURN_RET(MediaStringUtils::IsValidInteger(assetId) && stoi(assetId) > 0, E_INVALID_VALUES);
        }
        return DismissPetAssets(albumId, assetIds);
    }
    vector<int32_t> assetIdIntegers;
    for (auto id : assetIds) {
        CHECK_AND_CONTINUE(MediaLibraryDataManagerUtils::IsNumber(id));
        assetIdIntegers.emplace_back(stoi(id));
    }
    if (subtype == PhotoAlbumSubType::GROUP_PHOTO || subtype == PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO ||
        subtype == PhotoAlbumSubType::PET_GROUP_PHOTO) {
        return DoDismissAssetsForGroupPhoto(albumId, assetIds);
    }

    if (subtype == PhotoAlbumSubType::HIGHLIGHT || subtype == PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS) {
        auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        if (rdbStore == nullptr) {
            MEDIA_ERR_LOG("RdbStore is nullptr");
        } else {
            int32_t updateHighlight = MediaLibraryRdbUtils::UpdateHighlightPlayInfo(rdbStore, albumId);
            CHECK_AND_PRINT_LOG(updateHighlight >= 0, "Update highlight playinfo fail");
        }
    }
    vector<string> updateAlbumIds;
    NativeRdb::RdbPredicates rdbPredicate { ANALYSIS_PHOTO_MAP_TABLE };
    GetDismissAssetsPredicates(rdbPredicate, updateAlbumIds,
        static_cast<PhotoAlbumSubType>(subtype), albumId, assetIds);
    int32_t visibleDeleteCount = GetVisibleDismissAssetCount(rdbPredicate);
    int32_t deleteRow = MediaLibraryRdbStore::Delete(rdbPredicate);
    if (deleteRow <= 0) {
        return deleteRow;
    }

    CHECK_AND_RETURN_RET(visibleDeleteCount > 0, deleteRow);
    AccurateRefresh::AnalysisAlbumAccurateRefresh albumRefresh;
    albumRefresh.CustomUpdateAlbumsWithDeltaCount(0 - visibleDeleteCount, std::vector<string>{albumId}, assetIds);
    albumRefresh.NotifyAnalysisAssetChange(assetIdIntegers, AccurateRefresh::RDB_OPERATION_REMOVE_ANALYSIS);
    albumRefresh.Notify();
    return deleteRow;
}

int32_t PhotoMapOperations::DismissAssets(NativeRdb::RdbPredicates &predicates)
{
    vector<string> whereArgsUri = predicates.GetWhereArgs();
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(predicates);
    
    const vector<string> &whereArgsId = predicates.GetWhereArgs();
    if (whereArgsId.size() == 0 || whereArgsUri.size() == 0) {
        MEDIA_ERR_LOG("No fileAsset to delete");
        return E_INVALID_ARGUMENTS;
    }
    string strAlbumId = whereArgsId[0];
    if (strAlbumId.empty()) {
        MEDIA_ERR_LOG("Failed to get albumId");
        return E_INVALID_ARGUMENTS;
    }

    int32_t albumId = atoi(strAlbumId.c_str());
    if (albumId <= 0) {
        MEDIA_WARN_LOG("Ignore failure on get album id when remove assets, album updating would be lost");
        return E_INVALID_ARGUMENTS;
    }
    string strSubtype = whereArgsId[whereArgsId.size() - 1];
    int32_t subtype = atoi(strSubtype.c_str());
    if (subtype != PhotoAlbumSubType::CLASSIFY && subtype != PhotoAlbumSubType::PORTRAIT &&
        subtype != PhotoAlbumSubType::GROUP_PHOTO && subtype != PhotoAlbumSubType::HIGHLIGHT &&
        subtype != PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS &&
        subtype != PhotoAlbumSubType::GEOGRAPHY_CITY && subtype != PhotoAlbumSubType::PET &&
        subtype != PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO &&
        subtype != PhotoAlbumSubType::PET_GROUP_PHOTO) {
        MEDIA_ERR_LOG("Invalid album subtype: %{public}d", subtype);
        return E_INVALID_ARGUMENTS;
    }

    vector<string> assetsArray;
    for (size_t i = 1; i < whereArgsId.size() - 1; i++) {
        assetsArray.push_back(whereArgsId[i]);
    }

    int32_t deleteRow = DoDismissAssets(subtype, strAlbumId, assetsArray);
    if (deleteRow > 0) {
        auto watch = MediaLibraryNotify::GetInstance();
        CHECK_AND_RETURN_RET_LOG(watch != nullptr, E_ERR, "Can not get MediaLibraryNotify Instance");
        for (size_t i = 1; i < whereArgsUri.size() - 1; i++) {
            watch->Notify(MediaFileUtils::Encode(whereArgsUri[i]), NotifyType::NOTIFY_ALBUM_DISMISS_ASSET, albumId);
        }
    }
    return deleteRow;
}

int32_t PhotoMapOperations::RemovePhotoAssets(RdbPredicates &predicates)
{
    std::vector<std::string> uriWhereArgs = predicates.GetWhereArgs();
    int32_t deleteRow = 0;
    CHECK_AND_RETURN_RET_LOG(!uriWhereArgs.empty(), deleteRow, "Remove photo assets failed: args is empty");
    MediaLibraryRdbHelper::ReplacePredicatesUriToId(predicates);
    std::vector<std::string> idWhereArgs = predicates.GetWhereArgs();
    CHECK_AND_RETURN_RET_LOG(!idWhereArgs.empty(), E_OK, "Remove photo assets failed: id args is empty");
    std::string strAlbumId = idWhereArgs[0];
    int32_t albumId = atoi(strAlbumId.c_str());
    CHECK_AND_WARN_LOG(albumId > 0, "Invalid album Id: %{public}s", strAlbumId.c_str());
    idWhereArgs.erase(idWhereArgs.begin());
    if (idWhereArgs.empty()) {
        MEDIA_WARN_LOG("No photo assets to remove");
        return deleteRow;
    }

    MEDIA_INFO_LOG("Remove %{public}zu photo assets from album %{public}d", idWhereArgs.size(), albumId);

    RdbPredicates predicatesPhotos(PhotoColumn::PHOTOS_TABLE);
    predicatesPhotos.In(MediaColumn::MEDIA_ID, idWhereArgs);
    AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::REMOTE_ASSETS_BUSSINESS_NAME);
    MediaLibraryPhotoOperations::UpdateSourcePath(idWhereArgs);
    ValuesBucket values;
    values.Put(MediaColumn::MEDIA_DATE_TRASHED, MediaFileUtils::UTCTimeMilliSeconds());
    assetRefresh.Update(deleteRow, values, predicatesPhotos);
    CHECK_AND_RETURN_RET_LOG(deleteRow > 0, E_HAS_DB_ERROR,
        "Update Removed Asset to Trash failed, ret: %{public}d", deleteRow);

    assetRefresh.RefreshAlbum();

    uriWhereArgs.erase(uriWhereArgs.begin());
    MediaAnalysisHelper::StartMediaAnalysisServiceAsync(
        static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), uriWhereArgs);

    auto watch = MediaLibraryNotify::GetInstance();
    if (watch != nullptr) {
        int trashAlbumId = watch->GetAlbumIdBySubType(PhotoAlbumSubType::TRASH);
        CHECK_AND_PRINT_LOG(trashAlbumId > 0,
            "Trash album id error: %{public}d, trash album notification unavailable", trashAlbumId);
        for (size_t i = 0; i < uriWhereArgs.size(); i++) {
            watch->Notify(MediaFileUtils::Encode(uriWhereArgs[i]), NotifyType::NOTIFY_REMOVE);
            watch->Notify(MediaFileUtils::Encode(uriWhereArgs[i]), NotifyType::NOTIFY_ALBUM_REMOVE_ASSET, albumId);
            watch->Notify(MediaFileUtils::Encode(uriWhereArgs[i]), NotifyType::NOTIFY_ALBUM_ADD_ASSET, trashAlbumId);
        }
    } else {
        MEDIA_ERR_LOG("Failed to get notify instance, notification unavailable");
    }
    assetRefresh.Notify();

    DfxManager::GetInstance()->HandleDeleteBehavior(DfxType::ALBUM_REMOVE_PHOTOS, deleteRow, uriWhereArgs);
    return deleteRow;
}

bool IsQueryGroupPhotoAlbumAssets(const string &albumId, string &tagId, int32_t &isRemoved)
{
    bool cond = (albumId.empty() || !MediaLibraryDataManagerUtils::IsNumber(albumId));
    CHECK_AND_RETURN_RET(!cond, false);
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, albumId);
    vector<string> columns = {PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumColumns::ALBUM_SUBTYPE, TAG_ID, IS_REMOVED};
    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(predicates, columns);
    cond = (resultSet == nullptr || resultSet->GoToFirstRow() != E_OK);
    CHECK_AND_RETURN_RET(!cond, false);

    int32_t albumType = GetInt32Val(PhotoAlbumColumns::ALBUM_TYPE, resultSet);
    int32_t albumSubtype = GetInt32Val(PhotoAlbumColumns::ALBUM_SUBTYPE, resultSet);
    tagId = GetStringVal(TAG_ID, resultSet);
    isRemoved = GetInt32Val(IS_REMOVED, resultSet);
    return albumType == PhotoAlbumType::SMART && albumSubtype == PhotoAlbumSubType::GROUP_PHOTO;
}

shared_ptr<OHOS::NativeRdb::ResultSet> QueryGroupPhotoAlbumAssets(const string &albumId, const string &tagId,
    const vector<string> &columns)
{
    string strColumns;
    for (size_t i = 0; i < columns.size(); i++) {
        string column = columns[i];
        if (dateTypeSecondsMap.find(column) != dateTypeSecondsMap.end()) {
            strColumns.append(dateTypeSecondsMap[column]);
        } else {
            strColumns.append("P." + column);
        }
        if (i != columns.size() - 1) {
            strColumns.append(", ");
        }
    }
    string strTags = "'";
    int32_t albumTagCount = 1;
    for (char c : tagId) {
        if (c == ',') {
            strTags.append("', '");
            albumTagCount++;
        } else {
            strTags.push_back(c);
        }
    }
    strTags.append("'");
    string sql = "SELECT " + strColumns + " FROM " + VISION_IMAGE_FACE_TABLE + " F INNER JOIN " +
        ANALYSIS_ALBUM_TABLE + " AA ON F." + TAG_ID + " = AA." + TAG_ID + " AND AA." + GROUP_TAG + " IN (" + strTags +
        ") INNER JOIN " + ANALYSIS_PHOTO_MAP_TABLE + " ON " + MAP_ALBUM + " = AA." + PhotoAlbumColumns::ALBUM_ID +
        " AND " + MAP_ASSET + " = F." + MediaColumn::MEDIA_ID + " INNER JOIN " + PhotoColumn::PHOTOS_TABLE +
        " P ON P." + MediaColumn::MEDIA_ID + " = F." + MediaColumn::MEDIA_ID + " AND " +
        MediaColumn::MEDIA_DATE_TRASHED + " = 0 AND " + PhotoColumn::PHOTO_IS_TEMP + " = 0 AND " +
        PhotoColumn::PHOTO_BURST_COVER_LEVEL + " = 1 AND " + MediaColumn::MEDIA_HIDDEN + " = 0 AND " +
        MediaColumn::MEDIA_TIME_PENDING + " = 0 GROUP BY P." + MediaColumn::MEDIA_ID +
        " HAVING COUNT(" + GROUP_TAG + ") = " + TOTAL_FACES + " AND " +
        " COUNT(DISTINCT " + GROUP_TAG +") = " + to_string(albumTagCount) + ";";
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, nullptr, "rdbstore is nullptr");
    return rdbStore->QuerySql(sql);
}
shared_ptr<OHOS::NativeRdb::ResultSet> PhotoMapOperations::QueryPhotoAssets(const RdbPredicates &rdbPredicate,
    const vector<string> &columns)
{
    if (rdbPredicate.GetWhereArgs().size() <= 0) {
        return nullptr;
    }
    return MediaLibraryRdbStore::QueryWithFilter(rdbPredicate, columns);
}
} // namespace OHOS::Media
