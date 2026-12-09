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

#include "live_photo_4d_transcode_record.h"

#include <memory>

#include "abs_rdb_predicates.h"
#include "media_column.h"
#include "media_compatible_info_column.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "medialibrary_unistore_manager.h"
#include "rdb_errno.h"
#include "rdb_predicates.h"
#include "result_set.h"
#include "values_bucket.h"
#include "value_object.h"

namespace OHOS {
namespace Media {
namespace {
constexpr const char *PHOTOS_TABLE = "Photos";
constexpr int32_t COLUMN_INDEX_ZERO = 0;
constexpr int32_t COLUMN_INDEX_ONE = 1;
constexpr int32_t COLUMN_INDEX_TWO = 2;
constexpr int32_t COLUMN_INDEX_THREE = 3;
constexpr int32_t COLUMN_INDEX_FOUR = 4;
} // namespace

// 校验 GoToFirstRow 与每个 GetXxx 返回值，任一失败即返回 E_DB_FAIL
static int32_t ParseRecordRow(const std::shared_ptr<NativeRdb::ResultSet> &resultSet, int32_t fileId,
    LivePhoto4dTranscodeRecord &record)
{
    int32_t ret = resultSet->GoToFirstRow();
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("QueryRecord GoToFirstRow failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    record = LivePhoto4dTranscodeRecord{};
    record.fileId = fileId;
    ret = resultSet->GetLong(COLUMN_INDEX_ZERO, record.transcodeTime);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("QueryRecord GetLong transcodeTime failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    ret = resultSet->GetLong(COLUMN_INDEX_ONE, record.transcodeFileSize);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("QueryRecord GetLong transcodeFileSize failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    ret = resultSet->GetInt(COLUMN_INDEX_TWO, record.existCompatibleDuplicate);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("QueryRecord GetInt existCompatibleDuplicate failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    ret = resultSet->GetLong(COLUMN_INDEX_THREE, record.transcodeCoverPosition);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("QueryRecord GetLong transcodeCoverPosition failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    ret = resultSet->GetInt(COLUMN_INDEX_FOUR, record.fileActive);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("QueryRecord GetInt fileActive failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    return E_OK;
}

static int32_t QueryRecordFromDb(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore, int32_t fileId,
    LivePhoto4dTranscodeRecord &record)
{
    NativeRdb::AbsRdbPredicates predicates(PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));
    std::vector<std::string> columns = {
        PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME,
        PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE,
        PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE,
        PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION,
        PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE,
    };
    auto resultSet = rdbStore->Query(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("QueryRecord query failed");
        return E_DB_FAIL;
    }
    int32_t rowCount = 0;
    int32_t ret = resultSet->GetRowCount(rowCount);
    if (ret != NativeRdb::E_OK || rowCount <= 0) {
        MEDIA_ERR_LOG("QueryRecord no row, ret=%{public}d, rowCount=%{public}d", ret, rowCount);
        return E_DB_FAIL;
    }
    return ParseRecordRow(resultSet, fileId, record);
}

int32_t LivePhoto4dTranscodeRecordHelper::QueryRecord(int32_t fileId,
    LivePhoto4dTranscodeRecord &record)
{
    if (fileId <= 0) {
        MEDIA_ERR_LOG("QueryRecord invalid fileId=%{public}d", fileId);
        return E_INVALID_ARGUMENTS;
    }
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("QueryRecord rdbStore is null");
        return E_HAS_DB_ERROR;
    }
    return QueryRecordFromDb(rdbStore, fileId, record);
}

int32_t LivePhoto4dTranscodeRecordHelper::UpdateRecord(int32_t fileId,
    const LivePhoto4dTranscodeRecord &record)
{
    if (fileId <= 0) {
        MEDIA_ERR_LOG("UpdateRecord invalid fileId=%{public}d", fileId);
        return E_INVALID_ARGUMENTS;
    }
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("UpdateRecord rdbStore is null");
        return E_HAS_DB_ERROR;
    }
    NativeRdb::ValuesBucket values;
    values.PutLong(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME, record.transcodeTime);
    values.PutLong(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE, record.transcodeFileSize);
    values.PutInt(PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE, record.existCompatibleDuplicate);
    // 微秒 int64 存储（与 PHOTO_COVER_POSITION 一致），查询侧适配时可直接赋值
    values.PutLong(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION, record.transcodeCoverPosition);
    values.PutInt(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE, record.fileActive);

    NativeRdb::AbsRdbPredicates predicates(PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));
    int32_t changedRows = 0;
    int32_t ret = rdbStore->Update(changedRows, values, predicates);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("UpdateRecord failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    return E_OK;
}

int32_t LivePhoto4dTranscodeRecordHelper::UpdateFileActive(int32_t fileId,
    LivePhoto4dFileActive active)
{
    if (fileId <= 0) {
        MEDIA_ERR_LOG("UpdateFileActive invalid fileId=%{public}d", fileId);
        return E_INVALID_ARGUMENTS;
    }
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("UpdateFileActive rdbStore is null");
        return E_HAS_DB_ERROR;
    }
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE,
        static_cast<int32_t>(active));
    NativeRdb::AbsRdbPredicates predicates(PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));
    int32_t changedRows = 0;
    int32_t ret = rdbStore->Update(changedRows, values, predicates);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("UpdateFileActive failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    return E_OK;
}

int32_t LivePhoto4dTranscodeRecordHelper::ResetRecord(int32_t fileId)
{
    LivePhoto4dTranscodeRecord record;
    record.fileId = fileId;
    record.transcodeTime = 0;
    record.transcodeFileSize = 0;
    record.existCompatibleDuplicate = 0;
    record.transcodeCoverPosition = 0;
    record.fileActive = static_cast<int32_t>(LivePhoto4dFileActive::INVALID);
    return UpdateRecord(fileId, record);
}
} // namespace Media
} // namespace OHOS
