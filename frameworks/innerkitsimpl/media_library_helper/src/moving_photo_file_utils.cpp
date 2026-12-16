/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#define MLOG_TAG "MovingPhotoFileUtils"

#include "moving_photo_file_utils.h"

#include <fcntl.h>
#include <regex>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <unistd.h>

#include "avmetadatahelper.h"
#include "directory_ex.h"
#include "media_exif.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "medialibrary_tracer.h"
#include "medialibrary_type_const.h"
#include "media_edit_utils.h"
#include "media_path_utils.h"
#include "media_string_utils.h"
#include "media_pure_file_utils.h"
#include "single_file_moving_photo_utils.h"

using namespace std;

namespace OHOS::Media {
const std::string LIVE_PHOTO_CINEMAGRAPH_INFO = "CinemagraphInfo";
const std::string LIVE_PHOTO_VIDEO_INFO_METADATA = "VideoInfoMetadata";
const std::string LIVE_PHOTO_SIGHT_TREMBLE_META_DATA = "SightTrembleMetadata";
const std::string LIVE_PHOTO_VERSION_AND_FRAME_NUM = "VersionAndFrameNum";
const std::string LOCAL_ROOT_MEDIA_DIR = "/storage/media/local/files/";
const std::string TMP = ".tmp";
// 版本段末尾的 CinemagraphInfo 标记后缀（小写 / 大写），长度固定 2 字节
const std::string CINEMAGRAPH_VERSION_SUFFIX = "_c";
const std::string CINEMAGRAPH_VERSION_SUFFIX_UPPER = "_C";
constexpr int32_t HEX_BASE = 16;
constexpr int64_t AUTO_PLAY_DURATION_MS = 600;
static const mode_t CHOWN_RO_USR_GRP = 0644;

// LCOV_EXCL_START
static string GetVersionPositionTag(uint32_t frame, bool hasExtraData,
    const string& data = "", bool isCameraShotMovingPhoto = false, uint32_t version = 0)
{
    string buffer;
    bool hasCinemagraph{false};
    if (data.size() != 0) {
        uint32_t dataVersion{0};
        uint32_t dataFrameIndex{0};
        if (MovingPhotoFileUtils::GetVersionAndFrameNum(data, dataVersion, dataFrameIndex, hasCinemagraph) != E_OK) {
            return buffer;
        }
        buffer = "v" + to_string(dataVersion) + "_f";
    } else if (hasExtraData) {
        return buffer;
    } else if (version != 0) {  // 显式指定版本号时优先沿用，不受 camera shot 规则影响
        buffer = "v" + to_string(version) + "_f";
    } else {
        buffer += isCameraShotMovingPhoto ? "v6_f" : "v3_f";
    }
    buffer += to_string(frame);
    if (hasCinemagraph) {
        buffer += "_c";
    }
    uint32_t left = LIVE_TAG_LEN - buffer.length();
    for (uint32_t i = 0; i < left; ++i) {
        buffer += ' ';
    }
    return buffer;
}

static string GetDurationTag(int64_t coverPosition, const string& data = "")
{
    int64_t frame = coverPosition / 1000;
    if (coverPosition < 0) {
        frame = 0;
        MEDIA_WARN_LOG("coverPosition data err %{public}" PRId64, coverPosition);
    }
    string buffer;
    if (data.size() != 0 && !MediaStringUtils::StartsWith(data, "0:0")) {
        buffer += data;
    } else {
        if (frame < AUTO_PLAY_DURATION_MS) {
            buffer += "0:" + to_string(frame);
        } else {
            buffer += to_string(frame - AUTO_PLAY_DURATION_MS) + ":" + to_string(frame);
        }
    }
    uint16_t left = PLAY_INFO_LEN - buffer.length();
    for (uint16_t i = 0; i < left; ++i) {
        buffer += ' ';
    }
    return buffer;
}

static string GetVideoInfoTag(off_t fileSize)
{
    string buffer = "LIVE_" + to_string(fileSize);
    uint16_t left = VERSION_TAG_LEN - buffer.length();
    for (uint16_t i = 0; i < left; ++i) {
        buffer += ' ';
    }
    return buffer;
}

static off_t GetFileSize(const int32_t fd)
{
    if (fd < 0) {
        MEDIA_ERR_LOG("file is error");
        return E_ERR;
    }
    struct stat st;
    if (fstat(fd, &st) != E_OK) {
        MEDIA_ERR_LOG("failed to get file size, errno: %{public}d", errno);
        return E_ERR;
    }
    return st.st_size;
}

static off_t GetFileSize(const string& path)
{
    struct stat st;
    if (stat(path.c_str(), &st) != E_OK) {
        MEDIA_ERR_LOG("failed to get file size, errno: %{public}d", errno);
        return E_ERR;
    }
    return st.st_size;
}

static int32_t WriteContentTofile(const UniqueFd& destFd, const UniqueFd& srcFd)
{
    const uint32_t BUFFER_LENGTH = 16 * 1024; // 16KB
    if (lseek(srcFd.Get(), 0, SEEK_SET) == E_ERR) {
        MEDIA_ERR_LOG("failed to lseek file, errno: %{public}d", errno);
        return E_ERR;
    }
    char buffer[BUFFER_LENGTH];
    ssize_t bytesRead = 0;
    ssize_t bytesWritten = 0;
    while ((bytesRead = read(srcFd.Get(), buffer, BUFFER_LENGTH)) > 0) {
        bytesWritten = write(destFd.Get(), buffer, bytesRead);
        if (bytesWritten != bytesRead) {
            MEDIA_ERR_LOG("failed to write file, errno: %{public}d", errno);
            return E_ERR;
        }
    }
    if (bytesRead < 0) {
        MEDIA_ERR_LOG("failed to read from srcFd:%{public}d, errno:%{public}d", srcFd.Get(), errno);
        return E_ERR;
    }
    return E_OK;
}

static int32_t AddStringToFile(const UniqueFd& destFd, const string& temp)
{
    ssize_t ret = write(destFd.Get(), temp.c_str(), temp.size());
    if (ret < 0 || static_cast<size_t>(ret) != temp.size()) {
        MEDIA_ERR_LOG("failed to write file, errno: %{public}d, ret: %{public}" PRId64, errno,
            static_cast<int64_t>(ret));
        return E_ERR;
    }
    return E_OK;
}

static string GetExtraData(const UniqueFd& fd, off_t fileSize, off_t offset, off_t needSize)
{
    bool cond = (fileSize < 0 || offset < 0 || needSize < 0 || needSize >= std::numeric_limits<off_t>::max());
    CHECK_AND_RETURN_RET_LOG(!cond, "", "failed to check fileSize: %{public}" PRId64
        ", offset: %{public}" PRId64 ", needSize: %{public}" PRId64, fileSize, offset, needSize);

    off_t readPosition = fileSize >= offset ? fileSize - offset : 0;
    if (lseek(fd.Get(), readPosition, SEEK_SET) == E_ERR) {
        MEDIA_ERR_LOG("failed to lseek extra file errno: %{public}d", errno);
        return "";
    }
    char* buffer = new (std::nothrow) char[needSize + 1];
    if (buffer == nullptr) {
        MEDIA_ERR_LOG("failed to allocate buffer");
        return "";
    }
    memset_s(buffer, needSize + 1, 0, needSize + 1);
    ssize_t bytesRead;
    if ((bytesRead = read(fd.Get(), buffer, needSize)) < 0) {
        MEDIA_ERR_LOG("failed to read extra file errno: %{public}d", errno);
        delete[] buffer;
        buffer = nullptr;
        return "";
    }
    string content(buffer, bytesRead);
    delete[] buffer;
    buffer = nullptr;
    return content;
}

static int32_t ReadExtraFile(const std::string& extraPath, map<string, string>& extraData)
{
    string absExtraPath;
    if (!PathToRealPath(extraPath, absExtraPath)) {
        MEDIA_ERR_LOG("file is not real path: %{private}s, errno: %{public}d", extraPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    UniqueFd fd(open(absExtraPath.c_str(), O_RDONLY));
    if (fd.Get() == E_ERR) {
        MEDIA_ERR_LOG("failed to open extra file, errno: %{public}d", errno);
        return E_ERR;
    }
    uint32_t version{0};
    uint32_t frameIndex{0};
    bool hasCinemagraphInfo{false};
    bool hasVersion = MovingPhotoFileUtils::GetVersionAndFrameNum(
        fd.Get(), version, frameIndex, hasCinemagraphInfo) == E_OK;
    off_t fileSize = GetFileSize(fd.Get());
    extraData[LIVE_PHOTO_VIDEO_INFO_METADATA] = GetExtraData(fd, fileSize, LIVE_TAG_LEN, LIVE_TAG_LEN);
    extraData[LIVE_PHOTO_SIGHT_TREMBLE_META_DATA] = GetExtraData(fd, fileSize, LIVE_TAG_LEN + PLAY_INFO_LEN,
        PLAY_INFO_LEN);
    if (hasVersion) {
        extraData[LIVE_PHOTO_VERSION_AND_FRAME_NUM] = GetExtraData(fd, fileSize, MIN_STANDARD_SIZE, VERSION_TAG_LEN);
        if (hasCinemagraphInfo) {
            extraData[LIVE_PHOTO_CINEMAGRAPH_INFO] = GetExtraData(fd, fileSize, fileSize, fileSize - MIN_STANDARD_SIZE);
        }
    } else if (fileSize > LIVE_TAG_LEN + PLAY_INFO_LEN) {
        extraData[LIVE_PHOTO_CINEMAGRAPH_INFO] = GetExtraData(fd, fileSize, fileSize,
            fileSize - LIVE_TAG_LEN - PLAY_INFO_LEN);
    }
    return E_OK;
}

static int32_t WriteExtraData(const string& extraPath, const UniqueFd& livePhotoFd, const UniqueFd& videoFd,
    int64_t coverPosition)
{
    map<string, string> extraData;
    bool hasExtraData{false};
    if (MediaFileUtils::IsFileValid(extraPath)) {
        hasExtraData = true;
        if (ReadExtraFile(extraPath, extraData) == E_ERR) {
            MEDIA_ERR_LOG("read extra file err");
            return E_ERR;
        }
        if (AddStringToFile(livePhotoFd, extraData[LIVE_PHOTO_CINEMAGRAPH_INFO]) == E_ERR) {
            MEDIA_ERR_LOG("write cinemagraph info err");
            return E_ERR;
        }
    }
    string versonAndFrameNum = GetVersionPositionTag(MovingPhotoFileUtils::GetFrameIndex(coverPosition, videoFd.Get()),
        hasExtraData, extraData[LIVE_PHOTO_VERSION_AND_FRAME_NUM]);
    if (AddStringToFile(livePhotoFd, versonAndFrameNum) == E_ERR) {
        MEDIA_ERR_LOG("write version position tag err");
        return E_ERR;
    }
    if (AddStringToFile(livePhotoFd,
        GetDurationTag(coverPosition, extraData[LIVE_PHOTO_SIGHT_TREMBLE_META_DATA])) == E_ERR) {
        MEDIA_ERR_LOG("write duration tag err");
        return E_ERR;
    }
    off_t fileSize = GetFileSize(videoFd.Get());
    if (fileSize <= 0) {
        MEDIA_ERR_LOG("failed to check fileSize: %{public}" PRId64, fileSize);
        return E_ERR;
    }
    if (AddStringToFile(livePhotoFd, GetVideoInfoTag(static_cast<size_t>(fileSize) +
        versonAndFrameNum.size() + extraData[LIVE_PHOTO_CINEMAGRAPH_INFO].size())) == E_ERR) {
        MEDIA_ERR_LOG("write video info tag err");
        return E_ERR;
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetExtraDataLen(const string& imagePath, const string& videoPath,
    uint32_t frameIndex, int64_t coverPosition, off_t &fileSize, bool isCameraShotMovingPhoto)
{
    MovingPhotoExtraDataParams params;
    params.imagePath = imagePath;
    params.videoPath = videoPath;
    params.frameIndex = frameIndex;
    params.coverPosition = coverPosition;
    params.isCameraShotMovingPhoto = isCameraShotMovingPhoto;
    return MovingPhotoFileUtils::CreateExtraData(params, fileSize);
}

// 版本段带 _c 但 CinemagraphInfo 长度字段损坏时，GetExtraDataSize 会把整段大小回退成 60B；
// 这时读到的 60B 里版本段仍带 _c，消费侧按 _c 语义会再去找 4B 长度字段而错算视频大小，
// 因此剔除 _c 后缀并补空格，使整段退化为不含 CinemagraphInfo 的 60B 布局。
static void StripCinemagraphSuffixIfNeeded(std::string &extraData)
{
    if (extraData.size() != static_cast<size_t>(MIN_STANDARD_SIZE)) {
        return;  // 只有回退后的 60B 形态需要处理，40B 与 60B+N 均保持原样
    }
    const string versionTag = extraData.substr(0, VERSION_TAG_LEN);
    size_t end = versionTag.find_last_not_of(' ');
    if (end == string::npos) {
        return;  // 全空格：无版本号，原样保留
    }
    string trimmed = versionTag.substr(0, end + 1);
    if (!MediaStringUtils::EndsWith(trimmed, CINEMAGRAPH_VERSION_SUFFIX) &&
        !MediaStringUtils::EndsWith(trimmed, CINEMAGRAPH_VERSION_SUFFIX_UPPER)) {
        return;
    }
    trimmed.erase(trimmed.length() - CINEMAGRAPH_VERSION_SUFFIX.length());
    trimmed.append(VERSION_TAG_LEN - trimmed.length(), ' ');
    extraData.replace(0, VERSION_TAG_LEN, trimmed);
    MEDIA_INFO_LOG("strip cinemagraph suffix of extra data, version tag:%{public}s", trimmed.c_str());
}

int32_t MovingPhotoFileUtils::CheckExtraData(const std::string &extraData)
{
    const size_t size = extraData.size();
    const size_t noVersionSize = static_cast<size_t>(LIVE_TAG_LEN + PLAY_INFO_LEN);
    const size_t standardSize = static_cast<size_t>(MIN_STANDARD_SIZE);
    // 长度只允许两种形态：40B（版本段非标准，整段只有 PLAY_INFO 与 LIVE）与 60B 及以上（含版本段）
    CHECK_AND_RETURN_RET_LOG(size == noVersionSize || size >= standardSize, E_INVALID_VALUES,
        "Invalid extra data size:%{public}d", static_cast<int32_t>(size));
    const string liveTag = extraData.substr(size - LIVE_TAG_LEN, LIVE_TAG_LEN);
    CHECK_AND_RETURN_RET_LOG(MediaStringUtils::StartsWith(liveTag, LIVE_TAG), E_INVALID_VALUES,
        "Invalid live tag of extra data");
    if (size == noVersionSize) {
        return E_OK;  // 40B 形态没有版本段，只能校验 LIVE 段
    }
    // 版本段固定在末尾 60B 的起始处，与消费侧 GetExtraDataSize 的读取位置保持一致
    const string versionTag = extraData.substr(size - standardSize, VERSION_TAG_LEN);
    uint32_t version = 0;
    uint32_t frameIndex = 0;
    bool hasCinemagraphInfo = false;
    CHECK_AND_RETURN_RET_LOG(GetVersionAndFrameNum(versionTag, version, frameIndex, hasCinemagraphInfo) == E_OK,
        E_INVALID_VALUES, "Invalid version tag of extra data:%{public}s", versionTag.c_str());
    return E_OK;
}

// 未透传整段 extraData 时，按帧号、封面时间与视频大小重新拼装标准 60B
static int32_t WriteRecomputedExtraData(const UniqueFd &extraDataFd, const MovingPhotoExtraDataParams &params)
{
    if (AddStringToFile(extraDataFd, GetVersionPositionTag(params.frameIndex, false, "",
        params.isCameraShotMovingPhoto, params.version)) == E_ERR) {
        MEDIA_ERR_LOG("write version position tag err");
        return E_ERR;
    }
    if (AddStringToFile(extraDataFd, GetDurationTag(params.coverPosition)) == E_ERR) {
        MEDIA_ERR_LOG("write duration tag err");
        return E_ERR;
    }
    if (AddStringToFile(extraDataFd, GetVideoInfoTag(GetFileSize(params.videoPath) + VERSION_TAG_LEN)) == E_ERR) {
        MEDIA_ERR_LOG("write video info tag err");
        return E_ERR;
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::CreateExtraData(const MovingPhotoExtraDataParams &params, off_t &fileSize)
{
    // 透传了源合一文件整段 extraData 时，先校验长度与版本段，避免落盘到一半才失败
    const bool useExtraData = !params.extraData.empty();
    if (useExtraData) {
        int32_t checkRet = MovingPhotoFileUtils::CheckExtraData(params.extraData);
        CHECK_AND_RETURN_RET_LOG(checkRet == E_OK, checkRet,
            "Invalid extra data of moving photo, size:%{public}d", static_cast<int32_t>(params.extraData.size()));
    }
    // 使用路径前统一归一化并校验：拒绝空路径、../ 与目录，并解析符号链接
    string absImagePath;
    CHECK_AND_RETURN_RET_LOG(
        SingleFileMovingPhotoUtils::NormalizeExistingFile(params.imagePath, absImagePath) == E_OK,
        E_HAS_FS_ERROR, "Invalid image path of moving photo");
    if (!useExtraData) {
        // 重拼 extraData 需要视频段大小，视频缺失时写出的 LIVE_ 段非法，必须在落盘前拒绝
        string absVideoPath;
        CHECK_AND_RETURN_RET_LOG(
            SingleFileMovingPhotoUtils::NormalizeExistingFile(params.videoPath, absVideoPath) == E_OK,
            E_HAS_FS_ERROR, "Invalid video path of moving photo");
    }
    string extraDir = MovingPhotoFileUtils::GetMovingPhotoExtraDataDir(absImagePath);
    string extraPath = MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(absImagePath);
    // 已存在时保持不覆盖，直接复用（二次保存、重试、扫描抢跑场景）
    if (MediaFileUtils::IsFileValid(extraPath)) {
        fileSize = GetFileSize(extraPath);
        return E_OK;
    }
    CHECK_AND_RETURN_RET_LOG(
        MediaPureFileUtils::CreateDirectory(extraDir), E_ERR, "Cannot create dir %{private}s, errno:%{public}d",
        extraDir.c_str(), errno);
    if (!MediaPureFileUtils::IsFileExists(extraPath) && MediaFileUtils::CreateAsset(extraPath) != E_OK) {
        MEDIA_ERR_LOG("Failed to create file, path:%{private}s, errno:%{public}d", extraPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    UniqueFd extraDataFd(open(extraPath.c_str(), O_WRONLY | O_TRUNC));
    if (extraDataFd.Get() == E_ERR) {
        MEDIA_ERR_LOG("failed to open extra data, errno:%{public}d", errno);
        return E_ERR;
    }
    if (useExtraData) {
        // 整段原样落盘，CinemagraphInfo 与版本段都不重拼；服务端再兜底一次 _c 剔除，保证落盘自洽
        std::string normalized = params.extraData;
        StripCinemagraphSuffixIfNeeded(normalized);
        if (AddStringToFile(extraDataFd, normalized) == E_ERR) {
            MEDIA_ERR_LOG("write extra data err");
            return E_ERR;
        }
        fileSize = static_cast<off_t>(normalized.size());
        return E_OK;
    }
    int32_t writeRet = WriteRecomputedExtraData(extraDataFd, params);
    CHECK_AND_RETURN_RET_LOG(writeRet == E_OK, writeRet, "Failed to write extra data of moving photo");
    fileSize = MIN_STANDARD_SIZE;
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetWholeExtraData(const int32_t fd, std::string &extraData)
{
    extraData.clear();
    CHECK_AND_RETURN_RET_LOG(fd >= 0, E_HAS_FS_ERROR, "Invalid fd of extra data");
    struct stat st;
    CHECK_AND_RETURN_RET_LOG(fstat(fd, &st) == 0, E_HAS_FS_ERROR,
        "Failed to get file state of live photo, errno:%{public}d", errno);
    const int64_t totalSize = static_cast<int64_t>(st.st_size);
    CHECK_AND_RETURN_RET_LOG(totalSize > MIN_STANDARD_SIZE, E_INVALID_LIVE_PHOTO,
        "File too small to hold extra data, size:%{public}" PRId64, totalSize);
    // 复用与 ParseSingleFileMovingPhoto 完全一致的布局解析，避免两处对边界判断不一致
    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    int32_t ret = MovingPhotoFileUtils::GetMovingPhotoDetailedSize(fd, imageSize, videoSize, extraDataSize);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, ret, "Failed to get detailed size of live photo, ret:%{public}d", ret);
    CHECK_AND_RETURN_RET_LOG(extraDataSize > 0 && extraDataSize < totalSize, E_INVALID_LIVE_PHOTO,
        "Invalid extra data size:%{public}" PRId64 ", total size:%{public}" PRId64, extraDataSize, totalSize);
    std::string buffer(static_cast<size_t>(extraDataSize), '\0');
    ssize_t bytesRead = pread(fd, &buffer[0], buffer.size(), totalSize - extraDataSize);
    CHECK_AND_RETURN_RET_LOG(bytesRead == static_cast<ssize_t>(buffer.size()), E_HAS_FS_ERROR,
        "Failed to read extra data, ret:%{public}d, errno:%{public}d", static_cast<int32_t>(bytesRead), errno);
    StripCinemagraphSuffixIfNeeded(buffer);
    extraData = std::move(buffer);
    return E_OK;
}

static int32_t MergeFile(const UniqueFd& imageFd, const UniqueFd& videoFd, const UniqueFd& livePhotoFd,
    const string& extraPath, int64_t coverPosition)
{
    if (WriteContentTofile(livePhotoFd, imageFd) == E_ERR) {
        MEDIA_ERR_LOG("failed to sendfile from image file");
        return E_ERR;
    }
    if (WriteContentTofile(livePhotoFd, videoFd) == E_ERR) {
        MEDIA_ERR_LOG("failed to sendfile from video file");
        return E_ERR;
    }
    if (WriteExtraData(extraPath, livePhotoFd, videoFd, coverPosition) == E_ERR) {
        MEDIA_ERR_LOG("write cinemagraph info err");
        return E_ERR;
    }
    return E_OK;
}
// LCOV_EXCL_STOP

uint32_t MovingPhotoFileUtils::GetFrameIndex(int64_t time, const int32_t fd)
{
    MediaLibraryTracer tracer;
    tracer.Start("GetFrameIndex");
    uint32_t index{0};
    if (time == 0) {
        return index;
    }
    if (fd < 0) {
        MEDIA_ERR_LOG("file is error");
        return index;
    }
    std::shared_ptr<AVMetadataHelper> avMetadataHelper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    if (avMetadataHelper == nullptr) {
        MEDIA_ERR_LOG("AV metadata helper is null");
        return index;
    }
    if (avMetadataHelper->SetSource(fd, 0, static_cast<int64_t>(GetFileSize(fd)),
        AV_META_USAGE_FRAME_INDEX_CONVERT) != E_OK) {
        MEDIA_ERR_LOG("failed to set source");
        return index;
    }
    if (avMetadataHelper->GetFrameIndexByTime(time, index) != E_OK) {
        MEDIA_ERR_LOG("failed to get frame index");
        return index;
    }
    tracer.Finish();
    return index;
}

static bool IsValidLivePhotoCache(const string &movingPhotoImagepath, const string &cachePath, int32_t userId)
{
    if (!MediaPureFileUtils::IsFileExists(cachePath)) {
        return false;
    }
    int64_t movingPhotoSize =
        static_cast<int64_t>(MovingPhotoFileUtils::GetMovingPhotoSize(movingPhotoImagepath, userId));
    size_t livePhotoSize = 0;
    if (!MediaFileUtils::GetFileSize(cachePath, livePhotoSize) ||
        static_cast<int64_t>(livePhotoSize) != movingPhotoSize) {
        MEDIA_ERR_LOG("refresh live photo cache, size from %{public}ld to %{public}ld",
            static_cast<long>(livePhotoSize), static_cast<long>(movingPhotoSize));
        CHECK_AND_PRINT_LOG(MediaFileUtils::DeleteFile(cachePath),
            "Failed to delete live photo cache, errno: %{public}d", errno);
        return false;
    }
    return true;
}

// LCOV_EXCL_START
int32_t MovingPhotoFileUtils::ConvertToLivePhoto(const string& movingPhotoImagepath, int64_t coverPosition,
    std::string &livePhotoPath, int32_t userId)
{
    string imagePath = MediaPathUtils::AppendUserId(movingPhotoImagepath, userId);
    string videoPath = GetMovingPhotoVideoPath(movingPhotoImagepath, userId);
    string cacheDir = GetLivePhotoCacheDir(movingPhotoImagepath, userId);
    string extraPath = GetMovingPhotoExtraDataPath(movingPhotoImagepath, userId);
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(cacheDir),
        E_HAS_FS_ERROR, "Cannot create dir %{private}s, errno %{public}d", cacheDir.c_str(), errno);
    string cachePath = GetLivePhotoCachePath(movingPhotoImagepath, userId);
    if (IsValidLivePhotoCache(movingPhotoImagepath, cachePath, userId)) {
        livePhotoPath = cachePath;
        return E_OK;
    }
    string absImagePath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(imagePath, absImagePath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d", imagePath.c_str(), errno);
    UniqueFd imageFd(open(absImagePath.c_str(), O_RDONLY));
    if (imageFd.Get() == E_ERR) {
        MEDIA_ERR_LOG("failed to open image file, errno: %{public}d", errno);
        return E_ERR;
    }
    string absVideoPath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(videoPath, absVideoPath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d", videoPath.c_str(), errno);
    UniqueFd videoFd(open(absVideoPath.c_str(), O_RDONLY));
    if (videoFd.Get() == E_ERR) {
        MEDIA_ERR_LOG("failed to open video file, errno: %{public}d", errno);
        return E_ERR;
    }
    if (MediaFileUtils::CreateAsset(cachePath) != E_OK) {
        MEDIA_ERR_LOG("Failed to create file, path:%{private}s", cachePath.c_str());
        return E_ERR;
    }
    string absCachePath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(cachePath, absCachePath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d", cachePath.c_str(), errno);
    UniqueFd livePhotoFd(open(absCachePath.c_str(), O_WRONLY | O_TRUNC));
    if (livePhotoFd.Get() == E_ERR) {
        MEDIA_ERR_LOG("failed to open live photo file, errno: %{public}d", errno);
        return E_ERR;
    }
    if (MergeFile(imageFd, videoFd, livePhotoFd, extraPath, coverPosition) == E_ERR) {
        MEDIA_ERR_LOG("failed to MergeFile file");
        if (!MediaFileUtils::DeleteFile(absCachePath)) {
            MEDIA_ERR_LOG("failed to delete cache file, errno: %{public}d", errno);
        }
        return E_ERR;
    }
    livePhotoPath = absCachePath;
    return E_OK;
}

string MovingPhotoFileUtils::GetSourceBackMovingPhotoImagePath(const string& imagePath, int32_t userId)
{
    return MediaEditUtils::GetEditDataSourceBackPath(imagePath, userId);
}

string MovingPhotoFileUtils::GetSourceBackMovingPhotoVideoPath(const string& imagePath, int32_t userId)
{
    return GetMovingPhotoVideoPath(GetSourceBackMovingPhotoImagePath(imagePath, userId));
}

int32_t MovingPhotoFileUtils::ConvertToSourceLivePhoto(const string& movingPhotoImagePath,
    string& sourceLivePhotoPath, int32_t userId)
{
    string sourceImagePath = GetSourceMovingPhotoImagePath(movingPhotoImagePath, userId);
    string sourceVideoPath = GetSourceMovingPhotoVideoPath(movingPhotoImagePath, userId);
    if (!MediaPureFileUtils::IsFileExists(sourceVideoPath)) {
        sourceVideoPath = GetMovingPhotoVideoPath(movingPhotoImagePath, userId);
    }
    string extraDataPath = GetMovingPhotoExtraDataPath(movingPhotoImagePath, userId);
    string cacheDir = GetLivePhotoCacheDir(movingPhotoImagePath, userId);
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(cacheDir), E_HAS_FS_ERROR,
        "Cannot create dir %{private}s, errno %{public}d", cacheDir.c_str(), errno);
    string sourceCachePath = GetSourceLivePhotoCachePath(movingPhotoImagePath, userId);
    if (MediaPureFileUtils::IsFileExists(sourceCachePath)) {
        sourceLivePhotoPath = sourceCachePath;
        MEDIA_INFO_LOG("source live photo exists: %{private}s", sourceCachePath.c_str());
        return E_OK;
    }
    string absSourceImagePath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(sourceImagePath, absSourceImagePath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d", sourceImagePath.c_str(), errno);
    UniqueFd imageFd(open(absSourceImagePath.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(imageFd.Get() >= 0, E_HAS_FS_ERROR,
        "Failed to open source image:%{private}s, errno:%{public}d", sourceImagePath.c_str(), errno);
    string absSourceVideoPath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(sourceVideoPath, absSourceVideoPath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d", sourceVideoPath.c_str(), errno);
    UniqueFd videoFd(open(absSourceVideoPath.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(videoFd.Get() >= 0, E_HAS_FS_ERROR,
        "Failed to open source video:%{private}s, errno:%{public}d", sourceVideoPath.c_str(), errno);
    CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateAsset(sourceCachePath) == E_OK, E_HAS_FS_ERROR,
        "Failed to create source live photo:%{private}s, errno:%{public}d", sourceCachePath.c_str(), errno);
    string absSourceCachePath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(sourceCachePath, absSourceCachePath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d", sourceCachePath.c_str(), errno);
    UniqueFd livePhotoFd(open(absSourceCachePath.c_str(), O_WRONLY | O_TRUNC));
    CHECK_AND_RETURN_RET_LOG(livePhotoFd.Get() >= 0, E_HAS_FS_ERROR,
        "Failed to open source live photo:%{private}s, errno:%{public}d", absSourceCachePath.c_str(), errno);

    if (MergeFile(imageFd, videoFd, livePhotoFd, extraDataPath, 0) != E_OK) {
        MEDIA_ERR_LOG("Failed to merge file of sourve live photo");
        return E_ERR;
    }
    sourceLivePhotoPath = absSourceCachePath;
    return E_OK;
}

int32_t MovingPhotoFileUtils::ConvertToLivePhoto(const std::string& movingPhotoImagePath,
    const std::string& movingPhotoVideoPath, const std::string& movingPhotoExtraDataPath,
    int64_t coverPosition, std::string &livePhotoPath, int32_t userId)
{
    string imagePath = MediaPathUtils::AppendUserId(movingPhotoImagePath, userId);
    string videoPath = MediaPathUtils::AppendUserId(movingPhotoVideoPath, userId);
    string extraPath = MediaPathUtils::AppendUserId(movingPhotoExtraDataPath, userId);
    string cacheDir = GetLivePhotoCacheDir(movingPhotoImagePath, userId);
    CHECK_AND_RETURN_RET_LOG(MediaPureFileUtils::CreateDirectory(cacheDir),
        E_HAS_FS_ERROR, "Cannot create dir %{private}s, errno %{public}d", cacheDir.c_str(), errno);
    
    string fileName = MediaFileUtils::GetFileName(movingPhotoImagePath);
    string cachePath = cacheDir + "/livePhoto_" + fileName;
    
    string absImagePath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(imagePath, absImagePath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d",
        imagePath.c_str(), errno);
    UniqueFd imageFd(open(absImagePath.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(imageFd.Get() >= 0, E_ERR,
        "failed to open image file, errno: %{public}d", errno);
    
    string absVideoPath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(videoPath, absVideoPath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d",
        videoPath.c_str(), errno);
    UniqueFd videoFd(open(absVideoPath.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(videoFd.Get() >= 0, E_ERR,
        "failed to open video file, errno: %{public}d", errno);
    
    if (MediaFileUtils::CreateAsset(cachePath) != E_OK) {
        MEDIA_ERR_LOG("Failed to create cache file, path:%{private}s", cachePath.c_str());
        return E_ERR;
    }
    
    string absCachePath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(cachePath, absCachePath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d",
        cachePath.c_str(), errno);
    UniqueFd livePhotoFd(open(absCachePath.c_str(), O_WRONLY | O_TRUNC));
    CHECK_AND_RETURN_RET_LOG(livePhotoFd.Get() >= 0, E_ERR,
        "failed to open live photo file, errno: %{public}d", errno);
    
    if (MergeFile(imageFd, videoFd, livePhotoFd, extraPath, coverPosition) == E_ERR) {
        MEDIA_ERR_LOG("failed to MergeFile file");
        if (!MediaFileUtils::DeleteFile(absCachePath)) {
            MEDIA_ERR_LOG("failed to delete cache file, errno: %{public}d", errno);
        }
        return E_ERR;
    }
    livePhotoPath = absCachePath;
    return E_OK;
}

// LCOV_EXCL_START
int32_t MovingPhotoFileUtils::ConvertToLivePhoto(const int32_t imageFd, const int32_t videoFd,
    const std::string &livePhotoPath, int64_t coverPosition)
{
    CHECK_AND_RETURN_RET_LOG(imageFd >= 0, E_HAS_FS_ERROR, "image fd is invalid");
    CHECK_AND_RETURN_RET_LOG(videoFd >= 0, E_HAS_FS_ERROR, "video fd is invalid");
    CHECK_AND_RETURN_RET_LOG(!livePhotoPath.empty(), E_HAS_FS_ERROR, "live photo path is empty");
    // 输出文件已存在时跳过 CreateAsset（其语义为"新建"，已存在会返回 E_FILE_EXIST），由下方 O_TRUNC 截断覆盖
    // 黄区 MediaFileUtils 无 IsFileExists，此处直接用 stat 判存在
    struct stat statInfo {};
    if (stat(livePhotoPath.c_str(), &statInfo) != E_SUCCESS) {
        MEDIA_DEBUG_LOG("Live photo file does not exist, create it, path:%{private}s, errno:%{public}d",
            livePhotoPath.c_str(), errno);
        CHECK_AND_RETURN_RET_LOG(MediaFileUtils::CreateAsset(livePhotoPath) == E_OK, E_ERR,
            "Failed to create live photo file, path:%{private}s, errno:%{public}d", livePhotoPath.c_str(), errno);
    }
    string absLivePhotoPath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(livePhotoPath, absLivePhotoPath),
        E_HAS_FS_ERROR, "file is not real path: %{private}s, errno: %{public}d", livePhotoPath.c_str(), errno);
    UniqueFd livePhotoFd(open(absLivePhotoPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, CHOWN_RO_USR_GRP));
    CHECK_AND_RETURN_RET_LOG(livePhotoFd.Get() >= 0, E_ERR,
        "failed to open live photo file, errno: %{public}d", errno);
    UniqueFd imageUniqueFd(dup(imageFd));
    CHECK_AND_RETURN_RET_LOG(imageUniqueFd.Get() >= 0, E_ERR, "failed to dup image fd, errno: %{public}d", errno);
    UniqueFd videoUniqueFd(dup(videoFd));
    CHECK_AND_RETURN_RET_LOG(videoUniqueFd.Get() >= 0, E_ERR, "failed to dup video fd, errno: %{public}d", errno);
    if (MergeFile(imageUniqueFd, videoUniqueFd, livePhotoFd, "", coverPosition) == E_ERR) {
        MEDIA_ERR_LOG("failed to MergeFile file");
        MediaFileUtils::DeleteFile(absLivePhotoPath);
        return E_ERR;
    }
    return E_OK;
}
// LCOV_EXCL_STOP

bool MovingPhotoFileUtils::IsLivePhoto(const std::string &path)
{
    string absPath;
    if (!PathToRealPath(path, absPath)) {
        MEDIA_ERR_LOG("file is not real path: %{private}s, errno: %{public}d", path.c_str(), errno);
        return false;
    }
    UniqueFd livePhotoFd(open(absPath.c_str(), O_RDONLY));
    if (GetFileSize(livePhotoFd.Get()) < LIVE_TAG_LEN) {
        MEDIA_ERR_LOG("failed to get file size errno: %{public}d", errno);
        return false;
    }
    off_t offset = lseek(livePhotoFd.Get(), -LIVE_TAG_LEN, SEEK_END);
    if (offset == E_ERR) {
        MEDIA_ERR_LOG("failed to lseek file errno: %{public}d", errno);
        return false;
    }
    char buffer[LIVE_TAG_LEN + 1];
    ssize_t bytesRead = read(livePhotoFd.Get(), buffer, LIVE_TAG_LEN);
    if (bytesRead == E_ERR) {
        MEDIA_ERR_LOG("failed to read file errno: %{public}d", errno);
        return false;
    }
    buffer[bytesRead] = '\0';
    for (uint16_t i = 0; i < LIVE_TAG.size(); i++) {
        if (LIVE_TAG[i] != buffer[i]) {
            return false;
        }
    }
    return true;
}

static bool IsValidHexInteger(const string &hexStr)
{
    constexpr int32_t HEX_INT_LENGTH = 8;
    if (hexStr.length() > HEX_INT_LENGTH) {
        MEDIA_ERR_LOG("hexStr length > HEX_INT_LENGTH");
        return false;
    }
    char* end = nullptr;
    errno = 0;
    uint64_t num = std::strtoull(hexStr.c_str(), &end, HEX_BASE);
    if (errno == ERANGE || end == nullptr || end == hexStr.c_str() || *end != '\0') {
        MEDIA_ERR_LOG("strtoull exec error");
        return false;
    }
    int32_t maxInteger = numeric_limits<int32_t>::max();
    if (num > static_cast<uint64_t>(maxInteger)) {
        MEDIA_ERR_LOG("num > int32_t.max, num: %{public}llu", static_cast<unsigned long long>(num));
        return false;
    }
    return true;
}

static int32_t GetExtraDataSize(int32_t livePhotoFd, int64_t &extraDataSize, int64_t maxFileSize)
{
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(livePhotoFd, &st) == 0, E_HAS_FS_ERROR,
        "Failed to get file state of live photo, errno:%{public}d", errno);
    int64_t totalSize = st.st_size;
    CHECK_AND_RETURN_RET_LOG(totalSize > MIN_STANDARD_SIZE, E_INVALID_LIVE_PHOTO,
        "Failed to check live photo, total size is %{public}" PRId64, totalSize);

    char versionTag[VERSION_TAG_LEN + 1] = {0};
    CHECK_AND_RETURN_RET_LOG(lseek(livePhotoFd, -MIN_STANDARD_SIZE, SEEK_END) != -1, E_HAS_FS_ERROR,
        "Failed to lseek version tag, errno:%{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(read(livePhotoFd, versionTag, VERSION_TAG_LEN) != -1, E_HAS_FS_ERROR,
        "Failed to read version tag, errno:%{public}d", errno);

    uint32_t version = 0;
    uint32_t frameIndex = 0;
    bool hasCinemagraph = false;
    int32_t ret = MovingPhotoFileUtils::GetVersionAndFrameNum(versionTag, version, frameIndex, hasCinemagraph);
    if (ret != E_OK) { // not standard version tag
        extraDataSize = LIVE_TAG_LEN + PLAY_INFO_LEN;
        return E_OK;
    }

    if (!hasCinemagraph) { // extra data without cinemagraph
        extraDataSize = MIN_STANDARD_SIZE;
        return E_OK;
    }

    // extra data with cinemagraph
    CHECK_AND_RETURN_RET_LOG(totalSize > MIN_STANDARD_SIZE + CINEMAGRAPH_INFO_SIZE_LEN, E_INVALID_LIVE_PHOTO,
        "Failed to check live photo with cinemagraph, total size is %{public}" PRId64, totalSize);
    char cinemagraphSize[CINEMAGRAPH_INFO_SIZE_LEN] = {0};
    CHECK_AND_RETURN_RET_LOG(lseek(livePhotoFd, -(MIN_STANDARD_SIZE + CINEMAGRAPH_INFO_SIZE_LEN), SEEK_END) != -1,
        E_HAS_FS_ERROR, "Failed to lseek cinemagraph size, errno:%{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(read(livePhotoFd, cinemagraphSize, CINEMAGRAPH_INFO_SIZE_LEN) != -1, E_HAS_FS_ERROR,
        "Failed to read cinemagraph size, errno:%{public}d", errno);
    stringstream cinemagraphSizeStream;
    for (int32_t i = 0; i < CINEMAGRAPH_INFO_SIZE_LEN; i++) {
        cinemagraphSizeStream << hex << static_cast<int32_t>(cinemagraphSize[i]);
    }
    if (!IsValidHexInteger(cinemagraphSizeStream.str())) {
        extraDataSize = MIN_STANDARD_SIZE;
        MEDIA_WARN_LOG("hex string over int max %{public}s", cinemagraphSizeStream.str().c_str());
        return E_OK;
    }
    extraDataSize = MIN_STANDARD_SIZE + std::stoi(cinemagraphSizeStream.str(), 0, HEX_BASE);
    if (extraDataSize >= maxFileSize) {
        extraDataSize = MIN_STANDARD_SIZE;
        MEDIA_WARN_LOG("extra data size over total file size %{public}" PRId64, extraDataSize);
    }
    return E_OK;
}

bool MovingPhotoFileUtils::IsLivePhoto(const int32_t fd)
{
    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    CHECK_AND_RETURN_RET_LOG(fd >= 0, false, "fd is invalid");
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(fd, &st) == 0, false,
        "Failed to get file state of live photo, errno:%{public}d", errno);
    int64_t totalSize = st.st_size;
    CHECK_AND_RETURN_RET_LOG(totalSize > MIN_STANDARD_SIZE, false,
        "Failed to check live photo, total size is %{public}" PRId64, totalSize);

    char liveTag[LIVE_TAG_LEN + 1] = {0};
    // 保存当前位置
    off_t savedPos = lseek(fd, 0, SEEK_CUR);
    if (lseek(fd, -LIVE_TAG_LEN, SEEK_END) == E_ERR) {
        lseek(fd, savedPos, SEEK_SET);
        return false;
    }
    if (read(fd, liveTag, LIVE_TAG_LEN) == E_ERR) {
        lseek(fd, savedPos, SEEK_SET);
        return false;
    }
    if (!MediaStringUtils::StartsWith(liveTag, LIVE_TAG)) {
        lseek(fd, savedPos, SEEK_SET);
        return false;
    }
    int64_t liveSize = atoi(liveTag + LIVE_TAG.length());
    imageSize = totalSize - liveSize - LIVE_TAG_LEN - PLAY_INFO_LEN;
    if (imageSize <= 0) {
        lseek(fd, savedPos, SEEK_SET);
        return false;
    }
    int32_t err = GetExtraDataSize(fd, extraDataSize, totalSize - imageSize);
    if (err != E_OK) {
        lseek(fd, savedPos, SEEK_SET);
        return false;
    }
    videoSize = totalSize - imageSize - extraDataSize;
    if (videoSize <= 0) {
        lseek(fd, savedPos, SEEK_SET);
        return false;
    }
    // 恢复之前的位置
    lseek(fd, savedPos, SEEK_SET);
    return true;
}

int32_t MovingPhotoFileUtils::GetLivePhotoSize(const int32_t fd, int64_t &liveSize)
{
    if (fd < 0) {
        MEDIA_ERR_LOG("invalid live photo fd");
        return E_ERR;
    }
    if (lseek(fd, -LIVE_TAG_LEN, SEEK_END) == E_ERR) {
        MEDIA_ERR_LOG("failed to lseek file, errno: %{public}d", errno);
        return E_ERR;
    }
    char buffer[LIVE_TAG_LEN + 1];
    ssize_t bytesRead = read(fd, buffer, LIVE_TAG_LEN);
    if (bytesRead == E_ERR) {
        MEDIA_ERR_LOG("failed to read file, errno: %{public}d", errno);
        return E_ERR;
    }
    buffer[bytesRead] = '\0';
    for (size_t i = 0; i < LIVE_TAG.size(); i++) {
        if (LIVE_TAG[i] != buffer[i]) {
            return E_ERR;
        }
    }
    liveSize = atoi(buffer + LIVE_TAG.length());
    return E_OK;
}

bool MovingPhotoFileUtils::IsLivePhotoAsset(const string &realPath)
{
    return !realPath.empty() && MediaPureFileUtils::IsFileExists(realPath) && IsLivePhoto(realPath);
}

static int32_t SendLivePhotoByReadWrite(int32_t srcFd, int32_t destFd, int64_t sizeToSend, off_t srcOffset)
{
    if (lseek(srcFd, srcOffset, SEEK_SET) == -1) {
        MEDIA_ERR_LOG("Failed to lseek srcFd, errno=%{public}d", errno);
        return E_HAS_FS_ERROR;
    }
    constexpr uint32_t bufferSize = 16 * 1024;
    char buffer[bufferSize];
    int64_t remaining = sizeToSend;
    while (remaining > 0) {
        size_t toRead = static_cast<size_t>(min(static_cast<int64_t>(bufferSize), remaining));
        ssize_t bytesRead = read(srcFd, buffer, toRead);
        if (bytesRead < 0) {
            CHECK_AND_CONTINUE(errno != EINTR);
            MEDIA_ERR_LOG("Failed to read, errno=%{public}d", errno);
            return E_HAS_FS_ERROR;
        }
        if (bytesRead == 0) {
            MEDIA_ERR_LOG("Unexpected EOF, remaining=%{public}" PRId64, remaining);
            return E_HAS_FS_ERROR;
        }
        ssize_t totalWritten = 0;
        while (totalWritten < bytesRead) {
            ssize_t bytesWritten = write(destFd, buffer + totalWritten, bytesRead - totalWritten);
            if (bytesWritten < 0) {
                CHECK_AND_CONTINUE(errno != EINTR);
                MEDIA_ERR_LOG("Failed to write, errno=%{public}d", errno);
                return E_HAS_FS_ERROR;
            }
            totalWritten += bytesWritten;
        }
        remaining -= bytesRead;
    }
    return E_OK;
}

static void RemovePathIfExists(const std::string &path)
{
    if (access(path.c_str(), F_OK) != 0) {
        if (errno == ENOENT) {
            MEDIA_INFO_LOG("file does not exist, no need to remove: %{public}s, errno: %{public}d",
                MediaPathUtils::DesensitizePath(path).c_str(), errno);
            return;
        } else {
            MEDIA_ERR_LOG("access failed for path: %{public}s, errno: %{public}d",
                MediaPathUtils::DesensitizePath(path).c_str(), errno);
            return;
        }
    }
    if (unlink(path.c_str()) != 0) {
        MEDIA_ERR_LOG("unlink failed for path: %{public}s, errno: %{public}d",
            MediaPathUtils::DesensitizePath(path).c_str(), errno);
        return;
    }
    MEDIA_DEBUG_LOG("unlink success for path: %{public}s", MediaPathUtils::DesensitizePath(path).c_str());
}

static int32_t SendLivePhoto(const int32_t &livePhotoFd, const string &destPath, int64_t sizeToSend, off_t &offset)
{
    struct stat64 statSrc {};
    CHECK_AND_RETURN_RET_LOG(livePhotoFd >= 0, livePhotoFd, "Failed to check src fd of live photo");
    CHECK_AND_RETURN_RET_LOG(fstat64(livePhotoFd, &statSrc) == 0, E_HAS_FS_ERROR,
        "Failed to get file state of live photo, errno = %{public}d", errno);
    off_t totalSize = statSrc.st_size;
    CHECK_AND_RETURN_RET_LOG(sizeToSend <= totalSize - offset, E_INVALID_LIVE_PHOTO, "Failed to check sizeToSend");

    if (!MediaPureFileUtils::IsFileExists(destPath) && MediaFileUtils::CreateAsset(destPath) != E_OK) {
        MEDIA_ERR_LOG("Failed to create file, path:%{private}s", destPath.c_str());
        return E_HAS_FS_ERROR;
    }
    string absDestPath;
    if (!PathToRealPath(destPath, absDestPath)) {
        MEDIA_ERR_LOG("file is not real path: %{private}s, errno: %{public}d", destPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    RemovePathIfExists(absDestPath);
    UniqueFd destFd(open(absDestPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, CHOWN_RO_USR_GRP));
    if (destFd.Get() < 0) {
        MEDIA_ERR_LOG("Failed to open dest path:%{private}s, errno:%{public}d", absDestPath.c_str(), errno);
        return destFd.Get();
    }

    off_t originalOffset = offset;
    int64_t originalSizeToSend = sizeToSend;
    while (sizeToSend > 0) {
        ssize_t sent = sendfile(destFd.Get(), livePhotoFd, &offset, sizeToSend);
        if (sent < 0) {
            if (errno == EINVAL) {
                MEDIA_INFO_LOG("sendfile not supported, fallback to read/write");
                CHECK_AND_RETURN_RET_LOG(ftruncate(destFd.Get(), 0) == 0, E_HAS_FS_ERROR,
                    "Failed to ftruncate dest file, errno=%{public}d", errno);
                return SendLivePhotoByReadWrite(livePhotoFd, destFd.Get(), originalSizeToSend, originalOffset);
            }
            MEDIA_ERR_LOG("Failed to sendfile with errno=%{public}d", errno);
            return static_cast<int32_t>(sent);
        }
        sizeToSend -= sent;
    }
    return E_OK;
}

static int32_t ReadLivePhoto(const int32_t &fd, void *buffer, off_t needSize, off_t offset)
{
    if (buffer == nullptr) {
        return E_OK;
    }

    if (lseek(fd, offset, SEEK_SET) == E_ERR) {
        MEDIA_ERR_LOG("failed to lseek extra file errno: %{public}d", errno);
        return E_ERR;
    }
    memset_s(buffer, needSize + 1, 0, needSize + 1);
    while (needSize > 0) {
        ssize_t bytesRead = read(fd, buffer, needSize);
        if (bytesRead < 0) {
            MEDIA_ERR_LOG("Failed to read from live photo, errno=%{public}d", errno);
            return bytesRead;
        }
        needSize -= bytesRead;
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::ConvertToMovingPhoto(const std::string &livePhotoPath, const string &movingPhotoImagePath,
    const string &movingPhotoVideoPath, const string &extraDataPath)
{
    string absLivePhotoPath;
    if (!PathToRealPath(livePhotoPath, absLivePhotoPath)) {
        MEDIA_ERR_LOG("file is not real path: %{private}s, errno: %{public}d", livePhotoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    CHECK_AND_RETURN_RET_LOG(livePhotoPath.compare(movingPhotoVideoPath) != 0 &&
        livePhotoPath.compare(extraDataPath) != 0, E_INVALID_VALUES, "Failed to check dest path");
    UniqueFd livePhotoFd(open(absLivePhotoPath.c_str(), O_RDONLY));
    CHECK_AND_RETURN_RET_LOG(livePhotoFd.Get() >= 0, E_HAS_FS_ERROR,
        "Failed to open live photo:%{private}s, errno:%{public}d", absLivePhotoPath.c_str(), errno);

    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    int32_t err = GetMovingPhotoDetailedSize(livePhotoFd.Get(), imageSize, videoSize, extraDataSize);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to get detailed size of moving photo");

    off_t offset = 0;
    bool isSameImagePath = livePhotoPath.compare(movingPhotoImagePath) == 0;
    string tempImagePath = isSameImagePath ? movingPhotoImagePath + ".temp" : movingPhotoImagePath;
    if (!movingPhotoImagePath.empty()) {
        CHECK_AND_RETURN_RET_LOG((err = SendLivePhoto(livePhotoFd.Get(), tempImagePath, imageSize, offset)) == E_OK,
            err, "Failed to copy image of live photo");
    }
    if (!movingPhotoVideoPath.empty()) {
        offset = imageSize;
        CHECK_AND_RETURN_RET_LOG((err = SendLivePhoto(livePhotoFd.Get(), movingPhotoVideoPath, videoSize, offset)) ==
            E_OK, err, "Failed to copy video of live photo");
    }
    if (!extraDataPath.empty()) {
        offset = imageSize + videoSize;
        CHECK_AND_RETURN_RET_LOG((err = SendLivePhoto(livePhotoFd.Get(), extraDataPath, extraDataSize, offset)) == E_OK,
            err, "Failed to copy extra data of live photo");
    }
    if (!movingPhotoImagePath.empty() && isSameImagePath) {
        err = rename(tempImagePath.c_str(), movingPhotoImagePath.c_str());
        CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to rename image:%{public}d, errno:%{public}d", err, errno);
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetMovingPhotoDetailedSize(const int32_t fd,
    int64_t &imageSize, int64_t &videoSize, int64_t &extraDataSize)
{
    CHECK_AND_RETURN_RET_LOG(fd >= 0, E_HAS_FS_ERROR, "fd is invalid");
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(fd, &st) == 0, E_HAS_FS_ERROR,
        "Failed to get file state of live photo, errno:%{public}d", errno);
    int64_t totalSize = st.st_size;
    CHECK_AND_RETURN_RET_LOG(totalSize > MIN_STANDARD_SIZE, E_INVALID_LIVE_PHOTO,
        "Failed to check live photo, total size is %{public}" PRId64, totalSize);
    char liveTag[LIVE_TAG_LEN + 1] = {0};
    CHECK_AND_RETURN_RET_LOG(lseek(fd, -LIVE_TAG_LEN, SEEK_END) != -1, E_HAS_FS_ERROR,
        "Failed to lseek live tag, errno:%{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(read(fd, liveTag, LIVE_TAG_LEN) != -1, E_HAS_FS_ERROR,
        "Failed to read live tag, errno:%{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(MediaStringUtils::StartsWith(liveTag, LIVE_TAG), E_INVALID_VALUES, "Invalid live photo");

    int64_t liveSize = atoi(liveTag + LIVE_TAG.length());
    imageSize = totalSize - liveSize - LIVE_TAG_LEN - PLAY_INFO_LEN;
    int32_t err = GetExtraDataSize(fd, extraDataSize, totalSize - imageSize);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, E_INVALID_LIVE_PHOTO,
        "Failed to get size of extra data, err:%{public}" PRId64, extraDataSize);
    videoSize = totalSize - imageSize - extraDataSize;
    CHECK_AND_RETURN_RET_LOG(imageSize > 0 && videoSize > 0, E_INVALID_LIVE_PHOTO,
        "Failed to check live photo, image size:%{public}" PRId64 "video size:%{public}" PRId64, imageSize, videoSize);
    return E_OK;
}

bool MovingPhotoFileUtils::CheckMovingPhotoDetailedSize(const int32_t fd)
{
    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    CHECK_AND_RETURN_RET_LOG(fd >= 0, false, "fd is invalid");
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(fd, &st) == 0, false,
        "Failed to get file state of live photo, errno:%{public}d", errno);
    int64_t totalSize = st.st_size;
    CHECK_AND_RETURN_RET_LOG(totalSize > MIN_STANDARD_SIZE, false,
        "Failed to check live photo, total size is %{public}" PRId64, totalSize);
    char liveTag[LIVE_TAG_LEN + 1] = {0};
    CHECK_AND_RETURN_RET_LOG(lseek(fd, -LIVE_TAG_LEN, SEEK_END) != -1, false,
        "Failed to lseek live tag, errno:%{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(read(fd, liveTag, LIVE_TAG_LEN) != -1, false,
        "Failed to read live tag, errno:%{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(MediaStringUtils::StartsWith(liveTag, LIVE_TAG), false, "Invalid live photo");

    int64_t liveSize = atoi(liveTag + LIVE_TAG.length());
    imageSize = totalSize - liveSize - LIVE_TAG_LEN - PLAY_INFO_LEN;
    CHECK_AND_RETURN_RET_LOG(imageSize > 0, false,
        "Failed to check live photo, image size:%{public}" PRId64, imageSize);
    int32_t err = GetExtraDataSize(fd, extraDataSize, totalSize - imageSize);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, false,
        "Failed to get size of extra data, err:%{public}" PRId64, extraDataSize);
    videoSize = totalSize - imageSize - extraDataSize;
    CHECK_AND_RETURN_RET_LOG(imageSize > 0 && videoSize > 0, false,
        "Failed to check live photo, image size:%{public}" PRId64 "video size:%{public}" PRId64, imageSize, videoSize);
    return true;
}

int32_t MovingPhotoFileUtils::ConvertToMovingPhoto(const int32_t fd, const string &movingPhotoImagePath,
    const string &movingPhotoVideoPath, const string &extraDataPath)
{
    CHECK_AND_RETURN_RET_LOG(fd >= 0, E_HAS_FS_ERROR, "fd is invalid");
    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    int32_t err = GetMovingPhotoDetailedSize(fd, imageSize, videoSize, extraDataSize);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to get detailed size of moving photo");
    off_t offset = 0;
    if (!movingPhotoImagePath.empty()) {
        CHECK_AND_RETURN_RET_LOG((err = SendLivePhoto(fd, movingPhotoImagePath, imageSize, offset)) == E_OK, err,
            "Failed to copy image of live photo");
    }
    if (!movingPhotoVideoPath.empty()) {
        offset = imageSize;
        CHECK_AND_RETURN_RET_LOG((err = SendLivePhoto(fd, movingPhotoVideoPath, videoSize, offset)) == E_OK, err,
            "Failed to copy video of live photo");
    }
    if (!extraDataPath.empty()) {
        offset = imageSize + videoSize;
        CHECK_AND_RETURN_RET_LOG((err = SendLivePhoto(fd, extraDataPath, extraDataSize, offset)) == E_OK, err,
            "Failed to copy extra data of live photo");
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::ConvertToMovingPhoto(const int32_t fd, void *imageArrayBuffer,
    void *videoArrayBuffer, void *extraDataArrayBuffer)
{
    CHECK_AND_RETURN_RET_LOG(fd >= 0, E_HAS_FS_ERROR, "fd is invalid");
    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    int32_t err = GetMovingPhotoDetailedSize(fd, imageSize, videoSize, extraDataSize);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to get detailed size of moving photo");
    CHECK_AND_RETURN_RET_LOG((err = ReadLivePhoto(fd, imageArrayBuffer, imageSize, 0)) == E_OK, err,
        "Failed to copy image of live photo");
    CHECK_AND_RETURN_RET_LOG((err = ReadLivePhoto(fd, videoArrayBuffer, videoSize, imageSize)) == E_OK, err,
        "Failed to copy video of live photo");
    CHECK_AND_RETURN_RET_LOG(
        (err = ReadLivePhoto(fd, extraDataArrayBuffer, extraDataSize, imageSize + videoSize)) == E_OK, err,
        "Failed to copy extra data of live photo");
    return E_OK;
}

static int32_t GetMovingPhotoCoverPosition(const UniqueFd &uniqueFd, const int64_t size,
    const uint32_t frameIndex, uint64_t &coverPosition, int32_t scene)
{
    MediaLibraryTracer tracer;
    tracer.Start("AVMetadataHelper");
    shared_ptr<AVMetadataHelper> helper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    if (helper == nullptr) {
        MEDIA_ERR_LOG("AV metadata helper is null");
        return E_AVMETADATA;
    }

    // notify media_service clone event.
    if (scene == Scene::AV_META_SCENE_CLONE) {
        helper->SetScene(static_cast<Scene>(scene));
    }
    int32_t err = helper->SetSource(uniqueFd.Get(), 0, size, AV_META_USAGE_FRAME_INDEX_CONVERT);
    tracer.Finish();
    if (err != 0) {
        MEDIA_ERR_LOG("SetSource failed for the given fd, err = %{public}d", err);
        return E_AVMETADATA;
    }

    tracer.Start("AVMetadataHelper->GetTimeByFrameIndex");
    err = helper->GetTimeByFrameIndex(frameIndex, coverPosition);
    tracer.Finish();
    if (err != 0) {
        MEDIA_ERR_LOG("Failed to GetTimeByFrameIndex, err = %{public}d", err);
        return E_AVMETADATA;
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetCoverPosition(const std::string &videoPath, const uint32_t frameIndex,
    uint64_t &coverPosition, int32_t scene)
{
    string absVideoPath;
    if (!PathToRealPath(videoPath, absVideoPath)) {
        MEDIA_ERR_LOG("Failed to get real path: %{private}s, errno: %{public}d", videoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    UniqueFd uniqueFd(open(absVideoPath.c_str(), O_RDONLY));
    if (uniqueFd.Get() < 0) {
        MEDIA_ERR_LOG("Failed to open %{private}s, errno: %{public}d", absVideoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    struct stat64 st;
    if (fstat64(uniqueFd.Get(), &st) != 0) {
        MEDIA_ERR_LOG("Failed to get file state, errno: %{public}d", errno);
        return E_HAS_FS_ERROR;
    }
    return GetMovingPhotoCoverPosition(uniqueFd, st.st_size, frameIndex, coverPosition, scene);
}

int32_t MovingPhotoFileUtils::GetCoverTimeFromVideoMeta(const string &videoPath, float &coverTime)
{
    coverTime = 0.0f;
    string absVideoPath;
    if (!PathToRealPath(videoPath, absVideoPath)) {
        MEDIA_ERR_LOG("Failed to get real path: %{private}s, errno: %{public}d", videoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    UniqueFd videoFd(open(absVideoPath.c_str(), O_RDONLY));
    if (videoFd.Get() < 0) {
        MEDIA_ERR_LOG("Failed to open %{private}s, errno: %{public}d", absVideoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    struct stat64 videoSt;
    if (fstat64(videoFd.Get(), &videoSt) != 0) {
        MEDIA_ERR_LOG("Failed to get file state, errno: %{public}d", errno);
        return E_HAS_FS_ERROR;
    }

    MediaLibraryTracer tracer;
    tracer.Start("AVMetadataHelper");
    shared_ptr<AVMetadataHelper> helper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    if (helper == nullptr) {
        MEDIA_ERR_LOG("AV metadata helper is null");
        return E_AVMETADATA;
    }

    int32_t err = helper->SetSource(videoFd.Get(), 0, videoSt.st_size, AV_META_USAGE_META_ONLY);
    tracer.Finish();
    if (err != 0) {
        MEDIA_ERR_LOG("SetSource failed for the given fd, err = %{public}d", err);
        return E_AVMETADATA;
    }

    tracer.Start("AVMetadataHelper->GetAVMetadata");
    shared_ptr<Meta> meta = helper->GetAVMetadata();
    tracer.Finish();
    if (meta == nullptr) {
        MEDIA_ERR_LOG("Failed to get AVMetadata");
        return E_AVMETADATA;
    }

    shared_ptr<Meta> customMeta = make_shared<Meta>();
    bool isValid = meta->GetData(PHOTO_DATA_VIDEO_CUSTOM_INFO, customMeta);
    if (isValid && customMeta != nullptr) {
        bool hasCoverTime = customMeta->GetData(PHOTO_DATA_VIDEO_COVER_TIME, coverTime);
        if (hasCoverTime) {
            MEDIA_INFO_LOG("Get coverTime from customMeta: %{public}f", coverTime);
            return E_OK;
        }
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetCoverPositionFromExtraData(const string &videoPath,
    const string &extraDataPath, int64_t &coverPosition)
{
    string absExtraDataPath;
    if (!PathToRealPath(extraDataPath, absExtraDataPath)) {
        MEDIA_ERR_LOG("Failed to get real path: %{private}s, errno: %{public}d", extraDataPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    UniqueFd extraDataFd(open(absExtraDataPath.c_str(), O_RDONLY));
    if (extraDataFd.Get() < 0) {
        MEDIA_ERR_LOG("Failed to open %{private}s, errno: %{public}d", absExtraDataPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    string versionTag;
    char buffer[VERSION_TAG_LEN + 1] = {0};
    ssize_t bytesRead = read(extraDataFd.Get(), buffer, VERSION_TAG_LEN);
    if (bytesRead < 0) {
        MEDIA_ERR_LOG("Failed to read extra data, errno: %{public}d", errno);
        return E_HAS_FS_ERROR;
    }
    versionTag = string(buffer, bytesRead);

    uint32_t version = 0;
    uint32_t frameIndex = 0;
    bool hasCinemagraphInfo = false;
    int32_t err = GetVersionAndFrameNum(versionTag, version, frameIndex, hasCinemagraphInfo);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to get version and frameNum from extraData, err: %{public}d", err);
        return err;
    }

    uint64_t coverPosU64 = 0;
    err = GetCoverPosition(videoPath, frameIndex, coverPosU64);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to get coverPosition from video, err: %{public}d", err);
        return err;
    }
    coverPosition = static_cast<int64_t>(coverPosU64);
    MEDIA_INFO_LOG("Get coverPosition from frameIndex %{public}u: %{public}" PRId64, frameIndex, coverPosition);
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetLivePhotoCoverPosition(const std::string &videoPath,
    const std::string &livePhotoPath, int64_t &coverPosition)
{
    coverPosition = 0;
    float coverTime = 0.0f;
    int32_t err = GetCoverTimeFromVideoMeta(videoPath, coverTime);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to get cover time from video meta, err: %{public}d", err);
        return err;
    }
    if (coverTime > 0) {
        constexpr int32_t MS_TO_US = 1000;
        coverPosition = static_cast<int64_t>(coverTime * MS_TO_US);
        MEDIA_INFO_LOG("Get coverPosition from customMeta: %{public}" PRId64, coverPosition);
        return E_OK;
    }

    MEDIA_INFO_LOG("Video does not contain cover position, try to get from livePhoto");
    string absLivePhotoPath;
    if (!PathToRealPath(livePhotoPath, absLivePhotoPath)) {
        MEDIA_ERR_LOG("Failed to get real path: %{private}s, errno: %{public}d", livePhotoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    UniqueFd livePhotoFd(open(absLivePhotoPath.c_str(), O_RDONLY));
    if (livePhotoFd.Get() < 0) {
        MEDIA_ERR_LOG("Failed to open %{private}s, errno: %{public}d", absLivePhotoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    uint32_t version = 0;
    uint32_t frameIndex = 0;
    bool hasCinemagraphInfo = false;
    err = GetVersionAndFrameNum(livePhotoFd.Get(), version, frameIndex, hasCinemagraphInfo);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to get version and frameNum from livePhoto, err: %{public}d", err);
        return err;
    }

    uint64_t coverPosU64 = 0;
    err = GetCoverPosition(videoPath, frameIndex, coverPosU64);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to get coverPosition from video, err: %{public}d", err);
        return err;
    }
    coverPosition = static_cast<int64_t>(coverPosU64);
    MEDIA_INFO_LOG("Get coverPosition from frameIndex %{public}u: %{public}" PRId64, frameIndex, coverPosition);
    return E_OK;
}

static int32_t ParseLivePhotoCoverPosition(const UniqueFd &uniqueFd, int64_t &coverPosition,
    shared_ptr<AVMetadataHelper> &helper)
{
    uint32_t version = 0;
    uint32_t frameIndex = 0;
    bool hasCinemagraphInfo = false;
    int32_t err = MovingPhotoFileUtils::GetVersionAndFrameNum(uniqueFd.Get(), version, frameIndex, hasCinemagraphInfo);
    if (err != E_OK) {
        MEDIA_ERR_LOG("Failed to get version and frameNum from livePhoto, err: %{public}d", err);
        return err;
    }

    uint64_t coverPosU64 = 0;
    err = helper->GetTimeByFrameIndex(frameIndex, coverPosU64);
    if (err != 0) {
        MEDIA_ERR_LOG("Failed to GetTimeByFrameIndex, err = %{public}d", err);
        return E_AVMETADATA;
    }

    coverPosition = static_cast<int64_t>(coverPosU64);
    MEDIA_INFO_LOG("Get coverPosition from frameIndex %{public}u: %{public}" PRId64, frameIndex, coverPosition);
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetLivePhotoCoverPosition(const std::string livePhotoPath, int64_t &coverPosition)
{
    string absLivePhotoPath;
    if (!PathToRealPath(livePhotoPath, absLivePhotoPath)) {
        MEDIA_ERR_LOG("file is not real path: %{private}s, errno: %{public}d", livePhotoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    UniqueFd livePhotoFd(open(absLivePhotoPath.c_str(), O_RDONLY));
    if (livePhotoFd.Get() < 0) {
        MEDIA_ERR_LOG("Failed to open %{private}s, errno: %{public}d", absLivePhotoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    int32_t err = GetMovingPhotoDetailedSize(livePhotoFd.Get(), imageSize, videoSize, extraDataSize);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to get detailed size of moving photo");
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(livePhotoFd.Get(), &st) == 0, E_HAS_FS_ERROR,
        "Failed to get file state of live photo, errno:%{public}d", errno);

    shared_ptr<AVMetadataHelper> helper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    if (helper == nullptr) {
        MEDIA_ERR_LOG("AV metadata helper is null");
        return E_AVMETADATA;
    }

    err = helper->SetSource(livePhotoFd.Get(), imageSize, videoSize, AV_META_USAGE_META_ONLY);
    if (err != 0) {
        MEDIA_ERR_LOG("SetSource failed for the given fd, err = %{public}d", err);
        return E_AVMETADATA;
    }

    std::shared_ptr<Meta> meta = helper->GetAVMetadata();
    shared_ptr<Meta> customMeta = make_shared<Meta>();
    bool isValid = meta != nullptr && meta->GetData(PHOTO_DATA_VIDEO_CUSTOM_INFO, customMeta);
    if (!isValid || customMeta == nullptr) {
        MEDIA_WARN_LOG("Unable to retrieve customInfo from Meta");
        customMeta = nullptr;
        return ParseLivePhotoCoverPosition(livePhotoFd, coverPosition, helper);
    }

    float metaCoverPosition = 0.0f;
    isValid = customMeta->GetData(PHOTO_DATA_VIDEO_COVER_TIME, metaCoverPosition);
    if (!isValid) {
        MEDIA_INFO_LOG("Video of moving photo does not contain cover position");
        return ParseLivePhotoCoverPosition(livePhotoFd, coverPosition, helper);
    }
    // convert cover position from ms(float) to us(int64_t)
    constexpr int32_t MS_TO_US = 1000;
    coverPosition = static_cast<int64_t>(metaCoverPosition * MS_TO_US);
    return E_OK;
}

static void GetLivePhotoDuration(shared_ptr<AVMetadataHelper> &helper, int32_t &duration)
{
    if (helper == nullptr) {
        MEDIA_ERR_LOG("AV metadata helper is null");
        return;
    }
    unordered_map<int32_t, string> resultMap = helper->ResolveMetadata();
    if (resultMap.find(AV_KEY_DURATION) == resultMap.end()) {
        MEDIA_ERR_LOG("GetLivePhotoDuratio failed, AV_KEY_DURATION does not exist");
        return;
    }
    string durationStr = resultMap.at(AV_KEY_DURATION);
    duration = std::atoi(durationStr.c_str());
}

int32_t MovingPhotoFileUtils::GetLivePhotoCoverPositionAndDuration(const std::string livePhotoPath,
    int64_t &coverPosition, int32_t &duration)
{
    string absLivePhotoPath;
    if (!PathToRealPath(livePhotoPath, absLivePhotoPath)) {
        MEDIA_ERR_LOG("file is not real path: %{private}s, errno: %{public}d", livePhotoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    UniqueFd livePhotoFd(open(absLivePhotoPath.c_str(), O_RDONLY));
    if (livePhotoFd.Get() < 0) {
        MEDIA_ERR_LOG("Failed to open %{private}s, errno: %{public}d", absLivePhotoPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }

    int64_t imageSize = 0;
    int64_t videoSize = 0;
    int64_t extraDataSize = 0;
    int32_t err = GetMovingPhotoDetailedSize(livePhotoFd.Get(), imageSize, videoSize, extraDataSize);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, err, "Failed to get detailed size of moving photo");
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(livePhotoFd.Get(), &st) == 0, E_HAS_FS_ERROR,
        "Failed to get file state of live photo, errno:%{public}d", errno);

    shared_ptr<AVMetadataHelper> helper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    if (helper == nullptr) {
        MEDIA_ERR_LOG("AV metadata helper is null");
        return E_AVMETADATA;
    }

    err = helper->SetSource(livePhotoFd.Get(), imageSize, videoSize, AV_META_USAGE_META_ONLY);
    if (err != 0) {
        MEDIA_ERR_LOG("SetSource failed for the given fd, err = %{public}d", err);
        return E_AVMETADATA;
    }
    GetLivePhotoDuration(helper, duration);

    std::shared_ptr<Meta> meta = helper->GetAVMetadata();
    shared_ptr<Meta> customMeta = make_shared<Meta>();
    bool isValid = meta != nullptr && meta->GetData(PHOTO_DATA_VIDEO_CUSTOM_INFO, customMeta);
    if (!isValid || customMeta == nullptr) {
        MEDIA_WARN_LOG("Unable to retrieve customInfo from Meta");
        customMeta = nullptr;
        return ParseLivePhotoCoverPosition(livePhotoFd, coverPosition, helper);
    }

    float metaCoverPosition = 0.0f;
    isValid = customMeta->GetData(PHOTO_DATA_VIDEO_COVER_TIME, metaCoverPosition);
    if (!isValid) {
        MEDIA_INFO_LOG("Video of moving photo does not contain cover position");
        return ParseLivePhotoCoverPosition(livePhotoFd, coverPosition, helper);
    }
    // convert cover position from ms(float) to us(int64_t)
    constexpr int32_t MS_TO_US = 1000;
    coverPosition = static_cast<int64_t>(metaCoverPosition * MS_TO_US);
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetVersionAndFrameNum(const string &tag,
    uint32_t &version, uint32_t &frameIndex, bool &hasCinemagraphInfo)
{
    static const string VERSION_TAG_REGEX = "^[vV](\\d+)_[fF](\\d+).*";
    std::regex pattern(VERSION_TAG_REGEX);
    std::smatch result;
    if (!std::regex_search(tag, result, pattern)) {
        MEDIA_WARN_LOG("tag is not standard version tag: %{public}s", tag.c_str());
        return E_INVALID_VALUES;
    }

    constexpr int32_t VERSION_POSITION = 1;
    constexpr int32_t FRAME_INDEX_POSITION = 2;
    version = static_cast<uint32_t>(atoi(result[VERSION_POSITION].str().c_str()));
    frameIndex = static_cast<uint32_t>(atoi(result[FRAME_INDEX_POSITION].str().c_str()));
    size_t blankIndex = tag.find_first_of(' ');
    string tagTrimmed = tag;
    if (blankIndex != string::npos) {
        tagTrimmed = tagTrimmed.substr(0, blankIndex);
    }
    hasCinemagraphInfo = MediaStringUtils::EndsWith(tagTrimmed, "_c") || MediaStringUtils::EndsWith(tagTrimmed, "_C");
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetVersionAndFrameNum(int32_t fd,
    uint32_t &version, uint32_t &frameIndex, bool &hasCinemagraphInfo)
{
    CHECK_AND_RETURN_RET_LOG(fd >= 0, E_HAS_FS_ERROR, "Failed to check fd, errno:%{public}d", errno);
    struct stat64 st;
    CHECK_AND_RETURN_RET_LOG(fstat64(fd, &st) == 0, E_HAS_FS_ERROR,
        "Failed to get file state, errno:%{public}d", errno);
    int64_t totalSize = st.st_size;
    CHECK_AND_RETURN_RET_LOG(totalSize >= MIN_STANDARD_SIZE, E_INVALID_LIVE_PHOTO,
        "Failed to fetch version tag, total size is %{public}" PRId64, totalSize);

    char versionTag[VERSION_TAG_LEN + 1] = {0};
    CHECK_AND_RETURN_RET_LOG(lseek(fd, -MIN_STANDARD_SIZE, SEEK_END) != -1, E_HAS_FS_ERROR,
        "Failed to lseek version tag, errno:%{public}d", errno);
    CHECK_AND_RETURN_RET_LOG(read(fd, versionTag, VERSION_TAG_LEN) != -1, E_HAS_FS_ERROR,
        "Failed to read version tag, errno:%{public}d", errno);
    return MovingPhotoFileUtils::GetVersionAndFrameNum(versionTag, version, frameIndex, hasCinemagraphInfo);
}

string MovingPhotoFileUtils::GetMovingPhotoVideoPath(const string &imagePath, int32_t userId)
{
    return MediaFileUtils::GetMovingPhotoVideoPath(MediaPathUtils::AppendUserId(imagePath, userId));
}

string MovingPhotoFileUtils::GetMovingPhotoExtraDataDir(const string &imagePath, int32_t userId)
{
    if (imagePath.empty()) {
        MEDIA_ERR_LOG("imagePath is null");
        return "";
    }
    if (MediaPathUtils::CheckPathTraversal(imagePath)) {
        MEDIA_ERR_LOG("Invalid imagePath with path traversal: %{private}s", imagePath.c_str());
        return "";
    }
    std::string rootCloudFilesDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::YES);
    std::string rootMediaFilesDir = MediaPathUtils::GetDir(MediaPathType::LOCAL_FILES, AdaptAccount::YES);
    std::string rootCloudFilesDirNoAccount = MediaPathUtils::GetDir(MediaPathType::CLOUD_FILES, AdaptAccount::NO);
    if (MediaStringUtils::StartsWith(imagePath, rootCloudFilesDir) ||
        MediaStringUtils::StartsWith(imagePath, rootCloudFilesDirNoAccount)) {
        if (imagePath.find("custom_restore") != std::string::npos) {
            return imagePath + TMP;
        }
        return MediaEditUtils::GetEditDataDirForCloud(imagePath);
    } else if (MediaStringUtils::StartsWith(imagePath, rootMediaFilesDir)) {
        std::string editDataDir = MediaPathUtils::GetDir(MediaPathType::CLOUD_EDIT_DATA, AdaptAccount::YES);
        return MediaEditUtils::GetEditDataDirForLocal(imagePath);
    }
    return "";
}

string MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(const string &imagePath, int32_t userId)
{
    string parentPath = GetMovingPhotoExtraDataDir(imagePath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/extraData";
}

string MovingPhotoFileUtils::GetSourceMovingPhotoImagePath(const string& imagePath, int32_t userId)
{
    return MediaEditUtils::GetEditDataSourcePath(imagePath, userId);
}

string MovingPhotoFileUtils::GetSourceMovingPhotoVideoPath(const string& imagePath, int32_t userId)
{
    return GetMovingPhotoVideoPath(GetSourceMovingPhotoImagePath(imagePath, userId));
}

string MovingPhotoFileUtils::GetLivePhotoCacheDir(const string &imagePath, int32_t userId)
{
    if (imagePath.empty()) {
        MEDIA_ERR_LOG("imagePath is null");
        return "";
    }
    if (MediaPathUtils::CheckPathTraversal(imagePath)) {
        MEDIA_ERR_LOG("Invalid imagePath with path traversal: %{private}s", imagePath.c_str());
        return "";
    }
    if (MediaPathUtils::CheckFilesPath(MediaPathType::CLOUD_FILES, imagePath, AdaptAccount::YES)) {
        return MediaEditUtils::GetCacheDirForCloud(imagePath, userId);
    } else if (MediaPathUtils::CheckFilesPath(MediaPathType::LOCAL_FILES, imagePath, AdaptAccount::YES)) {
        return MediaEditUtils::GetCacheDirForLocal(imagePath, userId);
    }
    return "";
}

string MovingPhotoFileUtils::GetLivePhotoCachePath(const string &imagePath, int32_t userId)
{
    string parentPath = GetLivePhotoCacheDir(imagePath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/livePhoto." + MediaFileUtils::GetExtensionFromPath(imagePath);
}

string MovingPhotoFileUtils::GetSourceLivePhotoCachePath(const string& imagePath, int32_t userId)
{
    string parentPath = GetLivePhotoCacheDir(imagePath, userId);
    if (parentPath.empty()) {
        return "";
    }
    return parentPath + "/sourceLivePhoto." + MediaFileUtils::GetExtensionFromPath(imagePath);
}

bool MovingPhotoFileUtils::IsMovingPhoto(int32_t subtype, int32_t effectMode, int32_t originalSubtype)
{
    return subtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO) ||
           effectMode == static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY) ||
           IsGraffiti(subtype, originalSubtype);
}

bool MovingPhotoFileUtils::IsGraffiti(int32_t subtype, int32_t originalSubtype)
{
    return subtype == static_cast<int32_t>(PhotoSubType::DEFAULT) &&
           originalSubtype == static_cast<int32_t>(PhotoSubType::MOVING_PHOTO);
}

size_t MovingPhotoFileUtils::GetMovingPhotoSize(const std::string &imagePath, int32_t userId)
{
    string movingPhotoImagePath = MediaPathUtils::AppendUserId(imagePath, userId);
    string movingPhotoVideoPath = GetMovingPhotoVideoPath(imagePath, userId);
    string movingPhotoExtraDataPath = GetMovingPhotoExtraDataPath(imagePath, userId);
    size_t imageSize = 0;
    size_t videoSize = 0;
    size_t extraDataSize = 0;
    (void)MediaFileUtils::GetFileSize(movingPhotoImagePath, imageSize);
    (void)MediaFileUtils::GetFileSize(movingPhotoVideoPath, videoSize);
    (void)MediaFileUtils::GetFileSize(movingPhotoExtraDataPath, extraDataSize);
    return imageSize + videoSize + extraDataSize;
}

bool MovingPhotoFileUtils::IsExistsLivePhotoFiles(const std::string &imagePath)
{
    bool isValid = !imagePath.empty();
    CHECK_AND_RETURN_RET(isValid, false);
    std::string videoPath = MediaFileUtils::GetMovingPhotoVideoPath(imagePath);
    isValid = !imagePath.empty() && !videoPath.empty();
    CHECK_AND_RETURN_RET(isValid, false);
    std::string absImagePath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(imagePath, absImagePath),
        false,
        "file is not real path: %{public}s, errno: %{public}d",
        MediaPathUtils::DesensitizePath(imagePath).c_str(),
        errno);
    std::string absVideoPath;
    CHECK_AND_RETURN_RET_LOG(PathToRealPath(videoPath, absVideoPath),
        false,
        "file is not real path: %{public}s, errno: %{public}d",
        MediaPathUtils::DesensitizePath(videoPath).c_str(),
        errno);
    isValid = MediaPureFileUtils::IsFileExists(absImagePath);
    CHECK_AND_RETURN_RET_LOG(isValid,
        false,
        "file not exists, absImagePath: %{public}s",
        MediaPathUtils::DesensitizePath(absImagePath).c_str());
    isValid = MediaPureFileUtils::IsFileExists(absVideoPath);
    CHECK_AND_RETURN_RET_LOG(isValid,
        false,
        "file not exists, absVideoPath: %{public}s",
        MediaPathUtils::DesensitizePath(absVideoPath).c_str());
    return true;
}

int32_t MovingPhotoFileUtils::FindMovingPhotoAttachments(const std::string &cloudPath,
    std::vector<std::string> &cloudPathList)
{
    std::vector<std::string> attachmentPathList = {
        // Note. attachement does not include cloudPath.
        // path: /storage/cloud/files/Photo/${bucketId}/${fileName}.mp4
        GetMovingPhotoVideoPath(cloudPath),
        // path: /storage/cloud/files/.editData/Photo/${bucketId}/${fileName}.${suffix}/source.jpg
        MediaEditUtils::GetEditDataSourcePath(cloudPath),
        // path: /storage/cloud/files/.editData/Photo/${bucketId}/${fileName}.${suffix}/source.mp4
        GetSourceMovingPhotoVideoPath(cloudPath),
        // path: /storage/cloud/files/.cache/Photo/${bucketId}/${fileName}.${suffix}/livePhoto.jpg
        GetLivePhotoCachePath(cloudPath),
        // path: /storage/cloud/files/.editData/Photo/${bucketId}/${fileName}.${suffix}/editData
        MediaEditUtils::GetEditDataPath(cloudPath),
        // path: /storage/cloud/files/.editData/Photo/${bucketId}/${fileName}.${suffix}/extraData
        GetMovingPhotoExtraDataPath(cloudPath),
    };
    cloudPathList.insert(cloudPathList.end(), attachmentPathList.begin(), attachmentPathList.end());
    return E_OK;
}

int32_t MovingPhotoFileUtils::ModifyExtraDataVersion(const string& extraPath, uint32_t newVersion)
{
    string absExtraPath;
    if (!PathToRealPath(extraPath, absExtraPath)) {
        MEDIA_ERR_LOG("livePhoto4d:file is not real path: %{private}s, errno: %{public}d", extraPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    UniqueFd fd(open(absExtraPath.c_str(), O_RDWR));
    if (fd.Get() == E_ERR) {
        MEDIA_ERR_LOG("livePhoto4d:failed to open extra file, errno: %{public}d", errno);
        return E_ERR;
    }
    off_t fileSize = GetFileSize(fd.Get());
    if (fileSize < MIN_STANDARD_SIZE) {
        MEDIA_ERR_LOG("livePhoto4d:extra file size too small: %{public}" PRId64, fileSize);
        return E_ERR;
    }

    uint32_t version = 0;
    uint32_t frameIndex = 0;
    bool hasCinemagraph = false;
    if (MovingPhotoFileUtils::GetVersionAndFrameNum(fd.Get(), version, frameIndex, hasCinemagraph) != E_OK) {
        MEDIA_ERR_LOG("livePhoto4d:failed to get version and frame num");
        return E_ERR;
    }
    string newVersionTag;
    if (hasCinemagraph) {
        newVersionTag = "v" + to_string(newVersion) + "_f" + to_string(frameIndex) + "_c";
    } else {
        newVersionTag = "v" + to_string(newVersion) + "_f" + to_string(frameIndex);
    }
    uint16_t left = VERSION_TAG_LEN - newVersionTag.length();
    for (uint16_t i = 0; i < left; ++i) {
        newVersionTag += ' ';
    }
    if (lseek(fd.Get(), -MIN_STANDARD_SIZE, SEEK_END) == E_ERR) {
        MEDIA_ERR_LOG("livePhoto4d:failed to lseek version tag errno: %{public}d", errno);
        return E_ERR;
    }
    MEDIA_ERR_LOG("livePhoto4d:newVersionTag is %{public}s", newVersionTag.c_str());
    if (AddStringToFile(fd, newVersionTag) == E_ERR) {
        MEDIA_ERR_LOG("livePhoto4d:failed to write new version tag");
        return E_ERR;
    }
    return E_OK;
}

int32_t MovingPhotoFileUtils::GetExtraDataVersion(const string& extraPath, uint32_t& version)
{
    string absExtraPath;
    if (!PathToRealPath(extraPath, absExtraPath)) {
        MEDIA_ERR_LOG("livePhoto4d:file is not real path: %{private}s, errno: %{public}d", extraPath.c_str(), errno);
        return E_HAS_FS_ERROR;
    }
    UniqueFd fd(open(absExtraPath.c_str(), O_RDONLY));
    if (fd.Get() == E_ERR) {
        MEDIA_ERR_LOG("livePhoto4d:failed to open extra file, errno: %{public}d", errno);
        return E_ERR;
    }
    off_t fileSize = GetFileSize(fd.Get());
    if (fileSize < MIN_STANDARD_SIZE) {
        MEDIA_ERR_LOG("livePhoto4d:extra file size too small: %{public}" PRId64, fileSize);
        return E_ERR;
    }
    uint32_t frameIndex = 0;
    bool hasCinemagraph = false;
    return MovingPhotoFileUtils::GetVersionAndFrameNum(fd.Get(), version, frameIndex, hasCinemagraph);
}

int32_t MovingPhotoFileUtils::GetMovingPhotoVideoDuration(const string &path)
{
    string absFilePath;
    if (!PathToRealPath(path, absFilePath)) {
        MEDIA_ERR_LOG("Failed to get real path, path: %{private}s", path.c_str());
        return E_ERR;
    }
    if (absFilePath.empty()) {
        MEDIA_ERR_LOG("Failed to check path for %{private}s, errno: %{public}d", path.c_str(), errno);
        return E_ERR;
    }

    UniqueFd uniqueFd(open(absFilePath.c_str(), O_RDONLY));
    return GetMovingPhotoVideoDuration(uniqueFd);
}

int32_t MovingPhotoFileUtils::GetMovingPhotoVideoDuration(const UniqueFd &uniqueFd)
{
    MediaLibraryTracer tracer;
    tracer.Start("MovingPhotoFileUtils::GetMovingPhotoVideoDuration");

    if (uniqueFd.Get() <= 0) {
        MEDIA_ERR_LOG("Failed to open video of moving photo, errno = %{public}d", errno);
        return E_ERR;
    }
    struct stat64 st;
    if (fstat64(uniqueFd.Get(), &st) != 0) {
        MEDIA_ERR_LOG("Failed to get file state, errno = %{public}d", errno);
        return E_ERR;
    }

    shared_ptr<AVMetadataHelper> avMetadataHelper = AVMetadataHelperFactory::CreateAVMetadataHelper();
    CHECK_AND_RETURN_RET_WARN_LOG(avMetadataHelper != nullptr, E_ERR,
        "Failed to create AVMetadataHelper, ignore getting duration");

    int32_t err = avMetadataHelper->SetSource(uniqueFd.Get(), 0,
        static_cast<int64_t>(st.st_size), AV_META_USAGE_META_ONLY);
    CHECK_AND_RETURN_RET_LOG(err == 0, E_ERR, "SetSource failed for the given file descriptor, err = %{public}d", err);

    unordered_map<int32_t, string> resultMap = avMetadataHelper->ResolveMetadata();
    if (resultMap.find(AV_KEY_DURATION) == resultMap.end()) {
        MEDIA_ERR_LOG("AV_KEY_DURATION does not exist");
        return E_ERR;
    }
    string durationStr = resultMap.at(AV_KEY_DURATION);
    int32_t duration = std::atoi(durationStr.c_str());
    MEDIA_DEBUG_LOG("Duration of moving photo video is %{public}d ms", duration);
    return duration;
}

int32_t MovingPhotoFileUtils::CalculateCoverTimeWithOffset(float oldCoverTimeMs, double offsetMs,
    int32_t durationMs, float &newCoverTimeMs)
{
    double newCoverTime = static_cast<double>(oldCoverTimeMs) + offsetMs;
    CHECK_AND_RETURN_RET_LOG(newCoverTime > 0.0 && newCoverTime <= static_cast<double>(durationMs),
        E_INVALID_VALUES, "new covertime out of range: %{public}f, duration: %{public}d",
        newCoverTime, durationMs);
    newCoverTimeMs = static_cast<float>(newCoverTime);
    return E_OK;
}

bool MovingPhotoFileUtils::CheckMovingPhotoVideo(const string &path, bool checkDuration)
{
    string absFilePath;
    if (!PathToRealPath(path, absFilePath)) {
        MEDIA_ERR_LOG("Failed to get real path, path: %{private}s", path.c_str());
        return false;
    }

    if (absFilePath.empty()) {
        MEDIA_ERR_LOG("Failed to check path for %{private}s, errno: %{public}d", path.c_str(), errno);
        return false;
    }

    string extension = MediaFileUtils::GetExtensionFromPath(absFilePath);
    if (!MediaFileUtils::CheckMovingPhotoVideoExtension(extension)) {
        MEDIA_ERR_LOG("Failed to check extension (%{public}s) of moving photo video", extension.c_str());
        return false;
    }

    if (checkDuration) {
        int32_t duration = GetMovingPhotoVideoDuration(path);
        if (!CheckMovingPhotoVideoDuration(duration)) {
            MEDIA_ERR_LOG("Failed to check duration of moving photo video: %{public}d ms", duration);
            return false;
        }
    }
    return true;
}

bool MovingPhotoFileUtils::CheckMovingPhotoVideo(const UniqueFd &uniqueFd)
{
    int32_t duration = GetMovingPhotoVideoDuration(uniqueFd);
    if (!CheckMovingPhotoVideoDuration(duration)) {
        MEDIA_ERR_LOG("Failed to check duration of moving photo video: %{public}d ms", duration);
        return false;
    }
    return true;
}

bool MovingPhotoFileUtils::CheckMovingPhotoVideoFormat(const string &path)
{
    // 扩展名与路径校验复用既有实现，不限制时长上限
    CHECK_AND_RETURN_RET_LOG(CheckMovingPhotoVideo(path, false), false,
        "Failed to check format of moving photo video");
    // 视频时长仍需可解析，否则空文件或损坏文件会被当作有效视频落盘
    int32_t duration = GetMovingPhotoVideoDuration(path);
    CHECK_AND_RETURN_RET_LOG(duration > 0, false,
        "Failed to get duration of moving photo video, duration: %{public}d", duration);
    return true;
}

bool MovingPhotoFileUtils::CheckMovingPhotoVideoDuration(int32_t duration)
{
    // duration of moving photo video must be 0~10 s
    constexpr int32_t MIN_DURATION_MS = 0;
    constexpr int32_t MAX_DURATION_MS = 10000;
    return duration > MIN_DURATION_MS && duration <= MAX_DURATION_MS;
}

/**
 * @param filePath, must start with '/storage/cloud/files/'
 */
int32_t MovingPhotoFileUtils::GetExtraDataVersionByFilePath(const std::string &filePath, uint32_t &version)
{
    // extraDataPath: /storage/cloud/${userId}/files/.editData/Photo/${bucketId}/${name}.${suffix}/extraData
    std::string extraPath = GetMovingPhotoExtraDataPath(filePath);
    bool isValid = !extraPath.empty() && MediaPureFileUtils::IsFileExists(extraPath);
    CHECK_AND_RETURN_RET(isValid, E_NO_SUCH_FILE);

    int32_t ret = MovingPhotoFileUtils::GetExtraDataVersion(extraPath, version);
    CHECK_AND_RETURN_RET(ret == E_OK, ret);
    isValid = version == LIVE_PHOTO_4D_VERSION;
    CHECK_AND_PRINT_INFO_LOG(
        !isValid, "livephoto_4d_status, filePath: %{public}s", MediaPathUtils::DesensitizePath(filePath).c_str());
    return E_OK;
}

void MovingPhotoFileUtils::GetLocalAssetSize(const int32_t movingPhotoEffectMode, const std::string& filePath,
    const int64_t size, int64_t& localAssetSize)
{
    if (movingPhotoEffectMode != static_cast<int32_t>(MovingPhotoEffectMode::IMAGE_ONLY)) {
        localAssetSize = size;
    } else {
        struct stat statInfo {};
        if (stat(filePath.c_str(), &statInfo) != 0) {
            MEDIA_ERR_LOG("stat syscall err %{public}d.", errno);
            return;
        }
        localAssetSize = static_cast<int64_t>(statInfo.st_size);
    }
}

bool MovingPhotoFileUtils::DecomposeLivePhoto(const string &filePath)
{
    if (!IsLivePhoto(filePath)) {
        return false;
    }
    string videoPath = GetMovingPhotoVideoPath(filePath);
    string extraDataPath = GetMovingPhotoExtraDataPath(filePath);
    string extraPathDir = GetMovingPhotoExtraDataDir(filePath);
    if (!MediaPureFileUtils::IsFileExists(extraPathDir) && !MediaPureFileUtils::CreateDirectory(extraPathDir)) {
        MEDIA_WARN_LOG("Failed to create local extra data dir");
    }
    int32_t ret = ConvertToMovingPhoto(filePath, filePath, videoPath, extraDataPath);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("Failed to convert live photo, ret:%{public}d", ret);
        (void)MediaFileUtils::DeleteFile(filePath);
        (void)MediaFileUtils::DeleteFile(videoPath);
        (void)MediaFileUtils::DeleteDir(extraPathDir);
    }
    return true;
}
// LCOV_EXCL_STOP
} // namespace OHOS::Media