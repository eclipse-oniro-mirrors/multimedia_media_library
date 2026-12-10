/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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

#include "media_image_framework_utils_test.h"
#include "media_pure_file_utils.h"

#include <limits>

#include "image_source.h"
#include "media_file_utils.h"
#include "media_image_framework_utils.h"
#include "media_log.h"
#include "medialibrary_errno.h"

using namespace std;
using namespace testing::ext;

namespace OHOS {
namespace Media {

void MediaImageFrameWorkUtilsTest::SetUpTestCase(void) {}
void MediaImageFrameWorkUtilsTest::TearDownTestCase(void) {}
void MediaImageFrameWorkUtilsTest::SetUp(void) {}
void MediaImageFrameWorkUtilsTest::TearDown(void) {}

static const string HDR_PICTURE_PATH = "/data/local/tmp/HDR_picture.jpg";

static unique_ptr<ImageSource> CreateTestImageSource()
{
    string path = HDR_PICTURE_PATH;
    MEDIA_INFO_LOG("file: %{public}s exist: %{public}d", path.c_str(), MediaPureFileUtils::IsFileExists(path));
    uint32_t err;
    SourceOptions opts;
    unique_ptr<ImageSource> imageSource = ImageSource::CreateImageSource(path, opts, err);
    CHECK_AND_PRINT_LOG(err == E_OK, "ImageSource::CreateImageSource err: %{public}d", err);
    return imageSource;
}

static shared_ptr<Picture> CreateTestPicture()
{
    unique_ptr<ImageSource> imageSource = CreateTestImageSource();
    CHECK_AND_RETURN_RET_LOG(imageSource != nullptr, nullptr, "ImageSource::CreateImageSource failed");

    DecodingOptionsForPicture pictureOpts;
    pictureOpts.desireAuxiliaryPictures = {AuxiliaryPictureType::GAINMAP};
    uint32_t err;
    auto picture = imageSource->CreatePicture(pictureOpts, err);
    CHECK_AND_RETURN_RET_LOG(picture != nullptr, nullptr, "ImageSource->CreatePicture err: %{public}d", err);
    return picture;
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetExifRotate_by_image_source_Test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("GetExifRotate_by_image_source_Test_001");
    int32_t exifRotate = 0;
    unique_ptr<ImageSource> imageSource = CreateTestImageSource();
    ASSERT_NE(imageSource, nullptr);
    auto ret = MediaImageFrameWorkUtils::GetExifRotate(imageSource, exifRotate);
    EXPECT_EQ(ret, E_ERR);
    MEDIA_INFO_LOG("GetExifRotate_by_image_source_Test_001 end");
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetExifRotate_by_picture_Test_001, TestSize.Level1)
{
    int32_t exifRotate;
    auto picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    // picture->GetExifMetadata() failed
    auto ret = MediaImageFrameWorkUtils::GetExifRotate(picture, exifRotate);
    EXPECT_EQ(ret, E_ERR);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetExifRotate_by_path_Test_001, TestSize.Level1)
{
    int32_t exifRotate;
    string path = HDR_PICTURE_PATH;
    auto ret = MediaImageFrameWorkUtils::GetExifRotate(path, exifRotate);
    EXPECT_EQ(ret, E_ERR);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetOrientationKey_by_image_source_Test_001, TestSize.Level1)
{
    string orientationKey;
    unique_ptr<ImageSource> imageSource = CreateTestImageSource();
    ASSERT_NE(imageSource, nullptr);
    auto ret = MediaImageFrameWorkUtils::GetOrientationKey(imageSource, orientationKey);
    EXPECT_EQ(ret, E_OK);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetOrientationKey_by_picture_Test_001, TestSize.Level1)
{
    string orientationKey;
    auto picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    auto ret = MediaImageFrameWorkUtils::GetOrientationKey(picture, orientationKey);
    EXPECT_EQ(ret, E_OK);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, FlipAndRotatePixelMap_by_exifRotate_Test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("FlipAndRotatePixelMap_by_exifRotate_Test_001");
    int32_t exifRotate = 1;
    auto picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    auto pixelMap = picture->GetMainPixel();
    ASSERT_NE(pixelMap, nullptr);
    auto ret = MediaImageFrameWorkUtils::FlipAndRotatePixelMap((*pixelMap), exifRotate);
    EXPECT_EQ(ret, true);
    MEDIA_INFO_LOG("FlipAndRotatePixelMap_by_exifRotate_Test_001 end");
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetCoverOffsetFromImage_empty_path_Test_001, TestSize.Level1)
{
    double offsetMs = 0.0;
    auto ret = MediaImageFrameWorkUtils::GetCoverOffsetFromImage("", offsetMs);
    EXPECT_EQ(ret, E_INVALID_VALUES);
    EXPECT_EQ(offsetMs, 0.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetCoverOffsetFromImage_invalid_path_Test_001, TestSize.Level1)
{
    double offsetMs = 0.0;
    auto ret = MediaImageFrameWorkUtils::GetCoverOffsetFromImage("/data/local/tmp/not_exist_offset.jpg", offsetMs);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(offsetMs, 0.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetCoverOffsetFromImage_directory_path_Test_001, TestSize.Level1)
{
    double offsetMs = 0.0;
    auto ret = MediaImageFrameWorkUtils::GetCoverOffsetFromImage("/data/test", offsetMs);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(offsetMs, 0.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, GetCoverOffsetFromImage_no_tag_Test_001, TestSize.Level1)
{
    ASSERT_EQ(MediaPureFileUtils::IsFileExists(HDR_PICTURE_PATH), true);
    double offsetMs = 0.0;
    auto ret = MediaImageFrameWorkUtils::GetCoverOffsetFromImage(HDR_PICTURE_PATH, offsetMs);
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(offsetMs, 0.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, ParseCoverOffsetValue_double_Test_001, TestSize.Level1)
{
    // image_framework 不填 type，取值只看 doubleArrayValue，负号必须保留
    MetadataValue value;
    value.doubleArrayValue = {-25.5};
    double offsetMs = 0.0;
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_OK);
    EXPECT_DOUBLE_EQ(offsetMs, -25.5);

    value.doubleArrayValue = {-12.0, -13.0};
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_OK);
    EXPECT_DOUBLE_EQ(offsetMs, -12.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, ParseCoverOffsetValue_ignore_type_Test_001, TestSize.Level1)
{
    // type 恒为初始值 UNKNOWN 时，仍按 doubleArrayValue 取到值
    MetadataValue value;
    value.type = PropertyValueType::UNKNOWN;
    value.doubleArrayValue = {-123.456};
    double offsetMs = 0.0;
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_OK);
    EXPECT_DOUBLE_EQ(offsetMs, -123.456);

    // type 标为 STRING/DOUBLE 也不影响取值来源，仍以 doubleArrayValue 为准
    value.type = PropertyValueType::STRING;
    value.doubleArrayValue = {7.5};
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_OK);
    EXPECT_DOUBLE_EQ(offsetMs, 7.5);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, ParseCoverOffsetValue_invalid_double_Test_001, TestSize.Level1)
{
    // 首值为 NaN：有值但不可用，必须报错且不修改输出参数
    MetadataValue value;
    value.doubleArrayValue = {std::numeric_limits<double>::quiet_NaN()};
    double offsetMs = 1.0;
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_INVALID_VALUES);
    EXPECT_DOUBLE_EQ(offsetMs, 1.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, ParseCoverOffsetValue_string_only_Test_001, TestSize.Level1)
{
    // 值不在 doubleArrayValue 时不取 stringValue，按无效值处理
    MetadataValue value;
    value.type = PropertyValueType::STRING;
    value.stringValue = "-8.5";
    double offsetMs = 3.0;
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_INVALID_VALUES);
    EXPECT_DOUBLE_EQ(offsetMs, 3.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, ParseCoverOffsetValue_no_value_Test_001, TestSize.Level1)
{
    // 只有 doubleArrayValue 承载 offset，其余字段都不取
    MetadataValue value;
    double offsetMs = 0.0;
    value.type = PropertyValueType::INT;
    value.intArrayValue = {10};
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_INVALID_VALUES);

    value.type = PropertyValueType::UNKNOWN;
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_INVALID_VALUES);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, ParseCoverOffsetValue_non_finite_Test_001, TestSize.Level1)
{
    MetadataValue value;
    double offsetMs = 4.0;
    value.doubleArrayValue = {std::numeric_limits<double>::infinity()};
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_INVALID_VALUES);
    EXPECT_DOUBLE_EQ(offsetMs, 4.0);

    value.doubleArrayValue = {-std::numeric_limits<double>::infinity()};
    EXPECT_EQ(MediaImageFrameWorkUtils::ParseCoverOffsetValue(value, offsetMs), E_INVALID_VALUES);
    EXPECT_DOUBLE_EQ(offsetMs, 4.0);
}

HWTEST_F(MediaImageFrameWorkUtilsTest, FlipAndRotatePixelMap_by_FlipAndRotateInfo_Test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("FlipAndRotatePixelMap_by_FlipAndRotateInfo_Test_001");
    FlipAndRotateInfo info;
    auto picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    auto pixelMap = picture->GetMainPixel();
    ASSERT_NE(pixelMap, nullptr);
    auto ret = MediaImageFrameWorkUtils::FlipAndRotatePixelMap((*pixelMap), info);
    EXPECT_EQ(ret, true);
    MEDIA_INFO_LOG("FlipAndRotatePixelMap_by_FlipAndRotateInfo_Test_001");
}

} // namespace Media
} // namespace OHOS