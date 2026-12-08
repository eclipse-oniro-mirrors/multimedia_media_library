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

#ifndef OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_CLIP_FORMULA_H
#define OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_CLIP_FORMULA_H

#include <cstdint>

namespace OHOS {
namespace Media {

/**
 * @brief 子弹时间兜底转码裁剪区间（微秒，int64，与 DB cover_position 存储单位一致）
 */
struct LivePhoto4dClipRange {
    /** 裁剪起始时间（微秒） */
    int64_t startTime = 0;
    /** 裁剪结束时间（微秒） */
    int64_t endTime = 0;
};

/**
 * @brief 子弹时间 4D 类型枚举
 */
enum class LivePhoto4dType {
    /** 左旋 */
    LEFT_ROTATE,
    /** 右旋 */
    RIGHT_ROTATE,
    /** 上旋 */
    UP_ROTATE,
    /** 缩小 */
    SHRINK,
    /** 希区柯克 */
    HITCHCOCK,
    /** 格莱美 */
    GRAMMY,
};

/**
 * @brief 子弹时间兜底转码裁剪公式
 *
 * 统一使用微秒 int64 入参/出参，与 DB（cover_position/duration）存储保持一致，
 * 避免 double 换算带来的精度误差。
 *
 * 适用规则：
 * - 左旋/右旋/上旋/缩小：starttime=min(max(cover_position-0.5s,0),total_duration-3.1s)，endtime=starttime+3.1s
 * - 希区柯克/格莱美：尽可能从高光帧前取 1s 到动图结束
 *
 * 注：本类从 frameworks/utils 迁入 data_extension，统一子弹时间转码工具归属。
 */
class LivePhoto4dClipFormula {
public:
    /**
     * @brief 左旋/右旋/上旋/缩小裁剪区间计算
     * @param coverPosition 高光帧位置（微秒）
     * @param totalDuration 动图总时长（微秒）
     * @return 裁剪区间 [startTime, endTime]（微秒），区间长度 3.1s
     *
     * 公式：starttime=min(max(coverPosition-0.5s,0),total_duration-3.1s)，endtime=starttime+3.1s
     * 边界：coverPosition=0 → startTime=0；coverPosition=totalDuration → startTime=totalDuration-3.1s；
     * totalDuration<0 或 totalDuration<3.1s → [0, totalDuration]（负值时零区间，上层整段降级）
     */
    static LivePhoto4dClipRange CalcRotateShrink(int64_t coverPosition, int64_t totalDuration);

    /**
     * @brief 希区柯克/格莱美裁剪区间计算
     * @param frontMotionDuration 封面帧（高光帧）位置（微秒，取自 DB cover_position）
     * @param totalDuration 动图总时长（微秒）
     * @return 裁剪区间 [startTime, endTime]（微秒）
     *
     * 原则：尽可能从高光帧前取 1s 到动图结束：
     * startTime = max(高光帧位置 - 1s, 0)（高光帧缺失 cover_position=0 时从 0 开始），
     * endTime = 动图结束位置（totalDuration）；totalDuration<0 时零区间，上层整段降级
     */
    static LivePhoto4dClipRange CalcHitchcockGrammy(int64_t frontMotionDuration, int64_t totalDuration);
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_CLIP_FORMULA_H
