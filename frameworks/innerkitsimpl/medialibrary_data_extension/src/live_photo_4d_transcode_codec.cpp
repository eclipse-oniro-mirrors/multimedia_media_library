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

#define MLOG_TAG "LivePhoto4dTranscodeCodec"

#include "live_photo_4d_transcode_codec.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>

#include "media_log.h"
#include "medialibrary_errno.h"
#include "transcoder.h"

namespace OHOS {
namespace Media {
namespace {
// 转码完成等待上限（毫秒）。4K5s→2K4s 兜底转码典型耗时数秒，留足余量。
constexpr int32_t TRANSCODE_TIMEOUT_MS = 60 * 1000;

/**
 * @brief 同步回调适配器：将 TransCoder 异步回调转为 promise/future 同步等待
 */
class SyncTranscoderCallback : public TransCoderCallback {
public:
    SyncTranscoderCallback() = default;
    ~SyncTranscoderCallback() override = default;

    void OnError(int32_t errorCode, const std::string &errorMsg) override
    {
        MEDIA_ERR_LOG("Transcoder OnError code=%{public}d msg=%{public}s", errorCode, errorMsg.c_str());
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (finished_) {
                return;
            }
            finished_ = true;
            errCode_ = errorCode;
        }
        cv_.notify_one();
    }

    void OnInfo(int32_t type, int32_t extra) override
    {
        if (type == INFO_TYPE_TRANSCODER_COMPLETED) {
            MEDIA_INFO_LOG("Transcoder completed, extra=%{public}d", extra);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (finished_) {
                    return;
                }
                finished_ = true;
                errCode_ = 0;
            }
            cv_.notify_one();
        }
    }

    int32_t WaitForComplete(int32_t timeoutMs)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
            [this] { return finished_.load(); })) {
            return errCode_;
        }
        MEDIA_ERR_LOG("Transcoder WaitForComplete timeout, timeoutMs=%{public}d", timeoutMs);
        return E_FAIL;
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> finished_ { false };
    int32_t errCode_ { E_FAIL };
};
} // namespace

int32_t LivePhoto4dTranscodeCodec::ClipAndTranscode(int32_t srcFd, int64_t srcOffset, int64_t srcSize,
    int32_t dstFd, int64_t startMs, int64_t endMs, const LivePhoto4dTranscodeOpts &opts)
{
    if (srcFd < 0 || dstFd < 0) {
        MEDIA_ERR_LOG("ClipAndTranscode invalid fd, src=%{public}d dst=%{public}d", srcFd, dstFd);
        return E_INVALID_ARGUMENTS;
    }
    auto transCoder = TransCoderFactory::CreateTransCoder();
    if (transCoder == nullptr) {
        MEDIA_ERR_LOG("ClipAndTranscode create TransCoder failed (UNSUPPORT_TRANSCODER?)");
        return E_FAIL;
    }
    auto cb = std::make_shared<SyncTranscoderCallback>();
    if (cb == nullptr) {
        MEDIA_ERR_LOG("ClipAndTranscode new callback failed");
        return E_FAIL;
    }
    if (transCoder->SetTransCoderCallback(cb) != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode SetTransCoderCallback failed");
        return E_FAIL;
    }
    if (transCoder->SetInputFile(srcFd, srcOffset, srcSize) != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode SetInputFile failed");
        return E_FAIL;
    }
    if (transCoder->SetOutputFile(dstFd) != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode SetOutputFile failed");
        return E_FAIL;
    }
    if (transCoder->SetOutputFormat(FORMAT_MPEG_4) != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode SetOutputFormat failed");
        return E_FAIL;
    }
    // 视频编码：H.264（枚举名 H264，兼容性最佳，微信朋友圈可读）
    if (transCoder->SetVideoEncoder(VideoCodecFormat::H264) != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode SetVideoEncoder H264 failed");
        return E_FAIL;
    }
    // 音频编码：AAC-LC（MP4 容器标配）
    if (transCoder->SetAudioEncoder(AudioCodecFormat::AAC_LC) != 0) {
        MEDIA_WARN_LOG("ClipAndTranscode SetAudioEncoder AAC_LC failed, audio may be absent");
    }
    // 分辨率重采样（4K→2K 兜底），<=0 不设置
    if (opts.videoWidth > 0 && opts.videoHeight > 0) {
        if (transCoder->SetVideoSize(opts.videoWidth, opts.videoHeight) != 0) {
            MEDIA_WARN_LOG("ClipAndTranscode SetVideoSize %{public}dx%{public}d failed",
                opts.videoWidth, opts.videoHeight);
        }
    }
    if (opts.videoBitRate > 0) {
        if (transCoder->SetVideoEncodingBitRate(opts.videoBitRate) != 0) {
            MEDIA_WARN_LOG("ClipAndTranscode SetVideoEncodingBitRate %{public}d failed", opts.videoBitRate);
        }
    }
    // 色彩空间：沿用 media_call_transcode.cpp 的 BT709_LIMIT
    if (transCoder->SetColorSpace(TRANSCODER_COLORSPACE_BT709_LIMIT) != 0) {
        MEDIA_WARN_LOG("ClipAndTranscode SetColorSpace failed");
    }
    // 时间裁剪：通过 TransCoder::SetTimeRange 落地 [startMs, endMs] 区间裁剪。
    // 接口语义（transcoder.h）：startTime=-1 表示从头，endTime=-1 表示到结尾；
    // 必须在 SetOutputFormat 之后、Prepare 之前调用；不设置则整段转码。
    // 本方法约定：startMs/endMs <0 表示不裁剪该侧边界，直接透传 -1 给接口。
    bool needClip = (startMs >= 0 || endMs >= 0);
    if (needClip) {
        int64_t clipStart = (startMs >= 0) ? startMs : -1;
        int64_t clipEnd = (endMs >= 0) ? endMs : -1;
        if (transCoder->SetTimeRange(clipStart, clipEnd) != 0) {
            MEDIA_ERR_LOG("ClipAndTranscode SetTimeRange failed, start=%{public}lldms, end=%{public}lldms",
                static_cast<long long>(clipStart), static_cast<long long>(clipEnd));
            return E_FAIL;
        }
        MEDIA_INFO_LOG("ClipAndTranscode SetTimeRange ok, range=[%{public}lld,%{public}lld]ms",
            static_cast<long long>(clipStart), static_cast<long long>(clipEnd));
    } else {
        MEDIA_INFO_LOG("ClipAndTranscode whole-file transcode (no time range)");
    }
    if (transCoder->Prepare() != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode Prepare failed");
        return E_FAIL;
    }
    if (transCoder->Start() != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode Start failed");
        return E_FAIL;
    }
    // 同步等待完成（异步回调经 SyncTranscoderCallback 转 future）
    int32_t waitRet = cb->WaitForComplete(TRANSCODE_TIMEOUT_MS);
    // 无论成功失败都释放转码器资源
    transCoder->Release();
    if (waitRet != 0) {
        MEDIA_ERR_LOG("ClipAndTranscode failed, waitRet=%{public}d", waitRet);
        return E_FAIL;
    }
    MEDIA_INFO_LOG("ClipAndTranscode success, range=[%{public}lld,%{public}lld]ms",
        static_cast<long long>(startMs), static_cast<long long>(endMs));
    return E_OK;
}
} // namespace Media
} // namespace OHOS
