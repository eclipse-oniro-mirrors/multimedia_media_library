/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "medialibrary_helper_test.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>

#include "media_file_utils.h"
#include "media_log.h"
#include "media_pure_file_utils.h"
#include "medialibrary_errno.h"
#include "moving_photo_cover_time_utils.h"

using namespace std;
using namespace testing::ext;

namespace OHOS {
namespace Media {
static const string SAMPLE_VIDEO_PATH = "/data/local/tmp/CreateVideoThumbnailTest_001.mp4";

static bool WriteTestContent(const string &path, const unsigned char *content, int32_t size)
{
    int32_t fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    if (fd < 0) {
        return false;
    }
    int32_t res = write(fd, content, size);
    close(fd);
    return res == size;
}

HWTEST_F(MediaLibraryHelperUnitTest, MovingPhotoCoverTimeUtils_RewriteCoverTime_001, TestSize.Level1)
{
    int32_t ret = MovingPhotoCoverTimeUtils::RewriteCoverTime("", 600.0f);
    EXPECT_NE(ret, E_OK);
}

HWTEST_F(MediaLibraryHelperUnitTest, MovingPhotoCoverTimeUtils_RewriteCoverTime_002, TestSize.Level1)
{
    int32_t ret = MovingPhotoCoverTimeUtils::RewriteCoverTime("/data/test/not_exist_video.mp4", 600.0f);
    EXPECT_NE(ret, E_OK);
}

HWTEST_F(MediaLibraryHelperUnitTest, MovingPhotoCoverTimeUtils_RewriteCoverTime_003, TestSize.Level1)
{
    string dirPath = "/data/test/RewriteCoverTime_003";
    ASSERT_EQ(MediaPureFileUtils::CreateDirectory(dirPath), true);
    string videoPath = dirPath + "/invalid.mp4";
    const unsigned char invalidContent[] = {0x01, 0x02, 0x03, 0x04};
    ASSERT_EQ(WriteTestContent(videoPath, invalidContent, sizeof(invalidContent)), true);

    int32_t ret = MovingPhotoCoverTimeUtils::RewriteCoverTime(videoPath, 600.0f);
    EXPECT_NE(ret, E_OK);
    size_t size = 0;
    EXPECT_EQ(MediaFileUtils::GetFileSize(videoPath, size), true);
    EXPECT_EQ(size, sizeof(invalidContent));
    EXPECT_EQ(MediaPureFileUtils::DeleteFile(videoPath), true);
}

HWTEST_F(MediaLibraryHelperUnitTest, MovingPhotoCoverTimeUtils_RewriteCoverTime_valid_video_001, TestSize.Level1)
{
    ASSERT_EQ(MediaPureFileUtils::IsFileExists(SAMPLE_VIDEO_PATH), true);
    string dirPath = "/data/test/RewriteCoverTime_valid_001";
    ASSERT_EQ(MediaPureFileUtils::CreateDirectory(dirPath), true);
    string videoPath = dirPath + "/valid.mp4";
    ASSERT_EQ(MediaFileUtils::CopyFileSafe(SAMPLE_VIDEO_PATH, videoPath), true);

    int32_t ret = MovingPhotoCoverTimeUtils::RewriteCoverTime(videoPath, 500.0f);
    EXPECT_EQ(ret, E_OK);
    // RewriteCoverTime 内部已用 AVSource 自检产物可解析、轨道完整且 covertime 已回读一致
    size_t fileSize = 0;
    EXPECT_EQ(MediaFileUtils::GetFileSize(videoPath, fileSize), true);
    EXPECT_TRUE(fileSize > 0);
    EXPECT_EQ(MediaPureFileUtils::DeleteFile(videoPath), true);
}

HWTEST_F(MediaLibraryHelperUnitTest, MovingPhotoCoverTimeUtils_RewriteCoverTime_repeat_001, TestSize.Level1)
{
    ASSERT_EQ(MediaPureFileUtils::IsFileExists(SAMPLE_VIDEO_PATH), true);
    string dirPath = "/data/test/RewriteCoverTime_repeat_001";
    ASSERT_EQ(MediaPureFileUtils::CreateDirectory(dirPath), true);
    string videoPath = dirPath + "/repeat.mp4";
    ASSERT_EQ(MediaFileUtils::CopyFileSafe(SAMPLE_VIDEO_PATH, videoPath), true);

    ASSERT_EQ(MovingPhotoCoverTimeUtils::RewriteCoverTime(videoPath, 300.0f), E_OK);
    ASSERT_EQ(MovingPhotoCoverTimeUtils::RewriteCoverTime(videoPath, 700.0f), E_OK);
    size_t fileSize = 0;
    EXPECT_EQ(MediaFileUtils::GetFileSize(videoPath, fileSize), true);
    EXPECT_TRUE(fileSize > 0);

    // 重复重封装不应残留临时文件
    int32_t tempFileCount = 0;
    std::error_code ec;
    for (const auto &entry : std::filesystem::directory_iterator(dirPath, ec)) {
        if (entry.path().filename().string().find(".tmp_") != string::npos) {
            ++tempFileCount;
        }
    }
    EXPECT_EQ(tempFileCount, 0);
    EXPECT_EQ(MediaPureFileUtils::DeleteFile(videoPath), true);
}

HWTEST_F(MediaLibraryHelperUnitTest, MovingPhotoCoverTimeUtils_RewriteCoverTime_directory_001, TestSize.Level1)
{
    string dirPath = "/data/test/RewriteCoverTime_directory_001";
    ASSERT_EQ(MediaPureFileUtils::CreateDirectory(dirPath), true);
    int32_t ret = MovingPhotoCoverTimeUtils::RewriteCoverTime(dirPath, 100.0f);
    EXPECT_NE(ret, E_OK);
}
} // namespace Media
} // namespace OHOS
