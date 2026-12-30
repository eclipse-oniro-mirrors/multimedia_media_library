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

#include "on_fetch_photos_vo.h"

#include <gtest/gtest.h>
#include <message_parcel.h>

#include "media_column.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS::Media::CloudSync;

namespace OHOS::Media::CloudSync {

class OnFetchPhotosVoTest : public testing::Test {};

HWTEST_F(OnFetchPhotosVoTest, TC001_Marshalling_Unmarshalling_Success, TestSize.Level1)
{
    // 用例说明：测试OnFetchPhotosVo序列化/反序列化成功路径；覆盖所有字段正常读写（触发条件：所有字段有效）；验证业务状态断言：反序列化后关键字段值与原值一致

    OnFetchPhotosVo original;
    original.cloudId = "cloud_id_123";
    original.fileName = "photo.jpg";
    original.fileSourcePath = "/source/photo.jpg";
    original.mimeType = "image/jpeg";
    original.editDataCamera = "edit";
    original.dateYear = "2024";
    original.dateMonth = "01";
    original.dateDay = "01";
    original.localPath = "/local/photo.jpg";
    original.latitude = 39.9;
    original.longitude = 116.4;
    original.description = "test photo";
    original.source = "camera";
    original.fileId = 123;
    original.fileType = 1;
    original.duration = 0;
    original.fixVersion = 1;
    original.version = 1;
    original.size = 1024000;
    original.lcdSize = 51200;
    original.thmSize = 25600;
    original.createTime = 1704067200;
    original.dualEditTime = 0;
    original.recycledTime = 0;
    original.exifRotate = 0;
    original.isDelete = false;
    original.hasAttributes = true;
    original.hasproperties = true;
    original.isFavorite = true;
    original.isRecycle = false;
    original.sourceAlbumIds.push_back("album_1");
    original.sourceAlbumIds.push_back("album_2");
    original.stringfields[PhotoColumn::MEDIA_TITLE] = "Test Photo";
    original.stringfields[PhotoColumn::MEDIA_RELATIVE_PATH] = "DCIM/Camera";
    original.stringfields[PhotoColumn::PHOTO_FRONT_CAMERA] = "front";
    original.stringfields[PhotoColumn::PHOTO_SHOOTING_MODE] = "normal";
    original.stringfields[PhotoColumn::PHOTO_SHOOTING_MODE_TAG] = "tag_1";
    original.stringfields[PhotoColumn::PHOTO_BURST_KEY] = "burst_001";
    original.stringfields[MediaColumn::MEDIA_VIRTUAL_PATH] = "storage:/DCIM/Camera";
    original.stringfields[PhotoColumn::UNIQUE_ID] = "unique_id_123";
    original.stringfields[MediaColumn::MEDIA_PACKAGE_NAME] = "com.test.photos";
    original.stringfields[PhotoColumn::PHOTO_DETAIL_TIME] = "2024-01-01 12:00:00";
    original.stringfields["first_update_time"] = "2024-01-01";
    original.int64fields[PhotoColumn::PHOTO_HEIGHT] = 1080;
    original.int64fields[PhotoColumn::PHOTO_WIDTH] = 1920;
    original.int64fields[PhotoColumn::MUSIC_MASTER_MODE] = 1;
    original.int64fields[PhotoColumn::PHOTO_HIDDEN_TIME] = 1704067200;
    original.int64fields[PhotoColumn::PHOTO_EDIT_TIME] = 1704067201;
    original.int64fields[PhotoColumn::PHOTO_IS_RECTIFICATION_COVER] = 1;
    original.int64fields[PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE] = 2;
    original.int64fields[PhotoColumn::PHOTO_HDR_MODE] = 1;
    original.int64fields[PhotoColumn::SUPPORTED_WATERMARK_TYPE] = 3;
    original.int64fields[PhotoColumn::IS_STYLE_PHOTO] = 1;
    original.int64fields[PhotoColumn::PHOTO_STRONG_ASSOCIATION] = 1;
    original.int64fields[PhotoColumn::SUPPORTED_DEFERRED_EFFECTS] = 4;
    original.int64fields[PhotoColumn::PHOTO_EDIT_DATA_EXIST] = 1;
    original.int64fields[PhotoColumn::PHOTO_RISK_STATUS] = 2;
    original.int64fields[PhotoColumn::PHOTO_ORIENTATION] = 90;
    original.int64fields[MediaColumn::MEDIA_DATE_MODIFIED] = 1704067200000;
    original.int64fields[PhotoColumn::MEDIA_TYPE] = 1;
    original.int64fields[PhotoColumn::MEDIA_HIDDEN] = 1;
    original.int64fields[PhotoColumn::PHOTO_SUBTYPE] = 1;
    original.int64fields[PhotoColumn::PHOTO_ORIGINAL_SUBTYPE] = 1;
    original.int64fields[PhotoColumn::MOVING_PHOTO_EFFECT_MODE] = 1;
    original.int64fields[PhotoColumn::PHOTO_COVER_POSITION] = 1;
    original.int64fields[PhotoColumn::PHOTO_META_DATE_MODIFIED] = 1704067200;

    OHOS::MessageParcel parcel;
    bool ret = original.Marshalling(parcel);
    ASSERT_TRUE(ret);

    parcel.RewindRead(0);
    OnFetchPhotosVo restored;
    ret = restored.Unmarshalling(parcel);
    ASSERT_TRUE(ret);

    // 结构化 round-trip 校验：先锁键数，再对每个键 find 后取值比较。
    // 任一序列化丢键/多键都会导致 size 或 find 断言失败，
    // 从结构上杜绝 operator[] 缺键插默认值导致的恒真断言。
    ASSERT_EQ(restored.int64fields.size(), original.int64fields.size());
    for (const auto &entry : original.int64fields) {
        auto it = restored.int64fields.find(entry.first);
        ASSERT_NE(it, restored.int64fields.end()) << "int64fields key lost in round-trip: " << entry.first;
        EXPECT_EQ(it->second, entry.second) << "int64fields value mismatch: " << entry.first;
    }
    ASSERT_EQ(restored.stringfields.size(), original.stringfields.size());
    for (const auto &entry : original.stringfields) {
        auto it = restored.stringfields.find(entry.first);
        ASSERT_NE(it, restored.stringfields.end()) << "stringfields key lost in round-trip: " << entry.first;
        EXPECT_EQ(it->second, entry.second) << "stringfields value mismatch: " << entry.first;
    }

    EXPECT_EQ(restored.cloudId, original.cloudId);
    EXPECT_EQ(restored.fileName, original.fileName);
    EXPECT_EQ(restored.fileId, original.fileId);
    EXPECT_EQ(restored.size, original.size);
    // 注册表通道字段 round-trip
    EXPECT_EQ(restored.stringfields[PhotoColumn::MEDIA_TITLE], "Test Photo");
    EXPECT_EQ(restored.stringfields[PhotoColumn::PHOTO_BURST_KEY], "burst_001");
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_HEIGHT], 1080);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_WIDTH], 1920);
    EXPECT_EQ(restored.int64fields[PhotoColumn::MUSIC_MASTER_MODE], 1);
    EXPECT_EQ(restored.stringfields[MediaColumn::MEDIA_VIRTUAL_PATH], "storage:/DCIM/Camera");
    EXPECT_EQ(restored.stringfields[PhotoColumn::UNIQUE_ID], "unique_id_123");
    EXPECT_EQ(restored.stringfields[MediaColumn::MEDIA_PACKAGE_NAME], "com.test.photos");
    EXPECT_EQ(restored.stringfields[PhotoColumn::PHOTO_DETAIL_TIME], "2024-01-01 12:00:00");
    EXPECT_EQ(restored.stringfields["first_update_time"], "2024-01-01");
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_HIDDEN_TIME], 1704067200);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_EDIT_TIME], 1704067201);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_IS_RECTIFICATION_COVER], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE], 2);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_HDR_MODE], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::SUPPORTED_WATERMARK_TYPE], 3);
    EXPECT_EQ(restored.int64fields[PhotoColumn::IS_STYLE_PHOTO], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_STRONG_ASSOCIATION], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::SUPPORTED_DEFERRED_EFFECTS], 4);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_EDIT_DATA_EXIST], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_RISK_STATUS], 2);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_ORIENTATION], 90);
    EXPECT_EQ(restored.int64fields[MediaColumn::MEDIA_DATE_MODIFIED], 1704067200000);
    EXPECT_EQ(restored.int64fields[PhotoColumn::MEDIA_TYPE], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::MEDIA_HIDDEN], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_SUBTYPE], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_ORIGINAL_SUBTYPE], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::MOVING_PHOTO_EFFECT_MODE], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_COVER_POSITION], 1);
    EXPECT_EQ(restored.int64fields[PhotoColumn::PHOTO_META_DATE_MODIFIED], 1704067200);
}

HWTEST_F(OnFetchPhotosVoTest, TC004_Marshalling_NonShared_NoShareDetail, TestSize.Level1)
{
    // 用例说明：测试非共享照片的序列化/反序列化；覆盖 hasShareDetail gating（触发条件：sharePhotoDetailOp 未初始化）；
    // 验证业务状态断言：锁定"op 仅在 isShared==1 时初始化"不变量——非共享照片 marshalling 后 hasShareDetail=false，
    // 反序列化后 sharePhotoDetailOp 保持空（hasShareDetail gating 回归防线）

    OnFetchPhotosVo original;
    original.cloudId = "cloud_id_456";
    ASSERT_FALSE(original.sharePhotoDetailOp.has_value());

    OHOS::MessageParcel parcel;
    bool ret = original.Marshalling(parcel);
    ASSERT_TRUE(ret);

    parcel.RewindRead(0);
    OnFetchPhotosVo restored;
    ret = restored.Unmarshalling(parcel);
    ASSERT_TRUE(ret);
    EXPECT_FALSE(restored.sharePhotoDetailOp.has_value());
}

HWTEST_F(OnFetchPhotosVoTest, TC002_Unmarshalling_ReadStringCloudId_Fail, TestSize.Level1)
{
    // 用例说明：测试OnFetchPhotosVo反序列化失败路径；覆盖cloudId字段读取失败（触发条件：MessageParcel.ReadString失败）；验证业务状态断言：反序列化返回false

    OHOS::MessageParcel parcel;
    bool ret = parcel.WriteString("cloud_id_123");
    ASSERT_TRUE(ret);

    parcel.RewindRead(0);
    OnFetchPhotosVo vo;
    ret = vo.Unmarshalling(parcel);
    EXPECT_FALSE(ret);
}

HWTEST_F(OnFetchPhotosVoTest, TC003_Unmarshalling_ReadInt32FileId_Fail, TestSize.Level1)
{
    // 用例说明：测试OnFetchPhotosVo反序列化失败路径；覆盖fileId字段读取失败（触发条件：MessageParcel.ReadInt32失败）；验证业务状态断言：反序列化返回false

    OHOS::MessageParcel parcel;
    parcel.WriteString("cloud_id_123");
    parcel.WriteString("photo.jpg");
    parcel.WriteString("/source/photo.jpg");
    parcel.WriteString("image/jpeg");
    parcel.WriteString("edit");
    parcel.WriteString("2024");
    parcel.WriteString("01");
    parcel.WriteString("01");
    parcel.WriteString("/local/photo.jpg");
    parcel.WriteDouble(39.9);
    parcel.WriteDouble(116.4);
    parcel.WriteString("test photo");
    parcel.WriteString("camera");

    parcel.RewindRead(0);
    OnFetchPhotosVo vo;
    bool ret = vo.Unmarshalling(parcel);
    EXPECT_FALSE(ret);
}

}  // namespace OHOS::Media::CloudSync
