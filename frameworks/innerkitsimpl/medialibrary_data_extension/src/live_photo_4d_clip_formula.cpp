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

#include "live_photo_4d_clip_formula.h"

#include <algorithm>
#include <cstdint>

namespace OHOS {
namespace Media {
namespace {
// 左旋/右旋/上旋/缩小裁剪区间长度（微秒）：3.1s
constexpr int64_t ROTATE_SHRINK_CLIP_DURATION_US = 3100000;
// 高光帧前偏移量（微秒），用于计算 starttime 初值：0.5s
constexpr int64_t COVER_POSITION_OFFSET_US = 500000;
// 希区柯克/格莱美高光帧前裁剪长度（微秒）：1s
constexpr int64_t HITCHCOCK_GRAMMY_FRONT_CLIP_US = 1000000;
} // namespace

LivePhoto4dClipRange LivePhoto4dClipFormula::CalcRotateShrink(int64_t coverPosition, int64_t totalDuration)
{
    LivePhoto4dClipRange range;
    // 校验负值：非法输入返回零区间，由上层整段转码降级兜底
    if (coverPosition < 0 || totalDuration < 0) {
        return range;
    }
    // 边界保护：totalDuration 小于裁剪长度时取全部动图
    if (totalDuration < ROTATE_SHRINK_CLIP_DURATION_US) {
        range.startTime = 0;
        range.endTime = totalDuration;
        return range;
    }
    // startTime = min(max(coverPosition - 0.5s, 0), totalDuration - 3.1s)
    int64_t rawStart = coverPosition - COVER_POSITION_OFFSET_US;
    int64_t lowerClamped = std::max(rawStart, static_cast<int64_t>(0));
    int64_t upperBound = totalDuration - ROTATE_SHRINK_CLIP_DURATION_US;
    range.startTime = std::min(lowerClamped, upperBound);
    range.endTime = range.startTime + ROTATE_SHRINK_CLIP_DURATION_US;
    return range;
}

LivePhoto4dClipRange LivePhoto4dClipFormula::CalcHitchcockGrammy(int64_t frontMotionDuration,
    int64_t totalDuration)
{
    LivePhoto4dClipRange range;
    // 校验负值：非法输入返回零区间，由上层整段转码降级兜底
    if (frontMotionDuration < 0 || totalDuration < 0) {
        return range;
    }
    // 封面帧位置为 0（高光帧缺失）：从后往前截取 3.1s 兜底，
    // 兜底高光帧字段（transcodeCoverPosition）由上层填 0
    if (frontMotionDuration == 0) {
        // 边界保护：totalDuration 小于 3.1s 时取全部动图
        if (totalDuration < ROTATE_SHRINK_CLIP_DURATION_US) {
            range.startTime = 0;
            range.endTime = totalDuration;
            return range;
        }
        range.startTime = totalDuration - ROTATE_SHRINK_CLIP_DURATION_US;
        range.endTime = totalDuration;
        return range;
    }
    // 原则：尽可能从高光帧前取 1s 到动图结束：
    // startTime = max(高光帧位置 - 1s, 0)
    // endTime = 动图结束位置（totalDuration）
    int64_t rawStart = frontMotionDuration - HITCHCOCK_GRAMMY_FRONT_CLIP_US;
    range.startTime = std::max(rawStart, static_cast<int64_t>(0));
    // 结束位置越界保护：高光帧位置异常（大于动图时长）时钳为等值退化区间，
    // 由上层（GenerateDuplicateFiles 的 endMs<=startMs 判定）整段转码降级兜底
    range.endTime = std::max(totalDuration, range.startTime);
    return range;
}
} // namespace Media
} // namespace OHOS
