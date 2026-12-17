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

#ifndef OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_CODEC_H
#define OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_CODEC_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace Media {

/**
 * @brief 子弹时间兜底转码 codec 选项
 *
 * 默认值适配 4K5s → 2K4s 兜底场景：
 * - 输出 MPEG_4 容器
 * - 视频编码默认 H.264（兼容性最佳，微信朋友圈读取）
 * - 分辨率降至 2K（2048x1152，按源比例缩放，由上层设置）
 * - 色彩空间 BT709_LIMIT
 */
struct LivePhoto4dTranscodeOpts {
    /** 视频宽度，<=0 表示不强制重采样（保留源分辨率） */
    int32_t videoWidth = 0;
    /** 视频高度，<=0 表示不强制重采样 */
    int32_t videoHeight = 0;
    /** 视频码率(bps)，<=0 表示使用 codec 默认 */
    int32_t videoBitRate = 0;
};

/**
 * @brief 子弹时间兜底转码 codec 封装
 *
 * 基于 player_framework 的 TransCoder（异步回调模型）封装为同步接口，
 * 供 LivePhoto4dTranscodeOperations::GenerateDuplicateFiles 在锁外后台线程调用。
 *
 * 转码语义：通过 TransCoder::SetTimeRange 落地 [startMs, endMs] 区间裁剪。
 * startMs/endMs <0 表示不裁剪该侧边界（透传 -1 给接口：-1 表示从头/到结尾），
 * 两者均 <0 时不调用 SetTimeRange，做整段转码。
 * 调用方也可通过 srcOffset/srcSize 限定输入文件的字节范围。
 *
 * 线程安全：本类为静态工具类，无实例状态；内部通过 promise/future 同步异步回调，
 * 每次调用独立 TransCoder 实例，无并发冲突。
 *
 * 依赖方向：frameworks/innerkitsimpl/medialibrary_data_extension → player_framework:media_client
 */
class LivePhoto4dTranscodeCodec {
public:
    /**
     * @brief 同步转码（支持时间区间裁剪）
     *
     * @param srcFd   源视频文件描述符（调用方持有，本方法不关闭）
     * @param srcOffset 源文件起始偏移（一般 0）
     * @param srcSize   源文件有效长度（<=0 表示到文件末尾）
     * @param dstFd   目标文件描述符（调用方持有，本方法不关闭）
     * @param startMs 期望裁剪起始时间（毫秒），<0 表示从开头（透传 -1 给 SetTimeRange）
     * @param endMs   期望裁剪结束时间（毫秒），<0 表示到结尾（透传 -1 给 SetTimeRange）
     * @param opts    转码选项
     * @return 0 成功，其余失败（E_FAIL 等）
     *
     * 注意：本方法会阻塞当前线程直到转码完成或失败，禁止在主线程调用（项目宪法）。
     *      startMs/endMs 均 <0 时做整段转码（不调用 SetTimeRange）；
     *      否则在 SetOutputFormat 之后、Prepare 之前调用 SetTimeRange 落地裁剪。
     */
    static int32_t ClipAndTranscode(int32_t srcFd, int64_t srcOffset, int64_t srcSize,
        int32_t dstFd, int64_t startMs, int64_t endMs, const LivePhoto4dTranscodeOpts &opts);

private:
    LivePhoto4dTranscodeCodec() = default;
    ~LivePhoto4dTranscodeCodec() = default;
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_CODEC_H
