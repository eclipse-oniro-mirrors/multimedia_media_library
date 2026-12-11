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

#include "thumbnail_helper_encoder_test.h"

#include "media_log.h"
#include "thumbnail_helper_encoder.h"

using namespace testing;
using namespace testing::ext;
using namespace std;

namespace OHOS {
namespace Media {

static std::shared_ptr<PixelMap> CreateTestPixelMap()
{
    InitializationOptions opts;
    opts.size.width = 1;
    opts.size.height = 1;
    opts.srcPixelFormat = PixelFormat::RGBA_8888;
    opts.pixelFormat = PixelFormat::RGBA_8888;
    opts.useDMA = false;
    return PixelMap::Create(opts);
}

void ThumbnailHelperEncoderTest::SetUpTestCase(void) {}

void ThumbnailHelperEncoderTest::TearDownTestCase(void) {}

void ThumbnailHelperEncoderTest::SetUp() {}

void ThumbnailHelperEncoderTest::TearDown(void) {}

HWTEST_F(ThumbnailHelperEncoderTest, encode_day_view_thumb_jpg_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_day_view_thumb_jpg_success_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _))
        .WillOnce(Invoke([](const std::shared_ptr<PixelMap>&, std::vector<uint8_t>& out, const EncodeParam& param) {
            EXPECT_EQ(param.format, EncodeFormat::JPEG);
            EXPECT_EQ(param.quality, ThumbnailQuality::DEFAULT);
            EXPECT_EQ(param.desiredDynamicRange, EncodeDynamicRange::SDR);
            out.push_back(0xFF);
            return true;
        }));

    bool ret = helper->EncodeToDayViewThumbJpg(pixelMap, output);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(output.size(), 1);
    MEDIA_INFO_LOG("encode_day_view_thumb_jpg_success_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_day_view_thumb_astc_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_day_view_thumb_astc_success_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _))
        .WillOnce(Invoke([](const std::shared_ptr<PixelMap>&, std::vector<uint8_t>& out, const EncodeParam& param) {
            EXPECT_EQ(param.format, EncodeFormat::ASTC_4_4);
            EXPECT_EQ(param.quality, ThumbnailQuality::ASTC_LOW_QUALITY);
            EXPECT_EQ(param.desiredDynamicRange, EncodeDynamicRange::SDR);
            out.push_back(0xAB);
            return true;
        }));

    bool ret = helper->EncodeToDayViewThumbAstc(pixelMap, output);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(output.size(), 1);
    MEDIA_INFO_LOG("encode_day_view_thumb_astc_success_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_month_view_thumb_astc_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_month_view_thumb_astc_success_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _))
        .WillOnce(Invoke([](const std::shared_ptr<PixelMap>&, std::vector<uint8_t>& out, const EncodeParam& param) {
            EXPECT_EQ(param.format, EncodeFormat::ASTC_4_4);
            EXPECT_EQ(param.quality, ThumbnailQuality::ASTC_LOW_QUALITY);
            EXPECT_EQ(param.desiredDynamicRange, EncodeDynamicRange::SDR);
            out.push_back(0xCD);
            return true;
        }));

    bool ret = helper->EncodeToMonthViewThumbAstc(pixelMap, output);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(output.size(), 1);
    MEDIA_INFO_LOG("encode_month_view_thumb_astc_success_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_year_view_thumb_astc_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_year_view_thumb_astc_success_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _))
        .WillOnce(Invoke([](const std::shared_ptr<PixelMap>&, std::vector<uint8_t>& out, const EncodeParam& param) {
            EXPECT_EQ(param.format, EncodeFormat::ASTC_4_4);
            EXPECT_EQ(param.quality, ThumbnailQuality::ASTC_LOW_QUALITY);
            EXPECT_EQ(param.desiredDynamicRange, EncodeDynamicRange::SDR);
            out.push_back(0xEF);
            return true;
        }));

    bool ret = helper->EncodeToYearViewThumbAstc(pixelMap, output);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(output.size(), 1);
    MEDIA_INFO_LOG("encode_year_view_thumb_astc_success_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_day_view_thumb_jpg_null_source_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_day_view_thumb_jpg_null_source_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).Times(0);

    bool ret = helper->EncodeToDayViewThumbJpg(nullptr, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_day_view_thumb_jpg_null_source_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_day_view_thumb_astc_null_source_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_day_view_thumb_astc_null_source_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).Times(0);

    bool ret = helper->EncodeToDayViewThumbAstc(nullptr, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_day_view_thumb_astc_null_source_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_month_view_thumb_astc_null_source_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_month_view_thumb_astc_null_source_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).Times(0);

    bool ret = helper->EncodeToMonthViewThumbAstc(nullptr, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_month_view_thumb_astc_null_source_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_year_view_thumb_astc_null_source_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_year_view_thumb_astc_null_source_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).Times(0);

    bool ret = helper->EncodeToYearViewThumbAstc(nullptr, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_year_view_thumb_astc_null_source_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_day_view_thumb_jpg_encode_fail_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_day_view_thumb_jpg_encode_fail_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).WillOnce(Return(false));

    bool ret = helper->EncodeToDayViewThumbJpg(pixelMap, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_day_view_thumb_jpg_encode_fail_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_day_view_thumb_astc_encode_fail_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_day_view_thumb_astc_encode_fail_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).WillOnce(Return(false));

    bool ret = helper->EncodeToDayViewThumbAstc(pixelMap, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_day_view_thumb_astc_encode_fail_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_month_view_thumb_astc_encode_fail_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_month_view_thumb_astc_encode_fail_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).WillOnce(Return(false));

    bool ret = helper->EncodeToMonthViewThumbAstc(pixelMap, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_month_view_thumb_astc_encode_fail_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encode_year_view_thumb_astc_encode_fail_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encode_year_view_thumb_astc_encode_fail_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    auto helper = make_shared<ThumbnailHelperEncoder>(mockEncoder);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_CALL(*mockEncoder, Encode(_, _, _)).WillOnce(Return(false));

    bool ret = helper->EncodeToYearViewThumbAstc(pixelMap, output);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("encode_year_view_thumb_astc_encode_fail_001 end");
}

HWTEST_F(ThumbnailHelperEncoderTest, encoder_is_null_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("encoder_is_null_001 start");
    auto helper = make_shared<ThumbnailHelperEncoder>(nullptr);
    auto pixelMap = CreateTestPixelMap();
    ASSERT_NE(pixelMap, nullptr);
    std::vector<uint8_t> output;

    EXPECT_EQ(helper->EncodeToDayViewThumbJpg(pixelMap, output), false);
    EXPECT_EQ(helper->EncodeToDayViewThumbAstc(pixelMap, output), false);
    EXPECT_EQ(helper->EncodeToMonthViewThumbAstc(pixelMap, output), false);
    EXPECT_EQ(helper->EncodeToYearViewThumbAstc(pixelMap, output), false);
    MEDIA_INFO_LOG("encoder_is_null_001 end");
}

} // namespace Media
} // namespace OHOS
