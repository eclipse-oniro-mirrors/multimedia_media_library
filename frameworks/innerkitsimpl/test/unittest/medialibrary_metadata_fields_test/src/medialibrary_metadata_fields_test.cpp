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

#include "medialibrary_metadata_fields_test.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "media_column.h"
#include "metadata.h"
#include "medialibrary_db_const.h"
#include "scanner_utils.h"

using namespace testing::ext;

namespace OHOS::Media {
namespace {
// 层1 X-macro 清单条目数（metadata_fields.h：14 常规 + 2 可选字段）
constexpr size_t EXPECTED_CONFIG_FIELD_COUNT = 16;

/*
 * Golden 快照：GetConfigFieldColumns() 列名序列（= metadata_fields.h 清单序）。
 * 清单只允许末尾追加条目；追加新字段时需同步在末尾补一行并更新条目数守卫。
 */
const std::vector<std::string> GOLDEN_CONFIG_FIELD_COLUMNS = {
    "height",
    "width",
    "dynamic_range_type",
    "hdr_mode",
    "music_master_mode",
    "xt_style_template_number",
    "xt_style_template_name",
    "shooting_mode_tag",
    "all_exif",
    "aspect_ratio",
    "media_suffix",
    "shooting_mode",
    "front_camera",
    "user_comment",
    "longitude",
    "latitude",
};

// 清单 Column 参数 ↔ PhotoColumn 常量映射锁（逐位与 golden 序一致）
const std::vector<std::string> EXPECTED_PHOTO_COLUMN_CONSTANTS = {
    PhotoColumn::PHOTO_HEIGHT,
    PhotoColumn::PHOTO_WIDTH,
    PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE,
    PhotoColumn::PHOTO_HDR_MODE,
    PhotoColumn::MUSIC_MASTER_MODE,
    PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER,
    PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME,
    PhotoColumn::PHOTO_SHOOTING_MODE_TAG,
    PhotoColumn::PHOTO_ALL_EXIF,
    PhotoColumn::PHOTO_ASPECT_RATIO,
    PhotoColumn::PHOTO_MEDIA_SUFFIX,
    PhotoColumn::PHOTO_SHOOTING_MODE,
    PhotoColumn::PHOTO_FRONT_CAMERA,
    PhotoColumn::PHOTO_USER_COMMENT,
    PhotoColumn::PHOTO_LONGITUDE,
    PhotoColumn::PHOTO_LATITUDE,
};

// ValueObject 出参哨兵（类型分派错误时 Get* 失败且不写出参，哨兵保留即可检出）
constexpr int32_t INT_SENTINEL = -999999;
constexpr double DOUBLE_SENTINEL = -999999.999;
const std::string STRING_SENTINEL = "sentinel_not_touched";

// 按列名在层2 取值表中查找条目（测试辅助；生产消费方整表遍历，无此查找）
const Metadata::ConfigFieldGetter *FindConfigFieldGetter(const std::string &column)
{
    const auto &getters = Metadata::GetConfigFieldGetters();
    auto it = std::find_if(getters.begin(), getters.end(),
        [&column](const Metadata::ConfigFieldGetter &entry) { return entry.column == column; });
    return it == getters.end() ? nullptr : &(*it);
}
} // namespace

void MetadataFieldsGoldenTest::SetUpTestCase(void) {}
void MetadataFieldsGoldenTest::TearDownTestCase(void) {}
void MetadataFieldsGoldenTest::SetUp(void) {}
void MetadataFieldsGoldenTest::TearDown(void) {}

/*
 * @tc.name: config_field_columns_golden_order_count_001
 * @tc.desc: 清单 golden：GetConfigFieldColumns() 条目数 = 16（14 常规 + 2 可选字段）；
 *   列名序列与 metadata_fields.h 清单序逐位一致；
 *   每个列名与其清单 Column 参数指向的 PhotoColumn 常量值完全相等（锁清单↔常量映射）。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, config_field_columns_golden_order_count_001, TestSize.Level0)
{
    const std::vector<std::string> &columns = Metadata::GetConfigFieldColumns();
    ASSERT_EQ(columns.size(), EXPECTED_CONFIG_FIELD_COUNT);
    ASSERT_EQ(GOLDEN_CONFIG_FIELD_COLUMNS.size(), EXPECTED_CONFIG_FIELD_COUNT);
    ASSERT_EQ(EXPECTED_PHOTO_COLUMN_CONSTANTS.size(), EXPECTED_CONFIG_FIELD_COUNT);

    for (size_t i = 0; i < EXPECTED_CONFIG_FIELD_COUNT; i++) {
        ASSERT_EQ(columns[i], GOLDEN_CONFIG_FIELD_COLUMNS[i]) << "index: " << i;
        EXPECT_EQ(columns[i], EXPECTED_PHOTO_COLUMN_CONSTANTS[i])
            << "column: " << GOLDEN_CONFIG_FIELD_COLUMNS[i];
    }
}

/*
 * @tc.name: regular_int_field_set_get_roundtrip_002
 * @tc.desc: 常规清单中 6 个 int32 字段逐个 setter 赋特征值 → getter 取回验证：
 *   height/width/dynamic_range_type/hdr_mode/music_master_mode/xt_style_template_number。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, regular_int_field_set_get_roundtrip_002, TestSize.Level0)
{
    Metadata meta;
    meta.SetFileHeight(4800);
    meta.SetFileWidth(3200);
    meta.SetDynamicRangeType(2);
    meta.SetHdrMode(1);
    meta.SetMusicMasterMode(3);
    meta.SetXtStyleTemplateNumber(5);

    EXPECT_EQ(meta.GetFileHeight(), 4800);
    EXPECT_EQ(meta.GetFileWidth(), 3200);
    EXPECT_EQ(meta.GetDynamicRangeType(), 2);
    EXPECT_EQ(meta.GetHdrMode(), 1);
    EXPECT_EQ(meta.GetMusicMasterMode(), 3);
    EXPECT_EQ(meta.GetXtStyleTemplateNumber(), 5);
}

/*
 * @tc.name: string_field_set_get_roundtrip_003
 * @tc.desc: 14 条常规清单中 7 个 string 字段逐个 setter 赋特征值 → getter 取回验证：
 *   xt_style_template_name/shooting_mode_tag/all_exif/
 *   media_suffix(fileExt_)/shooting_mode/front_camera/user_comment。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, string_field_set_get_roundtrip_003, TestSize.Level0)
{
    Metadata meta;
    meta.SetXtStyleTemplateName(std::string("xt_tpl_42"));
    meta.SetShootingModeTag(std::string("sm_tag_normal"));
    meta.SetAllExif(std::string("{exif:golden}"));
    meta.SetFileExtension(std::string("jpg"));
    meta.SetShootingMode(std::string("sm_normal"));
    meta.SetFrontCamera(std::string("front_cam"));
    meta.SetUserComment(std::string("uc_golden"));

    EXPECT_EQ(meta.GetXtStyleTemplateName(), "xt_tpl_42");
    EXPECT_EQ(meta.GetShootingModeTag(), "sm_tag_normal");
    EXPECT_EQ(meta.GetAllExif(), "{exif:golden}");
    EXPECT_EQ(meta.GetFileExtension(), "jpg");
    EXPECT_EQ(meta.GetShootingMode(), "sm_normal");
    EXPECT_EQ(meta.GetFrontCamera(), "front_cam");
    EXPECT_EQ(meta.GetUserComment(), "uc_golden");
}

/*
 * @tc.name: optional_field_has_and_value_or_semantics_004
 * @tc.desc: 可选字段 longitude/latitude：新构造实例 Has* 为 false 且 getter 返回
 *   ValueOrDefault 兜底值（FILE_LONGITUDE_DEFAULT/FILE_LATITUDE_DEFAULT）；
 *   setter 赋值后 Has* 为 true 且 getter 返回所赋值。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, optional_field_has_and_value_or_semantics_004, TestSize.Level0)
{
    Metadata meta;
    EXPECT_FALSE(meta.HasLongitude());
    EXPECT_FALSE(meta.HasLatitude());
    EXPECT_DOUBLE_EQ(meta.GetLongitude(), FILE_LONGITUDE_DEFAULT);
    EXPECT_DOUBLE_EQ(meta.GetLatitude(), FILE_LATITUDE_DEFAULT);

    meta.SetLongitude(116.397128);
    meta.SetLatitude(39.916527);
    EXPECT_TRUE(meta.HasLongitude());
    EXPECT_TRUE(meta.HasLatitude());
    EXPECT_DOUBLE_EQ(meta.GetLongitude(), 116.397128);
    EXPECT_DOUBLE_EQ(meta.GetLatitude(), 39.916527);
}

/*
 * @tc.name: get_config_field_getters_dispatch_regular_fields_005
 * @tc.desc: GetConfigFieldGetters 取值表（常规字段）：表条目数 16 且列名序列与 golden
 *   一致；14 个常规列经条目函数指针直接取值，出参类型与值正确（int 列 GetInt /
 *   string 列 GetString / double 列 aspect_ratio GetDouble，哨兵防类型错配）；
 *   aspect_ratio 同时覆盖 setter/getter 特征值回读。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, get_config_field_getters_dispatch_regular_fields_005, TestSize.Level0)
{
    Metadata meta;
    meta.SetFileHeight(4800);
    meta.SetFileWidth(3200);
    meta.SetDynamicRangeType(2);
    meta.SetHdrMode(1);
    meta.SetMusicMasterMode(3);
    meta.SetXtStyleTemplateNumber(5);
    meta.SetXtStyleTemplateName(std::string("xt_tpl_42"));
    meta.SetShootingModeTag(std::string("sm_tag_normal"));
    meta.SetAllExif(std::string("{exif:golden}"));
    meta.SetFileAspectRatio(1.7777);
    EXPECT_DOUBLE_EQ(meta.GetFileAspectRatio(), 1.7777);
    meta.SetFileExtension(std::string("jpg"));
    meta.SetShootingMode(std::string("sm_normal"));
    meta.SetFrontCamera(std::string("front_cam"));
    meta.SetUserComment(std::string("uc_golden"));

    // 表 golden：条目数与列名序列（= 清单序）
    const auto &getters = Metadata::GetConfigFieldGetters();
    ASSERT_EQ(getters.size(), EXPECTED_CONFIG_FIELD_COUNT);
    for (size_t i = 0; i < getters.size(); i++) {
        EXPECT_EQ(getters[i].column, GOLDEN_CONFIG_FIELD_COLUMNS[i]) << "index: " << i;
    }

    // int 列
    const std::vector<std::pair<std::string, int32_t>> intCases = {
        { PhotoColumn::PHOTO_HEIGHT, 4800 },
        { PhotoColumn::PHOTO_WIDTH, 3200 },
        { PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, 2 },
        { PhotoColumn::PHOTO_HDR_MODE, 1 },
        { PhotoColumn::MUSIC_MASTER_MODE, 3 },
        { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, 5 },
    };
    for (const auto &c : intCases) {
        const Metadata::ConfigFieldGetter *entry = FindConfigFieldGetter(c.first);
        ASSERT_NE(entry, nullptr) << "column: " << c.first;
        NativeRdb::ValueObject value;
        ASSERT_TRUE(entry->get(meta, value, false)) << "column: " << c.first;
        int32_t result = INT_SENTINEL;
        EXPECT_TRUE(value.GetInt(result)) << "column: " << c.first;
        EXPECT_EQ(result, c.second) << "column: " << c.first;
    }

    // string 列
    const std::vector<std::pair<std::string, std::string>> stringCases = {
        { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, "xt_tpl_42" },
        { PhotoColumn::PHOTO_SHOOTING_MODE_TAG, "sm_tag_normal" },
        { PhotoColumn::PHOTO_ALL_EXIF, "{exif:golden}" },
        { PhotoColumn::PHOTO_MEDIA_SUFFIX, "jpg" },
        { PhotoColumn::PHOTO_SHOOTING_MODE, "sm_normal" },
        { PhotoColumn::PHOTO_FRONT_CAMERA, "front_cam" },
        { PhotoColumn::PHOTO_USER_COMMENT, "uc_golden" },
    };
    for (const auto &c : stringCases) {
        const Metadata::ConfigFieldGetter *entry = FindConfigFieldGetter(c.first);
        ASSERT_NE(entry, nullptr) << "column: " << c.first;
        NativeRdb::ValueObject value;
        ASSERT_TRUE(entry->get(meta, value, false)) << "column: " << c.first;
        std::string result = STRING_SENTINEL;
        EXPECT_TRUE(value.GetString(result)) << "column: " << c.first;
        EXPECT_EQ(result, c.second) << "column: " << c.first;
    }

    // double 列（常规条目 aspect_ratio，非 optional：始终有值、始终可取）
    {
        const Metadata::ConfigFieldGetter *entry = FindConfigFieldGetter(PhotoColumn::PHOTO_ASPECT_RATIO);
        ASSERT_NE(entry, nullptr);
        NativeRdb::ValueObject value;
        ASSERT_TRUE(entry->get(meta, value, false));
        double result = DOUBLE_SENTINEL;
        EXPECT_TRUE(value.GetDouble(result));
        EXPECT_DOUBLE_EQ(result, 1.7777);
    }
}

/*
 * @tc.name: get_config_field_getters_optional_and_unknown_columns_006
 * @tc.desc: GetConfigFieldGetters 取值表（可选/未知列）：可选列无值且
 *   putDefaultWhenAbsent=false（默认）返回 false（不 Put，建表 DEFAULT 兜底）；
 *   true 则出参写 value_or 兜底值（cloud/互操作恢复保持改造前透传行为）；
 *   赋值后两参数态均返回 true 且值正确；未在清单的列（PHOTO_ORIENTATION /
 *   空串）表中无条目。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, get_config_field_getters_optional_and_unknown_columns_006, TestSize.Level0)
{
    Metadata meta;
    const Metadata::ConfigFieldGetter *lonEntry = FindConfigFieldGetter(PhotoColumn::PHOTO_LONGITUDE);
    const Metadata::ConfigFieldGetter *latEntry = FindConfigFieldGetter(PhotoColumn::PHOTO_LATITUDE);
    ASSERT_NE(lonEntry, nullptr);
    ASSERT_NE(latEntry, nullptr);

    // 无值 + putDefaultWhenAbsent=false（默认）→ false（不 Put，建表 DEFAULT 兜底）
    NativeRdb::ValueObject emptyValue;
    EXPECT_FALSE(lonEntry->get(meta, emptyValue, false));
    EXPECT_FALSE(latEntry->get(meta, emptyValue, false));

    // 无值 + putDefaultWhenAbsent=true → true 且出参为 value_or 兜底值
    NativeRdb::ValueObject lonDefaultValue;
    ASSERT_TRUE(lonEntry->get(meta, lonDefaultValue, true));
    double lonDefault = DOUBLE_SENTINEL;
    EXPECT_TRUE(lonDefaultValue.GetDouble(lonDefault));
    EXPECT_DOUBLE_EQ(lonDefault, FILE_LONGITUDE_DEFAULT);
    NativeRdb::ValueObject latDefaultValue;
    ASSERT_TRUE(latEntry->get(meta, latDefaultValue, true));
    double latDefault = DOUBLE_SENTINEL;
    EXPECT_TRUE(latDefaultValue.GetDouble(latDefault));
    EXPECT_DOUBLE_EQ(latDefault, FILE_LATITUDE_DEFAULT);

    // 赋值后 → true 且出参为 double
    meta.SetLongitude(116.397128);
    meta.SetLatitude(39.916527);
    NativeRdb::ValueObject lonValue;
    ASSERT_TRUE(lonEntry->get(meta, lonValue, false));
    double lon = DOUBLE_SENTINEL;
    EXPECT_TRUE(lonValue.GetDouble(lon));
    EXPECT_DOUBLE_EQ(lon, 116.397128);
    NativeRdb::ValueObject latValue;
    ASSERT_TRUE(latEntry->get(meta, latValue, false));
    double lat = DOUBLE_SENTINEL;
    EXPECT_TRUE(latValue.GetDouble(lat));
    EXPECT_DOUBLE_EQ(lat, 39.916527);

    // 未在清单的列 → 表中无条目（orientation 属 Photos 表但不在层1 透传清单）
    EXPECT_EQ(FindConfigFieldGetter(PhotoColumn::PHOTO_ORIENTATION), nullptr);
    EXPECT_EQ(FindConfigFieldGetter(""), nullptr);
}

/*
 * @tc.name: get_config_field_getters_first_write_wins_016
 * @tc.desc: 首写生效契约锁（消费方写入模式）：HasColumn 守卫 + 取值表遍历 +
 *   ValuesBucket::Put——同列第二轮写入（字段值已变化）不覆盖已写入值，与改造前
 *   手写类型化 PutXXX 一致；守卫若被移除则 Put 后写覆盖、本用例失败（见
 *   metadata_fields.h 展开点 5 硬约束）。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, get_config_field_getters_first_write_wins_016, TestSize.Level0)
{
    Metadata meta;
    meta.SetFileHeight(4800);
    meta.SetXtStyleTemplateName(std::string("first"));

    // 消费方写入模式（层2 生成循环体，4 个落库点同构）
    auto putConfigFieldsGuarded = [&meta](NativeRdb::ValuesBucket &bucket) {
        for (const auto &entry : Metadata::GetConfigFieldGetters()) {
            if (bucket.HasColumn(entry.column)) {
                continue; // 守卫：已存在列跳过（首写生效）
            }
            NativeRdb::ValueObject value;
            if (entry.get(meta, value, false)) {
                bucket.Put(entry.column, value);
            }
        }
    };

    NativeRdb::ValuesBucket bucket;
    putConfigFieldsGuarded(bucket);

    // 同列第二轮写入（字段值已变化）：守卫跳过，首写生效
    meta.SetFileHeight(1080);
    meta.SetXtStyleTemplateName(std::string("second"));
    putConfigFieldsGuarded(bucket);

    NativeRdb::ValueObject heightObject;
    ASSERT_TRUE(bucket.GetObject(PhotoColumn::PHOTO_HEIGHT, heightObject));
    int32_t height = INT_SENTINEL;
    EXPECT_TRUE(heightObject.GetInt(height));
    EXPECT_EQ(height, 4800);

    NativeRdb::ValueObject nameObject;
    ASSERT_TRUE(bucket.GetObject(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, nameObject));
    std::string name = STRING_SENTINEL;
    EXPECT_TRUE(nameObject.GetString(name));
    EXPECT_EQ(name, "first");
}

/*
 * @tc.name: nsdmi_initial_values_lock_007
 * @tc.desc: NSDMI 初值锁：新构造 Metadata 实例，16 个清单 getter 初值与清单 Init
 *   常量逐项一致（FILE_HEIGHT_DEFAULT/FILE_WIDTH_DEFAULT/FILE_DYNAMIC_RANGE_TYPE_DEFAULT/
 *   FILE_HDR_MODE_DEFAULT/music_master_mode 字面量 0/FILE_XT_STYLE_TEMPLATE_NUMBER_DEFAULT/
 *   FILE_XT_STYLE_TEMPLATE_NAME_DEFAULT/shooting_mode_tag 字面量 ""/FILE_All_EXIF_DEFAULT/
 *   aspect_ratio FILE_ASPECT_RATIO_DEFAULT；media_suffix FILE_EXTENSION_DEFAULT/
 *   shooting_mode FILE_SHOOTINGMODE_DEFAULT/front_camera FILE_FRONT_CAMERA_DEFAULT/
 *   user_comment FILE_USER_COMMENT_DEFAULT；
 *   可选字段 longitude/latitude 无值、getter 返回 FILE_LONGITUDE_DEFAULT/FILE_LATITUDE_DEFAULT）。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, nsdmi_initial_values_lock_007, TestSize.Level0)
{
    Metadata meta;
    EXPECT_EQ(meta.GetFileHeight(), FILE_HEIGHT_DEFAULT);
    EXPECT_EQ(meta.GetFileWidth(), FILE_WIDTH_DEFAULT);
    EXPECT_EQ(meta.GetDynamicRangeType(), FILE_DYNAMIC_RANGE_TYPE_DEFAULT);
    EXPECT_EQ(meta.GetHdrMode(), FILE_HDR_MODE_DEFAULT);
    EXPECT_EQ(meta.GetMusicMasterMode(), 0);
    EXPECT_EQ(meta.GetXtStyleTemplateNumber(), FILE_XT_STYLE_TEMPLATE_NUMBER_DEFAULT);
    EXPECT_EQ(meta.GetXtStyleTemplateName(), FILE_XT_STYLE_TEMPLATE_NAME_DEFAULT);
    EXPECT_EQ(meta.GetShootingModeTag(), "");
    EXPECT_EQ(meta.GetAllExif(), FILE_All_EXIF_DEFAULT);
    EXPECT_DOUBLE_EQ(meta.GetFileAspectRatio(), FILE_ASPECT_RATIO_DEFAULT);
    EXPECT_EQ(meta.GetFileExtension(), FILE_EXTENSION_DEFAULT);
    EXPECT_EQ(meta.GetShootingMode(), FILE_SHOOTINGMODE_DEFAULT);
    EXPECT_EQ(meta.GetFrontCamera(), FILE_FRONT_CAMERA_DEFAULT);
    EXPECT_EQ(meta.GetUserComment(), FILE_USER_COMMENT_DEFAULT);

    EXPECT_FALSE(meta.HasLongitude());
    EXPECT_FALSE(meta.HasLatitude());
    EXPECT_DOUBLE_EQ(meta.GetLongitude(), FILE_LONGITUDE_DEFAULT);
    EXPECT_DOUBLE_EQ(meta.GetLatitude(), FILE_LATITUDE_DEFAULT);
}

/*
 * @tc.name: get_value_golden_all_list_fields_008
 * @tc.desc: valueFuncMap_ 清单化 golden：16 个清单列 GetValue 全部返回真实值（类型与值正确）。
 *   行为追加固化：music_master_mode/xt_style_template_number 改造前不在 valueFuncMap_，
 *   GetValue 对该两列返回空 ValueObject（GetInt 失败）；清单化（展开点 7）补入后返回真实值。
 *   负对照：不在 valueFuncMap_ 的列（live photo 4d status / 空串）返回空 ValueObject。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, get_value_golden_all_list_fields_008, TestSize.Level0)
{
    Metadata meta;
    meta.SetFileHeight(4800);
    meta.SetFileWidth(3200);
    meta.SetDynamicRangeType(2);
    meta.SetHdrMode(1);
    meta.SetMusicMasterMode(3);
    meta.SetXtStyleTemplateNumber(5);
    meta.SetXtStyleTemplateName(std::string("xt_tpl_42"));
    meta.SetShootingModeTag(std::string("sm_tag_normal"));
    meta.SetAllExif(std::string("{exif:golden}"));
    meta.SetFileAspectRatio(1.7777);
    meta.SetFileExtension(std::string("jpg"));
    meta.SetShootingMode(std::string("sm_normal"));
    meta.SetFrontCamera(std::string("front_cam"));
    meta.SetUserComment(std::string("uc_golden"));
    meta.SetLongitude(116.397128);
    meta.SetLatitude(39.916527);

    // int32 列（含行为追加列 music_master_mode / xt_style_template_number）
    const std::vector<std::pair<std::string, int32_t>> intCases = {
        { PhotoColumn::PHOTO_HEIGHT, 4800 },
        { PhotoColumn::PHOTO_WIDTH, 3200 },
        { PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, 2 },
        { PhotoColumn::PHOTO_HDR_MODE, 1 },
        { PhotoColumn::MUSIC_MASTER_MODE, 3 },
        { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, 5 },
    };
    for (const auto &c : intCases) {
        NativeRdb::ValueObject value = meta.GetValue(c.first);
        int32_t result = INT_SENTINEL;
        EXPECT_TRUE(value.GetInt(result)) << "column: " << c.first;
        EXPECT_EQ(result, c.second) << "column: " << c.first;
    }

    // string 列
    const std::vector<std::pair<std::string, std::string>> stringCases = {
        { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, "xt_tpl_42" },
        { PhotoColumn::PHOTO_SHOOTING_MODE_TAG, "sm_tag_normal" },
        { PhotoColumn::PHOTO_ALL_EXIF, "{exif:golden}" },
        { PhotoColumn::PHOTO_MEDIA_SUFFIX, "jpg" },
        { PhotoColumn::PHOTO_SHOOTING_MODE, "sm_normal" },
        { PhotoColumn::PHOTO_FRONT_CAMERA, "front_cam" },
        { PhotoColumn::PHOTO_USER_COMMENT, "uc_golden" },
    };
    for (const auto &c : stringCases) {
        NativeRdb::ValueObject value = meta.GetValue(c.first);
        std::string result = STRING_SENTINEL;
        EXPECT_TRUE(value.GetString(result)) << "column: " << c.first;
        EXPECT_EQ(result, c.second) << "column: " << c.first;
    }

    // double 列（aspect_ratio 常规 + longitude/latitude 可选）
    const std::vector<std::pair<std::string, double>> doubleCases = {
        { PhotoColumn::PHOTO_ASPECT_RATIO, 1.7777 },
        { PhotoColumn::PHOTO_LONGITUDE, 116.397128 },
        { PhotoColumn::PHOTO_LATITUDE, 39.916527 },
    };
    for (const auto &c : doubleCases) {
        NativeRdb::ValueObject value = meta.GetValue(c.first);
        double result = DOUBLE_SENTINEL;
        EXPECT_TRUE(value.GetDouble(result)) << "column: " << c.first;
        EXPECT_DOUBLE_EQ(result, c.second) << "column: " << c.first;
    }

    // 负对照：不在 valueFuncMap_ 的列 → 空 ValueObject（GetInt/GetString 均失败）
    NativeRdb::ValueObject absent = meta.GetValue(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS);
    int32_t absentInt = INT_SENTINEL;
    EXPECT_FALSE(absent.GetInt(absentInt));
    EXPECT_EQ(absentInt, INT_SENTINEL);
    NativeRdb::ValueObject empty = meta.GetValue("");
    std::string emptyStr = STRING_SENTINEL;
    EXPECT_FALSE(empty.GetString(emptyStr));
    EXPECT_EQ(emptyStr, STRING_SENTINEL);
}

/*
 * @tc.name: member_func_map_golden_all_list_fields_009
 * @tc.desc: memberFuncMap_ 清单化 golden：16 个清单列全部在表且 ResultSetDataType 正确
 *   （int32 列 TYPE_INT32 / string 列 TYPE_STRING / double 列 TYPE_DOUBLE）。
 *   行为追加固化：hdr_mode/music_master_mode/shooting_mode_tag/aspect_ratio/media_suffix/
 *   shooting_mode 6 列改造前不在表（ExtractMetaFromColumn 打 invalid column 日志后跳过）；
 *   清单化（展开点 6）补入后唯一消费方 FillMetadata 现行查询列集不含这些列，无运行行为变化。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, member_func_map_golden_all_list_fields_009, TestSize.Level0)
{
    Metadata meta;
    const std::vector<std::pair<std::string, ResultSetDataType>> expectedEntries = {
        { PhotoColumn::PHOTO_HEIGHT, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_WIDTH, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_HDR_MODE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::MUSIC_MASTER_MODE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_SHOOTING_MODE_TAG, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_ALL_EXIF, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_ASPECT_RATIO, ResultSetDataType::TYPE_DOUBLE },
        { PhotoColumn::PHOTO_MEDIA_SUFFIX, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_SHOOTING_MODE, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_FRONT_CAMERA, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_USER_COMMENT, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_LONGITUDE, ResultSetDataType::TYPE_DOUBLE },
        { PhotoColumn::PHOTO_LATITUDE, ResultSetDataType::TYPE_DOUBLE },
    };
    ASSERT_EQ(expectedEntries.size(), EXPECTED_CONFIG_FIELD_COUNT);
    for (const auto &e : expectedEntries) {
        auto it = Metadata::memberFuncMap_.find(e.first);
        ASSERT_TRUE(it != Metadata::memberFuncMap_.end()) << "column: " << e.first;
        EXPECT_EQ(it->second.first, e.second) << "column: " << e.first;
        EXPECT_TRUE(it->second.second != nullptr) << "column: " << e.first;
    }
}

// ---- METADATA_LEGACY_FIELD_LIST（41 存量字段，只接展开点 1/2/3/6/7）golden ----
// accountId 条目经 METADATA_LEGACY_ACCOUNT_FIELD 条件编译：本测试目标未定义
// MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT 时为 40 条；两种构建形态下用例均成立。
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
constexpr size_t EXPECTED_LEGACY_FIELD_COUNT = 41;
#else
constexpr size_t EXPECTED_LEGACY_FIELD_COUNT = 40;
#endif

/*
 * LEGACY 清单列全集 golden（metadata_fields.h 清单序）：
 * B 桶 PhotoColumn 体系 21 条（+accountId 条件 1 条）、C 桶 MediaColumn 体系 17 条、
 * D 桶 AudioColumn 体系 2 条；Column 常量 ↔ 期望 ResultSetDataType 逐条配对。
 */
static std::vector<std::pair<std::string, ResultSetDataType>> BuildLegacyExpectedEntries()
{
    std::vector<std::pair<std::string, ResultSetDataType>> entries = {
        // B 桶：PhotoColumn 体系
        { CONST_MEDIA_DATA_DB_ORIENTATION, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_EXIF_ROTATE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_LAST_VISIT_TIME, ResultSetDataType::TYPE_INT64 },
        { PhotoColumn::LOCAL_ASSET_SIZE, ResultSetDataType::TYPE_INT64 },
        { PhotoColumn::PHOTO_VIDEO_MODE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_OWNER_ALBUM_ID, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_SUBTYPE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::MOVING_PHOTO_EFFECT_MODE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_COVER_POSITION, ResultSetDataType::TYPE_INT64 },
        { PhotoColumn::PHOTO_IS_TEMP, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_QUALITY, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_DIRTY, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_DETAIL_TIME, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_DATE_YEAR, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_DATE_MONTH, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::PHOTO_DATE_DAY, ResultSetDataType::TYPE_STRING },
        { PhotoColumn::IS_STYLE_PHOTO, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_BURST_COVER_LEVEL, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::STAGE_VIDEO_TASK_STATUS, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_FILE_SOURCE_TYPE, ResultSetDataType::TYPE_INT32 },
        { PhotoColumn::PHOTO_NEED_THUMBNAIL, ResultSetDataType::TYPE_INT32 },
        // C 桶：MediaColumn 体系（mediaType_ 排除，保持手写，见 LEGACY 准入规则）
        { CONST_MEDIA_DATA_DB_ID, ResultSetDataType::TYPE_INT32 },
        { CONST_MEDIA_DATA_DB_URI, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_FILE_PATH, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_RELATIVE_PATH, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_MIME_TYPE, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_NAME, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_SIZE, ResultSetDataType::TYPE_INT64 },
        { CONST_MEDIA_DATA_DB_DATE_MODIFIED, ResultSetDataType::TYPE_INT64 },
        { CONST_MEDIA_DATA_DB_DATE_ADDED, ResultSetDataType::TYPE_INT64 },
        { CONST_MEDIA_DATA_DB_PARENT_ID, ResultSetDataType::TYPE_INT32 },
        { CONST_MEDIA_DATA_DB_TITLE, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_DURATION, ResultSetDataType::TYPE_INT32 },
        { CONST_MEDIA_DATA_DB_DATE_TAKEN, ResultSetDataType::TYPE_INT64 },
        { CONST_MEDIA_DATA_DB_BUCKET_NAME, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_RECYCLE_PATH, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_TIME_PENDING, ResultSetDataType::TYPE_INT64 },
        { PhotoColumn::MEDIA_OWNER_PACKAGE, ResultSetDataType::TYPE_STRING },
        // D 桶：AudioColumn 体系
        { CONST_MEDIA_DATA_DB_AUDIO_ALBUM, ResultSetDataType::TYPE_STRING },
        { CONST_MEDIA_DATA_DB_ARTIST, ResultSetDataType::TYPE_STRING },
    };
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    entries.push_back({ PhotoColumn::PHOTO_ACCOUNT_ID, ResultSetDataType::TYPE_INT32 });
#endif
    return entries;
}

/*
 * @tc.name: legacy_value_func_map_golden_all_fields_010
 * @tc.desc: LEGACY 清单 valueFuncMap_ golden（展开点 7）：41 列（accountId 未定义条件编译时 40 列）
 *   全部在 valueFuncMap_ 可查，且 ResultSetDataType 与清单 StorageType 逐一对应
 *   （int32_t→TYPE_INT32 / int64_t→TYPE_INT64 / std::string→TYPE_STRING；LEGACY 无 double 条目）。
 *   锁清单列名全集，防条目丢失或类型漂移。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, legacy_value_func_map_golden_all_fields_010, TestSize.Level0)
{
    const auto expectedEntries = BuildLegacyExpectedEntries();
    ASSERT_EQ(expectedEntries.size(), EXPECTED_LEGACY_FIELD_COUNT);

    for (const auto &e : expectedEntries) {
        auto it = Metadata::valueFuncMap_.find(e.first);
        ASSERT_TRUE(it != Metadata::valueFuncMap_.end()) << "column: " << e.first;
        EXPECT_EQ(it->second.first, e.second) << "column: " << e.first;
    }
}

/*
 * @tc.name: legacy_member_func_map_golden_and_negative_controls_011
 * @tc.desc: LEGACY 清单 memberFuncMap_ golden（展开点 6）+ 排除字段负对照：
 *   (1) 41 列全部在 memberFuncMap_ 且类型正确、setter 指针非空
 *     （exif_rotate/last_visit_time/local_asset_size/cover_position 4 列为行为追加，
 *      补入后唯一消费方 FillMetadata 查询列集不含，无运行行为变化，本用例固化在表事实）；
 *   (2) livePhoto4dStatus_ 负对照：MOVING_PHOTO_LIVEPHOTO_4D_STATUS 在 memberFuncMap_ 与
 *     valueFuncMap_ 均缺席（改造前双 map 均无条目，入表即回归）；
 *   (3) movingPhotoImagePath_ 保持手写：CONST_MEDIA_DATA_DB_FILE_PATH("data") 与
 *     PhotoColumn::MEDIA_FILE_PATH 同串，memberFuncMap_ 该 key 最终指向 SetMovingPhotoImagePath
 *     （手写行在生成块之后，保留"后者覆盖"既有别名映射时序）；且 valueFuncMap_ 该 key 解析到
 *     filePath_ 的 GetFilePath（movingPhotoImagePath_ 未入 valueFuncMap_，入表会覆盖该解析）；
 *   (4) mediaType_ 保持手写：SetFileMediaType 越界值被钳制回 FILE_MEDIA_TYPE_DEFAULT
 *     （生成 setter 是裸 std::get 无校验，若误迁移入表则钳制行为丢失、本断言失败）。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, legacy_member_func_map_golden_and_negative_controls_011, TestSize.Level0)
{
    Metadata meta;
    const auto expectedEntries = BuildLegacyExpectedEntries();
    ASSERT_EQ(expectedEntries.size(), EXPECTED_LEGACY_FIELD_COUNT);

    // (1) LEGACY 清单条目全部在 memberFuncMap_ 且类型/指针正确
    for (const auto &e : expectedEntries) {
        auto it = Metadata::memberFuncMap_.find(e.first);
        ASSERT_TRUE(it != Metadata::memberFuncMap_.end()) << "column: " << e.first;
        EXPECT_EQ(it->second.first, e.second) << "column: " << e.first;
        EXPECT_TRUE(it->second.second != nullptr) << "column: " << e.first;
    }

    // (2) livePhoto4dStatus_ 负对照：双 map 均缺席
    EXPECT_TRUE(Metadata::memberFuncMap_.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS) ==
        Metadata::memberFuncMap_.end());
    EXPECT_TRUE(Metadata::valueFuncMap_.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS) ==
        Metadata::valueFuncMap_.end());

    // (3) movingPhotoImagePath_ 别名映射保持手写覆盖时序
    EXPECT_EQ(CONST_MEDIA_DATA_DB_FILE_PATH, PhotoColumn::MEDIA_FILE_PATH);
    auto aliasIt = Metadata::memberFuncMap_.find(CONST_MEDIA_DATA_DB_FILE_PATH);
    ASSERT_TRUE(aliasIt != Metadata::memberFuncMap_.end());
    EXPECT_TRUE(aliasIt->second.second == &Metadata::SetMovingPhotoImagePath);

    meta.SetFilePath(std::string("/data/real.jpg"));
    meta.SetMovingPhotoImagePath(std::string("/data/moving.jpg"));
    NativeRdb::ValueObject aliasValue = meta.GetValue(CONST_MEDIA_DATA_DB_FILE_PATH);
    std::string aliasPath = STRING_SENTINEL;
    EXPECT_TRUE(aliasValue.GetString(aliasPath));
    EXPECT_EQ(aliasPath, "/data/real.jpg");

    // (4) mediaType_ 手写 setter 范围钳制行为锁（误入 LEGACY 表即丢失校验语义）。
    //     metadata.cpp 内 FILE_MEDIA_TYPE_DEFAULT/MAX 为内部链接（= MEDIA_TYPE_FILE/
    //     MEDIA_TYPE_DEFAULT），测试 TU 直接使用底层枚举值
    const int32_t invalidMediaType = static_cast<int32_t>(MEDIA_TYPE_DEFAULT) + 1;
    meta.SetFileMediaType(invalidMediaType);
    EXPECT_EQ(meta.GetFileMediaType(), MEDIA_TYPE_FILE);
    meta.SetFileMediaType(static_cast<int32_t>(MEDIA_TYPE_DEFAULT));
    EXPECT_EQ(meta.GetFileMediaType(), MEDIA_TYPE_DEFAULT);
}

/*
 * @tc.name: layer2_redline_config_columns_exclude_legacy_012
 * @tc.desc: 层2 红线锁：LEGACY 清单严禁渗入层2 透传（不接展开点 4/5）。
 *   (1) GetConfigFieldColumns() 仍为 16 条（既有 001 golden 的数量红线）；
 *   (2) 41 个 LEGACY 列（含 MEDIA_SIZE/CONST_MEDIA_DATA_DB_MEDIA_TYPE/PHOTO_ORIENTATION 等）
 *     均不出现在层2 查询列清单中；
 *   (3) LEGACY 列在层2 取值表（GetConfigFieldGetters）中无条目（层2 取值表不认
 *      LEGACY 列，LEGACY 字段经各自专用路径透传，不经 SetValueFromMetaData 生成循环）。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, layer2_redline_config_columns_exclude_legacy_012, TestSize.Level0)
{
    const std::vector<std::string> &columns = Metadata::GetConfigFieldColumns();
    ASSERT_EQ(columns.size(), EXPECTED_CONFIG_FIELD_COUNT);

    const auto legacyEntries = BuildLegacyExpectedEntries();
    ASSERT_EQ(legacyEntries.size(), EXPECTED_LEGACY_FIELD_COUNT);
    // mediaType_ 排除在 LEGACY 清单外，但其列（media_type）同样是层2 红线的一部分
    std::vector<std::string> legacyColumns = { CONST_MEDIA_DATA_DB_MEDIA_TYPE };
    for (const auto &e : legacyEntries) {
        legacyColumns.push_back(e.first);
    }

    for (const auto &col : legacyColumns) {
        auto it = std::find(columns.begin(), columns.end(), col);
        EXPECT_TRUE(it == columns.end()) << "legacy column leaked into layer-2: " << col;
        EXPECT_EQ(FindConfigFieldGetter(col), nullptr) << "legacy column leaked into getter table: " << col;
    }
}

/*
 * @tc.name: legacy_int32_fields_nsdmi_and_roundtrip_013
 * @tc.desc: LEGACY 清单 int32 字段（18 个，含条件编译 accountId）访问器一致性：
 *   新构造实例 NSDMI 初值与清单 Init 逐一一致；
 *   Set 特征值 → Get 取回验证（裸 std::get 透传语义）。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, legacy_int32_fields_nsdmi_and_roundtrip_013, TestSize.Level0)
{
    Metadata meta;
    // NSDMI 初值锁（清单 Init 参数）
    EXPECT_EQ(meta.GetOrientation(), FILE_ORIENTATION_DEFAULT);
    EXPECT_EQ(meta.GetExifRotate(), 0);
    EXPECT_EQ(meta.GetVideoMode(), FILE_VIDEO_MODE_DEFAULT);
    EXPECT_EQ(meta.GetAlbumId(), FILE_ALBUM_ID_DEFAULT);
    EXPECT_EQ(meta.GetPhotoSubType(), 0);
    EXPECT_EQ(meta.GetMovingPhotoEffectMode(), 0);
    EXPECT_EQ(meta.GetIsTemp(), FILE_IS_TEMP_DEFAULT);
    EXPECT_EQ(meta.GetPhotoQuality(), 0);
    EXPECT_EQ(meta.GetDirty(), 0);
    EXPECT_EQ(meta.GetIsStylePhoto(), FILE_IS_STYLE_PHOTO_DEFAULT);
    EXPECT_EQ(meta.GetBurstCoverLevel(), BURST_COVER_LEVEL_DEFAULT);
    EXPECT_EQ(meta.GetStageVideoTaskStatus(), STAGE_VIDEO_TASK_STATUS);
    EXPECT_EQ(meta.GetFileSourceType(), FILE_FILE_SOURCE_TYPE_DEFAULT);
    EXPECT_EQ(meta.GetNeedThumbnail(), 1);
    EXPECT_EQ(meta.GetFileId(), FILE_ID_DEFAULT);
    EXPECT_EQ(meta.GetParentId(), FILE_ID_DEFAULT);
    EXPECT_EQ(meta.GetFileDuration(), FILE_DURATION_DEFAULT);
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    EXPECT_EQ(meta.GetAccountId(), -1);
#endif

    // Set→Get round-trip
    meta.SetOrientation(90);
    meta.SetExifRotate(270);
    meta.SetVideoMode(1);
    meta.SetAlbumId(42);
    meta.SetPhotoSubType(3);
    meta.SetMovingPhotoEffectMode(2);
    meta.SetIsTemp(1);
    meta.SetPhotoQuality(85);
    meta.SetDirty(2);
    meta.SetIsStylePhoto(1);
    meta.SetBurstCoverLevel(3);
    meta.SetStageVideoTaskStatus(1);
    meta.SetFileSourceType(2);
    meta.SetNeedThumbnail(0);
    meta.SetFileId(12345);
    meta.SetParentId(67);
    meta.SetFileDuration(60000);
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    meta.SetAccountId(100);
#endif

    EXPECT_EQ(meta.GetOrientation(), 90);
    EXPECT_EQ(meta.GetExifRotate(), 270);
    EXPECT_EQ(meta.GetVideoMode(), 1);
    EXPECT_EQ(meta.GetAlbumId(), 42);
    EXPECT_EQ(meta.GetPhotoSubType(), 3);
    EXPECT_EQ(meta.GetMovingPhotoEffectMode(), 2);
    EXPECT_EQ(meta.GetIsTemp(), 1);
    EXPECT_EQ(meta.GetPhotoQuality(), 85);
    EXPECT_EQ(meta.GetDirty(), 2);
    EXPECT_EQ(meta.GetIsStylePhoto(), 1);
    EXPECT_EQ(meta.GetBurstCoverLevel(), 3);
    EXPECT_EQ(meta.GetStageVideoTaskStatus(), 1);
    EXPECT_EQ(meta.GetFileSourceType(), 2);
    EXPECT_EQ(meta.GetNeedThumbnail(), 0);
    EXPECT_EQ(meta.GetFileId(), 12345);
    EXPECT_EQ(meta.GetParentId(), 67);
    EXPECT_EQ(meta.GetFileDuration(), 60000);
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
    EXPECT_EQ(meta.GetAccountId(), 100);
#endif
}

/*
 * @tc.name: legacy_int64_fields_nsdmi_and_roundtrip_014
 * @tc.desc: LEGACY 清单 int64 字段（8 个）访问器一致性：NSDMI 初值锁 + Set→Get round-trip；
 *   并抽样验证 valueFuncMap_ 的 Getter<int64_t> 分派路径：GetValue 对 last_visit_time/size
 *   返回 ValueObject 经 GetLong 取回正确 int64 值（类型错配时 GetLong 失败）。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, legacy_int64_fields_nsdmi_and_roundtrip_014, TestSize.Level0)
{
    Metadata meta;
    // NSDMI 初值锁
    EXPECT_EQ(meta.GetLastVisitTime(), FILE_LAST_VISIT_TIME_DEFAULT);
    EXPECT_EQ(meta.GetLocalAssetSize(), 0);
    EXPECT_EQ(meta.GetCoverPosition(), 0);
    EXPECT_EQ(meta.GetFileSize(), FILE_SIZE_DEFAULT);
    EXPECT_EQ(meta.GetFileDateModified(), FILE_DATE_MODIFIED_DEFAULT);
    EXPECT_EQ(meta.GetFileDateAdded(), FILE_DATE_ADDED_DEFAULT);
    EXPECT_EQ(meta.GetDateTaken(), FILE_DATE_TAKEN_DEFAULT);
    EXPECT_EQ(meta.GetTimePending(), FILE_TIME_PENDING_DEFAULT);

    // Set→Get round-trip
    const int64_t lastVisitTime = 1700000000123LL;
    const int64_t localAssetSize = 987654321LL;
    const int64_t coverPosition = 4096LL;
    const int64_t fileSize = 555666777LL;
    const int64_t dateModified = 1699999999999LL;
    const int64_t dateAdded = 1700000000000LL;
    const int64_t dateTaken = 1700000000001LL;
    const int64_t timePending = 1234567890123LL;
    meta.SetLastVisitTime(lastVisitTime);
    meta.SetLocalAssetSize(localAssetSize);
    meta.SetCoverPosition(coverPosition);
    meta.SetFileSize(fileSize);
    meta.SetFileDateModified(dateModified);
    meta.SetFileDateAdded(dateAdded);
    meta.SetDateTaken(dateTaken);
    meta.SetTimePending(timePending);

    EXPECT_EQ(meta.GetLastVisitTime(), lastVisitTime);
    EXPECT_EQ(meta.GetLocalAssetSize(), localAssetSize);
    EXPECT_EQ(meta.GetCoverPosition(), coverPosition);
    EXPECT_EQ(meta.GetFileSize(), fileSize);
    EXPECT_EQ(meta.GetFileDateModified(), dateModified);
    EXPECT_EQ(meta.GetFileDateAdded(), dateAdded);
    EXPECT_EQ(meta.GetDateTaken(), dateTaken);
    EXPECT_EQ(meta.GetTimePending(), timePending);

    // valueFuncMap_ Getter<int64_t> 分派抽样（类型错配时 GetLong 失败且不写出参）
    NativeRdb::ValueObject lastVisitValue = meta.GetValue(PhotoColumn::PHOTO_LAST_VISIT_TIME);
    int64_t lastVisitResult = -1;
    EXPECT_TRUE(lastVisitValue.GetLong(lastVisitResult));
    EXPECT_EQ(lastVisitResult, lastVisitTime);
    NativeRdb::ValueObject sizeValue = meta.GetValue(CONST_MEDIA_DATA_DB_SIZE);
    int64_t sizeResult = -1;
    EXPECT_TRUE(sizeValue.GetLong(sizeResult));
    EXPECT_EQ(sizeResult, fileSize);
}

/*
 * @tc.name: legacy_string_fields_nsdmi_and_roundtrip_015
 * @tc.desc: LEGACY 清单 string 字段（15 个）访问器一致性：NSDMI 初值锁（detailTime/uri/
 *   filePath/relativePath/name/title/albumName/recyclePath/ownerPackage/album/artist 用
 *   FILE_*_DEFAULT/字面量 ""，mimeType 用 DEFAULT_FILE_MIME_TYPE）+ Set→Get round-trip。
 * @tc.type: FUNC
 */
HWTEST_F(MetadataFieldsGoldenTest, legacy_string_fields_nsdmi_and_roundtrip_015, TestSize.Level0)
{
    Metadata meta;
    // NSDMI 初值锁
    EXPECT_EQ(meta.GetDetailTime(), FILE_DETAIL_TIME_DEFAULT);
    EXPECT_EQ(meta.GetDateYear(), "");
    EXPECT_EQ(meta.GetDateMonth(), "");
    EXPECT_EQ(meta.GetDateDay(), "");
    EXPECT_EQ(meta.GetUri(), URI_DEFAULT);
    EXPECT_EQ(meta.GetFilePath(), FILE_PATH_DEFAULT);
    EXPECT_EQ(meta.GetRelativePath(), FILE_RELATIVE_PATH_DEFAULT);
    EXPECT_EQ(meta.GetFileMimeType(), DEFAULT_FILE_MIME_TYPE);
    EXPECT_EQ(meta.GetFileName(), FILE_NAME_DEFAULT);
    EXPECT_EQ(meta.GetFileTitle(), FILE_TITLE_DEFAULT);
    EXPECT_EQ(meta.GetAlbumName(), FILE_ALBUM_NAME_DEFAULT);
    EXPECT_EQ(meta.GetRecyclePath(), FILE_RECYCLE_PATH_DEFAULT);
    EXPECT_EQ(meta.GetOwnerPackage(), "");
    EXPECT_EQ(meta.GetAlbum(), FILE_ALBUM_NAME_DEFAULT);
    EXPECT_EQ(meta.GetFileArtist(), FILE_ARTIST_DEFAULT);

    // Set→Get round-trip
    meta.SetDetailTime(std::string("20261215T101010"));
    meta.SetDateYear(std::string("2026"));
    meta.SetDateMonth(std::string("2026-12"));
    meta.SetDateDay(std::string("2026-12-15"));
    meta.SetUri(std::string("file://media/1"));
    meta.SetFilePath(std::string("/data/real.jpg"));
    meta.SetRelativePath(std::string("Pictures/"));
    meta.SetFileMimeType(std::string("image/jpeg"));
    meta.SetFileName(std::string("golden.jpg"));
    meta.SetFileTitle(std::string("golden"));
    meta.SetAlbumName(std::string("Camera"));
    meta.SetRecyclePath(std::string("/recycle/golden.jpg"));
    meta.SetOwnerPackage(std::string("com.example.golden"));
    meta.SetAlbum(std::string("MyAlbum"));
    meta.SetFileArtist(std::string("ArtistG"));

    EXPECT_EQ(meta.GetDetailTime(), "20261215T101010");
    EXPECT_EQ(meta.GetDateYear(), "2026");
    EXPECT_EQ(meta.GetDateMonth(), "2026-12");
    EXPECT_EQ(meta.GetDateDay(), "2026-12-15");
    EXPECT_EQ(meta.GetUri(), "file://media/1");
    EXPECT_EQ(meta.GetFilePath(), "/data/real.jpg");
    EXPECT_EQ(meta.GetRelativePath(), "Pictures/");
    EXPECT_EQ(meta.GetFileMimeType(), "image/jpeg");
    EXPECT_EQ(meta.GetFileName(), "golden.jpg");
    EXPECT_EQ(meta.GetFileTitle(), "golden");
    EXPECT_EQ(meta.GetAlbumName(), "Camera");
    EXPECT_EQ(meta.GetRecyclePath(), "/recycle/golden.jpg");
    EXPECT_EQ(meta.GetOwnerPackage(), "com.example.golden");
    EXPECT_EQ(meta.GetAlbum(), "MyAlbum");
    EXPECT_EQ(meta.GetFileArtist(), "ArtistG");
}
} // namespace OHOS::Media
