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

#define MLOG_TAG "MediaAlbumsService"

#include "media_albums_service.h"

#include <string>
#include <map>
#include <sys/stat.h>
#include <cerrno>

#include "analysis_album_attribute_dispatcher.h"
#include "analysis_album_attribute_request_utils.h"
#include "medialibrary_album_operations.h"
#include "media_albums_rdb_operations.h"
#include "media_cloud_permission_check.h"
#include "media_log.h"
#include "media_library_error_code.h"
#include "media_pure_file_utils.h"
#include "media_path_utils.h"
#include "media_string_utils.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_errno.h"
#include "medialibrary_notify.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_kvstore.h"
#include "photo_album_column.h"
#include "settings_data_manager.h"
#include "media_file_utils.h"
#include "hi_audit.h"
#include "result_set_utils.h"
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
#include "medialibrary_analysis_album_operations.h"
#endif
#include "photo_map_operations.h"
#include "medialibrary_common_utils.h"
#include "medialibrary_business_code.h"
#include "medialibrary_client_errno.h"
#include "medialibrary_data_manager_utils.h"
#include "rdb_utils.h"
#include "medialibrary_rdb_utils.h"
#include "photo_map_column.h"
#include "permission_utils.h"
#include "album_operation_uri.h"
#include "datashare_result_set.h"
#include "userfile_manager_types.h"
#include "medialibrary_photo_operations.h"
#include "rdb_predicates.h"
#include "dfx_refresh_manager.h"
#include "media_file_utils.h"
#include "refresh_business_name.h"
#include "media_old_albums_column.h"
#include "medialibrary_unistore_manager.h"
#include "vision_photo_map_column.h"
#include "location_column.h"
#include "medialibrary_notify_new.h"
#include "medialibrary_restore.h"
#include "medialibrary_meta_recovery.h"
#include "parameters.h"
#include "singleton.h"
#include "app_mgr_client.h"
#include "cloud_media_retain_smart_data.h"
#include "get_share_album_member_vo.h"
#include "share_member_column.h"

using namespace std;
using namespace OHOS::RdbDataShareAdapter;

namespace OHOS::Media {
static bool QueryAnalysisAlbumTypeById(const std::string &albumId, int32_t &albumType, int32_t &albumSubType)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "rdbStore is nullptr");

    NativeRdb::RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, albumId);
    vector<string> columns = { PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumColumns::ALBUM_SUBTYPE };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, false, "query resultSet is nullptr");
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Analysis album id %{public}s is not exist", albumId.c_str());
        resultSet->Close();
        return false;
    }
    albumType = get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_TYPE,
        resultSet, TYPE_INT32));
    albumSubType = get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_SUBTYPE,
        resultSet, TYPE_INT32));
    resultSet->Close();
    return true;
}

static std::shared_ptr<PhotoAlbum> BuildAnalysisAlbumTarget(const ChangeRequestOperateAlbumAttributeDto &dto)
{
    CHECK_AND_RETURN_RET_LOG(!dto.albumId.empty() && MediaLibraryDataManagerUtils::IsNumber(dto.albumId), nullptr,
        "invalid albumId: %{public}s", dto.albumId.c_str());
    int32_t albumType = 0;
    int32_t albumSubType = 0;
    CHECK_AND_RETURN_RET_LOG(QueryAnalysisAlbumTypeById(dto.albumId, albumType, albumSubType), nullptr,
        "analysis album not exist, albumId: %{public}s", dto.albumId.c_str());
    auto photoAlbum = std::make_shared<PhotoAlbum>();
    photoAlbum->SetAlbumId(std::atoi(dto.albumId.c_str()));
    photoAlbum->SetPhotoAlbumType(static_cast<PhotoAlbumType>(albumType));
    photoAlbum->SetPhotoAlbumSubType(static_cast<PhotoAlbumSubType>(albumSubType));
    return photoAlbum;
}

static std::shared_ptr<PhotoAlbum> BuildAnalysisAlbumTarget(const AnalysisAlbumGetAttributeDto &dto)
{
    auto photoAlbum = std::make_shared<PhotoAlbum>();
    CHECK_AND_RETURN_RET_LOG(photoAlbum != nullptr, nullptr, "failed to create photoAlbum");
    photoAlbum->SetAlbumId(dto.albumId);
    photoAlbum->SetPhotoAlbumType(static_cast<PhotoAlbumType>(dto.albumType));
    photoAlbum->SetPhotoAlbumSubType(static_cast<PhotoAlbumSubType>(dto.albumSubType));
    return photoAlbum;
}

MediaAlbumsService &MediaAlbumsService::GetInstance()
{
    static MediaAlbumsService service;
    return service;
}

int32_t CheckNoShareAlbumInDeleteList(const std::vector<std::string> &albumIds)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "rdbStore is nullptr");

    NativeRdb::RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.In(PhotoAlbumColumns::ALBUM_ID, albumIds);
    vector<string> columns = {PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_TYPE,
        PhotoAlbumColumns::ALBUM_SUBTYPE};
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "query resultSet is nullptr");

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t albumType = get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_TYPE,
            resultSet, TYPE_INT32));
        int32_t albumSubType = get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_SUBTYPE,
            resultSet, TYPE_INT32));
        if (PhotoAlbum::IsShareAlbum(static_cast<PhotoAlbumType>(albumType),
            static_cast<PhotoAlbumSubType>(albumSubType))) {
            MEDIA_ERR_LOG("DeletePhotoAlbums contains share album, albumType=%{public}d, "
                "albumSubType=%{public}d", albumType, albumSubType);
            resultSet->Close();
            return E_INVALID_VALUES;
        }
    }
    resultSet->Close();
    return E_OK;
}

int32_t MediaAlbumsService::DeletePhotoAlbums(const std::vector<std::string> &albumIds)
{
    int32_t ret = CheckNoShareAlbumInDeleteList(albumIds);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("DeletePhotoAlbums reject share album, ret=%{public}d", ret);
        return E_SHARE_ALBUM_NOT_SUPPORT_PARAM_INVALID;
    }
    NativeRdb::RdbPredicates rdbPredicate(PhotoAlbumColumns::TABLE);
    rdbPredicate.In(PhotoAlbumColumns::ALBUM_ID, albumIds);
    return MediaLibraryAlbumOperations::DeletePhotoAlbum(rdbPredicate);
}

int32_t MediaAlbumsService::SetShareAlbumName(const SetShareAlbumNameReqBody &reqBody)
{
    return MediaLibraryAlbumOperations::SetShareAlbumName(reqBody.albumId, reqBody.owner, reqBody.albumName);
}

int32_t MediaAlbumsService::DeleteSharePhotoAlbums(const std::string &owner, const std::vector<int32_t> &albumIds)
{
    return MediaLibraryAlbumOperations::DeleteSharePhotoAlbum(owner, albumIds);
}

int32_t MediaAlbumsService::CreatePhotoAlbum(const std::string& albumName)
{
    NativeRdb::ValuesBucket value;
    value.PutString(PhotoAlbumColumns::ALBUM_NAME, albumName);
    MediaLibraryCommand cmd(OperationObject::PHOTO_ALBUM, OperationType::CREATE, value);
    return MediaLibraryAlbumOperations::HandlePhotoAlbumOperations(cmd);
}

int32_t MediaAlbumsService::SetPortraitAlbumName(const ChangeRequestSetAlbumNameDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_NAME, dto.albumName);
    return MediaLibraryAlbumOperations::SetAlbumName(values, predicates);
}

int32_t MediaAlbumsService::SetPetAlbumName(const ChangeRequestSetAlbumNameDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_NAME, dto.albumName);
    return MediaLibraryAlbumOperations::SetPetAlbumName(values, predicates);
}

int32_t MediaAlbumsService::SetGroupAlbumName(const ChangeRequestSetAlbumNameDto& dto)
{
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_NAME, dto.albumName);
    return MediaLibraryAnalysisAlbumOperations::SetGroupAlbumName(values, predicates);
#else
    MEDIA_ERR_LOG("analysis data not support");
    return E_ERR;
#endif
}

int32_t MediaAlbumsService::SetHighlightAlbumName(const ChangeRequestSetAlbumNameDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_NAME, dto.albumName);
    return MediaLibraryAlbumOperations::SetHighlightAlbumName(values, predicates);
}

int32_t MediaAlbumsService::RenameUserAlbum(const string& albumId, const string &newAlbumName)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, albumId);
    values.Put(PhotoAlbumColumns::ALBUM_NAME, newAlbumName);
    return MediaLibraryAlbumOperations::HandleSetAlbumNameRequest(values, predicates);
}

int32_t MediaAlbumsService::ChangeRequestSetAlbumName(const ChangeRequestSetAlbumNameDto& dto)
{
    switch (dto.albumSubtype) {
        case PhotoAlbumSubType::PORTRAIT:
            return SetPortraitAlbumName(dto);
        case PhotoAlbumSubType::PET:
            return SetPetAlbumName(dto);
        case PhotoAlbumSubType::GROUP_PHOTO:
        case PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO:
        case PhotoAlbumSubType::PET_GROUP_PHOTO:
            return SetGroupAlbumName(dto);
        case PhotoAlbumSubType::HIGHLIGHT:
        case PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS:
            return SetHighlightAlbumName(dto);
        default:
            break;
    }
    return RenameUserAlbum(dto.albumId, dto.albumName);
}

int32_t MediaAlbumsService::ChangeRequestOperateAlbumAttribute(const ChangeRequestOperateAlbumAttributeDto &dto)
{
    if (dto.attr == ALBUM_ATTR_HIDDEN) {
        CHECK_AND_RETURN_RET_LOG(dto.type == ANALYSIS_ALBUM_OP_UPDATE, E_INVALID_VALUES,
            "only update operation support set hidden attribute");
        CHECK_AND_RETURN_RET_LOG(dto.values.size() == ALBUM_MAX_HIDDEN_COUNT, E_INVALID_VALUES,
            "only one hidden attribute value is allowed");
        return MediaLibraryAlbumOperations::UpdateAlbumHiddenAttribute(dto.albumId, dto.values[0]);
    }
    auto photoAlbum = BuildAnalysisAlbumTarget(dto);
    CHECK_AND_RETURN_RET_LOG(photoAlbum != nullptr, E_INVALID_VALUES, "failed to build analysis album target");
    AnalysisAlbumOperation operation { dto.attr, dto.type, dto.values };
    return AnalysisAlbumAttributeDispatcher::Execute(photoAlbum, operation);
}

int32_t MediaAlbumsService::GetAnalysisAlbumAttribute(const AnalysisAlbumGetAttributeDto &dto,
    vector<std::unordered_map<std::string, std::string>> &queryResults)
{
    auto photoAlbum = BuildAnalysisAlbumTarget(dto);
    CHECK_AND_RETURN_RET_LOG(photoAlbum != nullptr, E_INNER_FAIL, "failed to build analysis album target");
    std::vector<std::string> attrs = dto.attrs;
    return AnalysisAlbumAttributeDispatcher::GetAttributeExecute(photoAlbum, attrs, queryResults);
}

int32_t MediaAlbumsService::SetPortraitCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, dto.coverUri);
    return MediaLibraryAlbumOperations::SetCoverUri(values, predicates);
}

int32_t MediaAlbumsService::SetPetCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, dto.coverUri);
    return MediaLibraryAlbumOperations::SetPetCoverUri(values, predicates);
}

int32_t MediaAlbumsService::SetGroupAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, dto.coverUri);
    return MediaLibraryAnalysisAlbumOperations::SetGroupCoverUri(values, predicates);
#else
    MEDIA_ERR_LOG("analysis data not support");
    return E_ERR;
#endif
}

int32_t MediaAlbumsService::SetHighlightAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, dto.coverUri);
    return MediaLibraryAlbumOperations::SetHighlightCoverUri(values, predicates);
}

int32_t MediaAlbumsService::SetUserAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, dto.coverUri);
    values.Put(PhotoAlbumColumns::ALBUM_SUBTYPE, dto.albumSubtype);
    return MediaLibraryAlbumOperations::UpdateAlbumCoverUri(values, predicates, false);
}

int32_t MediaAlbumsService::SetSourceAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, dto.coverUri);
    values.Put(PhotoAlbumColumns::ALBUM_SUBTYPE, dto.albumSubtype);
    return MediaLibraryAlbumOperations::UpdateAlbumCoverUri(values, predicates, false);
}

int32_t MediaAlbumsService::SetSystemAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, dto.coverUri);
    values.Put(PhotoAlbumColumns::ALBUM_SUBTYPE, dto.albumSubtype);
    return MediaLibraryAlbumOperations::UpdateAlbumCoverUri(values, predicates, true);
}

int32_t MediaAlbumsService::ChangeRequestSetCoverUri(const ChangeRequestSetCoverUriDto& dto)
{
    switch (dto.albumSubtype) {
        case PhotoAlbumSubType::PORTRAIT:
            return SetPortraitCoverUri(dto);
        case PhotoAlbumSubType::PET:
            return SetPetCoverUri(dto);
        case PhotoAlbumSubType::GROUP_PHOTO:
        case PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO:
        case PhotoAlbumSubType::PET_GROUP_PHOTO:
            return SetGroupAlbumCoverUri(dto);
        case PhotoAlbumSubType::HIGHLIGHT:
        case PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS:
            return SetHighlightAlbumCoverUri(dto);
        default:
            break;
    }
    return SetUserAlbumCoverUri(dto);
}

int32_t MediaAlbumsService::ChangeRequestResetCoverUri(int32_t albumId, PhotoAlbumSubType albumSubType)
{
    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    values.Put(PhotoAlbumColumns::ALBUM_SUBTYPE, albumSubType);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(albumId));
    return MediaLibraryAlbumOperations::ResetCoverUri(values, predicates);
}

int32_t MediaAlbumsService::AlbumCommitModify(const AlbumCommitModifyDto& commitModifyDto, int32_t businessCode)
{
    DataShare::DataSharePredicates predicates;
    NativeRdb::ValuesBucket values;
    if (businessCode == static_cast<uint32_t>(MediaLibraryBusinessCode::PAH_COMMIT_MODIFY)) {
        values.Put(PhotoAlbumColumns::ALBUM_NAME, commitModifyDto.albumName);
    }
    values.Put(PhotoAlbumColumns::ALBUM_COVER_URI, commitModifyDto.coverUri);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(commitModifyDto.albumId));

    int32_t changedRows = MediaLibraryAlbumOperations::UpdatePhotoAlbum(values, predicates);
    return changedRows;
}

static shared_ptr<NativeRdb::ResultSet> QueryPhoto(int32_t albumId, bool isSmartAlbum)
{
    NativeRdb::RdbPredicates querypred(PhotoAlbumColumns::TABLE);
    querypred.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(albumId));
    querypred.OrderByAsc(PhotoAlbumColumns::ALBUM_ORDER);

    auto whereClause = querypred.GetWhereClause();
    CHECK_AND_RETURN_RET_LOG(MediaLibraryCommonUtils::CheckWhereClause(whereClause), nullptr,
        "illegal query whereClause input %{private}s", whereClause.c_str());

    vector<string> fetchColumn = {
        PhotoAlbumColumns::ALBUM_ID,
        PhotoAlbumColumns::ALBUM_COUNT,
    };
    if (!isSmartAlbum) {
        fetchColumn.push_back(PhotoAlbumColumns::ALBUM_IMAGE_COUNT);
        fetchColumn.push_back(PhotoAlbumColumns::ALBUM_VIDEO_COUNT);
    }
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(const_cast<vector<string> &>(fetchColumn));
    return MediaLibraryRdbStore::QueryWithFilter(querypred, fetchColumn);
}

static int32_t FetchNewCount(shared_ptr<NativeRdb::ResultSet> resultSet, AlbumPhotoQueryRespBody& respBody)
{
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("resultSet == nullptr");
        return E_ERR;
    }

    if (resultSet->GoToFirstRow() != 0) {
        MEDIA_ERR_LOG("go to first row failed");
        return E_ERR;
    }

    respBody.newCount =
        get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_COUNT, resultSet, TYPE_INT32));
    respBody.newImageCount =
        get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_IMAGE_COUNT, resultSet, TYPE_INT32));
    respBody.newVideoCount =
        get<int32_t>(ResultSetUtils::GetValFromColumn(PhotoAlbumColumns::ALBUM_VIDEO_COUNT, resultSet, TYPE_INT32));
    return E_OK;
}

int32_t MediaAlbumsService::AlbumAddAssets(const AlbumAddAssetsDto& addAssetsDto, AlbumPhotoQueryRespBody& respBody)
{
    // 竞态场景: "AddPhotoAssets 写 PhotoMap -> QueryPhoto 读相册计数"为两步复合操作, 若与
    // 并发 AlbumRemoveAssets/AddAssets/RemoveAssets 交错, respBody 计数会混入其它线程的
    // 改动。持锁使整个 modify+query 复合操作在服务进程内串行 (残余 DB 事务风险见头文件注释)。
    std::lock_guard<std::mutex> lock(albumAssetsOpMutex_);
    vector<DataShare::DataShareValuesBucket> valuesBuckets;
    for (const auto &assetId : addAssetsDto.assetsArray) {
        DataShare::DataShareValuesBucket valuesBucket;
        valuesBucket.Put(PhotoColumn::PHOTO_OWNER_ALBUM_ID, addAssetsDto.albumId);
        valuesBucket.Put(PhotoColumn::MEDIA_ID, assetId);
        valuesBuckets.push_back(valuesBucket);
    }

    int32_t changedRows = PhotoMapOperations::AddPhotoAssets(valuesBuckets);
    if (changedRows < 0) {
        return changedRows;
    }

    auto resultSet = QueryPhoto(addAssetsDto.albumId, addAssetsDto.isSmartAlbum);
    if (FetchNewCount(resultSet, respBody) != E_OK) {
        return -1;
    }
    return changedRows;
}

int32_t MediaAlbumsService::AlbumRemoveAssets(const AlbumRemoveAssetsDto& removeAssetsDto,
    AlbumPhotoQueryRespBody& respBody)
{
    // 竞态场景: 同 AlbumAddAssets, "RemovePhotoAssets -> QueryPhoto"需与其它写映射表的
    // 复合操作互斥, 否则 respBody.newCount 反映的是并发写的净值而非本次 remove 的结果。
    std::lock_guard<std::mutex> lock(albumAssetsOpMutex_);
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(removeAssetsDto.albumId));
    predicates.And()->In(PhotoColumn::MEDIA_ID, removeAssetsDto.assetsArray);

    auto whereClause = predicates.GetWhereClause();
    CHECK_AND_RETURN_RET_LOG(MediaLibraryCommonUtils::CheckWhereClause(whereClause), E_SQL_CHECK_FAIL,
        "illegal query whereClause input %{private}s", whereClause.c_str());

    NativeRdb::RdbPredicates rdbPredicate = RdbDataShareAdapter::RdbUtils::ToPredicates(predicates, PhotoMap::TABLE);
    int32_t changedRows = PhotoMapOperations::RemovePhotoAssets(rdbPredicate);
    if (changedRows < 0) {
        return changedRows;
    }

    auto resultSet = QueryPhoto(removeAssetsDto.albumId, removeAssetsDto.isSmartAlbum);
    if (FetchNewCount(resultSet, respBody) != E_OK) {
        return -1;
    }
    return changedRows;
}

int32_t MediaAlbumsService::AlbumRecoverAssets(const AlbumRecoverAssetsDto& recoverAssetsDto)
{
    DataShare::DataSharePredicates predicates;
    predicates.In(MediaColumn::MEDIA_ID, recoverAssetsDto.uris);

    return MediaLibraryAlbumOperations::RecoverPhotoAssets(predicates);
}

std::shared_ptr<DataShare::DataShareResultSet> MediaAlbumsService::AlbumGetSelectedAssets(
    AlbumGetSelectedAssetsDto &dto)
{
    int curFileId = 0;
    double maxScore = 250;
    double minScore = 0;
    if (!dto.filter.empty()) {
        nlohmann::json filterJson = nlohmann::json::parse(dto.filter.c_str(), nullptr, false);
        std::string fileIdField = "currentFileId";
        bool cond =
            (filterJson.is_discarded() || !filterJson.contains(fileIdField) || !filterJson[fileIdField].is_string());
        CHECK_AND_RETURN_RET_LOG(!cond, nullptr, "failed to verify the filter format");
        std::string fileId = filterJson["currentFileId"].get<std::string>();
        CHECK_AND_RETURN_RET_LOG(MediaStringUtils::IsValidInteger(fileId), nullptr,
            "AlbumGetSelectedAssets get score fail");
        curFileId = std::stoi(fileId);
        maxScore = this->rdbOperation_.GetAssetScore(dto, curFileId);
    }
    minScore = this->rdbOperation_.GetLimitScore(dto);
    if (minScore >= maxScore) {
        MEDIA_ERR_LOG("AlbumGetSelectedAssets minScore >= maxScore");
        return std::make_shared<DataShare::DataShareResultSet>();
    }
    dto.minScore = minScore;
    dto.maxScore = maxScore;
    return this->rdbOperation_.GetSelectedAssets(dto);
}

std::shared_ptr<DataShare::DataShareResultSet> MediaAlbumsService::AlbumGetAssets(
    AlbumGetAssetsDto &dto, int32_t passCode)
{
    auto startTime = MediaFileUtils::UTCTimeMilliSeconds();
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(dto.columns);
    NativeRdb::RdbPredicates predicates =
        RdbDataShareAdapter::RdbUtils::ToPredicates(dto.predicates, PhotoColumn::PHOTOS_TABLE);
    std::string queryCondition = predicates.GetWhereClause();
    std::string filter = PhotoColumn::PHOTO_IS_SHARED + " = " + std::to_string(0);
    queryCondition = queryCondition.empty() ? filter : filter + " AND " + queryCondition;
    predicates.SetWhereClause(queryCondition);
    if (passCode == E_DOUBLE_CHECK) {
        uint64_t tokenId = IPCSkeleton::GetCallingFullTokenID();
        CHECK_AND_RETURN_RET_LOG(tokenId > 0, nullptr, "Get tokenId failed");
        MediaLibraryRdbUtils::BuildDoubleCheckPredicates(predicates, static_cast<uint32_t>(tokenId), passCode);
    }
    if (passCode == E_READ_CLOUD_PERMISSION_CHECK) {
        CloudReadPermissionCheck::AddCloudAssetFilter(predicates);
    }
    auto resultSet = PhotoMapOperations::QueryPhotoAssets(predicates, dto.columns);
    auto totalCostTime = MediaFileUtils::UTCTimeMilliSeconds() - startTime;
    AccurateRefresh::DfxRefreshManager::QueryStatementReport(
        AccurateRefresh::GET_ASSETS_BUSSINESS_NAME, totalCostTime, predicates.GetStatement());
    CHECK_AND_RETURN_RET_LOG(resultSet, nullptr, "Failed to query album assets");
    auto resultSetBridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(resultSet);
    return make_shared<DataShare::DataShareResultSet>(resultSetBridge);
}

std::shared_ptr<DataShare::DataShareResultSet> MediaAlbumsService::AlbumGetShareAssets(
    AlbumGetAssetsDto &dto, int32_t passCode)
{
    auto startTime = MediaFileUtils::UTCTimeMilliSeconds();
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(dto.columns);
    NativeRdb::RdbPredicates predicates =
        RdbDataShareAdapter::RdbUtils::ToPredicates(dto.predicates, PhotoColumn::PHOTOS_TABLE);
    std::string queryCondition = predicates.GetWhereClause();
    std::string filter = PhotoColumn::PHOTO_IS_SHARED + " = " + std::to_string(1);
    queryCondition = queryCondition.empty() ? filter : filter + " AND " + queryCondition;
    predicates.SetWhereClause(queryCondition);
    if (passCode == E_DOUBLE_CHECK) {
        uint64_t tokenId = IPCSkeleton::GetCallingFullTokenID();
        CHECK_AND_RETURN_RET_LOG(tokenId > 0, nullptr, "Get tokenId failed");
        MediaLibraryRdbUtils::BuildDoubleCheckPredicates(predicates, static_cast<uint32_t>(tokenId), passCode);
    }
    if (passCode == E_READ_CLOUD_PERMISSION_CHECK) {
        CloudReadPermissionCheck::AddCloudAssetFilter(predicates);
    }
    auto resultSet = PhotoMapOperations::QueryPhotoAssets(predicates, dto.columns);
    auto totalCostTime = MediaFileUtils::UTCTimeMilliSeconds() - startTime;
    AccurateRefresh::DfxRefreshManager::QueryStatementReport(
        AccurateRefresh::GET_ASSETS_BUSSINESS_NAME, totalCostTime, predicates.GetStatement());
    CHECK_AND_RETURN_RET_LOG(resultSet, nullptr, "Failed to query album assets");
    auto resultSetBridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(resultSet);
    return make_shared<DataShare::DataShareResultSet>(resultSetBridge);
}

static void LogQueryParams(const DataShare::DataSharePredicates &predicates, const vector<string> &fetchColumn)
{
    std::string sqlColumns;
    for (const auto &column : fetchColumn) {
        if (!sqlColumns.empty()) {
            sqlColumns += ",";
        }
        sqlColumns += column;
    }
    NativeRdb::RdbPredicates rdbPredicate = RdbUtils::ToPredicates(predicates, PhotoAlbumColumns::TABLE);
    std::string sqlWhere = rdbPredicate.GetWhereClause();
    for (const auto &whereArg : rdbPredicate.GetWhereArgs()) {
        sqlWhere.replace(sqlWhere.find("?"), 1, whereArg);
    }
    std::string sqlOrder = rdbPredicate.GetOrder();
    MEDIA_INFO_LOG("Predicates size = %{public}d", static_cast<int32_t>(predicates.GetOperationList().size()));
    MEDIA_INFO_LOG("sqlColumns: %{public}s", sqlColumns.c_str());
    MEDIA_INFO_LOG("sqlOrder: %{public}s", sqlOrder.c_str());
}

static bool CheckAlbumFetchColumns(const vector<string> &fetchColumn)
{
    for (const auto &column : fetchColumn) {
        if (!PhotoAlbumColumns::IsPhotoAlbumColumn(column)) {
            MEDIA_ERR_LOG("Invalid columns:%{public}s", column.c_str());
            return false;
        }
    }
    return true;
}

static void ReplaceFetchColumn(std::vector<std::string> &fetchColumn,
    const std::string &oldColumn, const std::string &newColumn)
{
    auto it = std::find(fetchColumn.begin(), fetchColumn.end(), oldColumn);
    if (it != fetchColumn.end()) {
        it->assign(newColumn);
    }
}

static void AddDefaultPhotoAlbumColumns(vector<string> &fetchColumn)
{
    auto columns = PhotoAlbumColumns::DEFAULT_FETCH_COLUMNS;
    for (const auto &column : fetchColumn) {
        if (columns.count(column) == 0) {
            columns.insert(column);
        }
    }
    fetchColumn.assign(columns.begin(), columns.end());
}

static void AddNoSmartFetchColumns(std::vector<std::string> &fetchColumn)
{
    AddDefaultPhotoAlbumColumns(fetchColumn);
    fetchColumn.push_back(PhotoAlbumColumns::ALBUM_IMAGE_COUNT);
    fetchColumn.push_back(PhotoAlbumColumns::ALBUM_VIDEO_COUNT);
    fetchColumn.push_back(PhotoAlbumColumns::ALBUM_LPATH);
    fetchColumn.push_back(PhotoAlbumColumns::ALBUM_DATE_ADDED);
    fetchColumn.push_back(PhotoAlbumColumns::ALBUM_SCENE_ID);
    fetchColumn.push_back(PhotoAlbumColumns::ALBUM_SHARE_TYPE);
    fetchColumn.push_back(PhotoAlbumColumns::ALBUM_CLOUD_ID);
    fetchColumn.push_back(PhotoAlbumColumns::SHARE_ALBUM_OWNER);
    fetchColumn.push_back(PhotoAlbumColumns::SHARE_RISK_TYPE);
    fetchColumn.push_back(PhotoAlbumColumns::SHARE_RISK_STATUS);
}

static void AddPhotoAlbumTypeFilter(DataShare::DataSharePredicates &predicates,
    int32_t albumType, int32_t albumSubType)
{
    if (albumType != PhotoAlbumType::INVALID) {
        predicates.And()->EqualTo(PhotoAlbumColumns::ALBUM_TYPE, to_string(albumType));
    }
    if (albumSubType != PhotoAlbumSubType::ANY) {
        predicates.And()->EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, to_string(albumSubType));
        if (albumSubType == PhotoAlbumSubType::SHOOTING_MODE || albumSubType == PhotoAlbumSubType::GEOGRAPHY_CITY) {
            predicates.OrderByDesc(PhotoAlbumColumns::ALBUM_COUNT);
        }
    }
    if (PermissionUtils::IsSystemApp()) {
        predicates.And()->NotEqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, to_string(PhotoAlbumSubType::HIDDEN));
    } else {
        predicates.And()->In(PhotoAlbumColumns::ALBUM_SUBTYPE, vector<string>({
            to_string(PhotoAlbumSubType::USER_GENERIC),
            to_string(PhotoAlbumSubType::FAVORITE),
            to_string(PhotoAlbumSubType::VIDEO),
            to_string(PhotoAlbumSubType::IMAGE),
            to_string(PhotoAlbumSubType::SOURCE_GENERIC),
            to_string(PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER),
        }));
    }
}

static NativeRdb::RdbPredicates GetAllLocationPredicates(DataShare::DataSharePredicates &predicates)
{
    predicates.EqualTo(MediaColumn::MEDIA_DATE_TRASHED, to_string(0));
    predicates.EqualTo(MediaColumn::MEDIA_HIDDEN, to_string(0));
    predicates.EqualTo(MediaColumn::MEDIA_TIME_PENDING, to_string(0));
    predicates.EqualTo(PhotoColumn::PHOTO_IS_TEMP, to_string(0));
    predicates.EqualTo(PhotoColumn::PHOTO_BURST_COVER_LEVEL,
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)));
    predicates.And()->NotEqualTo(PhotoColumn::PHOTO_LATITUDE, to_string(0));
    predicates.And()->NotEqualTo(PhotoColumn::PHOTO_LONGITUDE, to_string(0));
    return RdbUtils::ToPredicates(predicates, PhotoColumn::PHOTOS_TABLE);
}

static void ReplacePredicatesColumn(DataShare::DataSharePredicates& predicates,
    const std::string &oldColumn, const std::string &newColumn)
{
    constexpr int32_t fieldIdx = 0;
    auto& items = predicates.GetOperationList();
    std::vector<DataShare::OperationItem> tmpOperations = {};
    for (const DataShare::OperationItem& item : items) {
        if (item.singleParams.empty()) {
            tmpOperations.push_back(item);
            continue;
        }
        if (static_cast<string>(item.GetSingle(fieldIdx)) == oldColumn) {
            DataShare::OperationItem tmpItem = item;
            tmpItem.singleParams[fieldIdx] = newColumn;
            tmpOperations.push_back(tmpItem);
            continue;
        }
        tmpOperations.push_back(item);
    }
    predicates = DataShare::DataSharePredicates(move(tmpOperations));
}

static void AddHighlightAlbumPredicates(DataShare::DataSharePredicates& predicates, int32_t albumSubType)
{
    std::string analysisAlbumId = ANALYSIS_ALBUM_TABLE + "." + PhotoAlbumColumns::ALBUM_ID;
    vector<string> onClause = {
        analysisAlbumId + " = " + HIGHLIGHT_ALBUM_TABLE + "." + PhotoAlbumColumns::ALBUM_ID,
    };
    if (albumSubType == PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS) {
        onClause = {
            analysisAlbumId + " = " + HIGHLIGHT_ALBUM_TABLE + "." + AI_ALBUM_ID,
        };
    }
    predicates.InnerJoin(HIGHLIGHT_ALBUM_TABLE)->On(onClause);
    predicates.OrderByDesc(MAX_DATE_ADDED + ", " + GENERATE_TIME);
    ReplacePredicatesColumn(predicates, PhotoAlbumColumns::ALBUM_ID, analysisAlbumId);
}

static void GenerateAnalysisCmd(MediaLibraryCommand &cmd,
    DataShare::DataSharePredicates &predicates)
{
    NativeRdb::RdbPredicates rdbPredicate = RdbUtils::ToPredicates(predicates, CONST_MEDIALIBRARY_TABLE);
    cmd.GetAbsRdbPredicates()->SetWhereClause(rdbPredicate.GetWhereClause());
    cmd.GetAbsRdbPredicates()->SetWhereArgs(rdbPredicate.GetWhereArgs());
    cmd.GetAbsRdbPredicates()->SetOrder(rdbPredicate.GetOrder());
    cmd.GetAbsRdbPredicates()->Limit(rdbPredicate.GetLimit());
    cmd.GetAbsRdbPredicates()->Offset(rdbPredicate.GetOffset());
}

int32_t MediaAlbumsService::QueryAlbums(QueryAlbumsDto &dto)
{
    std::shared_ptr<NativeRdb::ResultSet> resultSet;
    std::vector<std::string> &columns = dto.columns;
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(columns);
    auto startTime = MediaFileUtils::UTCTimeMilliSeconds();
    std::string sqlStr = "";
    MediaLibraryCommand cmd(OperationObject::ANALYSIS_PHOTO_ALBUM, OperationType::QUERY);
    if (dto.albumType == PhotoAlbumType::SMART) {
        if (dto.albumSubType == PhotoAlbumSubType::GEOGRAPHY_LOCATION) {
            NativeRdb::RdbPredicates rdbPredicate = GetAllLocationPredicates(dto.predicates);
            const auto &locations = PhotoAlbumColumns::LOCATION_DEFAULT_FETCH_COLUMNS;
            columns.insert(columns.end(), locations.begin(), locations.end());
            resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicate, columns);
            sqlStr = rdbPredicate.GetStatement();
        } else if (dto.albumSubType == PhotoAlbumSubType::GEOGRAPHY_CITY) {
            columns = PhotoAlbumColumns::CITY_DEFAULT_FETCH_COLUMNS;
            std::string onClause = PhotoAlbumColumns::ALBUM_NAME  + " = " + CITY_ID;
            dto.predicates.InnerJoin(GEO_DICTIONARY_TABLE)->On({ onClause });
            dto.predicates.NotEqualTo(PhotoAlbumColumns::ALBUM_COUNT, to_string(0));
            AddPhotoAlbumTypeFilter(dto.predicates, dto.albumType, dto.albumSubType);
            GenerateAnalysisCmd(cmd, dto.predicates);
            resultSet = MediaLibraryDataManager::QueryAnalysisAlbum(cmd, columns, dto.predicates);
            sqlStr = cmd.GetAbsRdbPredicates()->GetStatement();
        } else {
            AddDefaultPhotoAlbumColumns(columns);
            if (dto.albumSubType == PhotoAlbumSubType::HIGHLIGHT ||
                dto.albumSubType == PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS) {
                AddHighlightAlbumPredicates(dto.predicates, dto.albumSubType);
                std::string analysisAlbumId = ANALYSIS_ALBUM_TABLE + "." + PhotoAlbumColumns::ALBUM_ID +
                    " AS " + PhotoAlbumColumns::ALBUM_ID;
                ReplaceFetchColumn(columns, PhotoAlbumColumns::ALBUM_ID, analysisAlbumId);
            }
            AddPhotoAlbumTypeFilter(dto.predicates, dto.albumType, dto.albumSubType);
            GenerateAnalysisCmd(cmd, dto.predicates);
            resultSet = MediaLibraryDataManager::QueryAnalysisAlbum(cmd, columns, dto.predicates);
            sqlStr = cmd.GetAbsRdbPredicates()->GetStatement();
        }
    } else {
        dto.predicates.And()->NotEqualTo(PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumType::SHARE);
        AddNoSmartFetchColumns(columns);
        AddPhotoAlbumTypeFilter(dto.predicates, dto.albumType, dto.albumSubType);
        NativeRdb::RdbPredicates rdbPredicate = RdbUtils::ToPredicates(dto.predicates, PhotoAlbumColumns::TABLE);
        if (rdbPredicate.GetOrder().empty()) {
            rdbPredicate.OrderByAsc(PhotoAlbumColumns::ALBUM_ORDER);
        }
        resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicate, columns);
        sqlStr = rdbPredicate.GetStatement();
    }
    int64_t totalCostTime = MediaFileUtils::UTCTimeMilliSeconds() - startTime;
    AccurateRefresh::DfxRefreshManager::QueryStatementReport(
        AccurateRefresh::DEAL_ALBUMS_BUSSINESS_NAME, totalCostTime, sqlStr);
    LogQueryParams(dto.predicates, columns);

    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "resultSet nullptr");
    auto bridge = RdbUtils::ToResultSetBridge(resultSet);
    dto.resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    return E_OK;
}

int32_t MediaAlbumsService::QueryShareAlbums(QueryAlbumsDto &dto)
{
    std::shared_ptr<NativeRdb::ResultSet> resultSet;
    std::vector<std::string> &columns = dto.columns;
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(columns);
    auto startTime = MediaFileUtils::UTCTimeMilliSeconds();
    std::string sqlStr = "";

    AddNoSmartFetchColumns(columns);

    dto.predicates.And()->EqualTo(PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumType::SHARE);
    dto.predicates.And()->EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumSubType::SHARE_GENERIC);
    NativeRdb::RdbPredicates rdbPredicates = RdbUtils::ToPredicates(dto.predicates, PhotoAlbumColumns::TABLE);
    resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicates, columns);
    sqlStr = rdbPredicates.GetStatement();

    int64_t totalCostTime = MediaFileUtils::UTCTimeMilliSeconds() - startTime;
    LogQueryParams(dto.predicates, columns);

    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "resultSet nullptr");
    auto bridge = RdbUtils::ToResultSetBridge(resultSet);
    dto.resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    return E_OK;
}

int32_t MediaAlbumsService::QueryHiddenAlbums(QueryAlbumsDto &dto)
{
    std::vector<std::string> &columns = dto.columns;
    if (!CheckAlbumFetchColumns(columns)) {
        return E_INVALID_VALUES;
    }

    dto.predicates.And()->NotEqualTo(PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumType::SHARE);
    AddNoSmartFetchColumns(columns);
    if (dto.hiddenAlbumFetchMode == 1) {
        columns.push_back(PhotoAlbumColumns::HIDDEN_COUNT);
        columns.push_back(PhotoAlbumColumns::HIDDEN_COVER);
        dto.predicates.And()->EqualTo(PhotoAlbumColumns::CONTAINS_HIDDEN, to_string(1));
        dto.predicates.And()->NotEqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumSubType::HIDDEN);
        dto.predicates.And()->NotEqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumSubType::TRASH);
    } else {
        dto.predicates.And()->EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbumSubType::HIDDEN);
    }

    NativeRdb::RdbPredicates rdbPredicate = RdbUtils::ToPredicates(dto.predicates, PhotoAlbumColumns::TABLE);
    if (rdbPredicate.GetOrder().empty()) {
        rdbPredicate.OrderByAsc(PhotoAlbumColumns::ALBUM_ORDER);
    }

    std::shared_ptr<NativeRdb::ResultSet> resultSet;
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(columns);
    resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicate, columns);

    LogQueryParams(dto.predicates, columns);

    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "resultSet nullptr");
    auto bridge = RdbUtils::ToResultSetBridge(resultSet);
    dto.resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    return E_OK;
}

int32_t MediaAlbumsService::GetPhotoIndex(GetPhotoIndexReqBody &reqBody, QueryResultRespBody &respBody)
{
    DataShare::DataSharePredicates &predicates = reqBody.predicates;
    predicates.And()->EqualTo(MediaColumn::MEDIA_DATE_TRASHED, to_string(0));
    predicates.And()->EqualTo(MediaColumn::MEDIA_TIME_PENDING, to_string(0));
    predicates.And()->EqualTo(MediaColumn::MEDIA_HIDDEN, to_string(0));
    predicates.And()->EqualTo(PhotoColumn::PHOTO_IS_TEMP, to_string(0));
    predicates.And()->EqualTo(PhotoColumn::PHOTO_BURST_COVER_LEVEL,
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)));
    predicates.And()->EqualTo(PhotoColumn::PHOTO_IS_SHARED, to_string(0));
    const string &photoId = reqBody.photoId;
    const string &albumId = reqBody.albumId;
    MEDIA_INFO_LOG("GetPhotoIndex photoId:%{public}s, albumId:%{public}s", photoId.c_str(), albumId.c_str());

    MediaLibraryCommand cmd(predicates);
    shared_ptr<NativeRdb::ResultSet> resSet = nullptr;
    if (reqBody.isAnalysisAlbum) {
        resSet = MediaLibraryPhotoOperations::HandleAnalysisIndex(cmd, photoId, albumId);
    } else {
        NativeRdb::RdbPredicates predicates =
            RdbDataShareAdapter::RdbUtils::ToPredicates(cmd.GetDataSharePred(), PhotoColumn::PHOTOS_TABLE);
        resSet = MediaLibraryPhotoOperations::HandleIndexOfUri(cmd, predicates, photoId, albumId);
    }
    if (resSet == nullptr) {
        return E_FAIL;
    }
    auto resultSetBridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(resSet);
    respBody.resultSet = make_shared<DataShare::DataShareResultSet>(resultSetBridge);
    return E_SUCCESS;
}

int32_t MediaAlbumsService::UpdatePhotoAlbumOrder(const SetPhotoAlbumOrderDto &setPhotoAlbumOrderDto)
{
    CHECK_AND_RETURN_RET_LOG(setPhotoAlbumOrderDto.CheckArray(), E_INNER_FAIL,
        "SetPhotoAlbumOrderDto can not be used to update album order");
    
    vector<NativeRdb::ValuesBucket> valuesBuckets;
    vector<NativeRdb::RdbPredicates> predicatesArray;
    for (size_t i = 0; i < setPhotoAlbumOrderDto.albumIds.size(); i++) {
        NativeRdb::RdbPredicates predicates(PhotoAlbumColumns::TABLE);
        predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, setPhotoAlbumOrderDto.albumIds[i]);
        predicatesArray.push_back(predicates);

        NativeRdb::ValuesBucket valuesBucket;
        valuesBucket.Put(setPhotoAlbumOrderDto.albumOrderColumn, setPhotoAlbumOrderDto.albumOrders[i]);
        valuesBucket.Put(setPhotoAlbumOrderDto.orderSectionColumn, setPhotoAlbumOrderDto.orderSection[i]);
        valuesBucket.Put(setPhotoAlbumOrderDto.orderTypeColumn, setPhotoAlbumOrderDto.orderType[i]);
        valuesBucket.Put(setPhotoAlbumOrderDto.orderStatusColumn, setPhotoAlbumOrderDto.orderStatus[i]);
        valuesBuckets.push_back(valuesBucket);
    }

    int32_t changedRows = MediaLibraryAlbumOperations::UpdatePhotoAlbumOrder(valuesBuckets, predicatesArray);
    return changedRows;
}

int32_t MediaAlbumsService::SmartMoveAssets(ChangeRequestMoveAssetsDto &smartMoveAssetsDto)
{
    MEDIA_INFO_LOG("MediaAlbumsService::SmartMoveAssets");
    CHECK_AND_RETURN_RET_LOG(!smartMoveAssetsDto.assets.empty(), E_INNER_FAIL,
        "SmartMoveAssets assets is empery");

    vector<std::string> assets;
    for (const string& asset : smartMoveAssetsDto.assets) {
        size_t pos = asset.find(PhotoColumn::PHOTO_URI_PREFIX);
        if (pos != string::npos) {
            string fileId = MediaLibraryDataManagerUtils::GetFileIdFromPhotoUri(asset);
            CHECK_AND_CONTINUE(MediaStringUtils::IsValidInteger(fileId));
            assets.push_back(fileId);
        }
    }

    string albumId = to_string(smartMoveAssetsDto.albumId);
    string targetAlbumId = to_string(smartMoveAssetsDto.targetAlbumId);
    int32_t ret = PhotoMapOperations::SmartMoveAssets(albumId, targetAlbumId, assets);
    HiAudit::GetInstance().WriteForMove("SMART_MOVE", ret == E_OK ? "success" : "fail",
        static_cast<uint32_t>(assets.size()), albumId, targetAlbumId, "");
    return ret;
}

int32_t MediaAlbumsService::MoveAssets(ChangeRequestMoveAssetsDto &moveAssetsDto)
{
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(moveAssetsDto.albumId));
    predicates.And();
    predicates.In(PhotoColumn::MEDIA_ID, moveAssetsDto.assets);
    NativeRdb::RdbPredicates rdbPredicate = RdbDataShareAdapter::RdbUtils::ToPredicates(predicates,
        PhotoColumn::PHOTOS_TABLE);

    NativeRdb::ValuesBucket value;
    value.Put(PhotoColumn::PHOTO_OWNER_ALBUM_ID, moveAssetsDto.targetAlbumId);

    MediaLibraryCommand cmd(OperationObject::PAH_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    cmd.SetValueBucket(value);
    cmd.SetDataSharePred(predicates);
    cmd.GetAbsRdbPredicates()->SetWhereClause(rdbPredicate.GetWhereClause());
    cmd.GetAbsRdbPredicates()->SetWhereArgs(rdbPredicate.GetWhereArgs());
    int32_t ret = MediaLibraryPhotoOperations::BatchSetOwnerAlbumId(cmd);

    auto resultSet = this->rdbOperation_.MoveAssetsGetAlbumInfo(moveAssetsDto);
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_ERR);
    while (resultSet->GoToNextRow() == E_OK) {
        int32_t albumId = GetInt32Val(PhotoAlbumColumns::ALBUM_ID, resultSet);
        int32_t albumImageCount = GetInt32Val(PhotoAlbumColumns::ALBUM_IMAGE_COUNT, resultSet);
        int32_t albumVideoCount = GetInt32Val(PhotoAlbumColumns::ALBUM_VIDEO_COUNT, resultSet);
        int32_t albumCount = GetInt32Val(PhotoAlbumColumns::ALBUM_COUNT, resultSet);
        if (albumId == moveAssetsDto.albumId) {
            moveAssetsDto.albumImageCount = albumImageCount;
            moveAssetsDto.albumVideoCount = albumVideoCount;
            moveAssetsDto.albumCount = albumCount;
            continue;
        }
        moveAssetsDto.targetAlbumImageCount = albumImageCount;
        moveAssetsDto.targetAlbumVideoCount = albumVideoCount;
        moveAssetsDto.targetAlbumCount = albumCount;
    }
    resultSet->Close();
    HiAudit::GetInstance().WriteForMove("MOVE", ret == E_OK ? "success" : "fail",
        static_cast<uint32_t>(moveAssetsDto.assets.size()),
        to_string(moveAssetsDto.albumId), to_string(moveAssetsDto.targetAlbumId), "");
    return ret;
}

int32_t MediaAlbumsService::AddAssets(ChangeRequestAddAssetsDto &addAssetsDto, ChangeRequestAddAssetsRespBody &respBody)
{
    // 竞态场景: "AddPhotoAssets 写 PhotoMap -> AddAssetsGetAlbumInfo 读相册计数"两步间可被
    // 并发 RemoveAssets 的写插入, respBody 的 imageCount/videoCount/albumCount 与本次 add
    // 语义不符。持锁与 RemoveAssets/AlbumAddAssets 等复合操作互斥 (含 highlight 分支)。
    std::lock_guard<std::mutex> lock(albumAssetsOpMutex_);
    std::vector<DataShare::DataShareValuesBucket> valuesBuckets;
    if (addAssetsDto.isHighlight) {
        for (auto asset : addAssetsDto.assets) {
            DataShare::DataShareValuesBucket pair;
            pair.Put(MAP_ALBUM, addAssetsDto.albumId);
            pair.Put(MAP_ASSET, asset);
            valuesBuckets.push_back(pair);
        }
        return PhotoMapOperations::AddHighlightPhotoAssets(valuesBuckets);
    }

    for (auto asset : addAssetsDto.assets) {
        DataShare::DataShareValuesBucket pair;
        pair.Put(PhotoColumn::PHOTO_OWNER_ALBUM_ID, addAssetsDto.albumId);
        pair.Put(PhotoColumn::MEDIA_ID, asset);
        valuesBuckets.push_back(pair);
    }
    int32_t ret = PhotoMapOperations::AddPhotoAssets(valuesBuckets);

    auto resultSet = this->rdbOperation_.AddAssetsGetAlbumInfo(addAssetsDto);
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_ERR);
    if (resultSet->GoToFirstRow() == E_OK) {
        if (!addAssetsDto.isHiddenOnly) {
            respBody.imageCount = GetInt32Val(PhotoAlbumColumns::ALBUM_IMAGE_COUNT, resultSet);
            respBody.videoCount = GetInt32Val(PhotoAlbumColumns::ALBUM_VIDEO_COUNT, resultSet);
        }
        respBody.albumCount = GetInt32Val(PhotoAlbumColumns::ALBUM_COUNT, resultSet);
    }
    resultSet->Close();
    return ret;
}

int32_t MediaAlbumsService::RemoveAssets(
    ChangeRequestRemoveAssetsDto &removeAssetsDto, ChangeRequestRemoveAssetsRespBody &respBody)
{
    // 竞态场景: 同 AddAssets, "RemovePhotoAssets -> RemoveAssetsGetAlbumInfo"需与并发写
    // 映射表的复合操作互斥, 保证 respBody 计数仅反映本次 remove 的净效果。
    std::lock_guard<std::mutex> lock(albumAssetsOpMutex_);
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(removeAssetsDto.albumId));
    predicates.In(PhotoColumn::MEDIA_ID, removeAssetsDto.assets);
    NativeRdb::RdbPredicates rdbPredicate = RdbDataShareAdapter::RdbUtils::ToPredicates(predicates, PhotoMap::TABLE);
    int32_t ret = PhotoMapOperations::RemovePhotoAssets(rdbPredicate);

    auto resultSet = this->rdbOperation_.RemoveAssetsGetAlbumInfo(removeAssetsDto);
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_ERR);
    if (resultSet->GoToFirstRow() == E_OK) {
        if (!removeAssetsDto.isHiddenOnly) {
            respBody.imageCount = GetInt32Val(PhotoAlbumColumns::ALBUM_IMAGE_COUNT, resultSet);
            respBody.videoCount = GetInt32Val(PhotoAlbumColumns::ALBUM_VIDEO_COUNT, resultSet);
        }
        respBody.albumCount = GetInt32Val(PhotoAlbumColumns::ALBUM_COUNT, resultSet);
    }
    resultSet->Close();
    return ret;
}

int32_t MediaAlbumsService::RecoverAssets(ChangeRequestRecoverAssetsDto &recoverAssetsDto)
{
    std::vector<AssetUriResult> results;
    return this->RecoverAssetsInternal(recoverAssetsDto, results);
}

int32_t MediaAlbumsService::RecoverAssetsAndGetResults(ChangeRequestRecoverAssetsDto &recoverAssetsDto,
    std::vector<AssetUriResult> &results)
{
    return this->RecoverAssetsInternal(recoverAssetsDto, results);
}

int32_t MediaAlbumsService::RecoverAssetsInternal(ChangeRequestRecoverAssetsDto &recoverAssetsDto,
    std::vector<AssetUriResult> &results)
{
    // Get all recoverable fileIds
    std::vector<std::string> targetFileIds;
    int32_t ret = this->mediaAssetsRecoverService_.BatchMoveOutTrashAndMergeWithSameAsset(
        recoverAssetsDto.assets, targetFileIds, results);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "BatchMoveOutTrashAndMergeWithSameAsset failed, ret: %{public}d", ret);
    DataShare::DataSharePredicates predicates;
    predicates.In(PhotoColumn::MEDIA_ID, targetFileIds);
    return MediaLibraryAlbumOperations::RecoverPhotoAssets(predicates);
}

int32_t MediaAlbumsService::DeleteAssets(ChangeRequestDeleteAssetsDto &deleteAssetsDto)
{
    DataShare::DataSharePredicates predicates;
    predicates.In(PhotoColumn::MEDIA_ID, deleteAssetsDto.assets);
    predicates.GreaterThan(PhotoColumn::MEDIA_DATE_TRASHED, 0);
    return MediaLibraryAlbumOperations::DeletePhotoAssets(predicates, false, false);
}

int32_t MediaAlbumsService::GetAlbumsByIds(GetAlbumsByIdsDto &getAlbumsByIdsDto, GetAlbumsByIdsRespBody &respBody)
{
    std::vector<std::string> columns = getAlbumsByIdsDto.columns;
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(columns);

    NativeRdb::RdbPredicates rdbPredicates =
        RdbDataShareAdapter::RdbUtils::ToPredicates(getAlbumsByIdsDto.predicates, PhotoAlbumColumns::TABLE);
    if (rdbPredicates.GetOrder().empty()) {
        rdbPredicates.OrderByAsc(PhotoAlbumColumns::ALBUM_ORDER);
    }

    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicates, columns);
    if (resultSet != nullptr) {
        auto bridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(resultSet);
        respBody.resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    }

    return E_OK;
}

std::shared_ptr<DataShare::DataShareResultSet> MediaAlbumsService::GetClonedAlbumUris(GetClonedAlbumUrisDto &dto)
{
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(dto.columns);
    NativeRdb::RdbPredicates predicates =
        RdbDataShareAdapter::RdbUtils::ToPredicates(dto.predicates, TabOldAlbumsColumn::OLD_ALBUM_TABLE);
    auto resultSet = PhotoMapOperations::QueryPhotoAssets(predicates, dto.columns);
    CHECK_AND_RETURN_RET_LOG(resultSet, nullptr, "Failed to query album assets");
    auto resultSetBridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(resultSet);
    return make_shared<DataShare::DataShareResultSet>(resultSetBridge);
}

int32_t MediaAlbumsService::GetPhotoAlbumObject(
    GetPhotoAlbumObjectDto &getPhotoAlbumObjectDto, GetPhotoAlbumObjectRespBody &respBody)
{
    getPhotoAlbumObjectDto.predicates.And()->NotEqualTo(PhotoAlbumColumns::ALBUM_TYPE, PhotoAlbumType::SHARE);
    std::vector<std::string> columns = getPhotoAlbumObjectDto.columns;
    NativeRdb::RdbPredicates rdbPredicates =
        RdbDataShareAdapter::RdbUtils::ToPredicates(getPhotoAlbumObjectDto.predicates, PhotoAlbumColumns::TABLE);

    auto resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicates, columns);
    if (resultSet != nullptr) {
        auto bridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(resultSet);
        respBody.resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    }
    return E_OK;
}

int32_t MediaAlbumsService::QueryAlbumsLpath(QueryAlbumsDto &dto)
{
    MEDIA_DEBUG_LOG("MediaAlbumsService::QueryAlbumsLpath Start");
    std::shared_ptr<NativeRdb::ResultSet> resultSet;
    std::vector<std::string> &columns = dto.columns;
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(columns);
    NativeRdb::RdbPredicates rdbPredicates = RdbUtils::ToPredicates(dto.predicates, PhotoAlbumColumns::TABLE);
    if (rdbPredicates.GetOrder().empty()) {
        rdbPredicates.OrderByAsc(PhotoAlbumColumns::ALBUM_ORDER);
    }
    resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicates, columns);

    LogQueryParams(dto.predicates, columns);

    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "resultSet nullptr");
    auto bridge = RdbUtils::ToResultSetBridge(resultSet);
    dto.resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    MEDIA_DEBUG_LOG("MediaAlbumsService::QueryAlbumsLpath End");
    return E_OK;
}

int32_t MediaAlbumsService::QueryAlbumsLpaths(QueryAlbumsDto &dto)
{
    MEDIA_DEBUG_LOG("MediaAlbumsService::QueryAlbumsLpaths Start");
    std::shared_ptr<NativeRdb::ResultSet> resultSet;
    std::vector<std::string> &columns = dto.columns;
    MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(columns);
    if (dto.albumType == PhotoAlbumType::USER || dto.albumType == PhotoAlbumType::SOURCE) {
        dto.predicates.And()
            ->EqualTo(PhotoAlbumColumns::ALBUM_TYPE, std::to_string(dto.albumType))
            ->And()
            ->EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, std::to_string(dto.albumSubType));
        NativeRdb::RdbPredicates rdbPredicates = RdbUtils::ToPredicates(dto.predicates, PhotoAlbumColumns::TABLE);
        if (rdbPredicates.GetOrder().empty()) {
            rdbPredicates.OrderByAsc(PhotoAlbumColumns::ALBUM_ORDER);
        }
        resultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicates, columns);
    }

    LogQueryParams(dto.predicates, columns);

    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "resultSet nullptr");
    auto bridge = RdbUtils::ToResultSetBridge(resultSet);
    dto.resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    MEDIA_DEBUG_LOG("MediaAlbumsService::QueryAlbumsLpaths End");
    return E_OK;
}

int32_t MediaAlbumsService::ChangeRequestSetHighlightAttribute(ChangeRequestSetHighlightAttributeDto &dto)
{
#ifdef MEDIALIBRARY_FEATURE_ANALYSIS_DATA
    MEDIA_DEBUG_LOG("MediaAlbumsService::ChangeRequestSetHighlightAttribute Start");
    int32_t ret = MediaLibraryAnalysisAlbumOperations::SetHighlightAttribute(dto.albumId,
        dto.highlightAlbumChangeAttribute, dto.highlightAlbumChangeAttributeValue);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret,
        "ChangeRequestSetHighlightAttribute failed, error id: %{public}d", ret);
    return E_OK;
#else
    MEDIA_ERR_LOG("analysis data not support");
    return E_ERR;
#endif
}

int32_t MediaAlbumsService::ChangeRequestSetUploadStatus(const ChangeRequestSetUploadStatusDto &setUploadStatusDto)
{
    // 竞态场景: 两个并发调用在部分重叠的 albumIds 上设置相反 allowUpload 时, filter 与
    // SetUploadStatus 批量 UPDATE 交错产生 last-writer-wins, 调用方却拿到 changedRows>=0
    // 认为成功。持锁使 filter+update 复合操作串行, 重叠 album 上的意图不会被并发调用覆盖。
    std::lock_guard<std::mutex> lock(albumAssetsOpMutex_);
    vector<string> albumIds;
    for (size_t i = 0; i < setUploadStatusDto.albumIds.size(); i++) {
        PhotoAlbumType photoAlbumType = static_cast<PhotoAlbumType>(setUploadStatusDto.photoAlbumTypes[i]);
        PhotoAlbumSubType photoAlbumSubType = static_cast<PhotoAlbumSubType>(setUploadStatusDto.photoAlbumSubtypes[i]);
        if (PhotoAlbum::IsUserPhotoAlbum(photoAlbumType, photoAlbumSubType) ||
            PhotoAlbum::IsSourceAlbum(photoAlbumType, photoAlbumSubType)) {
            albumIds.emplace_back(setUploadStatusDto.albumIds[i]);
        }
    }
    if (albumIds.size() == 0) {
        MEDIA_INFO_LOG("No userPhotoAlbum and IsourceAlbum");
        return E_OK;
    }
    int32_t changedRows = this->rdbOperation_.SetUploadStatus(albumIds, setUploadStatusDto.allowUpload);
    CHECK_AND_RETURN_RET_LOG(changedRows >= 0, E_HAS_DB_ERROR,
        "setUploadStatus failed, changedRows is %{private}d", changedRows);
    return changedRows;
}

int32_t MediaAlbumsService::GetAlbumIdByLpathOrBundleName(GetAlbumIdByLpathDto &getAlbumIdByLpathDto,
    GetAlbumIdByLpathRespBody &respBody)
{
    std::vector<std::string> columns = getAlbumIdByLpathDto.columns;
    NativeRdb::RdbPredicates rdbPredicates =
        RdbDataShareAdapter::RdbUtils::ToPredicates(getAlbumIdByLpathDto.predicates, PhotoAlbumColumns::TABLE);
    auto rdbResultSet = MediaLibraryRdbStore::QueryWithFilter(rdbPredicates, columns);
    if (rdbResultSet == nullptr) {
        MEDIA_ERR_LOG("GetAlbumIdByLpath Service rdbresultSet nullptr");
        return E_ERR;
    }
    auto bridge = RdbDataShareAdapter::RdbUtils::ToResultSetBridge(rdbResultSet);
    auto resultSet = make_shared<DataShare::DataShareResultSet>(bridge);
    if (resultSet == nullptr) {
        MEDIA_DEBUG_LOG("GetAlbumIdByLpath Service resultSet nullptr");
        return E_INNER_FAIL;
    }
    int albumId = -1;
    if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        int32_t columnIndex;
        if (resultSet->GetColumnIndex("album_id", columnIndex) != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("GetColumnIndex  album_id failed");
            resultSet->Close();
            return E_INNER_FAIL;
        }
        if (resultSet->GetInt(columnIndex, albumId) != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("GetInt for albumId failed");
            resultSet->Close();
            return E_INNER_FAIL;
        }
    } else {
        MEDIA_INFO_LOG("album_id column not found");
        albumId = -1;
    }
    resultSet->Close();
    respBody.albumId = albumId;
    return E_OK;
}

void MediaAlbumsService::ReportFirstDbStatus()
{
    if (MediaLibraryMetaRecovery::GetInstance().IsForceRebuilding()) {
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("unavailable",
            Notification::MediaLibraryNotifyNew::GetRebuildAvailabilityReason());
        return;
    }
    std::string cloneFlagStr = OHOS::system::GetParameter("multimedia.medialibrary.cloneFlag", "0");
    bool currentCloningStatus = (cloneFlagStr != "0");
    bool isRestoring = MediaLibraryRestore::GetInstance().IsRestoring();
    if (currentCloningStatus) {
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("unavailable",
            "Database occupied by Clone application");
    } else if (isRestoring) {
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("unavailable", "Database corrupted");
    } else {
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("available", "");
    }
}

void MediaAlbumsService::ReportCloneDbStatus(int32_t reverseCloneStatus)
{
    if (reverseCloneStatus <= 0) {
        std::string cloneFlagStr = OHOS::system::GetParameter("multimedia.medialibrary.cloneFlag", "0");
        if (cloneFlagStr != "0") {
            Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("unavailable",
                "Database occupied by Clone application");
            return;
        }
        Notification::MediaLibraryNotifyNew::AddDbAvailabilityItem("available", "");
        return;
    }
    const int32_t REVERSE_CLOSE_DATABASE = 1;
    const int32_t REVERSE_OPEN_DATABASE = 2;
    const int32_t REVERSE_ROLLBACK_CLOSE_DATABASE = 3;
    const int32_t REVERSE_ROLLBACK_OPEN_DATABASE = 4;
    const int32_t REVERSE_KVDB_CLOSE = 5;
    const int32_t REVERSE_KVDB_OPEN = 6;
    // 清理云切家XML
    const std::string smartdataRetainPath = MediaPathUtils::AdaptPreferencesPathForAllDevice(
        "/data/storage/el2/base/preferences/smartdata_retain.xml", false);
    if (MediaPureFileUtils::IsFileExists(smartdataRetainPath)) {
        if (MediaFileUtils::DeleteFile(smartdataRetainPath)) {
            MEDIA_INFO_LOG("Media_Reverse_Restore: Successfully deleted smartdata_retain.xml");
        } else {
            MEDIA_WARN_LOG("Media_Reverse_Restore: Failed to delete smartdata_retain.xml");
        }
    }
    if (reverseCloneStatus == REVERSE_CLOSE_DATABASE) {
        MEDIA_INFO_LOG("Media_Reverse_Restore: close database");
        const int32_t CLOSE_TIME_OUT_MS = 2 * 60 * 1000;
        MediaLibraryDataManager::GetInstance()->CloseRdbStore(true, CLOSE_TIME_OUT_MS);
    } else if (reverseCloneStatus == REVERSE_OPEN_DATABASE) {
        MEDIA_INFO_LOG("Media_Reverse_Restore: open database");
        MediaLibraryDataManager::GetInstance()->OpenRdbStore(true);
    } else if (reverseCloneStatus == REVERSE_ROLLBACK_CLOSE_DATABASE) {
        MEDIA_INFO_LOG("Media_Reverse_Restore: rollback close database");
        const int32_t ROLLBACK_CLOSE_TIME_OUT_MS = 2 * 60 * 60 * 1000;
        MediaLibraryDataManager::GetInstance()->CloseRdbStore(false, ROLLBACK_CLOSE_TIME_OUT_MS);
    } else if (reverseCloneStatus == REVERSE_ROLLBACK_OPEN_DATABASE) {
        MEDIA_INFO_LOG("Media_Reverse_Restore: rollback open database");
        MediaLibraryDataManager::GetInstance()->OpenRdbStore(false);
    } else if (reverseCloneStatus == REVERSE_KVDB_CLOSE) {
        HandleReverseKvDbClose();
    } else if (reverseCloneStatus == REVERSE_KVDB_OPEN) {
        HandleReverseKvDbOpen();
    }
}

void MediaAlbumsService::HandleReverseKvDbClose()
{
    MEDIA_INFO_LOG("Media_Reverse_Restore: closing all kvdb handles");
    bool allClosed = MediaLibraryKvStoreManager::GetInstance().ForceCloseAllKvStore();
    if (!allClosed) {
        MEDIA_ERR_LOG("Media_Reverse_Restore: close kvdb failed, skip notifying");
        return;
    }
    const std::string CLOSE_READY = "0";
    int32_t ret = SettingsDataManager::SetKvDbCloseStatus(CLOSE_READY);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("Media_Reverse_Restore: SetKvDbCloseStatus failed, ret=%{public}d", ret);
    } else {
        MEDIA_INFO_LOG("Media_Reverse_Restore: SetKvDbCloseStatus success");
    }
}

void MediaAlbumsService::HandleReverseKvDbOpen()
{
    MEDIA_INFO_LOG("Media_Reverse_Restore: reopening kvdb handles");
    bool dbRet = MediaLibraryKvStoreManager::GetInstance().ForceCloseAllKvStore();
    if (!dbRet) {
        MEDIA_ERR_LOG("Media_Reverse_Restore: close kvdb faild before reopen, skip notifying");
        return;
    }
    dbRet = MediaLibraryKvStoreManager::GetInstance().InitMonthAndYearKvStore(KvStoreRoleType::OWNER);
    if (!dbRet) {
        MEDIA_ERR_LOG("Media_Reverse_Restore: open kvdb faild, skip notifying");
        return;
    }
    const std::string OPEN_READY = "1";
    int32_t ret = SettingsDataManager::SetKvDbCloseStatus(OPEN_READY);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("Media_Reverse_Restore: SetKvDbCloseStatus failed, ret=%{public}d", ret);
    } else {
        MEDIA_INFO_LOG("Media_Reverse_Restore: SetKvDbCloseStatus success");
    }
}

int32_t MediaAlbumsService::AlbumChangeSetHiddenAttribute(const AlbumChangeSetHiddenAttributeDto &dto)
{
    bool valid =
        (dto.albumType == PhotoAlbumType::USER && dto.albumSubType == PhotoAlbumSubType::USER_GENERIC) ||
        (dto.albumType == PhotoAlbumType::SOURCE && dto.albumSubType == PhotoAlbumSubType::SOURCE_GENERIC) ||
        (dto.albumType == PhotoAlbumType::SOURCE &&
            dto.albumSubType == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER);
    CHECK_AND_RETURN_RET_LOG(valid, E_INVALID_VALUES, "Invalid albumType or albumSubType");
    int32_t ret =
        MediaLibraryAlbumOperations::AlbumChangeSetHiddenAttribute(dto.albumId, dto.fileHidden, dto.inherited);
    HiAudit::GetInstance().WriteForHide("SET_HIDDEN_ATTR", ret == E_OK ? "success" : "fail",
        1, to_string(dto.albumId), "");
    return ret;
}

int32_t MediaAlbumsService::AlbumChangeSetAlbumNameByFile(const AlbumChangeSetAlbumNameByFileDto &dto)
{
    bool valid =
        (dto.albumType == PhotoAlbumType::USER && dto.albumSubType == PhotoAlbumSubType::USER_GENERIC) ||
        (dto.albumType == PhotoAlbumType::SOURCE && dto.albumSubType == PhotoAlbumSubType::SOURCE_GENERIC) ||
        (dto.albumType == PhotoAlbumType::SOURCE &&
            dto.albumSubType == PhotoAlbumSubType::SOURCE_GENERIC_FROM_FILE_MANAGER);
    CHECK_AND_RETURN_RET_LOG(valid, E_INVALID_VALUES, "Invalid albumType or albumSubType");

    NativeRdb::ValuesBucket values;
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, dto.albumId);
    values.Put(PhotoAlbumColumns::ALBUM_NAME, dto.albumName);
    return MediaLibraryAlbumOperations::HandleSetAlbumNameRequest(values, predicates, true);
    return E_OK;
}

int32_t MediaAlbumsService::ModifyAlbumDefaultCoverOrder(const std::vector<DefaultCoverOrderInfo> &coverOrderInfos,
    bool disable, bool isAsyncRefreshAlbum)
{
    MEDIA_INFO_LOG("ModifyAlbumDefaultCoverOrder start, disable: %{public}d, isAsyncRefreshAlbum: %{public}d",
        disable, isAsyncRefreshAlbum);
    return MediaLibraryAlbumOperations::ModifyAlbumDefaultCoverOrder(coverOrderInfos, disable, isAsyncRefreshAlbum);
}

int32_t MediaAlbumsService::ModifyHiddenAlbumDefaultCoverOrder(
    const std::vector<DefaultCoverOrderInfo> &coverOrderInfos, bool disable, bool isAsyncRefreshAlbum)
{
    MEDIA_INFO_LOG("ModifyHiddenAlbumDefaultCoverOrder start, disable: %{public}d, isAsyncRefreshAlbum: %{public}d",
        disable, isAsyncRefreshAlbum);
    return MediaLibraryAlbumOperations::ModifyHiddenAlbumDefaultCoverOrder(coverOrderInfos,
        disable, isAsyncRefreshAlbum);
}

int32_t MediaAlbumsService::AddShareMember(const AddShareMemberReqBody &reqBody)
{
    return MediaLibraryAlbumOperations::AddShareMember(reqBody.albumId, reqBody.owner, reqBody.member, reqBody.status);
}

int32_t MediaAlbumsService::UpdateShareMemberStatus(const UpdateShareMemberStatusReqBody &reqBody)
{
    return MediaLibraryAlbumOperations::UpdateShareMemberStatus(reqBody.albumId, reqBody.owner,
        reqBody.member, reqBody.status);
}

int32_t MediaAlbumsService::DeleteShareMember(const DeleteShareMemberReqBody &reqBody)
{
    return MediaLibraryAlbumOperations::DeleteShareMember(reqBody.albumId, reqBody.owner, reqBody.member);
}

int32_t MediaAlbumsService::DeleteMemberShareAlbum(const DeleteMemberShareAlbumReqBody &reqBody)
{
    return MediaLibraryAlbumOperations::DeleteMemberShareAlbum(reqBody.owner, reqBody.albumIds);
}

int32_t MediaAlbumsService::SetShareCoverUri(const SetShareCoverUriReqBody &reqBody)
{
    return MediaLibraryAlbumOperations::SetShareCoverUri(reqBody.albumId, reqBody.owner, reqBody.coverUri);
}

int32_t MediaAlbumsService::ResetShareCoverUri(const ResetShareCoverUriReqBody &reqBody)
{
    return MediaLibraryAlbumOperations::ResetShareCoverUri(reqBody.albumId, reqBody.owner);
}

int32_t MediaAlbumsService::ChangeRequestAbsorbAlbum(int32_t albumId, int32_t absorbAlbumId)
{
    CHECK_AND_RETURN_RET_LOG(albumId > 0, E_INVALID_VALUES, "albumId <= 0");
    CHECK_AND_RETURN_RET_LOG(absorbAlbumId > 0, E_INVALID_VALUES, "absorbAlbumId <= 0");
    return MediaLibraryAlbumOperations::AbsorbAlbum(albumId, absorbAlbumId);
}

int32_t MediaAlbumsService::GetShareAlbumMember(
    const GetShareAlbumMemberReqBody &reqBody, GetShareAlbumMemberRespBody &respBody)
{
    MEDIA_INFO_LOG("GetShareAlbumMember start, albumId: %{public}d", reqBody.albumId);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "rdbStore is nullptr");

    std::string shareAlbumOwner = "";
    bool isOwnerOrMember = false;

    std::vector<NativeRdb::ValueObject> params = {NativeRdb::ValueObject(reqBody.albumId)};
    std::string sql = "SELECT share_album_owner FROM PhotoAlbum WHERE album_id = ?";
    auto resultSet = rdbStore->QuerySql(sql, params);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR,
        "Query PhotoAlbum failed, albumId: %{public}d not exist", reqBody.albumId);
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t columnIndex = 0;
        shareAlbumOwner = get<std::string>(ResultSetUtils::GetValFromColumn(
            PhotoAlbumColumns::SHARE_ALBUM_OWNER, resultSet, TYPE_STRING));
        respBody.owner = shareAlbumOwner;
        if (shareAlbumOwner == reqBody.owner) {
            isOwnerOrMember = true;
        }
    }
    resultSet->Close();

    std::string sql2 = "SELECT share_member, share_member_status FROM tab_share_album_member WHERE album_id = ?";
    auto shareAlbumMemberResultSet = rdbStore->QuerySql(sql2, params);
    CHECK_AND_RETURN_RET_LOG(shareAlbumMemberResultSet != nullptr, E_HAS_DB_ERROR,
        "Query tab_share_album_member failed, albumId: %{public}d not exist", reqBody.albumId);
    while (shareAlbumMemberResultSet->GoToNextRow() == NativeRdb::E_OK) {
        MemberInfoInner memberInfo;
        int32_t columnIndex = 0;
        memberInfo.member = get<std::string>(ResultSetUtils::GetValFromColumn(
            ShareMemberColumn::COLUMN_SHARE_MEMBER, shareAlbumMemberResultSet, TYPE_STRING));
        if (!isOwnerOrMember && memberInfo.member == reqBody.owner) {
            isOwnerOrMember = true;
        }
        memberInfo.status = get<int32_t>(ResultSetUtils::GetValFromColumn(
            ShareMemberColumn::COLUMN_SHARE_MEMBER_STATUS, shareAlbumMemberResultSet, TYPE_INT32));
        respBody.members.push_back(memberInfo);
    }
    shareAlbumMemberResultSet->Close();

    CHECK_AND_RETURN_RET_LOG(isOwnerOrMember, E_SHARE_ALBUM_INVALID_ID_ARG,
        "GetShareAlbumMember failed, not owner or member");
    MEDIA_INFO_LOG("GetShareAlbumMember end, members count: %{public}zu", respBody.members.size());
    return E_OK;
}
} // namespace OHOS::Media
