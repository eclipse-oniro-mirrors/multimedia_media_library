/*
* Copyright (C) 2025 Huawei Device Co., Ltd.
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
#define MLOG_TAG "CloneRestoreGroupPhoto"

#include "clone_restore_group_photo.h"

#include "media_log.h"
#include "backup_const.h"
#include "vision_column.h"
#include "medialibrary_errno.h"
#include "userfile_manager_types.h"
#include "backup_const_column.h"
#include "medialibrary_type_const.h"
#include "backup_file_utils.h"
#include "media_file_utils.h"
#include "result_set_utils.h"
#include "backup_database_utils.h"
#include "media_library_db_upgrade.h"
#include "medialibrary_unistore_manager.h"
#include "upgrade_restore_task_report.h"
#include "medialibrary_rdb_transaction.h"

namespace OHOS::Media {
const int32_t PAGE_SIZE = 200;
const std::string RESTORE_STATUS_SUCCESS = "1";

static std::string SubtypeList(const std::vector<int32_t> &subtypes)
{
    std::string subtypeList;
    for (size_t i = 0; i < subtypes.size(); i++) {
        if (i > 0) {
            subtypeList += ", ";
        }
        subtypeList += std::to_string(subtypes[i]);
    }
    return subtypeList;
}

static std::string GroupPhotoSubtypeList()
{
    return std::to_string(GROUP_PHOTO) + ", " +
           std::to_string(HUMAN_PET_GROUP_PHOTO) + ", " +
           std::to_string(PET_GROUP_PHOTO);
}

void CloneRestoreGroupPhoto::Init(int32_t sceneCode, const std::string &taskId, std::string restoreInfo,
    std::shared_ptr<NativeRdb::RdbStore> mediaLibraryRdb,
    std::shared_ptr<NativeRdb::RdbStore> mediaRdb, bool isCloudRestoreSatisfied)
{
    sceneCode_ = sceneCode;
    taskId_ = taskId;
    mediaLibraryRdb_ = mediaLibraryRdb;
    mediaRdb_ = mediaRdb;
    analysisType_ = "";
    restoreInfo_ = restoreInfo;
    isCloudRestoreSatisfied_ = isCloudRestoreSatisfied;
    subtypeList_ = GroupPhotoSubtypeList();
    MEDIA_INFO_LOG("isCloudRestoreSatisfied_ is %{public}d", (int)isCloudRestoreSatisfied_);
}

void CloneRestoreGroupPhoto::SetSubtypes(const std::vector<int32_t> &subtypes)
{
    CHECK_AND_RETURN_LOG(!subtypes.empty(), "SetSubtypes failed, subtypes is empty");
    subtypeList_ = SubtypeList(subtypes);
}

void CloneRestoreGroupPhoto::Restore(const std::unordered_map<int32_t, PhotoInfo> &photoInfoMap, bool isReverse)
{
    CHECK_AND_RETURN_LOG(mediaRdb_ != nullptr && mediaLibraryRdb_ != nullptr,
                         "GroupPhotoRestore failed, rdbStore is nullptr");
    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    photoInfoMap_ = photoInfoMap;
    int32_t ret = E_ERR;
    if (!isReverse) {
        bool hasPortrait = IsExistPortraitDataInOldDb();
        bool hasPet = IsExistPetDataInOldDb();
        CHECK_AND_RETURN_LOG(hasPortrait || hasPet,
                             "The old device does not have portrait or pet album, skip group photo clone");
        std::vector<int32_t> subtypes = { static_cast<int32_t>(HUMAN_PET_GROUP_PHOTO) };
        if (hasPortrait) {
            subtypes.push_back(static_cast<int32_t>(GROUP_PHOTO));
        }
        if (hasPet) {
            subtypes.push_back(static_cast<int32_t>(PET_GROUP_PHOTO));
        }
        ret = DeleteGroupPhotoAlbumInfoInNewDb(subtypes);
        CHECK_AND_RETURN_LOG(ret == E_OK, "fail to delete group photo album info in new db");
    }
    ret = RestoreGroupPhotoAlbumInfo(isReverse);
    CHECK_AND_RETURN_LOG(ret == E_OK, "fail to restore group photo album info");
    BackupDatabaseUtils::UpdateFaceTagsUnion(mediaLibraryRdb_);
    ret = RestoreMaps();
    CHECK_AND_RETURN_LOG(ret == E_OK, "fail to update analysis photo map status");
    int64_t end = MediaFileUtils::UTCTimeMilliSeconds();
    restoreTimeCost_ = end - start;
    ReportCloneRestoreGroupPhotoTask();
    MEDIA_INFO_LOG("TimeCost: GroupPhotoRestore: %{public}" PRId64, end - start);
}

std::vector<GroupPhotoAlbumDfx> CloneRestoreGroupPhoto::QueryGroupPhotoAlbumInOldDb(int32_t& offset, int32_t& rowCount)
{
    std::vector<GroupPhotoAlbumDfx> result;
    result.reserve(QUERY_COUNT);

    const std::string querySql = "SELECT album_name, cover_uri, tag_id, group_tag, count "
        "FROM AnalysisAlbum "
        "WHERE album_type = ? "
        "AND album_subtype IN (" + GroupPhotoSubtypeList() + ") "
        "LIMIT ?, ?";

    std::vector<NativeRdb::ValueObject> bindArgs = { SMART, offset, QUERY_COUNT };
    CHECK_AND_RETURN_RET_LOG(this->mediaRdb_ != nullptr, result, "Media_Restore: mediaRdb_ is null.");
    auto resultSet = mediaRdb_->QuerySql(querySql, bindArgs);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, result, "Query resultSql is null.");

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        GroupPhotoAlbumDfx dfxInfo;
        dfxInfo.albumName = BackupDatabaseUtils::GetOptionalValue<std::string>(resultSet, ANALYSIS_COL_ALBUM_NAME);
        dfxInfo.coverUri = BackupDatabaseUtils::GetOptionalValue<std::string>(resultSet, ANALYSIS_COL_COVER_URI);
        dfxInfo.tagId = BackupDatabaseUtils::GetOptionalValue<std::string>(resultSet, ANALYSIS_COL_TAG_ID);
        dfxInfo.groupTag = BackupDatabaseUtils::GetOptionalValue<std::string>(resultSet, ANALYSIS_COL_GROUP_TAG);
        dfxInfo.count = BackupDatabaseUtils::GetOptionalValue<int32_t>(resultSet, ANALYSIS_COL_COUNT);

        result.push_back(dfxInfo);
    }
    resultSet->GetRowCount(rowCount);
    resultSet->Close();
    return result;
}

void CloneRestoreGroupPhoto::RecordOldGroupPhotoAlbumDfx()
{
    int32_t offset {0};
    int32_t rowCount {0};
    std::vector<GroupPhotoAlbumDfx> albums;

    do {
        auto batchResults = QueryGroupPhotoAlbumInOldDb(offset, rowCount);
        if (!batchResults.empty()) {
            albums.insert(albums.end(), batchResults.begin(), batchResults.end());
        }

        offset += QUERY_COUNT;
    } while (rowCount > 0);

    for (const auto& album : albums) {
        GroupPhotoAlbumDfx dfxInfo;
        if (album.albumName.has_value()) {
            dfxInfo.albumName = album.albumName.value();
        }
        if (album.coverUri.has_value()) {
            auto uriParts = BackupDatabaseUtils::SplitString(album.coverUri.value(), '/');
            if (uriParts.size() >= COVER_URI_NUM) {
                std::string fileName = uriParts[uriParts.size() - 1];
                dfxInfo.coverUri = BackupFileUtils::GarbleFileName(fileName);
            }
        }
        if (album.tagId.has_value()) {
            dfxInfo.tagId = album.tagId.value();
        }
        if (album.groupTag.has_value()) {
            dfxInfo.groupTag = album.groupTag.value();
        }
        if (album.count.has_value()) {
            dfxInfo.count = album.count.value();
        }

        groupPhotoAlbumDfx_.push_back(dfxInfo);
    }
}

std::unordered_set<std::string> CloneRestoreGroupPhoto::QueryAllGroupTag()
{
    std::unordered_set<std::string> result;
    std::vector<std::string> groupTags;
    for (const auto& oldAlbum : groupPhotoAlbumDfx_) {
        if (oldAlbum.groupTag.has_value()) {
            groupTags.push_back(oldAlbum.groupTag.value());
        }
    }

    CHECK_AND_RETURN_RET_LOG(!groupTags.empty(), result, "No valid group_tags found in old albums");

    std::string querySql = "SELECT group_tag FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE tag_id IN (" + BackupDatabaseUtils::JoinSQLValues<string>(groupTags, ", ") + ")";

    auto resultSet = BackupDatabaseUtils::GetQueryResultSet(mediaLibraryRdb_, querySql);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, result, "Query resultSet is null.");

    std::string dfxInfo;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        dfxInfo =
            BackupDatabaseUtils::GetOptionalValue<std::string>(resultSet, ANALYSIS_COL_GROUP_TAG).value_or("");
        result.insert(dfxInfo);
    }

    resultSet->Close();
    return result;
}

void CloneRestoreGroupPhoto::LogGroupPhotoCloneDfx()
{
    std::vector<std::string> failedAlbums;
    std::unordered_set<std::string> existingGroupTags = QueryAllGroupTag();

    for (const auto& oldAlbum : groupPhotoAlbumDfx_) {
        if (!oldAlbum.groupTag.has_value()) {
            continue;
        }

        if (existingGroupTags.find(oldAlbum.groupTag.value()) == existingGroupTags.end()) {
            std::string albumInfo = "Album: " + oldAlbum.albumName.value_or("Unknown") +
                ", GroupTag: " + oldAlbum.groupTag.value() +
                ", Cover: " + oldAlbum.coverUri.value_or("Unknown") +
                ", Count: " + std::to_string(oldAlbum.count.value_or(0));
            failedAlbums.push_back(albumInfo);
        }
    }

    if (!failedAlbums.empty()) {
        MEDIA_ERR_LOG("Following group photo albums failed to clone completely:");
        for (const auto& failedAlbum : failedAlbums) {
            MEDIA_ERR_LOG("%{public}s", failedAlbum.c_str());
        }
    } else {
        MEDIA_INFO_LOG("All group photo albums cloned successfully");
    }

    MEDIA_INFO_LOG("Stat: Total albums: %{public}zu, Failed albums count: %{public}zu",
        groupPhotoAlbumDfx_.size(), failedAlbums.size());
}

int32_t CloneRestoreGroupPhoto::QueryGroupPhotoAlbumTbl(const std::vector<std::string>& commonColumns,
    bool isReverse)
{
    int32_t rowCount = 0;
    int32_t offset = 0;
    std::string queryColumns = BackupDatabaseUtils::JoinValues<string>(commonColumns, ", ");
    std::string querySql =
        "SELECT " + queryColumns +
        " FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE ";
    std::string whereClause = "(" +
        SMARTALBUM_DB_ALBUM_TYPE + " = " + std::to_string(SMART) + " AND " +
        "album_subtype" + " IN (" + subtypeList_ + ") AND (" + ANALYSIS_COL_IS_REMOVED +
        " != 1 OR " + ANALYSIS_COL_IS_REMOVED + " IS NULL))";
    AppendExtraWhereClause(whereClause);
    querySql += whereClause;
    GetMaxAlbumId();
    int32_t albumIdNow = maxAnalysisAlbumId_;
    do {
        std::string querySqlEachRound = querySql + " LIMIT " +
            std::to_string(offset) + ", " + std::to_string(QUERY_COUNT);
        auto resultSet = BackupDatabaseUtils::GetQueryResultSet(mediaRdb_, querySqlEachRound);
        CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Query resultSql is null.");
        while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
            AnalysisAlbumTbl groupPhotoAlbumTbl;
            ParseAlbumResultSet(resultSet, groupPhotoAlbumTbl);
            groupPhotoAlbumTbl.albumIdNew = isReverse ? groupPhotoAlbumTbl.albumIdOld :
                std::make_optional<int32_t>(++albumIdNow);
            groupPhotoAlbumInfos_.emplace_back(groupPhotoAlbumTbl);
            if (!isReverse && groupPhotoAlbumTbl.tagId.has_value() && groupPhotoAlbumTbl.coverUri.has_value()) {
                coverUriInfo_.emplace_back(groupPhotoAlbumTbl.tagId.value(),
                    std::make_pair(groupPhotoAlbumTbl.coverUri.value(),
                    groupPhotoAlbumTbl.isCoverSatisfied.value_or(INVALID_COVER_SATISFIED_STATUS)));
            }
        }
        resultSet->GetRowCount(rowCount);
        resultSet->Close();
        offset += QUERY_COUNT;
    } while (rowCount == QUERY_COUNT);
    return E_OK;
}

bool CloneRestoreGroupPhoto::QueryGroupPhotoAlbumIds(std::unordered_map<std::string, int32_t> &ids)
{
    auto rows = mediaLibraryRdb_->QuerySql("SELECT album_id, tag_id, album_subtype FROM AnalysisAlbum "
        "WHERE album_type = ? AND album_subtype IN (" + GroupPhotoSubtypeList() + ") AND tag_id IS NOT NULL "
        "AND tag_id <> '' AND (is_removed <> 1 OR is_removed IS NULL) ORDER BY album_id",
        std::vector<std::string> { std::to_string(static_cast<int32_t>(PhotoAlbumType::SMART)) });
    return ResultSetUtils::ReadRows(rows, [this, &ids](const auto &row) {
        int32_t id = 0;
        std::string tag;
        int32_t subtype = 0;
        CHECK_AND_RETURN_RET(ResultSetUtils::TryGetValue(ANALYSIS_COL_ALBUM_ID, row, id) && id > 0 &&
            ResultSetUtils::TryGetValue(ANALYSIS_COL_TAG_ID, row, tag) &&
            ResultSetUtils::TryGetValue(ANALYSIS_COL_ALBUM_SUBTYPE, row, subtype), false);
        ids.try_emplace(BuildAlbumRowKey(tag, subtype), id);
        return true;
    });
}

int32_t CloneRestoreGroupPhoto::InsertGroupPhotoAlbum(bool isReverse)
{
    hasReusedAlbum_ = false;
    std::unordered_map<std::string, int32_t> existingIds;
    if (isReverse && !groupPhotoAlbumInfos_.empty() && !QueryGroupPhotoAlbumIds(existingIds)) {
        MEDIA_ERR_LOG("Failed to query existing group photo albums");
        return E_HAS_DB_ERROR;
    }
    std::unordered_set<int32_t> committedSourceIds;
    std::unordered_map<std::string, int32_t> insertSourceIds;
    // Keep the original single empty-batch attempt when there are no albums.
    const size_t querySize = groupPhotoAlbumInfos_.empty() ? 1 : groupPhotoAlbumInfos_.size();
    for (size_t offset = 0; offset < querySize; offset += QUERY_COUNT) {
        std::vector<NativeRdb::ValuesBucket> values;
        std::vector<int32_t> sourceIds;
        for (size_t index = 0; index < QUERY_COUNT && index + offset < groupPhotoAlbumInfos_.size(); index++) {
            const auto &album = groupPhotoAlbumInfos_[index + offset];
            const int32_t sourceId = album.albumIdOld.value_or(0);
            if (isReverse && album.tagId.has_value() && !album.tagId->empty() &&
                (existingIds.count(BuildAlbumRowKey(*album.tagId, album.albumSubtype.value_or(0))) > 0 ||
                !insertSourceIds.try_emplace(BuildAlbumRowKey(*album.tagId, album.albumSubtype.value_or(0)),
                    sourceId).second)) {
                continue;
            }
            NativeRdb::ValuesBucket value;
            GetAnalysisAlbumInsertValue(value, album);
            values.emplace_back(value);
            if (album.albumIdOld.has_value()) {
                sourceIds.push_back(sourceId);
            }
        }
        int64_t rowNum = 0;
        int32_t errCode = BatchInsertWithRetry("AnalysisAlbum", values, rowNum);
        if (errCode == E_OK && rowNum == static_cast<int64_t>(values.size())) {
            committedSourceIds.insert(sourceIds.begin(), sourceIds.end());
        } else {
            int64_t failNums = static_cast<int64_t>(values.size()) - rowNum;
            ErrorInfo errorInfo(RestoreError::INSERT_FAILED, 0, std::to_string(errCode),
                "insert into AnalysisAlbum fail, num:" + std::to_string(failNums));
            UpgradeRestoreTaskReport().SetSceneCode(sceneCode_).SetTaskId(taskId_).ReportError(errorInfo);
            albumFailedCnt_ += failNums;
        }
        albumSuccessCnt_ += rowNum;
    }
    UpdateRestoredAlbumIds(committedSourceIds, existingIds, insertSourceIds);
    return E_OK;
}

void CloneRestoreGroupPhoto::UpdateRestoredAlbumIds(const std::unordered_set<int32_t> &committedSourceIds,
    const std::unordered_map<std::string, int32_t> &existingIds,
    const std::unordered_map<std::string, int32_t> &insertSourceIds)
{
    CHECK_AND_RETURN(!groupPhotoAlbumInfos_.empty());
    auto rows = mediaLibraryRdb_->QuerySql("SELECT album_id, tag_id, album_subtype FROM AnalysisAlbum "
        "WHERE album_subtype IN (" + GroupPhotoSubtypeList() + ") AND album_id > ?",
        std::vector<std::string> { std::to_string(maxAnalysisAlbumId_) });

    std::unordered_map<std::string, int32_t> ids;
    const bool complete = ResultSetUtils::ReadRows(rows, [this, &ids](const auto &row) {
        int32_t id = 0;
        std::string tag;
        int32_t subtype = 0;
        CHECK_AND_RETURN_RET(ResultSetUtils::TryGetValue(ANALYSIS_COL_ALBUM_ID, row, id) && id > 0 &&
            ResultSetUtils::TryGetValue(ANALYSIS_COL_TAG_ID, row, tag) &&
            ResultSetUtils::TryGetValue(ANALYSIS_COL_ALBUM_SUBTYPE, row, subtype), false);
        const auto [it, inserted] = ids.emplace(BuildAlbumRowKey(tag, subtype), id);
        if (!inserted) {
            it->second = 0;
        }
        return true;
    });
    int32_t unresolvedCount = 0;
    for (auto &album : groupPhotoAlbumInfos_) {
        const std::string rowKey = BuildAlbumRowKey(album.tagId.value_or(""), album.albumSubtype.value_or(0));
        const auto existing = existingIds.find(rowKey);
        const auto found = ids.find(rowKey);
        const int32_t sourceId = album.albumIdOld.value_or(0);
        const auto inserted = insertSourceIds.find(rowKey);
        const int32_t insertedSourceId = inserted == insertSourceIds.end() ? sourceId : inserted->second;
        const bool committed = committedSourceIds.count(insertedSourceId) > 0;
        int32_t finalId = existing != existingIds.end() ? existing->second : 0;
        if (finalId == 0 && complete && committed && found != ids.end()) {
            finalId = found->second;
        }
        album.albumIdNew = finalId > 0 ? std::make_optional(finalId) : std::nullopt;
        hasReusedAlbum_ = hasReusedAlbum_ ||
            (finalId > 0 && (existing != existingIds.end() || insertedSourceId != sourceId));
        unresolvedCount += finalId <= 0 && committed;
        CHECK_AND_CONTINUE(albumRestoreObserver_);
        albumRestoreObserver_({sourceId, finalId, 0, album.albumSubtype.value_or(0), finalId > 0});
    }
    CHECK_AND_RETURN(unresolvedCount > 0);
    ErrorInfo errorInfo(RestoreError::UPDATE_FAILED, unresolvedCount, std::to_string(E_HAS_DB_ERROR),
        "Failed to resolve restored group photo album IDs");
    UpgradeRestoreTaskReport().SetSceneCode(sceneCode_).SetTaskId(taskId_).ReportError(errorInfo);
}

void CloneRestoreGroupPhoto::RestoreReverseCoverUris()
{
    std::unordered_map<int32_t, const AnalysisAlbumTbl *> coverAlbums;
    for (const auto &album : groupPhotoAlbumInfos_) {
        if (album.albumIdNew && album.tagId && album.coverUri) {
            coverAlbums[*album.albumIdNew] = &album;
        }
    }
    CHECK_AND_RETURN(!coverAlbums.empty() && !photoInfoMap_.empty());

    std::unordered_map<std::string, int32_t> oldToNewFileId;
    oldToNewFileId.reserve(photoInfoMap_.size());
    for (const auto &[fileIdOld, photo] : photoInfoMap_) {
        oldToNewFileId.emplace(std::to_string(fileIdOld), photo.fileIdNew);
    }

    constexpr int32_t userSetting = static_cast<int32_t>(CoverSatisfiedType::USER_SETTING);
    constexpr int32_t userSettingEdited = static_cast<int32_t>(CoverSatisfiedType::USER_SETTING_EDITE);
    std::vector<std::vector<NativeRdb::ValueObject>> updates;
    for (const auto &[albumId, album] : coverAlbums) {
        std::string uri = ProcessUriAndGenNew(*album->tagId, *album->coverUri, oldToNewFileId, photoInfoMap_);
        CHECK_AND_CONTINUE(!uri.empty());
        const int32_t satisfied = album->isCoverSatisfied.value_or(INVALID_COVER_SATISFIED_STATUS);
        const int32_t albumSubtype = album->albumSubtype.value_or(static_cast<int32_t>(PhotoAlbumSubType::GROUP_PHOTO));
        updates.push_back({std::move(uri), satisfied, albumId, albumSubtype,
            satisfied, userSetting, userSettingEdited, userSetting, userSettingEdited});
    }
    CHECK_AND_RETURN(!updates.empty());

    const std::string sql = "UPDATE AnalysisAlbum SET cover_uri = ?, "
        "is_cover_satisfied = COALESCE(NULLIF(?, 0), is_cover_satisfied) "
        "WHERE album_id = ? AND album_subtype = ? AND "
        "(? IN (?, ?) OR COALESCE(is_cover_satisfied, 0) NOT IN (?, ?))";
    TransactionOperations trans {__func__};
    trans.SetBackupRdbStore(mediaLibraryRdb_);
    std::function<int(void)> update = [&]() -> int {
        for (const auto &args : updates) {
            int32_t updateRet = trans.ExecuteSql(sql, args);
            CHECK_AND_RETURN_RET(updateRet == E_OK, updateRet);
        }
        return E_OK;
    };
    int32_t ret = trans.RetryTrans(update, true);
    CHECK_AND_PRINT_LOG(ret == E_OK, "Failed to restore reverse group photo covers, ret: %{public}d", ret);
}

int32_t CloneRestoreGroupPhoto::RestoreGroupPhotoAlbumInfo(bool isReverse)
{
    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    RecordOldGroupPhotoAlbumDfx();

    std::string querySql =  "SELECT count(1) AS count FROM " + ANALYSIS_ALBUM_TABLE + " WHERE ";
    std::string whereClause = "(" + ANALYSIS_COL_ALBUM_TYPE + " = " + std::to_string(SMART) + " AND " +
        ANALYSIS_COL_ALBUM_SUBTYPE + " IN (" + subtypeList_ + ") AND (" + ANALYSIS_COL_IS_REMOVED +
        " != 1 OR " + ANALYSIS_COL_IS_REMOVED + " IS NULL))";
    AppendExtraWhereClause(whereClause);
    querySql += whereClause;
    int32_t totalNumber = BackupDatabaseUtils::QueryInt(mediaRdb_, querySql, CUSTOM_COUNT);
    MEDIA_INFO_LOG("QueryGroupPhotoAlbum totalNumber = %{public}d", totalNumber);

    std::vector<std::string> commonColumn = BackupDatabaseUtils::GetCommonColumnInfos(mediaRdb_, mediaLibraryRdb_,
        ANALYSIS_ALBUM_TABLE);
    std::vector<std::string> commonColumns = BackupDatabaseUtils::FilterExcludedColumns(commonColumn,
        EXCLUDED_GROUP_PHOTO_COLUMNS);
    int32_t ret = QueryGroupPhotoAlbumTbl(commonColumns, isReverse);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "fail to query group photo record, ret is %{public}d", ret);
    ret = InsertGroupPhotoAlbum(isReverse);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "fail to insert group photo record, ret is %{public}d", ret);
    if (isReverse) {
        RestoreReverseCoverUris();
    } else {
        GenNewCoverUris(coverUriInfo_);
    }
    LogGroupPhotoCloneDfx();
    int64_t end = MediaFileUtils::UTCTimeMilliSeconds();
    migrateGroupPhotoTotalTimeCost_ += end - start;
    return E_OK;
}

NativeRdb::ValuesBucket CloneRestoreGroupPhoto::GetMapInsertValue(int32_t albumId, int32_t fileId,
    std::optional<int32_t> &order)
{
    NativeRdb::ValuesBucket value;
    value.PutInt("map_album", albumId);
    value.PutInt("map_asset", fileId);
    CHECK_AND_EXECUTE(!order.has_value(), value.PutInt("order_position", order.value()));
    return value;
}

void CloneRestoreGroupPhoto::ParseMapInsertValues(std::vector<NativeRdb::ValuesBucket> &values,
    std::shared_ptr<NativeRdb::ResultSet> resultSet)
{
    lastIdOfMap_ = GetInt32Val("rowid", resultSet);

    std::optional<int32_t> oldFileId = BackupDatabaseUtils::GetOptionalValue<int32_t>(resultSet, "map_asset");
    bool exceptCond = oldFileId.has_value() && photoInfoMap_.count(oldFileId.value()) > 0;
    CHECK_AND_RETURN_LOG(exceptCond, "the query oldFileId is invalid!");
    PhotoInfo photoInfo = photoInfoMap_.at(oldFileId.value());

    std::optional<int32_t> oldAlbumId = BackupDatabaseUtils::GetOptionalValue<int32_t>(resultSet, "map_album");
    CHECK_AND_RETURN_LOG(oldAlbumId.has_value(), "the query oldAlbumId is invalid!");
    auto it = std::find_if(groupPhotoAlbumInfos_.begin(), groupPhotoAlbumInfos_.end(),
        [oldAlbumId](const AnalysisAlbumTbl& info) {
            return info.albumIdOld.has_value() && info.albumIdOld.value() == oldAlbumId.value();
        });
    CHECK_AND_RETURN_LOG(it != groupPhotoAlbumInfos_.end() && it->albumIdNew.has_value(),
        "not find the needed album info, oldAlbumId: %{public}d", oldAlbumId.value());

    std::optional<int32_t> order = std::nullopt;
    CHECK_AND_EXECUTE(!isMapOrder_,
        order = BackupDatabaseUtils::GetOptionalValue<int32_t>(resultSet, "order_position"));
    values.emplace_back(GetMapInsertValue(it->albumIdNew.value(), photoInfo.fileIdNew, order));
    std::lock_guard<mutex> lock(counterMutex_);
    std::string reportAlbumName = std::to_string(it->albumIdNew.value());
    CHECK_AND_EXECUTE(!it->albumName.has_value(), reportAlbumName += "_" + it->albumName.value());
    CHECK_AND_EXECUTE(albumPhotoCounter_.count(reportAlbumName) != 0,
        albumPhotoCounter_[reportAlbumName] = 0);
    albumPhotoCounter_[reportAlbumName]++;
}

void CloneRestoreGroupPhoto::UpdateMapInsertValues(std::vector<NativeRdb::ValuesBucket> &values)
{
    const std::string QUERY_SQL = "SELECT map.rowid, map.* FROM AnalysisPhotoMap AS map "
        " INNER JOIN AnalysisAlbum AS a ON map.map_album = a.album_id "
        " WHERE a.album_subtype IN (" + subtypeList_ + ")"
        " AND (a.is_removed != 1 OR a.is_removed IS NULL) "
        " AND map.rowid > ? ORDER BY map.rowid LIMIT ? ";
    std::vector<NativeRdb::ValueObject> params = { lastIdOfMap_, PAGE_SIZE };
    auto resultSet = BackupDatabaseUtils::QuerySql(mediaRdb_, QUERY_SQL, params);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "query AnalysisPhotoMap err!");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        ParseMapInsertValues(values, resultSet);
    }
    resultSet->Close();
}

void CloneRestoreGroupPhoto::InsertAnalysisPhotoMap(std::vector<NativeRdb::ValuesBucket> &values)
{
    int64_t rowNum = 0;
    int32_t errCode = E_OK;
    if (hasReusedAlbum_ && !values.empty()) {
        TransactionOperations trans {__func__};
        trans.SetBackupRdbStore(mediaLibraryRdb_);
        std::function<int(void)> insert = [&]() {
            return trans.BatchInsert(rowNum, ANALYSIS_PHOTO_MAP_TABLE, values,
                NativeRdb::ConflictResolution::ON_CONFLICT_IGNORE);
        };
        errCode = trans.RetryTrans(insert, true);
    } else {
        errCode = BatchInsertWithRetry("AnalysisPhotoMap", values, rowNum);
    }
    if (errCode != E_OK || (!hasReusedAlbum_ && rowNum != static_cast<int64_t>(values.size()))) {
        int64_t failNums = static_cast<int64_t>(values.size()) - rowNum;
        ErrorInfo errorInfo(RestoreError::INSERT_FAILED, 0, std::to_string(errCode),
            "insert into AnalysisPhotoMap fail, num:" + std::to_string(failNums));
        UpgradeRestoreTaskReport().SetSceneCode(sceneCode_).SetTaskId(taskId_).ReportError(errorInfo);
        mapFailedCnt_ += failNums;
    }
    mapSuccessCnt_ += rowNum;
}

void CloneRestoreGroupPhoto::RestoreMapsBatch()
{
    std::vector<NativeRdb::ValuesBucket> values;
    int64_t startUpdateTime = MediaFileUtils::UTCTimeMilliSeconds();
    UpdateMapInsertValues(values);
    int64_t startInsertTime = MediaFileUtils::UTCTimeMilliSeconds();
    InsertAnalysisPhotoMap(values);
    int64_t endTime = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("TimeCost: UpdateMapInsertValues: %{public}" PRId64 ", InsertAnalysisPhotoMap: %{public}" PRId64,
        startInsertTime - startUpdateTime, endTime - startInsertTime);
}

int32_t CloneRestoreGroupPhoto::RestoreMaps()
{
    int64_t startCloneTime = MediaFileUtils::UTCTimeMilliSeconds();
    isMapOrder_ = IsMapColumnOrderExist();
    const std::string QUERY_TOTAL_COUNT_SQL = "SELECT count(1) AS count FROM AnalysisPhotoMap AS map "
        " INNER JOIN AnalysisAlbum AS a ON map.map_album = a.album_id "
        " WHERE a.album_subtype IN (" + subtypeList_ + ")"
        " AND (a.is_removed != 1 OR a.is_removed IS NULL)";
    int32_t totalNumber = BackupDatabaseUtils::QueryInt(mediaRdb_, QUERY_TOTAL_COUNT_SQL, "count");
    for (int32_t offset = 0; offset < totalNumber; offset += QUERY_COUNT) {
        RestoreMapsBatch();
    }
    int64_t endCloneTime = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_DEBUG_LOG("Restore maps timecost of group photo album is %{public}" PRId64 "ms",
        endCloneTime - startCloneTime);
    return E_OK;
}

void CloneRestoreGroupPhoto::ReportRestoreTaskOfTotal()
{
    std::stringstream totalReport;
    totalReport << "timeCost: " << restoreTimeCost_ <<
        "; GROUP_PHOTO_ALBUM: max_id: " << maxAnalysisAlbumId_ << ", success: " << albumSuccessCnt_ <<
        ", deletedAlbum: " << albumDeleteCnt_ << ", failed: " << albumFailedCnt_ <<
        "; MAP: success: " << mapSuccessCnt_ << ", failed: " << mapFailedCnt_;
    UpgradeRestoreTaskReport().SetSceneCode(sceneCode_).SetTaskId(taskId_)
        .Report("CLONE_RESTORE_GROUP_PHOTO_TOTAL", RESTORE_STATUS_SUCCESS, totalReport.str());
}

void CloneRestoreGroupPhoto::ReportRestoreTaskOfAlbumStats()
{
    int32_t maxCnt = 0;
    int32_t totalCnt = 0;
    for (const auto &counter : albumPhotoCounter_) {
        maxCnt = maxCnt > counter.second ? maxCnt : counter.second;
        totalCnt += counter.second;
    }
    double meanCnt = albumPhotoCounter_.size() == 0 ? 0 : (double) totalCnt / albumPhotoCounter_.size();
    std::stringstream albumStatsReport;
    albumStatsReport << "AlbumNumber: " << albumPhotoCounter_.size() << ", maxAssetCount: " << maxCnt
        << ", meanAssetCount: " << meanCnt << ", totalAssetCount: " << totalCnt;
    UpgradeRestoreTaskReport().SetSceneCode(sceneCode_).SetTaskId(taskId_)
        .Report("CLONE_RESTORE_GROUP_PHOTO_ALBUM_STATS", RESTORE_STATUS_SUCCESS, albumStatsReport.str());
}

void CloneRestoreGroupPhoto::ReportRestoreTaskOfAlbumInfo()
{
    for (const auto &counter : albumPhotoCounter_) {
        std::stringstream albumInfoReport;
        albumInfoReport << "albumName: " << counter.first << ", photo count: " << counter.second;
        UpgradeRestoreTaskReport().SetSceneCode(sceneCode_).SetTaskId(taskId_)
            .ReportInAudit("CLONE_RESTORE_GROUP_PHOTO_ALBUM_INFO", RESTORE_STATUS_SUCCESS, albumInfoReport.str());
    }
}

void CloneRestoreGroupPhoto::ReportCloneRestoreGroupPhotoTask()
{
    ReportRestoreTaskOfTotal();
    ReportRestoreTaskOfAlbumStats();
    ReportRestoreTaskOfAlbumInfo();
}

bool CloneRestoreGroupPhoto::IsExistPortraitDataInOldDb()
{
    int index;
    int32_t value = -1;
    std::string querySql = "SELECT COUNT(1) FROM AnalysisAlbum WHERE album_type = 4096 AND album_subtype = 4102";
    AppendExtraWhereClause(querySql);
    auto resultSet = BackupDatabaseUtils::QuerySql(mediaRdb_, querySql);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, false, "query analysis portrait album err!");
    int32_t ret = resultSet->GoToFirstRow();
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, false, "fail to go to first row!");
    ret = resultSet->GetColumnIndex("COUNT(1)", index);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, false, "fail to get colunm index!");
    ret = resultSet->GetInt(index, value);
    resultSet->Close();
    return value > 0;
}

bool CloneRestoreGroupPhoto::IsExistPetDataInOldDb()
{
    int32_t index = -1;
    int32_t value = -1;
    std::string querySql = "SELECT COUNT(1) FROM AnalysisAlbum WHERE album_type = " +
        std::to_string(static_cast<int32_t>(PhotoAlbumType::SMART)) + " AND album_subtype = " +
        std::to_string(static_cast<int32_t>(PhotoAlbumSubType::PET));
    AppendExtraWhereClause(querySql);
    auto resultSet = BackupDatabaseUtils::QuerySql(mediaRdb_, querySql);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, false, "query analysis pet album err!");
    int32_t ret = resultSet->GoToFirstRow();
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, false, "fail to go to first row!");
    ret = resultSet->GetColumnIndex("COUNT(1)", index);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, false, "fail to get column index!");
    ret = resultSet->GetInt(index, value);
    resultSet->Close();
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, false, "fail to get count!");
    return value > 0;
}

std::string CloneRestoreGroupPhoto::BuildAlbumRowKey(const std::string &tagId, int32_t albumSubtype) const
{
    return std::to_string(albumSubtype) + std::string(1, '\x1f') + tagId;
}

int32_t CloneRestoreGroupPhoto::DeleteGroupPhotoAlbumInNewDb(const std::vector<std::string> &deletedAlbumIds)
{
    CHECK_AND_RETURN_RET(!deletedAlbumIds.empty(), E_ERR);
    int32_t deleteRows = 0;
    NativeRdb::AbsRdbPredicates deletePredicates("AnalysisAlbum");
    deletePredicates.In("album_id", deletedAlbumIds);
    BackupDatabaseUtils::Delete(deletePredicates, deleteRows, mediaLibraryRdb_);
    albumDeleteCnt_ += deleteRows;
    MEDIA_INFO_LOG("delete exist analysis group photo album, delete nums: %{public}d", deleteRows);
    return deleteRows;
}

int32_t CloneRestoreGroupPhoto::DeleteGroupPhotoMapInNewDb(const std::vector<std::string> &deletedAlbumIds)
{
    CHECK_AND_RETURN_RET(!deletedAlbumIds.empty(), E_ERR);
    int32_t deleteRows = 0;
    NativeRdb::AbsRdbPredicates deletePredicates("AnalysisPhotoMap");
    deletePredicates.In("map_album", deletedAlbumIds);
    BackupDatabaseUtils::Delete(deletePredicates, deleteRows, mediaLibraryRdb_);
    MEDIA_INFO_LOG("delete exist analysis group photo album map, delete nums: %{public}d", deleteRows);
    return deleteRows;
}

int32_t CloneRestoreGroupPhoto::DeleteGroupPhotoAlbumInfoInNewDb(const std::vector<int32_t> &subtypes)
{
    if (subtypes.empty()) {
        MEDIA_INFO_LOG("No group photo album subtype needs to be deleted in new database");
        return E_OK;
    }

    std::vector<string> deletedGroupPhotoAlbumIds;
    const std::string querySql = "SELECT album_id FROM AnalysisAlbum "
        "WHERE album_type = 4096 AND album_subtype IN (" + SubtypeList(subtypes) + ")";
    auto resultSet = BackupDatabaseUtils::QuerySql(mediaLibraryRdb_, querySql);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_ERR, "query analysis group photo album err!");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t albumId = GetInt32Val(ANALYSIS_COL_ALBUM_ID, resultSet);

        deletedGroupPhotoAlbumIds.push_back(std::to_string(albumId));
    }
    resultSet->Close();
    if (deletedGroupPhotoAlbumIds.size() == 0) {
        MEDIA_INFO_LOG("No group photo album needs to be deleted in new database");
        return E_OK;
    }
    int32_t ret = DeleteGroupPhotoMapInNewDb(deletedGroupPhotoAlbumIds);
    CHECK_AND_RETURN_RET_LOG(ret >= 0, E_ERR, "fail to delete group photo map in new medialibrary database");
    ret = DeleteGroupPhotoAlbumInNewDb(deletedGroupPhotoAlbumIds);
    CHECK_AND_RETURN_RET_LOG(ret >= 0, E_ERR, "fail to delete group photo album in new medialibrary database");
    return E_OK;
}
}   // OHOS::Media
