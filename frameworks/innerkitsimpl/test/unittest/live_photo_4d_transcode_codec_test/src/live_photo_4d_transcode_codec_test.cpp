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

// Description: LivePhoto4dTranscodeCodec::ClipAndTranscode 单元测试
// Create: 2026-12-14

#include "live_photo_4d_transcode_codec_test.h"

#include "live_photo_4d_transcode_codec.h"
#include "media_log.h"
#include "medialibrary_errno.h"

using namespace testing::ext;
using namespace OHOS::Media;

namespace {
constexpr int32_t VALID_SRC_FD = 3;
constexpr int32_t VALID_DST_FD = 4;
constexpr int32_t INVALID_FD = -1;
} // namespace

void LivePhoto4dTranscodeCodecTest::SetUpTestCase() {}

void LivePhoto4dTranscodeCodecTest::TearDownTestCase() {}

void LivePhoto4dTranscodeCodecTest::SetUp()
{
    fake_ = std::make_shared<FakeTransCoder>();
    g_fakeTransCoder = fake_;
}

void LivePhoto4dTranscodeCodecTest::TearDown()
{
    g_fakeTransCoder = nullptr;
    fake_.reset();
}

/**
 * 场景: srcFd < 0
 * 预期: 直接返回 E_INVALID_ARGUMENTS，不创建转码器
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_InvalidSrcFd_ReturnsInvalidArguments, TestSize.Level1)
{
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        INVALID_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_INVALID_ARGUMENTS);
    EXPECT_EQ(fake_->prepareCalls, 0);
    EXPECT_EQ(fake_->startCalls, 0);
}

/**
 * 场景: srcFd 合法但 dstFd < 0
 * 预期: 直接返回 E_INVALID_ARGUMENTS，不创建转码器
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_InvalidDstFd_ReturnsInvalidArguments, TestSize.Level1)
{
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, INVALID_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_INVALID_ARGUMENTS);
    EXPECT_EQ(fake_->prepareCalls, 0);
    EXPECT_EQ(fake_->startCalls, 0);
}

/**
 * 场景: 工厂创建转码器返回 nullptr（UNSUPPORT_TRANSCODER）
 * 预期: 返回 E_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_CreateTranscoderNull_ReturnsFail, TestSize.Level1)
{
    g_fakeTransCoder = nullptr;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * 场景: SetTransCoderCallback 失败
 * 预期: 返回 E_FAIL，后续 SetInputFile 不被调用
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetCallbackFail_ReturnsFail, TestSize.Level1)
{
    fake_->retSetTransCoderCallback = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 10, 100, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    // 未走到 SetInputFile：capturedSrcFd 保持默认值
    EXPECT_EQ(fake_->capturedSrcFd, -1);
    EXPECT_EQ(fake_->prepareCalls, 0);
}

/**
 * 场景: SetInputFile 失败
 * 预期: 返回 E_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetInputFileFail_ReturnsFail, TestSize.Level1)
{
    fake_->retSetInputFile = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 10, 100, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->capturedSrcFd, VALID_SRC_FD);
    EXPECT_EQ(fake_->prepareCalls, 0);
}

/**
 * 场景: SetOutputFile 失败
 * 预期: 返回 E_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetOutputFileFail_ReturnsFail, TestSize.Level1)
{
    fake_->retSetOutputFile = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 10, 100, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->capturedDstFd, VALID_DST_FD);
    EXPECT_EQ(fake_->prepareCalls, 0);
}

/**
 * 场景: SetOutputFormat 失败
 * 预期: 返回 E_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetOutputFormatFail_ReturnsFail, TestSize.Level1)
{
    fake_->retSetOutputFormat = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 10, 100, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->capturedFormat, FORMAT_MPEG_4);
    EXPECT_EQ(fake_->prepareCalls, 0);
}

/**
 * 场景: SetVideoEncoder 失败
 * 预期: 返回 E_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetVideoEncoderFail_ReturnsFail, TestSize.Level1)
{
    fake_->retSetVideoEncoder = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 10, 100, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->capturedVideoEncoder, VideoCodecFormat::H264);
    EXPECT_EQ(fake_->prepareCalls, 0);
}

/**
 * 场景: 整段转码（start/end 均 <0），音频编码与色彩空间设置失败（仅告警），不设置分辨率/码率
 * 预期: 仍返回 E_OK，不调用 SetTimeRange，Prepare/Start/Release 各一次
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_WholeFileWithWarns_ReturnsOk, TestSize.Level1)
{
    fake_->retSetAudioEncoder = -1;
    fake_->retSetColorSpace = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->setTimeRangeCalls, 0);
    EXPECT_EQ(fake_->setVideoSizeCalls, 0);
    EXPECT_EQ(fake_->setVideoBitRateCalls, 0);
    EXPECT_EQ(fake_->capturedAudioEncoder, AudioCodecFormat::AAC_LC);
    EXPECT_EQ(fake_->capturedColorSpace, TRANSCODER_COLORSPACE_BT709_LIMIT);
    EXPECT_EQ(fake_->prepareCalls, 1);
    EXPECT_EQ(fake_->startCalls, 1);
    EXPECT_EQ(fake_->releaseCalls, 1);
}

/**
 * 场景: 指定分辨率、码率与时间区间裁剪，全部设置成功
 * 预期: 返回 E_OK，SetTimeRange 收到 [100, 2000]，分辨率/码率入参正确
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_WithClipAndResample_ReturnsOk, TestSize.Level1)
{
    LivePhoto4dTranscodeOpts opts;
    opts.videoWidth = 2048;
    opts.videoHeight = 1152;
    opts.videoBitRate = 4000000;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, 100, 2000, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->setTimeRangeCalls, 1);
    EXPECT_EQ(fake_->capturedTimeStart, 100);
    EXPECT_EQ(fake_->capturedTimeEnd, 2000);
    EXPECT_EQ(fake_->setVideoSizeCalls, 1);
    EXPECT_EQ(fake_->capturedVideoWidth, 2048);
    EXPECT_EQ(fake_->capturedVideoHeight, 1152);
    EXPECT_EQ(fake_->setVideoBitRateCalls, 1);
    EXPECT_EQ(fake_->capturedBitRate, 4000000);
    EXPECT_EQ(fake_->releaseCalls, 1);
}

/**
 * 场景: 仅设置结束时间 endMs>=0 且 startMs<0，起始侧透传 -1
 * 预期: 返回 E_OK，SetTimeRange 收到 [-1, 500]
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_ClipEndOnly_TransmitsMinusOneStart, TestSize.Level1)
{
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, 500, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->setTimeRangeCalls, 1);
    EXPECT_EQ(fake_->capturedTimeStart, -1);
    EXPECT_EQ(fake_->capturedTimeEnd, 500);
}

/**
 * 场景: 仅设置起始时间 startMs>=0 且 endMs<0，结束侧透传 -1
 * 预期: 返回 E_OK，SetTimeRange 收到 [100, -1]
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_ClipStartOnly_TransmitsMinusOneEnd, TestSize.Level1)
{
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, 100, -1, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->setTimeRangeCalls, 1);
    EXPECT_EQ(fake_->capturedTimeStart, 100);
    EXPECT_EQ(fake_->capturedTimeEnd, -1);
}

/**
 * 场景: 设置分辨率失败（仅告警）
 * 预期: 仍返回 E_OK，且确实尝试过 SetVideoSize
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetVideoSizeFail_WarnAndContinue, TestSize.Level1)
{
    fake_->retSetVideoSize = -1;
    LivePhoto4dTranscodeOpts opts;
    opts.videoWidth = 2048;
    opts.videoHeight = 1152;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->setVideoSizeCalls, 1);
    EXPECT_EQ(fake_->prepareCalls, 1);
}

/**
 * 场景: 设置码率失败（仅告警）
 * 预期: 仍返回 E_OK，且确实尝试过 SetVideoEncodingBitRate
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetBitRateFail_WarnAndContinue, TestSize.Level1)
{
    fake_->retSetVideoEncodingBitRate = -1;
    LivePhoto4dTranscodeOpts opts;
    opts.videoBitRate = 1000000;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->setVideoBitRateCalls, 1);
    EXPECT_EQ(fake_->prepareCalls, 1);
}

/**
 * 场景: videoWidth>0 但 videoHeight<=0，分辨率条件不成立
 * 预期: 返回 E_OK，不调用 SetVideoSize
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_HeightNonPositive_SkipsVideoSize, TestSize.Level1)
{
    LivePhoto4dTranscodeOpts opts;
    opts.videoWidth = 2048;
    opts.videoHeight = 0;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->setVideoSizeCalls, 0);
}

/**
 * 场景: SetTimeRange 失败
 * 预期: 返回 E_FAIL，不进入 Prepare/Start，且未 Release
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_SetTimeRangeFail_ReturnsFail, TestSize.Level1)
{
    fake_->retSetTimeRange = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, 0, 100, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->setTimeRangeCalls, 1);
    EXPECT_EQ(fake_->prepareCalls, 0);
    EXPECT_EQ(fake_->startCalls, 0);
    EXPECT_EQ(fake_->releaseCalls, 0);
}

/**
 * 场景: Prepare 失败
 * 预期: 返回 E_FAIL，不进入 Start，且未 Release
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_PrepareFail_ReturnsFail, TestSize.Level1)
{
    fake_->retPrepare = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->prepareCalls, 1);
    EXPECT_EQ(fake_->startCalls, 0);
    EXPECT_EQ(fake_->releaseCalls, 0);
}

/**
 * 场景: Start 失败
 * 预期: 返回 E_FAIL，不等待完成，且未 Release
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_StartFail_ReturnsFail, TestSize.Level1)
{
    fake_->retStart = -1;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->startCalls, 1);
    EXPECT_EQ(fake_->releaseCalls, 0);
}

/**
 * 场景: 转码回调 OnError（失败码非 0）
 * 预期: 等待完成返回错误，函数返回 E_FAIL，且已 Release
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_OnErrorCallback_ReturnsFail, TestSize.Level1)
{
    fake_->startBehavior = FakeStartBehavior::ERROR;
    fake_->startErrorCode = -5;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->releaseCalls, 1);
}

/**
 * 场景: OnInfo(COMPLETED) 回调被重复触发
 * 预期: 第二次回调因 finished_ 已置位被忽略，函数仍返回 E_OK
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_DuplicateCompleteCallback_ReturnsOk, TestSize.Level1)
{
    fake_->startBehavior = FakeStartBehavior::COMPLETE_TWICE;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->releaseCalls, 1);
}

/**
 * 场景: OnError 回调被重复触发
 * 预期: 第二次回调因 finished_ 已置位被忽略，函数返回 E_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_DuplicateErrorCallback_ReturnsFail, TestSize.Level1)
{
    fake_->startBehavior = FakeStartBehavior::ERROR_TWICE;
    fake_->startErrorCode = -2;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(fake_->releaseCalls, 1);
}

/**
 * 场景: 先收到非 COMPLETED 的进度信息，再收到 COMPLETED
 * 预期: 忽略进度信息，最终返回 E_OK
 */
HWTEST_F(LivePhoto4dTranscodeCodecTest, ClipAndTranscode_ProgressThenComplete_ReturnsOk, TestSize.Level1)
{
    fake_->startBehavior = FakeStartBehavior::PROGRESS_THEN_COMPLETE;
    LivePhoto4dTranscodeOpts opts;
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        VALID_SRC_FD, 0, 0, VALID_DST_FD, -1, -1, opts);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(fake_->releaseCalls, 1);
}
