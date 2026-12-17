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

#ifndef OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_SERVICE_H
#define OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_SERVICE_H

#include <cstdint>
#include <memory>
#include <string>

#include "live_photo_4d_clip_formula.h"
#include "live_photo_4d_transcode_record.h"

namespace OHOS {
namespace Media {

/**
 * @brief 临时兼容性转码配置（与 ANI/TS 侧 TemporaryCompatibleConfig 对应）
 *
 * 语义：字段表示是否需要转码，true=需要转码；false=不需要。
 * - assetCompatible=true：需要原兼容性兜底转码（HEIF/200M/4K）
 * - supportedLivePhoto4d=true：需要子弹时间视频兜底转码
 */
struct LivePhoto4dTranscodeConfig {
    /** 是否需要原兼容性兜底转码（true=需要，false=不需要） */
    bool assetCompatible = false;
    /** 是否需要子弹时间视频兜底转码（true=需要，false=不需要） */
    bool supportedLivePhoto4d = false;
    /** 调用方应用包名，用于名单校验 */
    std::string bundleName;
    /** 4D 类型，由上层根据资产元数据填充 */
    LivePhoto4dType type = LivePhoto4dType::LEFT_ROTATE;
    /** 高光帧位置（微秒，int64，与 DB cover_position 一致），左旋/右旋/上旋/缩小使用 */
    int64_t coverPosition = 0;
    /** 动图总时长（微秒，int64，由 DB duration 毫秒 ×1000 换算），左旋/右旋/上旋/缩小使用 */
    int64_t totalDuration = 0;
    /** 封面帧（高光帧）位置（微秒，int64，与 DB cover_position 一致），希区柯克/格莱美使用 */
    int64_t frontMotionDuration = 0;
};

/**
 * @brief 子弹时间兜底转码服务
 *
 * 职责：
 * 1. 按 assetCompatible×supportedLivePhoto4d 四象限策略决定转码逻辑；
 * 2. 调用 LivePhoto4dClipFormula 计算裁剪区间；
 * 3. 调用 LivePhoto4dTranscodeOperations 生成兜底视频文件（图片复用 HEIF 兜底，不单独生成）；
 * 4. 通过 LivePhoto4dTranscodeRecordHelper 更新 Photos 表 5 字段；
 * 5. 兜底视频被访问后标记消费（file_active 置 INVALID，单次生成单次生效）。
 *
 * 依赖方向：frameworks/innerkitsimpl/medialibrary_data_extension（裁剪公式/转码操作/转码记录/本服务）
 */
class LivePhoto4dTranscodeService {
public:
    static LivePhoto4dTranscodeService &GetInstance();

    /**
     * @brief 触发子弹时间兜底转码
     *
     * 策略（config 字段=false 表示调用方不支持该能力，需要兜底）：
     * - supportedLivePhoto4d=false：调用方不支持子弹时间 → 触发子弹时间视频兜底转码
     * - supportedLivePhoto4d=true：调用方支持子弹时间 → 不转码，直接返回
     *
     * 每次调用均重新转码生成兜底视频（本场景不存在并发重复触发）。
     *
     * @param fileId    资产 id
     * @param photoPath 资产文件路径（用于通过 MediaEditUtils 获取兜底文件存储目录）
     * @param userId    用户 id（用于 editdata 路径隔离）
     * @param config    转码配置
     * @return 0 成功，其余失败
     */
    int32_t TriggerTranscode(int32_t fileId, const std::string &photoPath,
        int32_t userId, const LivePhoto4dTranscodeConfig &config);

    /**
     * @brief 计算裁剪区间（委托给 LivePhoto4dClipFormula）
     * @param config 转码配置
     * @return 裁剪区间
     */
    LivePhoto4dClipRange CalcClipRange(const LivePhoto4dTranscodeConfig &config) const;

    /**
     * @brief 标记兜底视频已访问（访问后调用，file_active 置 INVALID，单次生成单次生效）
     * @param fileId  资产 id
     */
    void MarkFileAccessed(int32_t fileId);

private:
    LivePhoto4dTranscodeService() = default;
    ~LivePhoto4dTranscodeService() = default;
    LivePhoto4dTranscodeService(const LivePhoto4dTranscodeService &) = delete;
    LivePhoto4dTranscodeService &operator=(const LivePhoto4dTranscodeService &) = delete;

    /**
     * @brief 生成兜底视频文件并写入转码记录
     * @param fileId    资产 id
     * @param photoPath 资产文件路径
     * @param userId    用户 id
     * @param config    转码配置
     * @return 0 成功，其余失败
     */
    int32_t GenerateDuplicateAndRecord(int32_t fileId, const std::string &photoPath,
        int32_t userId, const LivePhoto4dTranscodeConfig &config);

    /**
     * @brief 转码失败回退：清理已生成的兜底视频文件，file_active=INVALID 并记录故障日志
     * @param fileId 资产 id
     * @param photoPath 资产文件路径（用于定位兜底文件）
     * @param userId 用户 id
     * @param errCode 错误码
     */
    void HandleTranscodeFailure(int32_t fileId, const std::string &photoPath, int32_t userId, int32_t errCode);

    /**
     * @brief 根据资产元数据填充 config 中的 4D 类型与时间参数
     *
     * 上游 CreateTmpCompatibleDup 仅透传 assetCompatible/supportedLivePhoto4d/bundleName，
     * type/coverPosition/totalDuration/frontMotionDuration 保留默认值。本方法根据 fileId
     * 查询 Photos 表 livephoto_4d_status、cover_position、duration 三个字段并换算后覆写：
     * - livephoto_4d_status(int32, LivePhoto4dStatusType 枚举) → LivePhoto4dType（显式映射）
     * - cover_position(int64, 微秒) → coverPosition/frontMotionDuration（微秒，原值透传）
     * - duration(int32, 毫秒) → totalDuration（微秒，×1000）
     *
     * 希区柯克/格莱美场景下 frontMotionDuration 语义=封面帧前动图时长，用 cover_position/1e6 推算。
     *
     * @param fileId 资产 id
     * @param config 待填充的转码配置（in/out）
     * @return 0 成功，其余失败（查询失败时保留 config 原值，调用方按默认区间处理）
     */
    int32_t FillConfigFromAsset(int32_t fileId, LivePhoto4dTranscodeConfig &config);
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_SERVICE_H
