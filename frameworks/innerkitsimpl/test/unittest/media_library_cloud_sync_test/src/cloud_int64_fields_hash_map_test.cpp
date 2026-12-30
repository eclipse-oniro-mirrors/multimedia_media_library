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

#define MLOG_TAG "Media_Cloud_Int64Fields_Test"

#include "cloud_int64_fields_hash_map_test.h"

#include <unordered_map>

#include "cloud_file_data_convert.h"
#include "cloud_mdkrecord_photos_vo.h"
#include "mdk_record_photos_data.h"
#include "on_fetch_photos_vo.h"
#include "cloud_media_photo_controller_processor.h"
#include "cloud_media_pull_data_dto.h"
#include "cloud_sync_convert.h"
#include "photos_sync_column_registry.h"
#include "medialibrary_errno.h"

using namespace testing::ext;

namespace OHOS::Media::CloudSync {

void CloudInt64FieldsHashMapTest::SetUpTestCase()
{}
void CloudInt64FieldsHashMapTest::TearDownTestCase()
{}
void CloudInt64FieldsHashMapTest::SetUp()
{}
void CloudInt64FieldsHashMapTest::TearDown()
{}

// livephoto_4d_status 由注册表行（SkipOnMissing）经 PhotosSyncFillFromPoMap 传递，
// 本文件验证注册表通道对该列的 PO→VO 填充语义。

HWTEST_F(CloudInt64FieldsHashMapTest, FillFromPoMap_LivePhoto4dStatus_Normal, TestSize.Level1)
{
    CloudMdkRecordPhotosVo photosVo;
    std::unordered_map<std::string, std::string> poMap;
    poMap[PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS] = "123456789";

    PhotosSyncFillFromPoMap(photosVo, poMap);

    auto it = photosVo.int64fields.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS);
    EXPECT_TRUE(it != photosVo.int64fields.end());
    EXPECT_EQ(it->second, 123456789);
}

HWTEST_F(CloudInt64FieldsHashMapTest, FillFromPoMap_LivePhoto4dStatus_MissingKeySkipped, TestSize.Level1)
{
    CloudMdkRecordPhotosVo photosVo;
    std::unordered_map<std::string, std::string> poMap;

    PhotosSyncFillFromPoMap(photosVo, poMap);

    // SkipOnMissing 行缺列不写通道（保持旧白名单"缺键/缺列不写通道"语义）
    EXPECT_TRUE(photosVo.int64fields.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS) ==
        photosVo.int64fields.end());
}

HWTEST_F(CloudInt64FieldsHashMapTest, FillFromPoMap_NonRegistryFieldNotLeaked, TestSize.Level1)
{
    CloudMdkRecordPhotosVo photosVo;
    std::unordered_map<std::string, std::string> poMap;
    poMap["test_field1"] = "123456789";
    poMap["test_field2"] = "987654321";

    PhotosSyncFillFromPoMap(photosVo, poMap);

    // 非注册表列不进通道（原 GetInt64FieldsHashMap 白名单过滤语义由注册表行枚举承担）
    EXPECT_TRUE(photosVo.int64fields.find("test_field1") == photosVo.int64fields.end());
    EXPECT_TRUE(photosVo.int64fields.find("test_field2") == photosVo.int64fields.end());
}

}  // namespace OHOS::Media::CloudSync
