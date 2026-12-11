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

#ifndef OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_RECORD_H
#define OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_RECORD_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace Media {

/**
 * @brief 子弹时间兜底转码 file_active 状态机（仅针对视频；图片复用 HEIF 兜底不使用本状态）
 * 0=INVALID：无效（未生成/失败/已被访问消费）；1=VALID：兜底视频有效可下发（生成成功，未被消费）
 */
enum class LivePhoto4dFileActive : int32_t {
    INVALID = 0,
    VALID = 1,
};

/**
 * @brief 子弹时间兜底转码记录，映射 Photos 表 5 个 4D 转码字段
 */
struct LivePhoto4dTranscodeRecord {
    /** 资产 id */
    int32_t fileId = 0;
    /** 转码时间（毫秒），用于 24h 老化 */
    int64_t transcodeTime = 0;
    /** 转码后文件大小（完整动图大小） */
    int64_t transcodeFileSize = 0;
    /** 是否存在子弹时间兜底文件：1=存在，0/NULL=不存在 */
    int32_t existCompatibleDuplicate = 0;
    /** 转码后的封面帧位置（微秒），与 PHOTO_COVER_POSITION 类型/单位一致，便于查询侧适配 */
    int64_t transcodeCoverPosition = 0;
    /** file_active 状态机：0=INVALID 无效/已消费；1=VALID 有效可下发（仅针对视频） */
    int32_t fileActive = static_cast<int32_t>(LivePhoto4dFileActive::INVALID);
};

/**
 * @brief 子弹时间兜底转码记录 DB 读写辅助类
 *
 * 使用参数化查询（RdbPredicates + ValuesBucket），禁止字符串拼接 SQL
 * 共享数据通过 RdbStore 自身线程安全保证
 */
class LivePhoto4dTranscodeRecordHelper {
public:
    /**
     * @brief 查询指定资产的转码记录
     * @param fileId 资产 id
     * @param record 输出转码记录
     * @return 0 成功，其余失败
     */
    static int32_t QueryRecord(int32_t fileId, LivePhoto4dTranscodeRecord &record);

    /**
     * @brief 更新转码记录（写 Photos 表 5 字段）
     * @param fileId 资产 id
     * @param record 转码记录
     * @return 0 成功，其余失败
     */
    static int32_t UpdateRecord(int32_t fileId, const LivePhoto4dTranscodeRecord &record);

    /**
     * @brief 更新 file_active 状态
     * @param fileId 资产 id
     * @param active 状态值
     * @return 0 成功，其余失败
     */
    static int32_t UpdateFileActive(int32_t fileId, LivePhoto4dFileActive active);

    /**
     * @brief 重置转码记录（清理任务调用）
     * @param fileId 资产 id
     * @return 0 成功，其余失败
     */
    static int32_t ResetRecord(int32_t fileId);
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_RECORD_H
