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

#ifndef OHOS_MEDIA_LIVE_PHOTO_4D_TRANSCODE_CODEC_TEST_H
#define OHOS_MEDIA_LIVE_PHOTO_4D_TRANSCODE_CODEC_TEST_H

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>

#include "transcoder.h"

namespace OHOS {
namespace Media {

/**
 * @brief Start() 触发回调的行为，用于驱动 SyncTranscoderCallback 的各分支
 */
enum class FakeStartBehavior {
    COMPLETE = 0,               // 仅 OnInfo(COMPLETED) 一次
    ERROR,                      // 仅 OnError 一次
    COMPLETE_TWICE,             // OnInfo(COMPLETED) 两次，覆盖 finished_ 早返回
    ERROR_TWICE,                // OnError 两次，覆盖 finished_ 早返回
    PROGRESS_THEN_COMPLETE,      // 先 OnInfo(进度) 再 OnInfo(COMPLETED)，覆盖 type != COMPLETED 分支
    NO_CALLBACK                 // 不触发任何回调
};

constexpr int32_t PROGRESS_HALF = 50;
constexpr int32_t PROGRESS_COMPLETE = 100;

/**
 * @brief 测试替身：实现 TransCoder 接口，可配置每个 setter 的返回值并捕获入参
 *
 * 说明：本类不是对被测类的重写，而是对被测函数所依赖的外部 TransCoder 接口的隔离替身。
 *      通过 fake_transcoder_factory.cpp 覆盖 TransCoderFactory::CreateTransCoder 注入。
 */
class FakeTransCoder : public TransCoder {
public:
    int32_t retSetTransCoderCallback { 0 };
    int32_t retSetInputFile { 0 };
    int32_t retSetOutputFile { 0 };
    int32_t retSetOutputFormat { 0 };
    int32_t retSetVideoEncoder { 0 };
    int32_t retSetAudioEncoder { 0 };
    int32_t retSetVideoSize { 0 };
    int32_t retSetVideoEncodingBitRate { 0 };
    int32_t retSetColorSpace { 0 };
    int32_t retSetTimeRange { 0 };
    int32_t retPrepare { 0 };
    int32_t retStart { 0 };
    int32_t retRelease { 0 };

    FakeStartBehavior startBehavior { FakeStartBehavior::COMPLETE };
    int32_t startErrorCode { -1 };

    // 调用次数统计
    int32_t setVideoSizeCalls { 0 };
    int32_t setVideoBitRateCalls { 0 };
    int32_t setTimeRangeCalls { 0 };
    int32_t prepareCalls { 0 };
    int32_t startCalls { 0 };
    int32_t releaseCalls { 0 };

    // 入参捕获
    int32_t capturedSrcFd { -1 };
    int64_t capturedSrcOffset { -1 };
    int64_t capturedSrcSize { -1 };
    int32_t capturedDstFd { -1 };
    OutputFormatType capturedFormat { FORMAT_DEFAULT };
    VideoCodecFormat capturedVideoEncoder { VideoCodecFormat::VIDEO_DEFAULT };
    AudioCodecFormat capturedAudioEncoder { AudioCodecFormat::AUDIO_DEFAULT };
    int32_t capturedVideoWidth { -1 };
    int32_t capturedVideoHeight { -1 };
    int32_t capturedBitRate { -1 };
    TranscoderColorSpace capturedColorSpace { TRANSCODER_COLORSPACE_NONE };
    int64_t capturedTimeStart { -100 };
    int64_t capturedTimeEnd { -100 };

    std::shared_ptr<TransCoderCallback> callback_;

    int32_t SetOutputFormat(OutputFormatType format) override
    {
        capturedFormat = format;
        return retSetOutputFormat;
    }

    int32_t SetVideoEncoder(VideoCodecFormat encoder) override
    {
        capturedVideoEncoder = encoder;
        return retSetVideoEncoder;
    }

    int32_t SetVideoEncodingBitRate(int32_t rate) override
    {
        ++setVideoBitRateCalls;
        capturedBitRate = rate;
        return retSetVideoEncodingBitRate;
    }

    int32_t SetVideoSize(int32_t videoFrameWidth, int32_t videoFrameHeight) override
    {
        ++setVideoSizeCalls;
        capturedVideoWidth = videoFrameWidth;
        capturedVideoHeight = videoFrameHeight;
        return retSetVideoSize;
    }

    int32_t SetColorSpace(TranscoderColorSpace colorSpaceFormat) override
    {
        capturedColorSpace = colorSpaceFormat;
        return retSetColorSpace;
    }

    int32_t SetDestHDRMode(DestHDRMode mode) override
    {
        (void)mode;
        return 0;
    }

    int32_t SetEnableBFrame(bool enableBFrame) override
    {
        (void)enableBFrame;
        return 0;
    }

    int32_t SetVideoBitrateMode(int32_t bitrateMode) override
    {
        (void)bitrateMode;
        return 0;
    }

    int32_t SetVideoSqrFactor(int32_t sqrFactor) override
    {
        (void)sqrFactor;
        return 0;
    }

    int32_t SetAudioEncoder(AudioCodecFormat encoder) override
    {
        capturedAudioEncoder = encoder;
        return retSetAudioEncoder;
    }

    int32_t SetAudioEncodingBitRate(int32_t bitRate) override
    {
        (void)bitRate;
        return 0;
    }

    int32_t SetInputFile(int32_t fd, int64_t offset, int64_t size) override
    {
        capturedSrcFd = fd;
        capturedSrcOffset = offset;
        capturedSrcSize = size;
        return retSetInputFile;
    }

    int32_t SetOutputFile(int32_t fd) override
    {
        capturedDstFd = fd;
        return retSetOutputFile;
    }

    int32_t SetTransCoderCallback(const std::shared_ptr<TransCoderCallback> &callback) override
    {
        callback_ = callback;
        return retSetTransCoderCallback;
    }

    int32_t Prepare() override
    {
        ++prepareCalls;
        return retPrepare;
    }

    int32_t Start() override
    {
        ++startCalls;
        if (callback_ != nullptr) {
            switch (startBehavior) {
                case FakeStartBehavior::COMPLETE:
                    callback_->OnInfo(INFO_TYPE_TRANSCODER_COMPLETED, 0);
                    break;
                case FakeStartBehavior::ERROR:
                    callback_->OnError(startErrorCode, "fake error");
                    break;
                case FakeStartBehavior::COMPLETE_TWICE:
                    callback_->OnInfo(INFO_TYPE_TRANSCODER_COMPLETED, 0);
                    callback_->OnInfo(INFO_TYPE_TRANSCODER_COMPLETED, 0);
                    break;
                case FakeStartBehavior::ERROR_TWICE:
                    callback_->OnError(startErrorCode, "fake error");
                    callback_->OnError(startErrorCode, "fake error");
                    break;
                case FakeStartBehavior::PROGRESS_THEN_COMPLETE:
                    callback_->OnInfo(INFO_TYPE_PROGRESS_UPDATE, PROGRESS_HALF);
                    callback_->OnInfo(INFO_TYPE_TRANSCODER_COMPLETED, PROGRESS_COMPLETE);
                    break;
                case FakeStartBehavior::NO_CALLBACK:
                default:
                    break;
            }
        }
        return retStart;
    }

    int32_t Pause() override
    {
        return 0;
    }

    int32_t Resume() override
    {
        return 0;
    }

    int32_t Cancel() override
    {
        return 0;
    }

    int32_t Release() override
    {
        ++releaseCalls;
        return retRelease;
    }

    int32_t AddWatermark(std::shared_ptr<AVBuffer> &waterMarkBuffer, int32_t width, int32_t height) override
    {
        (void)waterMarkBuffer;
        (void)width;
        (void)height;
        return 0;
    }

    int32_t SetTimeRange(int64_t startTime, int64_t endTime) override
    {
        ++setTimeRangeCalls;
        capturedTimeStart = startTime;
        capturedTimeEnd = endTime;
        return retSetTimeRange;
    }
};

// 全局注入点，由 fake_transcoder_factory.cpp 定义。
// CreateTransCoder 返回该指针；测试将其设置为 FakeTransCoder 或 nullptr。
extern std::shared_ptr<TransCoder> g_fakeTransCoder;

class LivePhoto4dTranscodeCodecTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp() override;
    void TearDown() override;

    std::shared_ptr<FakeTransCoder> fake_;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_LIVE_PHOTO_4D_TRANSCODE_CODEC_TEST_H
