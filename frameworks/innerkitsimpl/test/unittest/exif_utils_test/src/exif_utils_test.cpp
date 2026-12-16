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

#define MLOG_TAG "ExifUtilsUnitTest"

#include "exif_utils_test.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "exif_metadata.h"
#include "exif_utils_test_image.h"
#include "image_source.h"
#include "media_exif.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "picture.h"
#include "pixel_map.h"

#define PRIVATE public
#include "exif_utils.h"
#undef PRIVATE

using namespace std;
using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
// Base directory is overridable so the same suite can run on device (/data/test)
// and on the host-side equivalent harness (EXIF_UT_DIR=/tmp/...).
constexpr const char *DEFAULT_TEST_BASE = "/data/test";
constexpr const char *TEST_SOURCE_REL = "/res/exif_utils_test.jpg";
constexpr const char *TEST_WORK_PREFIX = "/exif_utils_test_work_";
constexpr const char *NOT_EXIST_EXIF = "/data/test/not_exist_exif.jpg";
constexpr int32_t TEST_PIXELMAP_WIDTH = 2;
constexpr int32_t TEST_PIXELMAP_HEIGHT = 3;
constexpr uint32_t TEST_PIXELMAP_BUFFER_LENGTH = 8;
constexpr mode_t FILE_PERM_RW = 0644;
constexpr mode_t DIR_PERM_RWX = 0755;

// A fresh working copy per test case keeps each case independent of the EXIF
// properties written by its predecessors.
string g_workPath;

string GetTestBaseDir()
{
    const char *env = getenv("EXIF_UT_DIR");
    return (env == nullptr || env[0] == '\0') ? string(DEFAULT_TEST_BASE) : string(env);
}

string GetTestSourcePath()
{
    return GetTestBaseDir() + TEST_SOURCE_REL;
}

string GetTestWorkPath()
{
    return g_workPath;
}

void EnsureDirectory(const string &path)
{
    struct stat st;
    if (stat(path.c_str(), &st) == 0) {
        return;
    }
    // Support multi-level paths such as "/tmp/foo/bar/res".
    for (size_t pos = path.find('/', 1); pos != string::npos; pos = path.find('/', pos + 1)) {
        const string parent = path.substr(0, pos);
        if (stat(parent.c_str(), &st) != 0) {
            mkdir(parent.c_str(), DIR_PERM_RWX);
        }
    }
    mkdir(path.c_str(), DIR_PERM_RWX);
}

void EnsureSourceExist(const string &path)
{
    struct stat st;
    // An empty file is treated as missing: a failed push may leave a 0-byte file
    // behind, which can never be parsed as an image.
    if (stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
        return;
    }
    ofstream out(path, ios::binary | ios::trunc);
    out.write(reinterpret_cast<const char *>(ExifUtilsTestResource::EXIF_UTILS_TEST_JPG),
        ExifUtilsTestResource::EXIF_UTILS_TEST_JPG_LEN);
}

bool CopyFile(const string &src, const string &dst)
{
    ifstream in(src, ios::binary);
    ofstream out(dst, ios::binary | ios::trunc);
    if (!in.is_open() || !out.is_open()) {
        return false;
    }
    out << in.rdbuf();
    // operator<<(streambuf*) sets failbit when it inserts no characters, so an
    // empty source must not be reported through good(). Only real I/O errors matter.
    return !in.bad() && !out.bad();
}

shared_ptr<Picture> CreateTestPicture()
{
    const uint32_t color[TEST_PIXELMAP_BUFFER_LENGTH] = { 0x80, 0x02, 0x04, 0x08, 0x40, 0x02, 0x04, 0x08 };
    InitializationOptions options;
    options.size.width = TEST_PIXELMAP_WIDTH;
    options.size.height = TEST_PIXELMAP_HEIGHT;
    options.srcPixelFormat = PixelFormat::UNKNOWN;
    options.pixelFormat = PixelFormat::UNKNOWN;
    options.alphaType = AlphaType::IMAGE_ALPHA_TYPE_OPAQUE;
    unique_ptr<PixelMap> tmpPixelMap = PixelMap::Create(color, TEST_PIXELMAP_BUFFER_LENGTH, options);
    shared_ptr<PixelMap> pixelMap = shared_ptr<PixelMap>(std::move(tmpPixelMap));
    if (pixelMap == nullptr) {
        return nullptr;
    }
    unique_ptr<Picture> tmpPicture = Picture::Create(pixelMap);
    return shared_ptr<Picture>(std::move(tmpPicture));
}
} // namespace

void ExifUtilsTest::SetUpTestCase(void)
{
    const string baseDir = GetTestBaseDir();
    EnsureDirectory(baseDir);
    EnsureDirectory(baseDir + "/res");
    EnsureSourceExist(GetTestSourcePath());
}

void ExifUtilsTest::TearDownTestCase(void) {}

void ExifUtilsTest::SetUp()
{
    static int32_t caseIndex = 0;
    const string src = GetTestSourcePath();
    g_workPath = GetTestBaseDir() + TEST_WORK_PREFIX + to_string(caseIndex++) + ".jpg";
    chmod(src.c_str(), FILE_PERM_RW);
    chmod(g_workPath.c_str(), FILE_PERM_RW);
    // The file may not exist yet on the first case; removal failure is harmless here.
    (void)remove(g_workPath.c_str());
    ASSERT_TRUE(CopyFile(src, g_workPath));
}

void ExifUtilsTest::TearDown()
{
    if (g_workPath.empty()) {
        return;
    }
    chmod(g_workPath.c_str(), FILE_PERM_RW);
    // Best-effort cleanup; leaving the temp file behind does not affect the next case.
    (void)remove(g_workPath.c_str());
}

/**
 * @tc.name: exif_utils_location_value_to_string_001
 * @tc.desc: positive coordinate is converted to "degree, minute, second" string.
 */
HWTEST_F(ExifUtilsTest, exif_utils_location_value_to_string_001, TestSize.Level1)
{
    double latitude = 31.2592678069444;
    EXPECT_EQ(ExifUtils::LocationValueToString(latitude), "31, 15, 33.364105");
    double longitude = 121.617393493611;
    EXPECT_EQ(ExifUtils::LocationValueToString(longitude), "121, 37, 2.616577");
    // 零坐标边界：度/分/秒均为 0
    EXPECT_EQ(ExifUtils::LocationValueToString(0.0), "0, 0, 0.000000");
}

/**
 * @tc.name: exif_utils_location_value_to_string_002
 * @tc.desc: negative coordinate uses its absolute value for conversion.
 */
HWTEST_F(ExifUtilsTest, exif_utils_location_value_to_string_002, TestSize.Level1)
{
    double latitude = -31.2592678069444;
    EXPECT_EQ(ExifUtils::LocationValueToString(latitude), "31, 15, 33.364105");
    double longitude = -121.617393493611;
    EXPECT_EQ(ExifUtils::LocationValueToString(longitude), "121, 37, 2.616577");
    // 负坐标取绝对值后再换算，验证分钟进位
    EXPECT_EQ(ExifUtils::LocationValueToString(-1.5), "1, 30, 0.000000");
}

/**
 * @tc.name: exif_utils_write_gps_exif_info_001
 * @tc.desc: create image source failed when path does not exist.
 */
HWTEST_F(ExifUtilsTest, exif_utils_write_gps_exif_info_001, TestSize.Level1)
{
    ASSERT_NE(access(NOT_EXIST_EXIF, F_OK), 0);
    auto ret = ExifUtils::WriteGpsExifInfo(NOT_EXIST_EXIF, 12.3, 45.6);
    EXPECT_EQ(ret, E_ERR);

    uint32_t errorCode = 0;
    SourceOptions opts;
    auto imageSource = ImageSource::CreateImageSource(NOT_EXIST_EXIF, opts, errorCode);
    EXPECT_EQ(imageSource, nullptr);
}

/**
 * @tc.name: exif_utils_write_gps_exif_info_004
 * @tc.desc: modify property failure path still returns E_OK (write on read-only file).
 */
HWTEST_F(ExifUtilsTest, exif_utils_write_gps_exif_info_004, TestSize.Level1)
{
    const string work = GetTestWorkPath();
    ASSERT_EQ(chmod(work.c_str(), 0444), 0);
    auto ret = ExifUtils::WriteGpsExifInfo(work, 12.3, 45.6);
    chmod(work.c_str(), 0644);
    EXPECT_EQ(ret, E_OK);

    // The write failures are swallowed, so nothing is persisted into the image.
    uint32_t errorCode = 0;
    SourceOptions opts;
    auto imageSource = ImageSource::CreateImageSource(work, opts, errorCode);
    ASSERT_NE(imageSource, nullptr);
    string value;
    EXPECT_NE(imageSource->GetImagePropertyString(0, PHOTO_DATA_IMAGE_GPS_LONGITUDE, value), 0);
}

/**
 * @tc.name: exif_utils_modify_exif_by_path_001
 * @tc.desc: empty values returns E_OK without touching image.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_path_001, TestSize.Level1)
{
    const string work = GetTestWorkPath();
    ASSERT_EQ(access(work.c_str(), F_OK), 0);
    map<string, string> values;
    EXPECT_TRUE(values.empty());
    EXPECT_EQ(ExifUtils::ModifyExifByPath(work, values), E_OK);

    uint32_t errorCode = 0;
    SourceOptions opts;
    auto imageSource = ImageSource::CreateImageSource(work, opts, errorCode);
    ASSERT_NE(imageSource, nullptr);
}

/**
 * @tc.name: exif_utils_modify_exif_by_path_002
 * @tc.desc: create image source failed when path does not exist.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_path_002, TestSize.Level1)
{
    ASSERT_NE(access(NOT_EXIST_EXIF, F_OK), 0);
    map<string, string> values = {{PHOTO_DATA_IMAGE_GPS_LONGITUDE, "12, 20, 0.000000"}};
    ASSERT_EQ(values.size(), 1u);
    EXPECT_EQ(ExifUtils::ModifyExifByPath(NOT_EXIST_EXIF, values), E_ERR);

    uint32_t errorCode = 0;
    SourceOptions opts;
    auto imageSource = ImageSource::CreateImageSource(NOT_EXIST_EXIF, opts, errorCode);
    EXPECT_EQ(imageSource, nullptr);
}

/**
 * @tc.name: exif_utils_modify_exif_by_path_004
 * @tc.desc: invalid key triggers modify failure log but still returns E_OK.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_path_004, TestSize.Level1)
{
    const string work = GetTestWorkPath();
    map<string, string> values = {{"NotExistExifKey", "1"}};
    EXPECT_EQ(ExifUtils::ModifyExifByPath(work, values), E_OK);

    // The invalid key is not persisted while the call still reports success.
    uint32_t errorCode = 0;
    SourceOptions opts;
    auto imageSource = ImageSource::CreateImageSource(work, opts, errorCode);
    ASSERT_NE(imageSource, nullptr);
    string value;
    EXPECT_NE(imageSource->GetImagePropertyString(0, "NotExistExifKey", value), 0);
}

/**
 * @tc.name: exif_utils_modify_exif_by_picture_001
 * @tc.desc: empty values returns E_OK even when picture is nullptr.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_picture_001, TestSize.Level1)
{
    shared_ptr<Picture> picture = nullptr;
    map<string, string> values;
    EXPECT_TRUE(values.empty());
    // 空 values 在判空 picture 之前直接返回 E_OK
    EXPECT_EQ(ExifUtils::ModifyExifByPicture(picture, values), E_OK);

    // 空 values 提前返回时不会为合法 picture 创建 exif metadata
    shared_ptr<Picture> validPicture = CreateTestPicture();
    ASSERT_NE(validPicture, nullptr);
    EXPECT_EQ(ExifUtils::ModifyExifByPicture(validPicture, values), E_OK);
    EXPECT_EQ(validPicture->GetExifMetadata(), nullptr);
}

/**
 * @tc.name: exif_utils_modify_exif_by_picture_002
 * @tc.desc: nullptr picture returns E_ERR.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_picture_002, TestSize.Level1)
{
    shared_ptr<Picture> picture = nullptr;
    map<string, string> values = {{"GPSLatitude", "31/1 15/1 33/1"}};
    EXPECT_EQ(picture, nullptr);
    EXPECT_EQ(ExifUtils::ModifyExifByPicture(picture, values), E_ERR);

    // 空 picture 的失败与具体 key 无关
    map<string, string> otherValues = {{PHOTO_DATA_IMAGE_GPS_LONGITUDE, "121/1 37/1 2/1"}};
    EXPECT_EQ(ExifUtils::ModifyExifByPicture(picture, otherValues), E_ERR);
}

/**
 * @tc.name: exif_utils_modify_exif_by_picture_003
 * @tc.desc: picture without exif metadata returns E_ERR.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_picture_003, TestSize.Level1)
{
    shared_ptr<Picture> picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    ASSERT_EQ(picture->GetExifMetadata(), nullptr);
    map<string, string> values = {{"GPSLatitude", "31/1 15/1 33/1"}};
    EXPECT_EQ(ExifUtils::ModifyExifByPicture(picture, values), E_ERR);
}

/**
 * @tc.name: exif_utils_modify_exif_by_picture_004
 * @tc.desc: valid value is set into picture exif metadata successfully.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_picture_004, TestSize.Level1)
{
    shared_ptr<Picture> picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    picture->CreateExifMetadata();
    auto metadata = picture->GetExifMetadata();
    ASSERT_NE(metadata, nullptr);

    map<string, string> values = {{"GPSLatitude", "31/1 15/1 33/1"}};
    EXPECT_EQ(ExifUtils::ModifyExifByPicture(picture, values), E_OK);
    string value;
    EXPECT_EQ(metadata->GetValue("GPSLatitude", value), 0);
    // image_framework may return the raw rational form "31/1 15/1 33/1" or the
    // normalized DMS form "31, 15, 33"; both mean the value was set successfully.
    EXPECT_FALSE(value.empty());
    EXPECT_EQ(value.rfind("31", 0), 0);
}

/**
 * @tc.name: exif_utils_modify_exif_by_picture_005
 * @tc.desc: set value failure is logged but still returns E_OK.
 */
HWTEST_F(ExifUtilsTest, exif_utils_modify_exif_by_picture_005, TestSize.Level1)
{
    shared_ptr<Picture> picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    picture->CreateExifMetadata();
    auto metadata = picture->GetExifMetadata();
    ASSERT_NE(metadata, nullptr);

    map<string, string> values = {{"GPSLatitude", ""}};
    EXPECT_EQ(ExifUtils::ModifyExifByPicture(picture, values), E_OK);
    string value;
    EXPECT_NE(metadata->GetValue("GPSLatitude", value), 0);
}
} // namespace Media
} // namespace OHOS
