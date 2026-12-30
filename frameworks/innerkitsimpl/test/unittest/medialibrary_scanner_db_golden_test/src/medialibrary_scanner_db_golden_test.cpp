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

#include "medialibrary_scanner_db_golden_test.h"

/*
 * The function under test is a file-static free function inside
 * media_scanner_db.cpp (internal linkage). The ONLY way to execute the real
 * production function body is to compile it into this translation unit.
 * Dependency set (include dirs / deps / external_deps) mirrors the proven
 * precedent medialibrary_service_report_test, which co-compiles the same
 * media_scanner_db.cpp in a UT target.
 * NOTE: do NOT define MLOG_TAG here; media_scanner_db.cpp defines its own.
 */
#include "media_scanner_db.cpp"

#include <cstdint>
#include <set>
#include <string>

#include "media_values_bucket_utils.h"

using namespace testing::ext;

namespace OHOS::Media {
namespace {
// ---- deterministic fixture constants ----
constexpr int32_t TEST_FILE_ID = 1;
const std::string TEST_FILE_NAME = "IMG_golden_001.jpg";
const std::string TEST_FILE_MIME = "image/jpeg";
constexpr int32_t TEST_MUSIC_MASTER_MODE = 3;
constexpr int32_t TEST_HEIGHT = 4800;
constexpr int32_t TEST_WIDTH = 3200;
constexpr int32_t TEST_ORIENTATION = 90;
constexpr int32_t TEST_EXIF_ROTATE = 270;
constexpr double TEST_LONGITUDE = 116.397128;
constexpr double TEST_LATITUDE = 39.916527;
const std::string TEST_USER_COMMENT = "uc_golden";
const std::string TEST_ALL_EXIF = "{exif:golden}";
const std::string TEST_SHOOTING_MODE = "sm_normal";
const std::string TEST_SHOOTING_MODE_TAG = "sm_tag_normal";
constexpr int64_t TEST_LAST_VISIT_TIME = 1768473000000; // 2026-01-15 10:30:00 UTC(ms)
constexpr int32_t TEST_DYNAMIC_RANGE_TYPE = 2;
constexpr int32_t TEST_HDR_MODE = 1;
constexpr int64_t TEST_COVER_POSITION = 1234567890;
const std::string TEST_FRONT_CAMERA = "front_cam";
const std::string TEST_XT_STYLE_TEMPLATE_NAME = "xt_tpl_42";
constexpr int32_t TEST_XT_STYLE_TEMPLATE_NUMBER = 5;
const std::string TEST_DETAIL_TIME = "2026:01:15 10:30:00";
constexpr int32_t TEST_IS_STYLE_PHOTO = 1;
constexpr int64_t TEST_LOCAL_ASSET_SIZE = 2048;
constexpr int32_t TEST_NEED_THUMBNAIL = 1;
constexpr int32_t TEST_SUBTYPE_NON_ZERO = 2; // != PhotoSubType::MOVING_PHOTO

// member-side decoys for double-source locks (case 007)
const std::string DECOY_FILE_EXTENSION = "png";
constexpr double DECOY_ASPECT_RATIO = 9.9;

// ValueObject out-param sentinels (type-dispatch mismatch detection)
constexpr int32_t INT_SENTINEL = -999999;
constexpr int64_t LONG_SENTINEL = -999999;
double DOUBLE_SENTINEL = -999999.999;
const std::string STRING_SENTINEL = "sentinel_not_touched";

/*
 * Full-field Metadata fixture. PhotoSubType stays 0 (default) and
 * LocalAssetSize is non-zero; conditional segments are varied per case.
 * Longitude/latitude are NOT set here (Has* stays false) so that case 002
 * can lock the PutNull UPDATE semantics; cases that need geo values set
 * them explicitly (SetLongitude/SetLatitude).
 */
Metadata BuildFullMetadata()
{
    Metadata meta;
    meta.SetFileId(TEST_FILE_ID);
    meta.SetFileName(TEST_FILE_NAME);
    meta.SetFileMimeType(TEST_FILE_MIME);
    meta.SetMusicMasterMode(TEST_MUSIC_MASTER_MODE);
    meta.SetFileHeight(TEST_HEIGHT);
    meta.SetFileWidth(TEST_WIDTH);
    meta.SetOrientation(TEST_ORIENTATION);
    meta.SetExifRotate(TEST_EXIF_ROTATE);
    meta.SetUserComment(TEST_USER_COMMENT);
    meta.SetAllExif(TEST_ALL_EXIF);
    meta.SetShootingMode(TEST_SHOOTING_MODE);
    meta.SetShootingModeTag(TEST_SHOOTING_MODE_TAG);
    meta.SetLastVisitTime(TEST_LAST_VISIT_TIME);
    meta.SetDynamicRangeType(TEST_DYNAMIC_RANGE_TYPE);
    meta.SetHdrMode(TEST_HDR_MODE);
    meta.SetCoverPosition(TEST_COVER_POSITION);
    meta.SetFrontCamera(TEST_FRONT_CAMERA);
    meta.SetXtStyleTemplateName(TEST_XT_STYLE_TEMPLATE_NAME);
    meta.SetXtStyleTemplateNumber(TEST_XT_STYLE_TEMPLATE_NUMBER);
    meta.SetDetailTime(TEST_DETAIL_TIME);
    meta.SetIsStylePhoto(TEST_IS_STYLE_PHOTO);
    meta.SetLocalAssetSize(TEST_LOCAL_ASSET_SIZE);
    meta.SetNeedThumbnail(TEST_NEED_THUMBNAIL);
    return meta;
}

// ---- observation point: final ValuesBucket column->value full set ----

std::set<std::string> CollectColumns(const NativeRdb::ValuesBucket &bucket)
{
    std::set<std::string> columns;
    for (const auto &entry : bucket.values_) {
        columns.insert(entry.first);
    }
    return columns;
}

// 24 unconditional columns of SetImageVideoValuesFromMetaDataApi10
std::set<std::string> BaseExpectedColumns()
{
    return {
        PhotoColumn::PHOTO_MEDIA_SUFFIX,
        PhotoColumn::MUSIC_MASTER_MODE,
        PhotoColumn::PHOTO_HEIGHT,
        PhotoColumn::PHOTO_WIDTH,
        PhotoColumn::PHOTO_ASPECT_RATIO,
        PhotoColumn::PHOTO_ORIENTATION,
        PhotoColumn::PHOTO_EXIF_ROTATE,
        PhotoColumn::PHOTO_LONGITUDE,
        PhotoColumn::PHOTO_LATITUDE,
        PhotoColumn::PHOTO_ALL_EXIF,
        PhotoColumn::PHOTO_SHOOTING_MODE,
        PhotoColumn::PHOTO_SHOOTING_MODE_TAG,
        PhotoColumn::PHOTO_LAST_VISIT_TIME,
        PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE,
        PhotoColumn::PHOTO_HDR_MODE,
        PhotoColumn::PHOTO_COVER_POSITION,
        PhotoColumn::PHOTO_FRONT_CAMERA,
        PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME,
        PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER,
        PhotoColumn::PHOTO_DETAIL_TIME,
        PhotoColumn::PHOTO_META_DATE_MODIFIED,
        PhotoColumn::IS_STYLE_PHOTO,
        PhotoColumn::MEDIA_MIME_TYPE,
        PhotoColumn::PHOTO_NEED_THUMBNAIL,
    };
}

void ExpectColumnsExact(const NativeRdb::ValuesBucket &bucket, const std::set<std::string> &expected)
{
    EXPECT_EQ(CollectColumns(bucket), expected);
}

void ExpectAbsent(const NativeRdb::ValuesBucket &bucket, const std::string &column)
{
    NativeRdb::ValueObject valueObject;
    EXPECT_FALSE(bucket.GetObject(column, valueObject)) << "column should be absent: " << column;
}

void ExpectString(const NativeRdb::ValuesBucket &bucket, const std::string &column, const std::string &expected)
{
    std::string actual = STRING_SENTINEL;
    EXPECT_TRUE(MediaValuesBucketUtils::GetString(bucket, column, actual)) << "column: " << column;
    EXPECT_EQ(actual, expected) << "column: " << column;
}

void ExpectInt(const NativeRdb::ValuesBucket &bucket, const std::string &column, int32_t expected)
{
    int32_t actual = INT_SENTINEL;
    EXPECT_TRUE(MediaValuesBucketUtils::GetInt(bucket, column, actual)) << "column: " << column;
    EXPECT_EQ(actual, expected) << "column: " << column;
}

void ExpectLong(const NativeRdb::ValuesBucket &bucket, const std::string &column, int64_t expected)
{
    int64_t actual = LONG_SENTINEL;
    EXPECT_TRUE(MediaValuesBucketUtils::GetLong(bucket, column, actual)) << "column: " << column;
    EXPECT_EQ(actual, expected) << "column: " << column;
}

void ExpectDouble(const NativeRdb::ValuesBucket &bucket, const std::string &column, double expected)
{
    NativeRdb::ValueObject valueObject;
    ASSERT_TRUE(bucket.GetObject(column, valueObject)) << "column: " << column;
    double actual = DOUBLE_SENTINEL;
    EXPECT_TRUE(valueObject.GetDouble(actual)) << "column: " << column;
    EXPECT_DOUBLE_EQ(actual, expected) << "column: " << column;
}

// PutNull semantics lock: column IS present in the bucket with a null
// ValueObject (UPDATE clears the old value; it is not "skip the Put").
void ExpectNullColumn(const NativeRdb::ValuesBucket &bucket, const std::string &column)
{
    NativeRdb::ValueObject valueObject;
    EXPECT_TRUE(bucket.GetObject(column, valueObject)) << "null column should be PRESENT: " << column;
    EXPECT_EQ(valueObject.GetType(), NativeRdb::ValueObject::TYPE_NULL) << "column: " << column;
}

// PHOTO_META_DATE_MODIFIED is UTCTimeMilliSeconds() at call time:
// non-deterministic, locked as "present && > 0".
void ExpectFreshTimestamp(const NativeRdb::ValuesBucket &bucket, const std::string &column)
{
    int64_t actual = LONG_SENTINEL;
    EXPECT_TRUE(MediaValuesBucketUtils::GetLong(bucket, column, actual)) << "column: " << column;
    EXPECT_GT(actual, 0) << "column: " << column;
}
} // namespace

void MediaScannerDbGoldenTest::SetUpTestCase(void) {}
void MediaScannerDbGoldenTest::TearDownTestCase(void) {}
void MediaScannerDbGoldenTest::SetUp(void) {}
void MediaScannerDbGoldenTest::TearDown(void) {}

/*
 * @tc.name: full_field_values_golden_snapshot_001
 * @tc.desc: 全字段有值 Metadata（subtype=0、localAssetSize 非 0、userComment 非空、
 *   skipPhoto=true、isInsert=true）→ bucket 快照：列全集精确等于 24 无条件列 +
 *   PHOTO_USER_COMMENT + LOCAL_ASSET_SIZE（共 26 列，PHOTO_SUBTYPE 不出现）；
 *   每列类型与值逐一锁定；PHOTO_META_DATE_MODIFIED 为当前时间戳，断言存在且 > 0。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, full_field_values_golden_snapshot_001, TestSize.Level0)
{
    Metadata meta = BuildFullMetadata();
    meta.SetLongitude(TEST_LONGITUDE);
    meta.SetLatitude(TEST_LATITUDE);
    NativeRdb::ValuesBucket values;
    SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

    std::set<std::string> expected = BaseExpectedColumns();
    expected.insert(PhotoColumn::PHOTO_USER_COMMENT);
    expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
    ExpectColumnsExact(values, expected);
    ExpectAbsent(values, PhotoColumn::PHOTO_SUBTYPE);

    ExpectString(values, PhotoColumn::PHOTO_MEDIA_SUFFIX, "jpg");
    ExpectInt(values, PhotoColumn::MUSIC_MASTER_MODE, TEST_MUSIC_MASTER_MODE);
    ExpectInt(values, PhotoColumn::PHOTO_HEIGHT, TEST_HEIGHT);
    ExpectInt(values, PhotoColumn::PHOTO_WIDTH, TEST_WIDTH);
    // production rounds: CalculateAspectRatio = round((3200/4800)*1000)/1000 = 0.667
    ExpectDouble(values, PhotoColumn::PHOTO_ASPECT_RATIO, 0.667);
    ExpectInt(values, PhotoColumn::PHOTO_ORIENTATION, TEST_ORIENTATION);
    ExpectInt(values, PhotoColumn::PHOTO_EXIF_ROTATE, TEST_EXIF_ROTATE);
    ExpectDouble(values, PhotoColumn::PHOTO_LONGITUDE, TEST_LONGITUDE);
    ExpectDouble(values, PhotoColumn::PHOTO_LATITUDE, TEST_LATITUDE);
    ExpectString(values, PhotoColumn::PHOTO_USER_COMMENT, TEST_USER_COMMENT);
    ExpectString(values, PhotoColumn::PHOTO_ALL_EXIF, TEST_ALL_EXIF);
    ExpectString(values, PhotoColumn::PHOTO_SHOOTING_MODE, TEST_SHOOTING_MODE);
    ExpectString(values, PhotoColumn::PHOTO_SHOOTING_MODE_TAG, TEST_SHOOTING_MODE_TAG);
    ExpectLong(values, PhotoColumn::PHOTO_LAST_VISIT_TIME, TEST_LAST_VISIT_TIME);
    ExpectInt(values, PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, TEST_DYNAMIC_RANGE_TYPE);
    ExpectInt(values, PhotoColumn::PHOTO_HDR_MODE, TEST_HDR_MODE);
    ExpectLong(values, PhotoColumn::PHOTO_COVER_POSITION, TEST_COVER_POSITION);
    ExpectString(values, PhotoColumn::PHOTO_FRONT_CAMERA, TEST_FRONT_CAMERA);
    ExpectString(values, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, TEST_XT_STYLE_TEMPLATE_NAME);
    ExpectInt(values, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, TEST_XT_STYLE_TEMPLATE_NUMBER);
    ExpectString(values, PhotoColumn::PHOTO_DETAIL_TIME, TEST_DETAIL_TIME);
    ExpectFreshTimestamp(values, PhotoColumn::PHOTO_META_DATE_MODIFIED);
    ExpectInt(values, PhotoColumn::IS_STYLE_PHOTO, TEST_IS_STYLE_PHOTO);
    ExpectString(values, PhotoColumn::MEDIA_MIME_TYPE, TEST_FILE_MIME);
    ExpectLong(values, PhotoColumn::LOCAL_ASSET_SIZE, TEST_LOCAL_ASSET_SIZE);
    ExpectInt(values, PhotoColumn::PHOTO_NEED_THUMBNAIL, TEST_NEED_THUMBNAIL);
}

/*
 * @tc.name: location_absent_put_null_update_semantics_002
 * @tc.desc: 经纬度无值（HasLongitude/HasLatitude false）→ PHOTO_LONGITUDE/
 *   PHOTO_LATITUDE 在 bucket 中且为 null 类型（PutNull 语义：UPDATE 清旧值，
 *   非不 Put）——这是 UPDATE 关键语义，必须锁住；列全集不变（26 列），
 *   其余列不受影响（抽查）。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, location_absent_put_null_update_semantics_002, TestSize.Level0)
{
    Metadata meta = BuildFullMetadata();
    EXPECT_FALSE(meta.HasLongitude());
    EXPECT_FALSE(meta.HasLatitude());

    NativeRdb::ValuesBucket values;
    SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

    ExpectNullColumn(values, PhotoColumn::PHOTO_LONGITUDE);
    ExpectNullColumn(values, PhotoColumn::PHOTO_LATITUDE);

    std::set<std::string> expected = BaseExpectedColumns();
    expected.insert(PhotoColumn::PHOTO_USER_COMMENT);
    expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
    ExpectColumnsExact(values, expected);

    // spot check: other columns keep their values
    ExpectString(values, PhotoColumn::PHOTO_MEDIA_SUFFIX, "jpg");
    ExpectInt(values, PhotoColumn::PHOTO_HEIGHT, TEST_HEIGHT);
    ExpectString(values, PhotoColumn::PHOTO_USER_COMMENT, TEST_USER_COMMENT);
}

/*
 * @tc.name: skip_photo_false_user_comment_not_put_003
 * @tc.desc: skipPhoto=false（isInsert=false 一并覆盖参数两态）：即使 userComment
 *   非空也不 Put → PHOTO_USER_COMMENT 不在 bucket 中；列全集 25 列；其余列不变。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, skip_photo_false_user_comment_not_put_003, TestSize.Level0)
{
    Metadata meta = BuildFullMetadata();

    NativeRdb::ValuesBucket values;
    SetImageVideoValuesFromMetaDataApi10(meta, values, false, false);

    ExpectAbsent(values, PhotoColumn::PHOTO_USER_COMMENT);
    std::set<std::string> expected = BaseExpectedColumns();
    expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
    ExpectColumnsExact(values, expected);

    ExpectString(values, PhotoColumn::PHOTO_MEDIA_SUFFIX, "jpg");
    ExpectLong(values, PhotoColumn::LOCAL_ASSET_SIZE, TEST_LOCAL_ASSET_SIZE);
    ExpectFreshTimestamp(values, PhotoColumn::PHOTO_META_DATE_MODIFIED);
}

/*
 * @tc.name: user_comment_empty_not_put_004
 * @tc.desc: skipPhoto=true 但 userComment 为默认空串 → 不 Put →
 *   PHOTO_USER_COMMENT 不在 bucket 中；列全集 25 列。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, user_comment_empty_not_put_004, TestSize.Level0)
{
    Metadata meta = BuildFullMetadata();
    meta.SetUserComment(std::string(""));
    EXPECT_TRUE(meta.GetUserComment().empty());

    NativeRdb::ValuesBucket values;
    SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

    ExpectAbsent(values, PhotoColumn::PHOTO_USER_COMMENT);
    std::set<std::string> expected = BaseExpectedColumns();
    expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
    ExpectColumnsExact(values, expected);
}

/*
 * @tc.name: photo_subtype_conditional_segment_005
 * @tc.desc: PHOTO_SUBTYPE 条件段：subtype=0 → 不 Put（不在 bucket，25 列）；
 *   subtype 非 0（取 2，非 MOVING_PHOTO，不触发 rectification/dirty 附加列）→
 *   PutInt 且值精确等于 2，列全集 27 列（26 + PHOTO_SUBTYPE）。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, photo_subtype_conditional_segment_005, TestSize.Level0)
{
    // subtype = 0: absent
    {
        Metadata meta = BuildFullMetadata();
        EXPECT_EQ(meta.GetPhotoSubType(), 0);

        NativeRdb::ValuesBucket values;
        SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

        ExpectAbsent(values, PhotoColumn::PHOTO_SUBTYPE);
        std::set<std::string> expected = BaseExpectedColumns();
        expected.insert(PhotoColumn::PHOTO_USER_COMMENT);
        expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
        ExpectColumnsExact(values, expected);
    }

    // subtype = 2 (non-zero, non-MOVING_PHOTO): present with exact value
    {
        Metadata meta = BuildFullMetadata();
        meta.SetPhotoSubType(TEST_SUBTYPE_NON_ZERO);
        EXPECT_EQ(meta.GetPhotoSubType(), TEST_SUBTYPE_NON_ZERO);

        NativeRdb::ValuesBucket values;
        SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

        ExpectInt(values, PhotoColumn::PHOTO_SUBTYPE, TEST_SUBTYPE_NON_ZERO);
        std::set<std::string> expected = BaseExpectedColumns();
        expected.insert(PhotoColumn::PHOTO_USER_COMMENT);
        expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
        expected.insert(PhotoColumn::PHOTO_SUBTYPE);
        ExpectColumnsExact(values, expected);
    }
}

/*
 * @tc.name: local_asset_size_conditional_segment_006
 * @tc.desc: LOCAL_ASSET_SIZE 条件段：localAssetSize=0 → 不 Put（25 列）；
 *   非 0 → PutLong 且值精确等于设定值（26 列）。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, local_asset_size_conditional_segment_006, TestSize.Level0)
{
    // localAssetSize = 0: absent
    {
        Metadata meta = BuildFullMetadata();
        meta.SetLocalAssetSize(static_cast<int64_t>(0));
        EXPECT_EQ(meta.GetLocalAssetSize(), 0);

        NativeRdb::ValuesBucket values;
        SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

        ExpectAbsent(values, PhotoColumn::LOCAL_ASSET_SIZE);
        std::set<std::string> expected = BaseExpectedColumns();
        expected.insert(PhotoColumn::PHOTO_USER_COMMENT);
        ExpectColumnsExact(values, expected);
    }

    // localAssetSize != 0: present with exact value
    {
        Metadata meta = BuildFullMetadata();
        EXPECT_EQ(meta.GetLocalAssetSize(), TEST_LOCAL_ASSET_SIZE);

        NativeRdb::ValuesBucket values;
        SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

        ExpectLong(values, PhotoColumn::LOCAL_ASSET_SIZE, TEST_LOCAL_ASSET_SIZE);
        std::set<std::string> expected = BaseExpectedColumns();
        expected.insert(PhotoColumn::PHOTO_USER_COMMENT);
        expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
        ExpectColumnsExact(values, expected);
    }
}

/*
 * @tc.name: suffix_and_aspect_ratio_double_source_lock_007
 * @tc.desc: 双源特殊锁：PHOTO_MEDIA_SUFFIX 取自
 *   ScannerUtils::GetFileExtension(GetFileName())——即使 fileExt_ 成员被置为
 *   不同值（"png"），bucket 仍为文件名推导的 "jpg"；
 *   PHOTO_ASPECT_RATIO 由 CalculateAspectRatio(height, width) 重算——即使
 *   aspectRatio_ 成员被置为 9.9，bucket 仍为 width/height 重算值。
 *   成员 getter 与 bucket 值的差值本身即锁的判定依据。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, suffix_and_aspect_ratio_double_source_lock_007, TestSize.Level0)
{
    Metadata meta = BuildFullMetadata();
    meta.SetFileExtension(DECOY_FILE_EXTENSION);
    meta.SetFileAspectRatio(DECOY_ASPECT_RATIO);

    // decoy really differs from the expected bucket values
    EXPECT_EQ(meta.GetFileExtension(), DECOY_FILE_EXTENSION);
    EXPECT_DOUBLE_EQ(meta.GetFileAspectRatio(), DECOY_ASPECT_RATIO);

    NativeRdb::ValuesBucket values;
    SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

    // suffix derived from GetFileName(), NOT from the fileExt_ member
    ExpectString(values, PhotoColumn::PHOTO_MEDIA_SUFFIX, "jpg");
    // aspect ratio recomputed from height/width, NOT from the aspectRatio_ member;
    // production rounds: CalculateAspectRatio = round((3200/4800)*1000)/1000 = 0.667
    ExpectDouble(values, PhotoColumn::PHOTO_ASPECT_RATIO, 0.667);
}

/*
 * @tc.name: zero_dimension_aspect_ratio_unsupported_008
 * @tc.desc: 重算特殊边界：height=0 时 PHOTO_HEIGHT=0 照常落桶，
 *   PHOTO_ASPECT_RATIO = MediaFileUtils::CalculateAspectRatio(0, width) =
 *   ASPECT_RATIO_UNSUPPORT(-1)，而非除零/成员值；其余列不受影响。
 * @tc.type: FUNC
 */
HWTEST_F(MediaScannerDbGoldenTest, zero_dimension_aspect_ratio_unsupported_008, TestSize.Level0)
{
    Metadata meta = BuildFullMetadata();
    meta.SetFileHeight(0);
    EXPECT_EQ(meta.GetFileHeight(), 0);

    NativeRdb::ValuesBucket values;
    SetImageVideoValuesFromMetaDataApi10(meta, values, true, true);

    ExpectInt(values, PhotoColumn::PHOTO_HEIGHT, 0);
    ExpectInt(values, PhotoColumn::PHOTO_WIDTH, TEST_WIDTH);
    ExpectDouble(values, PhotoColumn::PHOTO_ASPECT_RATIO, -1.0); // ASPECT_RATIO_UNSUPPORT

    std::set<std::string> expected = BaseExpectedColumns();
    expected.insert(PhotoColumn::PHOTO_USER_COMMENT);
    expected.insert(PhotoColumn::LOCAL_ASSET_SIZE);
    ExpectColumnsExact(values, expected);
}
} // namespace OHOS::Media
