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

#define MLOG_TAG "BackupRestoreGoldenTest"

#include "medialibrary_backup_restore_golden_test.h"

#define private public
#define protected public
#include "backup_const.h"
#include "base_restore.h"
#include "cloud_backup_restore.h"
#undef protected
#undef private

#include <cstdint>
#include <string>

#include "media_column.h"
#include "media_file_utils.h"
#include "media_values_bucket_utils.h"
#include "medialibrary_errno.h"
#include "photo_file_utils.h"
#include "userfile_manager_types.h"

using namespace testing::ext;

namespace OHOS::Media {
namespace {
/*
 * Deterministic fixture constants.
 * TEST_TIME_MS == 2026-01-15 10:30:00 UTC in milliseconds.
 * DETAIL_TIME is a valid PHOTO_DETAIL_TIME_FORMAT ("%%Y:%%m:%%d %%H:%%M:%%S") string
 * consistent with TEST_TIME_MS: ExtractTimeInfo parses it with local mktime,
 * and |TEST_TIME_MS - parsed| == |utc offset| <= 14h < MAX_TIMESTAMP_DIFF(26h),
 * so the "invalid detailTime" recomputation branch is NOT taken on any timezone.
 */
constexpr int64_t TEST_TIME_MS = 1768473000000;
const std::string TEST_DETAIL_TIME = "2026:01:15 10:30:00";
const std::string TEST_DATE_YEAR = "2026";
const std::string TEST_DATE_MONTH = "202601";
const std::string TEST_DATE_DAY = "20260115";
constexpr int64_t TEST_IMAGE_SIZE = 123456;
constexpr int64_t TEST_NEGATIVE_SIZE = -4096;
const std::string TEST_IMAGE_MIME = "image/jpeg";
const std::string TEST_VIDEO_MIME = "video/mp4";
const std::string MISSING_IMAGE_PATH = "/data/test/golden_backup_restore/not_exist/IMG_golden_001.jpg";
const std::string MISSING_IMAGE_NAME = "IMG_golden_001.jpg";
const std::string MISSING_VIDEO_PATH = "/data/test/golden_backup_restore/not_exist/VID_golden_001.mp4";
const std::string MISSING_VIDEO_NAME = "VID_golden_001.mp4";
const std::string SCENE_SENTINEL_COMMENT = "scene_level_comment_sentinel";
const std::string DB_LEVEL_COMMENT = "db_level_user_comment";

/*
 * Minimal concrete BaseRestore. BaseRestore is abstract; every pure virtual is
 * given a no-op body. SetValueFromMetaData itself is NOT overridden, so the
 * production implementation under test is executed.
 */
class TestableBaseRestore : public BaseRestore {
public:
    int32_t Init(const std::string &backupRestorePath, const std::string &upgradePath, bool isUpgrade) override
    {
        (void)backupRestorePath;
        (void)upgradePath;
        (void)isUpgrade;
        return E_OK;
    }

    NativeRdb::ValuesBucket GetInsertValue(const FileInfo &fileInfo, const std::string &newPath,
        int32_t sourceType) override
    {
        (void)fileInfo;
        (void)newPath;
        (void)sourceType;
        return NativeRdb::ValuesBucket();
    }

    void RestorePhoto() override {}
    void RestoreAudio() override {}
    void HandleRestData() override {}
    void AnalyzeSource() override {}

    bool ParseResultSet(const std::shared_ptr<NativeRdb::ResultSet> &resultSet, FileInfo &info,
        std::string dbName) override
    {
        (void)resultSet;
        (void)info;
        (void)dbName;
        return true;
    }

    bool ParseResultSetForAudio(const std::shared_ptr<NativeRdb::ResultSet> &resultSet, FileInfo &info) override
    {
        (void)resultSet;
        (void)info;
        return true;
    }
};

void ExpectStringValue(const NativeRdb::ValuesBucket &value, const std::string &column,
    const std::string &expected)
{
    std::string actual;
    EXPECT_TRUE(MediaValuesBucketUtils::GetString(value, column, actual)) << "column: " << column;
    EXPECT_EQ(actual, expected) << "column: " << column;
}

void ExpectIntValue(const NativeRdb::ValuesBucket &value, const std::string &column, int32_t expected)
{
    int32_t actual = 0;
    EXPECT_TRUE(MediaValuesBucketUtils::GetInt(value, column, actual)) << "column: " << column;
    EXPECT_EQ(actual, expected) << "column: " << column;
}

void ExpectLongValue(const NativeRdb::ValuesBucket &value, const std::string &column, int64_t expected)
{
    int64_t actual = 0;
    EXPECT_TRUE(MediaValuesBucketUtils::GetLong(value, column, actual)) << "column: " << column;
    EXPECT_EQ(actual, expected) << "column: " << column;
}

void ExpectDoubleValue(const NativeRdb::ValuesBucket &value, const std::string &column, double expected)
{
    NativeRdb::ValueObject valueObject;
    double actual = 0.0;
    EXPECT_TRUE(value.GetObject(column, valueObject)) << "column: " << column;
    valueObject.GetDouble(actual);
    EXPECT_DOUBLE_EQ(actual, expected) << "column: " << column;
}

void ExpectColumnAbsent(const NativeRdb::ValuesBucket &value, const std::string &column)
{
    EXPECT_FALSE(value.HasColumn(column)) << "unexpected column present: " << column;
}

/*
 * PHOTO_DATE_ADDED_YEAR/MONTH/DAY are derived from MEDIA_DATE_ADDED through
 * StrCreateTimeByMilliseconds (localtime_noenv_r, device-timezone dependent)
 * + ExtractYearMonthDay. Their expected values cannot be hardcoded portably;
 * instead the input (MEDIA_DATE_ADDED) is locked bit-exact and the derivation
 * is verified as a pure function of that input via the same production utils.
 */
void ExpectDateAddedParts(const NativeRdb::ValuesBucket &value, int64_t expectedDateAddedMs)
{
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_ADDED, expectedDateAddedMs);
    const std::string dateAddedStr = MediaFileUtils::StrCreateTimeByMilliseconds(
        PhotoColumn::PHOTO_DETAIL_TIME_FORMAT, expectedDateAddedMs);
    const auto [expectedYear, expectedMonth, expectedDay] = PhotoFileUtils::ExtractYearMonthDay(dateAddedStr);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_ADDED_YEAR, expectedYear);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_ADDED_MONTH, expectedMonth);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_ADDED_DAY, expectedDay);
}

FileInfo MakeImageInfo()
{
    FileInfo fileInfo;
    fileInfo.filePath = MISSING_IMAGE_PATH;
    fileInfo.displayName = MISSING_IMAGE_NAME;
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE);
    fileInfo.fileSize = TEST_IMAGE_SIZE;
    fileInfo.dateModified = TEST_TIME_MS;
    fileInfo.dateTaken = TEST_TIME_MS;
    fileInfo.detailTime = TEST_DETAIL_TIME;
    return fileInfo;
}

FileInfo MakeVideoInfo()
{
    FileInfo fileInfo;
    fileInfo.filePath = MISSING_VIDEO_PATH;
    fileInfo.displayName = MISSING_VIDEO_NAME;
    fileInfo.fileType = static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO);
    fileInfo.fileSize = 0;
    fileInfo.dateModified = TEST_TIME_MS;
    fileInfo.dateTaken = 0;
    fileInfo.detailTime = TEST_DETAIL_TIME;
    return fileInfo;
}

// Columns written by BaseRestore::SetValueFromMetaData for a normal image
// (fileSize != 0, dateTaken > 0): MEDIA_DATE_TAKEN and PHOTO_SUBTYPE absent.
void ExpectBaseCommonColumns(const NativeRdb::ValuesBucket &value, const FileInfo &fileInfo,
    const std::string &mimeType, const std::string &suffix)
{
    ExpectStringValue(value, MediaColumn::MEDIA_FILE_PATH, fileInfo.filePath);
    ExpectStringValue(value, MediaColumn::MEDIA_MIME_TYPE, mimeType);
    ExpectStringValue(value, PhotoColumn::PHOTO_MEDIA_SUFFIX, suffix);
    ExpectIntValue(value, MediaColumn::MEDIA_TYPE, fileInfo.fileType);
    ExpectStringValue(value, MediaColumn::MEDIA_TITLE, "");
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_MODIFIED, TEST_TIME_MS);
    ExpectIntValue(value, MediaColumn::MEDIA_DURATION, 0);
    ExpectStringValue(value, PhotoColumn::PHOTO_DETAIL_TIME, TEST_DETAIL_TIME);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_YEAR, TEST_DATE_YEAR);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_MONTH, TEST_DATE_MONTH);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_DAY, TEST_DATE_DAY);
    ExpectLongValue(value, MediaColumn::MEDIA_TIME_PENDING, 0);
    ExpectIntValue(value, PhotoColumn::MUSIC_MASTER_MODE, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_HEIGHT, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_WIDTH, 0);
    ExpectDoubleValue(value, PhotoColumn::PHOTO_ASPECT_RATIO, -2.0);
    ExpectDoubleValue(value, PhotoColumn::PHOTO_LONGITUDE, 0.0);
    ExpectDoubleValue(value, PhotoColumn::PHOTO_LATITUDE, 0.0);
    ExpectStringValue(value, PhotoColumn::PHOTO_ALL_EXIF, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_SHOOTING_MODE, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_SHOOTING_MODE_TAG, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_FRONT_CAMERA, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, "-1");
    ExpectIntValue(value, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, -2);
    ExpectIntValue(value, PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_HDR_MODE, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_ORIENTATION, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_EXIF_ROTATE, 0);
    ExpectLongValue(value, PhotoColumn::PHOTO_COVER_POSITION, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_VIDEO_MODE, -1);
    ExpectDateAddedParts(value, TEST_TIME_MS);
}

// Columns never written by either SetValueFromMetaData implementation.
void ExpectCommonAbsentColumns(const NativeRdb::ValuesBucket &value)
{
    ExpectColumnAbsent(value, PhotoColumn::PHOTO_SUBTYPE);
    ExpectColumnAbsent(value, PhotoColumn::PHOTO_DIRTY);
    ExpectColumnAbsent(value, PhotoColumn::PHOTO_CLOUD_ID);
    ExpectColumnAbsent(value, PhotoColumn::PHOTO_BURST_KEY);
    ExpectColumnAbsent(value, PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS);
}
}  // namespace

void BackupRestoreGoldenTest::SetUpTestCase() {}

void BackupRestoreGoldenTest::TearDownTestCase() {}

void BackupRestoreGoldenTest::SetUp() {}

void BackupRestoreGoldenTest::TearDown() {}

/*
 * @tc.name: base_restore_set_value_from_metadata_golden_image_001
 * @tc.desc: Golden snapshot of BaseRestore::SetValueFromMetaData for a normal
 *           image (fileSize != 0, dateTaken > 0, valid detailTime). FillMetadata
 *           fails on the missing file, so every Metadata getter returns its
 *           initial value; the whole fallback-chain output is locked.
 * @tc.type: FUNC
 */
HWTEST_F(BackupRestoreGoldenTest, base_restore_set_value_from_metadata_golden_image_001, TestSize.Level0)
{
    TestableBaseRestore restore;
    FileInfo fileInfo = MakeImageInfo();
    NativeRdb::ValuesBucket value;

    restore.SetValueFromMetaData(fileInfo, value);

    ExpectBaseCommonColumns(value, fileInfo, TEST_IMAGE_MIME, "jpg");
    ExpectLongValue(value, MediaColumn::MEDIA_SIZE, TEST_IMAGE_SIZE);
    ExpectLongValue(value, PhotoColumn::LOCAL_ASSET_SIZE, TEST_IMAGE_SIZE);
    ExpectStringValue(value, PhotoColumn::PHOTO_USER_COMMENT, "");
    // dateTaken > 0: InsertDateTaken is skipped entirely, no MEDIA_DATE_TAKEN column.
    ExpectColumnAbsent(value, MediaColumn::MEDIA_DATE_TAKEN);
    ExpectCommonAbsentColumns(value);

    // FileInfo side effects (also part of the locked behavior).
    EXPECT_EQ(fileInfo.dateAdded, TEST_TIME_MS);
    EXPECT_EQ(fileInfo.dateTaken, TEST_TIME_MS);
    EXPECT_EQ(fileInfo.detailTime, TEST_DETAIL_TIME);
    EXPECT_EQ(fileInfo.orientation, 0);
    EXPECT_EQ(fileInfo.exifRotate, 0);
    EXPECT_EQ(fileInfo.fileSize, TEST_IMAGE_SIZE);
}

/*
 * @tc.name: base_restore_set_value_from_metadata_golden_video_zero_002
 * @tc.desc: Golden snapshot for a video with fileSize == 0 and dateTaken <= 0.
 *           Locks both boundary wings: MEDIA_SIZE falls back to the metadata
 *           size (0) and LOCAL_ASSET_SIZE is NOT written; MEDIA_DATE_TAKEN is
 *           produced by the InsertDateTaken fallback chain (metadata dateTaken
 *           == 0, dateAdded == 0, dateModified == fileInfo.dateModified > 0).
 * @tc.type: FUNC
 */
HWTEST_F(BackupRestoreGoldenTest, base_restore_set_value_from_metadata_golden_video_zero_002, TestSize.Level0)
{
    TestableBaseRestore restore;
    FileInfo fileInfo = MakeVideoInfo();
    NativeRdb::ValuesBucket value;

    restore.SetValueFromMetaData(fileInfo, value);

    ExpectBaseCommonColumns(value, fileInfo, TEST_VIDEO_MIME, "mp4");
    ExpectLongValue(value, MediaColumn::MEDIA_SIZE, 0);
    ExpectColumnAbsent(value, PhotoColumn::LOCAL_ASSET_SIZE);
    ExpectStringValue(value, PhotoColumn::PHOTO_USER_COMMENT, "");
    // InsertDateTaken fallback chain: dateTaken = fileInfo.dateModified.
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_TAKEN, TEST_TIME_MS);
    ExpectCommonAbsentColumns(value);

    // FileInfo side effects of the fallback chain.
    EXPECT_EQ(fileInfo.dateTaken, TEST_TIME_MS);
    EXPECT_EQ(fileInfo.dateAdded, TEST_TIME_MS);
    EXPECT_EQ(fileInfo.fileSize, 0);
}

/*
 * @tc.name: base_restore_set_value_from_metadata_delete_put_override_003
 * @tc.desc: Delete+Put override contract. Scene-level GetInsertValue output is
 *           simulated by pre-seeding sentinel values; SetValueFromMetaData must
 *           Delete+Put MEDIA_DATE_TAKEN (InsertDateTaken) and
 *           PHOTO_USER_COMMENT (InsertUserComment) so the final bucket carries
 *           the metadata-derived value, not the scene sentinel.
 * @tc.type: FUNC
 */
HWTEST_F(BackupRestoreGoldenTest, base_restore_set_value_from_metadata_delete_put_override_003, TestSize.Level0)
{
    TestableBaseRestore restore;
    FileInfo fileInfo = MakeVideoInfo(); // dateTaken == 0 -> InsertDateTaken runs
    fileInfo.userComment = DB_LEVEL_COMMENT;
    NativeRdb::ValuesBucket value;
    value.PutLong(MediaColumn::MEDIA_DATE_TAKEN, 999);
    value.PutString(PhotoColumn::PHOTO_USER_COMMENT, SCENE_SENTINEL_COMMENT);

    restore.SetValueFromMetaData(fileInfo, value);

    ExpectLongValue(value, MediaColumn::MEDIA_DATE_TAKEN, TEST_TIME_MS);
    // fileInfo.userComment is non-empty: InsertUserComment keeps the FileInfo
    // value instead of the (empty) metadata value.
    ExpectStringValue(value, PhotoColumn::PHOTO_USER_COMMENT, DB_LEVEL_COMMENT);
    ExpectLongValue(value, MediaColumn::MEDIA_SIZE, 0);
    ExpectBaseCommonColumns(value, fileInfo, TEST_VIDEO_MIME, "mp4");
}

/*
 * @tc.name: base_restore_set_value_from_metadata_user_comment_priority_004
 * @tc.desc: Fresh bucket with a non-empty fileInfo.userComment: the DB-provided
 *           comment must win over the metadata comment even before the
 *           Delete+Put (InsertUserComment only reads metadata when empty).
 * @tc.type: FUNC
 */
HWTEST_F(BackupRestoreGoldenTest, base_restore_set_value_from_metadata_user_comment_priority_004, TestSize.Level0)
{
    TestableBaseRestore restore;
    FileInfo fileInfo = MakeImageInfo();
    fileInfo.userComment = DB_LEVEL_COMMENT;
    NativeRdb::ValuesBucket value;

    restore.SetValueFromMetaData(fileInfo, value);

    ExpectStringValue(value, PhotoColumn::PHOTO_USER_COMMENT, DB_LEVEL_COMMENT);
    EXPECT_EQ(fileInfo.userComment, DB_LEVEL_COMMENT);
}

/*
 * @tc.name: base_restore_set_value_from_metadata_negative_size_005
 * @tc.desc: Negative fileSize boundary: a non-zero (negative) DB size is
 *           truthfully propagated to both MEDIA_SIZE and LOCAL_ASSET_SIZE.
 * @tc.type: FUNC
 */
HWTEST_F(BackupRestoreGoldenTest, base_restore_set_value_from_metadata_negative_size_005, TestSize.Level0)
{
    TestableBaseRestore restore;
    FileInfo fileInfo = MakeImageInfo();
    fileInfo.fileSize = TEST_NEGATIVE_SIZE;
    NativeRdb::ValuesBucket value;

    restore.SetValueFromMetaData(fileInfo, value);

    ExpectLongValue(value, MediaColumn::MEDIA_SIZE, TEST_NEGATIVE_SIZE);
    ExpectLongValue(value, PhotoColumn::LOCAL_ASSET_SIZE, TEST_NEGATIVE_SIZE);
    EXPECT_EQ(fileInfo.fileSize, TEST_NEGATIVE_SIZE);
}

/*
 * @tc.name: cloud_backup_restore_set_value_from_metadata_golden_image_001
 * @tc.desc: Golden snapshot of CloudBackupRestore::SetValueFromMetaData for a
 *           normal image. Locks the differences vs the base implementation:
 *           no MEDIA_FILE_PATH / MEDIA_TITLE / MEDIA_TYPE / LOCAL_ASSET_SIZE
 *           columns; PHOTO_USER_COMMENT uses the raw metadata value and ignores
 *           fileInfo.userComment; longitude/latitude use the raw metadata
 *           getters (no scene-specific fallback).
 * @tc.type: FUNC
 */
HWTEST_F(BackupRestoreGoldenTest, cloud_backup_restore_set_value_from_metadata_golden_image_001, TestSize.Level0)
{
    auto restore = std::make_unique<CloudBackupRestore>("gallery", "external", CLOUD_BACKUP_RESTORE_ID);
    FileInfo fileInfo = MakeImageInfo();
    fileInfo.userComment = DB_LEVEL_COMMENT; // must be ignored by the cloud version
    fileInfo.firstUpdateTime = TEST_TIME_MS;
    NativeRdb::ValuesBucket value;

    restore->SetValueFromMetaData(fileInfo, value);

    // [size] fileInfo.fileSize > 0 wins.
    ExpectLongValue(value, MediaColumn::MEDIA_SIZE, TEST_IMAGE_SIZE);
    // [time info] all inputs valid: NormalizeTimestamp passthrough, no wall clock.
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_ADDED, TEST_TIME_MS);
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_MODIFIED, TEST_TIME_MS);
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_TAKEN, TEST_TIME_MS);
    ExpectStringValue(value, PhotoColumn::PHOTO_DETAIL_TIME, TEST_DETAIL_TIME);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_YEAR, TEST_DATE_YEAR);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_MONTH, TEST_DATE_MONTH);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_DAY, TEST_DATE_DAY);
    ExpectDateAddedParts(value, TEST_TIME_MS);
    // [metadata info]
    ExpectStringValue(value, MediaColumn::MEDIA_MIME_TYPE, TEST_IMAGE_MIME);
    ExpectStringValue(value, PhotoColumn::PHOTO_MEDIA_SUFFIX, "jpg");
    ExpectIntValue(value, MediaColumn::MEDIA_DURATION, 0);
    ExpectLongValue(value, MediaColumn::MEDIA_TIME_PENDING, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_HEIGHT, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_WIDTH, 0);
    ExpectDoubleValue(value, PhotoColumn::PHOTO_ASPECT_RATIO, -2.0);
    ExpectDoubleValue(value, PhotoColumn::PHOTO_LONGITUDE, 0.0);
    ExpectDoubleValue(value, PhotoColumn::PHOTO_LATITUDE, 0.0);
    ExpectStringValue(value, PhotoColumn::PHOTO_ALL_EXIF, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_SHOOTING_MODE, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_SHOOTING_MODE_TAG, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_FRONT_CAMERA, "");
    ExpectStringValue(value, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, "-1");
    ExpectIntValue(value, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, -2);
    ExpectIntValue(value, PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_HDR_MODE, 0);
    // Cloud version writes the raw metadata comment; fileInfo.userComment is ignored.
    ExpectStringValue(value, PhotoColumn::PHOTO_USER_COMMENT, "");
    ExpectIntValue(value, PhotoColumn::PHOTO_ORIENTATION, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_EXIF_ROTATE, 0);
    ExpectLongValue(value, PhotoColumn::PHOTO_COVER_POSITION, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_VIDEO_MODE, -1);
    // Columns only written by the base version (or by scene GetInsertValue).
    ExpectColumnAbsent(value, MediaColumn::MEDIA_FILE_PATH);
    ExpectColumnAbsent(value, MediaColumn::MEDIA_TITLE);
    ExpectColumnAbsent(value, MediaColumn::MEDIA_TYPE);
    ExpectColumnAbsent(value, PhotoColumn::LOCAL_ASSET_SIZE);
    // Cloud config skip table: MUSIC_MASTER_MODE is never written by the cloud
    // version (configSkipColumns in CloudBackupRestore::SetValueFromMetaData).
    ExpectColumnAbsent(value, PhotoColumn::MUSIC_MASTER_MODE);
    ExpectCommonAbsentColumns(value);

    // fileInfo.userComment must not be modified by the cloud version.
    EXPECT_EQ(fileInfo.userComment, DB_LEVEL_COMMENT);
}

/*
 * @tc.name: cloud_backup_restore_set_value_from_metadata_golden_video_fallback_002
 * @tc.desc: Golden snapshot for a cloud video with fileSize == 0 and
 *           dateTaken == 0. Locks the SetTimeInfo fallback chain:
 *           MEDIA_SIZE falls back to the metadata size (0); MEDIA_DATE_TAKEN
 *           falls back to min(firstUpdateTime, dateModified) via
 *           NormalizeTimestamp; MEDIA_DATE_ADDED / MEDIA_DATE_MODIFIED keep
 *           their valid FileInfo values.
 * @tc.type: FUNC
 */
HWTEST_F(BackupRestoreGoldenTest, cloud_backup_restore_set_value_from_metadata_golden_video_002, TestSize.Level0)
{
    auto restore = std::make_unique<CloudBackupRestore>("gallery", "external", CLOUD_BACKUP_RESTORE_ID);
    FileInfo fileInfo = MakeVideoInfo();
    fileInfo.firstUpdateTime = TEST_TIME_MS;
    NativeRdb::ValuesBucket value;

    restore->SetValueFromMetaData(fileInfo, value);

    ExpectStringValue(value, MediaColumn::MEDIA_MIME_TYPE, TEST_VIDEO_MIME);
    ExpectStringValue(value, PhotoColumn::PHOTO_MEDIA_SUFFIX, "mp4");
    ExpectLongValue(value, MediaColumn::MEDIA_SIZE, 0);
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_ADDED, TEST_TIME_MS);
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_MODIFIED, TEST_TIME_MS);
    // dateTaken == 0 -> NormalizeTimestamp fallback to min(firstUpdateTime, dateModified).
    ExpectLongValue(value, MediaColumn::MEDIA_DATE_TAKEN, TEST_TIME_MS);
    ExpectStringValue(value, PhotoColumn::PHOTO_DETAIL_TIME, TEST_DETAIL_TIME);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_YEAR, TEST_DATE_YEAR);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_MONTH, TEST_DATE_MONTH);
    ExpectStringValue(value, PhotoColumn::PHOTO_DATE_DAY, TEST_DATE_DAY);
    ExpectDateAddedParts(value, TEST_TIME_MS);
    ExpectIntValue(value, MediaColumn::MEDIA_DURATION, 0);
    ExpectIntValue(value, PhotoColumn::PHOTO_VIDEO_MODE, -1);
    ExpectColumnAbsent(value, MediaColumn::MEDIA_FILE_PATH);
    ExpectColumnAbsent(value, PhotoColumn::LOCAL_ASSET_SIZE);
    // Cloud config skip table: MUSIC_MASTER_MODE is never written by the cloud
    // version (configSkipColumns in CloudBackupRestore::SetValueFromMetaData).
    ExpectColumnAbsent(value, PhotoColumn::MUSIC_MASTER_MODE);
    ExpectCommonAbsentColumns(value);

    // SetTimeInfo side effects on FileInfo.
    EXPECT_EQ(fileInfo.dateTaken, TEST_TIME_MS);
    EXPECT_EQ(fileInfo.dateModified, TEST_TIME_MS);
    EXPECT_EQ(fileInfo.firstUpdateTime, TEST_TIME_MS);
    EXPECT_EQ(fileInfo.fileSize, 0);
}
}  // namespace OHOS::Media
