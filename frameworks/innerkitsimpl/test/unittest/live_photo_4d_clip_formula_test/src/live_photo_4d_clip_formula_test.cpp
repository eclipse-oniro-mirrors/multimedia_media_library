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

#include "live_photo_4d_clip_formula_test.h"

#include "live_photo_4d_clip_formula.h"

using namespace testing::ext;
using namespace OHOS::Media;

namespace {
// 与被测实现保持一致的时长常量（微秒）
constexpr int64_t CLIP_DURATION_US = 3100000;    // 3.1s 裁剪区间长度
constexpr int64_t COVER_OFFSET_US = 500000;      // 0.5s 高光帧前偏移
constexpr int64_t ONE_SECOND_US = 1000000;
} // namespace

void LivePhoto4dClipFormulaTest::SetUpTestCase() {}

void LivePhoto4dClipFormulaTest::TearDownTestCase() {}

void LivePhoto4dClipFormulaTest::SetUp() {}

void LivePhoto4dClipFormulaTest::TearDown() {}

// ============================ CalcRotateShrink ============================

/**
 * @brief coverPosition 为负值时，命中 `coverPosition<0 || ...` 短路首分支，返回零区间
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_NegativeCoverPosition_ReturnsZeroRange, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(-1, 5000000);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, 0);
}

/**
 * @brief totalDuration 为负值（coverPosition 合法）时，命中 `||` 第二分支，返回零区间
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_NegativeTotalDuration_ReturnsZeroRange, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(0, -1);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, 0);
}

/**
 * @brief totalDuration 小于 3.1s 时，整段返回 [0, totalDuration]（非零正值小时长）
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_TotalDurationBelowClip_ReturnsFullRange, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(0, 3000000);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, 3000000);
}

/**
 * @brief totalDuration 恰好等于 3.1s，upperBound=0，区间 [0, 3.1s]
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_TotalDurationExactlyClip_ReturnsStartZero, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(0, CLIP_DURATION_US);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, CLIP_DURATION_US);
}

/**
 * @brief coverPosition=0 且总时长充足，rawStart<0 被钳为 0，区间 [0, 3.1s]
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_CoverPositionZero_ClampsStartToZero, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(0, 5000000);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, CLIP_DURATION_US);
}

/**
 * @brief coverPosition 恰好等于 0.5s 偏移，rawStart=0，区间 [0, 3.1s]
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_CoverPositionExactlyOffset_ReturnsStartZero, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(COVER_OFFSET_US, 5000000);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, CLIP_DURATION_US);
}

/**
 * @brief 正常中间区间：start=cover-0.5s，未触发任何钳位
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_MiddleRange_ReturnsOffsetWindow, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(2000000, 5000000);
    EXPECT_EQ(range.startTime, 1500000);
    EXPECT_EQ(range.endTime, 4600000);
}

/**
 * @brief 靠近尾部：rawStart 超过 upperBound(total-3.1s)，start 被钳为 upperBound
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_CoverPositionNearEnd_ClampsStartToUpperBound, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(4900000, 5000000);
    EXPECT_EQ(range.startTime, 1900000);
    EXPECT_EQ(range.endTime, 5000000);
}

/**
 * @brief coverPosition=totalDuration：start=total-3.1s，end=total，恰好铺满尾部
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_CoverPositionEqualsTotal_ReturnsTailWindow, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(5000000, 5000000);
    EXPECT_EQ(range.startTime, 1900000);
    EXPECT_EQ(range.endTime, 5000000);
}

/**
 * @brief rawStart 恰好等于 upperBound（cover=upperBound+0.5s），min 取等值分支
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcRotateShrink_TieAtUpperBound_ReturnsUpperBound, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcRotateShrink(2400000, 5000000);
    EXPECT_EQ(range.startTime, 1900000);
    EXPECT_EQ(range.endTime, 5000000);
}

// ======================== CalcHitchcockGrammy ========================

/**
 * @brief frontMotionDuration 为负值时，命中 `frontMotionDuration<0 || ...` 首分支，返回零区间
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcHitchcockGrammy_NegativeFrontMotion_ReturnsZeroRange, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcHitchcockGrammy(-1, 5000000);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, 0);
}

/**
 * @brief totalDuration 为负值（frontMotion 合法）时，命中 `||` 第二分支，返回零区间
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcHitchcockGrammy_NegativeTotalDuration_ReturnsZeroRange, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcHitchcockGrammy(0, -1);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, 0);
}

/**
 * @brief frontMotion=0（高光帧缺失），rawStart<0 钳为 0，end=max(total,0)=total
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcHitchcockGrammy_FrontMotionZero_StartsAtZero, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcHitchcockGrammy(0, 5000000);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, 5000000);
}

/**
 * @brief frontMotion 恰好等于 1s，rawStart=0，start=0，end=total
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcHitchcockGrammy_FrontMotionExactlyClip_ReturnsStartZero, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcHitchcockGrammy(ONE_SECOND_US, 5000000);
    EXPECT_EQ(range.startTime, 0);
    EXPECT_EQ(range.endTime, 5000000);
}

/**
 * @brief 正常区间：start=frontMotion-1s，end=total
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcHitchcockGrammy_NormalRange_ReturnsFrontWindow, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcHitchcockGrammy(2000000, 5000000);
    EXPECT_EQ(range.startTime, 1000000);
    EXPECT_EQ(range.endTime, 5000000);
}

/**
 * @brief frontMotion 超过 totalDuration：start=frontMotion-1s，end=max(total,start)=start，
 *        退化为等值区间，交由上层整段降级
 */
HWTEST_F(LivePhoto4dClipFormulaTest, CalcHitchcockGrammy_FrontMotionExceedsTotal_ReturnsDegenerateRange, TestSize.Level1)
{
    LivePhoto4dClipRange range = LivePhoto4dClipFormula::CalcHitchcockGrammy(10000000, 5000000);
    EXPECT_EQ(range.startTime, 9000000);
    EXPECT_EQ(range.endTime, 9000000);
}
