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

#include "thumbnail_encoder_test.h"

#include "media_log.h"
#include "encoder.h"

using namespace testing::ext;
using namespace std;

namespace OHOS {
namespace Media {

static std::shared_ptr<PixelMap> CreateTestPixelMap(int32_t width, int32_t height)
{
    InitializationOptions opts;
    opts.size.width = width;
    opts.size.height = height;
    opts.srcPixelFormat = PixelFormat::RGBA_8888;
    opts.pixelFormat = PixelFormat::RGBA_8888;
    opts.useDMA = false;
    return PixelMap::Create(opts);
}

void ThumbnailEncoderTest::SetUpTestCase(void) {}

void ThumbnailEncoderTest::TearDownTestCase(void) {}

void ThumbnailEncoderTest::SetUp() {}

void ThumbnailEncoderTest::TearDown(void) {}

HWTEST_F(ThumbnailEncoderTest, EncodeParamToPackOption_jpeg_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("EncodeParamToPackOption_jpeg_001 start");
    ThumbnailEncoder encoder;
    EncodeParam param = { EncodeFormat::JPEG, ThumbnailQuality::DEFAULT };
    PackOption option;
    bool ret = encoder.EncodeParamToPackOption(param, option);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(option.format, "image/jpeg");
    EXPECT_EQ(option.quality, static_cast<uint8_t>(ThumbnailQuality::DEFAULT));
    EXPECT_EQ(option.desiredDynamicRange, EncodeDynamicRange::SDR);
    MEDIA_INFO_LOG("EncodeParamToPackOption_jpeg_001 end");
}

HWTEST_F(ThumbnailEncoderTest, EncodeParamToPackOption_astc_4_4_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("EncodeParamToPackOption_astc_4_4_001 start");
    ThumbnailEncoder encoder;
    EncodeParam param = { EncodeFormat::ASTC_4_4, ThumbnailQuality::ASTC_LOW_QUALITY };
    PackOption option;
    bool ret = encoder.EncodeParamToPackOption(param, option);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(option.format, "image/astc/4*4");
    EXPECT_EQ(option.quality, static_cast<uint8_t>(ThumbnailQuality::ASTC_LOW_QUALITY));
    EXPECT_EQ(option.desiredDynamicRange, EncodeDynamicRange::SDR);
    EXPECT_EQ(option.astcPackingOption.enableGPUEncode, true);
    MEDIA_INFO_LOG("EncodeParamToPackOption_astc_4_4_001 end");
}

HWTEST_F(ThumbnailEncoderTest, EncodeParamToPackOption_astc_6_6_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("EncodeParamToPackOption_astc_6_6_001 start");
    ThumbnailEncoder encoder;
    EncodeParam param = { EncodeFormat::ASTC_6_6, ThumbnailQuality::ASTC_LOW_QUALITY };
    PackOption option;
    bool ret = encoder.EncodeParamToPackOption(param, option);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(option.format, "image/sdr_astc_6x6");
    EXPECT_EQ(option.quality, static_cast<uint8_t>(ThumbnailQuality::ASTC_LOW_QUALITY));
    EXPECT_EQ(option.desiredDynamicRange, EncodeDynamicRange::SDR);
    EXPECT_EQ(option.astcPackingOption.enableGPUEncode, true);
    MEDIA_INFO_LOG("EncodeParamToPackOption_astc_6_6_001 end");
}

HWTEST_F(ThumbnailEncoderTest, EncodeParamToPackOption_unknown_format_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("EncodeParamToPackOption_unknown_format_001 start");
    ThumbnailEncoder encoder;
    EncodeParam param = { static_cast<EncodeFormat>(999), ThumbnailQuality::DEFAULT };
    PackOption option;
    bool ret = encoder.EncodeParamToPackOption(param, option);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("EncodeParamToPackOption_unknown_format_001 end");
}

HWTEST_F(ThumbnailEncoderTest, Encode_null_source_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Encode_null_source_001 start");
    ThumbnailEncoder encoder;
    std::vector<uint8_t> output;
    EncodeParam param = { EncodeFormat::JPEG, ThumbnailQuality::DEFAULT };
    bool ret = encoder.Encode(nullptr, output, param);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("Encode_null_source_001 end");
}

HWTEST_F(ThumbnailEncoderTest, Encode_jpeg_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Encode_jpeg_success_001 start");
    ThumbnailEncoder encoder;
    auto pixelMap = CreateTestPixelMap(6, 6);
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;
    EncodeParam param = { EncodeFormat::JPEG, ThumbnailQuality::DEFAULT };
    bool ret = encoder.Encode(pixelMap, output, param);
    EXPECT_EQ(ret, true);
    EXPECT_GT(output.size(), 0);
    MEDIA_INFO_LOG("Encode_jpeg_success_001 end");
}

HWTEST_F(ThumbnailEncoderTest, Encode_astc_6_6_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Encode_astc_6_6_success_001 start");
    ThumbnailEncoder encoder;
    auto pixelMap = CreateTestPixelMap(6, 6);
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;
    EncodeParam param = { EncodeFormat::ASTC_6_6, ThumbnailQuality::ASTC_6_6_QUALITY };
    bool ret = encoder.Encode(pixelMap, output, param);
    EXPECT_EQ(ret, true);
    EXPECT_GT(output.size(), 0);
    MEDIA_INFO_LOG("Encode_astc_6_6_success_001 end");
}

HWTEST_F(ThumbnailEncoderTest, Encode_astc_4_4_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("Encode_astc_4_4_success_001 start");
    ThumbnailEncoder encoder;
    auto pixelMap = CreateTestPixelMap(4, 4);
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;
    EncodeParam param = { EncodeFormat::ASTC_4_4, ThumbnailQuality::ASTC_LOW_QUALITY };
    bool ret = encoder.Encode(pixelMap, output, param);
    EXPECT_EQ(ret, true);
    EXPECT_GT(output.size(), 0);
    MEDIA_INFO_LOG("Encode_astc_4_4_success_001 end");
}

} // namespace Media
} // namespace OHOS
