/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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

#define MLOG_TAG "MediaCloudSync"

#include "cloud_file_data_convert_test.h"
#include "cloud_file_data_convert.h"
#include "media_log.h"
#include "photos_sync_column_registry.h"
#include "media_column.h"

using namespace testing::ext;

namespace OHOS::Media::CloudSync {
void CloudFileDataConvertTest::SetUpTestCase(void)
{
    MEDIA_INFO_LOG("SetUpTestCase");
}

void CloudFileDataConvertTest::TearDownTestCase(void)
{
    MEDIA_INFO_LOG("TearDownTestCase");
}

// SetUp:Execute before each test case
void CloudFileDataConvertTest::SetUp()
{
    MEDIA_INFO_LOG("SetUp");
}

void CloudFileDataConvertTest::TearDown(void)
{
    MEDIA_INFO_LOG("TearDown");
}

HWTEST_F(CloudFileDataConvertTest, GetFileSize_Report, TestSize.Level0)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    std::string path = "";
    std::string thumbSuffix = "";
    int64_t fileSize;
    const int32_t ERR = 12002;

    EXPECT_EQ(convertor.GetFileSize(path, thumbSuffix, fileSize), ERR);
}

HWTEST_F(CloudFileDataConvertTest, HandleRotation_01, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData data;
    int32_t rotation = 0;
    data.SetRotate(ORIENTATION_NORMAL);
    convertor.HandleRotation(rotation, data);
    EXPECT_EQ(rotation, ROTATE_ANGLE_0);
}

HWTEST_F(CloudFileDataConvertTest, HandleRotation_02, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData data;
    int32_t rotation = 0;
    data.SetRotate(ORIENTATION_ROTATE_90);
    convertor.HandleRotation(rotation, data);
    EXPECT_EQ(rotation, ROTATE_ANGLE_90);
}

HWTEST_F(CloudFileDataConvertTest, HandlePropertyExifRotate_01, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData data;
    OnFetchPhotosVo onFetchPhotoVo;
    onFetchPhotoVo.exifRotate = 0;
    data.SetPropertyExifRotate(1);
    convertor.HandlePropertyExifRotate(data, onFetchPhotoVo);
    EXPECT_EQ(onFetchPhotoVo.exifRotate, 1);
}

HWTEST_F(CloudFileDataConvertTest, HandlePropertyExifRotate_02, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData data;
    OnFetchPhotosVo onFetchPhotoVo;
    onFetchPhotoVo.exifRotate = 0;
    convertor.HandlePropertyExifRotate(data, onFetchPhotoVo);
    EXPECT_EQ(onFetchPhotoVo.exifRotate, 0);
}

// 注册表启动期自检：dbColumn/mdkKey 非空、无重复、downlinkDefault 类型匹配
HWTEST_F(CloudFileDataConvertTest, PhotosSyncColumnRegistry_Validate, TestSize.Level0)
{
    EXPECT_TRUE(PhotosSyncValidateRegistry());
    EXPECT_EQ(GetPhotoSyncColumnRegistry().size(), static_cast<size_t>(51));
}

// 上行 round-trip：VO 通道 -> MDK attributes/properties 子 map（表驱动，遍历注册表全列，
// 新增行自动纳入回归）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Uplink_RoundTrip, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    CloudMdkRecordPhotosVo uploadRecord;
    // 每行注入一个非默认值：STRING -> "<dbColumn>_v"，LONG -> 递增非零值。
    // 本段为 VO->MDK 平铺（无钩子，值原样落 mdkKey）；上行钩子（角度->EXIF、毫秒->秒）
    // 在 PO->VO 段（PhotosSyncFillFromPoMap）执行，见 Uplink_RenameAndMapping 用例
    int64_t longSeed = 1;
    for (const auto &entry : GetPhotoSyncColumnRegistry()) {
        if (entry.type == DataType::STRING) {
            uploadRecord.stringfields[entry.dbColumn] = entry.dbColumn + "_v";
        } else {
            uploadRecord.int64fields[entry.dbColumn] = longSeed++;
        }
    }

    std::map<std::string, MDKRecordField> attributes;
    std::map<std::string, MDKRecordField> properties;
    convertor.HandleSyncColumnRegistryAttributes(attributes, uploadRecord);
    convertor.HandleSyncColumnRegistryProperties(properties, uploadRecord);

    // 逐行断言：通道值经注册表写入正确的 (container, mdkKey)
    for (const auto &entry : GetPhotoSyncColumnRegistry()) {
        const auto &target = entry.container == PhotosSyncContainer::ATTRIBUTES ? attributes : properties;
        auto it = target.find(entry.mdkKey);
        ASSERT_NE(it, target.end()) << "missing mdkKey: " << entry.mdkKey;
        if (entry.type == DataType::STRING) {
            EXPECT_EQ(static_cast<std::string>(it->second), entry.dbColumn + "_v") << entry.mdkKey;
        } else {
            EXPECT_GT(static_cast<int64_t>(it->second), 0) << entry.mdkKey;
        }
    }
    EXPECT_EQ(attributes.size() + properties.size(), GetPhotoSyncColumnRegistry().size());
}

// 上行 SkipOnZero：PO 快照中 height/width 为 0 视为无效分辨率，不写通道（原 HandleWidthAndHeight 语义）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Uplink_SkipOnZero, TestSize.Level1)
{
    std::unordered_map<std::string, std::string> poMap;
    poMap[PhotoColumn::MEDIA_TITLE] = "Test Photo";
    poMap[PhotoColumn::PHOTO_HEIGHT] = "0";
    poMap[PhotoColumn::PHOTO_WIDTH] = "0";
    poMap[PhotoColumn::MUSIC_MASTER_MODE] = "2";

    CloudMdkRecordPhotosVo uploadRecord;
    PhotosSyncFillFromPoMap(uploadRecord, poMap);

    EXPECT_EQ(uploadRecord.stringfields[PhotoColumn::MEDIA_TITLE], "Test Photo");
    EXPECT_EQ(uploadRecord.int64fields[PhotoColumn::MUSIC_MASTER_MODE], 2);
    EXPECT_EQ(uploadRecord.int64fields.find(PhotoColumn::PHOTO_HEIGHT), uploadRecord.int64fields.end());
    EXPECT_EQ(uploadRecord.int64fields.find(PhotoColumn::PHOTO_WIDTH), uploadRecord.int64fields.end());
}

// 上行 PO 缺列默认：DefaultConvert 兜底（STRING->空串、LONG->0）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Uplink_DefaultConvert, TestSize.Level1)
{
    std::unordered_map<std::string, std::string> poMap;

    CloudMdkRecordPhotosVo uploadRecord;
    PhotosSyncFillFromPoMap(uploadRecord, poMap);

    EXPECT_EQ(uploadRecord.stringfields[PhotoColumn::MEDIA_TITLE], "");
    EXPECT_EQ(uploadRecord.int64fields[PhotoColumn::MUSIC_MASTER_MODE], 0);
    // height/width 上行钩子为 SkipOnZero：缺列同样跳过不写通道
    EXPECT_EQ(uploadRecord.int64fields.find(PhotoColumn::PHOTO_HEIGHT), uploadRecord.int64fields.end());
}

// 下行 round-trip：MDK attributes/properties 子 map -> VO 通道（表驱动，遍历注册表全列）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Downlink_RoundTrip, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData data;
    // 每行经 typed setter 注入一个非默认值，再逐行断言回读结果
    data.SetTitle("title_v").SetRelativePath("relative_path_v").SetBurstKey("burst_key_v");
    data.SetShootingMode("shooting_mode_v").SetShootingModeTag("shooting_mode_tag_v");
    data.SetFrontCamera("front_camera_v");
    data.SetMusicMasterMode(2);
    data.SetHeight(1080).SetWidth(1920);
    // 默认行：virtual_path/unique_id/package_name/detail_time/first_update_time
    data.SetVirtualPath("virtual_path_v").SetUniqueId("unique_id_v");
    data.SetPackageName("package_name_v");
    data.SetDetailTime("detail_time_v").SetFirstUpdateTime("first_update_time_v");
    // 默认行：attributes int64 纯透传列（值非零以触发 LONG 行 >0 断言）
    data.SetHiddenTime(101).SetEditTime(102).SetIsRectificationCover(1);
    data.SetDynamicRangeType(2).SetHdrMode(1).SetSupportedWatermarkType(3);
    data.SetIsStylePhoto(1).SetStrongAssociation(1).SetSupportedDeferredEffects(4);
    data.SetEditDataExist(1).SetPhotoRiskStatus(2);
    // 钩子行：burst_cover_level/video_mode/deferred_effect_status/compression_quality（INT，
    // 值为正以触发 INT 行 >0 断言）+ xt_style_template_name（STRING，值须为 mdkKey+"_v"）
    data.SetBurstCoverLevel(2).SetVideoMode(3);
    data.SetDeferredEffectsStatus(4).SetCompressionQuality(5);
    data.SetXtStyleTemplateName("xt_style_template_name_v");
    // 改名/值映射行：rotate（INT，EXIF 值经下行钩子转角度后 >0）、editedTime_ms（LONG，毫秒值 >0）；
    // sourceFileName/fileCreateTime/date_added 为单向上行行（下行 SkipAlways），本用例不注入
    data.SetRotate(ORIENTATION_ROTATE_90);
    data.SetEditedTimeMs(2000);
    // 默认行：media_type/hidden/meta_date_modified/subtype/original_subtype/cover_position/
    // moving_photo_effect_mode/is_shared（值为正以触发 LONG 行 >0 断言）
    data.SetMediaType(1).SetHidden(1).SetPhotoMetaDateModified(2000);
    data.SetSubType(1).SetOriginalSubType(1).SetCoverPosition(1);
    data.SetMovingPhotoEffectMode(1).SetPhotoIsShared(1);

    OnFetchPhotosVo onFetchPhotoVo;
    convertor.ConvertSyncColumnRegistryFields(data, onFetchPhotoVo);

    // STRING 行：值透传到 stringfields；LONG 行：值透传到 int64fields
    for (const auto &entry : GetPhotoSyncColumnRegistry()) {
        if (entry.downlink == PhotosSyncSkipOnMissing || entry.downlink == PhotosSyncSkipAlways) {
            continue; // 跳过行的有值路径见 Downlink_SkipRowsWithValue 用例
                      // （SkipOnMissing 有值透传；SkipAlways 有值也不写通道），缺键场景见 MissingKey 用例
        }
        if (entry.type == DataType::STRING) {
            auto it = onFetchPhotoVo.stringfields.find(entry.dbColumn);
            ASSERT_NE(it, onFetchPhotoVo.stringfields.end()) << entry.dbColumn;
            EXPECT_EQ(it->second, entry.mdkKey + "_v") << entry.dbColumn;
        } else {
            auto it = onFetchPhotoVo.int64fields.find(entry.dbColumn);
            ASSERT_NE(it, onFetchPhotoVo.int64fields.end()) << entry.dbColumn;
            EXPECT_GT(it->second, 0) << entry.dbColumn;
        }
    }
}

// 下行 height/width 的 -1 哨兵（原 CompensatePropHeight/Width 的 height != -1 跳过语义，
// 收口于注册表下行钩子 PhotosSyncSkipDownlinkOnNegOne）：
// 云端显式下发 -1 视为未下发不写通道；正常值透传写通道；缺键赋 0（见 MissingKey 用例）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Downlink_HeightWidthNegOne, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData negOneData;
    negOneData.SetHeight(-1).SetWidth(-1);
    OnFetchPhotosVo negOneVo;
    convertor.ConvertSyncColumnRegistryFields(negOneData, negOneVo);
    EXPECT_EQ(negOneVo.int64fields.find(PhotoColumn::PHOTO_HEIGHT), negOneVo.int64fields.end());
    EXPECT_EQ(negOneVo.int64fields.find(PhotoColumn::PHOTO_WIDTH), negOneVo.int64fields.end());

    // 正常值透传写通道
    MDKRecordPhotosData normalData;
    normalData.SetHeight(1080).SetWidth(1920);
    OnFetchPhotosVo normalVo;
    convertor.ConvertSyncColumnRegistryFields(normalData, normalVo);
    EXPECT_EQ(normalVo.int64fields[PhotoColumn::PHOTO_HEIGHT], 1080);
    EXPECT_EQ(normalVo.int64fields[PhotoColumn::PHOTO_WIDTH], 1920);
}

// 下行缺键语义：默认行赋初值（STRING->空串、LONG->0）；SkipOnMissing 行（music_master_mode）不写通道
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Downlink_MissingKey, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData data;

    OnFetchPhotosVo onFetchPhotoVo;
    convertor.ConvertSyncColumnRegistryFields(data, onFetchPhotoVo);

    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::MEDIA_TITLE], "");
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_HEIGHT], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields.find(PhotoColumn::MUSIC_MASTER_MODE),
        onFetchPhotoVo.int64fields.end());
    // SkipOnMissing 行（xt_style_template_number）：缺键不写通道（原 Handle* 缺键即返回语义）
    EXPECT_EQ(onFetchPhotoVo.int64fields.find(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER),
        onFetchPhotoVo.int64fields.end());
    // 默认行：缺键赋空串
    EXPECT_EQ(onFetchPhotoVo.stringfields[MediaColumn::MEDIA_VIRTUAL_PATH], "");
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::UNIQUE_ID], "");
    EXPECT_EQ(onFetchPhotoVo.stringfields[MediaColumn::MEDIA_PACKAGE_NAME], "");
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::PHOTO_DETAIL_TIME], "");
    EXPECT_EQ(onFetchPhotoVo.stringfields["first_update_time"], "");
    // SkipOnMissing 行：缺键不写通道
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR),
        onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(PhotoColumn::LCD_ASPECT_RATIO),
        onFetchPhotoVo.stringfields.end());
    // 默认行：缺键赋 0（与原 value_or(0) 链一致；落库哨兵守卫留在 Compensate*）
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_HIDDEN_TIME], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_EDIT_TIME], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_IS_RECTIFICATION_COVER], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_HDR_MODE], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::SUPPORTED_WATERMARK_TYPE], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::IS_STYLE_PHOTO], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_STRONG_ASSOCIATION], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::SUPPORTED_DEFERRED_EFFECTS], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_EDIT_DATA_EXIST], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_RISK_STATUS], 0);
    // 钩子行：缺键按字段原始初值（原 MDK getter value_or 语义），非通用 0/空串
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_BURST_COVER_LEVEL], 1);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_VIDEO_MODE], -1);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::DEFERRED_EFFECT_STATUS], -1);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::COMPRESSION_QUALITY], -1);
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME], "-1");
    // 值映射行：orientation 缺键归角度 0（原 HandleRotation value_or 语义）；
    // date_modified 缺键赋 0（原 GetEditedTimeMs().value_or(0) 语义）
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_ORIENTATION], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[MediaColumn::MEDIA_DATE_MODIFIED], 0);
    // 默认行：media_type 缺键初值 -1（原 GetMediaType().value_or(-1) 语义），
    // 其余 7 列缺键初值 0（原 value_or(0) 语义）
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::MEDIA_TYPE], -1);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::MEDIA_HIDDEN], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_META_DATE_MODIFIED], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_SUBTYPE], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_ORIGINAL_SUBTYPE], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_COVER_POSITION], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::MOVING_PHOTO_EFFECT_MODE], 0);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_IS_SHARED], 0);
    // 单向上行行（下行 SkipAlways）：缺键不写通道
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(MediaColumn::MEDIA_NAME), onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(MediaColumn::MEDIA_DATE_TAKEN), onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.int64fields.find(MediaColumn::MEDIA_DATE_ADDED), onFetchPhotoVo.int64fields.end());
    EXPECT_EQ(onFetchPhotoVo.int64fields.find(PhotoColumn::PHOTO_OWNER_ALBUM_ID),
        onFetchPhotoVo.int64fields.end());
    // SkipOnMissing 行：缺键不写通道（保持旧白名单语义）
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(PhotoColumn::PHOTO_DATE_ADDED_YEAR),
        onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(PhotoColumn::PHOTO_DATE_ADDED_MONTH),
        onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(PhotoColumn::PHOTO_DATE_ADDED_DAY),
        onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.int64fields.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS),
        onFetchPhotoVo.int64fields.end());
}

// 上行缺列初值钩子：PO 快照缺列时按原 value_or 语义赋初值（非通用 0/空串）；
// 有值时透传（原 record.<field>.value_or(<initial>) 语义）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Uplink_InitialValueHook, TestSize.Level1)
{
    std::unordered_map<std::string, std::string> poMap;
    poMap[PhotoColumn::PHOTO_BURST_COVER_LEVEL] = "2";
    poMap[PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME] = "style_v";

    CloudMdkRecordPhotosVo uploadRecord;
    PhotosSyncFillFromPoMap(uploadRecord, poMap);

    // 有值透传
    EXPECT_EQ(uploadRecord.int64fields[PhotoColumn::PHOTO_BURST_COVER_LEVEL], 2);
    EXPECT_EQ(uploadRecord.stringfields[PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME], "style_v");
    // 缺列赋字段原始初值
    EXPECT_EQ(uploadRecord.int64fields[PhotoColumn::PHOTO_VIDEO_MODE], -1);
    EXPECT_EQ(uploadRecord.int64fields[PhotoColumn::DEFERRED_EFFECT_STATUS], -1);
    EXPECT_EQ(uploadRecord.int64fields[PhotoColumn::COMPRESSION_QUALITY], -1);
    // xt_style_template_number 缺列初值 -2（原 record.xtStyleTemplateNumber.value_or(-2) 语义）
    EXPECT_EQ(uploadRecord.int64fields[PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER], -2);
    // date_taken（fileCreateTime 行）缺列初值 "0"（原 to_string(dateTaken.value_or(0)) 语义）
    EXPECT_EQ(uploadRecord.stringfields[MediaColumn::MEDIA_DATE_TAKEN], "0");
}

// 下行跳过行的有值路径：SkipOnMissing 行（music_master_mode/livephoto_4d_latest_pair/
// lcd_aspect_ratio/date_added_year-month-day/livephoto_4d_status）有值时正常透传写通道；
// SkipAlways 行（sourceFileName/fileCreateTime/date_added/owner_album_id，单向上行）下行有值也不写通道。
// 无 typed setter 的键经 MDKRecord attributes/properties 子 map 注入（UnMarshalling 通道）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Downlink_SkipRowsWithValue, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    std::map<std::string, MDKRecordField> attributes;
    attributes[PhotoColumn::MUSIC_MASTER_MODE] = MDKRecordField(static_cast<int64_t>(2));
    attributes[PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER] = MDKRecordField(static_cast<int64_t>(7));
    attributes[PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR] = MDKRecordField("pair_v");
    attributes[PhotoColumn::LCD_ASPECT_RATIO] = MDKRecordField("lcd_v");
    attributes[PhotoColumn::PHOTO_DATE_ADDED_YEAR] = MDKRecordField("2024");
    attributes[PhotoColumn::PHOTO_DATE_ADDED_MONTH] = MDKRecordField("1");
    attributes[PhotoColumn::PHOTO_DATE_ADDED_DAY] = MDKRecordField("2");
    attributes[PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS] = MDKRecordField(static_cast<int64_t>(5));
    attributes[MediaColumn::MEDIA_DATE_ADDED] = MDKRecordField(static_cast<int64_t>(1704067200));
    attributes[PhotoColumn::PHOTO_OWNER_ALBUM_ID] = MDKRecordField(static_cast<int64_t>(5));
    std::map<std::string, MDKRecordField> properties;
    properties["sourceFileName"] = MDKRecordField("name_v");
    properties["fileCreateTime"] = MDKRecordField("1704067200000");
    std::map<std::string, MDKRecordField> recordData;
    recordData[FILE_ATTRIBUTES] = MDKRecordField(attributes);
    recordData[FILE_PROPERTIES] = MDKRecordField(properties);
    MDKRecord record;
    record.SetRecordData(recordData);
    MDKRecordPhotosData data(record);

    OnFetchPhotosVo onFetchPhotoVo;
    convertor.ConvertSyncColumnRegistryFields(data, onFetchPhotoVo);

    // SkipOnMissing 行：有值时正常透传写通道
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::MUSIC_MASTER_MODE], 2);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER], 7);
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR], "pair_v");
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::LCD_ASPECT_RATIO], "lcd_v");
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::PHOTO_DATE_ADDED_YEAR], "2024");
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::PHOTO_DATE_ADDED_MONTH], "1");
    EXPECT_EQ(onFetchPhotoVo.stringfields[PhotoColumn::PHOTO_DATE_ADDED_DAY], "2");
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS], 5);
    // SkipAlways 行：单向上行行，下行有值也不写通道
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(MediaColumn::MEDIA_NAME), onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.stringfields.find(MediaColumn::MEDIA_DATE_TAKEN), onFetchPhotoVo.stringfields.end());
    EXPECT_EQ(onFetchPhotoVo.int64fields.find(MediaColumn::MEDIA_DATE_ADDED), onFetchPhotoVo.int64fields.end());
    EXPECT_EQ(onFetchPhotoVo.int64fields.find(PhotoColumn::PHOTO_OWNER_ALBUM_ID),
        onFetchPhotoVo.int64fields.end());
}

// 改名/值映射专项：上行全链（PO->VO 钩子转换 + VO->MDK 平铺改名）——
// displayName->sourceFileName、dateTaken->fileCreateTime（改名）；
// orientation->rotate（角度->EXIF）、dateAdded（毫秒->秒）值映射在 PO->VO 段钩子执行；
// dateModified->editedTime_ms（改名，毫秒原样）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Uplink_RenameAndMapping, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    std::unordered_map<std::string, std::string> poMap;
    poMap[MediaColumn::MEDIA_NAME] = "photo_v";
    poMap[MediaColumn::MEDIA_DATE_TAKEN] = "1704067200000";
    poMap[PhotoColumn::PHOTO_ORIENTATION] = "90";
    poMap[MediaColumn::MEDIA_DATE_ADDED] = "1704067200123";
    poMap[MediaColumn::MEDIA_DATE_MODIFIED] = "1704067200999";

    CloudMdkRecordPhotosVo uploadRecord;
    PhotosSyncFillFromPoMap(uploadRecord, poMap);

    std::map<std::string, MDKRecordField> attributes;
    std::map<std::string, MDKRecordField> properties;
    convertor.HandleSyncColumnRegistryAttributes(attributes, uploadRecord);
    convertor.HandleSyncColumnRegistryProperties(properties, uploadRecord);

    // displayName -> properties.sourceFileName（改名）
    EXPECT_EQ(static_cast<std::string>(properties["sourceFileName"]), "photo_v");
    // dateTaken -> properties.fileCreateTime（改名，毫秒值字符串原样透传）
    EXPECT_EQ(static_cast<std::string>(properties["fileCreateTime"]), "1704067200000");
    // orientation -> properties.rotate（PO->VO 钩子：角度 90 -> EXIF 6）
    EXPECT_EQ(static_cast<int32_t>(properties["rotate"]), ORIENTATION_ROTATE_90);
    // dateAdded -> attributes.date_added（PO->VO 钩子：毫秒 -> 秒，截断取整）
    EXPECT_EQ(static_cast<int64_t>(attributes[MediaColumn::MEDIA_DATE_ADDED]), 1704067200);
    // dateModified -> attributes.editedTime_ms（改名，毫秒原样）
    EXPECT_EQ(static_cast<int64_t>(attributes["editedTime_ms"]), 1704067200999);
}

// 上行 orientation->rotate 非法角度归 ORIENTATION_NORMAL（原 HandleRotate default 语义）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Uplink_OrientationInvalid, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    std::unordered_map<std::string, std::string> poMap;
    poMap[PhotoColumn::PHOTO_ORIENTATION] = "45"; // 非法角度

    CloudMdkRecordPhotosVo uploadRecord;
    PhotosSyncFillFromPoMap(uploadRecord, poMap);

    std::map<std::string, MDKRecordField> properties;
    convertor.HandleSyncColumnRegistryProperties(properties, uploadRecord);

    EXPECT_EQ(static_cast<int32_t>(properties["rotate"]), ORIENTATION_NORMAL);
}

// 下行 rotate->orientation 值映射（EXIF -> 角度，非法/缺键归 0，原 HandleRotation 语义）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Downlink_RotateMapping, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    MDKRecordPhotosData data;
    data.SetRotate(ORIENTATION_ROTATE_90);
    OnFetchPhotosVo onFetchPhotoVo;
    convertor.ConvertSyncColumnRegistryFields(data, onFetchPhotoVo);
    EXPECT_EQ(onFetchPhotoVo.int64fields[PhotoColumn::PHOTO_ORIENTATION], ROTATE_ANGLE_90);

    // 非法 EXIF 值归角度 0
    MDKRecordPhotosData invalidData;
    invalidData.SetRotate(5);
    OnFetchPhotosVo invalidVo;
    convertor.ConvertSyncColumnRegistryFields(invalidData, invalidVo);
    EXPECT_EQ(invalidVo.int64fields[PhotoColumn::PHOTO_ORIENTATION], ROTATE_ANGLE_0);
}

// 上行 PROPERTIES 容器行不泄漏进 attributes（story 21 内容不变回归）
HWTEST_F(CloudFileDataConvertTest, SyncColumnRegistry_Uplink_NoPropertiesLeak, TestSize.Level1)
{
    CloudFileDataConvert convertor(CloudOperationType::FILE_CREATE, 0);
    CloudMdkRecordPhotosVo uploadRecord;
    // 仅注入 PROPERTIES 容器行的通道值
    uploadRecord.stringfields[PhotoColumn::PHOTO_DETAIL_TIME] = "2024-01-01 12:00:00";
    uploadRecord.stringfields["first_update_time"] = "2024-01-01";
    uploadRecord.int64fields[PhotoColumn::PHOTO_HEIGHT] = 1080;
    uploadRecord.int64fields[PhotoColumn::PHOTO_WIDTH] = 1920;

    std::map<std::string, MDKRecordField> attributes;
    std::map<std::string, MDKRecordField> properties;
    convertor.HandleSyncColumnRegistryAttributes(attributes, uploadRecord);
    convertor.HandleSyncColumnRegistryProperties(properties, uploadRecord);

    // PROPERTIES 行只进 properties，不进 attributes
    EXPECT_EQ(attributes.find(PhotoColumn::PHOTO_DETAIL_TIME), attributes.end());
    EXPECT_EQ(attributes.find("first_update_time"), attributes.end());
    EXPECT_EQ(attributes.find(PhotoColumn::PHOTO_HEIGHT), attributes.end());
    EXPECT_EQ(attributes.find(PhotoColumn::PHOTO_WIDTH), attributes.end());
    EXPECT_NE(properties.find(PhotoColumn::PHOTO_DETAIL_TIME), properties.end());
    EXPECT_NE(properties.find("first_update_time"), properties.end());
    EXPECT_NE(properties.find(PhotoColumn::PHOTO_HEIGHT), properties.end());
    EXPECT_NE(properties.find(PhotoColumn::PHOTO_WIDTH), properties.end());
}
}  // namespace OHOS::Media::CloudSync