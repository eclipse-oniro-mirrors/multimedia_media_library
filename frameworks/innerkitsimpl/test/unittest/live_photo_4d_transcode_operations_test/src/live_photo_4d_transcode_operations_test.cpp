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

#define MLOG_TAG "LivePhoto4dTranscodeOperationsTest"

#include "live_photo_4d_transcode_operations_test.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <unistd.h>

#include "live_photo_4d_transcode_codec.h"
#include "live_photo_4d_transcode_operations.h"
#include "live_photo_4d_transcode_service.h"
#include "media_edit_utils.h"
#include "medialibrary_errno.h"
#include "moving_photo_file_utils.h"

using namespace testing::ext;
namespace fs = std::filesystem;

namespace OHOS::Media {
namespace {
constexpr const char *DUPLICATE_VIDEO_NAME = "livephoto_4d_transcode_video.mp4";
constexpr const char *EDITDATA_TOKEN = ".editData";
constexpr int64_t INVALID_TIMESTAMP = -99;

// 外部依赖打桩状态：被测文件通过以下静态接口访问外部依赖，此处以可编程桩替换。
std::string g_stubEditDataDir;
std::string g_stubTransCodePath;
std::string g_stubVideoPath;
std::string g_stubExtraDataPath;
int32_t g_stubClipRet = E_OK;
bool g_stubClipCreateDst = false;
int64_t g_stubLastStartMs = INVALID_TIMESTAMP;
int64_t g_stubLastEndMs = INVALID_TIMESTAMP;

void WriteFile(const std::string &path, size_t size)
{
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    std::string data(size, 'a');
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
}

std::string DuplicateVideoPath(const std::string &dir)
{
    return dir + "/" + DUPLICATE_VIDEO_NAME;
}
}  // namespace

// 外部依赖打桩：MediaEditUtils
std::string MediaEditUtils::GetEditDataDirForCloud(const std::string &photoPath, int32_t userId)
{
    (void)photoPath;
    (void)userId;
    return g_stubEditDataDir;
}

std::string MediaEditUtils::GetTransCodePath(const std::string &photoPath, int32_t userId)
{
    (void)photoPath;
    (void)userId;
    return g_stubTransCodePath;
}

// 外部依赖打桩：MovingPhotoFileUtils
std::string MovingPhotoFileUtils::GetMovingPhotoVideoPath(const std::string &imagePath, int32_t userId)
{
    (void)imagePath;
    (void)userId;
    return g_stubVideoPath;
}

std::string MovingPhotoFileUtils::GetMovingPhotoExtraDataPath(const std::string &imagePath, int32_t userId)
{
    (void)imagePath;
    (void)userId;
    return g_stubExtraDataPath;
}

// 外部依赖打桩：LivePhoto4dTranscodeCodec
int32_t LivePhoto4dTranscodeCodec::ClipAndTranscode(int32_t srcFd, int64_t srcOffset, int64_t srcSize,
    int32_t dstFd, int64_t startMs, int64_t endMs, const LivePhoto4dTranscodeOpts &opts)
{
    (void)srcOffset;
    (void)srcSize;
    (void)opts;
    g_stubLastStartMs = startMs;
    g_stubLastEndMs = endMs;
    if (g_stubClipCreateDst && srcFd > 0 && dstFd > 0) {
        const char data = 'x';
        ssize_t ret = write(dstFd, &data, 1);
        (void)ret;
    }
    return g_stubClipRet;
}

void LivePhoto4dTranscodeOperationsTest::SetUpTestCase(void)
{
}

void LivePhoto4dTranscodeOperationsTest::TearDownTestCase(void)
{
}

void LivePhoto4dTranscodeOperationsTest::SetUp()
{
    static int32_t counter = 0;
    // 设备侧默认 /data/test；宿主侧验证可通过环境变量覆盖根目录
    const char *rootDir = std::getenv("LP4D_TEST_DIR");
    std::string root = (rootDir == nullptr || rootDir[0] == '\0') ? "/data/test" : rootDir;
    baseDir_ = root + "/lp4d_ops_test_" + std::to_string(getpid()) + "_" + std::to_string(++counter);
    std::error_code ec;
    fs::remove_all(baseDir_, ec);
    fs::create_directories(baseDir_, ec);
    // 重置打桩状态
    g_stubEditDataDir.clear();
    g_stubTransCodePath.clear();
    g_stubVideoPath.clear();
    g_stubExtraDataPath.clear();
    g_stubClipRet = E_OK;
    g_stubClipCreateDst = false;
    g_stubLastStartMs = INVALID_TIMESTAMP;
    g_stubLastEndMs = INVALID_TIMESTAMP;
}

void LivePhoto4dTranscodeOperationsTest::TearDown()
{
    std::error_code ec;
    fs::remove_all(baseDir_, ec);
}

/**
 * @tc.name: GenerateDuplicateFiles_EmptyPhotoPath_001
 * @tc.desc: photoPath 为空应返回 E_INVALID_ARGUMENTS
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_EmptyPhotoPath_001, TestSize.Level1)
{
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("", 100, range);
    EXPECT_EQ(ret, E_INVALID_ARGUMENTS);
}

/**
 * @tc.name: GenerateDuplicateFiles_EmptyDir_002
 * @tc.desc: 兜底目录为空应返回 E_FAIL
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_EmptyDir_002, TestSize.Level1)
{
    g_stubEditDataDir = "";
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * @tc.name: GenerateDuplicateFiles_EnsureDirectoryFail_003
 * @tc.desc: 目标目录某级为普通文件导致 EnsureDirectory 失败，返回 E_FAIL
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_EnsureDirectoryFail_003, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN;
    fs::create_directories(editData + "/blocker");
    (void)fs::remove(editData + "/blocker");
    WriteFile(editData + "/blocker", 1);  // blocker 为普通文件，无法作为中间目录
    g_stubEditDataDir = editData + "/blocker/sub";
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * @tc.name: GenerateDuplicateFiles_PathTraversalRejected_004
 * @tc.desc: 目录路径包含 ".." 段，路径穿越校验失败，返回 E_FAIL
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_PathTraversalRejected_004, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN;
    fs::create_directories(editData + "/x");
    g_stubEditDataDir = editData + "/x/../y";
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * @tc.name: GenerateDuplicateFiles_OpenSrcFail_005
 * @tc.desc: 源视频打不开（文件不存在）返回 E_FAIL
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_OpenSrcFail_005, TestSize.Level1)
{
    g_stubEditDataDir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    g_stubVideoPath = baseDir_ + "/src_not_exist.mp4";
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * @tc.name: GenerateDuplicateFiles_OpenDstFail_006
 * @tc.desc: 目标视频路径为已存在目录导致 open dst 失败，返回 E_FAIL
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_OpenDstFail_006, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    g_stubEditDataDir = editData;
    g_stubVideoPath = baseDir_ + "/src.mp4";
    WriteFile(g_stubVideoPath, 16);
    // 将目标视频路径预先建成目录，open(O_WRONLY) 会因 EISDIR 失败
    fs::create_directories(DuplicateVideoPath(editData));
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * @tc.name: GenerateDuplicateFiles_DegenerateRangeFallback_007
 * @tc.desc: endMs<=startMs 时退化为整段转码（startMs=endMs=-1），转码成功返回 E_OK 且产出文件
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_DegenerateRangeFallback_007, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    g_stubEditDataDir = editData;
    g_stubVideoPath = baseDir_ + "/src.mp4";
    WriteFile(g_stubVideoPath, 16);
    g_stubClipRet = E_OK;
    g_stubClipCreateDst = true;
    LivePhoto4dClipRange range;
    range.startTime = 0;
    range.endTime = 0;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(g_stubLastStartMs, -1);
    EXPECT_EQ(g_stubLastEndMs, -1);
    EXPECT_TRUE(fs::exists(DuplicateVideoPath(editData)));
}

/**
 * @tc.name: GenerateDuplicateFiles_NormalRange_008
 * @tc.desc: 正常裁剪区间应原样（微秒转毫秒）透传给 codec 并成功产出文件
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_NormalRange_008, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    g_stubEditDataDir = editData;
    g_stubVideoPath = baseDir_ + "/src.mp4";
    WriteFile(g_stubVideoPath, 16);
    g_stubClipRet = E_OK;
    g_stubClipCreateDst = true;
    LivePhoto4dClipRange range;
    range.startTime = 500000;   // 500ms
    range.endTime = 3500000;    // 3500ms
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(g_stubLastStartMs, 500);
    EXPECT_EQ(g_stubLastEndMs, 3500);
    EXPECT_TRUE(fs::exists(DuplicateVideoPath(editData)));
}

/**
 * @tc.name: GenerateDuplicateFiles_ClipFailCleanup_009
 * @tc.desc: 转码失败应清理已产生的输出文件并透传错误码
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_ClipFailCleanup_009, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    g_stubEditDataDir = editData;
    g_stubVideoPath = baseDir_ + "/src.mp4";
    WriteFile(g_stubVideoPath, 16);
    g_stubClipRet = E_FAIL;
    g_stubClipCreateDst = true;  // 失败前已写出半成品文件，验证清理分支
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_FALSE(fs::exists(DuplicateVideoPath(editData)));
}

/**
 * @tc.name: GenerateDuplicateFiles_EmptySrcVideoPath_010
 * @tc.desc: 源视频路径为空应返回 E_FAIL
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_EmptySrcVideoPath_010, TestSize.Level1)
{
    g_stubEditDataDir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    g_stubVideoPath = "";
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_FAIL);
}

/**
 * @tc.name: GenerateDuplicateFiles_DirWithTrailingSlash_011
 * @tc.desc: 目标目录以 '/' 结尾时 EnsureDirectory 走"目录已在循环中创建完成"分支，仍能成功
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_DirWithTrailingSlash_011, TestSize.Level1)
{
    g_stubEditDataDir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo/";
    g_stubVideoPath = baseDir_ + "/src.mp4";
    WriteFile(g_stubVideoPath, 16);
    g_stubClipRet = E_OK;
    g_stubClipCreateDst = true;
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(fs::exists(g_stubEditDataDir + DUPLICATE_VIDEO_NAME));
}

/**
 * @tc.name: IsDirWithinEditData_EmptyOrTraversal_012
 * @tc.desc: 目录为空或包含 ".." 段时应判为非法
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, IsDirWithinEditData_EmptyOrTraversal_012, TestSize.Level1)
{
    const std::string emptyDir;
    EXPECT_FALSE(LivePhoto4dTranscodeOperations::IsDirWithinEditData(emptyDir));

    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN;
    fs::create_directories(editData);
    // 路径中任意位置出现 ".." 段都应直接拒绝，不进入 realpath 校验
    EXPECT_FALSE(LivePhoto4dTranscodeOperations::IsDirWithinEditData(editData + "/x/../y"));
    EXPECT_FALSE(LivePhoto4dTranscodeOperations::IsDirWithinEditData("../" + editData));
    // 已存在的合法 editData 目录应通过校验
    EXPECT_TRUE(LivePhoto4dTranscodeOperations::IsDirWithinEditData(editData));
}

/**
 * @tc.name: IsDirWithinEditData_RealpathFallback_013
 * @tc.desc: 目录尚未创建时回退到父目录校验：父目录在 .editData 内返回 true；父目录非法返回 false；无 '/' 返回 false
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, IsDirWithinEditData_RealpathFallback_013, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN;
    fs::create_directories(editData);
    // 目录未创建，父目录 editData 存在且合法
    EXPECT_TRUE(LivePhoto4dTranscodeOperations::IsDirWithinEditData(editData + "/not_created_child"));
    // 父目录不存在，realpath 失败
    EXPECT_FALSE(LivePhoto4dTranscodeOperations::IsDirWithinEditData("/nonexistent_lp4d_root/sub"));
    // 无 '/' 分隔符，pos 为 npos
    EXPECT_FALSE(LivePhoto4dTranscodeOperations::IsDirWithinEditData("no_slash_dir"));
    // 仅首字符 '/'，pos 为 0
    EXPECT_FALSE(LivePhoto4dTranscodeOperations::IsDirWithinEditData("/lp4d_nonexistent_root_only"));
}

/**
 * @tc.name: GenerateDuplicateFiles_DirAlreadyExists_017
 * @tc.desc: 目标目录已存在时 EnsureDirectory 走"已存在直接返回"分支，转码仍成功
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, GenerateDuplicateFiles_DirAlreadyExists_017, TestSize.Level1)
{
    std::string editData = baseDir_ + "/" + EDITDATA_TOKEN + "/existing";
    fs::create_directories(editData);
    g_stubEditDataDir = editData;
    g_stubVideoPath = baseDir_ + "/src.mp4";
    WriteFile(g_stubVideoPath, 16);
    g_stubClipRet = E_OK;
    g_stubClipCreateDst = true;
    LivePhoto4dClipRange range;
    int32_t ret = LivePhoto4dTranscodeOperations::GenerateDuplicateFiles("/storage/cloud/files/a.jpg", 100, range);
    EXPECT_EQ(ret, E_OK);
    EXPECT_TRUE(fs::exists(DuplicateVideoPath(editData)));
}

/**
 * @tc.name: IsDirWithinEditData_ResolvedOutsideEditData_018
 * @tc.desc: realpath 解析成功但不在 .editData 内应判为非法
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, IsDirWithinEditData_ResolvedOutsideEditData_018, TestSize.Level1)
{
    std::string plainDir = baseDir_ + "/plain";
    fs::create_directories(plainDir);
    EXPECT_FALSE(LivePhoto4dTranscodeOperations::IsDirWithinEditData(plainDir));
}

/**
 * @tc.name: QueryDuplicateFileSize_EmptyPhotoPath_010
 * @tc.desc: photoPath 为空返回 0
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, QueryDuplicateFileSize_EmptyPhotoPath_010, TestSize.Level1)
{
    LivePhoto4dTranscodeConfig config;
    int64_t size = LivePhoto4dTranscodeOperations::QueryDuplicateFileSize("", 100, config);
    EXPECT_EQ(size, 0);
}

/**
 * @tc.name: QueryDuplicateFileSize_Combinations_011
 * @tc.desc: assetCompatible/supportedLivePhoto4d 四种组合分别取对应文件大小
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, QueryDuplicateFileSize_Combinations_011, TestSize.Level1)
{
    constexpr int64_t PHOTO_SIZE = 100;
    constexpr int64_t TRANSCODE_SIZE = 200;
    constexpr int64_t DUP_VIDEO_SIZE = 300;
    constexpr int64_t SRC_VIDEO_SIZE = 400;
    constexpr int64_t EXTRA_SIZE = 50;

    std::string dir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    fs::create_directories(dir);
    std::string photoPath = baseDir_ + "/photo.jpg";
    WriteFile(photoPath, PHOTO_SIZE);
    g_stubEditDataDir = dir;
    g_stubTransCodePath = baseDir_ + "/transcode.jpg";
    WriteFile(g_stubTransCodePath, TRANSCODE_SIZE);
    g_stubVideoPath = baseDir_ + "/source.mp4";
    WriteFile(g_stubVideoPath, SRC_VIDEO_SIZE);
    g_stubExtraDataPath = baseDir_ + "/extraData";
    WriteFile(g_stubExtraDataPath, EXTRA_SIZE);
    WriteFile(DuplicateVideoPath(dir), DUP_VIDEO_SIZE);

    LivePhoto4dTranscodeConfig config;
    // 均不需要转码
    config.assetCompatible = false;
    config.supportedLivePhoto4d = false;
    EXPECT_EQ(LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(photoPath, 100, config),
        TRANSCODE_SIZE + DUP_VIDEO_SIZE + EXTRA_SIZE);
    // 仅视频转码
    config.assetCompatible = false;
    config.supportedLivePhoto4d = true;
    EXPECT_EQ(LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(photoPath, 100, config),
        TRANSCODE_SIZE + SRC_VIDEO_SIZE + EXTRA_SIZE);
    // 仅图片转码
    config.assetCompatible = true;
    config.supportedLivePhoto4d = false;
    EXPECT_EQ(LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(photoPath, 100, config),
        PHOTO_SIZE + DUP_VIDEO_SIZE + EXTRA_SIZE);
    // 图片+视频均转码
    config.assetCompatible = true;
    config.supportedLivePhoto4d = true;
    EXPECT_EQ(LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(photoPath, 100, config),
        PHOTO_SIZE + SRC_VIDEO_SIZE + EXTRA_SIZE);
}

/**
 * @tc.name: QueryDuplicateFileSize_FilesMissing_012
 * @tc.desc: 各文件均不存在时 GetFileSize 返回 0，总大小也为 0
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, QueryDuplicateFileSize_FilesMissing_012, TestSize.Level1)
{
    g_stubEditDataDir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo_none";
    g_stubTransCodePath = baseDir_ + "/none_transcode.jpg";
    g_stubVideoPath = baseDir_ + "/none_source.mp4";
    g_stubExtraDataPath = baseDir_ + "/none_extraData";
    LivePhoto4dTranscodeConfig config;
    config.assetCompatible = true;
    config.supportedLivePhoto4d = true;
    int64_t size = LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(
        baseDir_ + "/none_photo.jpg", 100, config);
    EXPECT_EQ(size, 0);
}

/**
 * @tc.name: DeleteDuplicateFiles_EmptyPhotoPath_013
 * @tc.desc: photoPath 为空返回 E_INVALID_ARGUMENTS
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, DeleteDuplicateFiles_EmptyPhotoPath_013, TestSize.Level1)
{
    // 空 photoPath 属参数非法，任何 userId 都应直接早返回，不构造兜底目录、不删除文件。
    const std::string emptyPath;
    EXPECT_EQ(LivePhoto4dTranscodeOperations::DeleteDuplicateFiles(emptyPath, 100), E_INVALID_ARGUMENTS);
    EXPECT_EQ(LivePhoto4dTranscodeOperations::DeleteDuplicateFiles(emptyPath, 0), E_INVALID_ARGUMENTS);
    EXPECT_EQ(LivePhoto4dTranscodeOperations::DeleteDuplicateFiles(emptyPath, -1), E_INVALID_ARGUMENTS);
    // 空字符串字面量同样走早返回分支，重复调用保持幂等
    EXPECT_EQ(LivePhoto4dTranscodeOperations::DeleteDuplicateFiles("", 100), E_INVALID_ARGUMENTS);
}

/**
 * @tc.name: DeleteDuplicateFiles_FileNotExist_014
 * @tc.desc: 兜底视频不存在视为删除成功，返回 E_OK
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, DeleteDuplicateFiles_FileNotExist_014, TestSize.Level1)
{
    g_stubEditDataDir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    int32_t ret = LivePhoto4dTranscodeOperations::DeleteDuplicateFiles("/storage/cloud/files/a.jpg", 100);
    EXPECT_EQ(ret, E_OK);
}

/**
 * @tc.name: DeleteDuplicateFiles_RemoveFail_015
 * @tc.desc: 兜底视频路径为非空目录导致 remove 失败，返回 E_FAIL
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, DeleteDuplicateFiles_RemoveFail_015, TestSize.Level1)
{
    std::string dir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    fs::create_directories(DuplicateVideoPath(dir));
    WriteFile(DuplicateVideoPath(dir) + "/inner", 1);
    g_stubEditDataDir = dir;
    int32_t ret = LivePhoto4dTranscodeOperations::DeleteDuplicateFiles("/storage/cloud/files/a.jpg", 100);
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_TRUE(fs::exists(DuplicateVideoPath(dir)));
}

/**
 * @tc.name: DeleteDuplicateFiles_Success_016
 * @tc.desc: 兜底视频存在时成功删除并返回 E_OK
 * @tc.type: FUNC
 */
HWTEST_F(LivePhoto4dTranscodeOperationsTest, DeleteDuplicateFiles_Success_016, TestSize.Level1)
{
    std::string dir = baseDir_ + "/" + EDITDATA_TOKEN + "/photo";
    fs::create_directories(dir);
    WriteFile(DuplicateVideoPath(dir), 8);
    g_stubEditDataDir = dir;
    int32_t ret = LivePhoto4dTranscodeOperations::DeleteDuplicateFiles("/storage/cloud/files/a.jpg", 100);
    EXPECT_EQ(ret, E_OK);
    EXPECT_FALSE(fs::exists(DuplicateVideoPath(dir)));
}
}  // namespace OHOS::Media
