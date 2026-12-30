/*
 * Copyright (C) 2021 Huawei Device Co., Ltd.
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
#define MLOG_TAG "Scanner"

#include <unordered_set>

#include "media_scanner_db.h"

#include "media_error_column.h"
#include "media_file_utils.h"
#include "media_string_utils.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_unistore_manager.h"
#include "result_set_utils.h"
#include "userfilemgr_uri.h"
#include "post_event_utils.h"
#include "photo_file_utils.h"
#include "media_audio_column.h"
#include "media_values_bucket_utils.h"
#include "moving_photo_file_utils.h"
#include "scanner_utils.h"
#include "media_path_utils.h"

namespace OHOS {
namespace Media {
using namespace std;
using namespace OHOS::NativeRdb;
using namespace OHOS::DataShare;

MediaScannerDb::MediaScannerDb() {}

unique_ptr<MediaScannerDb> MediaScannerDb::GetDatabaseInstance()
{
    unique_ptr<MediaScannerDb> database = make_unique<MediaScannerDb>();
    return database;
}

void MediaScannerDb::SetRdbHelper(void)
{
}

#ifdef MEDIALIBRARY_COMPATIBILITY
static inline void SetVirtualPath(const Metadata &metadata, ValuesBucket &values)
{
    string relativePath = metadata.GetRelativePath();
    string displayName = metadata.GetFileName();
    string virtualPath = (relativePath.back() == '/' ? relativePath : relativePath + "/") + displayName;
    values.PutString(MediaColumn::MEDIA_VIRTUAL_PATH, virtualPath);
}
#endif

static inline void SetRemainFileMetadataApi9(const Metadata &metadata, ValuesBucket &values)
{
    values.PutString(CONST_MEDIA_DATA_DB_AUDIO_ALBUM, metadata.GetAlbum());
    values.PutString(CONST_MEDIA_DATA_DB_ARTIST, metadata.GetFileArtist());
    values.PutInt(CONST_MEDIA_DATA_DB_HEIGHT, metadata.GetFileHeight());
    values.PutInt(CONST_MEDIA_DATA_DB_WIDTH, metadata.GetFileWidth());
    values.PutInt(CONST_MEDIA_DATA_DB_ORIENTATION, metadata.GetOrientation());
    values.PutString(CONST_MEDIA_DATA_DB_BUCKET_NAME, metadata.GetAlbumName());
    values.PutInt(CONST_MEDIA_DATA_DB_PARENT_ID, metadata.GetParentId());
    values.PutInt(CONST_MEDIA_DATA_DB_BUCKET_ID, metadata.GetParentId());
    if (metadata.HasLatitude()) {
        values.PutDouble(CONST_MEDIA_DATA_DB_LATITUDE, metadata.GetLatitude());
    } else {
        values.PutNull(CONST_MEDIA_DATA_DB_LATITUDE);
    }
    if (metadata.HasLongitude()) {
        values.PutDouble(CONST_MEDIA_DATA_DB_LONGITUDE, metadata.GetLongitude());
    } else {
        values.PutNull(CONST_MEDIA_DATA_DB_LONGITUDE);
    }
}

static void SetValuesFromMetaDataAndType(const Metadata &metadata, ValuesBucket &values, MediaType mediaType,
    const string &tableName)
{
#ifdef MEDIALIBRARY_COMPATIBILITY
    if (mediaType == MediaType::MEDIA_TYPE_IMAGE || mediaType == MEDIA_TYPE_VIDEO) {
        if (tableName == CONST_MEDIALIBRARY_TABLE) {
            SetRemainFileMetadataApi9(metadata, values);
        } else {
            values.PutInt(CONST_MEDIA_DATA_DB_HEIGHT, metadata.GetFileHeight());
            values.PutInt(CONST_MEDIA_DATA_DB_WIDTH, metadata.GetFileWidth());
            values.PutInt(CONST_MEDIA_DATA_DB_ORIENTATION, metadata.GetOrientation());
            if (metadata.HasLatitude()) {
                values.PutDouble(CONST_MEDIA_DATA_DB_LATITUDE, metadata.GetLatitude());
            } else {
                values.PutNull(CONST_MEDIA_DATA_DB_LATITUDE);
            }
            if (metadata.HasLongitude()) {
                values.PutDouble(CONST_MEDIA_DATA_DB_LONGITUDE, metadata.GetLongitude());
            } else {
                values.PutNull(CONST_MEDIA_DATA_DB_LONGITUDE);
            }
            SetVirtualPath(metadata, values);
            if (metadata.GetPhotoSubType() != 0) {
                values.PutInt(PhotoColumn::PHOTO_SUBTYPE, metadata.GetPhotoSubType());
            }
        }
    } else if (mediaType == MediaType::MEDIA_TYPE_AUDIO) {
        if (tableName == CONST_MEDIALIBRARY_TABLE) {
            SetRemainFileMetadataApi9(metadata, values);
        } else {
            values.PutString(CONST_MEDIA_DATA_DB_AUDIO_ALBUM, metadata.GetAlbum());
            values.PutString(CONST_MEDIA_DATA_DB_ARTIST, metadata.GetFileArtist());
            SetVirtualPath(metadata, values);
        }
    } else {
        SetRemainFileMetadataApi9(metadata, values);
    }
#else
    SetRemainFileMetadataApi9(metadata, values);
#endif
}

static void InsertDateAdded(const Metadata &metadata, ValuesBucket &outValues)
{
    int64_t dateAdded = metadata.GetFileDateAdded();
    if (dateAdded == 0) {
        int64_t dateTaken = metadata.GetDateTaken();
        if (dateTaken == 0) {
            int64_t dateModified = metadata.GetFileDateModified();
            if (dateModified == 0) {
                dateAdded = MediaFileUtils::UTCTimeMilliSeconds();
                MEDIA_WARN_LOG("Invalid dateAdded time, use current time instead: %{public}lld",
                    static_cast<long long>(dateAdded));
            } else {
                dateAdded = dateModified;
                MEDIA_WARN_LOG("Invalid dateAdded time, use dateModified instead: %{public}lld",
                    static_cast<long long>(dateAdded));
            }
        } else {
            dateAdded = dateTaken;
            MEDIA_WARN_LOG("Invalid dateAdded time, use dateTaken instead: %{public}lld",
                static_cast<long long>(dateAdded));
        }
    }
    outValues.PutLong(MediaColumn::MEDIA_DATE_ADDED, dateAdded);

    MediaType type = metadata.GetFileMediaType();
    if (type == MEDIA_TYPE_PHOTO || type == MEDIA_TYPE_IMAGE || type == MEDIA_TYPE_VIDEO) {
        int64_t valueBucketDateAdded{};
        MediaValuesBucketUtils::GetLong(outValues, MediaColumn::MEDIA_DATE_ADDED, valueBucketDateAdded);
        const auto [dateAddedYear, dateAddedMonth, dateAddedDay] =
            PhotoFileUtils::ConstructDateAddedDateParts(valueBucketDateAdded);
        outValues.Put(PhotoColumn::PHOTO_DATE_ADDED_YEAR, dateAddedYear);
        outValues.Put(PhotoColumn::PHOTO_DATE_ADDED_MONTH, dateAddedMonth);
        outValues.Put(PhotoColumn::PHOTO_DATE_ADDED_DAY, dateAddedDay);
    }
}

static inline void HandleDateAdded(const Metadata &metadata, const bool isInsert, ValuesBucket &outValues)
{
    if (isInsert) {
        InsertDateAdded(metadata, outValues);
    }
}

static void HandleDetailTimeAndYearMonthDay(const Metadata &metadata, ValuesBucket &outValues)
{
    MediaType type = metadata.GetFileMediaType();
    if ((type != MEDIA_TYPE_PHOTO) && (type != MEDIA_TYPE_IMAGE) && (type != MEDIA_TYPE_VIDEO)) {
        return;
    }
    string detailTime = metadata.GetDetailTime();
    if (detailTime.empty()) {
        int64_t dateTaken = metadata.GetDateTaken() / MSEC_TO_SEC;
        detailTime = MediaFileUtils::StrCreateTime(PhotoColumn::PHOTO_DETAIL_TIME_FORMAT, dateTaken);
    }
    outValues.Put(PhotoColumn::PHOTO_DETAIL_TIME, detailTime);

    auto const [dateYear, dateMonth, dateDay] = PhotoFileUtils::ExtractYearMonthDay(detailTime);
    outValues.Put(PhotoColumn::PHOTO_DATE_YEAR, dateYear);
    outValues.Put(PhotoColumn::PHOTO_DATE_MONTH, dateMonth);
    outValues.Put(PhotoColumn::PHOTO_DATE_DAY, dateDay);
}

static void HandleSetLivePhoto4dStatus(const Metadata &metadata, ValuesBucket &outValues)
{
    string filePath = metadata.GetFilePath();
    string extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(filePath);
    if (extraDataPath.empty()) {
        MEDIA_INFO_LOG("livephoto4d:get extraDataPath failed");
        return;
    }

    uint32_t version = 0;
    MovingPhotoFileUtils::GetExtraDataVersion(extraDataPath, version);
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_LOG(rdbStore != nullptr, "Failed to get rdbStore.");
    int32_t fileId = metadata.GetFileId();
    string sql = " SELECT " + PhotoColumn::PHOTO_EDIT_TIME + "," + PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS +
        " FROM " + PhotoColumn::PHOTOS_TABLE + " WHERE " +
        PhotoColumn::MEDIA_TYPE + " = " + to_string(static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE)) + " AND " +
        PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS + " < " +
        to_string(static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D)) + " AND " +
        PhotoColumn::MEDIA_ID + " = " + to_string(fileId);
    shared_ptr<NativeRdb::ResultSet> resultSet = rdbStore->QuerySql(sql);
    CHECK_AND_RETURN_LOG(resultSet != nullptr, "livephoto4d:failed to query photo.");
    if (resultSet->GoToNextRow() != NativeRdb::E_OK) {
        return;
    }

    if (version == LIVE_PHOTO_4D_VERSION) {
        MEDIA_INFO_LOG("livephoto4d:set to LIVEPHOTO_4D, fileId:%{public}d", fileId);
        outValues.Put(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
            static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LIVEPHOTO_4D));
        return;
    }

    int64_t editTime = GetInt64Val(PhotoColumn::PHOTO_EDIT_TIME, resultSet);
    CHECK_AND_RETURN_INFO_LOG(editTime != 0,
        "livephoto4d:non-v8 non-edited asset, return, fileId:%{public}d", fileId);

    MEDIA_INFO_LOG("livephoto4d:reset status to 0, fileId:%{public}d", fileId);
    outValues.Put(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
        static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED));
}

static void SetValuesFromMetaDataApi9(const Metadata &metadata, ValuesBucket &values, bool isInsert,
    const string &table)
{
    MediaType mediaType = metadata.GetFileMediaType();
    values.PutString(CONST_MEDIA_DATA_DB_FILE_PATH, metadata.GetFilePath());
    values.PutString(CONST_MEDIA_DATA_DB_RELATIVE_PATH, metadata.GetRelativePath());
    values.PutString(CONST_MEDIA_DATA_DB_MIME_TYPE, metadata.GetFileMimeType());
    values.PutInt(CONST_MEDIA_DATA_DB_MEDIA_TYPE, mediaType);
    values.PutString(CONST_MEDIA_DATA_DB_NAME, metadata.GetFileName());
    values.PutString(CONST_MEDIA_DATA_DB_TITLE, metadata.GetFileTitle());
    values.PutLong(CONST_MEDIA_DATA_DB_SIZE, metadata.GetFileSize());
    values.PutLong(CONST_MEDIA_DATA_DB_DATE_MODIFIED, metadata.GetFileDateModified());
    values.PutInt(CONST_MEDIA_DATA_DB_DURATION, metadata.GetFileDuration());
    values.PutLong(CONST_MEDIA_DATA_DB_DATE_TAKEN, metadata.GetDateTaken());
    values.PutLong(CONST_MEDIA_DATA_DB_TIME_PENDING, 0);

    SetValuesFromMetaDataAndType(metadata, values, mediaType, table);
    HandleDateAdded(metadata, isInsert, values);
    HandleDetailTimeAndYearMonthDay(metadata, values);
    HandleSetLivePhoto4dStatus(metadata, values);
}

static void HandleMovingPhotoDirty(const Metadata &metadata, ValuesBucket &values)
{
    if (metadata.GetPhotoSubType() != static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
        metadata.GetDirty() != -1) {
        return;
    }

    if (metadata.GetPhotoQuality() != static_cast<int32_t>(MultiStagesPhotoQuality::FULL)) {
        MEDIA_DEBUG_LOG("moving photo is not high-quality");
        return;
    }

    if (metadata.GetIsTemp() != 0) {
        MEDIA_DEBUG_LOG("moving photo is temp, not saved");
        return;
    }

    string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(metadata.GetFilePath());
    size_t videoSize = 0;
    if (!MediaFileUtils::GetFileSize(videoPath, videoSize) || videoSize == 0) {
        MEDIA_DEBUG_LOG("video of moving photo cannot upload");
        return;
    }

    string oriVideoPath = MediaFileUtils::GetOriMovingPhotoVideoPath(metadata.GetFilePath());
    size_t oriVideoSize = 0;
    if (!MediaFileUtils::GetFileSize(oriVideoPath, oriVideoSize) || oriVideoSize == 0) {
        MEDIA_DEBUG_LOG("origin video of moving photo cannot upload");
        return;
    }
    values.PutInt(PhotoColumn::PHOTO_DIRTY, static_cast<int32_t>(DirtyTypes::TYPE_NEW));
}

static void HandleMovingPhoto(const Metadata &metadata, ValuesBucket &values)
{
    if (metadata.GetPhotoSubType() == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO)) {
        values.PutInt(PhotoColumn::PHOTO_IS_RECTIFICATION_COVER, 1);
    }
    HandleMovingPhotoDirty(metadata, values);
}

// 电影模式V2资产的shooting_mode相关字段由相机侧写入（AddPhotoProxy/UpdatePhotoProxy），
// 扫描器解析视频元数据为空时会覆盖，因此对V2资产跳过这两个字段的更新
// 注意：values.Delete仅从本次UPDATE的SET子句移除该列，不修改数据库已有值
static bool IsCinematicVideoV2Asset(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore, int32_t fileId)
{
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, false, "rdbStore is nullptr when query subtype");
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    std::vector<std::string> columns = { PhotoColumn::PHOTO_SUBTYPE };
    auto resultSet = rdbStore->Query(predicates, columns);
    CHECK_AND_RETURN_RET_LOG(resultSet != nullptr, false, "query subtype failed, fileId: %{public}d", fileId);
    bool isCinematicVideoV2 = false;
    if (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        isCinematicVideoV2 = GetInt32Val(PhotoColumn::PHOTO_SUBTYPE, resultSet) ==
            static_cast<int32_t>(PhotoSubType::CINEMATIC_VIDEO_V2);
    }
    resultSet->Close();

    return isCinematicVideoV2;
}

static void SetPhotoLocationValues(const Metadata &metadata, ValuesBucket &values)
{
    if (metadata.HasLongitude()) {
        values.PutDouble(PhotoColumn::PHOTO_LONGITUDE, metadata.GetLongitude());
    } else {
        values.PutNull(PhotoColumn::PHOTO_LONGITUDE);
    }
    if (metadata.HasLatitude()) {
        values.PutDouble(PhotoColumn::PHOTO_LATITUDE, metadata.GetLatitude());
    } else {
        values.PutNull(PhotoColumn::PHOTO_LATITUDE);
    }
}

static void SetImageVideoValuesFromMetaDataApi10(const Metadata &metadata, ValuesBucket &values, bool isInsert,
    bool skipPhoto)
{
    values.PutString(PhotoColumn::PHOTO_MEDIA_SUFFIX, ScannerUtils::GetFileExtension(metadata.GetFileName()));
    // 层2 透传 Put（metadata_fields.h 清单），新增清单字段扫描落库自动覆盖。
    // 跳过表（跳过原因逐字段说明）：
    static const std::unordered_set<std::string> configSkipColumns = {
        PhotoColumn::PHOTO_MEDIA_SUFFIX,  // 双源：由文件名推导 GetFileExtension(GetFileName())，非 fileExt_ 直取
        PhotoColumn::PHOTO_ASPECT_RATIO,  // 重算：CalculateAspectRatio(height, width)，非 aspectRatio_ 直取
        PhotoColumn::PHOTO_USER_COMMENT,  // 条件：仅 skipPhoto 且非空时写入
        PhotoColumn::PHOTO_LONGITUDE,     // PutNull：无值 PutNull（UPDATE 清旧值），不同于循环"无值不 Put"，见 SetPhotoLocationValues
        PhotoColumn::PHOTO_LATITUDE,      // PutNull：同 PHOTO_LONGITUDE
    };
    for (const auto &entry : Metadata::GetConfigFieldGetters()) {
        // HasColumn 守卫：已存在列跳过，保持与改造前类型化 PutXXX 一致的首写生效
        if (configSkipColumns.count(entry.column) > 0 || values.HasColumn(entry.column)) {
            continue;
        }
        // 可选字段无值不 Put（无值走 PutNull 路径的列已在跳过表，见 SetPhotoLocationValues）
        NativeRdb::ValueObject configValue;
        if (entry.get(metadata, configValue, false)) {
            values.Put(entry.column, configValue);
        }
    }
    if (metadata.GetFileWidth() <= 0 || metadata.GetFileHeight() <= 0) {
        MEDIA_WARN_LOG("WritePhotoSize [ScannerDb] fileId=%{public}d, width=%{public}d, height=%{public}d",
            metadata.GetFileId(), metadata.GetFileWidth(), metadata.GetFileHeight());
    }
    double aspectRatio =
        MediaFileUtils::CalculateAspectRatio(metadata.GetFileHeight(), metadata.GetFileWidth());
    values.PutDouble(PhotoColumn::PHOTO_ASPECT_RATIO, aspectRatio);
    values.PutInt(PhotoColumn::PHOTO_ORIENTATION, metadata.GetOrientation());
    values.PutInt(PhotoColumn::PHOTO_EXIF_ROTATE, metadata.GetExifRotate());
    SetPhotoLocationValues(metadata, values);
    if (skipPhoto && !metadata.GetUserComment().empty()) {
        values.PutString(PhotoColumn::PHOTO_USER_COMMENT, metadata.GetUserComment());
    }
    values.PutLong(PhotoColumn::PHOTO_LAST_VISIT_TIME, metadata.GetLastVisitTime());
    values.PutLong(PhotoColumn::PHOTO_COVER_POSITION, metadata.GetCoverPosition());
    values.PutString(PhotoColumn::PHOTO_DETAIL_TIME, metadata.GetDetailTime());
    values.PutLong(PhotoColumn::PHOTO_META_DATE_MODIFIED, MediaFileUtils::UTCTimeMilliSeconds());
    values.PutInt(PhotoColumn::IS_STYLE_PHOTO, metadata.GetIsStylePhoto());
    values.PutString(PhotoColumn::MEDIA_MIME_TYPE, metadata.GetFileMimeType());
    if (metadata.GetPhotoSubType() != 0) {
        values.PutInt(PhotoColumn::PHOTO_SUBTYPE, metadata.GetPhotoSubType());
        HandleMovingPhoto(metadata, values);
    }
    if (metadata.GetLocalAssetSize() != 0) {
        values.PutLong(PhotoColumn::LOCAL_ASSET_SIZE, metadata.GetLocalAssetSize());
    }
    values.PutInt(PhotoColumn::PHOTO_NEED_THUMBNAIL, metadata.GetNeedThumbnail());
    MEDIA_INFO_LOG("MediaScannerDb height: %{public}d, width: %{public}d.",
        metadata.GetFileHeight(), metadata.GetFileWidth());
}

static void SetValuesFromMetaDataApi10(const Metadata &metadata, ValuesBucket &values, bool isInsert,
    bool skipPhoto = true)
{
    MEDIA_INFO_LOG("isInsert: %{public}d, skipPhoto: %{public}d.", isInsert, skipPhoto);
    MediaType mediaType = metadata.GetFileMediaType();

    values.PutString(MediaColumn::MEDIA_FILE_PATH, metadata.GetFilePath());
    values.PutInt(MediaColumn::MEDIA_TYPE, mediaType);
    if (skipPhoto) {
        values.PutString(MediaColumn::MEDIA_NAME, metadata.GetFileName());
        values.PutString(MediaColumn::MEDIA_TITLE, metadata.GetFileTitle());
    }

    values.PutLong(MediaColumn::MEDIA_SIZE, metadata.GetFileSize());
    if (metadata.GetFileDateModified() != 0) {
        values.PutLong(MediaColumn::MEDIA_DATE_MODIFIED, metadata.GetFileDateModified());
    }
    values.PutInt(MediaColumn::MEDIA_DURATION, metadata.GetFileDuration());
    values.PutLong(MediaColumn::MEDIA_DATE_TAKEN, metadata.GetDateTaken());
    values.PutLong(MediaColumn::MEDIA_TIME_PENDING, 0);

    if (mediaType == MediaType::MEDIA_TYPE_IMAGE || mediaType == MEDIA_TYPE_VIDEO) {
        SetImageVideoValuesFromMetaDataApi10(metadata, values, isInsert, skipPhoto);
    } else if (mediaType == MediaType::MEDIA_TYPE_AUDIO) {
        values.PutString(AudioColumn::AUDIO_ALBUM, metadata.GetAlbum());
        values.PutString(AudioColumn::AUDIO_ARTIST, metadata.GetFileArtist());
    }

    HandleDateAdded(metadata, isInsert, values);
    HandleDetailTimeAndYearMonthDay(metadata, values);
    HandleSetLivePhoto4dStatus(metadata, values);
}

static void GetTableNameByPath(int32_t mediaType, string &tableName, const string &path = "")
{
    if (!path.empty() && MediaFileUtils::IsFileTablePath(path)) {
        tableName = CONST_MEDIALIBRARY_TABLE;
        return;
    }
    switch (mediaType) {
        case MediaType::MEDIA_TYPE_IMAGE:
        case MediaType::MEDIA_TYPE_VIDEO: {
            tableName = PhotoColumn::PHOTOS_TABLE;
            break;
        }
        case MediaType::MEDIA_TYPE_AUDIO: {
            tableName = AudioColumn::AUDIOS_TABLE;
            break;
        }
        default: {
            tableName = CONST_MEDIALIBRARY_TABLE;
            break;
        }
    }
}

bool MediaScannerDb::InsertData(ValuesBucket values, const string &tableName, int64_t &rowNum,
    shared_ptr<AccurateRefresh::AssetAccurateRefresh> refresh)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("MediaDataAbility Insert functionality rdbStore is null");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return false;
    }

    int32_t result = -1;
    if (refresh != nullptr) {
        refresh->Init();
        result = refresh->Insert(rowNum, tableName, values);
    } else {
        result = rdbStore->Insert(rowNum, tableName, values);
    }
    if (rowNum <= 0) {
        MEDIA_ERR_LOG("MediaDataAbility Insert functionality is failed, rowNum %{public}ld", (long)rowNum);
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__},
            {KEY_ERR_CODE, static_cast<int32_t>(rowNum)}, {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return false;
    }

    if (result != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("MediaDataAbility Insert functionality is failed, return %{public}d", result);
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, result},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return false;
    }

    return true;
}

string MediaScannerDb::InsertMetadata(const Metadata &metadata, string &tableName, MediaLibraryApi api,
    shared_ptr<AccurateRefresh::AssetAccurateRefresh> refresh)
{
    MediaType mediaType = metadata.GetFileMediaType();
    string mediaTypeUri;
    ValuesBucket values;
    if (api == MediaLibraryApi::API_10) {
        mediaTypeUri = MediaFileUtils::GetMediaTypeUriV10(mediaType);
    } else {
        mediaTypeUri = MediaFileUtils::GetMediaTypeUri(mediaType);
#ifdef MEDIALIBRARY_COMPATIBILITY
        if ((mediaType != MediaType::MEDIA_TYPE_IMAGE) && (mediaType != MediaType::MEDIA_TYPE_VIDEO) &&
            (mediaType != MediaType::MEDIA_TYPE_AUDIO)) {
            values.PutString(CONST_MEDIA_DATA_DB_URI, mediaTypeUri);
        }
#else
        values.PutString(CONST_MEDIA_DATA_DB_URI, mediaTypeUri);
#endif
    }

    tableName = CONST_MEDIALIBRARY_TABLE;
    if (api == MediaLibraryApi::API_10) {
        SetValuesFromMetaDataApi10(metadata, values, true, true);
        GetTableNameByPath(mediaType, tableName);
    } else {
#ifdef MEDIALIBRARY_COMPATIBILITY
        GetTableNameByPath(mediaType, tableName, metadata.GetFilePath());
#endif
        SetValuesFromMetaDataApi9(metadata, values, true, tableName);
    }

    int64_t rowNum = 0;
    if (!InsertData(values, tableName, rowNum, refresh)) {
        return "";
    }

    if (mediaTypeUri.empty()) {
        return "";
    }
    if (api == MediaLibraryApi::API_10) {
        return MediaFileUtils::GetUriByExtrConditions(mediaTypeUri + "/", to_string(rowNum),
            MediaFileUtils::GetExtraUri(metadata.GetFileName(), metadata.GetFilePath())) + "?api_version=10";
    }
    return MediaFileUtils::GetUriByExtrConditions(mediaTypeUri + "/", to_string(rowNum));
}

static inline void GetUriStringInUpdate(MediaType mediaType, MediaLibraryApi api, string &mediaTypeUri,
    ValuesBucket &values)
{
    if (api == MediaLibraryApi::API_10) {
        mediaTypeUri = MediaFileUtils::GetMediaTypeUriV10(mediaType);
    } else {
        mediaTypeUri = MediaFileUtils::GetMediaTypeUri(mediaType);
#ifdef MEDIALIBRARY_COMPATIBILITY
        if ((mediaType != MediaType::MEDIA_TYPE_IMAGE) && (mediaType != MediaType::MEDIA_TYPE_VIDEO) &&
            (mediaType != MediaType::MEDIA_TYPE_AUDIO)) {
            values.PutString(CONST_MEDIA_DATA_DB_URI, mediaTypeUri);
        }
#else
        values.PutString(CONST_MEDIA_DATA_DB_URI, mediaTypeUri);
#endif
    }
}

/**
 * @brief Update single metadata in the media database
 *
 * @param metadata The metadata object which has the information about the file
 * @return string The mediatypeUri corresponding to the given metadata
 */
string MediaScannerDb::UpdateMetadata(const Metadata &metadata, string &tableName, MediaLibraryApi api, bool skipPhoto,
    shared_ptr<AccurateRefresh::AssetAccurateRefresh> refresh)
{
    int32_t updateCount(0);
    ValuesBucket values;
    string whereClause = string(CONST_MEDIA_DATA_DB_ID) + " = ?";
    vector<string> whereArgs = { to_string(metadata.GetFileId()) };
    MediaType mediaType = metadata.GetFileMediaType();
    string mediaTypeUri;
    GetUriStringInUpdate(mediaType, api, mediaTypeUri, values);

    tableName = CONST_MEDIALIBRARY_TABLE;
    if (api == MediaLibraryApi::API_10) {
        SetValuesFromMetaDataApi10(metadata, values, false, skipPhoto);
        GetTableNameByPath(mediaType, tableName);
    } else {
#ifdef MEDIALIBRARY_COMPATIBILITY
        GetTableNameByPath(mediaType, tableName, metadata.GetFilePath());
#endif
        SetValuesFromMetaDataApi9(metadata, values, false, tableName);
    }

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, "", "rdbStore is nullptr");

    if (tableName == PhotoColumn::PHOTOS_TABLE && IsCinematicVideoV2Asset(rdbStore, metadata.GetFileId())) {
        // 电影模式V2的shooting_mode由相机侧写入，扫描器解析视频元数据为空时会覆盖，跳过这两个字段
        values.Delete(PhotoColumn::PHOTO_SHOOTING_MODE);
        values.Delete(PhotoColumn::PHOTO_SHOOTING_MODE_TAG);
        MEDIA_INFO_LOG("skip update shooting mode fields for cinematic video v2, fileId: %{public}d",
            metadata.GetFileId());
    }

    int32_t result = -1;
    if (refresh != nullptr && tableName == PhotoColumn::PHOTOS_TABLE) {
        result = refresh->Update(updateCount, tableName, values, whereClause, whereArgs);
    } else {
        result = rdbStore->Update(updateCount, tableName, values, whereClause, whereArgs);
    }
    if (result != NativeRdb::E_OK || updateCount <= 0) {
        MEDIA_ERR_LOG("Update operation failed. Result %{public}d. Updated %{public}d", result, updateCount);
        if (result != NativeRdb::E_OK) {
            VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, result},
                {KEY_OPT_TYPE, OptType::SCAN}};
            PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        }
        if (updateCount <= 0) {
            VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, updateCount},
                {KEY_OPT_TYPE, OptType::SCAN}};
            PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        }
        return "";
    }

    CHECK_AND_RETURN_RET(!mediaTypeUri.empty(), "");
    CHECK_AND_RETURN_RET(api != MediaLibraryApi::API_10, MakeFileUri(mediaTypeUri, metadata));
    return MediaFileUtils::GetUriByExtrConditions(mediaTypeUri + "/", to_string(metadata.GetFileId()));
}

/**
 * @brief Deletes particular entry in database based on row id
 *
 * @param idList The list of IDs to be deleted from the media db
 * @return bool Status of the delete operation
 */
bool MediaScannerDb::DeleteMetadata(const vector<string> &idList, const string &tableName)
{
    if (idList.size() == 0) {
        MEDIA_ERR_LOG("to-deleted idList size equals to 0");
        return false;
    }

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        MEDIA_ERR_LOG("rdbStore is nullptr");
        return false;
    }

    NativeRdb::RdbPredicates rdbPredicate(tableName);
    rdbPredicate.In(CONST_MEDIA_DATA_DB_ID, idList);
    int32_t ret = rdbStore->Delete(rdbPredicate);
    return ret == static_cast<int32_t>(idList.size());
}

static OperationObject GetOprnObjectFromPath(const string &path)
{
    std::string cloudFilesDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES);
    const map<string, OperationObject> oprnMap = {
        { cloudFilesDir + PHOTO_BUCKET, OperationObject::FILESYSTEM_PHOTO },
        { cloudFilesDir + AUDIO_BUCKET, OperationObject::FILESYSTEM_AUDIO },
#ifdef MEDIALIBRARY_COMPATIBILITY
        { cloudFilesDir + PIC_DIR_VALUES, OperationObject::FILESYSTEM_PHOTO },
        { cloudFilesDir + AUDIO_DIR_VALUES, OperationObject::FILESYSTEM_AUDIO },
        { cloudFilesDir + VIDEO_DIR_VALUES, OperationObject::FILESYSTEM_PHOTO },
        { cloudFilesDir + CAMERA_DIR_VALUES, OperationObject::FILESYSTEM_PHOTO }
#endif
    };

    for (const auto &iter : oprnMap) {
        if (path.find(iter.first) != string::npos) {
            return iter.second;
        }
    }
    return OperationObject::FILESYSTEM_ASSET;
}

static void GetQueryParamsByPath(const string &path, MediaLibraryApi api, vector<string> &columns,
    OperationObject &oprnObject, string &whereClause)
{
    oprnObject = GetOprnObjectFromPath(path);
    if (api == MediaLibraryApi::API_10) {
        whereClause = MediaColumn::MEDIA_FILE_PATH + " = ?";
        if (oprnObject == OperationObject::FILESYSTEM_PHOTO) {
            columns = {
                MediaColumn::MEDIA_ID, MediaColumn::MEDIA_SIZE, MediaColumn::MEDIA_DATE_MODIFIED,
                MediaColumn::MEDIA_NAME, PhotoColumn::PHOTO_ORIENTATION, MediaColumn::MEDIA_TIME_PENDING,
                MediaColumn::MEDIA_DATE_ADDED, PhotoColumn::PHOTO_DATE_DAY, MediaColumn::MEDIA_OWNER_PACKAGE,
                PhotoColumn::PHOTO_SUBTYPE, PhotoColumn::PHOTO_IS_TEMP, PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
                PhotoColumn::PHOTO_DIRTY, PhotoColumn::PHOTO_QUALITY, MediaColumn::MEDIA_DATE_TAKEN,
                PhotoColumn::PHOTO_BURST_COVER_LEVEL, PhotoColumn::PHOTO_OWNER_ALBUM_ID,
                PhotoColumn::PHOTO_FILE_SOURCE_TYPE, PhotoColumn::PHOTO_VIDEO_MODE,
                PhotoColumn::PHOTO_NEED_THUMBNAIL, PhotoColumn::PHOTO_DETAIL_TIME,
                PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER,
            };
        } else if (oprnObject == OperationObject::FILESYSTEM_AUDIO) {
            columns = {
                MediaColumn::MEDIA_ID, MediaColumn::MEDIA_SIZE, MediaColumn::MEDIA_DATE_MODIFIED,
                MediaColumn::MEDIA_NAME, MediaColumn::MEDIA_TIME_PENDING
            };
        }
    } else {
        if (oprnObject == OperationObject::FILESYSTEM_PHOTO) {
            whereClause = MediaColumn::MEDIA_FILE_PATH + " = ?";
            columns = {
                MediaColumn::MEDIA_ID, MediaColumn::MEDIA_SIZE, MediaColumn::MEDIA_DATE_MODIFIED,
                MediaColumn::MEDIA_NAME, PhotoColumn::PHOTO_ORIENTATION, MediaColumn::MEDIA_TIME_PENDING,
                MediaColumn::MEDIA_DATE_ADDED, PhotoColumn::PHOTO_DATE_DAY, MediaColumn::MEDIA_OWNER_PACKAGE
            };
        } else if (oprnObject == OperationObject::FILESYSTEM_AUDIO) {
            whereClause = MediaColumn::MEDIA_FILE_PATH + " = ?";
            columns = {
                MediaColumn::MEDIA_ID, MediaColumn::MEDIA_SIZE, MediaColumn::MEDIA_DATE_MODIFIED,
                MediaColumn::MEDIA_NAME, MediaColumn::MEDIA_TIME_PENDING
            };
        } else {
            whereClause = string(CONST_MEDIA_DATA_DB_FILE_PATH) + " = ? And " + CONST_MEDIA_DATA_DB_IS_TRASH + " = ? ";
            columns = {
                CONST_MEDIA_DATA_DB_ID, CONST_MEDIA_DATA_DB_SIZE, CONST_MEDIA_DATA_DB_DATE_MODIFIED,
                CONST_MEDIA_DATA_DB_NAME, CONST_MEDIA_DATA_DB_ORIENTATION, CONST_MEDIA_DATA_DB_RECYCLE_PATH
            };
        }
    }
}

int32_t MediaScannerDb::GetFileSet(MediaLibraryCommand &cmd, const vector<string> &columns,
    shared_ptr<NativeRdb::ResultSet> &resultSet)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_RDB},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_RDB;
    }
    resultSet = rdbStore->Query(cmd, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("return nullptr when query rdb");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_RDB},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_RDB;
    }

    int32_t rowCount = 0;
    int32_t ret = resultSet->GetRowCount(rowCount);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("failed to get row count");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_RDB;
    }

    if (rowCount == 0) {
        return E_OK;
    }

    ret = resultSet->GoToFirstRow();
    if (ret != NativeRdb::E_OK) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        MEDIA_ERR_LOG("failed to go to first row");
        return E_RDB;
    }
    return E_OK;
}

/**
 * @brief Get date modified, id, size and name info for a file
 *
 * @param path The file path for which to obtain the latest modification info from the db
 * @return unique_ptr<Metadata> The metadata object representing the latest info for the given filepath
 */
int32_t MediaScannerDb::GetFileBasicInfo(const string &path, unique_ptr<Metadata> &ptr, MediaLibraryApi api,
    int32_t fileId)
{
    vector<string> columns;
    string whereClause;
    OperationObject oprnObject = OperationObject::FILESYSTEM_ASSET;
    GetQueryParamsByPath(path, api, columns, oprnObject, whereClause);

    vector<string> args;
    if (oprnObject == OperationObject::FILESYSTEM_PHOTO || oprnObject == OperationObject::FILESYSTEM_AUDIO) {
        if (fileId > 0) {
            whereClause = MediaColumn::MEDIA_ID + " = ? ";
            args = { to_string(fileId) };
        } else {
            args = { path };
        }
    } else {
        args = { path, to_string(NOT_TRASHED) };
    }

    MediaLibraryCommand cmd(oprnObject, OperationType::QUERY, api);
    cmd.GetAbsRdbPredicates()->SetWhereClause(whereClause);
    cmd.GetAbsRdbPredicates()->SetWhereArgs(args);

    shared_ptr<NativeRdb::ResultSet> resultSet;
    int32_t ret = GetFileSet(cmd, columns, resultSet);
    if (ret != E_OK) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return ret;
    }
    ptr->SetTableName(cmd.GetTableName());

    return FillMetadata(resultSet, ptr);
}

static void PreparePredicatesAndColumns(const string &path, const string &tableName, const string &whitePath,
    AbsRdbPredicates &predicates, vector<string> &columns)
{
    string querySql;
    vector<string> args;
    if (whitePath.empty()) {
        if (tableName == CONST_MEDIALIBRARY_TABLE) {
            querySql = string(CONST_MEDIA_DATA_DB_FILE_PATH) + " LIKE ? AND " + CONST_MEDIA_DATA_DB_IS_TRASH + " = ? ";
            args = { path.back() != '/' ? path + "/%" : path + "%", to_string(NOT_TRASHED) };
            columns = { CONST_MEDIA_DATA_DB_ID, CONST_MEDIA_DATA_DB_MEDIA_TYPE, CONST_MEDIA_DATA_DB_RECYCLE_PATH };
        } else {
            querySql = string(CONST_MEDIA_DATA_DB_FILE_PATH) + " LIKE ? AND " +
                MediaColumn::MEDIA_TIME_PENDING + " <> ? ";
            args= { path.back() != '/' ? path + "/%" : path + "%", to_string(UNCREATE_FILE_TIMEPENDING) };
            columns = { CONST_MEDIA_DATA_DB_ID, CONST_MEDIA_DATA_DB_MEDIA_TYPE };
        }
    } else {
        if (tableName == CONST_MEDIALIBRARY_TABLE) {
            querySql = string(CONST_MEDIA_DATA_DB_FILE_PATH) + " LIKE ? AND " +
                CONST_MEDIA_DATA_DB_FILE_PATH + " NOT LIKE ? AND " + CONST_MEDIA_DATA_DB_IS_TRASH + " = ? ";
            args = { path.back() != '/' ? path + "/%" : path + "%",
            whitePath.back() != '/' ? whitePath + "/%" : whitePath + "%", to_string(NOT_TRASHED) };
            columns = { CONST_MEDIA_DATA_DB_ID, CONST_MEDIA_DATA_DB_MEDIA_TYPE, CONST_MEDIA_DATA_DB_RECYCLE_PATH };
        } else {
            querySql = string(CONST_MEDIA_DATA_DB_FILE_PATH) + " LIKE ? AND " +
                CONST_MEDIA_DATA_DB_FILE_PATH + " NOT LIKE ? AND " + MediaColumn::MEDIA_TIME_PENDING + " <> ? ";
            args= { path.back() != '/' ? path + "/%" : path + "%",
                whitePath.back() != '/' ? whitePath + "/%" : whitePath + "%", to_string(UNCREATE_FILE_TIMEPENDING) };
            columns = { CONST_MEDIA_DATA_DB_ID, CONST_MEDIA_DATA_DB_MEDIA_TYPE };
        }
    }

    predicates.SetWhereClause(querySql);
    predicates.SetWhereArgs(args);
}

/**
 * @brief Get the list of all IDs corresponding to given path
 *
 * @param path The path from which to obtain the list of child IDs
 * @return unordered_map<int32_t, MediaType> The list of IDS along with mediaType information
 */
unordered_map<int32_t, MediaType> MediaScannerDb::GetIdsFromFilePath(const string &path, const string &tableName,
    const string &whitePath)
{
    unordered_map<int32_t, MediaType> idMap = {};
    AbsRdbPredicates predicates(tableName);
    vector<string> columns;
    PreparePredicatesAndColumns(path, tableName, whitePath, predicates, columns);

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return idMap;
    }
    auto resultSet = rdbStore->Query(predicates, columns);
    if (resultSet == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return idMap;
    }

    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        if (tableName == CONST_MEDIALIBRARY_TABLE) {
            string recyclePath = GetStringVal(CONST_MEDIA_DATA_DB_RECYCLE_PATH, resultSet);
            if (!recyclePath.empty()) {
                continue;
            }
        }
        int32_t id = GetInt32Val(CONST_MEDIA_DATA_DB_ID, resultSet);
        int32_t mediaType = GetInt32Val(CONST_MEDIA_DATA_DB_MEDIA_TYPE, resultSet);
        idMap.emplace(make_pair(id, static_cast<MediaType>(mediaType)));
    }
    return idMap;
}

string MediaScannerDb::GetFileDBUriFromPath(const string &path)
{
    string uri;

    vector<string> columns = {};
    columns.push_back(CONST_MEDIA_DATA_DB_URI);

    DataShare::DataSharePredicates predicates;
    predicates.SetWhereClause(string(CONST_MEDIA_DATA_DB_FILE_PATH) + " = ? AND " +
        CONST_MEDIA_DATA_DB_IS_TRASH + " = ?");
    vector<string> args = { path, to_string(NOT_TRASHED) };
    predicates.SetWhereArgs(args);

    Uri queryUri(MEDIALIBRARY_DATA_URI);
    MediaLibraryCommand cmd(queryUri, OperationType::QUERY);
    int errCode = 0;
    auto resultSet = MediaLibraryDataManager::GetInstance()->QueryRdb(cmd, columns, predicates, errCode);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("No result found for this path");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return uri;
    }
    auto ret = resultSet->GoToFirstRow();
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Get data error for this path");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return uri;
    }

    int32_t intValue(0);
    int32_t columnIndex(0);
    resultSet->GetColumnIndex(CONST_MEDIA_DATA_DB_ID, columnIndex);
    resultSet->GetInt(columnIndex, intValue);
    uri = MEDIALIBRARY_DATA_URI + "/" + to_string(intValue);
    return uri;
}

int32_t MediaScannerDb::GetIdFromPath(const string &path)
{
    int32_t id = UNKNOWN_ID;
    int32_t columnIndex = -1;

    DataShare::DataSharePredicates predicates;
    predicates.SetWhereClause(string(CONST_MEDIA_DATA_DB_FILE_PATH) + " = ? AND " +
        CONST_MEDIA_DATA_DB_IS_TRASH + " = ?");
    vector<string> args = { path, to_string(NOT_TRASHED) };
    predicates.SetWhereArgs(args);

    Uri uri(MEDIALIBRARY_DATA_URI);
    MediaLibraryCommand cmd(uri, OperationType::QUERY);
    vector<string> columns = {CONST_MEDIA_DATA_DB_ID};
    int errCode = 0;
    auto resultSet = MediaLibraryDataManager::GetInstance()->QueryRdb(cmd, columns, predicates, errCode);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("No data found for the given path %{private}s", path.c_str());
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return id;
    }
    auto ret = resultSet->GoToFirstRow();
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Get data for the given path %{private}s error", path.c_str());
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return id;
    }

    resultSet->GetColumnIndex(CONST_MEDIA_DATA_DB_ID, columnIndex);
    resultSet->GetInt(columnIndex, id);

    return id;
}

int32_t MediaScannerDb::ReadAlbums(const string &path, unordered_map<string, Metadata> &albumMap)
{
    if ((path + "/").find(MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES)) != 0) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_INVALID_ARGUMENTS},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_INVALID_ARGUMENTS;
    }

    AbsRdbPredicates predicates(CONST_MEDIALIBRARY_TABLE);
    string queryCmd = string(CONST_MEDIA_DATA_DB_MEDIA_TYPE) + " = ? AND " +
        CONST_MEDIA_DATA_DB_FILE_PATH + " like ? AND " + CONST_MEDIA_DATA_DB_IS_TRASH + " = ?";
    string queryPath = path.back() != '/' ? path + "/%" : path + "%";
    vector<string> args = { to_string(MediaType::MEDIA_TYPE_ALBUM), queryPath, to_string(NOT_TRASHED) };
    predicates.SetWhereClause(queryCmd);
    predicates.SetWhereArgs(args);
    vector<string> columns = {CONST_MEDIA_DATA_DB_ID, CONST_MEDIA_DATA_DB_FILE_PATH, CONST_MEDIA_DATA_DB_DATE_MODIFIED};

    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_HAS_DB_ERROR;
    }
    auto resultSet = rdbStore->Query(predicates, columns);
    if (resultSet == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_HAS_DB_ERROR;
    }

    albumMap.clear();
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        Metadata metadata;
        int32_t intValue = GetInt32Val(CONST_MEDIA_DATA_DB_ID, resultSet);
        metadata.SetFileId(intValue);
        string strValue = GetStringVal(CONST_MEDIA_DATA_DB_FILE_PATH, resultSet);
        metadata.SetFilePath(strValue);
        int64_t dateModified = GetInt64Val(CONST_MEDIA_DATA_DB_DATE_MODIFIED, resultSet);
        metadata.SetFileDateModified(dateModified);
        albumMap.insert(make_pair(strValue, metadata));
    }

    return E_OK;
}

int32_t MediaScannerDb::InsertAlbum(const Metadata &metadata)
{
    int32_t id = 0;

    string tableName;
    string uri = InsertMetadata(metadata, tableName);
    if (MediaStringUtils::ConvertToInt(MediaFileUtils::GetIdFromUri(uri), id)) {
        if (id <= 0) {
            MEDIA_ERR_LOG("invalid uri %{private}s", MediaFileUtils::DesensitizeUri(uri).c_str());
            return E_ERR;
        }
        return id;
    }
    return E_ERR;
}

int32_t MediaScannerDb::UpdateAlbum(const Metadata &metadata)
{
    int32_t id = 0;

    string tableName;
    string uri = UpdateMetadata(metadata, tableName);
    if (MediaStringUtils::ConvertToInt(MediaFileUtils::GetIdFromUri(uri), id)) {
        if (id <= 0) {
            MEDIA_ERR_LOG("invalid uri %{private}s", MediaFileUtils::DesensitizeUri(uri).c_str());
            return E_ERR;
        }
        return id;
    }
    return E_ERR;
}

void MediaScannerDb::NotifyDatabaseChange(const MediaType mediaType)
{
    string notifyUri = MediaFileUtils::GetMediaTypeUri(mediaType);
    Uri uri(notifyUri);

    MediaLibraryDataManager::GetInstance()->NotifyChange(uri);
}

void MediaScannerDb::ExtractMetaFromColumn(const shared_ptr<NativeRdb::ResultSet> &resultSet,
                                           unique_ptr<Metadata> &metadata, const std::string &col)
{
    ResultSetDataType dataType = ResultSetDataType::TYPE_NULL;
    Metadata::MetadataFnPtr requestFunc = nullptr;
    // static 共享表（全实例恒等只读，构造零插入）
    auto itr = Metadata::memberFuncMap_.find(col);
    if (itr != Metadata::memberFuncMap_.end()) {
        dataType = itr->second.first;
        requestFunc = itr->second.second;
    } else {
        MEDIA_ERR_LOG("invalid column name %{private}s", col.c_str());
        return;
    }

    std::variant<int32_t, std::string, int64_t, double> data =
        ResultSetUtils::GetValFromColumn<const shared_ptr<NativeRdb::ResultSet>>(col, resultSet, dataType);

    // Use the function pointer from map and pass data to fn ptr
    if (requestFunc != nullptr) {
        (metadata.get()->*requestFunc)(data);
    }
}

int32_t MediaScannerDb::FillMetadata(const shared_ptr<NativeRdb::ResultSet> &resultSet,
    unique_ptr<Metadata> &ptr)
{
    std::vector<std::string> columnNames;
    int32_t err = resultSet->GetAllColumnNames(columnNames);
    if (err != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("failed to get all column names");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, err},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_RDB;
    }

    for (const auto &col : columnNames) {
        ExtractMetaFromColumn(resultSet, ptr, col);
    }

    return E_OK;
}

int32_t MediaScannerDb::RecordError(const std::string &err)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        MEDIA_ERR_LOG("rdbStore is nullptr");
        return E_ERR;
    }

    ValuesBucket valuesBucket;
    valuesBucket.PutString(MEDIA_DATA_ERROR, err);
    int64_t outRowId = -1;
    int32_t ret = rdbStore->Insert(outRowId, MEDIALIBRARY_ERROR_TABLE, valuesBucket);
    if (ret) {
        MEDIA_ERR_LOG("rdb insert err %{public}d", ret);
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_ERR;
    }

    return E_OK;
}

std::set<std::string> MediaScannerDb::ReadError()
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("rdbStore is nullptr");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return {};
    }

    AbsRdbPredicates predicates(MEDIALIBRARY_ERROR_TABLE);
    vector<string> columns = { MEDIA_DATA_ERROR };
    auto resultSet = rdbStore->Query(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("rdb query return nullptr");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return {};
    }

    int32_t rowCount = 0;
    auto ret = resultSet->GetRowCount(rowCount);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("failed to get row count");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return {};
    }

    if (rowCount == 0) {
        return {};
    }

    string str;
    set<string> errSet;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        resultSet->GetString(0, str);
        errSet.insert(move(str));
    }

    return errSet;
}

int32_t MediaScannerDb::DeleteError(const std::string &err)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("rdbStore is nullptr");
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, E_HAS_DB_ERROR},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_ERR;
    }

    int32_t outRowId = -1;
    string whereClause = MEDIA_DATA_ERROR + " = ?";
    vector<string> whereArgs= { err };
    int32_t ret = rdbStore->Delete(outRowId, MEDIALIBRARY_ERROR_TABLE, whereClause, whereArgs);
    if (ret) {
        MEDIA_ERR_LOG("rdb delete err %{public}d", ret);
        VariantMap map = {{KEY_ERR_FILE, __FILE__}, {KEY_ERR_LINE, __LINE__}, {KEY_ERR_CODE, ret},
            {KEY_OPT_TYPE, OptType::SCAN}};
        PostEventUtils::GetInstance().PostErrorProcess(ErrType::DB_OPT_ERR, map);
        return E_ERR;
    }
    MEDIA_INFO_LOG("delete error: %{public}s", err.c_str());
    return E_OK;
}

void MediaScannerDb::UpdateAlbumInfo(const std::vector<std::string> &subtypes,
    const std::vector<std::string> &userAlbumIds, const std::vector<std::string> &sourceAlbumIds)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("rdbstore is nullptr");
        return;
    }
    MediaLibraryRdbUtils::UpdateSystemAlbumInternal(
        rdbStore, {
        to_string(PhotoAlbumSubType::IMAGE),
        to_string(PhotoAlbumSubType::VIDEO),
        to_string(PhotoAlbumSubType::SCREENSHOT),
        to_string(PhotoAlbumSubType::FAVORITE),
        to_string(PhotoAlbumSubType::CLOUD_ENHANCEMENT),
        to_string(PhotoAlbumSubType::LIVEPHOTO_4D),
    });
}

void MediaScannerDb::UpdateAlbumInfoByMetaData(const Metadata &metadata)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("rdbstore is nullptr");
        return;
    }
    if (metadata.GetFileMediaType() == MEDIA_TYPE_IMAGE) {
        MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore, { to_string(PhotoAlbumSubType::IMAGE) },
            metadata.GetForAdd());
    } else if (metadata.GetFileMediaType() == MEDIA_TYPE_VIDEO) {
        MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore, { to_string(PhotoAlbumSubType::VIDEO) },
            metadata.GetForAdd());
    } else {
        MEDIA_WARN_LOG("Invalid mediaType : %{public}d", metadata.GetFileMediaType());
    }
    if (metadata.GetAlbumId() > 0) {
        MEDIA_INFO_LOG("albumId: %{public}d", metadata.GetAlbumId());
        if (metadata.GetFileId() != FILE_ID_DEFAULT) {
            std::string uri = PhotoColumn::PHOTO_URI_PREFIX + to_string(metadata.GetFileId());
            MediaLibraryRdbUtils::UpdateCommonAlbumByUri(rdbStore, {uri}, metadata.GetForAdd(), true);
        }
    } else {
        if (!metadata.GetOwnerPackage().empty()) {
            if (metadata.GetFileId() != FILE_ID_DEFAULT) {
                std::string uri = PhotoColumn::PHOTO_URI_PREFIX + to_string(metadata.GetFileId());
                MediaLibraryRdbUtils::UpdateSourceAlbumByUri(rdbStore, {uri}, metadata.GetForAdd(), true);
            }
        }
    }
}

std::string MediaScannerDb::MakeFileUri(const std::string &mediaTypeUri, const Metadata &metadata)
{
    return MediaFileUtils::GetUriByExtrConditions(mediaTypeUri + "/", to_string(metadata.GetFileId()),
        MediaFileUtils::GetExtraUri(metadata.GetFileName(), metadata.GetFilePath())) + "?api_version=10" +
        "&date_modified=" + to_string(metadata.GetFileDateModified()) +
        "&date_taken=" + to_string(metadata.GetDateTaken());
}
} // namespace Media
} // namespace OHOS
