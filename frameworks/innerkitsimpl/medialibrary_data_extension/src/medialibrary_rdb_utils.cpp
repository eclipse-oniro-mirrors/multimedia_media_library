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

#include "medialibrary_rdb_utils.h"

#include "media_analysis_helper.h"
#include "media_app_uri_permission_column.h"
#include "media_column.h"
#include "media_file_uri.h"
#include "media_refresh_album_column.h"
#include "medialibrary_album_helper.h"
#include "medialibrary_album_fusion_utils.h"
#include "medialibrary_business_record_column.h"
#include "medialibrary_data_manager_utils.h"
#include "medialibrary_notify.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_tracer.h"
#include "permission_utils.h"
#include "result_set_utils.h"
#include "vision_image_face_column.h"
#include "vision_pet_face_column.h"
#include "vision_total_column.h"
#include "location_column.h"
#include "search_column.h"
#include "story_cover_info_column.h"
#include "shooting_mode_column.h"
#include "photo_query_filter.h"
#include "power_efficiency_manager.h"
#include "rdb_sql_utils.h"
#include "medialibrary_restore.h"
#include "album_accurate_refresh_manager.h"
#include "refresh_business_name.h"
#include "accurate_common_data.h"
#ifdef MEDIALIBRARY_LAKE_SUPPORT
#include "lake_file_operations.h"
#endif
#include "media_string_utils.h"
#include "file_manager_asset_operations.h"
// LCOV_EXCL_START

namespace OHOS::Media {
using namespace std;
using namespace NativeRdb;
// LCOV_EXCL_START
constexpr int32_t E_EMPTY_ALBUM_ID = 1;
constexpr int32_t INVALID_INT32_VALUE = -1;
constexpr int64_t INVALID_INT64_VALUE = -1;
constexpr size_t ALBUM_UPDATE_THRESHOLD = 1000;
constexpr int32_t SINGLE_FACE = 1;
constexpr double LOCATION_DB_ZERO = 0;
constexpr double LOCATION_LATITUDE_MAX = 90.0;
constexpr double LOCATION_LATITUDE_MIN = -90.0;
constexpr double LOCATION_LONGITUDE_MAX = 180.0;
constexpr double LOCATION_LONGITUDE_MIN = -180.0;
constexpr int32_t SEARCH_UPDATE_STATUS = 2;
constexpr int32_t FACE_RECOGNITION = 1;
constexpr int32_t FACE_FEATURE = 2;
constexpr int32_t FACE_CLUSTERED = 3;
constexpr int32_t CLOUD_POSITION_STATUS = 2;
constexpr int32_t UPDATE_ALBUM_TIME_OUT = 1000;
constexpr int32_t PERSIST_READ_IMAGEVIDEO = 1;
constexpr int32_t PERSIST_READWRITE_IMAGEVIDEO = 4;
constexpr int32_t IS_COVER_SATISFIED_FIVE = 5;

const string INTEGRITY_CHECK_COLUMN = "quick_check";
const std::string DB_INTEGRITY_CHECK = "ok";
mutex MediaLibraryRdbUtils::sRefreshAlbumMutex_;
std::map<PhotoAlbumSubType, int32_t> MediaLibraryRdbUtils::subType2AlbumIdMap;

// 注意，端云同步代码仓也有相同常量，添加新相册时，请通知端云同步进行相应修改
const std::vector<std::string> ALL_SYS_PHOTO_ALBUM = {
    std::to_string(PhotoAlbumSubType::FAVORITE),
    std::to_string(PhotoAlbumSubType::VIDEO),
    std::to_string(PhotoAlbumSubType::HIDDEN),
    std::to_string(PhotoAlbumSubType::TRASH),
    std::to_string(PhotoAlbumSubType::SCREENSHOT),
    std::to_string(PhotoAlbumSubType::CAMERA),
    std::to_string(PhotoAlbumSubType::IMAGE),
    std::to_string(PhotoAlbumSubType::CLOUD_ENHANCEMENT),
    std::to_string(PhotoAlbumSubType::LIVEPHOTO_4D),
    std::to_string(PhotoAlbumSubType::SOURCE_GENERIC),
};

// 注意，端云同步代码仓也有相同常量，添加新相册时，请通知端云同步进行相应修改
const vector<string> ALL_ANALYSIS_ALBUM = {
    to_string(PhotoAlbumSubType::CLASSIFY),
    to_string(PhotoAlbumSubType::GEOGRAPHY_LOCATION),
    to_string(PhotoAlbumSubType::GEOGRAPHY_CITY),
    to_string(PhotoAlbumSubType::SHOOTING_MODE),
    to_string(PhotoAlbumSubType::PORTRAIT),
    to_string(PhotoAlbumSubType::PET),
};

const vector<string> PHOTO_ALBUM_INFO_COLUMNS = {
    PhotoAlbumColumns::ALBUM_ID,
    PhotoAlbumColumns::ALBUM_SUBTYPE,
    PhotoAlbumColumns::ALBUM_COVER_URI,
    PhotoAlbumColumns::ALBUM_COUNT,
    PhotoAlbumColumns::ALBUM_IMAGE_COUNT,
    PhotoAlbumColumns::ALBUM_VIDEO_COUNT,
    PhotoAlbumColumns::COVER_DATE_TIME,
    PhotoAlbumColumns::COVER_ORDER_KEY,
    PhotoAlbumColumns::COVER_ORDER_SUBKEY,
    PhotoAlbumColumns::COVER_ORDER_TYPE,
    PhotoAlbumColumns::COVER_URI_SOURCE,
};

const vector<string> PHOTO_ALBUM_HIDDEN_INFO_COLUMNS = {
    PhotoAlbumColumns::ALBUM_ID,
    PhotoAlbumColumns::ALBUM_SUBTYPE,
    PhotoAlbumColumns::HIDDEN_COUNT,
    PhotoAlbumColumns::HIDDEN_COVER,
    PhotoAlbumColumns::HIDDEN_COVER_DATE_TIME,
    PhotoAlbumColumns::HIDDEN_COVER_ORDER_KEY,
    PhotoAlbumColumns::HIDDEN_COVER_ORDER_SUBKEY,
    PhotoAlbumColumns::HIDDEN_COVER_ORDER_TYPE,
};

const vector<string> SYSTEM_ALBUMS = {
    to_string(PhotoAlbumSubType::FAVORITE),
    to_string(PhotoAlbumSubType::VIDEO),
    to_string(PhotoAlbumSubType::HIDDEN),
    to_string(PhotoAlbumSubType::TRASH),
    to_string(PhotoAlbumSubType::IMAGE),
    to_string(PhotoAlbumSubType::CLOUD_ENHANCEMENT),
    std::to_string(PhotoAlbumSubType::LIVEPHOTO_4D),
};

struct BussinessRecordValue {
    string bussinessType;
    string key;
    string value;
};

struct RefreshAlbumData {
    int32_t albumId;
    int32_t albumSubtype;
};

struct UpdateAlbumDataWithCache {
    int32_t albumCount;
    string albumCoverUri;
};

enum UpdateAlbumType {
    UPDATE_SYSTEM_ALBUM = 400,
    UPDATE_HIDDEN_ALBUM,
    UPDATE_USER_ALBUM,
    UPDATE_SOURCE_ALBUM,
    UPDATE_ANALYSIS_ALBUM,
};

using UpdateHandler = std::function<int32_t(
    const shared_ptr<MediaLibraryRdbStore> &rdbStore,
    UpdateAlbumData &data,
    const bool hiddenState,
    AccurateRefresh::AlbumAccurateRefresh &albumRefresh)>;

atomic<bool> MediaLibraryRdbUtils::isNeedRefreshAlbum = false;
atomic<bool> MediaLibraryRdbUtils::isInRefreshTask = false;

const string ANALYSIS_REFRESH_BUSINESS_TYPE = "ANALYSIS_ALBUM_REFRESH";
const std::string MEDIA_COLUMN_COUNT_DISTINCT_FILE_ID = "count(distinct file_id)";

static inline string GetStringValFromColumn(const shared_ptr<ResultSet> &resultSet, const int index)
{
    string value;
    if (resultSet->GetString(index, value)) {
        return "";
    }
    return value;
}

static inline int32_t GetIntValFromColumn(const shared_ptr<ResultSet> &resultSet, const int index)
{
    int32_t value = 0;
    if (resultSet->GetInt(index, value)) {
        return 0;
    }
    return value;
}

static inline int64_t GetInt64ValFromColumn(const shared_ptr<ResultSet> &resultSet, const int index)
{
    int64_t value = 0;
    if (resultSet->GetLong(index, value)) {
        return 0;
    }
    return value;
}

static inline string GetStringValFromColumn(const shared_ptr<ResultSet> &resultSet, const string &columnName)
{
    int32_t index = 0;
    if (resultSet->GetColumnIndex(columnName, index)) {
        return "";
    }

    return GetStringValFromColumn(resultSet, index);
}

static inline int32_t GetIntValFromColumn(const shared_ptr<ResultSet> &resultSet, const string &columnName)
{
    int32_t index = 0;
    if (resultSet->GetColumnIndex(columnName, index)) {
        return 0;
    }

    return GetIntValFromColumn(resultSet, index);
}

static inline int64_t GetLongValFromColumn(const shared_ptr<ResultSet> &resultSet, const string &columnName)
{
    int32_t index = 0;
    if (resultSet->GetColumnIndex(columnName, index)) {
        return 0;
    }

    int64_t integer64Val;
    if (resultSet->GetLong(index, integer64Val)) {
        return 0;
    }
    return integer64Val;
}

static inline int64_t GetInt64ValFromColumn(const shared_ptr<ResultSet> &resultSet, const string &columnName)
{
    int32_t index = 0;
    if (resultSet->GetColumnIndex(columnName, index)) {
        return 0;
    }

    return GetInt64ValFromColumn(resultSet, index);
}

static NotifyType GetTypeFromCountVariation(UpdateAlbumData &data)
{
    int oldCount = data.albumVideoCount + data.albumImageCount;
    int newCount = data.newTotalCount;
    if (oldCount < newCount) {
        return NOTIFY_ALBUM_ADD_ASSET;
    } else if (oldCount > newCount) {
        return NOTIFY_ALBUM_REMOVE_ASSET;
    } else {
        return NOTIFY_UPDATE;
    }
}

static void SendAlbumIdNotify(UpdateAlbumData &data)
{
    auto watch = MediaLibraryNotify::GetInstance();
    if (watch != nullptr && data.shouldNotify && data.hasChanged && data.albumSubtype != PhotoAlbumSubType::TRASH &&
        data.albumSubtype != PhotoAlbumSubType::HIDDEN) {
        NotifyType type = GetTypeFromCountVariation(data);
        watch->Notify(PhotoColumn::PHOTO_URI_PREFIX, type, data.albumId);
        MEDIA_INFO_LOG("send notification albumId: %{public}d, type:%{public}d", data.albumId, type);
    }
}

static inline shared_ptr<ResultSet> GetUserAlbum(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &userAlbumIds, const vector<string> &columns)
{
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    if (userAlbumIds.empty()) {
        predicates.EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, to_string(PhotoAlbumSubType::USER_GENERIC));
    } else {
        predicates.In(PhotoAlbumColumns::ALBUM_ID, userAlbumIds);
    }
    CHECK_AND_RETURN_RET(rdbStore != nullptr, nullptr);
    return rdbStore->Query(predicates, columns);
}

static inline shared_ptr<ResultSet> GetAnalysisAlbum(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const vector<string> &analysisAlbumIds, const vector<string> &columns)
{
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    if (!analysisAlbumIds.empty()) {
        predicates.In(PhotoAlbumColumns::ALBUM_ID, analysisAlbumIds);
    }
    CHECK_AND_RETURN_RET(rdbStore != nullptr, nullptr);
    return rdbStore->Query(predicates, columns);
}

static inline shared_ptr<ResultSet> GetSourceAlbum(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &sourceAlbumIds, const vector<string> &columns)
{
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    if (!sourceAlbumIds.empty()) {
        predicates.In(PhotoAlbumColumns::ALBUM_ID, sourceAlbumIds);
    } else {
        predicates.EqualTo(PhotoAlbumColumns::ALBUM_TYPE, std::to_string(PhotoAlbumType::SOURCE));
    }
    CHECK_AND_RETURN_RET(rdbStore != nullptr, nullptr);
    return rdbStore->Query(predicates, columns);
}

static shared_ptr<ResultSet> GetCommonAlbum(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &albumIds, const vector<string> &columns)
{
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    if (!albumIds.empty()) {
        predicates.In(PhotoAlbumColumns::ALBUM_ID, albumIds);
    } else {
        predicates.In(PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbum::GetUserAndSourceAlbumSubtypes());
    }
    CHECK_AND_RETURN_RET(rdbStore != nullptr, nullptr);
    return rdbStore->Query(predicates, columns);
}

static inline shared_ptr<ResultSet> GetAnalysisAlbumBySubtype(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &subtypes, const vector<string> &columns)
{
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    if (!subtypes.empty()) {
        predicates.In(ALBUM_SUBTYPE, subtypes);
    } else {
        predicates.In(ALBUM_SUBTYPE, ALL_ANALYSIS_ALBUM);
    }

    CHECK_AND_RETURN_RET(rdbStore != nullptr, nullptr);
    return rdbStore->Query(predicates, columns);
}

static shared_ptr<ResultSet> QueryGoToFirst(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const RdbPredicates &predicates, const vector<string> &columns, bool checkResult = false)
{
    MediaLibraryTracer tracer;
    tracer.Start("QueryGoToFirst");
    auto resultSet = rdbStore->QueryByStepWithoutCount(predicates, columns, true);
    CHECK_AND_RETURN_RET(resultSet != nullptr, nullptr);

    MediaLibraryTracer goToFirst;
    goToFirst.Start("GoToFirstRow");
    int32_t err = resultSet->GoToFirstRow();
    MediaLibraryRestore::GetInstance().CheckRestore(err);
    CHECK_AND_RETURN_RET(!checkResult || err == E_OK, nullptr);
    return resultSet;
}

static int32_t ForEachRow(const shared_ptr<MediaLibraryRdbStore> rdbStore, std::vector<UpdateAlbumData> &datas,
    const bool hiddenState, const UpdateHandler &func)
{
    int32_t err = NativeRdb::E_OK;
    vector<AccurateRefresh::AlbumChangeData> batchNotifyChangeDatas;
    AccurateRefresh::AlbumAccurateRefresh sendNotifyAlbumRefresh;
    for (auto data : datas) {
        std::shared_ptr<TransactionOperations> trans = make_shared<TransactionOperations>(__func__);
        AccurateRefresh::AlbumAccurateRefresh albumRefresh(AccurateRefresh::COMMIT_EDITE_ASSET_BUSSINESS_NAME, trans);
        std::function<int(void)> transFunc = [&]()->int {
            // Ignore failure here, try to iterate rows as much as possible.
            func(rdbStore, data, hiddenState, albumRefresh);
            return err;
        };
        err = trans->RetryTrans(transFunc);
        CHECK_AND_PRINT_LOG(err == E_OK, "ForEachRow: trans retry fail!, ret:%{public}d", err);
        SendAlbumIdNotify(data);
        if (data.hasChanged) {
            vector<AccurateRefresh::AlbumChangeData> albumChangeDatas = albumRefresh.GetAlbumChangeDatas();
            batchNotifyChangeDatas.insert(batchNotifyChangeDatas.end(),
                albumChangeDatas.begin(), albumChangeDatas.end());
        }
        if (batchNotifyChangeDatas.size() >= AccurateRefresh::MAX_AFFECTED_ALBUM_LENGTH) {
            albumRefresh.Notify(batchNotifyChangeDatas);
            batchNotifyChangeDatas.clear();
        }
    }
    if (!batchNotifyChangeDatas.empty()) {
        sendNotifyAlbumRefresh.Notify(batchNotifyChangeDatas);
        batchNotifyChangeDatas.clear();
    }
    return E_SUCCESS;
}

static inline int32_t GetFileCount(const shared_ptr<ResultSet> &resultSet)
{
    return GetIntValFromColumn(resultSet, CONST_MEDIA_COLUMN_COUNT_1);
}

static inline int32_t GetPortraitFileCount(const shared_ptr<ResultSet> &resultSet)
{
    return GetIntValFromColumn(resultSet, MEDIA_COLUMN_COUNT_DISTINCT_FILE_ID);
}

static inline int32_t GetGroupPhotoFileCount(const shared_ptr<ResultSet> &resultSet)
{
    return GetIntValFromColumn(resultSet, MEDIA_COLUMN_COUNT_DISTINCT_FILE_ID);
}

static inline int32_t GetAlbumCount(const shared_ptr<ResultSet> &resultSet, const string &column)
{
    return GetIntValFromColumn(resultSet, column);
}

static inline string GetAlbumCover(const shared_ptr<ResultSet> &resultSet, const string &column)
{
    return GetStringValFromColumn(resultSet, column);
}

static inline int32_t GetAlbumId(const shared_ptr<ResultSet> &resultSet)
{
    return GetIntValFromColumn(resultSet, PhotoAlbumColumns::ALBUM_ID);
}

static inline int32_t GetAlbumSubType(const shared_ptr<ResultSet> &resultSet)
{
    return GetIntValFromColumn(resultSet, PhotoAlbumColumns::ALBUM_SUBTYPE);
}

static inline uint8_t GetIsCoverSatisfied(const shared_ptr<ResultSet> &resultSet)
{
    return GetIntValFromColumn(resultSet, IS_COVER_SATISFIED);
}

static inline int64_t GetCoverDateTime(const shared_ptr<ResultSet> &resultSet)
{
    return GetInt64ValFromColumn(resultSet, PhotoAlbumColumns::COVER_DATE_TIME);
}

static inline int64_t GetHiddenCoverDateTime(const shared_ptr<ResultSet> &resultSet)
{
    return GetInt64ValFromColumn(resultSet, PhotoAlbumColumns::HIDDEN_COVER_DATE_TIME);
}

static inline int64_t GetPhotosDateTaken(const shared_ptr<ResultSet> &resultSet)
{
    return GetInt64ValFromColumn(resultSet, PhotoColumn::MEDIA_DATE_TAKEN);
}

static inline int64_t GetPhotosDateAdded(const shared_ptr<ResultSet> &resultSet)
{
    return GetInt64ValFromColumn(resultSet, PhotoColumn::MEDIA_DATE_ADDED);
}

static inline int64_t GetPhotosHiddenTime(const shared_ptr<ResultSet> &resultSet)
{
    return GetInt64ValFromColumn(resultSet, PhotoColumn::PHOTO_HIDDEN_TIME);
}

static string GetFileName(const string &filePath)
{
    string fileName;

    size_t lastSlash = filePath.rfind('/');
    if (lastSlash == string::npos) {
        return fileName;
    }
    if (filePath.size() > (lastSlash + 1)) {
        fileName = filePath.substr(lastSlash + 1);
    }
    return fileName;
}

static string GetTitleFromDisplayName(const string &displayName)
{
    auto pos = displayName.find_last_of('.');
    if (pos == string::npos) {
        return "";
    }
    return displayName.substr(0, pos);
}

static string GetExtraUri(const string &displayName, const string &path)
{
    string extraUri = "/" + GetTitleFromDisplayName(GetFileName(path)) + "/" + displayName;
    return MediaFileUtils::Encode(extraUri);
}

static string GetUriByExtrConditions(const string &prefix, const string &fileId, const string &suffix)
{
    return prefix + fileId + suffix;
}

string MediaLibraryRdbUtils::GetCover(const shared_ptr<ResultSet> &resultSet)
{
    string coverUri;
    int32_t fileId = GetIntValFromColumn(resultSet, PhotoColumn::MEDIA_ID);
    if (fileId <= 0) {
        return coverUri;
    }

    string extrUri = GetExtraUri(GetStringValFromColumn(resultSet, PhotoColumn::MEDIA_NAME),
        GetStringValFromColumn(resultSet, PhotoColumn::MEDIA_FILE_PATH));
    return GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, to_string(fileId), extrUri);
}

static int32_t SetCount(const shared_ptr<ResultSet> &fileResult, const UpdateAlbumData &data,
    ValuesBucket &values, const bool hiddenState, bool checkResult = false)
{
    const auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    const string &targetColumn = hiddenState ? PhotoAlbumColumns::HIDDEN_COUNT : PhotoAlbumColumns::ALBUM_COUNT;
    int32_t oldCount = hiddenState ? data.hiddenCount : data.albumCount;
    int32_t newCount;
    if (checkResult) {
        const auto &countColumn = (subtype == PORTRAIT || subtype == GROUP_PHOTO) ||
            subtype == HUMAN_PET_GROUP_PHOTO || subtype == PET_GROUP_PHOTO || subtype == PET ?
            MEDIA_COLUMN_COUNT_DISTINCT_FILE_ID : CONST_MEDIA_COLUMN_COUNT_1;
        CHECK_AND_RETURN_RET(ResultSetUtils::TryGetValue(countColumn, fileResult, newCount) &&
            newCount >= 0, E_HAS_DB_ERROR);
    } else if (subtype == PORTRAIT || subtype == GROUP_PHOTO ||
            subtype == HUMAN_PET_GROUP_PHOTO || subtype == PET_GROUP_PHOTO || subtype == PET) {
        newCount = GetPortraitFileCount(fileResult);
    } else {
        newCount = GetFileCount(fileResult);
    }
    int32_t id = data.albumId;
    if (oldCount != newCount) {
        MEDIA_INFO_LOG("AccurateRefresh Album %{public}d Update %{public}s, oldCount: %{public}d, newCount: %{public}d",
            id, targetColumn.c_str(), oldCount, newCount);
        values.PutInt(targetColumn, newCount);
        bool isHiddenInfoChange = hiddenState || data.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::HIDDEN);
        if (isHiddenInfoChange) {
            MEDIA_INFO_LOG("AccurateRefresh Update album contains hidden: %{public}d", newCount != 0);
            values.PutInt(PhotoAlbumColumns::CONTAINS_HIDDEN, newCount != 0);
        }
        if (data.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::HIDDEN)) {
            const string &otherColumn = hiddenState ? PhotoAlbumColumns::ALBUM_COUNT : PhotoAlbumColumns::HIDDEN_COUNT;
            values.PutInt(otherColumn, newCount);
            MEDIA_INFO_LOG("AccurateRefresh Update album other count");
        }
        if (targetColumn == PhotoAlbumColumns::ALBUM_COUNT &&
            !(data.albumSubtype >= static_cast<int32_t>(PhotoAlbumSubType::ANALYSIS_START) &&
            data.albumSubtype <= static_cast<int32_t>(PhotoAlbumSubType::ANALYSIS_END))) {
            MEDIA_INFO_LOG("AccurateRefresh Update album hidden: %{public}d", newCount);
            values.PutInt(PhotoAlbumColumns::ALBUM_HIDDEN, newCount == 0);
        }
    }
    return newCount;
}

static bool ReadCheckedCover(const shared_ptr<ResultSet> &rows, string &uri, bool positioned = false)
{
    int32_t count = -1;
    CHECK_AND_RETURN_RET(rows != nullptr && rows->GetRowCount(count) == E_OK && count >= 0, false);
    uri.clear();
    CHECK_AND_RETURN_RET(count > 0, true);
    int32_t idColumn = 0;
    int32_t nameColumn = 0;
    int32_t pathColumn = 0;
    int32_t id = 0;
    string name;
    string path;
    CHECK_AND_RETURN_RET((positioned || rows->GoToFirstRow() == E_OK) &&
        rows->GetColumnIndex(PhotoColumn::MEDIA_ID, idColumn) == E_OK &&
        rows->GetColumnIndex(PhotoColumn::MEDIA_NAME, nameColumn) == E_OK &&
        rows->GetColumnIndex(PhotoColumn::MEDIA_FILE_PATH, pathColumn) == E_OK &&
        rows->GetInt(idColumn, id) == E_OK && id > 0 && rows->GetString(nameColumn, name) == E_OK &&
        !name.empty() && rows->GetString(pathColumn, path) == E_OK && !path.empty(), false);
    uri = GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, to_string(id), GetExtraUri(name, path));
    return true;
}

void MediaLibraryRdbUtils::SetAnalysisDefaultCoverValues(int32_t subtype, const string &oldCover,
    const string &newCover, ValuesBucket &values)
{
    CHECK_AND_RETURN(oldCover != newCover);
    values.PutString(PhotoAlbumColumns::ALBUM_COVER_URI, newCover);
    const auto albumSubtype = static_cast<PhotoAlbumSubType>(subtype);
    if (albumSubtype == PhotoAlbumSubType::PORTRAIT || albumSubtype == PhotoAlbumSubType::GROUP_PHOTO ||
        albumSubtype == PhotoAlbumSubType::PET || albumSubtype == PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO ||
        albumSubtype == PhotoAlbumSubType::PET_GROUP_PHOTO) {
        values.PutInt(IS_COVER_SATISFIED, static_cast<uint8_t>(CoverSatisfiedType::DEFAULT_SETTING));
    }
}

static void SetPortraitCover(const shared_ptr<ResultSet> &fileResult, const UpdateAlbumData &data,
    ValuesBucket &values, int newCount, const string *checkedCover = nullptr)
{
    string newCover;
    if (newCount != 0) {
        newCover = checkedCover == nullptr ? MediaLibraryRdbUtils::GetCover(fileResult) : *checkedCover;
    }
    string oldCover = data.albumCoverUri;
    MediaLibraryRdbUtils::SetAnalysisDefaultCoverValues(data.albumSubtype, oldCover, newCover, values);
    if (oldCover != newCover) {
        int32_t albumId = data.albumId;
        MEDIA_INFO_LOG("Update portrait album %{public}d. oldCover: %{public}s, newCover: %{public}s",
            albumId, MediaFileUtils::GetUriWithoutDisplayname(oldCover).c_str(),
            MediaFileUtils::GetUriWithoutDisplayname(newCover).c_str());
    }
}

static void SetCoverDateTime(const shared_ptr<ResultSet> &fileResult, const UpdateAlbumData &data,
    ValuesBucket &values, const bool hiddenState)
{
    bool isUserAlbum = PhotoAlbum::IsUserAlbumSubtype(static_cast<PhotoAlbumSubType>(data.albumSubtype));
    bool isSourceAlbum = PhotoAlbum::IsSourceAlbumSubtype(static_cast<PhotoAlbumSubType>(data.albumSubtype));
    bool isSystemAlbum = data.albumSubtype >= PhotoAlbumSubType::SYSTEM_START &&
        data.albumSubtype <= PhotoAlbumSubType::SYSTEM_END;
    bool isPhotoAlbum = isUserAlbum || isSourceAlbum || isSystemAlbum;
    if (!isPhotoAlbum) {
        MEDIA_INFO_LOG("AccurateRefresh Update album[%{public}d] subType[%{public}d]", data.albumId, data.albumSubtype);
        return;
    }
    if (data.albumSubtype == PhotoAlbumSubType::HIDDEN) {
        int64_t oldCoverDateTime = data.coverDateTime;
        int64_t coverDateTime = GetPhotosHiddenTime(fileResult);
        if (coverDateTime != oldCoverDateTime) {
            values.PutLong(PhotoAlbumColumns::COVER_DATE_TIME, coverDateTime);
            values.PutLong(PhotoAlbumColumns::HIDDEN_COVER_DATE_TIME, coverDateTime);
        }
        MEDIA_INFO_LOG("AccurateRefresh Update album %{public}d, old coverDateTime(%{public}" PRId64 ")," \
            "cover/hiddenCoverDateTime(%{public}" PRId64 ")", data.albumId, oldCoverDateTime, coverDateTime);
        return;
    }
    if (hiddenState) {
        int64_t oldHiddenCoverDateTime = data.hiddenCoverDateTime;
        int64_t hiddenCoverDateTime = GetPhotosHiddenTime(fileResult);
        if (oldHiddenCoverDateTime != hiddenCoverDateTime) {
            values.PutLong(PhotoAlbumColumns::HIDDEN_COVER_DATE_TIME, hiddenCoverDateTime);
        }
        MEDIA_INFO_LOG("AccurateRefresh Update album %{public}d, old hiddenCoverDateTime(%{public}" PRId64 "), \
            hiddenCoverDateTime(%{public}" PRId64 ")", data.albumId, oldHiddenCoverDateTime, hiddenCoverDateTime);
    } else {
        int64_t oldCoverDateTime = data.coverDateTime;
        int64_t coverDateTime;
        if (data.albumSubtype == PhotoAlbumSubType::VIDEO || data.albumSubtype == PhotoAlbumSubType::IMAGE) {
            coverDateTime = GetPhotosDateAdded(fileResult);
        } else {
            coverDateTime = GetPhotosDateTaken(fileResult);
        }
        if (coverDateTime != oldCoverDateTime) {
            values.PutLong(PhotoAlbumColumns::COVER_DATE_TIME, coverDateTime);
        }
        MEDIA_INFO_LOG("AccurateRefresh Update album %{public}d, old coverDateTime(%{public}" PRId64 ")," \
            "coverDateTime(%{public}" PRId64 ")", data.albumId, oldCoverDateTime, coverDateTime);
    }
}

static void SetCover(const shared_ptr<ResultSet> &fileResult, const UpdateAlbumData &data,
    ValuesBucket &values, const bool hiddenState, const string *checkedCover = nullptr)
{
    string newCover = checkedCover == nullptr ? MediaLibraryRdbUtils::GetCover(fileResult) : *checkedCover;
    const string &targetColumn = hiddenState ? PhotoAlbumColumns::HIDDEN_COVER : PhotoAlbumColumns::ALBUM_COVER_URI;
    string oldCover = hiddenState ? data.hiddenCover : data.albumCoverUri;
    const auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    const bool analysisDefaultCover = !hiddenState && subtype >= PhotoAlbumSubType::ANALYSIS_START &&
        subtype <= PhotoAlbumSubType::ANALYSIS_END && subtype != PhotoAlbumSubType::PORTRAIT &&
        subtype != PhotoAlbumSubType::GROUP_PHOTO;
    if (analysisDefaultCover) {
        MediaLibraryRdbUtils::SetAnalysisDefaultCoverValues(data.albumSubtype, oldCover, newCover, values);
    }
    if (oldCover != newCover) {
        int32_t id = data.albumId;
        MEDIA_INFO_LOG("AccurateRefresh Update album %{public}d %{public}s. oldCover: %{public}s, newCover: %{public}s",
            id, targetColumn.c_str(), MediaFileUtils::GetUriWithoutDisplayname(oldCover).c_str(),
            MediaFileUtils::GetUriWithoutDisplayname(newCover).c_str());
        if (!analysisDefaultCover) {
            values.PutString(targetColumn, newCover);
        }
        SetCoverDateTime(fileResult, data, values, hiddenState);
        if (data.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::HIDDEN)) {
            const string &otherColumn = hiddenState ? PhotoAlbumColumns::ALBUM_COVER_URI :
                PhotoAlbumColumns::HIDDEN_COVER;
            values.PutString(otherColumn, newCover);
            MEDIA_INFO_LOG("AccurateRefresh Update album other cover");
        }
    }
}

static void GetTrashAlbumHiddenPredicates(RdbPredicates &predicates)
{
    PhotoQueryFilter::Config config {};
    config.hiddenConfig = PhotoQueryFilter::ConfigType::INCLUDE;
    config.trashedConfig = PhotoQueryFilter::ConfigType::INCLUDE;
    PhotoQueryFilter::ModifyPredicate(config, predicates);
    // 回收站相册不统计共享资产，过滤 is_shared = 0
    predicates.EqualTo(PhotoColumn::PHOTO_IS_SHARED, to_string(0));
    MEDIA_DEBUG_LOG("Query hidden asset in trash album, predicates statement is %{public}s",
        predicates.GetStatement().c_str());
}

std::string MediaLibraryRdbUtils::GetAnalysisPhotoCountClause(bool hiddenState)
{
    const string common = "Photos.date_trashed = 0 AND Photos.hidden = " + to_string(hiddenState) +
        " AND Photos.time_pending = 0 AND Photos.is_temp = 0 AND Photos.burst_cover_level = " +
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)) + " AND Photos.is_shared = 0";
    return "Photos.sync_status = " + to_string(static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE)) +
        " AND Photos.clean_flag = " + to_string(static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN)) +
        " AND " + common;
}

static void GetPortraitAlbumCountPredicates(const string &albumId, RdbPredicates &predicates)
{
    string anaAlbumGroupTag = ANALYSIS_ALBUM_TABLE + "." + GROUP_TAG;
    string anaAlbumId = ANALYSIS_ALBUM_TABLE + "." + ALBUM_ID;
    string anaPhotoMapAlbum = ANALYSIS_PHOTO_MAP_TABLE + "." + MAP_ALBUM;
    string anaPhotoMapAsset = ANALYSIS_PHOTO_MAP_TABLE + "." + MAP_ASSET;
    string photosFileId = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_ID;

    string clause = anaPhotoMapAsset + " = " + photosFileId;
    predicates.InnerJoin(ANALYSIS_PHOTO_MAP_TABLE)->On({ clause });
    clause = anaAlbumId + " = " + anaPhotoMapAlbum;
    predicates.InnerJoin(ANALYSIS_ALBUM_TABLE)->On({ clause });

    clause = "( AnalysisAlbum.album_id IN (SELECT album_id FROM AnalysisAlbum where "
        + anaAlbumGroupTag + " IN ( SELECT "+ GROUP_TAG + " FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE " + ALBUM_ID + " = " + albumId + " )))";
    predicates.SetWhereClause(clause + " AND " + MediaLibraryRdbUtils::GetAnalysisPhotoCountClause());
    predicates.Distinct();
}

void MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(const UpdateAlbumData& albumInfo,
    NativeRdb::RdbPredicates &predicates, const bool hiddenState, const bool isUpdateAlbum,
    bool filterVisibility)
{
    const PhotoAlbumSubType subtype = static_cast<PhotoAlbumSubType>(albumInfo.albumSubtype);
    const string albumName = albumInfo.albumName;
    const int32_t albumId = albumInfo.albumId;

    bool isUserAlbum = PhotoAlbum::IsUserAlbumSubtype(subtype);
    bool isSourceAlbum = PhotoAlbum::IsSourceAlbumSubtype(subtype);
    bool isAnalysisAlbum = subtype >= PhotoAlbumSubType::ANALYSIS_START && subtype <= PhotoAlbumSubType::ANALYSIS_END;
    bool isSystemAlbum = subtype >= PhotoAlbumSubType::SYSTEM_START && subtype <= PhotoAlbumSubType::SYSTEM_END;
    bool isShareAlbum = subtype == PhotoAlbumSubType::SHARE_GENERIC;
    if (subtype == PhotoAlbumSubType::PET && isUpdateAlbum) {
        GetPortraitAlbumCountPredicates(to_string(albumId), predicates);
        return;
    }
    if (isUpdateAlbum && isAnalysisAlbum &&
        subtype != PhotoAlbumSubType::PORTRAIT && subtype != PhotoAlbumSubType::SHOOTING_MODE) {
        predicates.SetWhereClause(GetAnalysisPhotoCountClause(hiddenState) +
            " AND Photos.file_id IN (SELECT map_asset FROM AnalysisPhotoMap WHERE map_album = ?)");
        predicates.SetWhereArgs({ to_string(albumId) });
        return;
    }

    if (isUserAlbum) {
        PhotoAlbumColumns::GetUserAlbumPredicates(albumId, predicates, hiddenState);
    } else if (isAnalysisAlbum) {
        MediaLibraryAlbumHelper::GetAnalysisAlbumPredicates(albumId, subtype, albumName, predicates, hiddenState);
    } else if (isSourceAlbum) {
        PhotoAlbumColumns::GetSourceAlbumPredicates(albumId, predicates, hiddenState);
    } else if (isSystemAlbum) {
        if (hiddenState && subtype == PhotoAlbumSubType::TRASH) {
            GetTrashAlbumHiddenPredicates(predicates);
            return;
        }
        PhotoAlbumColumns::GetSystemAlbumPredicates(subtype, predicates, hiddenState);
    } else if (isShareAlbum) {
        PhotoAlbumColumns::GetShareAlbumPredicates(albumId, predicates, hiddenState);
        if (filterVisibility) {
            predicates.EqualTo(PhotoColumn::PHOTO_VISIBILITY, "0");
        }
    } else {
        MEDIA_ERR_LOG("Invalid album subtype %{public}d, will return nothing", subtype);
        predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(0));
    }
}

static void SetImageVideoCount(int32_t newTotalCount, const shared_ptr<ResultSet> &fileResultVideo,
    const UpdateAlbumData &data, ValuesBucket &values)
{
    int32_t oldVideoCount = data.albumVideoCount;
    int32_t newVideoCount = GetFileCount(fileResultVideo);
    if (oldVideoCount != newVideoCount) {
        MEDIA_DEBUG_LOG("Update album %{public}s, oldCount: %{public}d, newCount: %{public}d",
            PhotoAlbumColumns::ALBUM_VIDEO_COUNT.c_str(), oldVideoCount, newVideoCount);
        values.PutInt(PhotoAlbumColumns::ALBUM_VIDEO_COUNT, newVideoCount);
    }
    int32_t oldImageCount = data.albumImageCount;
    int32_t newImageCount = newTotalCount - newVideoCount;
    if (oldImageCount != newImageCount) {
        MEDIA_DEBUG_LOG("Update album %{public}s, oldCount: %{public}d, newCount: %{public}d",
            PhotoAlbumColumns::ALBUM_IMAGE_COUNT.c_str(), oldImageCount, newImageCount);
        values.PutInt(PhotoAlbumColumns::ALBUM_IMAGE_COUNT, newImageCount);
    }
}

static int32_t QueryAlbumCount(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    int32_t albumId, PhotoAlbumSubType subtype)
{
    const vector<string> columns = { CONST_MEDIA_COLUMN_COUNT_1 };
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    UpdateAlbumData albumInfo;
    albumInfo.albumId = albumId;
    albumInfo.albumSubtype = static_cast<int32_t>(subtype);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(albumInfo, predicates, false);
    auto fetchResult = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET(fetchResult != nullptr, E_HAS_DB_ERROR);
    int32_t count = GetFileCount(fetchResult);
    fetchResult->Close();
    return count;
}

static int32_t QueryAlbumVideoCount(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    int32_t albumId, PhotoAlbumSubType subtype)
{
    const vector<string> columns = { CONST_MEDIA_COLUMN_COUNT_1 };
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    UpdateAlbumData albumInfo;
    albumInfo.albumId = albumId;
    albumInfo.albumSubtype = static_cast<int32_t>(subtype);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(albumInfo, predicates, false);
    predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_MEDIA_TYPE_INDEX);
    predicates.EqualTo(MediaColumn::MEDIA_TYPE, to_string(MEDIA_TYPE_VIDEO));
    auto fetchResult = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET(fetchResult != nullptr, E_HAS_DB_ERROR);
    int32_t count = GetFileCount(fetchResult);
    fetchResult->Close();
    return count;
}

static int32_t QueryAlbumHiddenCount(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    int32_t albumId, PhotoAlbumSubType subtype)
{
    const vector<string> columns = { CONST_MEDIA_COLUMN_COUNT_1 };
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    UpdateAlbumData albumInfo;
    albumInfo.albumId = albumId;
    albumInfo.albumSubtype = static_cast<int32_t>(subtype);
    // hidden_count 需要 photo_visibility 过滤（与 count 规则一致，不包含封禁图片）
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(albumInfo, predicates, true);
    auto fetchResult = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET(fetchResult != nullptr, E_HAS_DB_ERROR);
    int32_t count = GetFileCount(fetchResult);
    fetchResult->Close();
    return count;
}

static int32_t SetAlbumCounts(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    int32_t albumId, PhotoAlbumSubType subtype, AlbumCounts &albumCounts)
{
    int ret = QueryAlbumCount(rdbStore, albumId, subtype);
    CHECK_AND_RETURN_RET_LOG(ret >= E_SUCCESS, ret,
        "Failed to QueryAlbumCount, ret:%{public}d", ret);
    albumCounts.count = ret;

    ret = QueryAlbumVideoCount(rdbStore, albumId, subtype);
    CHECK_AND_RETURN_RET_LOG(ret >= E_SUCCESS, ret,
        "Failed to QueryAlbumVideoCount, ret:%{public}d", ret);
    albumCounts.videoCount = ret;
    albumCounts.imageCount = albumCounts.count - albumCounts.videoCount;

    ret = QueryAlbumHiddenCount(rdbStore, albumId, subtype);
    CHECK_AND_RETURN_RET_LOG(ret >= E_SUCCESS, ret,
        "Failed to QueryAlbumCount, ret:%{public}d", ret);
    albumCounts.hiddenCount = ret;
    return E_SUCCESS;
}

static bool IsManualCover(const shared_ptr<MediaLibraryRdbStore> rdbStore, int32_t albumId, string &uri)
{
    MEDIA_DEBUG_LOG("IsManualCover: albumId:%{public}d, coverUri:%{public}s", albumId,
        MediaFileUtils::DesensitizeUri(uri).c_str());

    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    string updateCondition = PhotoAlbumColumns::ALBUM_ID + "=" + to_string(albumId);
    predicates.SetWhereClause(updateCondition);

    vector<string> columns = {PhotoAlbumColumns::ALBUM_COVER_URI, PhotoAlbumColumns::COVER_URI_SOURCE };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "failed to acquire result from visitor query.");
    bool result = false;
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t coverUriSource = GetIntValFromColumn(resultSet, PhotoAlbumColumns::COVER_URI_SOURCE);
        if (coverUriSource == static_cast<int32_t>(CoverUriSource::MANUAL_CLOUD_COVER)) {
            uri = GetStringValFromColumn(resultSet, PhotoAlbumColumns::ALBUM_COVER_URI);
            MEDIA_INFO_LOG("IsManualCover: albumId:%{public}d, coverUri:%{public}s",
                albumId,
                MediaFileUtils::DesensitizeUri(uri).c_str());
            result = true;
        }
    }
    resultSet->Close();
    return result;
}

static int32_t SetAlbumCoverUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    int32_t albumId, PhotoAlbumSubType subtype, string &uri)
{
    if (IsManualCover(rdbStore, albumId, uri)) {
        return E_SUCCESS;
    }
    const vector<string> columns = {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_NAME
    };
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    UpdateAlbumData albumInfo;
    albumInfo.albumId = albumId;
    albumInfo.albumSubtype = static_cast<int32_t>(subtype);
    // 共享相册封面查询需要 photo_visibility=0（排除封禁图片）
    bool filterVisibility = (subtype == PhotoAlbumSubType::SHARE_GENERIC);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(albumInfo, predicates, false, false, filterVisibility);
    if (subtype == PhotoAlbumSubType::SHARE_GENERIC) {
        predicates.SetOrder("COALESCE(" + PhotoColumn::PHOTO_SHARE_GROUP + ", 0) DESC, "
            + PhotoColumn::MEDIA_DATE_TAKEN + " DESC, "
            + PhotoColumn::MEDIA_NAME + " DESC");
        predicates.IndexedBy(PhotoColumn::PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX);
    } else if (subtype == PhotoAlbumSubType::HIDDEN) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_HIDDEN_TIME_INDEX);
    } else if (subtype == PhotoAlbumSubType::VIDEO || subtype == PhotoAlbumSubType::IMAGE) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_MEDIA_TYPE_INDEX);
    } else if (subtype == PhotoAlbumSubType::FAVORITE) {
        predicates.IndexedBy(PhotoColumn::PHOTO_FAVORITE_INDEX);
    } else if (subtype == PhotoAlbumSubType::CLOUD_ENHANCEMENT) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SORT_MEDIA_TYPE_DATE_TAKEN_INDEX);
    } else if (PhotoAlbum::IsUserOrSourceAlbumSubtype(subtype)) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX);
    } else {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_READY_INDEX);
    }
    predicates.Limit(1);

    auto fetchResult = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET_LOG(fetchResult != nullptr, E_HAS_DB_ERROR, "QueryGoToFirst failed");
    uri = MediaLibraryRdbUtils::GetCover(fetchResult);
    fetchResult->Close();
    return E_SUCCESS;
}

static int32_t SetAlbumCoverHiddenUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    int32_t albumId, PhotoAlbumSubType subtype, string &uri)
{
    const vector<string> columns = {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::MEDIA_FILE_PATH,
        PhotoColumn::MEDIA_NAME
    };
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    UpdateAlbumData albumInfo;
    albumInfo.albumId = albumId;
    albumInfo.albumSubtype = static_cast<int32_t>(subtype);
    // 共享相册隐藏封面同样需要 photo_visibility=0
    bool filterVisibility = (subtype == PhotoAlbumSubType::SHARE_GENERIC);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(albumInfo, predicates, true, false, filterVisibility);
    if (subtype == PhotoAlbumSubType::SHARE_GENERIC) {
        predicates.SetOrder("COALESCE(" + PhotoColumn::PHOTO_SHARE_GROUP + ", 0) DESC, "
            + PhotoColumn::MEDIA_DATE_TAKEN + " DESC, "
            + PhotoColumn::MEDIA_NAME + " DESC");
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_HIDDEN_TIME_INDEX);
    } else {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_HIDDEN_TIME_INDEX);
    }
    predicates.Limit(1);

    auto fetchResult = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET_LOG(fetchResult != nullptr, E_HAS_DB_ERROR, "QueryGoToFirst failed");
    uri = MediaLibraryRdbUtils::GetCover(fetchResult);
    fetchResult->Close();
    return E_SUCCESS;
}

int32_t MediaLibraryRdbUtils::FillOneAlbumCountAndCoverUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    int32_t albumId, PhotoAlbumSubType subtype, string &sql)
{
    AlbumCounts albumCounts = { 0, 0, 0, 0 };
    int32_t ret = SetAlbumCounts(rdbStore, albumId, subtype, albumCounts);
    CHECK_AND_RETURN_RET(ret == E_SUCCESS, ret);
    string coverUri;
    ret = SetAlbumCoverUri(rdbStore, albumId, subtype, coverUri);
    CHECK_AND_RETURN_RET(ret == E_SUCCESS, ret);
    string coverHiddenUri;
    if (albumCounts.hiddenCount != 0) {
        ret = SetAlbumCoverHiddenUri(rdbStore, albumId, subtype, coverHiddenUri);
        CHECK_AND_RETURN_RET(ret == E_SUCCESS, ret);
    }

    CHECK_AND_RETURN_RET_LOG(albumId >= 0, E_HAS_DB_ERROR,
        "Can not get correct albumId, error albumId is %{public}d", albumId);
    string coverUriSql = PhotoAlbumColumns::ALBUM_COVER_URI;
    if (coverUri.empty()) {
        coverUriSql += " = NULL";
    } else {
        coverUriSql += " = '" + coverUri + "'";
    }
    string coverHiddenUriSql = PhotoAlbumColumns::HIDDEN_COVER;
    if (coverHiddenUri.empty()) {
        coverHiddenUriSql += " = NULL";
    } else {
        coverHiddenUriSql += " = '" + coverHiddenUri + "'";
    }

    sql = "UPDATE " + PhotoAlbumColumns::TABLE + " SET " +
        PhotoAlbumColumns::ALBUM_COUNT + " = " + to_string(albumCounts.count) + ", " +
        PhotoAlbumColumns::ALBUM_IMAGE_COUNT + " = " +  to_string(albumCounts.imageCount) + ", " +
        PhotoAlbumColumns::ALBUM_VIDEO_COUNT + " = " + to_string(albumCounts.videoCount) + ", " +
        PhotoAlbumColumns::HIDDEN_COUNT + " = " + to_string(albumCounts.hiddenCount) + ", " +
        PhotoAlbumColumns::CONTAINS_HIDDEN + " = " + to_string((albumCounts.hiddenCount == 0) ? 0 : 1) + ", " +
        coverUriSql + ", " + coverHiddenUriSql + " WHERE " +
        PhotoAlbumColumns::ALBUM_ID + " = " + to_string(albumId) + ";";
    return E_SUCCESS;
}

static std::string GetPhotoId(const std::string &uri)
{
    if (uri.compare(0, PhotoColumn::PHOTO_URI_PREFIX.size(),
        PhotoColumn::PHOTO_URI_PREFIX) != 0) {
        return "";
    }
    std::string tmp = uri.substr(PhotoColumn::PHOTO_URI_PREFIX.size());
    return tmp.substr(0, tmp.find_first_of('/'));
}

static int32_t RefreshAlbums(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const std::vector<RefreshAlbumData> &datas,
    function<void(PhotoAlbumType, PhotoAlbumSubType, int)> refreshProcessHandler)
{
    for (auto data : datas) {
        auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
        int32_t albumId = data.albumId;
        string sql;
        int32_t ret = MediaLibraryRdbUtils::FillOneAlbumCountAndCoverUri(rdbStore, albumId, subtype, sql);
        CHECK_AND_RETURN_RET(ret == E_SUCCESS, ret);

        ret = rdbStore->ExecuteSql(sql);
        CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, E_HAS_DB_ERROR,
            "Failed to execute sql:%{private}s", sql.c_str());
        MEDIA_DEBUG_LOG("Execute sql %{private}s success", sql.c_str());
        refreshProcessHandler(PhotoAlbumType::SYSTEM, subtype, albumId);
    }
    return E_SUCCESS;
}

static void DeleteAllAlbumId(const shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    string updateRefreshTableSql = "DELETE FROM " + ALBUM_REFRESH_TABLE;
    int32_t ret = rdbStore->ExecuteSql(updateRefreshTableSql);
    CHECK_AND_RETURN_LOG(ret == NativeRdb::E_OK,
        "Failed to execute sql:%{private}s", updateRefreshTableSql.c_str());
    MEDIA_INFO_LOG("Delete AlbumRefreshTable success");
}

static int32_t GetSystemRefreshAlbums(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    std::vector<RefreshAlbumData> &systemAlbums)
{
    vector<string> columns = { PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_SUBTYPE };
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.SetWhereClause(PhotoAlbumColumns::ALBUM_ID + " IN (SELECT " + REFRESH_ALBUM_ID + " FROM " +
        ALBUM_REFRESH_TABLE + ")");
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Can not query ALBUM_REFRESH_TABLE");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        RefreshAlbumData data;
        data.albumId = GetAlbumId(resultSet);
        data.albumSubtype = static_cast<PhotoAlbumSubType>(GetAlbumSubType(resultSet));
        systemAlbums.push_back(data);
    }
    resultSet->Close();
    return E_SUCCESS;
}

static int32_t GetIsUpdateAllAnalysis(const shared_ptr<MediaLibraryRdbStore> rdbStore, bool &isUpdateAllAnalysis)
{
    vector<string> columns = { REFRESH_ALBUM_ID };
    NativeRdb::RdbPredicates predicates(ALBUM_REFRESH_TABLE);
    predicates.EqualTo(REFRESH_ALBUM_ID, -1);
    shared_ptr<NativeRdb::ResultSet> resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Failed query RefreshAlbum.");
    if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        isUpdateAllAnalysis = true;
        MEDIA_INFO_LOG("isUpdateAllAnalysis is true.");
    }
    resultSet->Close();
    return E_SUCCESS;
}

static int32_t GetAnalysisRefreshAlbums(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    vector<RefreshAlbumData> &analysisAlbums, bool &isUpdateAllAnalysis)
{
    int ret = GetIsUpdateAllAnalysis(rdbStore, isUpdateAllAnalysis);
    if (ret == E_HAS_DB_ERROR) {
        return E_HAS_DB_ERROR;
    } else if (isUpdateAllAnalysis) {
        MEDIA_INFO_LOG("UpdateAllAnalysis.");
        return E_SUCCESS;
    }

    vector<string> columns = { PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_SUBTYPE };
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.SetWhereClause(PhotoAlbumColumns::ALBUM_ID + " IN (SELECT " + REFRESH_ALBUM_ID +
        " - 100000000 FROM " + ALBUM_REFRESH_TABLE + " WHERE refresh_album_id > 100000000)");
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Can not query ALBUM_REFRESH_TABLE");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        RefreshAlbumData data;
        data.albumId = GetAlbumId(resultSet);
        data.albumSubtype = static_cast<PhotoAlbumSubType>(GetAlbumSubType(resultSet));
        analysisAlbums.push_back(data);
    }
    resultSet->Close();
    return E_SUCCESS;
}

shared_ptr<ResultSet> QueryAlbumById(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &albumIds)
{
    vector<string> columns = {
        PhotoAlbumColumns::ALBUM_ID,
        PhotoAlbumColumns::ALBUM_SUBTYPE
    };
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.In(PhotoAlbumColumns::ALBUM_ID, albumIds);
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, nullptr, "Can not Query from rdb");
    return resultSet;
}

int32_t MediaLibraryRdbUtils::IsNeedRefreshByCheckTable(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    bool &signal)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "rdb is nullptr");

    RdbPredicates predicates(ALBUM_REFRESH_TABLE);
    vector<string> columns = { REFRESH_ALBUM_ID };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Can not query ALBUM_REFRESH_TABLE");

    int32_t count = 0;
    int32_t ret = resultSet->GetRowCount(count);
    if (ret != NativeRdb::E_OK) {
        resultSet->Close();
        MEDIA_ERR_LOG("GetRowCount failed ret:%{public}d", ret);
        return E_HAS_DB_ERROR;
    }
    if (count == 0) {
        MEDIA_DEBUG_LOG("count is zero, should not refresh");
        signal = false;
    } else {
        MEDIA_DEBUG_LOG("count is %{public}d, should refresh", count);
        signal = true;
    }
    resultSet->Close();
    return E_SUCCESS;
}

bool MediaLibraryRdbUtils::IsNeedRefreshAlbum()
{
    return isNeedRefreshAlbum.load();
}

void MediaLibraryRdbUtils::SetNeedRefreshAlbum(bool isNeedRefresh)
{
    isNeedRefreshAlbum = isNeedRefresh;
}

bool MediaLibraryRdbUtils::IsInRefreshTask()
{
    return isInRefreshTask.load();
}

static void SetAnalysisCoverPredicates(const string &albumId, const string &fileId, PhotoAlbumSubType albumSubtype,
    RdbPredicates &predicates)
{
    const bool grouped = albumSubtype == PhotoAlbumSubType::PORTRAIT ||
        albumSubtype == PhotoAlbumSubType::GROUP_PHOTO;
    predicates.InnerJoin(ANALYSIS_PHOTO_MAP_TABLE)->On({ "AnalysisPhotoMap.map_asset = Photos.file_id" });
    predicates.InnerJoin(ANALYSIS_ALBUM_TABLE)->On({ "AnalysisAlbum.album_id = AnalysisPhotoMap.map_album" });

    const string membership = grouped ?
        "AnalysisAlbum.group_tag = (SELECT group_tag FROM AnalysisAlbum WHERE album_id = ?)" :
        "Photos.file_id IN (SELECT map_asset FROM AnalysisPhotoMap WHERE map_album = ?)";
    predicates.SetWhereClause("Photos.file_id = ? AND " + MediaLibraryRdbUtils::GetAnalysisPhotoCountClause() +
        " AND " + membership);
    predicates.SetWhereArgs({ fileId, albumId });
}

static bool IsCoverValid(const shared_ptr<MediaLibraryRdbStore>& rdbStore, const string &albumId, const string &fileId,
    PhotoAlbumSubType albumSubtype, bool *complete = nullptr)
{
    CHECK_AND_RETURN_RET_DEBUG_LOG(!fileId.empty(), false, "Invalid cover: empty file_id");
    //Shooting-mode membership is based on photo attributes.
    if (albumSubtype == PhotoAlbumSubType::SHOOTING_MODE) {
        CHECK_AND_EXECUTE(complete == nullptr, *complete = false);
        return false;
    }
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);

    SetAnalysisCoverPredicates(albumId, fileId, albumSubtype, predicates);

    predicates.Limit(1);
    vector<string> columns;
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_EXECUTE(complete == nullptr, *complete = resultSet != nullptr);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, false,
        "Can not query Photos, albumId: %{public}s, fileId: %{public}s", albumId.c_str(), fileId.c_str());
    int32_t count = 0;
    int32_t ret = resultSet->GetRowCount(count);
    CHECK_AND_EXECUTE(complete == nullptr, *complete = ret == NativeRdb::E_OK && count >= 0);
    if (ret != NativeRdb::E_OK) {
        resultSet->Close();
        MEDIA_ERR_LOG("GetRowCount failed, albumId: %{public}s, fileId: %{public}s, ret:%{public}d",
            albumId.c_str(), fileId.c_str(), ret);
        return false;
    }

    bool result = true;
    if (count == 0) {
        MEDIA_WARN_LOG("Invalid cover: albumId: %{public}s, fileId: %{public}s not exist",
            albumId.c_str(), fileId.c_str());
        result = false;
    }
    resultSet->Close();
    return result;
}

void MediaLibraryRdbUtils::GetPortraitAlbumCoverPredicates(const string &albumId, RdbPredicates &predicates)
{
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

    // INNER JOIN tab_analysis_image_face ON tab_analysis_image_face.file_id = Photos.file_id
    string anaImageFaceFileId = VISION_IMAGE_FACE_TABLE + "." + MediaColumn::MEDIA_ID;
    clause = anaImageFaceFileId + "=" + photosFileId;
    predicates.InnerJoin(VISION_IMAGE_FACE_TABLE)->On({ clause });

    clause = GetAnalysisPhotoCountClause() + " ";
    clause += "AND AnalysisAlbum.album_id IN (SELECT album_id FROM AnalysisAlbum where AnalysisAlbum.group_tag "
        "IN (SELECT group_tag FROM AnalysisAlbum WHERE album_id = " + albumId + " LIMIT 1))";
    predicates.SetWhereClause(clause);

    predicates.OrderByAsc(
        "CASE WHEN AnalysisAlbum.group_tag LIKE '%' || tab_analysis_image_face.tag_id || '%' THEN 0 ELSE 1 END");
    predicates.OrderByDesc(VISION_IMAGE_FACE_TABLE + "." + IS_EXCLUDED);
    predicates.OrderByDesc(VISION_IMAGE_FACE_TABLE + "." + FACE_AESTHETICS_SCORE);
    predicates.OrderByAsc("CASE WHEN tab_analysis_image_face.total_faces = 1 THEN 0 ELSE 1 END");
    predicates.OrderByDesc(PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_DATE_ADDED);
    predicates.Limit(1);
}

void MediaLibraryRdbUtils::GetHumanPetGroupPhotoAlbumCoverPredicates(const string &albumId,
    RdbPredicates &predicates)
{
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

    // LEFT JOIN so photos without image_face/pet_face rows still rank as last-tier candidates.
    string anaImageFaceFileId = VISION_IMAGE_FACE_TABLE + "." + MediaColumn::MEDIA_ID;
    clause = anaImageFaceFileId + "=" + photosFileId;
    predicates.LeftOuterJoin(VISION_IMAGE_FACE_TABLE)->On({ clause });
    string anaPetFaceFileId = VISION_PET_FACE_TABLE + "." + MediaColumn::MEDIA_ID;
    string petTagId = VISION_PET_FACE_TABLE + "." + PET_TAG_ID;
    clause = anaPetFaceFileId + "=" + photosFileId + " AND " + petTagId + " LIKE 'pet_%'" +
             " AND instr(AnalysisAlbum." + GROUP_TAG + ", " + petTagId + ") > 0";
    predicates.LeftOuterJoin(VISION_PET_FACE_TABLE)->On({ clause });

    clause = MediaLibraryRdbUtils::GetAnalysisPhotoCountClause() + " ";
    clause += "AND AnalysisAlbum.album_id IN (SELECT album_id FROM AnalysisAlbum where AnalysisAlbum.group_tag "
              "IN (SELECT group_tag FROM AnalysisAlbum WHERE album_id = " + albumId + " LIMIT 1))";
    predicates.SetWhereClause(clause);

    predicates.OrderByAsc("CASE WHEN " + anaImageFaceFileId + " IS NOT NULL THEN 0 WHEN " +
                          anaPetFaceFileId + " IS NOT NULL THEN 1 ELSE 2 END");
    predicates.OrderByAsc(
        "CASE WHEN AnalysisAlbum.group_tag LIKE '%' || tab_analysis_image_face.tag_id || '%' THEN 0 ELSE 1 END");
    predicates.OrderByDesc(VISION_IMAGE_FACE_TABLE + "." + IS_EXCLUDED);
    predicates.OrderByDesc(VISION_IMAGE_FACE_TABLE + "." + FACE_AESTHETICS_SCORE);
    predicates.OrderByDesc(VISION_PET_FACE_TABLE + "." + PET_IS_EXCLUDED);
    predicates.OrderByDesc(VISION_PET_FACE_TABLE + "." + PET_FACE_SCORE);
    predicates.OrderByAsc("CASE WHEN tab_analysis_image_face.total_faces = 1 THEN 0 ELSE 1 END");
    predicates.OrderByDesc(PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_DATE_ADDED);
    predicates.Limit(1);
}

void MediaLibraryRdbUtils::GetPetAlbumCoverPredicates(const string &albumId, RdbPredicates &predicates)
{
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

    // INNER JOIN pet_face, joined by file only (same shape as portrait's image_face join): a cover
    // candidate must contain a recognized pet face. pet_tag_id only participates in ordering.
    string anaPetFaceFileId = VISION_PET_FACE_TABLE + "." + MediaColumn::MEDIA_ID;
    string petTagId = VISION_PET_FACE_TABLE + "." + PET_TAG_ID;
    clause = anaPetFaceFileId + " = " + photosFileId;
    predicates.InnerJoin(VISION_PET_FACE_TABLE)->On({ clause });

    clause = MediaLibraryRdbUtils::GetAnalysisPhotoCountClause() + " ";
    clause += "AND AnalysisAlbum.album_id IN (SELECT album_id FROM AnalysisAlbum where AnalysisAlbum.group_tag "
              "IN (SELECT group_tag FROM AnalysisAlbum WHERE album_id = " + albumId + " LIMIT 1))";
    predicates.SetWhereClause(clause);

    // Align with portrait: tag matching only ranks candidates; it does not filter membership.
    predicates.OrderByAsc(
        "CASE WHEN AnalysisAlbum.group_tag LIKE '%' || " + petTagId + " || '%' THEN 0 ELSE 1 END");
    predicates.OrderByDesc(VISION_PET_FACE_TABLE + "." + PET_IS_EXCLUDED);
    predicates.OrderByDesc(VISION_PET_FACE_TABLE + "." + PET_FACE_SCORE);
    predicates.OrderByAsc("CASE WHEN " + VISION_PET_FACE_TABLE + "." + PET_TOTAL_FACES +
                          " = 1 THEN 0 ELSE 1 END");
    predicates.OrderByDesc(PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_DATE_ADDED);
    predicates.Limit(1);
}

static shared_ptr<ResultSet> QueryPortraitCoverRows(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const string &albumId, bool moveToFirst, PhotoAlbumSubType subtype = PhotoAlbumSubType::PORTRAIT)
{
    MediaLibraryTracer tracer;
    tracer.Start("QueryPortraitCover");
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    if (subtype == PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO) {
        MediaLibraryRdbUtils::GetHumanPetGroupPhotoAlbumCoverPredicates(albumId, predicates);
    } else if (subtype == PhotoAlbumSubType::PET_GROUP_PHOTO) {
        MediaLibraryRdbUtils::GetPetAlbumCoverPredicates(albumId, predicates);
    } else {
        MediaLibraryRdbUtils::GetPortraitAlbumCoverPredicates(albumId, predicates);
    }
    const string columnFileId = PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_ID;
    const string columnDisplayName = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_NAME;
    const string columnData = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_FILE_PATH;
    const vector<string> columns = { columnFileId, columnDisplayName, columnData };

    auto resultSet = rdbStore->QueryByStepWithoutCount(predicates, columns, true);
    CHECK_AND_RETURN_RET(resultSet != nullptr, nullptr);
    CHECK_AND_RETURN_RET(moveToFirst, resultSet);
    int32_t err = resultSet->GoToFirstRow();
    MediaLibraryRestore::GetInstance().CheckRestore(err);
    return resultSet;
}

shared_ptr<ResultSet> MediaLibraryRdbUtils::QueryPortraitAlbumCover(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const string &albumId)
{
    return QueryPortraitCoverRows(rdbStore, albumId, true);
}

shared_ptr<ResultSet> MediaLibraryRdbUtils::QueryHumanPetGroupPhotoAlbumCover(
    const shared_ptr<MediaLibraryRdbStore> &rdbStore, const string &albumId)
{
    return QueryPortraitCoverRows(rdbStore, albumId, true, PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO);
}

shared_ptr<ResultSet> MediaLibraryRdbUtils::QueryPetAlbumCover(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const string &albumId)
{
    MediaLibraryTracer tracer;
    tracer.Start("QueryPetCover");
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    MediaLibraryRdbUtils::GetPetAlbumCoverPredicates(albumId, predicates);
    const string columnFileId = PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_ID;
    const string columnDisplayName = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_NAME;
    const string columnData = PhotoColumn::PHOTOS_TABLE + "." + MediaColumn::MEDIA_FILE_PATH;
    const vector<string> columns = { columnFileId, columnDisplayName, columnData };

    auto resultSet = rdbStore->QueryByStepWithoutCount(predicates, columns, true);
    CHECK_AND_RETURN_RET(resultSet != nullptr, nullptr);
    int32_t err = resultSet->GoToFirstRow();
    MediaLibraryRestore::GetInstance().CheckRestore(err);
    return resultSet;
}

static void SetPortraitValuesWithCache(shared_ptr<UpdateAlbumDataWithCache> portraitData,
    const UpdateAlbumData &data, ValuesBucket &values)
{
    if (data.albumCount != portraitData->albumCount) {
        MEDIA_INFO_LOG("Update with cache: Portrait album %{public}d. oldCount: %{public}d, newCount: %{public}d",
                       data.albumId, data.albumCount, portraitData->albumCount);
        values.PutInt(PhotoAlbumColumns::ALBUM_COUNT, portraitData->albumCount);
    }
    MediaLibraryRdbUtils::SetAnalysisDefaultCoverValues(data.albumSubtype, data.albumCoverUri,
        portraitData->albumCoverUri, values);
    if (data.albumCoverUri != portraitData->albumCoverUri) {
        MEDIA_INFO_LOG("Update with cache: Portrait album %{public}d. oldCover: %{public}s, newCover: %{public}s",
                       data.albumId, MediaFileUtils::GetUriWithoutDisplayname(data.albumCoverUri).c_str(),
                       MediaFileUtils::GetUriWithoutDisplayname(portraitData->albumCoverUri).c_str());
    }
}

static void UpdatePortraitCache(const shared_ptr<MediaLibraryRdbStore> rdbStore, const ValuesBucket &values,
    const UpdateAlbumData &data, map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> &portraitCacheMap)
{
    // get update data
    auto portraitData = make_shared<UpdateAlbumDataWithCache>();
    portraitData->albumCount = data.albumCount;
    portraitData->albumCoverUri = data.albumCoverUri;
    ValueObject valueObject;
    if (values.GetObject(PhotoAlbumColumns::ALBUM_COUNT, valueObject)) {
        valueObject.GetInt(portraitData->albumCount);
    }
    if (values.GetObject(PhotoAlbumColumns::ALBUM_COVER_URI, valueObject)) {
        valueObject.GetString(portraitData->albumCoverUri);
    }
    // select all albumId
    string albumId = to_string(data.albumId);
    string clause = "group_tag IN (SELECT group_tag FROM AnalysisAlbum WHERE album_id = " + albumId +
        " AND album_subtype = " + to_string(data.albumSubtype) + ")";
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.SetWhereClause(clause);
    auto resultSet = rdbStore->Query(predicates,  { PhotoAlbumColumns::ALBUM_ID });
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "Failed to get Analysis Album Ids");
    // update cache map
    while (resultSet->GoToNextRow() == E_OK) {
        int32_t albumId = GetAlbumId(resultSet);
        portraitCacheMap[albumId] = portraitData;
    }
    resultSet->Close();
}

static void UpdateGroupPhotoCache(const shared_ptr<MediaLibraryRdbStore> rdbStore, const ValuesBucket &values,
    const UpdateAlbumData &data, map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> &portraitCacheMap)
{
    UpdatePortraitCache(rdbStore, values, data, portraitCacheMap);
}

static int32_t SetPortraitCoverUpdateValues(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const UpdateAlbumData &data, ValuesBucket &values, int32_t newCount, bool checkResult)
{
    const string albumId = to_string(data.albumId);
    const string coverId = GetPhotoId(data.albumCoverUri);
    bool complete = true;
    const auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    const bool updateCover = data.isCoverSatisfied == static_cast<uint8_t>(CoverSatisfiedType::NO_SETTING) ||
        !IsCoverValid(rdbStore, albumId, coverId, subtype, checkResult ? &complete : nullptr);
    CHECK_AND_RETURN_RET(complete, E_HAS_DB_ERROR);
    if (!updateCover) {
        return E_SUCCESS;
    }
    shared_ptr<ResultSet> coverResult = QueryPortraitCoverRows(rdbStore, albumId, !checkResult, subtype);
    CHECK_AND_RETURN_RET_LOG(coverResult != nullptr, E_HAS_DB_ERROR,
        "Failed to query Portrait Album Cover");
    string checkedCover;
    CHECK_AND_RETURN_RET(!checkResult || ReadCheckedCover(coverResult, checkedCover), E_HAS_DB_ERROR);
    SetPortraitCover(coverResult, data, values, newCount, checkResult ? &checkedCover : nullptr);
    coverResult->Close();
    return E_SUCCESS;
}

static int32_t SetPortraitUpdateValues(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const UpdateAlbumData &data, ValuesBucket &values, bool checkResult = false)
{
    const vector<string> countColumns = {
        MEDIA_COLUMN_COUNT_DISTINCT_FILE_ID
    };
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    const string albumId = to_string(data.albumId);
    GetPortraitAlbumCountPredicates(albumId, predicates);
    shared_ptr<ResultSet> countResult = QueryGoToFirst(rdbStore, predicates, countColumns, checkResult);
    CHECK_AND_RETURN_RET_LOG(countResult != nullptr, E_HAS_DB_ERROR, "Failed to query Portrait Album Count");

    int32_t newCount = SetCount(countResult, data, values, false, checkResult);
    countResult->Close();
    CHECK_AND_RETURN_RET(!checkResult || newCount >= 0, E_HAS_DB_ERROR);
    return SetPortraitCoverUpdateValues(rdbStore, data, values, newCount, checkResult);
}

static int32_t SetGroupPhotoValuesWithCache(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const shared_ptr<UpdateAlbumDataWithCache> &groupData, const UpdateAlbumData &data, ValuesBucket &values,
    bool checkResult)
{
    const bool manualCover = data.isCoverSatisfied == static_cast<uint8_t>(CoverSatisfiedType::USER_SETTING) ||
        data.isCoverSatisfied == static_cast<uint8_t>(CoverSatisfiedType::USER_SETTING_EDITE);
    if (!manualCover || data.albumCoverUri == groupData->albumCoverUri) {
        SetPortraitValuesWithCache(groupData, data, values);
        return E_SUCCESS;
    }

    const int32_t cachedCount = groupData->albumCount;
    // Legacy count reads can return zero on error. Only reuse a zero verified by a checked read.
    if (cachedCount < 0 || (cachedCount == 0 && !checkResult)) {
        return SetPortraitUpdateValues(rdbStore, data, values, true);
    }
    if (cachedCount != data.albumCount) {
        values.PutInt(PhotoAlbumColumns::ALBUM_COUNT, cachedCount);
    }
    return SetPortraitCoverUpdateValues(rdbStore, data, values, cachedCount, true);
}

static void RefreshHighlightAlbum(int32_t albumId)
{
    vector<string> albumIds;
    albumIds.push_back(to_string(albumId));
    MediaAnalysisHelper::AsyncStartMediaAnalysisService(
        static_cast<int32_t>(Media::MediaAnalysisProxy::ActivateServiceType::HIGHLIGHT_COVER_GENERATE), albumIds);
}

static bool IsInSystemAlbum(std::shared_ptr<MediaLibraryRdbStore> &rdbStore,
    RdbPredicates &predicates, PhotoAlbumSubType subtype)
{
    vector<string> columns = {PhotoColumn::MEDIA_IS_FAV, PhotoColumn::MEDIA_TYPE, PhotoColumn::MEDIA_DATE_TRASHED,
    PhotoColumn::PHOTO_STRONG_ASSOCIATION, PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS};
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "failed to acquire result from visitor query.");
    bool ret = false;
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        switch (subtype) {
            case PhotoAlbumSubType::FAVORITE:
                ret = GetIntValFromColumn(resultSet, PhotoColumn::MEDIA_IS_FAV) == 1;
                break;
            case PhotoAlbumSubType::VIDEO:
                ret = GetIntValFromColumn(resultSet, PhotoColumn::MEDIA_TYPE) == MediaType::MEDIA_TYPE_VIDEO;
                break;
            case PhotoAlbumSubType::IMAGE:
                ret = GetIntValFromColumn(resultSet, PhotoColumn::MEDIA_TYPE) == MediaType::MEDIA_TYPE_IMAGE;
                break;
            case PhotoAlbumSubType::TRASH:
                ret = GetLongValFromColumn(resultSet, PhotoColumn::MEDIA_DATE_TRASHED) == 0;
                break;
            case PhotoAlbumSubType::CLOUD_ENHANCEMENT:
                ret = GetIntValFromColumn(resultSet, PhotoColumn::PHOTO_STRONG_ASSOCIATION) ==
                    static_cast<int32_t>(StrongAssociationType::CLOUD_ENHANCEMENT);
                break;
            case PhotoAlbumSubType::LIVEPHOTO_4D:
                ret = GetIntValFromColumn(resultSet, PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS) ==
                    static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D);
                break;
            default:
                MEDIA_ERR_LOG("albumSubtype is invalid: %{public}d", subtype);
                break;
        }
    } else {
        MEDIA_ERR_LOG("resultSet GoToNextRow failed");
    }
    resultSet->Close();
    return ret;
}

int32_t UpdateCoverUriSourceToDefault(int32_t albumId)
{
    MEDIA_DEBUG_LOG("UpdateCoverUriSourceToDefault enter, albumId:%{public}d", albumId);
    RdbPredicates newPredicates(PhotoAlbumColumns::TABLE);
    ValuesBucket values;
    values.PutLong(PhotoAlbumColumns::ALBUM_DATE_MODIFIED, MediaFileUtils::UTCTimeMilliSeconds());
    values.PutInt(PhotoAlbumColumns::COVER_URI_SOURCE, CoverUriSource::DEFAULT_COVER);

    string UPDATE_CONDITION = PhotoAlbumColumns::ALBUM_ID + " = " + to_string(albumId) + " AND " +
        PhotoAlbumColumns::COVER_URI_SOURCE + " > " + to_string(CoverUriSource::DEFAULT_COVER);

    newPredicates.SetWhereClause(UPDATE_CONDITION);

    int32_t changedRows = OHOS::Media::MediaLibraryRdbStore::UpdateWithDateTime(values, newPredicates);
    CHECK_AND_PRINT_LOG(changedRows >= 0, "Update photo album failed: %{public}d", changedRows);

    return changedRows;
}

static bool IsShareAlbumCoverInvalid(std::shared_ptr<MediaLibraryRdbStore> &rdbStore,
    RdbPredicates &predicates, const UpdateAlbumData &data)
{
    vector<string> columns = { PhotoColumn::PHOTO_OWNER_ALBUM_ID, PhotoColumn::PHOTO_IS_SHARED };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, false,
        "IsShareAlbumCoverInvalid: failed to query cover asset, albumId=%{public}d", data.albumId);
    bool isCoverInShareAlbum = false;
    int32_t ownerAlbumId = -1;
    int32_t isShared = 0;
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        ownerAlbumId = GetIntValFromColumn(resultSet, PhotoColumn::PHOTO_OWNER_ALBUM_ID);
        isShared = GetIntValFromColumn(resultSet, PhotoColumn::PHOTO_IS_SHARED);
        isCoverInShareAlbum = (ownerAlbumId == data.albumId) && (isShared == 1);
    } else {
        MEDIA_WARN_LOG("IsShareAlbumCoverInvalid: cover asset not found, albumId=%{public}d", data.albumId);
    }
    resultSet->Close();
    if (!isCoverInShareAlbum) {
        UpdateCoverUriSourceToDefault(data.albumId);
    }
    MEDIA_DEBUG_LOG("IsShareAlbumCoverInvalid: albumId:%{public}d, coverValid:%{public}d, ownerAlbumId:%{public}d, "
        "isShared:%{public}d", data.albumId, static_cast<int32_t>(isCoverInShareAlbum), ownerAlbumId, isShared);
    return !isCoverInShareAlbum;
}

static bool IsNeedSetCover(UpdateAlbumData &data, PhotoAlbumSubType subtype, const bool hiddenState)
{
    MEDIA_DEBUG_LOG(
        "IsNeedSetCover enter, albumId:%{public}d, coverUri:%{public}s, subtype:%{public}d, coverUriSource:%{public}d"
        ", hiddenState:%{public}d", data.albumId, data.albumCoverUri.c_str(), static_cast<int32_t>(subtype),
        data.coverUriSource, (int)hiddenState);
    // manual cover and cover in the album
    if (data.coverUriSource == static_cast<int32_t>(CoverUriSource::DEFAULT_COVER) ||
        data.albumCoverUri.empty() || hiddenState) { // first pull
        return true;
    }
    string &coverUri = data.albumCoverUri;
    string fileId = MediaLibraryDataManagerUtils::GetFileIdFromPhotoUri(coverUri);

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Failed to get rdbStore when query owner_album_id");
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);

    string checkCoverValid = MediaColumn::MEDIA_ID + " = " + fileId + " AND " +
        MediaColumn::MEDIA_DATE_TRASHED + " = 0 AND " + MediaColumn::MEDIA_HIDDEN + " = 0 AND " +
        MediaColumn::MEDIA_TIME_PENDING + " = 0 AND " + PhotoColumn::PHOTO_IS_TEMP + " = 0 AND " +
        PhotoColumn::PHOTO_BURST_COVER_LEVEL + " = " +
        to_string(static_cast<int32_t>(BurstCoverLevelType::COVER)) +
        " AND " + PhotoColumn::PHOTO_SYNC_STATUS + " = 0 AND " + PhotoColumn::PHOTO_CLEAN_FLAG + " = 0" +
        " AND " + PhotoColumn::PHOTO_VISIBILITY + " = 0";
    predicates.SetWhereClause(checkCoverValid);
    if (subtype == PhotoAlbumSubType::SHARE_GENERIC) {
        return IsShareAlbumCoverInvalid(rdbStore, predicates, data);
    }
    if (PhotoAlbum::IsUserOrSourceAlbumSubtype(subtype)) {
        vector<string> columns = { PhotoColumn::PHOTO_OWNER_ALBUM_ID };
        auto resultSet = rdbStore->Query(predicates, columns);
        CHECK_AND_RETURN_RET_INFO_LOG(resultSet != nullptr, E_HAS_DB_ERROR,
            "failed to acquire result from visitor query.");
        int32_t ownerAlbumId = -1;
        if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
            ownerAlbumId = GetIntValFromColumn(resultSet, PhotoColumn::PHOTO_OWNER_ALBUM_ID);
        } else {
            MEDIA_ERR_LOG("resultSet GoToNextRow failed, fileId:%{public}s", fileId.c_str());
        }
        auto isInAlbum = ownerAlbumId == data.albumId;
        if (!isInAlbum) {
            UpdateCoverUriSourceToDefault(data.albumId);
        }
        MEDIA_DEBUG_LOG("IsNeedSetCover: ownerAlbumId:%{public}d", ownerAlbumId);
        resultSet->Close();
        return !isInAlbum;
    }
    auto isInAlbum = IsInSystemAlbum(rdbStore, predicates, subtype);
    if (!isInAlbum) {
        UpdateCoverUriSourceToDefault(data.albumId);
    }
    return !isInAlbum;
}

static int32_t SetShootingModeAlbumQueryOrder(RdbPredicates& predicates, const string& albumName,
    vector<string>& columns)
{
    columns.push_back("max(date_taken)");
    ShootingModeAlbumType type {};
    if (!ShootingModeAlbum::AlbumNameToShootingModeAlbumType(albumName, type)) {
        MEDIA_ERR_LOG("Invalid shooting mode album name: %{public}s", albumName.c_str());
        predicates.EqualTo(PhotoColumn::MEDIA_ID, to_string(0));
        return E_INVALID_ARGUMENTS;
    }
    if (type != ShootingModeAlbumType::MOVING_PICTURE) {
        predicates.IndexedBy(ShootingModeAlbum::GetQueryAssetsIndex(type));
    }
    return E_SUCCESS;
}

static void ApplyCoverOrder(RdbPredicates& predicates, const string& orderKey, const string& orderSubKey,
    int32_t orderType)
{
    if (orderType == 1) {
        CHECK_AND_EXECUTE(orderKey.empty(), predicates.OrderByAsc(orderKey));
        CHECK_AND_EXECUTE(orderSubKey.empty(), predicates.OrderByAsc(orderSubKey));
        predicates.OrderByAsc(MediaColumn::MEDIA_ID);
    } else if (orderType == 0) {
        CHECK_AND_EXECUTE(orderKey.empty(), predicates.OrderByDesc(orderKey));
        CHECK_AND_EXECUTE(orderSubKey.empty(), predicates.OrderByDesc(orderSubKey));
        predicates.OrderByDesc(MediaColumn::MEDIA_ID);
    }
    return;
}

static inline void ReplaceCountColumn(vector<string>& columns)
{
    for (auto &column : columns) {
        if (column == CONST_MEDIA_COLUMN_COUNT_1) {
            column = "count(1) over() as 'count(1)'";
            break;
        }
    }
}

void MediaLibraryRdbUtils::DetermineQueryOrder(RdbPredicates& predicates, const UpdateAlbumData& data,
    bool hiddenState, vector<string>& columns)
{
    PhotoAlbumSubType subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);

    if (subtype == PhotoAlbumSubType::PET) {
        predicates.OrderByDesc(MediaColumn::MEDIA_DATE_TAKEN)->OrderByDesc(MediaColumn::MEDIA_ID);
        return;
    }
    if (subtype == PhotoAlbumSubType::SHARE_GENERIC) {
        predicates.SetOrder("COALESCE(" + PhotoColumn::PHOTO_SHARE_GROUP + ", 0) DESC, "
            + PhotoColumn::MEDIA_DATE_TAKEN + " DESC, "
            + PhotoColumn::MEDIA_NAME + " DESC");
        predicates.IndexedBy(PhotoColumn::PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX);
        return;
    }

    if (subtype == PhotoAlbumSubType::HIDDEN || hiddenState) {
        if (!data.hiddenCoverOrderKey.empty() || !data.hiddenCoverOrderSubKey.empty()) {
            ReplaceCountColumn(columns);
            ApplyCoverOrder(predicates, data.hiddenCoverOrderKey, data.hiddenCoverOrderSubKey,
                data.hiddenCoverOrderType);
        }
    } else {
        if (!data.coverOrderKey.empty() || !data.coverOrderSubKey.empty()) {
            ReplaceCountColumn(columns);
            ApplyCoverOrder(predicates, data.coverOrderKey, data.coverOrderSubKey, data.coverOrderType);
        }
    }
    // Original logic when no custom order is set
    if (subtype == PhotoAlbumSubType::HIDDEN || hiddenState) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_HIDDEN_TIME_INDEX);
    } else if (subtype == PhotoAlbumSubType::VIDEO || subtype == PhotoAlbumSubType::IMAGE) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_MEDIA_TYPE_INDEX);
    } else if (subtype == PhotoAlbumSubType::FAVORITE) {
        predicates.IndexedBy(PhotoColumn::PHOTO_FAVORITE_INDEX);
    } else if (subtype == PhotoAlbumSubType::CLOUD_ENHANCEMENT) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SORT_MEDIA_TYPE_DATE_TAKEN_INDEX);
    } else if (PhotoAlbum::IsUserOrSourceAlbumSubtype(subtype)) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SORT_IN_ALBUM_DATE_TAKEN_INDEX);
    } else if (subtype == PhotoAlbumSubType::SHOOTING_MODE) {
        SetShootingModeAlbumQueryOrder(predicates, data.albumName, columns);
    } else {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_READY_INDEX);
    }
}

// 共享相册封面查询：需要 photo_visibility=0（排除封禁图片）
static void SetShareAlbumCover(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    UpdateAlbumData &data, ValuesBucket &values, const bool hiddenState, vector<string>& columns)
{
    RdbPredicates coverPredicates(PhotoColumn::PHOTOS_TABLE);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(data, coverPredicates, hiddenState, true, true);
    MediaLibraryRdbUtils::DetermineQueryOrder(coverPredicates, data, hiddenState, columns);
    coverPredicates.Limit(1);
    auto coverResult = QueryGoToFirst(rdbStore, coverPredicates, columns);
    if (coverResult != nullptr) {
        SetCover(coverResult, data, values, hiddenState);
        coverResult->Close();
    }
}

static bool SetNonSharedCover(const shared_ptr<ResultSet> &fileResult, UpdateAlbumData &data,
    ValuesBucket &values, bool hiddenState, bool checkResult)
{
    const auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    if (subtype == PhotoAlbumSubType::HIGHLIGHT || subtype == PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS ||
        !IsNeedSetCover(data, subtype, hiddenState)) {
        return true;
    }
    string checkedCover;
    CHECK_AND_RETURN_RET(!checkResult || data.newTotalCount == 0 || ReadCheckedCover(fileResult, checkedCover, true),
        false);
    SetCover(fileResult, data, values, hiddenState, checkResult ? &checkedCover : nullptr);
    return true;
}

// PET 的增删/纠错主路径使用 AccurateRefresh::AnalysisAlbumAccurateRefresh;
// 这里只服务全量重算路径（克隆 UpdateDatabase、扫描等）对 PET 相册的 count/cover 更新。
static int32_t SetPetAlbumCover(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    UpdateAlbumData &data, ValuesBucket &values, const bool hiddenState, bool checkResult)
{
    const string &coverColumn = hiddenState ? PhotoAlbumColumns::HIDDEN_COVER : PhotoAlbumColumns::ALBUM_COVER_URI;
    const string oldCover = hiddenState ? data.hiddenCover : data.albumCoverUri;
    // 调用方在进入本函数前已将最新 count 写入 data.newTotalCount，等价于原先的 newCount 形参。
    if (data.newTotalCount == 0) {
        if (!oldCover.empty()) {
            values.PutString(coverColumn, "");
        }
        if (!hiddenState) {
            values.PutInt(IS_COVER_SATISFIED, static_cast<int32_t>(CoverSatisfiedType::DEFAULT_SETTING));
        }
        return E_OK;
    }

    string coverId = GetPhotoId(oldCover);
    bool complete = true;
    // 用户/AI 手动封面优先保留，只有未设置或已失效时才重选。
    const auto petSubtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    const bool updateCover = data.isCoverSatisfied == static_cast<uint8_t>(CoverSatisfiedType::NO_SETTING) ||
    !IsCoverValid(rdbStore, to_string(data.albumId), coverId, petSubtype, checkResult ? &complete : nullptr);
    CHECK_AND_RETURN_RET(complete, E_HAS_DB_ERROR);
    if (!updateCover) {
        return E_OK;
    }

    shared_ptr<ResultSet> coverResult;
    if (hiddenState) {
        RdbPredicates coverPredicates(PhotoColumn::PHOTOS_TABLE);
        MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(data, coverPredicates, true, true);
        vector<string> columns = {
            PhotoColumn::MEDIA_ID, PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME
        };
        MediaLibraryRdbUtils::DetermineQueryOrder(coverPredicates, data, true, columns);
        coverPredicates.Limit(1);
        coverResult = QueryGoToFirst(rdbStore, coverPredicates, columns, checkResult);
    } else {
        coverResult = MediaLibraryRdbUtils::QueryPetAlbumCover(rdbStore, to_string(data.albumId));
    }
    CHECK_AND_RETURN_RET_LOG(coverResult != nullptr, E_HAS_DB_ERROR, "Failed to query pet album cover");
    string checkedCover;
    CHECK_AND_RETURN_RET(!checkResult || ReadCheckedCover(coverResult, checkedCover, true), E_HAS_DB_ERROR);
    if (hiddenState) {
        SetCover(coverResult, data, values, true, checkResult ? &checkedCover : nullptr);
    } else {
        SetPortraitCover(coverResult, data, values, data.newTotalCount, checkResult ? &checkedCover : nullptr);
    }
    coverResult->Close();
    return E_OK;
}

static int32_t SetPetUpdateValues(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    UpdateAlbumData &data, ValuesBucket &values, const bool hiddenState, bool checkResult)
{
    RdbPredicates countPredicates(PhotoColumn::PHOTOS_TABLE);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(data, countPredicates, hiddenState, true);
    auto countResult = QueryGoToFirst(rdbStore, countPredicates, {MEDIA_COLUMN_COUNT_DISTINCT_FILE_ID}, checkResult);
    CHECK_AND_RETURN_RET(countResult != nullptr, E_HAS_DB_ERROR);
    int32_t newCount = SetCount(countResult, data, values, hiddenState, checkResult);
    countResult->Close();
    CHECK_AND_RETURN_RET(!checkResult || newCount >= 0, E_HAS_DB_ERROR);
    data.newTotalCount = newCount;
    data.newTotalCount = newCount;

    return SetPetAlbumCover(rdbStore, data, values, hiddenState, checkResult);
}

// 非 hidden 的非 ANALYSIS 域相册，额外统计 image/video 分项计数；count 取 data.newTotalCount
static int32_t SetVideoCountIfNeed(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    UpdateAlbumData &data, ValuesBucket &values, const bool hiddenState, const vector<string> &columns)
{
    PhotoAlbumSubType subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    if (hiddenState || (subtype >= PhotoAlbumSubType::ANALYSIS_START &&
        subtype <= PhotoAlbumSubType::ANALYSIS_END)) {
        return E_OK;
    }
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(data, predicates, hiddenState, true);
    predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_MEDIA_TYPE_INDEX);
    string queryCondition = predicates.GetWhereClause();
    if (queryCondition.empty()) {
        predicates.EqualTo(MediaColumn::MEDIA_TYPE, to_string(MEDIA_TYPE_VIDEO));
    } else {
        predicates.SetWhereClause(
            "(" + queryCondition + ") AND " + MediaColumn::MEDIA_TYPE + " = " + to_string(MEDIA_TYPE_VIDEO));
    }
    auto fileResultVideo = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET_LOG(fileResultVideo != nullptr, E_HAS_DB_ERROR, "Failed to query fileResultVideo");
    SetImageVideoCount(data.newTotalCount, fileResultVideo, data, values);
    fileResultVideo->Close();
    return E_OK;
}

static int32_t SetUpdateValues(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    UpdateAlbumData &data, ValuesBucket &values, const bool hiddenState, bool checkResult = false)
{
    PhotoAlbumSubType subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    if (subtype == PhotoAlbumSubType::PET) {
        return SetPetUpdateValues(rdbStore, data, values, hiddenState, checkResult);
    }
    vector<string> columns = {
        CONST_MEDIA_COLUMN_COUNT_1, PhotoColumn::MEDIA_ID,
        PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_HIDDEN_TIME,
        PhotoColumn::MEDIA_DATE_ADDED,
        PhotoColumn::MEDIA_DATE_TAKEN
    };
    bool isShareAlbum = (subtype == PhotoAlbumSubType::SHARE_GENERIC);
    bool filterVisibility = true;  // count 查询过滤 photo_visibility

    // 先查 count
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(data, predicates, hiddenState, true, filterVisibility);
    MediaLibraryRdbUtils::DetermineQueryOrder(predicates, data, hiddenState, columns);
    predicates.Limit(1);
    auto fileResult = QueryGoToFirst(rdbStore, predicates, columns, checkResult);
    CHECK_AND_RETURN_RET_LOG(fileResult != nullptr, E_HAS_DB_ERROR, "Failed to query fileResult");
    int32_t newCount = SetCount(fileResult, data, values, hiddenState, checkResult);
    CHECK_AND_RETURN_RET(!checkResult || newCount >= 0, E_HAS_DB_ERROR);
    data.newTotalCount = newCount;

    // 再查 cover（共享相册需要 photo_visibility=0）
    if (isShareAlbum && IsNeedSetCover(data, subtype, hiddenState)) {
        SetShareAlbumCover(rdbStore, data, values, hiddenState, columns);
    } else if (!isShareAlbum) {
        CHECK_AND_RETURN_RET(SetNonSharedCover(fileResult, data, values, hiddenState, checkResult), E_HAS_DB_ERROR);
    }
    fileResult->Close();
    CHECK_AND_RETURN_RET(SetVideoCountIfNeed(rdbStore, data, values, hiddenState, columns) == E_OK,
        E_HAS_DB_ERROR);

    // album datemodified can be update only when the number of user and source album is updated.
    if (data.shouldUpdateDateModified) {
        values.PutLong(PhotoAlbumColumns::ALBUM_DATE_MODIFIED, MediaFileUtils::UTCTimeMilliSeconds());
    }
    return E_SUCCESS;
}

int32_t MediaLibraryRdbUtils::SetUpdateCoverValues(UpdateAlbumData &data, ValuesBucket &values,
    const bool hiddenState)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "get rdb store failed");
    PhotoAlbumSubType subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    vector<string> columns = {
        PhotoColumn::MEDIA_ID,
        PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
        PhotoColumn::PHOTO_HIDDEN_TIME,
        PhotoColumn::MEDIA_DATE_ADDED,
        PhotoColumn::MEDIA_DATE_TAKEN
    };
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    bool filterVisibility = (subtype == PhotoAlbumSubType::SHARE_GENERIC);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(data, predicates, hiddenState, true, filterVisibility);
    MediaLibraryRdbUtils::DetermineQueryOrder(predicates, data, hiddenState, columns);
    predicates.Limit(1);
    auto fileResult = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET_LOG(fileResult != nullptr, E_HAS_DB_ERROR, "Failed to query fileResult");

    if (subtype != PhotoAlbumSubType::HIGHLIGHT && subtype != PhotoAlbumSubType::HIGHLIGHT_SUGGESTIONS &&
        IsNeedSetCover(data, subtype, hiddenState)) {
        SetCover(fileResult, data, values, hiddenState);
    }
    fileResult->Close();

    // album datemodified can be update only when the number of user and source album is updated.
    if (data.shouldUpdateDateModified) {
        values.PutLong(PhotoAlbumColumns::ALBUM_DATE_MODIFIED, MediaFileUtils::UTCTimeMilliSeconds());
    }
    return E_SUCCESS;
}

static vector<string> QueryAlbumId(const shared_ptr<MediaLibraryRdbStore> rdbStore, const vector<string> &uris,
    PhotoAlbumType photoAlbumType)
{
    vector<string> albumIds;
    string idArgs;
    vector<ValueObject> bindArgs;
    for (size_t i = 0; i < uris.size(); i++) {
        string fileId = GetPhotoId(uris[i]);
        if (fileId.size() > 0) {
            idArgs.append("?,");
            bindArgs.emplace_back(fileId);
        }
        bool cond = ((i == 0 || i % ALBUM_UPDATE_THRESHOLD != 0) && i < uris.size() - 1);
        if (cond) {
            continue;
        }
        if (idArgs.empty()) {
            continue;
        }
        idArgs.pop_back();
        const string sql = ""
            "WITH PhotoAlbumIds AS ( SELECT album_id FROM PhotoAlbum WHERE album_type = " +
            to_string(photoAlbumType) +
            " ) "
            "SELECT DISTINCT "
            "owner_album_id "
            "FROM"
            "  Photos"
            "  INNER JOIN PhotoAlbumIds ON Photos.owner_album_id = PhotoAlbumIds.album_id "
            "WHERE"
            "  file_id IN ( " +
            idArgs + " );";
        auto resultSet = rdbStore->QuerySql(sql, bindArgs);
        CHECK_AND_CONTINUE_ERR_LOG(resultSet != nullptr, "Failed to Query AlbumId");
        while (resultSet->GoToNextRow() == E_OK) {
            albumIds.push_back(to_string(GetIntValFromColumn(resultSet, 0)));
        }
        resultSet->Close();
        idArgs.clear();
        bindArgs.clear();
    }
    return albumIds;
}

static vector<string> QueryAlbumId(const shared_ptr<MediaLibraryRdbStore> rdbStore, const vector<string> &uris)
{
    vector<string> albumIds;
    string idArgs;
    vector<ValueObject> bindArgs;
    for (size_t i = 0; i < uris.size(); i++) {
        string fileId = GetPhotoId(uris[i]);
        if (fileId.size() > 0) {
            idArgs.append("?,");
            bindArgs.emplace_back(fileId);
        }
        bool cond = ((i == 0 || i % ALBUM_UPDATE_THRESHOLD != 0) && i < uris.size() - 1);
        CHECK_AND_CONTINUE(!cond);
        CHECK_AND_CONTINUE(idArgs.size() != 0);

        idArgs.pop_back();
        const string sql = ""
            "SELECT DISTINCT owner_album_id FROM Photos WHERE "
            "file_id IN ( " + idArgs + " ); ";
        auto resultSet = rdbStore->QuerySql(sql, bindArgs);
        CHECK_AND_CONTINUE_ERR_LOG(resultSet != nullptr, "Failed to Query AlbumId");
        while (resultSet->GoToNextRow() == E_OK) {
            albumIds.push_back(to_string(GetIntValFromColumn(resultSet, 0)));
        }
        resultSet->Close();
        idArgs.clear();
        bindArgs.clear();
    }
    return albumIds;
}

static int32_t UpdateUserAlbumIfNeeded(const shared_ptr<MediaLibraryRdbStore> rdbStore, UpdateAlbumData &data,
    const bool hiddenState, AccurateRefresh::AlbumAccurateRefresh &albumRefresh)
{
    AccurateRefresh::AlbumRefreshTimestampRecord refreshRecord(data.albumId, hiddenState);
    MediaLibraryTracer tracer;
    tracer.Start("UpdateUserAlbumIfNeeded");

    ValuesBucket values;
    int err = SetUpdateValues(rdbStore, data, values, hiddenState);
    CHECK_AND_RETURN_RET_LOG(err >= 0, err,
        "Failed to set update values when updating albums, album id: %{public}d, hidden state: %{public}d",
        data.albumId, hiddenState ? 1 : 0);
    if (values.IsEmpty()) {
        refreshRecord.ClearRecord();
        return E_SUCCESS;
    }

    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(data.albumId));
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, to_string(PhotoAlbumSubType::USER_GENERIC));
    int32_t changedRows = 0;
    err = albumRefresh.Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(err == NativeRdb::E_OK, err,
        "Failed to update album count and cover! album id: %{public}d, hidden state: %{public}d",
            data.albumId, hiddenState ? 1 : 0);
    data.hasChanged = true;
    refreshRecord.RefreshAlbumEnd();
    return E_SUCCESS;
}

// The values below are planned writes, not a transaction commit acknowledgement.
static void LogAnalysisFullValues(const UpdateAlbumData &data, const ValuesBucket &values)
{
    ValueObject object;
    int32_t count = data.albumCount;
    string cover = data.albumCoverUri;
    int32_t satisfied = data.isCoverSatisfied;
    const bool countWrite = values.GetObject(PhotoAlbumColumns::ALBUM_COUNT, object);
    if (countWrite) {
        object.GetInt(count);
    }
    const bool coverWrite = values.GetObject(PhotoAlbumColumns::ALBUM_COVER_URI, object);
    if (coverWrite) {
        object.GetString(cover);
    }
    if (values.GetObject(IS_COVER_SATISFIED, object)) {
        object.GetInt(satisfied);
    }
    MEDIA_DEBUG_LOG("AccAnalysisRef full_plan album=%{public}d subtype=%{public}d write=%{public}d "
        "count_write=%{public}d old_count=%{public}d proposed_count=%{public}d cover_write=%{public}d "
        "old_cover_id=%{public}s proposed_cover_id=%{public}s old_satisfied=%{public}d "
        "proposed_satisfied=%{public}d",
        data.albumId, data.albumSubtype, !values.IsEmpty(), countWrite, data.albumCount, count, coverWrite,
        MediaLibraryDataManagerUtils::GetFileIdFromPhotoUri(data.albumCoverUri).c_str(),
        MediaLibraryDataManagerUtils::GetFileIdFromPhotoUri(cover).c_str(),
        static_cast<int32_t>(data.isCoverSatisfied), satisfied);
}

static int32_t UpdatePortraitAlbumIfNeeded(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const UpdateAlbumData &data, std::shared_ptr<TransactionOperations> trans,
    map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> &portraitCacheMap, bool *countChanged = nullptr)
{
    const bool checkResult = countChanged != nullptr;
    MediaLibraryTracer tracer;
    tracer.Start("UpdatePortraitAlbumIfNeeded");
    CHECK_AND_RETURN_RET_LOG(trans != nullptr, E_HAS_DB_ERROR, "transactionOprn is null");
    auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    CHECK_AND_RETURN_RET(subtype == PhotoAlbumSubType::PORTRAIT, E_SUCCESS);

    ValuesBucket values;
    int32_t albumId = data.albumId;
    auto it = portraitCacheMap.find(data.albumId);
    if (it != portraitCacheMap.end()) {
        SetPortraitValuesWithCache(it->second, data, values);
    } else {
        int setRet = SetPortraitUpdateValues(rdbStore, data, values, checkResult);
        if (setRet != E_SUCCESS) {
            MEDIA_ERR_LOG("Failed to set portrait album update values! album id: %{public}d, err: %{public}d", albumId,
                          setRet);
            return setRet;
        }
        UpdatePortraitCache(rdbStore, values, data, portraitCacheMap);
    }
    if (values.IsEmpty()) {
        return E_SUCCESS;
    }

    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(albumId));
    int32_t changedRows = 0;
    int updateRet = trans->Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(updateRet == NativeRdb::E_OK, updateRet,
        "Failed to update album count and cover! album id: %{public}d, err: %{public}d", albumId, updateRet);
    if (checkResult) {
        CHECK_AND_RETURN_RET(changedRows == 1, E_HAS_DB_ERROR);
        ValueObject count;
        *countChanged = values.GetObject(PhotoAlbumColumns::ALBUM_COUNT, count);
    }
    return E_SUCCESS;
}

static int32_t UpdateGroupPhotoAlbumIfNeed(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const UpdateAlbumData &data, std::shared_ptr<TransactionOperations> trans,
    map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> &pgroupPhotoCacheMap, bool *countChanged = nullptr)
{
    const bool checkResult = countChanged != nullptr;
    MediaLibraryTracer tracer;
    tracer.Start("UpdateGroupPhotoAlbumIfNeed");
    CHECK_AND_RETURN_RET_LOG(trans != nullptr, E_HAS_DB_ERROR, "transactionOprn is null");
    auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    CHECK_AND_RETURN_RET(subtype == PhotoAlbumSubType::GROUP_PHOTO ||
        subtype == PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO ||
        subtype == PhotoAlbumSubType::PET_GROUP_PHOTO, E_SUCCESS);
    ValuesBucket values;
    int32_t albumId = data.albumId;
    auto it = pgroupPhotoCacheMap.find(data.albumId);
    int32_t setRet;
    if (it != pgroupPhotoCacheMap.end()) {
        setRet = SetGroupPhotoValuesWithCache(rdbStore, it->second, data, values, checkResult);
    } else {
        setRet = SetPortraitUpdateValues(rdbStore, data, values, checkResult);
        if (setRet == E_SUCCESS) {
            UpdateGroupPhotoCache(rdbStore, values, data, pgroupPhotoCacheMap);
        }
    }
    CHECK_AND_RETURN_RET_LOG(setRet == E_SUCCESS, setRet,
        "Failed to set group Photo album update values! album id: %{public}d, err: %{public}d", albumId, setRet);
    LogAnalysisFullValues(data, values);
    if (values.IsEmpty()) {
        return E_SUCCESS;
    }

    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(albumId));
    int32_t changedRows = 0;
    int updateRet = trans->Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(updateRet == NativeRdb::E_OK, updateRet,
        "Failed to update album count and cover! album id: %{public}d, err: %{public}d", albumId, updateRet);
    if (checkResult) {
        CHECK_AND_RETURN_RET(changedRows == 1, E_HAS_DB_ERROR);
        ValueObject count;
        *countChanged = values.GetObject(PhotoAlbumColumns::ALBUM_COUNT, count);
    }
    return E_SUCCESS;
}

static void UpdatePetCache(const shared_ptr<MediaLibraryRdbStore>& rdbStore, const ValuesBucket &values,
    const UpdateAlbumData &data, map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> &petCacheMap)
{
    auto petData = make_shared<UpdateAlbumDataWithCache>();
    petData->albumCount = data.albumCount;
    petData->albumCoverUri = data.albumCoverUri;
    ValueObject valueObject;
    if (values.GetObject(PhotoAlbumColumns::ALBUM_COUNT, valueObject)) {
        valueObject.GetInt(petData->albumCount);
    }
    if (values.GetObject(PhotoAlbumColumns::ALBUM_COVER_URI, valueObject)) {
        valueObject.GetString(petData->albumCoverUri);
    }
    // 只缓存同 subtype 的兄弟相册，避免和人像组共用 group_tag 时互相污染。
    string albumId = to_string(data.albumId);
    string clause = "group_tag IN (SELECT group_tag FROM AnalysisAlbum WHERE album_id = " + albumId +
        " AND album_subtype = " + to_string(static_cast<int32_t>(PhotoAlbumSubType::PET)) + ")";
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.SetWhereClause(clause);
    auto resultSet = rdbStore->Query(predicates, { PhotoAlbumColumns::ALBUM_ID });
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "Failed to get pet Analysis Album Ids");
    while (resultSet->GoToNextRow() == E_OK) {
        petCacheMap[GetAlbumId(resultSet)] = petData;
    }
    resultSet->Close();
}

static int32_t UpdatePetAlbumIfNeeded(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const UpdateAlbumData &data, std::shared_ptr<TransactionOperations> trans,
    map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> &petCacheMap, bool *countChanged = nullptr)
{
    const bool checkResult = countChanged != nullptr;
    MediaLibraryTracer tracer;
    tracer.Start("UpdatePetAlbumIfNeeded");
    CHECK_AND_RETURN_RET_LOG(trans != nullptr, E_HAS_DB_ERROR, "transactionOprn is null");
    auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    CHECK_AND_RETURN_RET(subtype == PhotoAlbumSubType::PET, E_SUCCESS);

    ValuesBucket values;
    int32_t albumId = data.albumId;
    auto it = petCacheMap.find(albumId);
    if (it != petCacheMap.end()) {
        SetPortraitValuesWithCache(it->second, data, values);
    } else {
        UpdateAlbumData petData = data;
        int setRet = SetPetUpdateValues(rdbStore, petData, values, false, checkResult);
        if (setRet != E_SUCCESS) {
            MEDIA_ERR_LOG("Failed to set pet album update values! album id: %{public}d, err: %{public}d",
                albumId, setRet);
            return setRet;
        }
        UpdatePetCache(rdbStore, values, petData, petCacheMap);
    }
    if (values.IsEmpty()) {
        return E_SUCCESS;
    }

    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(albumId));
    int32_t changedRows = 0;
    int updateRet = trans->Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(updateRet == NativeRdb::E_OK, updateRet,
        "Failed to update album count and cover! album id: %{public}d, err: %{public}d", albumId, updateRet);
    if (checkResult) {
        CHECK_AND_RETURN_RET(changedRows == 1, E_HAS_DB_ERROR);
        ValueObject count;
        *countChanged = values.GetObject(PhotoAlbumColumns::ALBUM_COUNT, count);
    }
    return E_SUCCESS;
}

static int32_t UpdateAnalysisAlbumIfNeeded(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    UpdateAlbumData &data, const bool hiddenState, std::shared_ptr<TransactionOperations> trans = nullptr,
    bool *countChanged = nullptr)
{
    const bool checkResult = countChanged != nullptr;
    MediaLibraryTracer tracer;
    tracer.Start("UpdateAnalysisAlbumIfNeeded");
    ValuesBucket values;
    int err = SetUpdateValues(rdbStore, data, values, hiddenState, checkResult);
    CHECK_AND_RETURN_RET_LOG(err >= 0, err,
        "Failed to set update values when updating albums, album id: %{public}d, hidden state: %{public}d",
        data.albumId, hiddenState ? 1 : 0);
    if (values.IsEmpty()) {
        return E_SUCCESS;
    }

    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(data.albumId));
    int32_t changedRows = 0;
    if (trans == nullptr) {
        err = rdbStore->Update(changedRows, values, predicates);
    } else {
        err = trans->Update(changedRows, values, predicates);
    }

    CHECK_AND_RETURN_RET_LOG(err == NativeRdb::E_OK, err,
        "Failed to update album count and cover! album id: %{public}d, hidden state: %{public}d",
        data.albumId, hiddenState ? 1 : 0);
    data.hasChanged = true;
    if (checkResult) {
        CHECK_AND_RETURN_RET(changedRows == 1, E_HAS_DB_ERROR);
        ValueObject count;
        *countChanged = values.GetObject(PhotoAlbumColumns::ALBUM_COUNT, count);
    }
    return E_SUCCESS;
}

static int32_t UpdateCommonAlbumIfNeeded(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    UpdateAlbumData &data, const bool hiddenState, AccurateRefresh::AlbumAccurateRefresh &albumRefresh)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateCommonAlbumIfNeeded");
    AccurateRefresh::AlbumRefreshTimestampRecord refreshRecord(data.albumId, hiddenState);
    ValuesBucket values;
    int err = SetUpdateValues(rdbStore, data, values, hiddenState);
    CHECK_AND_RETURN_RET_LOG(err >= 0, err,
        "Failed to set update values when updating albums, album id: %{public}d, hidden state: %{public}d",
        data.albumId, hiddenState ? 1 : 0);
    LogAnalysisFullValues(data, values);
    if (values.IsEmpty()) {
        refreshRecord.ClearRecord();
        return E_SUCCESS;
    }

    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(data.albumId));
    predicates.In(PhotoAlbumColumns::ALBUM_SUBTYPE, PhotoAlbum::GetUserAndSourceAlbumSubtypes());
    int32_t changedRows = 0;
    err = albumRefresh.Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(err == NativeRdb::E_OK, err,
        "Failed to update album count and cover! album id: %{public}d, hidden state: %{public}d",
            data.albumId, hiddenState ? 1 : 0);
    data.hasChanged = true;
    refreshRecord.RefreshAlbumEnd();
    return E_SUCCESS;
}

static int32_t UpdateSourceAlbumIfNeeded(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    UpdateAlbumData &data, const bool hiddenState, AccurateRefresh::AlbumAccurateRefresh &albumRefresh)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSourceAlbumIfNeeded");
    AccurateRefresh::AlbumRefreshTimestampRecord refreshRecord(data.albumId, hiddenState);
    ValuesBucket values;
    int err = SetUpdateValues(rdbStore, data, values, hiddenState);
    CHECK_AND_RETURN_RET_LOG(err >= 0, err,
        "Failed to set update values when updating albums, album id: %{public}d, hidden state: %{public}d",
        data.albumId, hiddenState ? 1 : 0);
    if (values.IsEmpty()) {
        refreshRecord.ClearRecord();
        return E_SUCCESS;
    }

    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(data.albumId));
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_TYPE, std::to_string(PhotoAlbumType::SOURCE));
    int32_t changedRows = 0;
    err = albumRefresh.Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(err == NativeRdb::E_OK, err,
        "Failed to update album count and cover! album id: %{public}d, hidden state: %{public}d",
            data.albumId, hiddenState ? 1 : 0);
    data.hasChanged = true;
    refreshRecord.RefreshAlbumEnd();
    return E_SUCCESS;
}

static int32_t UpdateSysAlbumIfNeeded(const std::shared_ptr<MediaLibraryRdbStore> rdbStore, UpdateAlbumData &data,
    const bool hiddenState, AccurateRefresh::AlbumAccurateRefresh &albumRefresh)
{
    AccurateRefresh::AlbumRefreshTimestampRecord refreshRecord(data.albumId, hiddenState);
    auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSysAlbum: " + to_string(subtype));
    ValuesBucket values;
    int err = SetUpdateValues(rdbStore, data, values, hiddenState);
    CHECK_AND_RETURN_RET_LOG(err >= 0, err,
        "Failed to set update values when updating albums, album id: %{public}d, hidden state: %{public}d",
        data.albumId, hiddenState ? 1 : 0);
    LogAnalysisFullValues(data, values);
    if (values.IsEmpty()) {
        refreshRecord.RefreshAlbumEnd();
        return E_SUCCESS;
    }

    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, to_string(subtype));
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(data.albumId));
    int32_t changedRows = 0;
    err = albumRefresh.Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(err == NativeRdb::E_OK, err,
        "Failed to update album count and cover! album id: %{public}d, hidden state: %{public}d",
            data.albumId, hiddenState ? 1 : 0);
    data.hasChanged = true;
    refreshRecord.RefreshAlbumEnd();
    return E_SUCCESS;
}

static vector<UpdateAlbumData> GetPhotoAlbumDataInfo(const shared_ptr<ResultSet> albumResult, bool shouldNotify,
    bool shouldUpdateDateModified = false)
{
    vector<UpdateAlbumData> datas;
    while (albumResult->GoToNextRow() == E_OK) {
        UpdateAlbumData data;
        data.albumId = GetAlbumId(albumResult);
        data.albumSubtype = static_cast<PhotoAlbumSubType>(GetAlbumSubType(albumResult));
        data.albumCoverUri = GetAlbumCover(albumResult, PhotoAlbumColumns::ALBUM_COVER_URI);
        data.albumCount = GetAlbumCount(albumResult, PhotoAlbumColumns::ALBUM_COUNT);
        data.albumImageCount = GetAlbumCount(albumResult, PhotoAlbumColumns::ALBUM_IMAGE_COUNT);
        data.albumVideoCount = GetAlbumCount(albumResult, PhotoAlbumColumns::ALBUM_VIDEO_COUNT);
        data.coverDateTime = GetCoverDateTime(albumResult);
        data.coverOrderKey = GetStringVal(PhotoAlbumColumns::COVER_ORDER_KEY, albumResult);
        data.coverOrderSubKey = GetStringVal(PhotoAlbumColumns::COVER_ORDER_SUBKEY, albumResult);
        data.coverOrderType = GetIntValFromColumn(albumResult, PhotoAlbumColumns::COVER_ORDER_TYPE);
        data.coverUriSource = GetIntValFromColumn(albumResult, PhotoAlbumColumns::COVER_URI_SOURCE);
        data.shouldNotify = shouldNotify;
        data.shouldUpdateDateModified = shouldUpdateDateModified;
        datas.push_back(data);
    }

    return datas;
}

static vector<UpdateAlbumData> GetPhotoAlbumHiddenDataInfo(const shared_ptr<ResultSet> albumResult)
{
    vector<UpdateAlbumData> datas;
    while (albumResult->GoToNextRow() == E_OK) {
        UpdateAlbumData data;
        data.albumId = GetAlbumId(albumResult);
        data.albumSubtype = static_cast<PhotoAlbumSubType>(GetAlbumSubType(albumResult));
        data.hiddenCount = GetAlbumCount(albumResult, PhotoAlbumColumns::HIDDEN_COUNT);
        data.hiddenCover = GetAlbumCover(albumResult, PhotoAlbumColumns::HIDDEN_COVER);
        data.hiddenCoverDateTime = GetHiddenCoverDateTime(albumResult);
        data.hiddenCoverOrderKey = GetStringVal(PhotoAlbumColumns::HIDDEN_COVER_ORDER_KEY, albumResult);
        data.hiddenCoverOrderSubKey = GetStringVal(PhotoAlbumColumns::HIDDEN_COVER_ORDER_SUBKEY, albumResult);
        data.hiddenCoverOrderType = GetIntValFromColumn(albumResult, PhotoAlbumColumns::HIDDEN_COVER_ORDER_TYPE);
        datas.push_back(data);
    }
    return datas;
}

void MediaLibraryRdbUtils::UpdateUserAlbumHiddenState(
    const shared_ptr<MediaLibraryRdbStore> rdbStore, const vector<string> &userAlbumIds)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateUserAlbumHiddenState");
    auto albumResult = GetUserAlbum(rdbStore, userAlbumIds, PHOTO_ALBUM_HIDDEN_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumHiddenDataInfo(albumResult);
    albumResult->Close();

    ForEachRow(rdbStore, datas, true, UpdateUserAlbumIfNeeded);
}

static bool CopyAssetIfNeed(int32_t fileId, int32_t albumId,
    const shared_ptr<MediaLibraryRdbStore> rdbStore, vector<int32_t> &updateIds, bool &hidden)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::MEDIA_ID, fileId);
    vector<string> columns;
    shared_ptr<NativeRdb::ResultSet> resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET(resultSet != nullptr, false);
    bool needCopy = true;
    int64_t newAssetId = -1;
    if (resultSet->GoToFirstRow() == NativeRdb::E_OK) {
        hidden = static_cast<bool>(GetIntValFromColumn(resultSet, MediaColumn::MEDIA_HIDDEN));
        auto albumIdQuery = GetIntValFromColumn(resultSet, PhotoColumn::PHOTO_OWNER_ALBUM_ID);
        if (albumIdQuery == albumId) {
            needCopy = false;
            updateIds.push_back(fileId);
        } else {
            needCopy = true;
            MEDIA_DEBUG_LOG("add assets: need copy assets id is: %{public}s", to_string(fileId).c_str());
            MediaLibraryAlbumFusionUtils::HandleSingleFileCopy(rdbStore, fileId, albumId, newAssetId);
            updateIds.push_back(newAssetId);
        }
    }
    resultSet->Close();
    return needCopy;
}

void MediaLibraryRdbUtils::UpdateUserAlbumByUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &uris, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateUserAlbumByUri");

    if (uris.size() == 0) {
        UpdateUserAlbumInternal(rdbStore);
        UpdateUserAlbumHiddenState(rdbStore);
    }

    vector<string> albumIds = QueryAlbumId(rdbStore, uris, PhotoAlbumType::USER);
    if (albumIds.size() > 0) {
        UpdateUserAlbumInternal(rdbStore, albumIds, shouldNotify, shouldUpdateDateModified);
        UpdateUserAlbumHiddenState(rdbStore, albumIds);
    }
}

void MediaLibraryRdbUtils::UpdateUserAlbumInternal(shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &userAlbumIds, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateUserAlbumInternal");

    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get rdbstore, try again!");
        rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr,
            "Fatal error! Failed to get rdbstore, new cloud data is not processed!!");
    }

    auto albumResult = GetUserAlbum(rdbStore, userAlbumIds, PHOTO_ALBUM_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumDataInfo(albumResult, shouldNotify, shouldUpdateDateModified);
    albumResult->Close();
    ForEachRow(rdbStore, datas, false, UpdateUserAlbumIfNeeded);
}

static int32_t GetIntFromResultSet(shared_ptr<ResultSet> resultSet, const string &column, int &value)
{
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_HAS_DB_ERROR);
    int index = -1;
    resultSet->GetColumnIndex(column, index);
    CHECK_AND_RETURN_RET(index != -1, E_HAS_DB_ERROR);
    CHECK_AND_RETURN_RET(resultSet->GetInt(index, value) == NativeRdb::E_OK, E_HAS_DB_ERROR);
    return E_OK;
}

static int32_t GetStringFromResultSet(shared_ptr<ResultSet> resultSet, const string &column, string &value)
{
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_HAS_DB_ERROR);
    int index = -1;
    resultSet->GetColumnIndex(column, index);
    CHECK_AND_RETURN_RET(index != -1, E_HAS_DB_ERROR);
    CHECK_AND_RETURN_RET(resultSet->GetString(index, value) == NativeRdb::E_OK, E_HAS_DB_ERROR);
    return E_OK;
}

int32_t MediaLibraryRdbUtils::UpdateTrashedAssetOnAlbum(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    RdbPredicates &predicates)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateTrashedAssetOnAlbum");
    vector<string> newWhereIdArgs;
    for (auto albumId: predicates.GetWhereArgs()) {
        MEDIA_INFO_LOG("Start trashed album, album id is: %{public}s", albumId.c_str());
        const std::string QUERY_FILE_ASSET_INFO = "SELECT file_id, data, display_name FROM"
            " Photos WHERE owner_album_id = ?"
            " AND clean_flag = 0 AND hidden = 0 AND sync_status = 0 AND date_trashed = 0";
        vector<ValueObject> bindArgs = { ValueObject(albumId) };
        shared_ptr<NativeRdb::ResultSet> resultSet = rdbStore->QuerySql(QUERY_FILE_ASSET_INFO, bindArgs);
        vector<string> fileAssetsIds, fileAssetsUri;
        while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
            int32_t fileId = -1;
            string assetData, displayName;
            GetIntFromResultSet(resultSet, MediaColumn::MEDIA_ID, fileId);
            GetStringFromResultSet(resultSet, MediaColumn::MEDIA_FILE_PATH, assetData);
            GetStringFromResultSet(resultSet, MediaColumn::MEDIA_NAME, displayName);
            fileAssetsIds.push_back(to_string(fileId));
            string extraUri = MediaFileUtils::GetExtraUri(displayName, assetData);
            string uri = MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX,
                to_string(fileId), extraUri);
            fileAssetsUri.push_back(uri);
        }

        newWhereIdArgs.push_back(albumId);
        CHECK_AND_CONTINUE(!fileAssetsUri.empty());

        MediaLibraryPhotoOperations::UpdateSourcePath(fileAssetsIds);
        RdbPredicates predicatesPhotos(PhotoColumn::PHOTOS_TABLE);
        predicatesPhotos.And()->In(MediaColumn::MEDIA_ID, fileAssetsIds);
        ValuesBucket values;
        values.Put(MediaColumn::MEDIA_DATE_TRASHED, MediaFileUtils::UTCTimeMilliSeconds());
        AccurateRefresh::AssetAccurateRefresh assetRefresh(AccurateRefresh::UPDATE_TRASHED_ASSETONALBUM_BUSSINESS_NAME);
        int32_t changedRows = assetRefresh.UpdateWithDateTime(values, predicatesPhotos);
        CHECK_AND_CONTINUE_ERR_LOG(changedRows >= 0,
            "Update failed on trashed, album id is: %{public}s", albumId.c_str());
        assetRefresh.RefreshAlbum();
#ifdef MEDIALIBRARY_LAKE_SUPPORT
        int32_t ret = LakeFileOperations::MoveAssetsFromLake(assetRefresh, fileAssetsIds);
        CHECK_AND_PRINT_LOG(ret >= 0, "trash inner anco file error");
        ret = FileManagerAssetOperations::MoveAssetsFromFileManager(assetRefresh, fileAssetsIds, true);
        CHECK_AND_PRINT_LOG(ret == E_OK, "trash file manager asset error");
#endif
        MediaAnalysisHelper::StartMediaAnalysisServiceAsync(
            static_cast<int32_t>(MediaAnalysisProxy::ActivateServiceType::START_UPDATE_INDEX), fileAssetsUri);
        MediaLibraryPhotoOperations::TrashPhotosSendNotify(fileAssetsUri);
        assetRefresh.Notify();
    }
    predicates.SetWhereArgs(newWhereIdArgs);
    return newWhereIdArgs.size();
}

int32_t MediaLibraryRdbUtils::UpdateHighlightPlayInfo(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const string &albumId)
{
    MEDIA_INFO_LOG("Start update highlight play info");
    std::string UPDATE_HIGHLIGHT_PLAY_INFO = "UPDATE tab_highlight_play_info SET status = 1 "
        "WHERE album_id = (SELECT id FROM tab_highlight_album WHERE album_id = ? LIMIT 1)";

    vector<ValueObject> bindArgs = { ValueObject(albumId) };
    int32_t ret = rdbStore->ExecuteSql(UPDATE_HIGHLIGHT_PLAY_INFO, bindArgs);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, ret, "Failed to execute sql:%{public}s",
        UPDATE_HIGHLIGHT_PLAY_INFO.c_str());
    return ret;
}

int32_t MediaLibraryRdbUtils::UpdateOwnerAlbumId(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<DataShare::DataShareValuesBucket> &values, vector<int32_t> &updateIds, bool &hidden)
{
    vector<string> whereIdArgs;
    int32_t updateRows = 0;
    bool isValid = false;
    int32_t albumId = values[0].Get(PhotoColumn::PHOTO_OWNER_ALBUM_ID, isValid);
    for (const auto &value : values) {
        bool isValidNew = false;
        std::string assetUri = value.Get(MediaColumn::MEDIA_ID, isValidNew);
        CHECK_AND_CONTINUE(MediaStringUtils::StartsWith(assetUri, PhotoColumn::PHOTO_URI_PREFIX));
        if (!MediaLibraryDataManagerUtils::IsNumber(MediaFileUri::GetPhotoId(assetUri))) {
            MEDIA_INFO_LOG("invalid photo id: %{public}s", MediaFileUri::GetPhotoId(assetUri).c_str());
            continue;
        }
        auto photoId = std::stoi(MediaFileUri::GetPhotoId(assetUri));
        if (CopyAssetIfNeed(photoId, albumId, rdbStore, updateIds, hidden)) {
            updateRows++;
            continue;
        }
        whereIdArgs.push_back(MediaFileUri::GetPhotoId(assetUri));
    }
    CHECK_AND_RETURN_RET_INFO_LOG(!whereIdArgs.empty(), updateRows,
        "add assets: no need copy assets is 0 for update owner album id");

    RdbPredicates updatePredicates(PhotoColumn::PHOTOS_TABLE);
    updatePredicates.In(MediaColumn::MEDIA_ID, whereIdArgs);
    ValuesBucket updateValues;
    updateValues.PutString(PhotoColumn::PHOTO_OWNER_ALBUM_ID, to_string(albumId));
    int32_t changedRowsNoNeedCopy = 0;
    int err = rdbStore->Update(changedRowsNoNeedCopy, updateValues, updatePredicates);
    CHECK_AND_PRINT_LOG(err == NativeRdb::E_OK, "Failed to update owner album id");
    return updateRows + changedRowsNoNeedCopy;
}

static int32_t QueryShootingModeAlbumId(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const vector<string>& assetIds, set<string>& albumIds)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.In(MediaColumn::MEDIA_ID, assetIds);
    const vector<string> columns = {PhotoColumn::PHOTO_SUBTYPE, MediaColumn::MEDIA_MIME_TYPE,
        PhotoColumn::PHOTO_SHOOTING_MODE, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::PHOTO_FRONT_CAMERA};
    auto resultSet = rdbStore->QueryByStep(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_FAIL, "result set is nullptr");
    while (resultSet->GoToNextRow() == E_OK) {
        int32_t subtype = GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet);
        string mimeType = GetStringVal(MediaColumn::MEDIA_MIME_TYPE, resultSet);
        string shootingMode = GetStringVal(PhotoColumn::PHOTO_SHOOTING_MODE, resultSet);
        int32_t effectMode = GetInt32Val(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, resultSet);
        string frontCamera = GetStringVal(PhotoColumn::PHOTO_FRONT_CAMERA, resultSet);

        vector<ShootingModeAlbumType> albumTypes = ShootingModeAlbum::GetShootingModeAlbumOfAsset(
            subtype, mimeType, effectMode, frontCamera, shootingMode);

        for (const auto &type : albumTypes) {
            int32_t albumId;
            if (MediaLibraryRdbUtils::QueryShootingModeAlbumIdByType(type, albumId)) {
                albumIds.insert(to_string(albumId));
            }
        }
    }
    resultSet->Close();
    return E_OK;
}

int32_t MediaLibraryRdbUtils::QueryAnalysisAlbumIdOfAssets(const vector<string>& assetIds, set<string>& albumIds)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_FAIL, "Failed to get rdbStore.");
    RdbPredicates predicates(ANALYSIS_PHOTO_MAP_TABLE);
    predicates.In(PhotoMap::ASSET_ID, assetIds);
    const vector<string> columns = {
        "Distinct " + PhotoMap::ALBUM_ID
    };
    auto resultSet = rdbStore->QueryByStep(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_FAIL, "Failed to Query Analysis Photo Map");
    while (resultSet->GoToNextRow() == E_OK) {
        albumIds.insert(to_string(GetIntValFromColumn(resultSet, 0)));
    }
    resultSet->Close();

    CHECK_AND_RETURN_RET_LOG(QueryShootingModeAlbumId(rdbStore, assetIds, albumIds) == E_OK, E_FAIL,
        "Failed to query shooting mode album id");
    return E_OK;
}

int32_t MediaLibraryRdbUtils::QueryAnalysisAlbumMapByAssets(const vector<std::string>& assetIds,
    unordered_map<int32_t, unordered_set<int32_t>>& fileToAlbums, unordered_set<int32_t>& allAlbumIds)
{
    // Step 1. 获取数据库连接
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_FAIL, "Failed to get rdbStore.");

    // Step 2. 构造查询条件
    RdbPredicates predicates(ANALYSIS_PHOTO_MAP_TABLE);
    predicates.In(PhotoMap::ASSET_ID, assetIds);
    const std::vector<std::string> columns = {
        PhotoMap::ASSET_ID, PhotoMap::ALBUM_ID
    };

    // Step 3. 执行查询
    auto resultSet = rdbStore->QueryByStep(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_WARN_LOG("Failed to query analysis photo map table.");
        return E_FAIL;
    }

    // Step 4. 遍历结果
    while (resultSet->GoToNextRow() == E_OK) {
        int32_t fileId = GetIntValFromColumn(resultSet, PhotoMap::ASSET_ID);
        int32_t albumId = GetIntValFromColumn(resultSet, PhotoMap::ALBUM_ID);
        if (fileId == INVALID_INT32_VALUE || albumId == INVALID_INT32_VALUE) {
            MEDIA_WARN_LOG("Invalid record, fileId=%{public}d, albumId=%{public}d", fileId, albumId);
            continue;
        }
        CHECK_AND_CONTINUE_ERR_LOG(albumId > 0, "Invalid albumId");
        auto &albumSet = fileToAlbums.try_emplace(fileId, std::unordered_set<int32_t>{}).first->second;
        albumSet.insert(albumId);
        allAlbumIds.insert(albumId);
    }
    resultSet->Close();

    MEDIA_INFO_LOG("QueryAnalysisAlbumMapByAssets done. total files: %{public}zu, total albums: %{public}zu",
        fileToAlbums.size(), allAlbumIds.size());
    return E_OK;
}

static std::string JoinIds(const std::vector<int32_t> &ids)
{
    std::ostringstream ss;
    for (size_t i = 0; i < ids.size(); i++) {
        ss << to_string(ids[i]);
        if (i + 1 < ids.size()) {
            ss << ",";
        }
    }
    return ss.str();
}

static std::string BuildPortraitAwareWhereClause(const std::string &idList)
{
    const std::string portraitSubType =
        std::to_string(static_cast<int32_t>(PhotoAlbumSubType::PORTRAIT));

    std::ostringstream ss;
    // 非人像：只查自身
    ss << '('
       << ALBUM_SUBTYPE << " != " << portraitSubType
       << " AND " << ALBUM_ID << " IN (" << idList << "))";

    // 人像：查 group_tag siblings
    ss << " OR ("
       << ALBUM_SUBTYPE << " = " << portraitSubType
       << " AND " << GROUP_TAG << " IS NOT NULL"
       << " AND " << GROUP_TAG << " IN (SELECT " << GROUP_TAG
       << " FROM " << ANALYSIS_ALBUM_TABLE
       << " WHERE " << ALBUM_ID << " IN (" << idList << ")"
       << " AND " << ALBUM_SUBTYPE << " = " << portraitSubType
       << "))";

    return ss.str();
}

static std::string BuildPetGroupWhereClause(const std::string &idList)
{
    const std::string petSubType = std::to_string(static_cast<int32_t>(PhotoAlbumSubType::PET));
    // PET 组扩展独立于人像：同 subtype + 非空 group_tag 才算一组。
    return "(" + ALBUM_SUBTYPE + " = " + petSubType + " AND " + GROUP_TAG + " IS NOT NULL AND " +
        GROUP_TAG + " != '' AND " + GROUP_TAG + " IN (SELECT " + GROUP_TAG + " FROM " +
        ANALYSIS_ALBUM_TABLE + " WHERE " + ALBUM_ID + " IN (" + idList + ") AND " + ALBUM_SUBTYPE +
        " = " + petSubType + " AND " + GROUP_TAG + " != ''))";
}

static void ParseAnalysisAlbumRowsForAccurateRefresh(
    const std::shared_ptr<NativeRdb::ResultSet>& resultSet,
    std::vector<UpdateAlbumData>& albumDatas,
    std::unordered_map<std::string, std::vector<int32_t>>& portraitGroupMap,
    std::unordered_map<std::string, std::vector<int32_t>>& petGroupMap)
{
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        UpdateAlbumData data;
        data.albumId = GetAlbumId(resultSet);
        data.albumSubtype = GetAlbumSubType(resultSet);
        data.albumCoverUri = GetAlbumCover(resultSet, PhotoAlbumColumns::ALBUM_COVER_URI);
        data.albumCount = GetAlbumCount(resultSet, PhotoAlbumColumns::ALBUM_COUNT);
        data.isCoverSatisfied = GetIsCoverSatisfied(resultSet);
        data.albumName = GetStringVal(PhotoAlbumColumns::ALBUM_NAME, resultSet);
        data.groupTag = GetStringVal(GROUP_TAG, resultSet);
        albumDatas.push_back(data);

        if (data.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::PORTRAIT)) {
            portraitGroupMap[data.groupTag].push_back(data.albumId);
        } else if (data.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::PET) &&
            !data.groupTag.empty()) {
            petGroupMap[to_string(static_cast<int32_t>(PhotoAlbumSubType::PET)) + ":" +
                data.groupTag].push_back(data.albumId);
        }
    }
}

int32_t MediaLibraryRdbUtils::QueryAnalysisAlbumsForAccurateRefresh(
    const std::vector<int32_t> &affectedAlbumIds,
    std::vector<UpdateAlbumData> &albumDatas,
    std::unordered_map<std::string, std::vector<int32_t>> &portraitGroupMap,
    std::unordered_map<std::string, std::vector<int32_t>> &petGroupMap)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_FAIL, "no rdbStore");
    CHECK_AND_RETURN_RET_INFO_LOG(!affectedAlbumIds.empty(), E_OK, "No affected album exists");

    // 1. 构造相册id列表
    const std::string idList = JoinIds(affectedAlbumIds);

    // 2. 构造whereClause: 人像按 HEAD 语义扩展 group_tag, PET 走独立的同 subtype 组扩展
    const std::string whereClause =
        BuildPortraitAwareWhereClause(idList) + " OR " + BuildPetGroupWhereClause(idList);

    // 3. 查询
    NativeRdb::RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.SetWhereClause(whereClause);
    std::vector<std::string> columns = {
        PhotoAlbumColumns::ALBUM_ID,
        PhotoAlbumColumns::ALBUM_SUBTYPE,
        PhotoAlbumColumns::ALBUM_COVER_URI,
        PhotoAlbumColumns::ALBUM_COUNT,
        PhotoAlbumColumns::ALBUM_NAME,
        IS_COVER_SATISFIED,
        GROUP_TAG
    };

    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Query failed");

    // 4. 解析结果
    ParseAnalysisAlbumRowsForAccurateRefresh(resultSet, albumDatas, portraitGroupMap, petGroupMap);

    resultSet->Close();
    return E_OK;
}

void MediaLibraryRdbUtils::UpdateAnalysisAlbumByUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &uris)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateAnalysisAlbumByUri");

    if (uris.size() == 0) {
        UpdateAnalysisAlbumInternal(rdbStore);
        return;
    }
    set<string> albumIds;
    vector<string> idArgs;
    for (size_t i = 0; i < uris.size(); i++) {
        string fileId = GetPhotoId(uris[i]);
        if (fileId.size() > 0) {
            idArgs.push_back(fileId);
        }
        if (idArgs.size() == ALBUM_UPDATE_THRESHOLD || i == uris.size() - 1) {
            CHECK_AND_RETURN_LOG(QueryAnalysisAlbumIdOfAssets(idArgs, albumIds) == E_OK,
                "Failed to query analysis album id");
            idArgs.clear();
        }
    }
    vector<string> albumIdVector(albumIds.begin(), albumIds.end());
    if (albumIdVector.size() > 0) {
        UpdateAnalysisAlbumInternal(rdbStore, albumIdVector);
    }
}

static int32_t QueryAlbumIdsForSubtype(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    vector<string> &albumIds, PhotoAlbumSubType subtype, bool checkResult)
{
    std::stringstream labelIds;
    std::unordered_set<std::string> resultAlbumIds;
    for (size_t i = 0; i < albumIds.size(); ++i) {
        labelIds << albumIds[i];
        if (i != albumIds.size() - 1) {
            labelIds << ",";
        }
        resultAlbumIds.insert(albumIds[i]);
    }

    const string subtypeStr = to_string(static_cast<int32_t>(subtype));
    string clause = GROUP_TAG + " IN(SELECT " + GROUP_TAG + " FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE " + ALBUM_ID + " IN (" + labelIds.str() + ") AND " + ALBUM_SUBTYPE + " = " + subtypeStr;
    if (subtype == PhotoAlbumSubType::PET) {
        // 空 group_tag 的宠物相册不参与组扩展，由定向成员回退兜底。
        clause += " AND " + GROUP_TAG + " != ''";
    }
    clause += ")";
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    if (subtype == PhotoAlbumSubType::PET) {
        clause += " AND " + ALBUM_SUBTYPE + " = ?";
        predicates.SetWhereArgs({ subtypeStr });
    }
    predicates.SetWhereClause(clause);
    vector<string> columns = {
        ALBUM_ID,
    };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_HAS_DB_ERROR);
    vector<string> expanded;
    const bool complete = ResultSetUtils::ReadRows(resultSet, [&](const auto &row) {
        int32_t id = 0;
        CHECK_AND_RETURN_RET(!checkResult ||
            (ResultSetUtils::TryGetValue(PhotoAlbumColumns::ALBUM_ID, row, id) && id > 0), false);
        string albumId = to_string(checkResult ? id : GetIntValFromColumn(row, ALBUM_ID));
        if (resultAlbumIds.insert(albumId).second) {
            expanded.push_back(albumId);
        }
        return true;
    }, checkResult);
    CHECK_AND_RETURN_RET(complete, E_HAS_DB_ERROR);
    albumIds.insert(albumIds.end(), expanded.begin(), expanded.end());
    return E_OK;
}

static int32_t QueryAlbumIdsForPortrait(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    vector<string> &portraitAlbumIds, bool checkResult)
{
    // 人像保持 HEAD 的专用 SQL 语义, 不追加任何 subtype 限制。
    return QueryAlbumIdsForSubtype(rdbStore, portraitAlbumIds, PhotoAlbumSubType::PORTRAIT, checkResult);
}

static int32_t QueryAlbumIdsForPet(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    vector<string> &petAlbumIds, bool checkResult)
{
    return QueryAlbumIdsForSubtype(rdbStore, petAlbumIds, PhotoAlbumSubType::PET, checkResult);
}

int32_t MediaLibraryRdbUtils::GetAlbumIdsForPortrait(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    vector<string> &portraitAlbumIds)
{
    return QueryAlbumIdsForPortrait(rdbStore, portraitAlbumIds, false);
}

int32_t MediaLibraryRdbUtils::GetAlbumIdsForPet(const shared_ptr<MediaLibraryRdbStore> &rdbStore,
    vector<string> &petAlbumIds)
{
    return QueryAlbumIdsForPet(rdbStore, petAlbumIds, false);
}

int32_t MediaLibraryRdbUtils::GetAlbumSubtypeArgument(const RdbPredicates &predicates)
{
    string whereClause = predicates.GetWhereClause();
    vector<string> whereArgs = predicates.GetWhereArgs();
    size_t subtypePos = whereClause.find(PhotoAlbumColumns::ALBUM_SUBTYPE + " = ?");
    if (subtypePos == string::npos) {
        return E_ERR;
    }
    size_t argsIndex = 0;
    for (size_t i = 0; i < subtypePos; i++) {
        if (whereClause[i] == '?') {
            argsIndex++;
        }
    }
    // argIndex 是当前 '?' 在 whereClause 中的下标.
        // 当 whereArgs 为空时 size() - 1 会无符号下溢为最大值, 导致越界; 改用>= size() 规避
    CHECK_AND_RETURN_RET(argsIndex < whereArgs.size(), E_ERR);
    const string &subtype = whereArgs[argsIndex];
    bool cond = subtype.empty() || !MediaLibraryDataManagerUtils::IsNumber(subtype);
    CHECK_AND_RETURN_RET(!cond, E_ERR);
    return std::stoi(subtype);
}

static bool GetUpdateAlbumDataInfo(shared_ptr<ResultSet> albumRows, std::vector<UpdateAlbumData> &datas,
    bool checkResult)
{
    return ResultSetUtils::ReadRows(albumRows, [&](const auto &albumResult) {
        UpdateAlbumData data;
        if (!checkResult) {
            data.albumId = GetAlbumId(albumResult);
            data.albumSubtype = static_cast<PhotoAlbumSubType>(GetAlbumSubType(albumResult));
            data.albumCoverUri = GetAlbumCover(albumResult, PhotoAlbumColumns::ALBUM_COVER_URI);
            data.albumCount = GetAlbumCount(albumResult, PhotoAlbumColumns::ALBUM_COUNT);
            data.isCoverSatisfied = GetIsCoverSatisfied(albumResult);
            data.albumName = GetStringVal(PhotoAlbumColumns::ALBUM_NAME, albumResult);
            datas.push_back(data);
            return true;
        }
        int32_t subtype = 0;
        int32_t satisfied = 0;
        CHECK_AND_RETURN_RET(ResultSetUtils::TryGetValue(PhotoAlbumColumns::ALBUM_ID, albumResult, data.albumId) &&
            data.albumId > 0 &&
            ResultSetUtils::TryGetValue(PhotoAlbumColumns::ALBUM_SUBTYPE, albumResult, subtype) &&
            ResultSetUtils::TryGetValue(PhotoAlbumColumns::ALBUM_COVER_URI, albumResult, data.albumCoverUri) &&
            ResultSetUtils::TryGetValue(PhotoAlbumColumns::ALBUM_COUNT, albumResult, data.albumCount) &&
            ResultSetUtils::TryGetValue(IS_COVER_SATISFIED, albumResult, satisfied) && satisfied >= 0 &&
            satisfied <= UINT8_MAX &&
            ResultSetUtils::TryGetValue(PhotoAlbumColumns::ALBUM_NAME, albumResult, data.albumName), false);
        data.albumSubtype = static_cast<PhotoAlbumSubType>(subtype);
        data.isCoverSatisfied = static_cast<uint8_t>(satisfied);
        datas.push_back(data);
        return true;
    }, checkResult);
}

void PrintHighlightAlbumInfo(const PhotoAlbumSubType &subtype, const int32_t &albumId)
{
    if (subtype == PhotoAlbumSubType::HIGHLIGHT) {
        MEDIA_INFO_LOG("The highlight album that needs to be updated is %{publlic}d", albumId);
    }
}

static int32_t QueryAnalysisAlbumUpdateData(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const vector<string> &albumIds, bool checkResult, vector<UpdateAlbumData> &datas)
{
    const vector<string> columns = {
        PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_SUBTYPE,
        PhotoAlbumColumns::ALBUM_COVER_URI, PhotoAlbumColumns::ALBUM_COUNT,
        IS_COVER_SATISFIED, PhotoAlbumColumns::ALBUM_NAME };
    vector<string> expandedIds = albumIds;
    if (!expandedIds.empty()) {
        int32_t ret = QueryAlbumIdsForPortrait(rdbStore, expandedIds, checkResult);
        CHECK_AND_RETURN_RET(!checkResult || ret == E_OK, E_HAS_DB_ERROR);
        ret = QueryAlbumIdsForPet(rdbStore, expandedIds, checkResult);
        CHECK_AND_RETURN_RET(!checkResult || ret == E_OK, E_HAS_DB_ERROR);
    }
    constexpr size_t RESULT_QUERY_BATCH_SIZE = 400;
    // An empty ID list still queries the default album range once.
    const size_t querySize = std::max<size_t>(expandedIds.size(), 1);
    const size_t batchSize = checkResult ? RESULT_QUERY_BATCH_SIZE : querySize;
    for (size_t offset = 0; offset < querySize; offset += batchSize) {
        const size_t end = std::min(offset + batchSize, expandedIds.size());
        const vector<string> batch(expandedIds.begin() + offset, expandedIds.begin() + end);
        auto albumResult = GetAnalysisAlbum(rdbStore, batch, columns);
        CHECK_AND_RETURN_RET_LOG(albumResult != nullptr, E_HAS_DB_ERROR, "Failed to get Analysis Album");
        CHECK_AND_RETURN_RET_LOG(GetUpdateAlbumDataInfo(albumResult, datas, checkResult), E_HAS_DB_ERROR,
            "Incomplete analysis album query");
    }
    return E_OK;
}

struct AnalysisAlbumCaches {
    map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> portraitCacheMap;
    map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> groupPhotoCacheMap;
    map<int32_t, shared_ptr<UpdateAlbumDataWithCache>> petCacheMap;
};

// 按 subtype 分发到对应的单相册刷新函数; countChanged 为空表示不校验差量
static int32_t DispatchAnalysisAlbumUpdate(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    UpdateAlbumData &data, std::shared_ptr<TransactionOperations> trans,
    AnalysisAlbumCaches &caches, bool *countChanged)
{
    const auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
    if (subtype == PhotoAlbumSubType::PORTRAIT) {
        return UpdatePortraitAlbumIfNeeded(rdbStore, data, trans, caches.portraitCacheMap, countChanged);
    } else if (subtype == PhotoAlbumSubType::GROUP_PHOTO ||
        subtype == PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO ||
        subtype == PhotoAlbumSubType::PET_GROUP_PHOTO) {
        return UpdateGroupPhotoAlbumIfNeed(rdbStore, data, trans, caches.groupPhotoCacheMap, countChanged);
    } else if (subtype == PhotoAlbumSubType::PET) {
        return UpdatePetAlbumIfNeeded(rdbStore, data, trans, caches.petCacheMap, countChanged);
    } else {
        PrintHighlightAlbumInfo(subtype, data.albumId);
        return UpdateAnalysisAlbumIfNeeded(rdbStore, data, false, trans, countChanged);
    }
}

static int32_t UpdateAnalysisAlbumRows(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const vector<UpdateAlbumData> &datas, bool checkResult, unordered_set<int32_t> *changedAlbumIds)
{
    int32_t err = E_OK;
    int32_t result = E_OK;
    AnalysisAlbumCaches caches;

    for (auto data : datas) {
        MEDIA_DEBUG_LOG("AccAnalysisRef full_begin album=%{public}d subtype=%{public}d checked=%{public}d "
                        "old_count=%{public}d", data.albumId, data.albumSubtype, checkResult, data.albumCount);
        const int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
        auto trans = make_shared<TransactionOperations>("UpdateAnalysisAlbumInternal");
        bool countChanged = false;
        std::function<int(void)> func = [&]() -> int {
            countChanged = false;
            int32_t updateRet = DispatchAnalysisAlbumUpdate(rdbStore, data, trans, caches,
                checkResult ? &countChanged : nullptr);

            MEDIA_DEBUG_LOG("AccAnalysisRef full_attempt album=%{public}d update_ret=%{public}d",
                data.albumId, updateRet);
            // Preserve the legacy callback result for the original full-refresh entry.
            return checkResult ? updateRet : err;
        };
        err = trans->RetryTrans(func);
        MEDIA_DEBUG_LOG("AccAnalysisRef full_result album=%{public}d subtype=%{public}d "
                        "checked=%{public}d transaction_ret=%{public}d count_changed=%{public}d",
                        data.albumId, data.albumSubtype, checkResult, err, countChanged);
        if (err == E_OK && countChanged && changedAlbumIds != nullptr) {
            changedAlbumIds->insert(data.albumId);
        }
        CHECK_AND_EXECUTE(err == E_OK, result = err);
        CHECK_AND_PRINT_LOG(err == E_OK, "UpdateAnalysisAlbumInternal: tans finish fail!, ret:%{public}d", err);
        const int32_t costTime = static_cast<int32_t>(MediaFileUtils::UTCTimeMilliSeconds() - start);
        if (costTime > UPDATE_ALBUM_TIME_OUT) {
            MEDIA_INFO_LOG("udpate analysis album: %{public}d cost %{public}d", data.albumId, costTime);
        }
    }
    return result;
}

static int32_t RefreshAnalysisAlbums(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const vector<string> &albumIds, bool checkResult, unordered_set<int32_t> *changedAlbumIds = nullptr)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateAnalysisAlbumInternal");
    MEDIA_DEBUG_LOG("AccAnalysisRef full_request all=%{public}d requested=%{public}zu checked=%{public}d",
        albumIds.empty(), albumIds.size(), checkResult);
    vector<UpdateAlbumData> datas;
    CHECK_AND_RETURN_RET(QueryAnalysisAlbumUpdateData(rdbStore, albumIds, checkResult, datas) == E_OK,
        E_HAS_DB_ERROR);
    return UpdateAnalysisAlbumRows(rdbStore, datas, checkResult, changedAlbumIds);
}

void MediaLibraryRdbUtils::UpdateAnalysisAlbumInternal(const shared_ptr<MediaLibraryRdbStore>& rdbStore,
    const vector<string> &anaAlbumAlbumIds)
{
    RefreshAnalysisAlbums(rdbStore, anaAlbumAlbumIds, false);
}

int32_t MediaLibraryRdbUtils::UpdateAnalysisAlbumInternalWithResult(
    const shared_ptr<MediaLibraryRdbStore>& rdbStore, const vector<string> &anaAlbumAlbumIds,
    unordered_set<int32_t> *changedAlbumIds)
{
    return RefreshAnalysisAlbums(rdbStore, anaAlbumAlbumIds, true, changedAlbumIds);
}

void MediaLibraryRdbUtils::QueryShootingModeAlbumIds(shared_ptr<MediaLibraryRdbStore>& rdbStore)
{
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get rdbstore, try again!");
        rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr,
            "Fatal error! Failed to get rdbstore, QueryShootingModeAlbumIds aborted!!");
    }
    vector<string> albumIds;
    const string querySql = "SELECT " + ALBUM_ID + " FROM " + ANALYSIS_ALBUM_TABLE +
        " WHERE " + ALBUM_SUBTYPE + " = " + to_string(static_cast<int32_t>(PhotoAlbumSubType::SHOOTING_MODE));
    auto resultSet = rdbStore->QuerySql(querySql);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "Failed to query shooting mode albums");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        albumIds.push_back(to_string(GetInt32Val(ALBUM_ID, resultSet)));
    }
    resultSet->Close();
    MEDIA_INFO_LOG("QueryShootingModeAlbumIds: %{public}zu albums", albumIds.size());
    UpdateAnalysisAlbumInternal(rdbStore, albumIds);
}

void MediaLibraryRdbUtils::UpdateAnalysisAlbumByFile(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &fileIds, const vector<int32_t> &albumTypes)
{
    CHECK_AND_RETURN_LOG(!fileIds.empty(), "Failed to UpdateAnalysisAlbumByFile cause fileIds empty");
    MediaLibraryTracer tracer;
    tracer.Start("UpdateAnalysisAlbumByFile");
    vector<string> columns = {
        PhotoMap::ALBUM_ID,
    };
    RdbPredicates predicates(ANALYSIS_PHOTO_MAP_TABLE);
    if (!albumTypes.empty()) {
        std::string files;
        for (std::string fileId : fileIds) {
            files.append("'").append(fileId).append("'").append(",");
        }
        files = files.substr(0, files.length() - 1);
        std::string subTypes;
        for (int32_t subtype : albumTypes) {
            subTypes.append(to_string(subtype)).append(",");
        }
        subTypes = subTypes.substr(0, subTypes.length() - 1);
        predicates.SetWhereClause(PhotoMap::ASSET_ID + " in(" + files + ") and " + PhotoMap::ALBUM_ID +
            " in(select album_id from AnalysisAlbum where album_subtype in(" + subTypes + "))");
    } else {
        predicates.In(PhotoMap::ASSET_ID, fileIds);
    }
    shared_ptr<ResultSet> mapResult = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_LOG(mapResult != nullptr, "Failed query AnalysisAlbum");
    vector<string> albumIds;
    while (mapResult->GoToNextRow() == E_OK) {
        albumIds.push_back(to_string(GetIntValFromColumn(mapResult, PhotoMap::ALBUM_ID)));
    }
    int err = E_HAS_DB_ERROR;
    int32_t deletedRows = 0;
    err = rdbStore->Delete(deletedRows, predicates);

    bool cond = (err != E_OK || deletedRows <= 0);
    CHECK_AND_RETURN_LOG(!cond, "Failed Delete AnalysisPhotoMap");
    UpdateAnalysisAlbumInternal(rdbStore, albumIds);
}

void MediaLibraryRdbUtils::UpdateCommonAlbumHiddenState(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &albumIds)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateCommonAlbumHiddenState");

    auto albumResult = GetCommonAlbum(rdbStore, albumIds, PHOTO_ALBUM_HIDDEN_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumHiddenDataInfo(albumResult);
    albumResult->Close();
    ForEachRow(rdbStore, datas, true, UpdateCommonAlbumIfNeeded);
}

void MediaLibraryRdbUtils::UpdateSourceAlbumHiddenState(
    const shared_ptr<MediaLibraryRdbStore> rdbStore, const vector<string> &sourceAlbumIds)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSourceAlbumHiddenState");

    auto albumResult = GetSourceAlbum(rdbStore, sourceAlbumIds, PHOTO_ALBUM_HIDDEN_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumHiddenDataInfo(albumResult);
    albumResult->Close();
    ForEachRow(rdbStore, datas, true, UpdateSourceAlbumIfNeeded);
}

void MediaLibraryRdbUtils::UpdateCommonAlbumByUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &uris, bool shouldNotify, bool shouldUpdateDateModified)
{
    // it will be update all later
    CHECK_AND_RETURN(uris.size() != 0);
    MediaLibraryTracer tracer;
    tracer.Start("UpdateCommonAlbumByUri");
    vector<string> albumIds = QueryAlbumId(rdbStore, uris);
    if (albumIds.size() > 0) {
        UpdateCommonAlbumInternal(rdbStore, albumIds, shouldNotify, shouldUpdateDateModified);
        UpdateCommonAlbumHiddenState(rdbStore, albumIds);
    }
}

void MediaLibraryRdbUtils::UpdateSourceAlbumByUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &uris, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSourceAlbumByUri");

    if (uris.size() == 0) {
        UpdateSourceAlbumInternal(rdbStore);
        UpdateSourceAlbumHiddenState(rdbStore);
    }

    vector<string> albumIds = QueryAlbumId(rdbStore, uris, PhotoAlbumType::SOURCE);
    if (albumIds.size() > 0) {
        UpdateSourceAlbumInternal(rdbStore, albumIds, shouldNotify, shouldUpdateDateModified);
        UpdateSourceAlbumHiddenState(rdbStore, albumIds);
    }
}

// 从 PhotoAlbum 表查询共享相册
static inline shared_ptr<ResultSet> GetShareAlbum(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &shareAlbumIds, const vector<string> &columns)
{
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    if (!shareAlbumIds.empty()) {
        predicates.In(PhotoAlbumColumns::ALBUM_ID, shareAlbumIds);
    } else {
        predicates.EqualTo(PhotoAlbumColumns::ALBUM_TYPE, to_string(PhotoAlbumType::SHARE));
    }
    CHECK_AND_RETURN_RET(rdbStore != nullptr, nullptr);
    return rdbStore->Query(predicates, columns);
}

// 单相册全量刷新（调用 SetUpdateValues 查库计算）
static int32_t UpdateShareAlbumIfNeeded(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    UpdateAlbumData &data, const bool hiddenState, AccurateRefresh::AlbumAccurateRefresh &albumRefresh)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateShareAlbumIfNeeded");
    AccurateRefresh::AlbumRefreshTimestampRecord refreshRecord(data.albumId, hiddenState);

    ValuesBucket values;
    int err = SetUpdateValues(rdbStore, data, values, hiddenState);
    CHECK_AND_RETURN_RET_LOG(err >= 0, err,
        "Failed to set update values for share album, albumId: %{public}d", data.albumId);
    if (values.IsEmpty()) {
        refreshRecord.ClearRecord();
        return E_SUCCESS;
    }

    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(data.albumId));
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_TYPE, to_string(PhotoAlbumType::SHARE));
    int32_t changedRows = 0;
    err = albumRefresh.Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(err == NativeRdb::E_OK, err,
        "Failed to update share album count and cover! albumId: %{public}d", data.albumId);
    data.hasChanged = true;
    refreshRecord.RefreshAlbumEnd();
    return E_SUCCESS;
}

// 批量刷新共享相册普通信息
void MediaLibraryRdbUtils::UpdateShareAlbumInternal(shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &shareAlbumIds, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateShareAlbumInternal");

    if (rdbStore == nullptr) {
        rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr,
            "Fatal error! Failed to get rdbstore");
    }
    auto albumResult = GetShareAlbum(rdbStore, shareAlbumIds, PHOTO_ALBUM_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumDataInfo(albumResult, shouldNotify, shouldUpdateDateModified);
    albumResult->Close();

    ForEachRow(rdbStore, datas, false, UpdateShareAlbumIfNeeded);
}

// 批量刷新共享相册隐藏信息
void MediaLibraryRdbUtils::UpdateShareAlbumHiddenState(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &shareAlbumIds)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateShareAlbumHiddenState");

    auto albumResult = GetShareAlbum(rdbStore, shareAlbumIds, PHOTO_ALBUM_HIDDEN_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumHiddenDataInfo(albumResult);
    albumResult->Close();

    ForEachRow(rdbStore, datas, true, UpdateShareAlbumIfNeeded);
}

// 共享相册按 URI 全量刷新入口
void MediaLibraryRdbUtils::UpdateShareAlbumByUri(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &uris, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateShareAlbumByUri");

    if (uris.size() == 0) {
        UpdateShareAlbumInternal(rdbStore);
        UpdateShareAlbumHiddenState(rdbStore);
    }

    vector<string> albumIds = QueryAlbumId(rdbStore, uris, PhotoAlbumType::SHARE);
    if (albumIds.size() > 0) {
        UpdateShareAlbumInternal(rdbStore, albumIds, shouldNotify, shouldUpdateDateModified);
        UpdateShareAlbumHiddenState(rdbStore, albumIds);
    }
}

void MediaLibraryRdbUtils::UpdateCommonAlbumInternal(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &albumIds, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateCommonAlbumInternal");

    auto albumResult = GetCommonAlbum(rdbStore, albumIds, PHOTO_ALBUM_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumDataInfo(albumResult, shouldNotify, shouldUpdateDateModified);
    albumResult->Close();

    ForEachRow(rdbStore, datas, false, UpdateCommonAlbumIfNeeded);
}

void MediaLibraryRdbUtils::UpdateSourceAlbumInternal(shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &sourceAlbumIds, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSourceAlbumInternal");

    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get rdbstore, try again!");
        rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr,
            "Fatal error! Failed to get rdbstore, new cloud data is not processed!!");
    }
    auto albumResult = GetSourceAlbum(rdbStore, sourceAlbumIds, PHOTO_ALBUM_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumDataInfo(albumResult, shouldNotify, shouldUpdateDateModified);
    albumResult->Close();

    ForEachRow(rdbStore, datas, false, UpdateSourceAlbumIfNeeded);
}

static inline shared_ptr<ResultSet> GetSystemAlbum(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &subtypes, const vector<string> &columns)
{
    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    if (subtypes.empty()) {
        predicates.In(PhotoAlbumColumns::ALBUM_SUBTYPE, ALL_SYS_PHOTO_ALBUM);
    } else {
        predicates.In(PhotoAlbumColumns::ALBUM_SUBTYPE, subtypes);
    }
    return rdbStore->QueryWithFilter(predicates, columns);
}

void MediaLibraryRdbUtils::UpdateSystemAlbumInternal(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &subtypes, bool shouldNotify)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSystemAlbumInternal");

    auto albumResult = GetSystemAlbum(rdbStore, subtypes, PHOTO_ALBUM_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumDataInfo(albumResult, shouldNotify);
    albumResult->Close();
    ForEachRow(rdbStore, datas, false, UpdateSysAlbumIfNeeded);
}

void MediaLibraryRdbUtils::UpdateSysAlbumHiddenState(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &subtypes)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSysAlbumHiddenState");

    shared_ptr<ResultSet> albumResult = nullptr;

    if (subtypes.empty()) {
        albumResult = GetSystemAlbum(rdbStore, SYSTEM_ALBUMS, PHOTO_ALBUM_HIDDEN_INFO_COLUMNS);
    } else {
        albumResult = GetSystemAlbum(rdbStore, subtypes, PHOTO_ALBUM_HIDDEN_INFO_COLUMNS);
    }

    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumHiddenDataInfo(albumResult);
    albumResult->Close();

    ForEachRow(rdbStore, datas, true, UpdateSysAlbumIfNeeded);
}

static void AddSystemAlbum(set<string> &systemAlbum, shared_ptr<NativeRdb::ResultSet> resultSet)
{
    int minMediaType = GetIntValFromColumn(resultSet, "Min(" + MediaColumn::MEDIA_TYPE + ")");
    int maxMediaType = GetIntValFromColumn(resultSet, "Max(" + MediaColumn::MEDIA_TYPE + ")");
    int favorite = GetIntValFromColumn(resultSet, "Max(" + MediaColumn::MEDIA_IS_FAV + ")");
    int cloudAssociate = GetIntValFromColumn(resultSet, "Max(" + PhotoColumn::PHOTO_STRONG_ASSOCIATION + ")");
    if (minMediaType == MEDIA_TYPE_IMAGE) {
        systemAlbum.insert(to_string(PhotoAlbumSubType::IMAGE));
    }
    if (maxMediaType == MEDIA_TYPE_VIDEO) {
        systemAlbum.insert(to_string(PhotoAlbumSubType::VIDEO));
    }
    if (favorite > 0) {
        systemAlbum.insert(to_string(PhotoAlbumSubType::FAVORITE));
    }
    if (cloudAssociate > 0) {
        systemAlbum.insert(to_string(PhotoAlbumSubType::CLOUD_ENHANCEMENT));
    }
    MEDIA_INFO_LOG("AddSystemAlbum minMediaType:%{public}d, maxMediaType:%{public}d, favorite:%{public}d,"
        " cloudAssociate:%{public}d,", minMediaType, maxMediaType, favorite, cloudAssociate);
}

static void GetUpdateAlbumByOperationType(set<string> &systemAlbum, set<string> &hiddenSystemAlbum,
    AlbumOperationType albumOperationType, int32_t hidden)
{
    if (albumOperationType == AlbumOperationType::DELETE_PHOTO ||
        albumOperationType == AlbumOperationType::RECOVER_PHOTO) {
        systemAlbum.insert(to_string(PhotoAlbumSubType::TRASH));
        if (hidden > 0) {
            hiddenSystemAlbum.insert(to_string(PhotoAlbumSubType::TRASH));
        }
    }
    if (albumOperationType == UNHIDE_PHOTO || hidden > 0) {
        systemAlbum.insert(to_string(PhotoAlbumSubType::HIDDEN));
        hiddenSystemAlbum.insert(to_string(PhotoAlbumSubType::HIDDEN));
    }
}

static void GetSystemAlbumByUris(const shared_ptr<MediaLibraryRdbStore> rdbStore, const vector<string> &uris,
    AlbumOperationType albumOperationType, set<string> &systemAlbum, set<string> &hiddenSystemAlbum)
{
    MediaLibraryTracer tracer;
    tracer.Start("GetSystemAlbumByUris");
    vector<string> fileIds;
    for (auto uri : uris) {
        string fileId = GetPhotoId(uri);
        fileIds.push_back(fileId);
    }
    size_t queryTime = (fileIds.size() + ALBUM_UPDATE_THRESHOLD -1) / ALBUM_UPDATE_THRESHOLD;
    for (size_t i = 0; i < queryTime; i++) {
        size_t start = i * ALBUM_UPDATE_THRESHOLD;
        size_t end = (start + ALBUM_UPDATE_THRESHOLD) < fileIds.size() ?
            (start + ALBUM_UPDATE_THRESHOLD) : fileIds.size();
        std::vector<string> childVector(fileIds.begin() + start, fileIds.begin() + end);
        RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
        predicates.In(PhotoColumn::MEDIA_ID, childVector);
        predicates.GroupBy({MediaColumn::MEDIA_HIDDEN});
        const vector<string> columns = {
            MediaColumn::MEDIA_HIDDEN,
            "Min(" + MediaColumn::MEDIA_TYPE + ")",
            "Max(" + MediaColumn::MEDIA_TYPE + ")",
            "Max(" + MediaColumn::MEDIA_IS_FAV + ")",
            "Max(" + PhotoColumn::PHOTO_STRONG_ASSOCIATION + ")",
        };

        auto resultSet = rdbStore->Query(predicates, columns);
        CHECK_AND_CONTINUE_ERR_LOG(resultSet != nullptr, "Failed to query Systemalbum info!");
        while (resultSet->GoToNextRow() == E_OK) {
            int32_t hidden = GetIntValFromColumn(resultSet, 0);
            AddSystemAlbum(systemAlbum, resultSet);
            AddSystemAlbum(hiddenSystemAlbum, resultSet);
            GetUpdateAlbumByOperationType(systemAlbum, hiddenSystemAlbum, albumOperationType, hidden);
        }
        resultSet->Close();
    }
}

void MediaLibraryRdbUtils::UpdateSystemAlbumsByUris(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    AlbumOperationType albumOperationType, const vector<string> &uris, NotifyAlbumType type)
{
    if (uris.empty() || albumOperationType == AlbumOperationType::DEFAULT) {
        MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore, SYSTEM_ALBUMS,
            type & NotifyAlbumType::SYS_ALBUM);
        MediaLibraryRdbUtils::UpdateSysAlbumHiddenState(rdbStore);
    } else {
        set<string> systemAlbumSet;
        set<string> hiddenSystemAlbumSet;
        GetSystemAlbumByUris(rdbStore, uris, albumOperationType, systemAlbumSet, hiddenSystemAlbumSet);
        vector<string> systemAlbum;
        vector<string> hiddenSystemAlbum;
        systemAlbum.assign(systemAlbumSet.begin(), systemAlbumSet.end());
        hiddenSystemAlbum.assign(hiddenSystemAlbumSet.begin(), hiddenSystemAlbumSet.end());
        MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore, systemAlbum,
            type & NotifyAlbumType::SYS_ALBUM);
        if (!hiddenSystemAlbum.empty()) {
            MediaLibraryRdbUtils::UpdateSysAlbumHiddenState(rdbStore, hiddenSystemAlbum);
        }
    }
}

void MediaLibraryRdbUtils::UpdateAllAlbums(shared_ptr<MediaLibraryRdbStore> rdbStore, const vector<string> &uris,
    const UpdateAllAlbumsData &updateAlbumsData, bool skipAnalysisAlbum)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateAllAlbums");
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get rdbstore, try again!");
        rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr,
            "Fatal error! Failed to get rdbstore, new cloud data is not processed!!");
    }

    MediaLibraryRdbUtils::UpdateSystemAlbumsByUris(rdbStore, updateAlbumsData.albumOperationType, uris,
        updateAlbumsData.type);
    MediaLibraryRdbUtils::UpdateUserAlbumByUri(rdbStore, uris, false, updateAlbumsData.shouldUpdateDateModified);
    MediaLibraryRdbUtils::UpdateSourceAlbumByUri(rdbStore, uris, false, updateAlbumsData.shouldUpdateDateModified);
    // 共享相册全量刷新
    MediaLibraryRdbUtils::UpdateShareAlbumByUri(rdbStore, uris, false,
        updateAlbumsData.shouldUpdateDateModified);
    if (skipAnalysisAlbum) {
        return;
    }
    if (!updateAlbumsData.isBackUpAndRestore) {
        std::thread([rdbStore, uris]() { MediaLibraryRdbUtils::UpdateAnalysisAlbumByUri(rdbStore, uris); }).detach();
    } else {
        MediaLibraryRdbUtils::UpdateAnalysisAlbumByUri(rdbStore, uris);
    }
}

static int32_t UpdateAlbumReplacedSignal(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &albumIdVector)
{
    CHECK_AND_RETURN_RET(!albumIdVector.empty(), E_SUCCESS);

    ValuesBucket refreshValues;
    string insertRefreshTableSql = "INSERT OR IGNORE INTO " + ALBUM_REFRESH_TABLE + " VALUES ";
    for (size_t i = 0; i < albumIdVector.size(); ++i) {
        if (i != albumIdVector.size() - 1) {
            insertRefreshTableSql += "(" + albumIdVector[i] + "), ";
        } else {
            insertRefreshTableSql += "(" + albumIdVector[i] + ");";
        }
    }

    MEDIA_DEBUG_LOG("output insertRefreshTableSql:%{public}s", insertRefreshTableSql.c_str());
    int32_t ret = rdbStore->ExecuteSql(insertRefreshTableSql);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, E_HAS_DB_ERROR,
        "Can not insert refreshed table, ret:%{public}d", ret);
    return E_SUCCESS;
}

static int32_t UpdateBussinessRecord(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<BussinessRecordValue> &updateValue)
{
    CHECK_AND_RETURN_RET(!updateValue.empty(), E_SUCCESS);

    ValuesBucket refreshValues;
    string insertTableSql = "INSERT OR IGNORE INTO " + MedialibraryBusinessRecordColumn::TABLE + "(" +
        MedialibraryBusinessRecordColumn::BUSINESS_TYPE + "," + MedialibraryBusinessRecordColumn::KEY + "," +
        MedialibraryBusinessRecordColumn::VALUE + ") VALUES ";
    for (size_t i = 0; i < updateValue.size(); ++i) {
        if (i != updateValue.size() - 1) {
            insertTableSql += "('" + updateValue[i].bussinessType + "', '" + updateValue[i].key + "', '" +
                updateValue[i].value + "'), ";
        } else {
            insertTableSql += "('" + updateValue[i].bussinessType + "', '" + updateValue[i].key + "', '" +
                updateValue[i].value + "');";
        }
    }

    MEDIA_DEBUG_LOG("output insertTableSql:%{public}s", insertTableSql.c_str());
    int32_t ret = rdbStore->ExecuteSql(insertTableSql);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, E_HAS_DB_ERROR,
        "Can not insert bussinessRecord table, ret:%{public}d", ret);
    return E_SUCCESS;
}

void MediaLibraryRdbUtils::UpdateSystemAlbumCountInternal(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &subtypes)
{
    // Only use in dfs
    MediaLibraryTracer tracer;
    tracer.Start("UpdateSystemAlbumCountInternal");

    vector<string> columns = { PhotoAlbumColumns::ALBUM_ID };
    auto albumResult = GetSystemAlbum(rdbStore, subtypes, columns);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");

    vector<string> replaceSignalAlbumVector;
    while (albumResult->GoToNextRow() == NativeRdb::E_OK) {
        int32_t ret = GetIntValFromColumn(albumResult, PhotoAlbumColumns::ALBUM_ID);
        if (ret <= 0) {
            MEDIA_WARN_LOG("Can not get ret:%{public}d", ret);
        } else {
            replaceSignalAlbumVector.push_back(to_string(ret));
        }
    }
    if (!replaceSignalAlbumVector.empty()) {
        int32_t ret = UpdateAlbumReplacedSignal(rdbStore, replaceSignalAlbumVector);
        CHECK_AND_WARN_LOG(ret == E_OK, "Update sysalbum replaced signal failed ret:%{public}d", ret);
    }
    // Do not call SetNeedRefreshAlbum in this function
    // This is set by the notification from dfs
    // and is set by the media library observer after receiving the notification
}

void MediaLibraryRdbUtils::UpdateUserAlbumCountInternal(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &userAlbumIds)
{
    // only use in dfs
    MediaLibraryTracer tracer;
    tracer.Start("UpdateUserAlbumCountInternal");

    vector<string> columns = { PhotoAlbumColumns::ALBUM_ID };
    auto albumResult = GetUserAlbum(rdbStore, userAlbumIds, columns);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");

    vector<string> replaceSignalAlbumVector;
    while (albumResult->GoToNextRow() == NativeRdb::E_OK) {
        int32_t ret = GetIntValFromColumn(albumResult, PhotoAlbumColumns::ALBUM_ID);
        if (ret <= 0) {
            MEDIA_WARN_LOG("Can not get ret:%{public}d", ret);
        } else {
            replaceSignalAlbumVector.push_back(to_string(ret));
        }
    }
    if (!replaceSignalAlbumVector.empty()) {
        int32_t ret = UpdateAlbumReplacedSignal(rdbStore, replaceSignalAlbumVector);
        CHECK_AND_WARN_LOG(ret == E_OK, "Update user album replaced signal failed ret:%{public}d", ret);
    }
    // Do not call SetNeedRefreshAlbum in this function
    // This is set by the notification from dfs
    // and is set by the media library observer after receiving the notification
}

void MediaLibraryRdbUtils::UpdateAnalysisAlbumCountInternal(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &subtypes)
{
    // only use in dfs
    MediaLibraryTracer tracer;
    tracer.Start("UpdateAnalysisAlbumCountInternal");

    vector<string> columns = { ALBUM_ID, ALBUM_SUBTYPE };
    auto albumResult = GetAnalysisAlbumBySubtype(rdbStore, subtypes, columns);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");

    vector<BussinessRecordValue> updateAlbumIdList;
    while (albumResult->GoToNextRow() == NativeRdb::E_OK) {
        int32_t albumId = GetIntValFromColumn(albumResult, ALBUM_ID);
        int32_t subtype = GetIntValFromColumn(albumResult, ALBUM_SUBTYPE);
        if (albumId <= 0) {
            MEDIA_WARN_LOG("Can not get ret:%{public}d", albumId);
        } else {
            updateAlbumIdList.push_back({ ANALYSIS_REFRESH_BUSINESS_TYPE, to_string(subtype), to_string(albumId) });
        }
    }
    if (!updateAlbumIdList.empty()) {
        int32_t ret = UpdateBussinessRecord(rdbStore, updateAlbumIdList);
        CHECK_AND_WARN_LOG(ret == E_OK, "Update sysalbum replaced signal failed ret:%{public}d", ret);
    }
    // Do not call SetNeedRefreshAlbum in this function
    // This is set by the notification from dfs
    // and is set by the media library observer after receiving the notification
}

static void HandleAnalysisAlbum(const shared_ptr<MediaLibraryRdbStore> rdbStore, vector<RefreshAlbumData> &albums,
    bool isUpdateAllAnalysis)
{
    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    int32_t count = -1;
    if (isUpdateAllAnalysis) {
        MediaLibraryRdbUtils::UpdateAnalysisAlbumInternal(rdbStore);
    } else {
        CHECK_AND_RETURN_LOG(!albums.empty(), "no album");
        count = static_cast<int32_t>(albums.size());
        std::vector<std::string> albumIds(count);
        for (int32_t i = 0; i < count; i++) {
            albumIds[i] = to_string(albums[i].albumId);
            MEDIA_DEBUG_LOG("analysis: %{public}s", albumIds[i].c_str());
        }
        MediaLibraryRdbUtils::UpdateAnalysisAlbumInternal(rdbStore, albumIds);
    }
    int64_t end = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("%{public}d analysis albums update cost %{public}ld", count,
        static_cast<long>(end - start));
}

int RefreshPhotoAlbums(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    function<void(PhotoAlbumType, PhotoAlbumSubType, int)> refreshProcessHandler)
{
    std::vector<RefreshAlbumData> systeAlbums;
    std::vector<RefreshAlbumData> analysisAlbums;
    bool isUpdateAllAnalysis = false;
    int ret = GetSystemRefreshAlbums(rdbStore, systeAlbums);
    CHECK_AND_RETURN_RET_LOG(ret == E_SUCCESS, ret, "failed to get system album id from refresh album");
    ret = GetAnalysisRefreshAlbums(rdbStore, analysisAlbums, isUpdateAllAnalysis);
    DeleteAllAlbumId(rdbStore);
    CHECK_AND_RETURN_RET_LOG(ret == E_SUCCESS, ret, "failed to get analysis album id from refresh album");
    bool cond = (systeAlbums.empty() && analysisAlbums.empty());
    CHECK_AND_RETURN_RET_INFO_LOG(!cond, E_EMPTY_ALBUM_ID, "all album are empty");

    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    ret = RefreshAlbums(rdbStore, systeAlbums, refreshProcessHandler);
    int64_t end = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("%{public}d system albums update cost %{public}ld", (int)systeAlbums.size(), (long)(end - start));
    HandleAnalysisAlbum(rdbStore, analysisAlbums, isUpdateAllAnalysis);
    return ret;
}

static int32_t RefreshAnalysisAlbums(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const std::vector<UpdateAlbumData> &datas,
    function<void(PhotoAlbumType, PhotoAlbumSubType, int)> refreshProcessHandler,
    const vector<string> &subtypes)
{
    for (auto data : datas) {
        int ret = UpdateAnalysisAlbumIfNeeded(rdbStore, data, false);
        CHECK_AND_RETURN_RET_LOG(ret == E_SUCCESS, E_HAS_DB_ERROR, "UpdateAnalysisAlbumIfNeeded fail");
        auto subtype = static_cast<PhotoAlbumSubType>(data.albumSubtype);
        int32_t albumId = data.albumId;
        refreshProcessHandler(PhotoAlbumType::SMART, subtype, albumId);
    }

    string deleteRefreshTableSql = "DELETE FROM " + MedialibraryBusinessRecordColumn::TABLE + " WHERE " +
        MedialibraryBusinessRecordColumn::BUSINESS_TYPE + " = '" + ANALYSIS_REFRESH_BUSINESS_TYPE + "'";
    int32_t ret = rdbStore->ExecuteSql(deleteRefreshTableSql);
    CHECK_AND_RETURN_RET_LOG(ret == NativeRdb::E_OK, E_HAS_DB_ERROR,
        "Failed to execute sql:%{private}s", deleteRefreshTableSql.c_str());
    MEDIA_DEBUG_LOG("Delete RefreshAnalysisAlbums success");
    return E_SUCCESS;
}

static int32_t GetRefreshAnalysisAlbumIds(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    vector<string> &albumIds, const vector<string> &subtypes)
{
    RdbPredicates predicates(MedialibraryBusinessRecordColumn::TABLE);
    if (!subtypes.empty()) {
        predicates.In(MedialibraryBusinessRecordColumn::KEY, subtypes);
    } else {
        predicates.In(MedialibraryBusinessRecordColumn::KEY, ALL_ANALYSIS_ALBUM);
    }
    predicates.EqualTo(MedialibraryBusinessRecordColumn::BUSINESS_TYPE, ANALYSIS_REFRESH_BUSINESS_TYPE);

    vector<string> columns = { MedialibraryBusinessRecordColumn::VALUE };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, E_HAS_DB_ERROR, "Can not query ALBUM_REFRESH_TABLE");

    int32_t count = 0;
    int32_t ret = resultSet->GetRowCount(count);
    if (ret != NativeRdb::E_OK) {
        resultSet->Close();
        MEDIA_ERR_LOG("GetRowCount failed ret:%{public}d", ret);
        return E_HAS_DB_ERROR;
    }
    if (count == 0) {
        MEDIA_DEBUG_LOG("count is zero, break");
        resultSet->Close();
        return E_SUCCESS;
    }

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t columnIndex = 0;
        ret = resultSet->GetColumnIndex(MedialibraryBusinessRecordColumn::VALUE, columnIndex);
        if (ret != NativeRdb::E_OK) {
            resultSet->Close();
            MEDIA_ERR_LOG("GetColumnIndex failed ret:%{public}d", ret);
            return E_HAS_DB_ERROR;
        }
        string refreshAlbumId;
        ret = resultSet->GetString(columnIndex, refreshAlbumId);
        if (ret != NativeRdb::E_OK) {
            resultSet->Close();
            MEDIA_ERR_LOG("GetString failed ret:%{public}d", ret);
            return E_HAS_DB_ERROR;
        }
        albumIds.push_back(refreshAlbumId);
    }
    resultSet->Close();
    return E_SUCCESS;
}

int RefreshAnalysisPhotoAlbums(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    function<void(PhotoAlbumType, PhotoAlbumSubType, int)> refreshProcessHandler, const vector<string> &subtypes)
{
    int64_t start = MediaFileUtils::UTCTimeMilliSeconds();
    vector<string> albumIds;
    int ret = GetRefreshAnalysisAlbumIds(rdbStore, albumIds, subtypes);
    CHECK_AND_RETURN_RET(ret == E_SUCCESS, ret);
    if (albumIds.empty()) {
        MEDIA_DEBUG_LOG("albumIds is empty");
        return E_EMPTY_ALBUM_ID;
    }
    vector<string> columns = {
        PhotoAlbumColumns::ALBUM_ID,
        PhotoAlbumColumns::ALBUM_SUBTYPE,
        PhotoAlbumColumns::ALBUM_COVER_URI,
        PhotoAlbumColumns::ALBUM_COUNT,
    };
    auto resultSet = GetAnalysisAlbum(rdbStore, albumIds, columns);
    CHECK_AND_RETURN_RET(resultSet != nullptr, E_HAS_DB_ERROR);

    std::vector<UpdateAlbumData> datas;
    while (resultSet->GoToNextRow() == E_OK) {
        UpdateAlbumData data;
        data.albumId = GetAlbumId(resultSet);
        data.albumSubtype = static_cast<PhotoAlbumSubType>(GetAlbumSubType(resultSet));
        data.albumCoverUri = GetAlbumCover(resultSet, PhotoAlbumColumns::ALBUM_COVER_URI);
        data.albumCount = GetAlbumCount(resultSet, PhotoAlbumColumns::ALBUM_COUNT);
        datas.push_back(data);
    }
    resultSet->Close();

    ret = RefreshAnalysisAlbums(rdbStore, datas, refreshProcessHandler, subtypes);
    int64_t end = MediaFileUtils::UTCTimeMilliSeconds();
    MEDIA_INFO_LOG("%{public}d analysis albums update cost %{public}ld", (int)albumIds.size(), (long)(end - start));
    return ret;
}

static bool IsRefreshAlbumEmpty(const shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(ALBUM_REFRESH_TABLE);
    vector<string> columns = { CONST_MEDIA_COLUMN_COUNT_1 };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, true, "Can not query ALBUM_REFRESH_TABLE");
    int32_t count = GetFileCount(resultSet);
    MEDIA_DEBUG_LOG("RefreshAllAlbuming remain count:%{public}d", count);
    return count <= 0;
}

int32_t MediaLibraryRdbUtils::RefreshAllAlbums(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    function<void(PhotoAlbumType, PhotoAlbumSubType, int)> refreshProcessHandler, function<void()> refreshCallback)
{
    unique_lock<mutex> lock(sRefreshAlbumMutex_);
    if (IsInRefreshTask()) {
        lock.unlock();
        MEDIA_DEBUG_LOG("RefreshAllAlbuming, quit");
        return E_OK;
    }
    isInRefreshTask = true;
    lock.unlock();

    MediaLibraryTracer tracer;
    tracer.Start("RefreshAllAlbums");

    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "Can not get rdb");

    int ret = E_SUCCESS;
    bool isRefresh = false;
    while (IsNeedRefreshAlbum() || !IsRefreshAlbumEmpty(rdbStore)) {
        SetNeedRefreshAlbum(false);
        ret = RefreshPhotoAlbums(rdbStore, refreshProcessHandler);
        if (ret == E_EMPTY_ALBUM_ID) {
            ret = E_SUCCESS;
            continue;
        }
        CHECK_AND_BREAK(ret == E_SUCCESS);
        this_thread::sleep_for(chrono::milliseconds(PowerEfficiencyManager::GetAlbumUpdateInterval()));
        isRefresh = true;
    }
    // update SHOOTING_MODE album
    vector<string> subtype = { std::to_string(PhotoAlbumSubType::SHOOTING_MODE) };
    ret = RefreshAnalysisPhotoAlbums(rdbStore, refreshProcessHandler, subtype);
    CHECK_AND_EXECUTE(ret != E_EMPTY_ALBUM_ID, ret = E_SUCCESS);

    if (ret != E_SUCCESS) {
        // refresh failed and set flag, try to refresh next time
        SetNeedRefreshAlbum(true);
    } else {
        // refresh task is successful
        SetNeedRefreshAlbum(false);
    }
    isInRefreshTask = false;
    CHECK_AND_EXECUTE(!isRefresh, refreshCallback());

    return ret;
}

static void NotifyShootingModeAlbumFunc(PhotoAlbumType albumtype, PhotoAlbumSubType subtype, int32_t albumId)
{
    const static set<PhotoAlbumSubType> NEED_FLUSH_ANALYSIS_ALBUM = {
        PhotoAlbumSubType::SHOOTING_MODE,
    };
    if (NEED_FLUSH_ANALYSIS_ALBUM.find(subtype) != NEED_FLUSH_ANALYSIS_ALBUM.end()) {
        auto watch = MediaLibraryNotify::GetInstance();
        if (watch == nullptr) {
            MEDIA_ERR_LOG("Can not get MediaLibraryNotify Instance");
            return;
        }
        if (albumId > 0) {
            watch->Notify(MediaFileUtils::GetUriByExtrConditions(PhotoAlbumColumns::ANALYSIS_ALBUM_URI_PREFIX,
                std::to_string(albumId)), NotifyType::NOTIFY_ADD);
        } else {
            watch->Notify(PhotoAlbumColumns::ANALYSIS_ALBUM_URI_PREFIX, NotifyType::NOTIFY_ADD);
        }
    }
}

void MediaLibraryRdbUtils::UpdateAllAlbumsForCloud(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    // 注意，端云同步代码仓也有相同函数，添加新相册时，请通知端云同步进行相应修改
    MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore);
    MediaLibraryRdbUtils::UpdateUserAlbumInternal(rdbStore);
    // 新增共享相册的全量刷新
    MediaLibraryRdbUtils::UpdateShareAlbumInternal(rdbStore);
    MediaLibraryRdbUtils::UpdateAnalysisAlbumInternal(rdbStore);
}

void MediaLibraryRdbUtils::UpdateAllAlbumsCountForCloud(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    // 注意，端云同步代码仓也有相同函数，添加新相册时，请通知端云同步进行相应修改
    MediaLibraryRdbUtils::UpdateSystemAlbumCountInternal(rdbStore);
    MediaLibraryRdbUtils::UpdateUserAlbumCountInternal(rdbStore);
    vector<string> subtype = { "4101" };
    MediaLibraryRdbUtils::UpdateAnalysisAlbumCountInternal(rdbStore, subtype);
}

void MediaLibraryRdbUtils::AddQueryIndex(AbsPredicates& predicates, const vector<string>& columns)
{
    auto it = find(columns.begin(), columns.end(), CONST_MEDIA_COLUMN_COUNT);
    if (it == columns.end()) {
        return;
    }
    const string &group = predicates.GetGroup();
    if (group.empty()) {
        predicates.GroupBy({ PhotoColumn::PHOTO_DATE_DAY });
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_DAY_INDEX);
        return;
    }
    if (group == PhotoColumn::MEDIA_TYPE) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_MEDIA_TYPE_INDEX);
        return;
    }
    if (group == PhotoColumn::PHOTO_DATE_DAY) {
        predicates.IndexedBy(PhotoColumn::PHOTO_SCHPT_DAY_INDEX);
        return;
    }
}

void MediaLibraryRdbUtils::AddVirtualColumnsOfDateType(vector<string>& columns)
{
    vector<string> dateTypes = { CONST_MEDIA_DATA_DB_DATE_ADDED, CONST_MEDIA_DATA_DB_DATE_TRASHED,
            CONST_MEDIA_DATA_DB_DATE_MODIFIED, CONST_MEDIA_DATA_DB_DATE_TAKEN };
    vector<string> dateTypeSeconds = { CONST_MEDIA_DATA_DB_DATE_ADDED_TO_SECOND,
            CONST_MEDIA_DATA_DB_DATE_TRASHED_TO_SECOND, CONST_MEDIA_DATA_DB_DATE_MODIFIED_TO_SECOND,
            CONST_MEDIA_DATA_DB_DATE_TAKEN_TO_SECOND };
    for (size_t i = 0; i < dateTypes.size(); i++) {
        auto it = find(columns.begin(), columns.end(), dateTypes[i]);
        if (it != columns.end()) {
            columns.push_back(dateTypeSeconds[i]);
        }
    }
}

void MediaLibraryRdbUtils::CleanAmbiguousColumn(std::vector<std::string> &columns,
    DataShare::DataSharePredicates &predicates, const std::string tableName)
{
    size_t FIELD_IDX = 0;
    size_t VALUE_IDX = 1;
    vector<DataShare::OperationItem> operationItemsNew;
    auto operationItems = predicates.GetOperationList();
    for (DataShare::OperationItem item : operationItems) {
        if (item.singleParams.empty()) {
            operationItemsNew.push_back(item);
            continue;
        }
        if (static_cast<string>(item.GetSingle(FIELD_IDX)) == MediaColumn::MEDIA_ID
            || static_cast<string>(item.GetSingle(FIELD_IDX)) == MediaColumn::MEDIA_DATE_MODIFIED) {
            vector<DataShare::SingleValue::Type> newSingleParam;
            newSingleParam.push_back(tableName + "." + MediaColumn::MEDIA_ID);
            for (size_t i = VALUE_IDX; i < item.singleParams.size(); i++) {
                newSingleParam.push_back(item.singleParams[i]);
            }
            operationItemsNew.push_back({ item.operation, newSingleParam, move(item.multiParams)});
            continue;
        }
        operationItemsNew.push_back(item);
    }
    predicates = DataShare::DataSharePredicates(operationItemsNew);
    transform(columns.begin(), columns.end(), columns.begin(),
        [tableName](const std::string &column) {
            if (column == MediaColumn::MEDIA_ID || column == MediaColumn::MEDIA_DATE_MODIFIED) {
                return tableName + "." + column;
            } else {
                return column;
            }
        });
}

void MediaLibraryRdbUtils::BuildDoubleCheckPredicates(NativeRdb::RdbPredicates &rdbPredicate, int64_t tokenId,
    int32_t passCode)
{
    string condition = rdbPredicate.GetWhereClause();
    string clause = "";
    if (passCode == E_PERMISSION_DB_BYPASS) { // query photo created by target app
        clause = " EXISTS (select 1 from " + AppUriPermissionColumn::APP_URI_PERMISSION_TABLE +
            " where " + AppUriPermissionColumn::APP_URI_PERMISSION_TABLE + "." + AppUriPermissionColumn::FILE_ID +
            " = " + PhotoColumn::PHOTOS_TABLE + "." + AppUriPermissionColumn::FILE_ID + " and " +
            AppUriPermissionColumn::APP_URI_PERMISSION_TABLE + "." + AppUriPermissionColumn::TARGET_TOKENID +
            " = " + to_string(tokenId) + " and " + AppUriPermissionColumn::APP_URI_PERMISSION_TABLE + "." +
            AppUriPermissionColumn::PERMISSION_TYPE + " = 4)";
    } else if (passCode == E_DOUBLE_CHECK) { // query photo authed to the target app
        clause = " EXISTS (select 1 from " + AppUriPermissionColumn::APP_URI_PERMISSION_TABLE +
            " where " + AppUriPermissionColumn::APP_URI_PERMISSION_TABLE + "." + AppUriPermissionColumn::FILE_ID +
            " = " + PhotoColumn::PHOTOS_TABLE + "." + AppUriPermissionColumn::FILE_ID + " and " +
            AppUriPermissionColumn::APP_URI_PERMISSION_TABLE + "." + AppUriPermissionColumn::TARGET_TOKENID +
            " = " + to_string(tokenId) + " and " + AppUriPermissionColumn::APP_URI_PERMISSION_TABLE + "." +
            AppUriPermissionColumn::PERMISSION_TYPE + " in (0, 1, 2, 3, 4))";
    } else {
        MEDIA_INFO_LOG("Have permission for getAsset");
        return;
    }
    // rebuild rdbpredicates
    condition = condition.empty() ? clause : " (" + condition + ") AND " + clause;
    rdbPredicate.SetWhereClause(condition);
}

vector<string> GetPhotoAndKnowledgeConnection()
{
    vector<string> clauses;
    clauses.push_back(
        PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LATITUDE + " = " + GEO_KNOWLEDGE_TABLE + "." + LATITUDE);
    clauses.push_back(
        PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LONGITUDE + " = " + GEO_KNOWLEDGE_TABLE + "." + LONGITUDE);
    return clauses;
}

int QueryCount(const std::shared_ptr<MediaLibraryRdbStore> rdbStore, const RdbPredicates &predicates)
{
    const vector<string> columns = { CONST_MEDIA_COLUMN_COUNT_1 };
    auto fetchResult = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET(fetchResult != nullptr, 0);
    int count = GetFileCount(fetchResult);
    fetchResult->Close();
    return count;
}

int GetNewKnowledgeDataCount(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.BeginWrap()->BeginWrap()
        ->LessThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LATITUDE, LOCATION_LATITUDE_MAX)
        ->And()->GreaterThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LATITUDE, LOCATION_DB_ZERO)
        ->EndWrap()->Or()->BeginWrap()
        ->LessThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LATITUDE, LOCATION_DB_ZERO)
        ->And()->GreaterThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LATITUDE, LOCATION_LATITUDE_MIN)
        ->EndWrap()->EndWrap()->And()->BeginWrap()->BeginWrap()
        ->LessThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LONGITUDE, LOCATION_LONGITUDE_MAX)->And()
        ->GreaterThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LONGITUDE, LOCATION_DB_ZERO)->EndWrap()
        ->Or()->BeginWrap()->LessThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LONGITUDE, LOCATION_DB_ZERO)
        ->And()->GreaterThan(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_LONGITUDE, LOCATION_LONGITUDE_MIN)
        ->EndWrap()->EndWrap();
    auto clauses = GetPhotoAndKnowledgeConnection();
    predicates.LeftOuterJoin(GEO_KNOWLEDGE_TABLE)->On(clauses);
    predicates.And()->BeginWrap()
        ->IsNull(GEO_KNOWLEDGE_TABLE + "." + LATITUDE)
        ->Or()->IsNull(GEO_KNOWLEDGE_TABLE + "." + LONGITUDE)
        ->Or()->IsNull(GEO_KNOWLEDGE_TABLE + "." + LANGUAGE)
        ->EndWrap();

    return QueryCount(rdbStore, predicates);
}

int GetUpdateKnowledgeDataCount(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(GEO_KNOWLEDGE_TABLE);
    predicates.LessThan(GEO_KNOWLEDGE_TABLE + "." + LOCATION_KEY, 0);
    return QueryCount(rdbStore, predicates);
}

int GetNewDictionaryDataCount(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(GEO_KNOWLEDGE_TABLE);
    vector<string> clauses;
    clauses.push_back(GEO_KNOWLEDGE_TABLE + "." + CITY_ID + " = " + GEO_DICTIONARY_TABLE + "." + CITY_ID);
    clauses.push_back(GEO_KNOWLEDGE_TABLE + "." + LANGUAGE + " = " + GEO_DICTIONARY_TABLE + "." + LANGUAGE);
    predicates.LeftOuterJoin(GEO_DICTIONARY_TABLE)->On(clauses);
    predicates.BeginWrap()->IsNull(GEO_DICTIONARY_TABLE + "." + CITY_ID)
        ->And()->IsNotNull(GEO_KNOWLEDGE_TABLE + "." + COUNTRY)->EndWrap();
    vector<string> columns;
    auto resultSet = QueryGoToFirst(rdbStore, predicates, columns);
    CHECK_AND_RETURN_RET(resultSet != nullptr, 0);
    set<string> citySet;
    do {
        string cityId = GetStringValFromColumn(resultSet, CITY_ID);
        string cityName = GetStringValFromColumn(resultSet, CITY_NAME);
        bool cond = (cityId == "" || cityName == "");
        CHECK_AND_CONTINUE(!cond);
        citySet.insert(cityId);
    } while (!resultSet->GoToNextRow());
    resultSet->Close();
    return citySet.size();
}

bool HasLocationData(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    int newDataCount = GetNewKnowledgeDataCount(rdbStore);
    int updateDataCount = GetUpdateKnowledgeDataCount(rdbStore);
    MEDIA_INFO_LOG("loc newDataCount:%{public}d, updateDataCount:%{public}d", newDataCount, updateDataCount);

    int newDictionaryCount = GetNewDictionaryDataCount(rdbStore);
    MEDIA_INFO_LOG("newDictionaryCount:%{public}d", newDictionaryCount);
    return (newDataCount + updateDataCount + newDictionaryCount) > 0;
}

int GetCvDataCount(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    vector<string> clauses;
    clauses.push_back(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_ID  + " = " +
        VISION_TOTAL_TABLE + "." + PhotoColumn::MEDIA_ID);
    predicates.InnerJoin(VISION_TOTAL_TABLE)->On(clauses);
    predicates.BeginWrap()->EqualTo(VISION_TOTAL_TABLE + "." + STATUS, 0)->And()
        ->BeginWrap()->EqualTo(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_TIME_PENDING, 0)->And()
        ->EqualTo(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_DATE_TRASHED, 0)->And()
        ->BeginWrap()->NotEqualTo(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_POSITION, CLOUD_POSITION_STATUS)
        ->Or()->BeginWrap()
        ->EqualTo(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_POSITION, CLOUD_POSITION_STATUS)->And()
        ->EqualTo(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::PHOTO_THUMB_STATUS, 0)
        ->EndWrap()->EndWrap()->EndWrap()->EndWrap();
    return QueryCount(rdbStore, predicates);
}

bool HasCvData(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    int count = GetCvDataCount(rdbStore);
    MEDIA_INFO_LOG("cv count:%{public}d", count);
    return count > 0;
}

int GetSearchBaseCount(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(SEARCH_TOTAL_TABLE);
    vector<string> clasues;
    clasues.push_back(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_FILE_ID + " = " +
        PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_ID);
    predicates.InnerJoin(PhotoColumn::PHOTOS_TABLE)->On(clasues);
    predicates.EqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_PHOTO_STATUS, 0)
        ->And()
        ->EqualTo(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_TIME_PENDING, 0)
        ->And()
        ->GreaterThanOrEqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_FILE_ID, 0);
    return QueryCount(rdbStore, predicates);
}

int GetSearchUpdateCount(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(SEARCH_TOTAL_TABLE);
    vector<string> clauses;
    clauses.push_back(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_FILE_ID + " = " +
        PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_ID);
    vector<string> clausesTotal;
    clausesTotal.push_back(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_FILE_ID + " = " +
        VISION_TOTAL_TABLE + "." + PhotoColumn::MEDIA_ID);
    vector<string> clausesGeo;
    clausesGeo.push_back(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_LATITUDE + " = " + GEO_KNOWLEDGE_TABLE + "." + LATITUDE);
    clausesGeo.push_back(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_LONGITUDE +
        " = " + GEO_KNOWLEDGE_TABLE + "." + LONGITUDE);
    predicates.InnerJoin(PhotoColumn::PHOTOS_TABLE)->On(clauses);
    predicates.InnerJoin(VISION_TOTAL_TABLE)->On(clausesTotal);
    predicates.LeftOuterJoin(GEO_KNOWLEDGE_TABLE)->On(clausesGeo);
    predicates.GreaterThanOrEqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_FILE_ID, 0)->And()
        ->EqualTo(PhotoColumn::PHOTOS_TABLE + "." + PhotoColumn::MEDIA_TIME_PENDING, 0)->And()
        ->GreaterThan(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_PHOTO_STATUS, 0)->And()
        ->BeginWrap()->EqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_PHOTO_STATUS, SEARCH_UPDATE_STATUS)->Or()
        ->BeginWrap()->EqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_CV_STATUS, SEARCH_UPDATE_STATUS)->And()
        ->EqualTo(VISION_TOTAL_TABLE + "." + FACE, FACE_CLUSTERED)->EndWrap()->Or()
        ->BeginWrap()->EqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_CV_STATUS, 0)->And()
        ->BeginWrap()->NotEqualTo(VISION_TOTAL_TABLE + "." + OCR, 0)->Or()
        ->NotEqualTo(VISION_TOTAL_TABLE + "." + LABEL, 0)->Or()
        ->BeginWrap()->NotEqualTo(VISION_TOTAL_TABLE + "." + FACE, 0)->And()
        ->NotEqualTo(VISION_TOTAL_TABLE + "." + FACE, FACE_RECOGNITION)->And()
        ->NotEqualTo(VISION_TOTAL_TABLE + "." + FACE, FACE_FEATURE)->EndWrap()->EndWrap()->EndWrap()->Or()
        ->BeginWrap()->EqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_GEO_STATUS, 0)->And()
        ->BeginWrap()->NotEqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_LATITUDE, 0)->Or()
        ->NotEqualTo(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_LONGITUDE, 0)->EndWrap()->And()
        ->IsNotNull(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_LATITUDE)->And()
        ->IsNotNull(SEARCH_TOTAL_TABLE + "." + TBL_SEARCH_LONGITUDE)->And()
        ->BeginWrap()->IsNotNull(GEO_KNOWLEDGE_TABLE + "." + LATITUDE)->And()
        ->IsNotNull(GEO_KNOWLEDGE_TABLE + "." + LONGITUDE)->EndWrap()->EndWrap()->EndWrap();
    return QueryCount(rdbStore, predicates);
}

bool HasSearchData(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    int baseCount = GetSearchBaseCount(rdbStore);
    int upateCount = GetSearchUpdateCount(rdbStore);
    MEDIA_INFO_LOG("baseCount:%{public}d, upateCount:%{public}d", baseCount, upateCount);
    return (baseCount + upateCount) > 0;
}

bool HasHighLightData(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    vector<string> clauses;
    clauses.push_back(ANALYSIS_ALBUM_TABLE + "." + ALBUM_ID + " = " +
        HIGHLIGHT_COVER_INFO_TABLE + "." + ALBUM_ID);
    predicates.InnerJoin(HIGHLIGHT_COVER_INFO_TABLE)->On(clauses);
    predicates.EqualTo(ANALYSIS_ALBUM_TABLE + "." + ALBUM_SUBTYPE, to_string(PhotoAlbumSubType::HIGHLIGHT))->And()
        ->NotEqualTo(ANALYSIS_ALBUM_TABLE + "." + PhotoAlbumColumns::ALBUM_COVER_URI,
        HIGHLIGHT_COVER_INFO_TABLE + "." + COVER_KEY);
    int count = QueryCount(rdbStore, predicates);
    MEDIA_INFO_LOG("highligh count:%{public}d", count);
    return (count > 0);
}

bool MediaLibraryRdbUtils::HasDataToAnalysis(const std::shared_ptr<MediaLibraryRdbStore> rdbStore)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "HasDataToAnalysis rdbstore is null");
    bool loc = HasLocationData(rdbStore);
    bool cv = HasCvData(rdbStore);
    bool search = HasSearchData(rdbStore);
    bool highlight = HasHighLightData(rdbStore);
    return (loc || cv || search || highlight);
}

int32_t MediaLibraryRdbUtils::UpdateThumbnailRelatedDataToDefault(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    const int64_t fileId)
{
    int32_t err = -1;
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, err, "RdbStore is null!");

    ValuesBucket values;
    values.PutLong(PhotoColumn::PHOTO_THUMBNAIL_READY, 0);
    values.PutLong(PhotoColumn::PHOTO_THUMBNAIL_VISIBLE, 0);
    values.PutLong(PhotoColumn::PHOTO_LCD_VISIT_TIME, 0);

    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    int32_t changedRows = 0;
    err = rdbStore->Update(changedRows, values, predicates);
    CHECK_AND_PRINT_LOG(err == NativeRdb::E_OK, "RdbStore Update failed! err: %{public}d", err);
    return err;
}

static shared_ptr<NativeRdb::ResultSet> QueryNeedTransformPermission(const shared_ptr<MediaLibraryRdbStore> &store)
{
    NativeRdb::RdbPredicates rdbPredicate(AppUriPermissionColumn::APP_URI_PERMISSION_TABLE);
    vector<string> permissionTypes;
    permissionTypes.emplace_back(to_string(PERSIST_READ_IMAGEVIDEO));
    permissionTypes.emplace_back(to_string(PERSIST_READWRITE_IMAGEVIDEO));
    rdbPredicate.In(AppUriPermissionColumn::PERMISSION_TYPE, permissionTypes);
    rdbPredicate.BeginWrap();
    rdbPredicate.EqualTo(AppUriPermissionColumn::TARGET_TOKENID, "");
    rdbPredicate.Or();
    rdbPredicate.IsNull(AppUriPermissionColumn::TARGET_TOKENID);
    rdbPredicate.EndWrap();
    vector<string> columns{
        AppUriPermissionColumn::APP_ID
    };
    rdbPredicate.GroupBy(columns);
    return store->Query(rdbPredicate, columns);
}

static shared_ptr<NativeRdb::ResultSet> QueryNeedTransformPermission(RdbStore &store)
{
    NativeRdb::RdbPredicates rdbPredicate(AppUriPermissionColumn::APP_URI_PERMISSION_TABLE);
    vector<string> permissionTypes;
    permissionTypes.emplace_back(to_string(PERSIST_READ_IMAGEVIDEO));
    permissionTypes.emplace_back(to_string(PERSIST_READWRITE_IMAGEVIDEO));
    rdbPredicate.In(AppUriPermissionColumn::PERMISSION_TYPE, permissionTypes);
    rdbPredicate.BeginWrap();
    rdbPredicate.EqualTo(AppUriPermissionColumn::TARGET_TOKENID, "");
    rdbPredicate.Or();
    rdbPredicate.IsNull(AppUriPermissionColumn::TARGET_TOKENID);
    rdbPredicate.EndWrap();
    vector<string> columns{
        AppUriPermissionColumn::APP_ID
    };
    rdbPredicate.GroupBy(columns);
    return store.Query(rdbPredicate, columns);
}

static std::map<std::string, int64_t> QueryTokenIdMap(const shared_ptr<NativeRdb::ResultSet> &resultSet)
{
    std::map<std::string, int64_t> appIdTokenIdMap;
    while (resultSet->GoToNextRow() == E_OK) {
        string appId;
        GetStringFromResultSet(resultSet, AppUriPermissionColumn::APP_ID, appId);
        int64_t tokenId;
        CHECK_AND_EXECUTE(!PermissionUtils::GetMainTokenId(appId, tokenId),
            appIdTokenIdMap.emplace(appId, tokenId));
    }
    return appIdTokenIdMap;
}

void MediaLibraryRdbUtils::TransformAppId2TokenId(const shared_ptr<MediaLibraryRdbStore> &store)
{
    MEDIA_INFO_LOG("TransformAppId2TokenId start!");
    auto resultSet = QueryNeedTransformPermission(store);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "TransformAppId2TokenId failed");

    std::map<std::string, int64_t> tokenIdMap = QueryTokenIdMap(resultSet);
    resultSet->Close();
    CHECK_AND_RETURN_WARN_LOG(tokenIdMap.size() != 0, "TransformAppId2TokenId tokenIdMap empty");
    int32_t successCount = 0;
    for (auto &pair : tokenIdMap) {
        NativeRdb::RdbPredicates rdbPredicate(AppUriPermissionColumn::APP_URI_PERMISSION_TABLE);
        vector<string> permissionTypes;
        permissionTypes.emplace_back(to_string(PERSIST_READ_IMAGEVIDEO));
        permissionTypes.emplace_back(to_string(PERSIST_READWRITE_IMAGEVIDEO));
        rdbPredicate.In(AppUriPermissionColumn::PERMISSION_TYPE, permissionTypes);
        rdbPredicate.EqualTo(AppUriPermissionColumn::APP_ID, pair.first);
        rdbPredicate.BeginWrap();
        rdbPredicate.EqualTo(AppUriPermissionColumn::TARGET_TOKENID, "");
        rdbPredicate.Or();
        rdbPredicate.IsNull(AppUriPermissionColumn::TARGET_TOKENID);
        rdbPredicate.EndWrap();
        ValuesBucket refreshValues;
        refreshValues.PutLong(AppUriPermissionColumn::TARGET_TOKENID, pair.second);
        refreshValues.PutLong(AppUriPermissionColumn::SOURCE_TOKENID, pair.second);
        int changeRows = 0;
        CHECK_AND_EXECUTE(store->Update(changeRows, refreshValues, rdbPredicate) != E_OK, successCount++);
    }
    MEDIA_INFO_LOG("TransformAppId2TokenId updatecount:%{public}zu, successcount:%{public}d",
        tokenIdMap.size(), successCount);
}

void MediaLibraryRdbUtils::TransformAppId2TokenId(RdbStore &store)
{
    MEDIA_INFO_LOG("TransformAppId2TokenId start!");
    auto resultSet = QueryNeedTransformPermission(store);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "TransformAppId2TokenId failed");

    std::map<std::string, int64_t> tokenIdMap = QueryTokenIdMap(resultSet);
    resultSet->Close();
    if (tokenIdMap.size() == 0) {
        MEDIA_WARN_LOG("TransformAppId2TokenId tokenIdMap empty");
        return;
    }
    int32_t successCount = 0;
    for (auto &pair : tokenIdMap) {
        NativeRdb::RdbPredicates rdbPredicate(AppUriPermissionColumn::APP_URI_PERMISSION_TABLE);
        vector<string> permissionTypes;
        permissionTypes.emplace_back(to_string(PERSIST_READ_IMAGEVIDEO));
        permissionTypes.emplace_back(to_string(PERSIST_READWRITE_IMAGEVIDEO));
        rdbPredicate.In(AppUriPermissionColumn::PERMISSION_TYPE, permissionTypes);
        rdbPredicate.EqualTo(AppUriPermissionColumn::APP_ID, pair.first);
        rdbPredicate.BeginWrap();
        rdbPredicate.EqualTo(AppUriPermissionColumn::TARGET_TOKENID, "");
        rdbPredicate.Or();
        rdbPredicate.IsNull(AppUriPermissionColumn::TARGET_TOKENID);
        rdbPredicate.EndWrap();
        ValuesBucket refreshValues;
        refreshValues.PutLong(AppUriPermissionColumn::TARGET_TOKENID, pair.second);
        refreshValues.PutLong(AppUriPermissionColumn::SOURCE_TOKENID, pair.second);
        int changeRows = 0;
        CHECK_AND_EXECUTE(store.Update(changeRows, refreshValues, rdbPredicate) != E_OK, successCount++);
    }
    MEDIA_INFO_LOG("TransformAppId2TokenId successcount:%{public}d", successCount);
}

static shared_ptr<NativeRdb::ResultSet> QueryNeedTransformOwnerAppid(RdbStore &store)
{
    NativeRdb::RdbPredicates rdbPredicate(PhotoColumn::PHOTOS_TABLE);
    rdbPredicate.IsNotNull(MediaColumn::MEDIA_OWNER_APPID);
    vector<string> columns{
        MediaColumn::MEDIA_ID,
        MediaColumn::MEDIA_OWNER_APPID,
    };
    return store.Query(rdbPredicate, columns);
}

void MediaLibraryRdbUtils::TransformOwnerAppIdToTokenId(RdbStore &store)
{
    MEDIA_INFO_LOG("TransformOwnerAppId2TokenId start!");
    auto resultSet = QueryNeedTransformOwnerAppid(store);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "TransformOwnerAppId2TokenId failed");
    int32_t successCount = 0;
    std::map<std::string, int64_t> tokenIdMap;
    vector<ValuesBucket> values;
    while (resultSet->GoToNextRow() == E_OK) {
        string appId;
        GetStringFromResultSet(resultSet, MediaColumn::MEDIA_OWNER_APPID, appId);
        int32_t fileId = 0;
        GetIntFromResultSet(resultSet, MediaColumn::MEDIA_ID, fileId);
        if (appId.empty() || fileId == 0) {
            MEDIA_ERR_LOG("failed to get resultset!");
            continue;
        }
        int64_t tokenId = 0;
        if (tokenIdMap.find(appId) != tokenIdMap.end()) {
            tokenId = tokenIdMap[appId];
        } else {
            if (PermissionUtils::GetMainTokenId(appId, tokenId) != E_OK) {
                MEDIA_ERR_LOG("failed to get maintokenId : %{public}s", appId.c_str());
                continue;
            }
            tokenIdMap.emplace(appId, tokenId);
        }
        ValuesBucket insertValue;
        insertValue.PutString(AppUriPermissionColumn::APP_ID, appId);
        insertValue.PutLong(AppUriPermissionColumn::SOURCE_TOKENID, tokenId);
        insertValue.PutLong(AppUriPermissionColumn::TARGET_TOKENID, tokenId);
        insertValue.PutInt(AppUriPermissionColumn::FILE_ID, fileId);
        insertValue.PutInt(AppUriPermissionColumn::URI_TYPE, AppUriPermissionColumn::URI_PHOTO);
        insertValue.PutInt(AppUriPermissionColumn::PERMISSION_TYPE,
            AppUriPermissionColumn::PERMISSION_PERSIST_READ_WRITE);
        insertValue.PutLong(AppUriPermissionColumn::DATE_MODIFIED, MediaFileUtils::UTCTimeMilliSeconds());
        values.push_back(insertValue);
    }
    resultSet->Close();
    if (values.size() > 0) {
        int64_t rowId = 0;
        int32_t ret = store.BatchInsert(rowId, AppUriPermissionColumn::APP_URI_PERMISSION_TABLE, values);
        MEDIA_INFO_LOG("TransformOwnerAppId2TokenId end, rowId : %{public}ld", static_cast<long>(rowId));
    }
}

void MediaLibraryRdbUtils::UpdateSystemAlbumExcludeSource(bool shouldNotify)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Failed to get rdbStore.");
    MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore,
        SYSTEM_ALBUMS, shouldNotify);
}

bool MediaLibraryRdbUtils::AnalyzePhotosData()
{
    shared_ptr<MediaLibraryRdbStore> rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "can not get rdb store, failed to analyze photos data");
    const string analyzePhotosSql = "ANALYZE " + PhotoColumn::PHOTOS_TABLE;
    const string analyzeImageFaceSql = "ANALYZE tab_analysis_image_face";
    MEDIA_INFO_LOG("start analyze photos and tab_analysis_image_face data");
    int32_t ret = rdbStore->ExecuteSql(analyzePhotosSql);
    CHECK_AND_PRINT_LOG(ret == NativeRdb::E_OK, "Failed to execute sql, analyze photos data failed");
    ret = rdbStore->ExecuteSql(analyzeImageFaceSql);
    CHECK_AND_PRINT_LOG(ret == NativeRdb::E_OK, "Failed to execute sql, analyze tab_analysis_image_face data failed");
    MEDIA_INFO_LOG("end analyze photos tab_analysis_image_face data");
    return true;
}

int32_t MediaLibraryRdbUtils::GetUpdateValues(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    UpdateAlbumData &data, ValuesBucket &values, const bool hiddenState)
{
    return SetUpdateValues(rdbStore, data, values, hiddenState);
}

bool MediaLibraryRdbUtils::QueryShootingModeAlbumIdByType(ShootingModeAlbumType type, int32_t& resultAlbumId)
{
    static std::unordered_map<ShootingModeAlbumType, int32_t> SHOOTING_MODE_ALBUM_ID_CACHE_MAP = {
        {ShootingModeAlbumType::PORTRAIT, -1},
        {ShootingModeAlbumType::WIDE_APERTURE, -1},
        {ShootingModeAlbumType::NIGHT_SHOT, -1},
        {ShootingModeAlbumType::MOVING_PICTURE, -1},
        {ShootingModeAlbumType::PRO_PHOTO, -1},
        {ShootingModeAlbumType::SLOW_MOTION, -1},
        {ShootingModeAlbumType::LIGHT_PAINTING, -1},
        {ShootingModeAlbumType::HIGH_PIXEL, -1},
        {ShootingModeAlbumType::SUPER_MACRO, -1},
        {ShootingModeAlbumType::PANORAMA_MODE, -1},
        {ShootingModeAlbumType::BURST_MODE_ALBUM, -1},
        {ShootingModeAlbumType::FRONT_CAMERA_ALBUM, -1},
        {ShootingModeAlbumType::RAW_IMAGE_ALBUM, -1},
        {ShootingModeAlbumType::MP4_3DGS_ALBUM, -1},
        {ShootingModeAlbumType::TIME_LAPSE, -1},
        {ShootingModeAlbumType::QUICK_CAPTURE_ALBUM, -1},
        {ShootingModeAlbumType::CINEMATIC_VIDEO_ALBUM, -1},
    };
    if (SHOOTING_MODE_ALBUM_ID_CACHE_MAP.find(type) == SHOOTING_MODE_ALBUM_ID_CACHE_MAP.end()) {
        MEDIA_ERR_LOG("Shooting mode type %{public}d is not in the map", static_cast<int32_t>(type));
        return false;
    }
    int32_t mappedId = SHOOTING_MODE_ALBUM_ID_CACHE_MAP.at(type);
    if (mappedId <= 0) {
        auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "Failed to get rdbStore.");
        NativeRdb::AbsRdbPredicates predicates = NativeRdb::AbsRdbPredicates(ANALYSIS_ALBUM_TABLE);
        predicates.EqualTo("album_subtype",
            std::to_string(static_cast<int32_t>(PhotoAlbumSubType::SHOOTING_MODE)));
        predicates.EqualTo("album_name", std::to_string(static_cast<int32_t>(type)));
        vector<string> columns = { "album_id" };
        auto resultSet = rdbStore->QueryByStep(predicates, columns);
        CHECK_AND_RETURN_RET_LOG(TryToGoToFirstRow(resultSet), false, "Query album id failed, type: %{public}d",
            static_cast<int32_t>(type));
        mappedId = GetInt32Val("album_id", resultSet);
        SHOOTING_MODE_ALBUM_ID_CACHE_MAP[type] = mappedId;
        resultSet->Close();
    }
    CHECK_AND_RETURN_RET_LOG(mappedId > 0, false, "Invalid id: %{public}d, type: %{public}d",
        mappedId, static_cast<int32_t>(type));
    resultAlbumId = mappedId;
    return true;
}

bool MediaLibraryRdbUtils::QueryAllShootingModeAlbumIds(vector<int32_t>& albumIds)
{
    for (int32_t i = static_cast<int32_t>(ShootingModeAlbumType::START);
        i <= static_cast<int32_t>(ShootingModeAlbumType::END); ++i) {
        ShootingModeAlbumType type = static_cast<ShootingModeAlbumType>(i);
        int32_t albumId = -1;
        CHECK_AND_RETURN_RET_LOG(QueryShootingModeAlbumIdByType(type, albumId), false,
            "Failed to query shooting mode album id, type is %{public}d", static_cast<int32_t>(type));
        albumIds.push_back(albumId);
    }
    return true;
}

int32_t MediaLibraryRdbUtils::GetAlbumIdBySubType(PhotoAlbumSubType subtype)
{
    if (subType2AlbumIdMap.empty()) {
        auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "Failed to get rdbStore");
        auto albumResult = GetSystemAlbum(rdbStore, SYSTEM_ALBUMS, PHOTO_ALBUM_INFO_COLUMNS);
        CHECK_AND_RETURN_RET_LOG(albumResult != nullptr, E_ERR, "album result is null");
        while (albumResult->GoToNextRow() == E_OK) {
            auto albumId = GetAlbumId(albumResult);
            auto albumSubtype = static_cast<PhotoAlbumSubType>(GetAlbumSubType(albumResult));
            subType2AlbumIdMap.insert_or_assign(albumSubtype, albumId);
        }
        albumResult->Close();
    }
    auto iter = subType2AlbumIdMap.find(subtype);
    if (iter == subType2AlbumIdMap.end()) {
        MEDIA_ERR_LOG("no subtype[%{public}d] albumId", subtype);
        return E_ERR;
    }
    return iter->second;
}

bool MediaLibraryRdbUtils::ExecuteDatabaseQuickCheck(const shared_ptr<MediaLibraryRdbStore> &rdbStore)
{
    MEDIA_INFO_LOG("Start ExecuteDatabaseQuickChecky");
    string checkSql = "PRAGMA " + INTEGRITY_CHECK_COLUMN;
    vector<string> selectionArgs;
    auto resultSet = rdbStore->QuerySql(checkSql, selectionArgs);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG ("Check database failed");
        if (resultSet != nullptr) {
            resultSet->Close();
        }
        return false;
    }
    std::string result = GetStringVal(INTEGRITY_CHECK_COLUMN, resultSet);
    MEDIA_INFO_LOG("Check db integrity: %{public}s", result.c_str());
    resultSet->Close();
    return result == DB_INTEGRITY_CHECK;
}

void MediaLibraryRdbUtils::UpdateAnalysisAlbumByCoverUri(
    const std::shared_ptr<MediaLibraryRdbStore>& rdbStore, const string& fileId)
{
    MEDIA_INFO_LOG("Start UpdateAnalysisAlbumByCoverUri");
    std::vector<std::string> updateAlbumIds;
    vector<string> columns = {PhotoAlbumColumns::ALBUM_ID, PhotoAlbumColumns::ALBUM_COVER_URI};
    vector<string> tempAlbumId = {};
    shared_ptr<ResultSet> resultSet = GetAnalysisAlbum(rdbStore, tempAlbumId, columns);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "resultSet is nullptr");
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        int32_t curAlbumId = GetAlbumId(resultSet);
        string coverUri = GetAlbumCover(resultSet, PhotoAlbumColumns::ALBUM_COVER_URI);
        string coverId = GetPhotoId(coverUri);
        MEDIA_INFO_LOG("UpdateAnalysisAlbumByCoverUri curAlbumId: %{public}d, coverId: %{public}s, fileId: %{public}s",
            curAlbumId, coverId.c_str(), fileId.c_str());
        if (coverId == fileId) {
            updateAlbumIds.push_back(to_string(curAlbumId));
        }
    }
    resultSet->Close();

    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.In(PhotoAlbumColumns::ALBUM_ID, updateAlbumIds);
    ValuesBucket values;
    values.PutInt(IS_COVER_SATISFIED, IS_COVER_SATISFIED_FIVE);
    int32_t updateCount = 0;
    int32_t updateRet = rdbStore->Update(updateCount, values, predicates);
    MEDIA_INFO_LOG("UpdateAnalysisAlbumByCoverUri updateRet: %{public}d, updateCount: %{public}d",
        updateRet, updateCount);
}

static int32_t UpdateCommonAlbumCoverIfNeeded(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    UpdateAlbumData &data, const bool hiddenState, AccurateRefresh::AlbumAccurateRefresh &albumRefresh)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateCommonAlbumCoverIfNeeded");
    AccurateRefresh::AlbumRefreshTimestampRecord refreshRecord(data.albumId, hiddenState);
    ValuesBucket values;
    int err = MediaLibraryRdbUtils::SetUpdateCoverValues(data, values, hiddenState);
    CHECK_AND_RETURN_RET_LOG(err >= 0, err,
        "Failed to set update values when updating albums, album id: %{public}d, hidden state: %{public}d",
        data.albumId, hiddenState ? 1 : 0);
    if (values.IsEmpty()) {
        refreshRecord.ClearRecord();
        return E_SUCCESS;
    }

    RdbPredicates predicates(PhotoAlbumColumns::TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, to_string(data.albumId));
    predicates.BeginWrap();
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, to_string(PhotoAlbumSubType::USER_GENERIC));
    predicates.Or();
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_SUBTYPE, to_string(PhotoAlbumSubType::SOURCE_GENERIC));
    predicates.EndWrap();
    int32_t changedRows = 0;
    err = albumRefresh.Update(changedRows, values, predicates);
    CHECK_AND_RETURN_RET_LOG(err == NativeRdb::E_OK, err,
        "Failed to update album count and cover! album id: %{public}d, hidden state: %{public}d",
            data.albumId, hiddenState ? 1 : 0);
    data.hasChanged = true;
    refreshRecord.RefreshAlbumEnd();
    return E_SUCCESS;
}

void MediaLibraryRdbUtils::UpdateCommonAlbumCover(const shared_ptr<MediaLibraryRdbStore> rdbStore,
    const vector<string> &albumIds, bool shouldNotify, bool shouldUpdateDateModified)
{
    MediaLibraryTracer tracer;
    tracer.Start("UpdateCommonAlbumCover");

    auto albumResult = GetCommonAlbum(rdbStore, albumIds, PHOTO_ALBUM_INFO_COLUMNS);
    CHECK_AND_RETURN_LOG(albumResult != nullptr, "album result is null");
    vector<UpdateAlbumData> datas = GetPhotoAlbumDataInfo(albumResult, shouldNotify, shouldUpdateDateModified);
    albumResult->Close();

    ForEachRow(rdbStore, datas, false, UpdateCommonAlbumCoverIfNeeded);
}

// 合并相同 groupTag 的人像/合影/宠物相册的 delta 与 oldAlbumCount;
// delta 按 groupTag 聚合后回填一致; 同一 groupTag 下旧机各相册 count 是分片统计, 需累加后统一赋值,
// 保证最终写入新机房时各相册 count 一致。
static void MergeMergedPortraitAlbumDelta(std::unordered_map<int32_t, AlbumDuplicateInfo> &albumDuplicateInfoMap)
{
    auto isMergedPortrait = [](const AlbumDuplicateInfo &info) {
        return (info.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::PORTRAIT) ||
                info.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::GROUP_PHOTO) ||
                info.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO) ||
                info.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::PET_GROUP_PHOTO) ||
                info.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::PET)) &&
               !info.groupTag.empty();
    };
    // 按 groupTag 聚合所有人像/合影/宠物相册的 delta 与 oldAlbumCount
    std::unordered_map<std::string, int32_t> mergedDeltaByGroupTag;
    std::unordered_map<std::string, int32_t> mergedOldCloudCountByGroupTag;
    std::unordered_map<std::string, int32_t> mergedNewCloudCountByGroupTag;
    for (const auto &pair : albumDuplicateInfoMap) {
        if (isMergedPortrait(pair.second)) {
            mergedDeltaByGroupTag[pair.second.groupTag] += pair.second.delta;
            mergedOldCloudCountByGroupTag[pair.second.groupTag] += pair.second.oldCloudCount;
            mergedNewCloudCountByGroupTag[pair.second.groupTag] += pair.second.newCloudCount;
        }
    }
    // 将聚合后的 delta 与 oldAlbumCount 回填到同一 groupTag 下的各相册，保证一致
    for (auto &pair : albumDuplicateInfoMap) {
        if (!isMergedPortrait(pair.second)) {
            continue;
        }
        auto deltaIt = mergedDeltaByGroupTag.find(pair.second.groupTag);
        auto oldCountIt = mergedOldCloudCountByGroupTag.find(pair.second.groupTag);
        auto newCountIt = mergedNewCloudCountByGroupTag.find(pair.second.groupTag);
        if (deltaIt == mergedDeltaByGroupTag.end() || oldCountIt == mergedOldCloudCountByGroupTag.end() ||
            newCountIt == mergedNewCloudCountByGroupTag.end()) {
            continue;
        }
        pair.second.delta = deltaIt->second;
        pair.second.oldCloudCount = oldCountIt->second;
        pair.second.newCloudCount = newCountIt->second;
    }
}

void MediaLibraryRdbUtils::UpdateAlbumCountFromDuplicateInfo(
    std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    std::unordered_map<int32_t, AlbumDuplicateInfo> &albumDuplicateInfoMap)
{
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get rdbstore, try again!");
        rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr,
            "Fatal error! Failed to get rdbstore, new cloud data is not processed!!");
    }
 
    if (albumDuplicateInfoMap.empty()) {
        return;
    }
    // 合并相同 groupTag 的人像/合影相册 delta，确保同一 groupTag 下各相册 delta 一致
    MergeMergedPortraitAlbumDelta(albumDuplicateInfoMap);
 
    // 构建批量更新数据：newAlbumId -> (oldAlbumCount + newAlbumCount + delta)
    // 注意：albumDuplicateInfoMap 的 key 是 oldAlbumId，更新新机库需使用 albumInfo.newAlbumId
    std::vector<std::pair<int32_t, int32_t>> albumCountPairs;
    for (const auto &pair : albumDuplicateInfoMap) {
        int32_t totalCount = pair.second.oldAlbumCount + pair.second.newAlbumCount +
            pair.second.delta - pair.second.oldCloudCount;
        albumCountPairs.push_back({pair.second.newAlbumId, totalCount});
    }
 
    if (albumCountPairs.empty()) {
        return;
    }

    // 使用 CASE WHEN 批量更新SQL，每批处理1000条记录
    const int32_t BATCH_SIZE = 1000;
    for (size_t i = 0; i < albumCountPairs.size(); i += BATCH_SIZE) {
        auto batchBegin = albumCountPairs.begin() + i;
        auto batchEnd = (i + BATCH_SIZE < albumCountPairs.size()) ?
                        (albumCountPairs.begin() + i + BATCH_SIZE) : albumCountPairs.end();
 
        // 构建 CASE WHEN 批量更新SQL，更新 AnalysisAlbum 表
        std::string updateSql = "UPDATE AnalysisAlbum SET count = CASE album_id ";
        std::string albumIdsStr;
        for (auto it = batchBegin; it != batchEnd; ++it) {
            updateSql += "WHEN " + std::to_string(it->first) + " THEN " + std::to_string(it->second) + " ";
            if (it != batchBegin) {
                albumIdsStr += ",";
            }
            albumIdsStr += std::to_string(it->first);
        }
        updateSql += "END WHERE album_id IN (" + albumIdsStr + ")";
 
        int32_t ret = rdbStore->ExecuteSql(updateSql);
        if (ret != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("Failed to update album count, ret: %{public}d", ret);
        }
    }
    MEDIA_INFO_LOG("UpdateAlbumCountFromDuplicateInfo updated %{public}zu albums",
        albumCountPairs.size());
}
 
// 根据 fileId 查询新机 Photos 表，构建该资产的 coverUri
static std::string QueryPhotoUriById(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore,
    const std::string &fileId)
{
    if (fileId.empty()) {
        return "";
    }
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    auto resultSet = rdbStore->Query(predicates, {
        MediaColumn::MEDIA_FILE_PATH, MediaColumn::MEDIA_NAME
    });
    if (resultSet == nullptr || resultSet->GoToNextRow() != NativeRdb::E_OK) {
        if (resultSet != nullptr) {
            resultSet->Close();
        }
        return "";
    }
    std::string filePath = GetStringValFromColumn(resultSet, MediaColumn::MEDIA_FILE_PATH);
    std::string displayName = GetStringValFromColumn(resultSet, MediaColumn::MEDIA_NAME);
    resultSet->Close();
    std::string extraUri = MediaFileUtils::GetExtraUri(displayName, filePath);
    return MediaFileUtils::GetUriByExtrConditions(PhotoColumn::PHOTO_URI_PREFIX, fileId, extraUri);
}
 
// 针对单个相册重新选择封面的简化实现，只复用封面查询逻辑
static void UpdateOneAnalysisAlbumCover(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore,
    int32_t albumId)
{
    // 查询相册信息和 subtype
    RdbPredicates predicates(ANALYSIS_ALBUM_TABLE);
    predicates.EqualTo(PhotoAlbumColumns::ALBUM_ID, std::to_string(albumId));
    auto resultSet = rdbStore->Query(predicates, {
        PhotoAlbumColumns::ALBUM_ID,
        PhotoAlbumColumns::ALBUM_SUBTYPE,
        PhotoAlbumColumns::ALBUM_NAME,
        PhotoAlbumColumns::ALBUM_COVER_URI
    });
 
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("Failed to query album %{public}d for cover re-select", albumId);
        return;
    }
 
    if (resultSet->GoToNextRow() != NativeRdb::E_OK) {
        resultSet->Close();
        return;
    }
 
    int32_t albumSubtype = GetIntValFromColumn(resultSet, PhotoAlbumColumns::ALBUM_SUBTYPE);
    std::string albumName = GetStringValFromColumn(resultSet, PhotoAlbumColumns::ALBUM_NAME);
    std::string oldCoverUri = GetStringValFromColumn(resultSet, PhotoAlbumColumns::ALBUM_COVER_URI);
    resultSet->Close();
 
    // 根据 subtype 选择不同的封面查询函数
    std::string newCoverUri;
    auto subtype = static_cast<PhotoAlbumSubType>(albumSubtype);
 
    if (subtype == PhotoAlbumSubType::PORTRAIT || subtype == PhotoAlbumSubType::GROUP_PHOTO) {
        // PORTRAIT 与 GROUP_PHOTO（人人合影）复用人像封面查询，与全量刷新路径保持一致
        auto coverResult = MediaLibraryRdbUtils::QueryPortraitAlbumCover(rdbStore, std::to_string(albumId));
        if (coverResult != nullptr) {
            newCoverUri = MediaLibraryRdbUtils::GetCover(coverResult);
            coverResult->Close();
        }
    } else if (subtype == PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO) {
        // 人宠合影使用专属封面查询
        auto coverResult = MediaLibraryRdbUtils::QueryHumanPetGroupPhotoAlbumCover(rdbStore,
            std::to_string(albumId));
        if (coverResult != nullptr) {
            newCoverUri = MediaLibraryRdbUtils::GetCover(coverResult);
            coverResult->Close();
        }
    } else if (subtype == PhotoAlbumSubType::PET || subtype == PhotoAlbumSubType::PET_GROUP_PHOTO) {
        // PET 与宠宠合影复用宠物封面查询，与全量刷新路径保持一致
        auto coverResult = MediaLibraryRdbUtils::QueryPetAlbumCover(rdbStore, std::to_string(albumId));
        if (coverResult != nullptr) {
            newCoverUri = MediaLibraryRdbUtils::GetCover(coverResult);
            coverResult->Close();
        }
    } else {
        // 其他智慧相册（地理位置、拍摄时间等）使用通用的封面查询逻辑
        UpdateAlbumData data;
        data.albumId = albumId;
        data.albumSubtype = albumSubtype;
        data.albumName = albumName;
        data.hasChanged = false;
 
        std::vector<std::string> columns = {
            CONST_MEDIA_COLUMN_COUNT_1, PhotoColumn::MEDIA_ID,
            PhotoColumn::MEDIA_FILE_PATH, PhotoColumn::MEDIA_NAME,
            PhotoColumn::PHOTO_HIDDEN_TIME,
            PhotoColumn::MEDIA_DATE_ADDED,
            PhotoColumn::MEDIA_DATE_TAKEN
        };
 
        RdbPredicates coverPredicates(PhotoColumn::PHOTOS_TABLE);
        MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(data, coverPredicates, false, true);
        MediaLibraryRdbUtils::DetermineQueryOrder(coverPredicates, data, false, columns);
        coverPredicates.Limit(1);
 
        auto coverResult = QueryGoToFirst(rdbStore, coverPredicates, columns);
        if (coverResult != nullptr) {
            newCoverUri = MediaLibraryRdbUtils::GetCover(coverResult);
            coverResult->Close();
        }
    }
 
    // 如果获取到新封面，更新到数据库
    if (!newCoverUri.empty()) {
        const std::string updateSql = "UPDATE AnalysisAlbum SET cover_uri = '" + newCoverUri +
            "' WHERE album_id = " + std::to_string(albumId);
        int32_t ret = rdbStore->ExecuteSql(updateSql);
        if (ret != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("Failed to update cover for album %{public}d, ret: %{public}d", albumId, ret);
        } else {
            MEDIA_INFO_LOG("Successfully re-selected cover for album %{public}d, new cover: %{public}s",
                albumId, newCoverUri.c_str());
        }
    } else {
        MEDIA_WARN_LOG("Failed to get new cover for album %{public}d", albumId);
    }
}
 
void MediaLibraryRdbUtils::UpdateAnalysisAlbumCoverFromDuplicateInfo(
    std::shared_ptr<MediaLibraryRdbStore> rdbStore,
    const std::unordered_map<int32_t, AlbumDuplicateInfo> &albumDuplicateInfoMap)
{
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get rdbstore, try again!");
        rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
        CHECK_AND_RETURN_LOG(rdbStore != nullptr,
            "Fatal error! Failed to get rdbstore, new cloud data is not processed!!");
    }
 
    if (albumDuplicateInfoMap.empty()) {
        return;
    }
 
    // 构建需要刷新封面的相册列表：newAlbumId -> oldCoverUri
    // 刷新条件：isSame == true && 旧机封面是用户手工设置的 && 新机封面不是用户手工设置的
    std::vector<std::tuple<int32_t, std::string, int32_t>> albumsToUpdate;
    std::vector<int32_t> albumsNeedReSelect; // 需要重新选择封面的相册 ID 列表
 
    // 注意：albumDuplicateInfoMap 的 key 是 oldAlbumId，刷新新机库需使用 albumInfo.newAlbumId
    for (const auto &pair : albumDuplicateInfoMap) {
        const auto &albumInfo = pair.second;
        int32_t newAlbumId = albumInfo.newAlbumId;
        const auto subtype = static_cast<PhotoAlbumSubType>(pair.second.albumSubtype);
        // 检查新机封面资产 fileId 是否有效
        if (albumInfo.newCoverId == 0) {
            // 新机封面 fileId 无效（克隆失败或未匹配），需要重新选择
            albumsNeedReSelect.push_back(newAlbumId);
            continue;
        }

        std::string coverId = std::to_string(albumInfo.newCoverId);
        bool isCoverValid = IsCoverValid(rdbStore, std::to_string(newAlbumId), coverId, subtype);

        if (albumInfo.isSame) {
            // 新旧机重复相册：判断刷新条件是旧机封面是用户手工设置的 && 新机封面不是
            if ((albumInfo.oldIsCoverSatisfied && !albumInfo.newIsCoverSatisfied) || albumInfo.newAlbumCount == 0) {
                if (isCoverValid) {
                    // 封面可用，用新机 fileId 构建新 coverUri
                    std::string newCoverUri = QueryPhotoUriById(rdbStore, coverId);
                    if (!newCoverUri.empty()) {
                        albumsToUpdate.push_back({newAlbumId, newCoverUri, albumInfo.oldIsCoverSatisfiedVal});
                    } else {
                        MEDIA_WARN_LOG("Failed to query new cover uri for album %{public}d, need re-select",
                            newAlbumId);
                        albumsNeedReSelect.push_back(newAlbumId);
                    }
                } else {
                    // 封面不可用（重复资产在新机不可见，或克隆失败），需要重新选择
                    MEDIA_INFO_LOG("Cover asset %{public}s is not valid for album %{public}d, need re-select",
                        coverId.c_str(), newAlbumId);
                    albumsNeedReSelect.push_back(newAlbumId);
                }
            }
        } else {
            // 仅旧机有相册（非重复）：用旧机封面 fileId 映射到新机后设置封面
            if (isCoverValid) {
                std::string newCoverUri = QueryPhotoUriById(rdbStore, coverId);
                if (!newCoverUri.empty()) {
                    albumsToUpdate.push_back({newAlbumId, newCoverUri, albumInfo.oldIsCoverSatisfiedVal});
                } else {
                    MEDIA_WARN_LOG("Failed to query new cover uri for only-old album %{public}d, need re-select",
                        newAlbumId);
                    albumsNeedReSelect.push_back(newAlbumId);
                }
            } else {
                MEDIA_INFO_LOG("Cover asset %{public}s is not valid for only-old album %{public}d, need re-select",
                    coverId.c_str(), newAlbumId);
                albumsNeedReSelect.push_back(newAlbumId);
            }
        }
    }
 
    // 批量更新可直接使用旧封面的相册
    if (!albumsToUpdate.empty()) {
        const int32_t BATCH_SIZE = 100;
        for (size_t i = 0; i < albumsToUpdate.size(); i += BATCH_SIZE) {
            auto batchBegin = albumsToUpdate.begin() + i;
            auto batchEnd = (i + BATCH_SIZE < albumsToUpdate.size()) ?
                            (albumsToUpdate.begin() + i + BATCH_SIZE) : albumsToUpdate.end();
 
            std::string updateSql = "UPDATE AnalysisAlbum SET cover_uri = CASE album_id ";
            std::string isCoverSatisfiedSql = ", is_cover_satisfied = CASE album_id ";
            std::string albumIdsStr;
            for (auto it = batchBegin; it != batchEnd; ++it) {
                updateSql += "WHEN " + std::to_string(std::get<0>(*it)) + " THEN '" + std::get<1>(*it) + "' ";
                isCoverSatisfiedSql += "WHEN " + std::to_string(std::get<0>(*it)) + " THEN " +
                    std::to_string(std::get<2>(*it)) + " ";
                if (it != batchBegin) {
                    albumIdsStr += ",";
                }
                albumIdsStr += std::to_string(std::get<0>(*it));
            }
            updateSql += "END" + isCoverSatisfiedSql + "END WHERE album_id IN (" + albumIdsStr + ")";
 
            int32_t ret = rdbStore->ExecuteSql(updateSql);
            if (ret != NativeRdb::E_OK) {
                MEDIA_ERR_LOG("Failed to update album cover, ret: %{public}d", ret);
            }
        }
        MEDIA_INFO_LOG("UpdateAnalysisAlbumCoverFromDuplicateInfo directly updated %{public}zu albums",
            albumsToUpdate.size());
    }
 
    // 对于需要重新选择封面的相册，调用现有刷新逻辑
    if (!albumsNeedReSelect.empty()) {
        MEDIA_INFO_LOG("UpdateAnalysisAlbumCoverFromDuplicateInfo need re-select cover for %{public}zu albums",
            albumsNeedReSelect.size());
        // 调用现有的 UpdateAnalysisAlbumInternal 逻辑重新选择封面
        // 这里复用已有的刷新逻辑，根据 subtype 调用不同的处理函数
        for (int32_t albumId : albumsNeedReSelect) {
            UpdateOneAnalysisAlbumCover(rdbStore, albumId);
        }
    }
}
} // namespace OHOS::Media
// LCOV_EXCL_STOP
