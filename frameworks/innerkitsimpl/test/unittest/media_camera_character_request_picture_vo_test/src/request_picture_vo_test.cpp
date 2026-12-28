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

#include "request_picture_vo_test.h"

#include <memory>

#include "pixel_map.h"
#include "request_picture_vo.h"

using namespace testing;
using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
constexpr int32_t TEST_PIXELMAP_WIDTH = 2;
constexpr int32_t TEST_PIXELMAP_HEIGHT = 3;
constexpr uint32_t TEST_PIXELMAP_BUFFER_LENGTH = 8;
constexpr int32_t TEST_FILE_ID = 12345;

std::shared_ptr<PixelMap> CreateTestPixelMap()
{
    const uint32_t color[TEST_PIXELMAP_BUFFER_LENGTH] = { 0x80, 0x02, 0x04, 0x08, 0x40, 0x02, 0x04, 0x08 };
    InitializationOptions options;
    options.size.width = TEST_PIXELMAP_WIDTH;
    options.size.height = TEST_PIXELMAP_HEIGHT;
    options.srcPixelFormat = PixelFormat::UNKNOWN;
    options.pixelFormat = PixelFormat::UNKNOWN;
    options.alphaType = AlphaType::IMAGE_ALPHA_TYPE_OPAQUE;
    std::unique_ptr<PixelMap> tmpPixelMap = PixelMap::Create(color, TEST_PIXELMAP_BUFFER_LENGTH, options);
    return std::shared_ptr<PixelMap>(std::move(tmpPixelMap));
}

std::shared_ptr<Picture> CreateTestPicture()
{
    std::shared_ptr<PixelMap> pixelMap = CreateTestPixelMap();
    if (pixelMap == nullptr) {
        return nullptr;
    }
    std::unique_ptr<Picture> tmpPicture = Picture::Create(pixelMap);
    return std::shared_ptr<Picture>(std::move(tmpPicture));
}
} // namespace

class RequestPictureVoTest : public testing::Test {};

/*
 * 用例说明：测试 RequestPictureReqBody 正常序列化与反序列化；覆盖正常路径（触发条件：有效 fileId）；
 * 验证业务状态断言：反序列化后 fileId 与原始值一致
 */
HWTEST_F(RequestPictureVoTest, TC001_ReqBody_Marshalling_Unmarshalling_Success, TestSize.Level1)
{
    RequestPictureReqBody original;
    original.fileId = TEST_FILE_ID;

    MessageParcel parcel;
    ASSERT_TRUE(original.Marshalling(parcel));

    parcel.RewindRead(0);
    RequestPictureReqBody restored;
    ASSERT_TRUE(restored.Unmarshalling(parcel));

    EXPECT_EQ(restored.fileId, TEST_FILE_ID);
}

/*
 * 用例说明：测试 RequestPictureReqBody 空 parcel 反序列化；覆盖错误路径（触发条件：无数据可读）；
 * 验证业务状态断言：反序列化失败
 */
HWTEST_F(RequestPictureVoTest, TC002_ReqBody_Unmarshalling_EmptyParcel_Fail, TestSize.Level1)
{
    RequestPictureReqBody vo;
    vo.fileId = TEST_FILE_ID;

    MessageParcel parcel;
    EXPECT_FALSE(vo.Unmarshalling(parcel));
}

/*
 * 用例说明：测试 RequestPictureRespBody 不带图片的序列化与反序列化；覆盖正常路径（触发条件：picture 为空）；
 * 验证业务状态断言：反序列化成功且不产生图片
 */
HWTEST_F(RequestPictureVoTest, TC003_RespBody_Marshalling_Unmarshalling_NoPicture, TestSize.Level1)
{
    RequestPictureRespBody original;
    original.isHighQuality = true;
    original.picture = nullptr;

    MessageParcel parcel;
    ASSERT_TRUE(original.Marshalling(parcel));

    parcel.RewindRead(0);
    RequestPictureRespBody restored;
    restored.isHighQuality = false;
    ASSERT_TRUE(restored.Unmarshalling(parcel));

    EXPECT_TRUE(restored.isHighQuality);
    EXPECT_EQ(restored.picture, nullptr);
}

/*
 * 用例说明：测试 RequestPictureRespBody 携带图片的序列化与反序列化；覆盖正常路径（触发条件：有效 Picture）；
 * 验证业务状态断言：反序列化成功且图片主像素尺寸与原始一致
 */
HWTEST_F(RequestPictureVoTest, TC004_RespBody_Marshalling_Unmarshalling_WithPicture, TestSize.Level1)
{
    std::shared_ptr<Picture> picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);

    RequestPictureRespBody original;
    original.isHighQuality = false;
    original.picture = picture;

    MessageParcel parcel;
    ASSERT_TRUE(original.Marshalling(parcel));

    parcel.RewindRead(0);
    RequestPictureRespBody restored;
    ASSERT_TRUE(restored.Unmarshalling(parcel));

    EXPECT_FALSE(restored.isHighQuality);
    ASSERT_NE(restored.picture, nullptr);
    std::shared_ptr<PixelMap> mainPixel = restored.picture->GetMainPixel();
    ASSERT_NE(mainPixel, nullptr);
    EXPECT_EQ(mainPixel->GetWidth(), TEST_PIXELMAP_WIDTH);
    EXPECT_EQ(mainPixel->GetHeight(), TEST_PIXELMAP_HEIGHT);
}

/*
 * 用例说明：测试 RequestPictureRespBody 空 parcel 反序列化；覆盖错误路径（触发条件：无 isHighQuality 数据）；
 * 验证业务状态断言：反序列化失败
 */
HWTEST_F(RequestPictureVoTest, TC005_RespBody_Unmarshalling_EmptyParcel_Fail, TestSize.Level1)
{
    RequestPictureRespBody vo;

    MessageParcel parcel;
    EXPECT_FALSE(vo.Unmarshalling(parcel));
}

/*
 * 用例说明：测试 RequestPictureRespBody 仅有 isHighQuality 数据的反序列化；
 * 覆盖错误路径（触发条件：缺少 hasPicture 数据）；验证业务状态断言：反序列化失败
 */
HWTEST_F(RequestPictureVoTest, TC006_RespBody_Unmarshalling_MissingHasPicture_Fail, TestSize.Level1)
{
    MessageParcel parcel;
    EXPECT_TRUE(parcel.WriteBool(false));
    parcel.RewindRead(0);

    RequestPictureRespBody vo;
    EXPECT_FALSE(vo.Unmarshalling(parcel));
}

/*
 * 用例说明：测试 RequestPictureRespBody hasPicture 为 true 但图片数据损坏的反序列化；
 * 覆盖错误路径（触发条件：图片反序列化失败）；验证业务状态断言：反序列化失败且不产生图片
 */
HWTEST_F(RequestPictureVoTest, TC007_RespBody_Unmarshalling_InvalidPicture_Fail, TestSize.Level1)
{
    MessageParcel parcel;
    ASSERT_TRUE(parcel.WriteBool(true));
    ASSERT_TRUE(parcel.WriteBool(true));
    parcel.RewindRead(0);

    RequestPictureRespBody vo;
    EXPECT_FALSE(vo.Unmarshalling(parcel));  // L45-48 图片反序列化失败分支返回 false
    EXPECT_TRUE(vo.isHighQuality);           // L36 已回写成功，证明失败精确发生在图片反序列化段
}

/*
 * 用例说明：测试 RequestPictureRespBody 图片序列化失败；覆盖错误路径（触发条件：Picture 主像素为空）；
 * 验证业务状态断言：序列化失败
 */
HWTEST_F(RequestPictureVoTest, TC008_RespBody_Marshalling_InvalidPicture_Fail, TestSize.Level1)
{
    std::shared_ptr<Picture> picture = CreateTestPicture();
    ASSERT_NE(picture, nullptr);
    std::shared_ptr<PixelMap> emptyPixelMap = nullptr;
    picture->SetMainPixel(emptyPixelMap);

    RequestPictureRespBody vo;
    vo.isHighQuality = true;
    vo.picture = picture;

    MessageParcel parcel;
    EXPECT_FALSE(vo.Marshalling(parcel));
}
} // namespace Media
} // namespace OHOS
