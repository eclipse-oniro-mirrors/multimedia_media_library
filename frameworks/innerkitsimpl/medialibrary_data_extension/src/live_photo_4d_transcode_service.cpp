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

#define MLOG_TAG "LivePhoto4dTranscodeService"

#include "live_photo_4d_transcode_service.h"

#include <chrono>
#include <memory>

#include "abs_rdb_predicates.h"
#include "heif_transcoding_check_utils.h"
#include "live_photo_4d_transcode_operations.h"
#include "media_column.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "rdb_errno.h"
#include "rdb_predicates.h"
#include "result_set.h"
#include "value_object.h"

namespace OHOS {
namespace Media {
namespace {
// 单位换算：毫秒 → 微秒
constexpr int64_t MS_TO_US = 1000LL;
constexpr int64_t US_TO_MS = 1000LL;
constexpr const char *PHOTOS_TABLE = "Photos";
// 查询列索引：与 FillConfigFromAsset 中 columns 顺序保持一致
constexpr int32_t INDEX_LIVE_PHOTO_4D_STATUS = 0;
constexpr int32_t INDEX_COVER_POSITION = 1;
constexpr int32_t INDEX_DURATION = 2;

// 4D 类型分组：左旋/右旋/上旋/缩小共用同一公式
bool IsRotateShrinkType(LivePhoto4dType type)
{
    return type == LivePhoto4dType::LEFT_ROTATE || type == LivePhoto4dType::RIGHT_ROTATE ||
        type == LivePhoto4dType::UP_ROTATE || type == LivePhoto4dType::SHRINK;
}

/**
 * @brief LivePhoto4dStatusType(int32) → LivePhoto4dType 显式映射
 *
 * status 枚举与 type 枚举不一一对应（status 缺右旋、ZOOM_OUT≠SHRINK 数值错位），
 * 禁止 static_cast 直接强转。非 4D 效果态(0-4)返回默认 LEFT_ROTATE，由调用方
 * 结合 supportedLivePhoto4d 开关决定是否真正触发转码。
 */
LivePhoto4dType MapStatusToType(int32_t status)
{
    switch (static_cast<LivePhoto4dStatusType>(status)) {
        case LivePhoto4dStatusType::TYPE_LEFT_ROTATE:
            return LivePhoto4dType::LEFT_ROTATE;
        case LivePhoto4dStatusType::TYPE_UP_ROTATE:
            return LivePhoto4dType::UP_ROTATE;
        case LivePhoto4dStatusType::TYPE_ZOOM_OUT:
            return LivePhoto4dType::SHRINK;
        case LivePhoto4dStatusType::TYPE_HITCHCOCK:
            return LivePhoto4dType::HITCHCOCK;
        case LivePhoto4dStatusType::TYPE_GRAMMY:
            return LivePhoto4dType::GRAMMY;
        default:
            // 0-4(未识别/不支持/支持/已使用/通用态) 无具体 4D 类型，保持默认
            return LivePhoto4dType::LEFT_ROTATE;
    }
}
} // namespace

LivePhoto4dTranscodeService &LivePhoto4dTranscodeService::GetInstance()
{
    static LivePhoto4dTranscodeService instance;
    return instance;
}

LivePhoto4dClipRange LivePhoto4dTranscodeService::CalcClipRange(const LivePhoto4dTranscodeConfig &config) const
{
    if (IsRotateShrinkType(config.type)) {
        return LivePhoto4dClipFormula::CalcRotateShrink(config.coverPosition, config.totalDuration);
    }
    // 希区柯克/格莱美：尽可能从高光帧前取 1s 到动图结束
    return LivePhoto4dClipFormula::CalcHitchcockGrammy(config.frontMotionDuration, config.totalDuration);
}

int32_t LivePhoto4dTranscodeService::GenerateDuplicateAndRecord(int32_t fileId,
    const std::string &photoPath, int32_t userId, const LivePhoto4dTranscodeConfig &config)
{
    // 1. 计算裁剪区间
    LivePhoto4dClipRange range = CalcClipRange(config);
    MEDIA_INFO_LOG("GenerateDuplicateAndRecord fileId=%{public}d, type=%{public}d, range=[%{public}lld,%{public}lld]us",
        fileId, static_cast<int32_t>(config.type),
        static_cast<long long>(range.startTime), static_cast<long long>(range.endTime));

    // 2. 生成兜底视频文件（图片复用 HEIF 兜底，不单独生成；不生成 extraData）
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles(photoPath, userId, range);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles failed, fileId=%{public}d, ret=%{public}d", fileId, ret);
        HandleTranscodeFailure(fileId, photoPath, userId, ret);
        return ret;
    }

    // 3. 写入 Photos 表 5 字段，file_active 初始=VALID（兜底视频有效可下发；被访问消费一次后置 INVALID）
    LivePhoto4dTranscodeRecord record;
    record.fileId = fileId;
    record.transcodeTime = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    // size 按 config 转码组合填写：assetCompatible 决定图片部分取 transcode.jpg 还是原文件，
    // supportedLivePhoto4d 决定视频部分取兜底视频还是原视频，extraData 恒取原文件
    record.transcodeFileSize = LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(photoPath, userId, config);
    record.existCompatibleDuplicate = 1;
    int64_t startMs = range.startTime / US_TO_MS;
    int64_t endMs = range.endTime / US_TO_MS;
    int64_t transcodeCoverPosition = config.coverPosition;
    if (endMs > startMs) {
        int64_t croppedDuration = range.endTime - range.startTime;
        int64_t relCoverPosition = config.coverPosition - range.startTime;
        if (relCoverPosition < 0) {
            relCoverPosition = 0;
        }
        if (relCoverPosition > croppedDuration) {
            relCoverPosition = croppedDuration;
        }
        transcodeCoverPosition = relCoverPosition;
    }
    record.transcodeCoverPosition = transcodeCoverPosition;
    record.fileActive = static_cast<int32_t>(LivePhoto4dFileActive::VALID);
    ret = LivePhoto4dTranscodeRecordHelper::UpdateRecord(fileId, record);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("UpdateRecord failed, fileId=%{public}d, ret=%{public}d", fileId, ret);
        HandleTranscodeFailure(fileId, photoPath, userId, ret);
        return ret;
    }
    MEDIA_INFO_LOG("GenerateDuplicateAndRecord success, fileId=%{public}d", fileId);
    return E_OK;
}

void LivePhoto4dTranscodeService::HandleTranscodeFailure(int32_t fileId, const std::string &photoPath,
    int32_t userId, int32_t errCode)
{
    // 转码失败回退：清理已生成的兜底视频文件（避免 .editData 残留孤儿文件，等待 24h 清理任务），
    // file_active 置 INVALID 回退原资产，记录故障日志
    int32_t delRet = LivePhoto4dTranscodeOperations::DeleteDuplicateFiles(photoPath, userId);
    if (delRet != E_OK) {
        MEDIA_ERR_LOG("HandleTranscodeFailure delete duplicate files failed, fileId=%{public}d, ret=%{public}d",
            fileId, delRet);
    }
    int32_t ret = LivePhoto4dTranscodeRecordHelper::UpdateFileActive(fileId, LivePhoto4dFileActive::INVALID);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("HandleTranscodeFailure UpdateFileActive failed, fileId=%{public}d, ret=%{public}d",
            fileId, ret);
    }
    MEDIA_ERR_LOG("Transcode fallback, fileId=%{public}d, errCode=%{public}d", fileId, errCode);
}

static int32_t QueryAssetMetaFromDb(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore, int32_t fileId,
    int32_t &status, int64_t &coverPositionUs, int32_t &durationMs)
{
    // 查询 livephoto_4d_status(int32)、cover_position(int64,μs)、duration(int32,ms)
    NativeRdb::AbsRdbPredicates predicates(PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, std::to_string(fileId));
    std::vector<std::string> columns = {
        PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
        PhotoColumn::PHOTO_COVER_POSITION,
        MediaColumn::MEDIA_DURATION,
    };
    auto resultSet = rdbStore->Query(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("FillConfigFromAsset query failed, fileId=%{public}d", fileId);
        return E_DB_FAIL;
    }
    int32_t rowCount = 0;
    int32_t ret = resultSet->GetRowCount(rowCount);
    if (ret != NativeRdb::E_OK || rowCount <= 0) {
        MEDIA_ERR_LOG("FillConfigFromAsset no row, ret=%{public}d, rowCount=%{public}d", ret, rowCount);
        return E_DB_FAIL;
    }
    ret = resultSet->GoToFirstRow();
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("FillConfigFromAsset GoToFirstRow failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    ret = resultSet->GetInt(INDEX_LIVE_PHOTO_4D_STATUS, status);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("FillConfigFromAsset GetInt status failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    ret = resultSet->GetLong(INDEX_COVER_POSITION, coverPositionUs);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("FillConfigFromAsset GetLong coverPosition failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    ret = resultSet->GetInt(INDEX_DURATION, durationMs);
    if (ret != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("FillConfigFromAsset GetInt duration failed, ret=%{public}d", ret);
        return E_DB_FAIL;
    }
    return E_OK;
}

int32_t LivePhoto4dTranscodeService::FillConfigFromAsset(int32_t fileId,
    LivePhoto4dTranscodeConfig &config)
{
    if (fileId <= 0) {
        MEDIA_ERR_LOG("FillConfigFromAsset invalid fileId=%{public}d", fileId);
        return E_INVALID_ARGUMENTS;
    }
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("FillConfigFromAsset rdbStore is null, fileId=%{public}d", fileId);
        return E_HAS_DB_ERROR;
    }
    int32_t status = static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED);
    int64_t coverPositionUs = 0;
    int32_t durationMs = 0;
    int32_t ret = QueryAssetMetaFromDb(rdbStore, fileId, status, coverPositionUs, durationMs);
    if (ret != E_OK) {
        return ret;
    }
    // 覆写 config（cover_position 微秒原值透传；duration 毫秒 ×1000 换算为微秒）
    config.type = MapStatusToType(status);
    config.coverPosition = coverPositionUs;
    config.totalDuration = durationMs * MS_TO_US;
    // 希区柯克/格莱美：frontMotionDuration 语义=封面帧（高光帧）位置，即 cover_position
    config.frontMotionDuration = coverPositionUs;
    MEDIA_INFO_LOG("FillConfigFromAsset fileId=%{public}d, status=%{public}d, type=%{public}d, "
        "coverPos=%{public}lldus, duration=%{public}lldus",
        fileId, status, static_cast<int32_t>(config.type),
        static_cast<long long>(coverPositionUs), static_cast<long long>(durationMs * MS_TO_US));
    return E_OK;
}

int32_t LivePhoto4dTranscodeService::TriggerTranscode(int32_t fileId,
    const std::string &photoPath, int32_t userId, const LivePhoto4dTranscodeConfig &inputConfig)
{
    if (fileId <= 0 || photoPath.empty()) {
        MEDIA_ERR_LOG("TriggerTranscode invalid fileId=%{public}d or photoPath", fileId);
        return E_INVALID_ARGUMENTS;
    }
    LivePhoto4dTranscodeConfig config = inputConfig;
    int32_t fillRet = FillConfigFromAsset(fileId, config);
    if (fillRet != E_OK) {
        MEDIA_WARN_LOG("TriggerTranscode FillConfigFromAsset failed, ret=%{public}d, use default config", fillRet);
    }

    int32_t ret = GenerateDuplicateAndRecord(fileId, photoPath, userId, config);
    return ret;
}

void LivePhoto4dTranscodeService::MarkFileAccessed(int32_t fileId)
{
    // 视频被访问即消费：file_active 置 INVALID（单次生成单次生效）。
    // 无需查询判断（覆盖写幂等），无需区分图片/视频（4D 状态仅针对视频）。
    if (fileId <= 0) {
        MEDIA_ERR_LOG("MarkFileAccessed invalid fileId=%{public}d", fileId);
        return;
    }
    LivePhoto4dTranscodeRecordHelper::UpdateFileActive(fileId, LivePhoto4dFileActive::INVALID);
}
} // namespace Media
} // namespace OHOS
