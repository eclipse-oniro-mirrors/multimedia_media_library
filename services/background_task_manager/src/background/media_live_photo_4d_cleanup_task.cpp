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

#define MLOG_TAG "Media_Background_4d_Cleanup"

#include "media_live_photo_4d_cleanup_task.h"

#include <chrono>

#include "abs_rdb_predicates.h"
#include "media_column.h"
#include "media_log.h"
#include "media_pure_file_utils.h"
#include "medialibrary_errno.h"
#include "medialibrary_subscriber.h"
#include "medialibrary_unistore_manager.h"
#include "result_set.h"
#include "rdb_predicates.h"

#include "live_photo_4d_transcode_operations.h"
#include "live_photo_4d_transcode_record.h"

using namespace std;
using namespace OHOS::NativeRdb;

namespace OHOS::Media::Background {
namespace {
constexpr const char *PHOTOS_TABLE = "Photos";
constexpr int32_t COLUMN_INDEX_ZERO = 0;
constexpr int32_t COLUMN_INDEX_ONE = 1;
constexpr int32_t COLUMN_INDEX_TWO = 2;

int64_t NowMilliSeconds()
{
    auto tp = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(tp.time_since_epoch()).count();
}
} // namespace

bool MediaLivePhoto4dCleanupTask::Accept()
{
    // 低优先级后台执行，仅在系统空闲态生效
    return MedialibrarySubscriber::IsCurrentStatusOn();
}

void MediaLivePhoto4dCleanupTask::Execute()
{
    (void)ExecuteCleanup();
}

int32_t MediaLivePhoto4dCleanupTask::QueryExpiredRecords(int64_t nowMs,
    std::vector<LivePhoto4dCleanupEntry> &entries)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("CleanupTask rdbStore is null");
        return E_HAS_DB_ERROR;
    }
    // 扫描存在兜底文件且转码时间距今 ≥ 24h 的记录，与 file_active 状态无关
    int64_t threshold = nowMs - LIVE_PHOTO_4D_CLEANUP_THRESHOLD_MS;
    AbsRdbPredicates predicates(PHOTOS_TABLE);
    predicates.EqualTo(PhotoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE, 1);
    predicates.And();
    predicates.LessThanOrEqualTo(PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME, threshold);
    predicates.Limit(LIVE_PHOTO_4D_CLEANUP_BATCH_SIZE);
    std::vector<std::string> columns = {
        MediaColumn::MEDIA_ID,
        PhotoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME,
        MediaColumn::MEDIA_FILE_PATH,
    };
    auto resultSet = rdbStore->Query(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("CleanupTask query failed");
        return E_DB_FAIL;
    }
    int32_t rowCount = 0;
    resultSet->GetRowCount(rowCount);
    for (int32_t i = 0; i < rowCount; ++i) {
        if (resultSet->GoToNextRow() != E_OK) {
            break;
        }
        LivePhoto4dCleanupEntry entry;
        resultSet->GetInt(COLUMN_INDEX_ZERO, entry.fileId);
        resultSet->GetLong(COLUMN_INDEX_ONE, entry.transcodeTime);
        resultSet->GetString(COLUMN_INDEX_TWO, entry.photoPath);
        // userId 默认 -1，由 MediaEditUtils 内部按路径推断用户隔离目录
        entry.userId = -1;
        entries.push_back(entry);
    }
    resultSet->Close();
    return E_OK;
}

int32_t MediaLivePhoto4dCleanupTask::DeleteDuplicateFiles(const std::string &photoPath, int32_t userId)
{
    // 路径校验防止路径穿越（项目宪法）
    if (photoPath.empty() || photoPath.find("..") != std::string::npos) {
        MEDIA_ERR_LOG("CleanupTask invalid photoPath");
        return E_INVALID_ARGUMENTS;
    }
    // 仅删除 video 兜底文件；图片文件复用 HEIF 兜底，由原兜底清理逻辑管理
    int32_t ret = LivePhoto4dTranscodeOperations::DeleteDuplicateFiles(photoPath, userId);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("CleanupTask DeleteDuplicateFiles failed, photoPath=%{public}s", photoPath.c_str());
        return ret;
    }
    return E_OK;
}

void MediaLivePhoto4dCleanupTask::CleanupOneRecord(const LivePhoto4dCleanupEntry &entry)
{
    int32_t ret = DeleteDuplicateFiles(entry.photoPath, entry.userId);
    if (ret != E_OK) {
        // 清理失败：下一周期重试，记录故障日志
        MEDIA_ERR_LOG("CleanupTask delete files failed, fileId=%{public}d, will retry next cycle", entry.fileId);
        return;
    }
    // 重置 Photos 表 5 字段
    ret = LivePhoto4dTranscodeRecordHelper::ResetRecord(entry.fileId);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("CleanupTask reset record failed, fileId=%{public}d", entry.fileId);
    }
}

int32_t MediaLivePhoto4dCleanupTask::ExecuteCleanup()
{
    int64_t nowMs = NowMilliSeconds();
    std::vector<LivePhoto4dCleanupEntry> entries;
    int32_t ret = QueryExpiredRecords(nowMs, entries);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("CleanupTask query expired records failed, ret=%{public}d", ret);
        return ret;
    }
    MEDIA_INFO_LOG("CleanupTask expired records count=%{public}zu", entries.size());
    for (const auto &entry : entries) {
        CleanupOneRecord(entry);
    }
    return E_OK;
}
}  // namespace OHOS::Media::Background
