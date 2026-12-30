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

#define MLOG_TAG "PhotosOrmTest"

#include <gtest/gtest.h>
#include <map>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "media_column_type.h"
#include "photos_orm_fields.h"
#include "photos_po.h"
#include "photos_po_writer.h"

using namespace testing::ext;

namespace OHOS::Media {
namespace {
using ORM::MediaColumnType::DataType;
using ORM::PhotosPo;
using ORM::PhotosPoWriter;

/*
 * PHOTOS_COLUMNS 硬编码快照（116 条 = 原 114 条 + livephoto_4d_latest_pair 有意补录 + xt_style_template_number）。
 * 键使用字符串字面量而非列常量，独立于被测代码，防止"用常量断言常量"的循环论证。
 * 新增 Photos 表字段入 photos_orm_fields.h 宏清单后，需同步在此追加快照条目。
 */
const std::map<std::string, DataType> &ExpectedPhotosColumns()
{
    static const std::map<std::string, DataType> expected = {
        {"size", DataType::LONG},
        {"display_name", DataType::STRING},
        {"media_type", DataType::INT},
        {"mime_type", DataType::STRING},
        {"device_name", DataType::STRING},
        {"date_added", DataType::LONG},
        {"date_modified", DataType::LONG},
        {"date_taken", DataType::LONG},
        {"duration", DataType::INT},
        {"is_favorite", DataType::INT},
        {"date_trashed", DataType::LONG},
        {"hidden", DataType::INT},
        {"hidden_time", DataType::LONG},
        {"relative_path", DataType::STRING},
        {"virtual_path", DataType::STRING},
        {"meta_date_modified", DataType::LONG},
        {"orientation", DataType::INT},
        {"height", DataType::INT},
        {"width", DataType::INT},
        {"subtype", DataType::INT},
        {"burst_cover_level", DataType::INT},
        {"burst_key", DataType::STRING},
        {"date_year", DataType::STRING},
        {"date_month", DataType::STRING},
        {"date_day", DataType::STRING},
        {"user_comment", DataType::STRING},
        {"thumb_status", DataType::INT},
        {"sync_status", DataType::INT},
        {"shooting_mode", DataType::STRING},
        {"shooting_mode_tag", DataType::STRING},
        {"dynamic_range_type", DataType::INT},
        {"hdr_mode", DataType::INT},
        {"video_mode", DataType::INT},
        {"front_camera", DataType::STRING},
        {"xt_style_template_name", DataType::STRING},
        {"detail_time", DataType::STRING},
        {"edit_time", DataType::LONG},
        {"original_subtype", DataType::INT},
        {"cover_position", DataType::LONG},
        {"is_rectification_cover", DataType::INT},
        {"exif_rotate", DataType::INT},
        {"moving_photo_effect_mode", DataType::INT},
        {"owner_album_id", DataType::INT},
        {"original_asset_cloud_id", DataType::STRING},
        {"source_path", DataType::STRING},
        {"supported_watermark_type", DataType::INT},
        {"is_style_photo", DataType::INT},
        {"music_master_mode", DataType::INT},
        {"strong_association", DataType::INT},
        {"dirty", DataType::INT},
        {"position", DataType::INT},
        {"cloud_version", DataType::LONG},
        {"lcd_size", DataType::STRING},
        {"thumb_size", DataType::STRING},
        {"supported_deferred_effects", DataType::INT},
        {"deferred_effect_status", DataType::INT},
        {"file_source_type", DataType::INT},
        {"storage_path", DataType::STRING},
        {"lcd_visit_time", DataType::LONG},
        {"thumbnail_ready", DataType::LONG},
        {"time_pending", DataType::LONG},
        {"edit_data_exist", DataType::INT},
        {"package_name", DataType::STRING},
        {"south_device_type", DataType::INT},
        {"unique_id", DataType::STRING},
        {"photo_risk_status", DataType::INT},
        {"lcd_file_size", DataType::INT},
        {"local_asset_size", DataType::LONG},
        {"compression_quality", DataType::INT},
        {"livephoto_4d_latest_pair", DataType::STRING},
        {"livephoto_4d_status", DataType::INT},
        {"is_shared", DataType::INT},
        {"share_owner_info", DataType::STRING},
        {"share_album_owner", DataType::STRING},
        {"share_date_day", DataType::LONG},
        {"share_group", DataType::LONG},
        {"xt_style_template_number", DataType::INT},
        /* ---- 以下为 EXTRA 残留表条目（排除字段 + 无 PO 成员列） ---- */
        {"data", DataType::STRING},
        {"title", DataType::STRING},
        {"owner_package", DataType::STRING},
        {"owner_appid", DataType::STRING},
        {"date_deleted", DataType::LONG},
        {"parent", DataType::INT},
        {"cloud_id", DataType::STRING},
        {"latitude", DataType::DOUBLE},
        {"longitude", DataType::DOUBLE},
        {"camera_shot_key", DataType::STRING},
        {"all_exif", DataType::STRING},
        {"last_visit_time", DataType::LONG},
        {"clean_flag", DataType::INT},
        {"photo_id", DataType::STRING},
        {"photo_quality", DataType::INT},
        {"first_visit_time", DataType::LONG},
        {"deferred_proc_type", DataType::INT},
        {"is_temp", DataType::INT},
        {"ce_available", DataType::INT},
        {"ce_status_code", DataType::INT},
        {"associate_file_id", DataType::INT},
        {"has_cloud_watermark", DataType::INT},
        {"composite_display_status", DataType::INT},
        {"thumbnail_visible", DataType::INT},
        {"metadata_flags", DataType::INT},
        {"check_flag", DataType::INT},
        {"stage_video_task_status", DataType::INT},
        {"is_auto", DataType::INT},
        {"file_id", DataType::INT},
        {"album_cloud_id", DataType::STRING},
        {"lpath", DataType::STRING},
        {"exist_compatible_duplicate", DataType::INT},
        {"attachment_size", DataType::LONG},
        {"local_enhancement_ability", DataType::INT},
        {"local_enhancement_status", DataType::INT},
        {"photo_visibility", DataType::INT},
        {"share_risk_status", DataType::INT},
        {"share_risk_type", DataType::STRING},
        {"c2pa_config_info", DataType::STRING},
    };
    return expected;
}

/*
 * 全字段往返样本表：直接展开 PHOTOS_PO_FIELDS_LIST（77 条）生成，
 * 每条样本 = {列常量, 按 DTYPE 分派的 variant 样本值, ToStringVal 后的预期串}。
 * 样本值分派：INT→42 / LONG→42000 / DOUBLE→4.5 / STRING→"orm_ut_sample"；
 * 预期串与 photos_po_writer.cpp 的 ToStringVal 语义对齐（std::to_string / 直等）。
 */
struct RoundTripSample {
    const std::string col;
    std::variant<int32_t, int64_t, double, std::string> val;
    const std::string expected;
};

#define PHOTOS_ORM_UT_VAL_INT int32_t { 42 }
#define PHOTOS_ORM_UT_VAL_LONG int64_t { 42000 }
#define PHOTOS_ORM_UT_VAL_DOUBLE double { 4.5 }
#define PHOTOS_ORM_UT_VAL_STRING std::string { "orm_ut_sample" }
#define PHOTOS_ORM_UT_EXP_INT "42"
#define PHOTOS_ORM_UT_EXP_LONG "42000"
#define PHOTOS_ORM_UT_EXP_DOUBLE "4.500000"
#define PHOTOS_ORM_UT_EXP_STRING "orm_ut_sample"
#define PHOTOS_ORM_UT_SAMPLE(COL, NAME, CTYPE, DTYPE) \
    {COL, PHOTOS_ORM_UT_VAL_##DTYPE, PHOTOS_ORM_UT_EXP_##DTYPE},

const std::vector<RoundTripSample> &RoundTripSamples()
{
    static const std::vector<RoundTripSample> samples = {
        PHOTOS_PO_FIELDS_LIST(PHOTOS_ORM_UT_SAMPLE)
    };
    return samples;
}
}  // namespace

class MediaLibraryPhotosOrmTest : public testing::Test {
public:
    void SetUp() override {}
    void TearDown() override {}
};

/*
 * @tc.name  PhotosColumnsSnapshot_001
 * @tc.desc  PHOTOS_COLUMNS 键集与 (column, DataType) 全量二元组 == 115 条硬编码快照
 * @tc.type  FUNC
 */
HWTEST_F(MediaLibraryPhotosOrmTest, PhotosColumnsSnapshot_001, TestSize.Level0)
{
    const auto &actual = ORM::MediaColumnType::PHOTOS_COLUMNS;
    const auto &expected = ExpectedPhotosColumns();
    ASSERT_EQ(expected.size(), static_cast<size_t>(116));
    ASSERT_EQ(actual.size(), static_cast<size_t>(116));
    EXPECT_TRUE(actual == expected) << "PHOTOS_COLUMNS differs from hardcoded 116-entry snapshot";
}

/*
 * @tc.name  PhotosColumnsGetColumns_002
 * @tc.desc  GetColumns() 随宏展开补录 livephoto_4d_latest_pair（原类型表缺失修复）
 * @tc.type  FUNC
 */
HWTEST_F(MediaLibraryPhotosOrmTest, PhotosColumnsGetColumns_002, TestSize.Level0)
{
    PhotosPo po;
    PhotosPoWriter writer(po);
    auto columns = writer.GetColumns();
    auto it = columns.find(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR);
    ASSERT_NE(it, columns.end());
    EXPECT_EQ(it->second, DataType::STRING);
    EXPECT_TRUE(columns == ORM::MediaColumnType::PHOTOS_COLUMNS);
}

/*
 * @tc.name  PhotosPoWriterToMap_003
 * @tc.desc  固定 PO 样本下 ToMap(false) 全键输出（宏展开字段 + 排除字段）
 * @tc.type  FUNC
 */
HWTEST_F(MediaLibraryPhotosOrmTest, PhotosPoWriterToMap_003, TestSize.Level0)
{
    PhotosPo po;
    po.size = 100;
    po.displayName = "photo.jpg";
    po.dirty = 1;
    po.localAssetSize = 4096;
    po.compressionQuality = 95;
    po.livePhoto4DPair = "pair";
    po.isShared = 0;
    po.shareDateDay = 20261125;
    po.data = "/data/path";
    po.title = "title";
    po.latitude = 1.5;
    po.longitude = 2.25;
    po.fileId = 7;
    po.cloudId = "cloud-id";

    PhotosPoWriter writer(po);
    auto res = writer.ToMap(false);

    const std::unordered_map<std::string, std::string> expected = {
        {"size", "100"},
        {"display_name", "photo.jpg"},
        {"dirty", "1"},
        {"local_asset_size", "4096"},
        {"compression_quality", "95"},
        {"livephoto_4d_latest_pair", "pair"},
        {"is_shared", "0"},
        {"share_date_day", "20261125"},
        {"data", "/data/path"},
        {"title", "title"},
        {"latitude", "1.5"},
        {"longitude", "2.25"},
        {"file_id", "7"},
        {"cloud_id", "cloud-id"},
    };
    ASSERT_EQ(res.size(), expected.size());
    EXPECT_TRUE(res == expected) << "ToMap(false) full-key output differs from fixed sample";
}

/*
 * @tc.name  PhotosPoWriterSetMemberVariable_004
 * @tc.desc  SetMemberVariable 经 HANDLERS 分派写入宏展开成员；类型不匹配静默丢弃
 * @tc.type  FUNC
 */
HWTEST_F(MediaLibraryPhotosOrmTest, PhotosPoWriterSetMemberVariable_004, TestSize.Level0)
{
    PhotosPo po;
    PhotosPoWriter writer(po);

    int64_t localAssetSize = 2048;
    std::variant<int32_t, int64_t, double, std::string> val = localAssetSize;
    EXPECT_EQ(writer.SetMemberVariable(PhotoColumn::LOCAL_ASSET_SIZE, val), 0);
    EXPECT_TRUE(po.localAssetSize.has_value());
    EXPECT_EQ(po.localAssetSize.value(), static_cast<int64_t>(2048));

    // 现状语义：类型不匹配（LONG 列收到 string）静默丢弃，成员保持原值
    std::variant<int32_t, int64_t, double, std::string> wrongVal = std::string("x");
    EXPECT_EQ(writer.SetMemberVariable(PhotoColumn::LOCAL_ASSET_SIZE, wrongVal), 0);
    ASSERT_TRUE(po.localAssetSize.has_value());
    EXPECT_EQ(po.localAssetSize.value(), static_cast<int64_t>(2048));

    // 未知键落 attributes 兜底
    std::variant<int32_t, int64_t, double, std::string> attrVal = 9;
    EXPECT_EQ(writer.SetMemberVariable("unknown_column", attrVal), 0);
    EXPECT_NE(po.attributes.find("unknown_column"), po.attributes.end());
    EXPECT_EQ(po.attributes.at("unknown_column"), "9");
}

/*
 * @tc.name  PhotosPoWriterRoundTripFullFields_005
 * @tc.desc  宏清单 76 字段表驱动 Set/Get 全字段往返 + 类型不匹配静默丢弃
 * @tc.type  FUNC
 */
HWTEST_F(MediaLibraryPhotosOrmTest, PhotosPoWriterRoundTripFullFields_005, TestSize.Level0)
{
    const auto &samples = RoundTripSamples();
    ASSERT_EQ(samples.size(), static_cast<size_t>(77)) << "sample table must cover all 77 macro-listed fields";

    for (const auto &sample : samples) {
        // 正向往返：SetMemberVariable 写入 → ToMap 取回 → 键存在且字符串化值等于预期
        PhotosPo po;
        PhotosPoWriter writer(po);
        auto val = sample.val;  // SetMemberVariable 形参为非 const 引用
        EXPECT_EQ(writer.SetMemberVariable(sample.col, val), 0) << "set failed: " << sample.col;
        auto res = writer.ToMap(true);
        auto it = res.find(sample.col);
        ASSERT_NE(it, res.end()) << "ToMap missing key after Set: " << sample.col;
        EXPECT_EQ(it->second, sample.expected) << "round-trip value mismatch: " << sample.col;
        ASSERT_EQ(res.size(), static_cast<size_t>(1)) << "unexpected extra keys in ToMap: " << sample.col;

        // 反向：类型不匹配（数值列塞 string / string 列塞 int64）静默丢弃，ToMap 无该键
        PhotosPo wrongPo;
        PhotosPoWriter wrongWriter(wrongPo);
        std::variant<int32_t, int64_t, double, std::string> wrongVal =
            std::holds_alternative<std::string>(sample.val)
                ? std::variant<int32_t, int64_t, double, std::string>(int64_t { 1 })
                : std::variant<int32_t, int64_t, double, std::string>(std::string { "orm_ut_wrong" });
        EXPECT_EQ(wrongWriter.SetMemberVariable(sample.col, wrongVal), 0) << "wrong-type set failed: " << sample.col;
        auto wrongRes = wrongWriter.ToMap(true);
        EXPECT_EQ(wrongRes.find(sample.col), wrongRes.end())
            << "wrong-type value should be silently dropped: " << sample.col;
    }
}
}  // namespace OHOS::Media
