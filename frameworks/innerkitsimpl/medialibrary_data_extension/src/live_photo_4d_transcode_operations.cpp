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

#define MLOG_TAG "LivePhoto4dTranscodeOperations"

#include "live_photo_4d_transcode_operations.h"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fdsan_fd.h"
#include "live_photo_4d_transcode_codec.h"
#include "media_edit_utils.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "moving_photo_file_utils.h"
#include "transcode_compatible_info_operations.h"

namespace OHOS {
namespace Media {
namespace {
// 兜底视频文件名
constexpr const char *DUPLICATE_VIDEO_NAME = "livephoto_4d_transcode_video.mp4";
// editdata 根目录标识，用于路径校验（与 MediaPathUtils 的 EDITDATA_BUCKET ".editData" 大小写一致）
constexpr const char *EDITDATA_TOKEN = ".editData";
// 路径穿越校验：禁止包含 ".." 段
constexpr const char *PATH_TRAVERSAL_TOKEN = "..";
// 输出文件权限：仅本用户读写（用户隔离）
static const mode_t CHOWN_RW_USR_GRP = 0600;
// 目录权限：仅本用户可访问（用户隔离）
static const mode_t OWNER_DIR_PERM = 0700;
// 秒转毫秒
constexpr int64_t US_TO_MS = 1000; // 微秒 → 毫秒

// 真实路径前缀校验：解析后的绝对路径必须包含 .editdata 段
bool IsPathWithinEditData(const std::string &realPath)
{
    if (realPath.empty()) {
        return false;
    }
    if (realPath.find(PATH_TRAVERSAL_TOKEN) != std::string::npos) {
        return false;
    }
    return realPath.find(EDITDATA_TOKEN) != std::string::npos;
}

// 单文件大小查询辅助
int64_t GetFileSize(const std::string &path)
{
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
        return 0;
    }
    return static_cast<int64_t>(st.st_size);
}

// 单文件删除辅助
bool RemoveFile(const std::string &path)
{
    if (access(path.c_str(), F_OK) != 0) {
        // 文件不存在视为删除成功
        return true;
    }
    return remove(path.c_str()) == 0;
}

// 目录创建辅助（递归）
bool EnsureDirectory(const std::string &dir)
{
    if (dir.empty()) {
        return false;
    }
    if (access(dir.c_str(), F_OK) == 0) {
        return true;
    }
    // 逐级创建，mode 0700 仅本用户可访问（用户隔离）
    std::string current;
    for (size_t i = 0; i < dir.size(); ++i) {
        current += dir[i];
        if (dir[i] == '/' && current.size() > 1) {
            if (access(current.c_str(), F_OK) != 0) {
                if (mkdir(current.c_str(), OWNER_DIR_PERM) != 0 && errno != EEXIST) {
                    MEDIA_ERR_LOG("EnsureDirectory mkdir failed, dir=%{public}s, errno=%{public}d",
                        current.c_str(), errno);
                    return false;
                }
            }
        }
    }
    if (access(dir.c_str(), F_OK) != 0) {
        if (mkdir(dir.c_str(), OWNER_DIR_PERM) != 0 && errno != EEXIST) {
            return false;
        }
    }
    return true;
}
} // namespace

std::string LivePhoto4dTranscodeOperations::BuildDuplicateDir(const std::string &photoPath, int32_t userId)
{
    // 兜底文件直接生成在 .editData/<相对照片路径>/ 下，与照片同名目录平级，
    // 不再创建 livephoto_4d_transcode 子目录。
    return MediaEditUtils::GetEditDataDirForCloud(photoPath, userId);
}

bool LivePhoto4dTranscodeOperations::IsDirWithinEditData(const std::string &dir)
{
    if (dir.empty() || dir.find(PATH_TRAVERSAL_TOKEN) != std::string::npos) {
        return false;
    }
    // 拼接后校验真实路径前缀，防止符号链接绕过
    char resolved[PATH_MAX] = {0};
    if (realpath(dir.c_str(), resolved) == nullptr) {
        // 目录可能尚未创建，回退到父目录校验
        std::string parent = dir;
        size_t pos = parent.find_last_of('/');
        if (pos == std::string::npos || pos == 0) {
            return false;
        }
        parent = parent.substr(0, pos);
        if (realpath(parent.c_str(), resolved) == nullptr) {
            MEDIA_ERR_LOG("IsDirWithinEditData realpath failed, dir=%{public}s, errno=%{public}d",
                dir.c_str(), errno);
            return false;
        }
    }
    return IsPathWithinEditData(std::string(resolved));
}

int32_t LivePhoto4dTranscodeOperations::GenerateDuplicateFiles(const std::string &photoPath,
    int32_t userId, const LivePhoto4dClipRange &range)
{
    if (photoPath.empty()) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles invalid photoPath");
        return E_INVALID_ARGUMENTS;
    }
    std::string dir = BuildDuplicateDir(photoPath, userId);
    if (dir.empty() || !EnsureDirectory(dir) || !IsDirWithinEditData(dir)) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles EnsureDirectory or prefix check failed, dir=%{public}s", dir.c_str());
        return E_FAIL;
    }

    std::string videoPath = dir + "/" + DUPLICATE_VIDEO_NAME;

    // 生成视频文件（裁剪后视频，<=4s）
    //    图片兜底复用原有 HEIF 兜底（transcode.jpg），此处不生成图片文件。
    //    底座 codec 接入：通过 LivePhoto4dTranscodeCodec 调用 player_framework TransCoder，
    //    使用 SetTimeRange 落地 [startMs, endMs] 区间裁剪。
    //    编译开关 LIVE_PHOTO_4D_TRANSCODE_STUB：仅 Stub 构建启用空文件占位，release 构建走真实 codec。
    // 1. 获取源动图视频路径（子弹时间动图的 video 部分）
    std::string srcVideoPath = MovingPhotoFileUtils::GetMovingPhotoVideoPath(photoPath, userId);
    if (srcVideoPath.empty()) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles GetMovingPhotoVideoPath failed, photoPath=%{public}s",
            photoPath.c_str());
        return E_FAIL;
    }
    // 2. 打开源视频 fd（只读）
    FdsanFd srcFd(open(srcVideoPath.c_str(), O_RDONLY));
    if (srcFd.Get() <= 0) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles open src failed, errno=%{public}d", errno);
        return E_FAIL;
    }
    // 3. 获取源文件大小（用于 SetInputFile 的 size 参数）
    struct stat srcStat;
    if (stat(srcVideoPath.c_str(), &srcStat) != 0) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles stat src failed, errno=%{public}d", errno);
        return E_FAIL;
    }
    int64_t srcSize = static_cast<int64_t>(srcStat.st_size);
    // 4. 打开目标视频 fd（只写创建）
    FdsanFd dstFd(open(videoPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, CHOWN_RW_USR_GRP));
    if (dstFd.Get() <= 0) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles open dst failed, path=%{public}s, errno=%{public}d",
            videoPath.c_str(), errno);
        return E_FAIL;
    }
    // 5. 转码（带时间区间裁剪，通过 TransCoder::SetTimeRange 落地）
    int64_t startMs = range.startTime / US_TO_MS; // 裁剪区间单位微秒，SetTimeRange 单位毫秒
    int64_t endMs = range.endTime / US_TO_MS;
    // 裁剪区间退化保护：endMs<=startMs 会导致 SetTimeRange 产出空视频或 codec 错误。
    // 典型场景：希区柯克/格莱美缺失 cover_position（前动图时长为 0），公式返回零区间。
    // 此时退化为整段转码（startMs/endMs=-1 表示不裁剪），保证仍能产出可播放的兜底视频，
    // 避免整个兜底流程失败回退原资产（不支持 4D 的应用将无法播放）。
    if (endMs <= startMs) {
        MEDIA_WARN_LOG("GenerateDuplicateFiles invalid clip range, fallback to whole-file transcode, "
            "startMs=%{public}lld, endMs=%{public}lld",
            static_cast<long long>(startMs), static_cast<long long>(endMs));
        startMs = -1;
        endMs = -1;
    }
    LivePhoto4dTranscodeOpts opts; // 使用默认转码参数（保留源分辨率/码率）
    int32_t ret = LivePhoto4dTranscodeCodec::ClipAndTranscode(
        srcFd.Get(), 0, srcSize, dstFd.Get(), startMs, endMs, opts);
    // fd 由 FdsanFd 析构自动关闭
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GenerateDuplicateFiles ClipAndTranscode failed, ret=%{public}d", ret);
        RemoveFile(videoPath); // 清理失败的输出文件
        return ret;
    }
    MEDIA_INFO_LOG("GenerateDuplicateFiles success, range=[%{public}lld,%{public}lld]ms",
        static_cast<long long>(startMs), static_cast<long long>(endMs));
    return E_OK;
}

int64_t LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(const std::string &photoPath, int32_t userId,
    const LivePhoto4dTranscodeConfig &config)
{
    if (photoPath.empty()) {
        return 0;
    }
    // 按 config 转码组合决定三部分（图片/extraData/视频）各取原文件还是兜底文件。
    // config 语义：字段表示调用方是否支持该能力，false=不支持 → 转码 → 取兜底文件：
    // - assetCompatible=false：图片部分取 HEIF 兜底 transcode.jpg，否则取原照片文件
    // - supportedLivePhoto4d=false：视频部分取 4D 兜底视频，否则取原视频文件
    // - extraData 均保留原文件
    std::string dir = BuildDuplicateDir(photoPath, userId);
    std::string duplicateVideoPath = dir + "/" + DUPLICATE_VIDEO_NAME;
    std::string transCodeImagePath = MediaEditUtils::GetTransCodePath(photoPath, userId);
    std::string extraDataPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(photoPath, userId);
    std::string sourceVideoPath = MovingPhotoFileUtils::GetMovingPhotoVideoPath(photoPath, userId);

    int64_t imageSize = !config.assetCompatible ? GetFileSize(transCodeImagePath) : GetFileSize(photoPath);
    int64_t videoSize = !config.supportedLivePhoto4d ? GetFileSize(duplicateVideoPath)
        : GetFileSize(sourceVideoPath);
    int64_t extraDataSize = GetFileSize(extraDataPath);
    return imageSize + videoSize + extraDataSize;
}

int32_t LivePhoto4dTranscodeOperations::DeleteDuplicateFiles(const std::string &photoPath, int32_t userId)
{
    if (photoPath.empty()) {
        return E_INVALID_ARGUMENTS;
    }
    std::string dir = BuildDuplicateDir(photoPath, userId);
    std::string videoPath = dir + "/" + DUPLICATE_VIDEO_NAME;

    // 仅删除 video 文件；图片文件复用 HEIF 兜底，由原兜底清理逻辑管理
    if (!RemoveFile(videoPath)) {
        MEDIA_ERR_LOG("DeleteDuplicateFiles remove video failed, path=%{public}s", videoPath.c_str());
        return E_FAIL;
    }
    MEDIA_INFO_LOG("DeleteDuplicateFiles success, videoPath=%{public}s", videoPath.c_str());
    return E_OK;
}
} // namespace Media
} // namespace OHOS
