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

#define MLOG_TAG "MovingPhotoPlaybackOptimizerTest"

#include "moving_photo_playback_optimizer_test.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "file_asset.h"
#include "media_log.h"
#include "media_pure_file_utils.h"
#include "moving_photo_playback_optimizer.h"
#include "userfile_manager_types.h"

using namespace std;
using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
const string TEST_IMAGE_CONTENT = "not a real jpeg content";
const string TEST_VIDEO_CONTENT = "not a real mp4 content";

bool WriteFile(const string &path, const string &content)
{
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    ofs.close();
    return true;
}

string ReadFile(const string &path)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return "";
    }
    return string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

bool PrepareMovingPhotoFiles(const string &dir, string &imagePath, string &videoPath)
{
    if (!MediaPureFileUtils::CreateDirectory(dir)) {
        return false;
    }
    imagePath = dir + "/img.jpg";
    videoPath = dir + "/img.mp4";
    return WriteFile(imagePath, TEST_IMAGE_CONTENT) && WriteFile(videoPath, TEST_VIDEO_CONTENT);
}

int32_t CountTempFiles(const string &dir)
{
    int32_t count = 0;
    std::error_code ec;
    for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.path().filename().string().find(".tmp_") != string::npos) {
            ++count;
        }
    }
    return count;
}
} // namespace

void MovingPhotoPlaybackOptimizerTest::SetUpTestCase(void) {}
void MovingPhotoPlaybackOptimizerTest::TearDownTestCase(void) {}
void MovingPhotoPlaybackOptimizerTest::SetUp(void) {}
void MovingPhotoPlaybackOptimizerTest::TearDown(void) {}

HWTEST_F(MovingPhotoPlaybackOptimizerTest, ApplyCoverOffset_nullptr_001, TestSize.Level1)
{
    MovingPhotoPlaybackOptimizer::ApplyCoverOffsetOnPhotoSecondStage(nullptr, true);
    SUCCEED();
}

HWTEST_F(MovingPhotoPlaybackOptimizerTest, ApplyCoverOffset_skip_non_moving_photo_001, TestSize.Level1)
{
    string dir = "/data/test/MovingPhotoOptimizer_non_moving";
    string imagePath;
    string videoPath;
    ASSERT_EQ(PrepareMovingPhotoFiles(dir, imagePath, videoPath), true);
    auto fileAsset = make_shared<FileAsset>();
    fileAsset->SetPath(imagePath);
    fileAsset->SetPhotoEditTime(0);
    fileAsset->SetMovingPhotoEffectMode(0);

    MovingPhotoPlaybackOptimizer::ApplyCoverOffsetOnPhotoSecondStage(fileAsset, false);
    // 非动图应直接跳过，视频文件内容保持不变
    EXPECT_EQ(ReadFile(videoPath), TEST_VIDEO_CONTENT);
    EXPECT_EQ(CountTempFiles(dir), 0);
    EXPECT_EQ(MediaPureFileUtils::DeleteDirectory(dir), true);
}

HWTEST_F(MovingPhotoPlaybackOptimizerTest, ApplyCoverOffset_skip_unreadable_image_001, TestSize.Level1)
{
    string dir = "/data/test/MovingPhotoOptimizer_no_tag";
    string imagePath;
    string videoPath;
    ASSERT_EQ(PrepareMovingPhotoFiles(dir, imagePath, videoPath), true);
    auto fileAsset = make_shared<FileAsset>();
    fileAsset->SetPath(imagePath);
    fileAsset->SetPhotoEditTime(0);
    fileAsset->SetMovingPhotoEffectMode(0);

    MovingPhotoPlaybackOptimizer::ApplyCoverOffsetOnPhotoSecondStage(fileAsset, true);
    // 图片无法读出 offset（此处为非法 JPEG）时跳过，视频文件内容保持不变
    EXPECT_EQ(ReadFile(videoPath), TEST_VIDEO_CONTENT);
    EXPECT_EQ(CountTempFiles(dir), 0);
    EXPECT_EQ(MediaPureFileUtils::DeleteDirectory(dir), true);
}

HWTEST_F(MovingPhotoPlaybackOptimizerTest, ApplyCoverOffset_repeated_call_read_failure_001, TestSize.Level1)
{
    string dir = "/data/test/MovingPhotoOptimizer_repeat";
    string imagePath;
    string videoPath;
    ASSERT_EQ(PrepareMovingPhotoFiles(dir, imagePath, videoPath), true);
    auto fileAsset = make_shared<FileAsset>();
    fileAsset->SetPath(imagePath);
    fileAsset->SetPhotoEditTime(0);
    fileAsset->SetMovingPhotoEffectMode(0);

    MovingPhotoPlaybackOptimizer::ApplyCoverOffsetOnPhotoSecondStage(fileAsset, true);
    MovingPhotoPlaybackOptimizer::ApplyCoverOffsetOnPhotoSecondStage(fileAsset, true);
    // 读取 offset 失败的重复回调不应产生文件变更、错加偏移或临时文件残留；
    EXPECT_EQ(ReadFile(videoPath), TEST_VIDEO_CONTENT);
    EXPECT_EQ(CountTempFiles(dir), 0);
    EXPECT_EQ(MediaPureFileUtils::DeleteDirectory(dir), true);
}

HWTEST_F(MovingPhotoPlaybackOptimizerTest, DecideRefreshAction_unedited_001, TestSize.Level1)
{
    using Action = MovingPhotoPlaybackOptimizer::RefreshAction;
    // 场景①：未编辑且显示视频存在 → 刷新显示视频（即原视频）
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(false, false, true, 0.0f, 0.0f),
        Action::DISPLAY_ONLY);
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(false, false, false, 0.0f, 0.0f),
        Action::NONE);
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(false, true, true, 0.0f, 0.0f),
        Action::DISPLAY_ONLY);
}

HWTEST_F(MovingPhotoPlaybackOptimizerTest, DecideRefreshAction_edited_001, TestSize.Level1)
{
    using Action = MovingPhotoPlaybackOptimizer::RefreshAction;
    // 场景④：只有效果视频（原视频丢失）→ 异常不处理
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(true, false, true, 0.0f, 0.0f), Action::NONE);
    // 已编辑但只有原视频 → 异常不处理
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(true, true, false, 0.0f, 0.0f),
        Action::NONE);
    // 场景②：covertime 一致 → 两者都刷
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(true, true, true, 600.0f, 600.0f), Action::BOTH);
    // 场景③：covertime 不一致 → 仅刷原视频文件
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(true, true, true, 600.0f, 550.0f),
        Action::SOURCE_ONLY);
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(true, true, true, 0.0f, 600.0f), Action::NONE);
    EXPECT_EQ(MovingPhotoPlaybackOptimizer::DecideRefreshAction(true, true, true, 600.0f, 0.0f), Action::NONE);
}
} // namespace Media
} // namespace OHOS
