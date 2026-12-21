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

#define MLOG_TAG "MovingPhotoCoverTimeUtils"

#include "moving_photo_cover_time_utils.h"

#include <chrono>
#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "avcodec_errors.h"
#include "avdemuxer.h"
#include "avmuxer.h"
#include "avsource.h"
#include "directory_ex.h"
#include "media_exif.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "unique_fd.h"

using namespace OHOS::MediaAVCodec;

namespace OHOS {
namespace Media {
namespace {
// 动图为短时长视频，单样本远小于该容量；容量不足时重封装失败并保留原文件
constexpr int32_t REMUX_SAMPLE_BUFFER_SIZE = 8 * 1024 * 1024;
constexpr int64_t SOURCE_START_OFFSET = 0;
constexpr int32_t INVALID_TRACK_ID = -1;
// covertime 回读比对容差（ms），与浮点写入精度匹配
constexpr float COVER_TIME_EPSILON = 0.001f;

struct RemuxContext {
    std::string absVideoPath;
    std::string tempPath;
    int32_t trackCount = 0;
    // 源视频轨旋转角（tkhd display matrix），重封装必须保持，否则画面方向变化
    Plugins::VideoRotation rotation = Plugins::VIDEO_ROTATION_0;
    std::shared_ptr<AVSource> source = nullptr;
    std::shared_ptr<AVDemuxer> demuxer = nullptr;
    std::shared_ptr<AVMuxer> muxer = nullptr;
    std::shared_ptr<AVBuffer> buffer = nullptr;
    std::vector<int32_t> muxerTrackIds;
};

struct TempFileGuard {
    std::string path;
    bool keep = false;
    ~TempFileGuard()
    {
        if (!keep && !path.empty()) {
            unlink(path.c_str());
        }
    }
};

static bool BuildTempPath(const std::string &absVideoPath, std::string &tempPath)
{
    // 先规范化父目录（已存在的真实路径），再拼接临时文件名，避免使用未校验路径
    auto slashIndex = absVideoPath.find_last_of('/');
    CHECK_AND_RETURN_RET_LOG(slashIndex != std::string::npos && slashIndex > 0, false,
        "Invalid video path: %{private}s", absVideoPath.c_str());
    std::string realDir;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(absVideoPath.substr(0, slashIndex), realDir), false,
        "Failed to get real dir: %{private}s", absVideoPath.c_str());
    std::string fileName = absVideoPath.substr(slashIndex + 1);
    CHECK_AND_RETURN_RET_LOG(!realDir.empty() && !fileName.empty() &&
        fileName.find("..") == std::string::npos, false, "Invalid temp file name: %{private}s",
        fileName.c_str());
    auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    tempPath = realDir + "/" + fileName + ".tmp_" + std::to_string(getpid()) + "_" + std::to_string(now);
    return true;
}

static int32_t QueryTrackCount(const std::shared_ptr<AVSource> &source, int32_t &trackCount)
{
    Format sourceFormat;
    CHECK_AND_RETURN_RET_LOG(source->GetSourceFormat(sourceFormat) == AVCS_ERR_OK, E_AVMETADATA,
        "Failed to get source format");
    CHECK_AND_RETURN_RET_LOG(sourceFormat.GetIntValue(Tag::MEDIA_TRACK_COUNT, trackCount) &&
        trackCount > 0, E_AVMETADATA, "Invalid track count: %{public}d", trackCount);
    return E_OK;
}

static int32_t CreateSource(int32_t fd, int64_t fileSize, RemuxContext &ctx)
{
    ctx.source = AVSourceFactory::CreateWithFD(fd, SOURCE_START_OFFSET, fileSize);
    CHECK_AND_RETURN_RET_LOG(ctx.source != nullptr, E_AVMETADATA, "Failed to create AVSource");
    return QueryTrackCount(ctx.source, ctx.trackCount);
}

static int32_t BuildUserMeta(const std::shared_ptr<AVSource> &source, float newCoverTimeMs,
    std::shared_ptr<Meta> &userMeta)
{
    Format userMetaFormat;
    if (source->GetUserMeta(userMetaFormat) == AVCS_ERR_OK) {
        userMeta = userMetaFormat.GetMeta();
    }
    if (userMeta == nullptr) {
        userMeta = std::make_shared<Meta>();
    }
    CHECK_AND_RETURN_RET_LOG(userMeta != nullptr, E_ERR, "Failed to create user meta");
    userMeta->SetData(PHOTO_DATA_VIDEO_COVER_TIME, newCoverTimeMs);
    return E_OK;
}

static int32_t CreateMuxer(RemuxContext &ctx, int32_t tempFd, const std::shared_ptr<Meta> &userMeta)
{
    ctx.muxer = AVMuxerFactory::CreateAVMuxer(tempFd, Plugins::OutputFormat::MPEG_4);
    // E_NO_SUCH_FILE：muxer 插件不可用
    CHECK_AND_RETURN_RET_LOG(ctx.muxer != nullptr, E_NO_SUCH_FILE, "Failed to create AVMuxer");
    int32_t ret = ctx.muxer->SetUserMeta(userMeta);
    // E_INVALID_VALUES：userMeta 内容不被 muxer 接受
    CHECK_AND_RETURN_RET_LOG(ret == AVCS_ERR_OK, E_INVALID_VALUES,
        "Failed to set user meta, ret: %{public}d", ret);
    return E_OK;
}

static int32_t AddTracks(RemuxContext &ctx)
{
    ctx.muxerTrackIds.assign(ctx.trackCount, INVALID_TRACK_ID);
    for (int32_t i = 0; i < ctx.trackCount; ++i) {
        Format trackFormat;
        CHECK_AND_RETURN_RET_LOG(ctx.source->GetTrackFormat(trackFormat, static_cast<uint32_t>(i)) ==
            AVCS_ERR_OK, E_AVMETADATA, "Failed to get track format, index: %{public}d", i);
        std::shared_ptr<Meta> trackMeta = trackFormat.GetMeta();
        CHECK_AND_RETURN_RET_LOG(trackMeta != nullptr, E_AVMETADATA,
            "Track format meta is null, index: %{public}d", i);
        // 旋转角只存在于视频轨的 track format（source format 不含该 key），此处记录供 muxer 参数使用
        Plugins::VideoRotation rotation = Plugins::VIDEO_ROTATION_0;
        if (trackMeta->GetData(Tag::VIDEO_ROTATION, rotation)) {
            ctx.rotation = rotation;
        }
        int32_t muxerTrackId = INVALID_TRACK_ID;
        int32_t ret = ctx.muxer->AddTrack(muxerTrackId, trackMeta);
        CHECK_AND_RETURN_RET_LOG(ret == AVCS_ERR_OK, E_INVALID_VALUES,
            "Failed to add track, index: %{public}d, ret: %{public}d", i, ret);
        ctx.muxerTrackIds[i] = muxerTrackId;
    }
    return E_OK;
}

static std::shared_ptr<AVBuffer> CreateSampleBuffer()
{
    AVBufferConfig bufferConfig;
    // 必须指定可分配的内存类型，默认 UNKNOWN_MEMORY 会使 CreateAVBuffer 返回空指针
    bufferConfig.memoryType = MemoryType::VIRTUAL_MEMORY;
    bufferConfig.size = REMUX_SAMPLE_BUFFER_SIZE;
    return AVBuffer::CreateAVBuffer(bufferConfig);
}

static std::shared_ptr<Meta> BuildMuxerParam(const RemuxContext &ctx)
{
    auto param = std::make_shared<Meta>();
    // 源视频带旋转矩阵时需保持，否则重封装后画面方向会变化；
    // 旋转角来自视频轨 track format（AddTracks 已记录），source format 不含该 key
    param->SetData(Tag::VIDEO_ROTATION, ctx.rotation);
    // 与原相机录制布局保持一致：moov 前置，避免播放和元数据解析依赖文件尾部寻址
    constexpr int32_t enableMoovFront = 1;
    param->SetData(Tag::MEDIA_ENABLE_MOOV_FRONT, enableMoovFront);
    return param;
}

static int32_t StartRemux(RemuxContext &ctx)
{
    ctx.demuxer = AVDemuxerFactory::CreateWithSource(ctx.source);
    // E_NO_SUCH_FILE：demuxer 插件不可用
    CHECK_AND_RETURN_RET_LOG(ctx.demuxer != nullptr, E_NO_SUCH_FILE, "Failed to create AVDemuxer");
    for (int32_t i = 0; i < ctx.trackCount; ++i) {
        int32_t ret = ctx.demuxer->SelectTrackByID(static_cast<uint32_t>(i));
        CHECK_AND_RETURN_RET_LOG(ret == AVCS_ERR_OK, E_INVALID_VALUES,
            "Failed to select track, index: %{public}d, ret: %{public}d", i, ret);
    }
    int32_t paramRet = ctx.muxer->SetParameter(BuildMuxerParam(ctx));
    CHECK_AND_RETURN_RET_LOG(paramRet == AVCS_ERR_OK, E_INVALID_VALUES,
        "Failed to set muxer param, ret: %{public}d", paramRet);
    int32_t startRet = ctx.muxer->Start();
    CHECK_AND_RETURN_RET_LOG(startRet == AVCS_ERR_OK, E_INVALID_VALUES,
        "Failed to start muxer, ret: %{public}d", startRet);
    return E_OK;
}

static bool IsEosBuffer(const std::shared_ptr<AVBuffer> &buffer)
{
    return buffer != nullptr && (buffer->flag_ & static_cast<uint32_t>(AVBufferFlag::EOS)) != 0;
}

static int32_t WriteOneSample(RemuxContext &ctx, int32_t trackIndex)
{
    int32_t writeRet = ctx.muxer->WriteSample(static_cast<uint32_t>(ctx.muxerTrackIds[trackIndex]), ctx.buffer);
    CHECK_AND_RETURN_RET_LOG(writeRet == AVCS_ERR_OK, E_INVALID_VALUES,
        "Failed to write sample, index: %{public}d, ret: %{public}d", trackIndex, writeRet);
    return E_OK;
}

static int32_t CopyTrackSamples(RemuxContext &ctx, int32_t trackIndex, int32_t &sampleCount)
{
    // 每条轨道使用独立缓冲区：复用同一 buffer 会残留上一轨道的 EOS 标记，导致后续轨道零样本
    ctx.buffer = CreateSampleBuffer();
    CHECK_AND_RETURN_RET_LOG(ctx.buffer != nullptr, E_INVALID_VALUES, "Failed to create sample buffer");
    int32_t readRet = AVCS_ERR_OK;
    bool eos = false;
    // 解封装侧 EOS 可能通过 buffer flag 而非错误码表达，两者都要判，避免死循环
    while (readRet == AVCS_ERR_OK && !eos) {
        readRet = ctx.demuxer->ReadSampleBuffer(static_cast<uint32_t>(trackIndex), ctx.buffer);
        if (readRet == AVCS_ERR_END_OF_STREAM) {
            eos = true;
            continue;
        }
        CHECK_AND_RETURN_RET_LOG(readRet == AVCS_ERR_OK, E_AVMETADATA,
            "Failed to read sample, index: %{public}d, ret: %{public}d", trackIndex, readRet);
        eos = IsEosBuffer(ctx.buffer);
        if (eos) {
            continue;
        }
        int32_t ret = WriteOneSample(ctx, trackIndex);
        CHECK_AND_RETURN_RET(ret == E_OK, ret);
        ++sampleCount;
    }
    return E_OK;
}

static int32_t CopySamples(RemuxContext &ctx)
{
    for (int32_t trackIndex = 0; trackIndex < ctx.trackCount; ++trackIndex) {
        int32_t sampleCount = 0;
        int32_t ret = CopyTrackSamples(ctx, trackIndex, sampleCount);
        CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to copy samples, index: %{public}d", trackIndex);
        MEDIA_INFO_LOG("Remux track %{public}d done, samples: %{public}d", trackIndex, sampleCount);
    }
    return E_OK;
}

static int32_t FinishMuxer(RemuxContext &ctx)
{
    int32_t stopRet = ctx.muxer->Stop();
    CHECK_AND_RETURN_RET_LOG(stopRet == AVCS_ERR_OK, E_INVALID_VALUES,
        "Failed to stop muxer, ret: %{public}d", stopRet);
    ctx.buffer.reset();
    ctx.demuxer.reset();
    ctx.muxer.reset();
    ctx.source.reset();
    return E_OK;
}

static bool ReadCoverTimeFromUserMeta(const std::shared_ptr<Meta> &userMeta, float &coverTimeMs)
{
    // 写入时使用 float；回读兼容 double，避免封装/解封装类型差异造成误判
    if (userMeta->GetData(PHOTO_DATA_VIDEO_COVER_TIME, coverTimeMs)) {
        return true;
    }
    double coverTimeMsDouble = 0.0;
    if (!userMeta->GetData(PHOTO_DATA_VIDEO_COVER_TIME, coverTimeMsDouble)) {
        return false;
    }
    coverTimeMs = static_cast<float>(coverTimeMsDouble);
    return true;
}

static int32_t VerifyUserMeta(const std::shared_ptr<AVSource> &source, float expectedCoverTimeMs)
{
    Format userMetaFormat;
    int32_t ret = source->GetUserMeta(userMetaFormat);
    CHECK_AND_RETURN_RET_LOG(ret == AVCS_ERR_OK, E_AVMETADATA,
        "Failed to read remux output user meta, ret: %{public}d", ret);
    std::shared_ptr<Meta> userMeta = userMetaFormat.GetMeta();
    CHECK_AND_RETURN_RET_LOG(userMeta != nullptr, E_AVMETADATA, "Remux output user meta is null");
    float coverTimeMs = 0.0f;
    CHECK_AND_RETURN_RET_LOG(ReadCoverTimeFromUserMeta(userMeta, coverTimeMs), E_AVMETADATA,
        "Remux output has no covertime");
    CHECK_AND_RETURN_RET_LOG(std::fabs(coverTimeMs - expectedCoverTimeMs) < COVER_TIME_EPSILON, E_AVMETADATA,
        "Remux covertime mismatch, expect: %{public}f, actual: %{public}f", expectedCoverTimeMs, coverTimeMs);
    return E_OK;
}

static int32_t VerifyTempOutput(int32_t fd, int32_t expectedTrackCount, float expectedCoverTimeMs,
    Plugins::VideoRotation expectedRotation)
{
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(fd, &st) == 0, E_HAS_FS_ERROR,
        "Failed to get temp file state, errno: %{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(st.st_size > 0, E_AVMETADATA,
        "Remux output is empty, size: %{public}lld", static_cast<long long>(st.st_size));
    // 使用独立 fd 校验，避免校验对象影响调用方 fd 的生命周期
    UniqueFd verifyFd(dup(fd));
    CHECK_AND_RETURN_RET_LOG(verifyFd.Get() >= 0, E_HAS_FS_ERROR,
        "Failed to dup temp fd, errno: %{public}d", errno);
    std::shared_ptr<AVSource> source = AVSourceFactory::CreateWithFD(verifyFd.Get(), SOURCE_START_OFFSET,
        st.st_size);
    CHECK_AND_RETURN_RET_LOG(source != nullptr, E_AVMETADATA,
        "Remux output is not readable, size: %{public}lld", static_cast<long long>(st.st_size));
    int32_t trackCount = 0;
    int32_t ret = QueryTrackCount(source, trackCount);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK && trackCount >= expectedTrackCount, E_AVMETADATA,
        "Remux output track count invalid, expect: %{public}d, actual: %{public}d",
        expectedTrackCount, trackCount);
    // 旋转角必须与源一致：muxer 只接受 SetParameter 传入的旋转，丢失会导致画面方向变化；
    // 未读到该 key 时按 0 处理，避免 key 缺失时误判为通过
    Plugins::VideoRotation actualRotation = Plugins::VIDEO_ROTATION_0;
    for (int32_t i = 0; i < trackCount; ++i) {
        Format trackFormat;
        if (source->GetTrackFormat(trackFormat, static_cast<uint32_t>(i)) != AVCS_ERR_OK ||
            trackFormat.GetMeta() == nullptr) {
            continue;
        }
        if (trackFormat.GetMeta()->GetData(Tag::VIDEO_ROTATION, actualRotation)) {
            break;
        }
    }
    CHECK_AND_RETURN_RET_LOG(actualRotation == expectedRotation, E_AVMETADATA,
        "Remux output rotation mismatch, expect: %{public}d, actual: %{public}d",
        static_cast<int32_t>(expectedRotation), static_cast<int32_t>(actualRotation));
    ret = VerifyUserMeta(source, expectedCoverTimeMs);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Remux output user meta verification failed");
    MEDIA_INFO_LOG("Remux output verified, size: %{public}lld, tracks: %{public}d, covertime: %{public}f,"
        " rotation: %{public}d", static_cast<long long>(st.st_size), trackCount, expectedCoverTimeMs,
        static_cast<int32_t>(expectedRotation));
    return E_OK;
}

static int32_t CommitTempFile(const RemuxContext &ctx, UniqueFd &tempFd, float coverTimeMs)
{
    int32_t ret = VerifyTempOutput(tempFd.Get(), ctx.trackCount, coverTimeMs, ctx.rotation);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Remux output verification failed");
    CHECK_AND_RETURN_RET_LOG(fsync(tempFd.Get()) == 0, E_HAS_FS_ERROR,
        "Failed to fsync temp file, errno: %{public}d", errno);
    int32_t tempFdValue = tempFd.Release();
    if (tempFdValue >= 0) {
        close(tempFdValue);
    }
    CHECK_AND_RETURN_RET_LOG(rename(ctx.tempPath.c_str(), ctx.absVideoPath.c_str()) == 0, E_HAS_FS_ERROR,
        "Failed to replace video, errno: %{public}d", errno);
    return E_OK;
}
} // namespace

int32_t MovingPhotoCoverTimeUtils::RewriteCoverTime(const std::string &videoPath, float newCoverTimeMs)
{
    // 写元数据方式与 Camera MovieFileConsumer::SetMovieFileConfigToMuxer 一致（AVMuxer::SetUserMeta）；
    // 既有视频无原地编辑接口，因此 demux 后重封装到同目录临时文件，再 rename 替换。
    std::string absVideoPath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(videoPath, absVideoPath), E_HAS_FS_ERROR,
        "Failed to get real path: %{private}s", videoPath.c_str());
    UniqueFd srcFd(open(absVideoPath.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(srcFd.Get() >= 0, E_HAS_FS_ERROR,
        "Failed to open video: %{private}s, errno: %{public}d", absVideoPath.c_str(), errno);
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(srcFd.Get(), &st) == 0, E_HAS_FS_ERROR,
        "Failed to get file state, errno: %{public}d", errno);

    RemuxContext ctx;
    ctx.absVideoPath = absVideoPath;
    int32_t ret = CreateSource(srcFd.Get(), static_cast<int64_t>(st.st_size), ctx);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to prepare source");
    std::shared_ptr<Meta> userMeta = nullptr;
    ret = BuildUserMeta(ctx.source, newCoverTimeMs, userMeta);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to build user meta");

    CHECK_AND_RETURN_RET_LOG(BuildTempPath(absVideoPath, ctx.tempPath), E_HAS_FS_ERROR,
        "Failed to build temp path: %{private}s", absVideoPath.c_str());
    TempFileGuard tempGuard { ctx.tempPath };
    UniqueFd tempFd(open(ctx.tempPath.c_str(), O_RDWR | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR));
    CHECK_AND_RETURN_RET_LOG(tempFd.Get() >= 0, E_HAS_FS_ERROR,
        "Failed to create temp file: %{private}s, errno: %{public}d", ctx.tempPath.c_str(), errno);
    // rename 会整体替换 inode，需保留原文件权限位
    CHECK_AND_RETURN_RET_LOG(fchmod(tempFd.Get(), st.st_mode) == 0, E_HAS_FS_ERROR,
        "Failed to chmod temp file, errno: %{public}d", errno);
    ret = CreateMuxer(ctx, tempFd.Get(), userMeta);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to create muxer");
    ret = AddTracks(ctx);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to add tracks");
    ret = StartRemux(ctx);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to start remux");
    ret = CopySamples(ctx);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to copy samples");
    ret = FinishMuxer(ctx);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to stop muxer");
    ret = CommitTempFile(ctx, tempFd, newCoverTimeMs);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to commit temp file");
    tempGuard.keep = true;
    MEDIA_INFO_LOG("Rewrite covertime success, video: %{private}s, covertime: %{public}f",
        absVideoPath.c_str(), newCoverTimeMs);
    return E_OK;
}} // namespace Media
} // namespace OHOS
