/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "medialibrary_ithumbnail_helper_test.h"

#include <cstdlib>
#include <memory>
#include <thread>

#include <gmock/gmock.h>

#define private public
#include "thumbnail_service.h"
#include "ithumbnail_helper.h"
#include "thumbnail_generate_helper.h"
#include "thumbnail_encoder_contract.h"
#undef private
#include "highlight_column.h"
#include "kvstore.h"
#include "media_file_utils.h"
#include "media_pure_file_utils.h"
#include "media_log.h"
#include "medialibrary_db_const_sqls.h"
#include "medialibrary_kvstore_manager.h"
#include "medialibrary_mocksinglekvstore.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "media_pure_file_utils.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_source_loading.h"
#include "thumbnail_utils.h"
#include "thumb_retry_record.h"
#include "vision_db_sqls.h"
#include "media_upgrade.h"

using namespace std;
using namespace testing;
using namespace testing::ext;
using namespace OHOS;
using namespace OHOS::NativeRdb;

namespace OHOS {
namespace Media {

class MockThumbnailEncoder : public ThumbnailEncoderContract {
public:
    MOCK_METHOD3(Encode, bool(const std::shared_ptr<PixelMap>&, std::vector<uint8_t>&, const EncodeParam&));
};

static shared_ptr<MediaLibraryRdbStore> g_rdbStore = nullptr;
static int64_t g_id;
const string KV_STORE_DIR = "/data/medialibrary/database";
const int64_t DATE_TAKEN_TEST_VALUE = 1756111539577;
// ready 判定下界（枚举态上界 + 安全余量），用于断言 ready 写入值满足时间戳判定契约；
// 引用产品侧常量，保证测试与查询的判定边界一致
const int64_t VALID_READY_TIMESTAMP_MIN = THUMBNAIL_READY_TIMESTAMP_MIN;
const int32_t TEST_PIXELMAP_WIDTH_AND_HEIGHT = 100;
const string TEST_IMAGE_PATH = "/storage/cloud/files/Photo/1/CreateImageThumbnailTest_001.jpg";
const string NO_HDR_NO_ROTATE_IMAGE_PATH = "/storage/cloud/files/Photo/1/NoHdrNoRotate.jpg";
const string HAS_HDR_NO_ROTATE_IMAGE_PATH = "/storage/cloud/files/Photo/1/HasHdrNoRotate.jpg";
const string NO_HDR_HAS_ROTATE_IMAGE_PATH = "/storage/cloud/files/Photo/1/NoHdrHasRotate.jpg";
const string HAS_HDR_HAS_ROTATE_IMAGE_PATH = "/storage/cloud/files/Photo/1/HasHdrHasRotate.jpg";
const string LARGE_IMAGE_PATH = "/data/local/tmp/hdr.jpg";
class TddRdbOpenCallback : public NativeRdb::RdbOpenCallback {
public:
    int OnCreate(NativeRdb::RdbStore &rdbStore) override
    {
        return E_OK;
    }
    int OnUpgrade(NativeRdb::RdbStore &rdbStore, int oldVersion, int newVersion) override
    {
        return E_OK;
    }
};

static void InitRdbStore()
{
    const string dbPath = "/data/test/medialibrary_thumbnail_rdb_utils_test.db";
    NativeRdb::RdbStoreConfig config(dbPath);
    TddRdbOpenCallback openCallback;

    int32_t ret = MediaLibraryUnitTestUtils::InitUnistore(config, 1, openCallback);
    ASSERT_EQ(ret, E_OK);
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    ASSERT_NE(g_rdbStore, nullptr);

    ret = g_rdbStore->ExecuteSql(PhotoUpgrade::CREATE_PHOTO_TABLE);
    ASSERT_EQ(ret, NativeRdb::E_OK);

    ret = g_rdbStore->ExecuteSql(PhotoExtUpgrade::CREATE_PHOTO_EXT_TABLE);
    ASSERT_EQ(ret, NativeRdb::E_OK);

    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_THUMBNAIL_VISIBLE, 0);
    values.PutLong(MediaColumn::MEDIA_DATE_TAKEN, DATE_TAKEN_TEST_VALUE);
    ret = g_rdbStore->Insert(g_id, PhotoColumn::PHOTOS_TABLE, values);
    ASSERT_EQ(ret, NativeRdb::E_OK);
}

static void DeleteRdbStore()
{
    string dropSql = "DROP TABLE IF EXIST " + PhotoColumn::PHOTOS_TABLE + ";";
    int32_t ret = g_rdbStore->ExecuteSql(dropSql);
    MEDIA_INFO_LOG("Drop photos table ret: %{public}d", ret == NativeRdb::E_OK);
    ret = g_rdbStore->ExecuteSql("DROP TABLE IF EXIST " + PhotoExtColumn::PHOTOS_EXT_TABLE + ";");
    MEDIA_INFO_LOG("Drop photos ext table ret: %{public}d", ret == NativeRdb::E_OK);
    MediaLibraryUnitTestUtils::StopUnistore();
}

void MediaLibraryIthumbnailHelperTest::SetUpTestCase(void)
{
    InitRdbStore();
    if (!MediaFileUtils::IsDirExists(KV_STORE_DIR)) {
        bool ret = MediaPureFileUtils::CreateDirectory(KV_STORE_DIR);
        ASSERT_EQ(ret, true);
    }
}

void MediaLibraryIthumbnailHelperTest::TearDownTestCase(void)
{
    DeleteRdbStore();
    MediaLibraryKvStoreManager::GetInstance().CloseAllKvStore();
    if (MediaFileUtils::IsDirExists(KV_STORE_DIR)) {
        bool ret = MediaFileUtils::DeleteDir("/data/medialibrary");
        ASSERT_EQ(ret, true);
    }
}
    
void MediaLibraryIthumbnailHelperTest::SetUp() {}
    
void MediaLibraryIthumbnailHelperTest::TearDown(void) {}

static std::shared_ptr<PixelMap> CreateTestPixelMap(PixelFormat format, bool useDMA)
{
    InitializationOptions opts;
    opts.size.width = TEST_PIXELMAP_WIDTH_AND_HEIGHT;
    opts.size.height = TEST_PIXELMAP_WIDTH_AND_HEIGHT;
    opts.srcPixelFormat = format;
    opts.pixelFormat = format;
    opts.useDMA = useDMA;
    std::shared_ptr<PixelMap> pixelMap = PixelMap::Create(opts);
    return pixelMap;
}

static std::shared_ptr<Picture> CreateTestPicture(std::shared_ptr<PixelMap> pixelMap,
    std::shared_ptr<PixelMap> gainMap)
{
    if (pixelMap == nullptr) {
        return nullptr;
    }

    auto sourcePtr = Picture::Create(pixelMap);
    std::shared_ptr<Picture> picture = std::move(sourcePtr);
    if (gainMap == nullptr) {
        return picture;
    }

    Size gainMapSize = {gainMap->GetWidth(), gainMap->GetHeight()};
    auto auxiliaryPicturePtr = AuxiliaryPicture::Create(gainMap, AuxiliaryPictureType::GAINMAP, gainMapSize);
    std::shared_ptr<AuxiliaryPicture> auxiliaryPicture = std::move(auxiliaryPicturePtr);
    CHECK_AND_RETURN_RET_LOG(auxiliaryPicture != nullptr, nullptr, "Create auxiliaryPicture failed");
    picture->SetAuxiliaryPicture(auxiliaryPicture);
    return picture;
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, TrySaveCurrentPixelMap_test_001, TestSize.Level0)
{
    ThumbnailData data;
    data.id = "test_id";
    data.path = "test_path";
    data.dateModified = "test_date";
    ThumbnailType type = ThumbnailType::LCD;
    ThumbnailWait thumbnailWait(true);
    auto res = thumbnailWait.TrySaveCurrentPixelMap(data, type);
    EXPECT_EQ(res, false);
    type = ThumbnailType::THUMB;
    res = thumbnailWait.TrySaveCurrentPixelMap(data, type);
    EXPECT_EQ(res, false);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, TrySaveCurrentPicture_test_001, TestSize.Level0)
{
    ThumbnailData data;
    data.id = "123";
    data.path = "/path/to/image";
    data.dateModified = "2025-04-14";
    bool isSourceEx = false;
    string tempOutputPath = "/path/to/temp";
    ThumbnailWait thumbnailWait(true);
    auto res = thumbnailWait.TrySaveCurrentPicture(data, isSourceEx, tempOutputPath);
    EXPECT_EQ(res, false);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, UpdateSavedFileMap_test_001, TestSize.Level0)
{
    ThumbnailSyncStatus syncStatus;
    string id = "testId";
    ThumbnailType type = ThumbnailType::THUMB;
    string dateModified = "2025-04-14";
    bool isSourceEx = false;
    syncStatus.latestSavedFileMap_[id + "THM"] = "2025-04-15";
    auto res = syncStatus.UpdateSavedFileMap(id, type, dateModified);
    EXPECT_EQ(res, true);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, TrySavePixelMap_test_001, TestSize.Level0)
{
    ThumbnailData data;
    ThumbnailType type = ThumbnailType::THUMB;
    auto res = IThumbnailHelper::TrySavePixelMap(data, type);
    EXPECT_EQ(res, false);
    data.needCheckWaitStatus = true;
    res = IThumbnailHelper::TrySavePixelMap(data, type);
    EXPECT_EQ(res, false);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, TrySavePicture_test_001, TestSize.Level0)
{
    ThumbnailData data;
    bool isSourceEx = false;
    const string tempOutputPath = "/path/to/temp";
    ThumbnailType type = ThumbnailType::THUMB;
    auto res = IThumbnailHelper::TrySavePicture(data, isSourceEx, tempOutputPath);
    EXPECT_EQ(res, false);
    data.needCheckWaitStatus = true;
    res = IThumbnailHelper::TrySavePicture(data, isSourceEx, tempOutputPath);
    EXPECT_EQ(res, false);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, CacheSuccessState_test_001, TestSize.Level0)
{
    ThumbRdbOpt opts;
    ThumbnailData data;
    data.id = "";
    opts.row = "";
    auto res = IThumbnailHelper::CacheSuccessState(opts, data);
    EXPECT_EQ(res, false);
    data.id = "validId";
    opts.row = "validRow";
    res = IThumbnailHelper::CacheSuccessState(opts, data);
    EXPECT_EQ(res, false);
    opts.store = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    res = IThumbnailHelper::CacheSuccessState(opts, data);
    EXPECT_EQ(res, false);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, StorePicture_test_001, TestSize.Level0)
{
    ThumbnailData data;
    std::shared_ptr<PixelMap> pixelMap = CreateTestPixelMap(PixelFormat::RGBA_8888, false);
    std::shared_ptr<PixelMap> gainMap = CreateTestPixelMap(PixelFormat::RGBA_8888, false);
    std::shared_ptr<Picture> picture = CreateTestPicture(pixelMap, gainMap);
    bool ret = IThumbnailHelper::StorePicture(data, picture, false);
    EXPECT_EQ(ret, false);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, StorePictureLowQuality_test_001, TestSize.Level0)
{
    ThumbnailData data;
    std::shared_ptr<PixelMap> pixelMap = CreateTestPixelMap(PixelFormat::RGBA_8888, false);
    std::shared_ptr<PixelMap> gainMap = CreateTestPixelMap(PixelFormat::RGBA_8888, false);
    std::shared_ptr<Picture> picture = CreateTestPicture(pixelMap, gainMap);
    bool ret = IThumbnailHelper::StorePictureLowQuality(data, picture, false, LCD_UPLOAD_LIMIT_SIZE);
    EXPECT_EQ(ret, false);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, GetLcdDesiredSize_test_001, TestSize.Level0)
{
    ThumbnailData data;
    data.lcdDesiredSize.height = 1080;
    data.lcdDesiredSize.width = 1920;
    data.orientation = 90;
    Size ret = IThumbnailHelper::GetLcdDesiredSize(data, true);
    bool res = ret.width == data.lcdDesiredSize.width && ret.height == data.lcdDesiredSize.height;
    EXPECT_EQ(res, true);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, CreateLowQulityLcd_test_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_001");
    ThumbRdbOpt opts;
    ThumbnailData data;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    data.id = std::to_string(g_id);
    data.createLowQulityLcd = true;
    data.path = NO_HDR_NO_ROTATE_IMAGE_PATH;
    data.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;

    MediaFileUtils::DeleteDir(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaPureFileUtils::CreateDirectory(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaFileUtils::CopyFileUtil(LARGE_IMAGE_PATH, GetThumbnailPath(data.path, THUMBNAIL_LCD_SUFFIX));
    
    bool ret = IThumbnailHelper::DoCreateLcd(opts, data);
    EXPECT_EQ(ret, true);
    size_t size;
    ret = ThumbnailFileUtils::GetThumbFileSize(data, ThumbnailType::LCD, size);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(size < LCD_UPLOAD_LIMIT_SIZE, true);
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_001 end");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, CreateLowQulityLcd_test_002, TestSize.Level0)
{
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_002");
    ThumbRdbOpt opts;
    ThumbnailData data;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    data.id = std::to_string(g_id);
    data.createLowQulityLcd = true;
    data.path = NO_HDR_HAS_ROTATE_IMAGE_PATH;
    data.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    data.orientation = 90;
    data.exifRotate = 6;
    data.mediaType = MediaType::MEDIA_TYPE_IMAGE;

    MediaFileUtils::DeleteDir(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaPureFileUtils::CreateDirectory(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaFileUtils::CopyFileUtil(LARGE_IMAGE_PATH, GetThumbnailPath(data.path, THUMBNAIL_LCD_SUFFIX));
    MediaPureFileUtils::CreateDirectory(ThumbnailFileUtils::GetThumbExDir(data));
    MediaFileUtils::CopyFileUtil(LARGE_IMAGE_PATH, GetThumbnailPath(data.path, THUMBNAIL_LCD_EX_SUFFIX));
    
    bool ret = IThumbnailHelper::DoCreateLcd(opts, data);
    EXPECT_EQ(ret, true);
    size_t size;
    ret = ThumbnailFileUtils::GetThumbFileSize(data, ThumbnailType::LCD, size);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(size < LCD_UPLOAD_LIMIT_SIZE, true);
    ret = ThumbnailFileUtils::GetThumbFileSize(data, ThumbnailType::LCD_EX, size);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(size < LCD_UPLOAD_LIMIT_SIZE, true);
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_002 end");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, CreateLowQulityLcd_test_003, TestSize.Level0)
{
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_003");
    ThumbRdbOpt opts;
    ThumbnailData data;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    data.id = std::to_string(g_id);
    data.createLowQulityLcd = true;
    data.path = HAS_HDR_NO_ROTATE_IMAGE_PATH;
    data.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    data.loaderOpts.isHdr = true;

    MediaFileUtils::DeleteDir(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaPureFileUtils::CreateDirectory(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaFileUtils::CopyFileUtil(LARGE_IMAGE_PATH, GetThumbnailPath(data.path, THUMBNAIL_LCD_SUFFIX));
    
    bool ret = IThumbnailHelper::DoCreateLcd(opts, data);
    EXPECT_EQ(ret, true);
    size_t size;
    ret = ThumbnailFileUtils::GetThumbFileSize(data, ThumbnailType::LCD, size);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(size < LCD_UPLOAD_LIMIT_SIZE, true);
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_003 end");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, CreateLowQulityLcd_test_004, TestSize.Level0)
{
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_004");
    ThumbRdbOpt opts;
    ThumbnailData data;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    data.id = std::to_string(g_id);
    data.createLowQulityLcd = true;
    data.path = HAS_HDR_HAS_ROTATE_IMAGE_PATH;
    data.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    data.orientation = 90;
    data.exifRotate = 6;
    data.mediaType = MediaType::MEDIA_TYPE_IMAGE;
    data.loaderOpts.isHdr = true;

    MediaFileUtils::DeleteDir(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaPureFileUtils::CreateDirectory(ThumbnailFileUtils::GetThumbnailDir(data));
    MediaFileUtils::CopyFileUtil(LARGE_IMAGE_PATH, GetThumbnailPath(data.path, THUMBNAIL_LCD_SUFFIX));
    MediaPureFileUtils::CreateDirectory(ThumbnailFileUtils::GetThumbExDir(data));
    MediaFileUtils::CopyFileUtil(LARGE_IMAGE_PATH, GetThumbnailPath(data.path, THUMBNAIL_LCD_EX_SUFFIX));
    
    bool ret = IThumbnailHelper::DoCreateLcd(opts, data);
    EXPECT_EQ(ret, true);
    size_t size;
    ret = ThumbnailFileUtils::GetThumbFileSize(data, ThumbnailType::LCD, size);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(size < LCD_UPLOAD_LIMIT_SIZE, true);
    ret = ThumbnailFileUtils::GetThumbFileSize(data, ThumbnailType::LCD_EX, size);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(size < LCD_UPLOAD_LIMIT_SIZE, true);
    MEDIA_INFO_LOG("CreateLowQulityLcd_test_004 end");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, DoCreateLcd_test_001, TestSize.Level0)
{
    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    opts.row = "lcd_fail_mark";

    ThumbnailData data;
    data.id = "lcd_fail_mark";
    data.path = "/nonexistent/fail.jpg";

    bool ret = IThumbnailHelper::DoCreateLcd(opts, data);
    EXPECT_EQ(ret, false);

    ValueObject vo;
    bool has = data.rdbUpdateCache.GetObject(PhotoColumn::PHOTO_LCD_VISIT_TIME, vo);
    EXPECT_EQ(has, true);
    int64_t val;
    vo.GetLong(val);
    EXPECT_EQ(val, static_cast<int64_t>(LcdReady::GENERATE_LCD_FAILED));
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, DoCreateLcdRetryRecord_test_001, TestSize.Level0)
{
    const string retryFile = "/data/test/thumb_retry_record_itest_lcd.xml";
    (void)system(("rm -f " + retryFile).c_str());
    auto retryRecord = make_shared<ThumbRetryRecord>(retryFile);
    ASSERT_TRUE(IThumbnailHelper::SetRetryRecord(retryRecord));

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    opts.row = "9001";

    ThumbnailData data;
    data.id = "9001";
    data.path = "/nonexistent/fail.jpg";

    bool ret = IThumbnailHelper::DoCreateLcd(opts, data);
    EXPECT_EQ(ret, false);

    // 默认策略失败时应入重试队列
    EXPECT_EQ(retryRecord->Size(), 1);
    auto records = retryRecord->GetRecords(0);
    ASSERT_EQ(records.size(), 1);
    EXPECT_EQ(records[0].id, "9001");
    EXPECT_EQ(records[0].type, RetryType::LCD);

    retryRecord->Remove("9001", RetryType::LCD);
    EXPECT_EQ(retryRecord->Size(), 0);

    // 恢复全局注入，避免影响后续用例
    IThumbnailHelper::SetRetryRecord(make_shared<ThumbRetryRecord>(retryFile));
    (void)system(("rm -f " + retryFile).c_str());
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, DoCreateThumbnailRetryRecord_test_001, TestSize.Level0)
{
    const string retryFile = "/data/test/thumb_retry_record_itest_thumb.xml";
    (void)system(("rm -f " + retryFile).c_str());
    auto retryRecord = make_shared<ThumbRetryRecord>(retryFile);
    ASSERT_TRUE(IThumbnailHelper::SetRetryRecord(retryRecord));

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    opts.row = "9002";

    ThumbnailData data;
    data.id = "9002";
    data.path = "/nonexistent/fail.jpg";

    bool ret = IThumbnailHelper::DoCreateThumbnail(opts, data);
    EXPECT_EQ(ret, false);

    // 失败态写 cache 且入重试队列
    ValueObject vo;
    bool has = data.rdbUpdateCache.GetObject(PhotoColumn::PHOTO_THUMBNAIL_READY, vo);
    EXPECT_EQ(has, true);
    int64_t val;
    vo.GetLong(val);
    EXPECT_EQ(val, static_cast<int64_t>(ThumbnailReady::GENERATE_THUMB_RETRY));

    EXPECT_EQ(retryRecord->Size(), 1);
    auto records = retryRecord->GetRecords(0);
    ASSERT_EQ(records.size(), 1);
    EXPECT_EQ(records[0].id, "9002");
    EXPECT_EQ(records[0].type, RetryType::THUMB);

    retryRecord->Remove("9002", RetryType::THUMB);
    EXPECT_EQ(retryRecord->Size(), 0);

    IThumbnailHelper::SetRetryRecord(make_shared<ThumbRetryRecord>(retryFile));
    (void)system(("rm -f " + retryFile).c_str());
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, CacheLcdInfo_test_001, TestSize.Level0)
{
    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;

    ThumbnailData data;
    auto res = ThumbnailUtils::CacheLcdInfo(opts, data);
    EXPECT_EQ(res, true);

    ValueObject vo;
    bool has = data.rdbUpdateCache.GetObject(PhotoColumn::PHOTO_LCD_VISIT_TIME, vo);
    EXPECT_EQ(has, true);
    int64_t val;
    vo.GetLong(val);
    EXPECT_EQ(val, static_cast<int64_t>(LcdReady::GENERATE_LCD_COMPLETED));
    EXPECT_NE(val, static_cast<int64_t>(LcdReady::GENERATE_LCD_FAILED));
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, QueryNoAstcInfos_test_001, TestSize.Level0)
{
    // 插入应该被挑出的记录（thumb_ready=0）
    ValuesBucket v0;
    v0.PutString(CONST_MEDIA_DATA_DB_FILE_PATH, "/test/pick_thumb_0.jpg");
    v0.PutLong(PhotoColumn::PHOTO_THUMBNAIL_READY, 0);
    v0.PutInt(PhotoColumn::PHOTO_SYNC_STATUS, static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE));
    v0.PutInt(PhotoColumn::PHOTO_CLEAN_FLAG, static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN));
    v0.PutInt(MediaColumn::MEDIA_TIME_PENDING, 0);
    v0.PutInt(PhotoColumn::PHOTO_IS_TEMP, 0);
    v0.PutInt(PhotoColumn::PHOTO_POSITION, 1);
    int64_t pickRow = 0;
    g_rdbStore->Insert(pickRow, PhotoColumn::PHOTOS_TABLE, v0);

    // 插入不应该被挑出的记录（thumb_ready=2）
    ValuesBucket v;
    v.PutString(CONST_MEDIA_DATA_DB_FILE_PATH, "/test/skip_thumb_retry.jpg");
    v.PutLong(PhotoColumn::PHOTO_THUMBNAIL_READY,
        static_cast<int64_t>(ThumbnailReady::GENERATE_THUMB_RETRY));
    v.PutInt(PhotoColumn::PHOTO_SYNC_STATUS, static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE));
    v.PutInt(PhotoColumn::PHOTO_CLEAN_FLAG, static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN));
    v.PutInt(MediaColumn::MEDIA_TIME_PENDING, 0);
    v.PutInt(PhotoColumn::PHOTO_IS_TEMP, 0);
    v.PutInt(PhotoColumn::PHOTO_POSITION, 1);
    int64_t skipRow = 0;
    g_rdbStore->Insert(skipRow, PhotoColumn::PHOTOS_TABLE, v);

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    vector<ThumbnailData> infos;
    int err = 0;
    ThumbnailUtils::QueryNoAstcInfos(opts, infos, err);

    set<string> foundIds;
    for (auto &item : infos) foundIds.insert(item.id);
    EXPECT_EQ(foundIds.count(to_string(pickRow)), 1);
    EXPECT_EQ(foundIds.count(to_string(skipRow)), 0);

    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE +
        " WHERE file_id IN (" + to_string(pickRow) + "," + to_string(skipRow) + ");");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, QueryNoLcdInfos_test_001, TestSize.Level0)
{
    // 插入应该被挑出的记录（lcd_visit_time=0）
    ValuesBucket v0;
    v0.PutString(CONST_MEDIA_DATA_DB_FILE_PATH, "/test/pick_lcd_0.jpg");
    v0.PutLong(PhotoColumn::PHOTO_LCD_VISIT_TIME, 0);
    v0.PutInt(PhotoColumn::PHOTO_SYNC_STATUS, static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE));
    v0.PutInt(PhotoColumn::PHOTO_CLEAN_FLAG, static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN));
    v0.PutInt(MediaColumn::MEDIA_TIME_PENDING, 0);
    v0.PutInt(PhotoColumn::PHOTO_IS_TEMP, 0);
    v0.PutInt(PhotoColumn::PHOTO_POSITION, 1);
    int64_t pickRow = 0;
    g_rdbStore->Insert(pickRow, PhotoColumn::PHOTOS_TABLE, v0);

    // 插入不应该被挑出的记录（lcd_visit_time=1）
    ValuesBucket v;
    v.PutString(CONST_MEDIA_DATA_DB_FILE_PATH, "/test/skip_lcd_failed.jpg");
    v.PutLong(PhotoColumn::PHOTO_LCD_VISIT_TIME,
        static_cast<int64_t>(LcdReady::GENERATE_LCD_FAILED));
    v.PutInt(PhotoColumn::PHOTO_SYNC_STATUS, static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE));
    v.PutInt(PhotoColumn::PHOTO_CLEAN_FLAG, static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN));
    v.PutInt(MediaColumn::MEDIA_TIME_PENDING, 0);
    v.PutInt(PhotoColumn::PHOTO_IS_TEMP, 0);
    v.PutInt(PhotoColumn::PHOTO_POSITION, 1);
    int64_t skipRow = 0;
    g_rdbStore->Insert(skipRow, PhotoColumn::PHOTOS_TABLE, v);

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    vector<ThumbnailData> infos;
    int err = 0;
    ThumbnailUtils::QueryNoLcdInfos(opts, infos, err);

    set<string> foundIds;
    for (auto &item : infos) foundIds.insert(item.id);
    EXPECT_EQ(foundIds.count(to_string(pickRow)), 1);
    EXPECT_EQ(foundIds.count(to_string(skipRow)), 0);

    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE +
        " WHERE file_id IN (" + to_string(pickRow) + "," + to_string(skipRow) + ");");
}

static void InsertAstcUpgradeRow(int64_t &rowId, const string &path, int visible,
    int64_t ready = VALID_READY_TIMESTAMP_MIN)
{
    ValuesBucket v;
    v.PutString(CONST_MEDIA_DATA_DB_FILE_PATH, path);
    v.PutLong(PhotoColumn::PHOTO_THUMBNAIL_READY, ready);
    v.PutInt(PhotoColumn::PHOTO_THUMBNAIL_VISIBLE, visible);
    v.PutInt(PhotoColumn::PHOTO_SYNC_STATUS, static_cast<int32_t>(SyncStatusType::TYPE_VISIBLE));
    v.PutInt(PhotoColumn::PHOTO_CLEAN_FLAG, static_cast<int32_t>(CleanType::TYPE_NOT_CLEAN));
    v.PutInt(MediaColumn::MEDIA_TIME_PENDING, 0);
    v.PutInt(PhotoColumn::PHOTO_IS_TEMP, 0);
    v.PutInt(PhotoColumn::PHOTO_POSITION, 1);
    rowId = 0;
    g_rdbStore->Insert(rowId, PhotoColumn::PHOTOS_TABLE, v);
}

// photo_ext 行按需 upsert 建（photo_id 主键），用 upsert 语义保证幂等
static void SetPhotoExtThumbAstcState(int64_t fileId, ThumbAstcState thumbAstc)
{
    const string state = to_string(static_cast<int32_t>(thumbAstc));
    g_rdbStore->ExecuteSql("INSERT INTO " + PhotoExtColumn::PHOTOS_EXT_TABLE + "(" + PhotoExtColumn::PHOTO_ID +
        ", " + PhotoExtColumn::THUMB_ASTC + ") VALUES (" + to_string(fileId) + ", " + state +
        ") ON CONFLICT(" + PhotoExtColumn::PHOTO_ID + ") DO UPDATE SET " +
        PhotoExtColumn::THUMB_ASTC + " = " + state + ";");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, QueryAstc6x6UpgradeInfos_test_001, TestSize.Level0)
{
    // 应被挑出：photo_ext 登记 4*4 已生成（待升级）
    int64_t pickRow = 0;
    InsertAstcUpgradeRow(pickRow, "/test/upgrade_pick.jpg", 1);
    SetPhotoExtThumbAstcState(pickRow, ThumbAstcState::THUMB_4X4_GENERATED);

    // 不应被挑出：状态为 6*6 成功（终态）
    int64_t successRow = 0;
    InsertAstcUpgradeRow(successRow, "/test/upgrade_skip_success.jpg", 1);
    SetPhotoExtThumbAstcState(successRow, ThumbAstcState::ASTC_6X6_GENERATED);
    // 不应被挑出：状态为 6*6 失败（属重试集，由 QueryAstc6x6RetryInfos 处理）
    int64_t failedRow = 0;
    InsertAstcUpgradeRow(failedRow, "/test/upgrade_skip_failed.jpg", 1);
    SetPhotoExtThumbAstcState(failedRow, ThumbAstcState::ASTC_6X6_FAILED);
    // 不应被挑出：photo_ext 无行（未生成过 4*4，存量照片不参与升级）
    int64_t noRow = 0;
    InsertAstcUpgradeRow(noRow, "/test/upgrade_skip_norow.jpg", 1);
    // 不应被挑出：photo_ext 有行但为默认值 0（未生成 4*4）
    int64_t defaultStateRow = 0;
    InsertAstcUpgradeRow(defaultStateRow, "/test/upgrade_skip_default.jpg", 1);
    SetPhotoExtThumbAstcState(defaultStateRow, ThumbAstcState::DEFAULT);
    // 不应被挑出：登记待升级但 Photos visible=0（两步查询的 Photos 侧过滤）
    int64_t skipInvisibleRow = 0;
    InsertAstcUpgradeRow(skipInvisibleRow, "/test/upgrade_skip_invisible.jpg", 0);
    SetPhotoExtThumbAstcState(skipInvisibleRow, ThumbAstcState::THUMB_4X4_GENERATED);

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    vector<ThumbnailData> infos;
    int err = 0;
    bool ret = ThumbnailUtils::QueryAstc6x6UpgradeInfos(opts, infos, err);
    EXPECT_EQ(ret, true);

    set<string> foundIds;
    for (auto &item : infos) foundIds.insert(item.id);
    EXPECT_EQ(foundIds.count(to_string(pickRow)), 1);
    EXPECT_EQ(foundIds.count(to_string(successRow)), 0);
    EXPECT_EQ(foundIds.count(to_string(failedRow)), 0);
    EXPECT_EQ(foundIds.count(to_string(noRow)), 0);
    EXPECT_EQ(foundIds.count(to_string(defaultStateRow)), 0);
    EXPECT_EQ(foundIds.count(to_string(skipInvisibleRow)), 0);

    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE +
        " WHERE file_id IN (" + to_string(pickRow) + "," + to_string(successRow) + "," +
        to_string(failedRow) + "," + to_string(noRow) + "," + to_string(defaultStateRow) + "," +
        to_string(skipInvisibleRow)  + ");");
    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoExtColumn::PHOTOS_EXT_TABLE + " WHERE " +
        PhotoExtColumn::PHOTO_ID + " IN (" + to_string(pickRow) + "," + to_string(successRow) + "," +
        to_string(failedRow) + "," + to_string(defaultStateRow) + "," + to_string(skipInvisibleRow) + ");");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, QueryAstc6x6UpgradeInfos_shrink_001, TestSize.Level0)
{
    // 状态字段即进度：写终态后待升级集合收缩，再次查询不再出现（无游标语义）
    int64_t row1 = 0;
    InsertAstcUpgradeRow(row1, "/test/upgrade_shrink_1.jpg", 1);
    SetPhotoExtThumbAstcState(row1, ThumbAstcState::THUMB_4X4_GENERATED);
    int64_t row2 = 0;
    InsertAstcUpgradeRow(row2, "/test/upgrade_shrink_2.jpg", 1);
    SetPhotoExtThumbAstcState(row2, ThumbAstcState::THUMB_4X4_GENERATED);
    int64_t row3 = 0;
    InsertAstcUpgradeRow(row3, "/test/upgrade_shrink_3.jpg", 1);
    SetPhotoExtThumbAstcState(row3, ThumbAstcState::THUMB_4X4_GENERATED);

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    vector<ThumbnailData> infos;
    int err = 0;
    bool ret = ThumbnailUtils::QueryAstc6x6UpgradeInfos(opts, infos, err);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(infos.size(), static_cast<size_t>(3));

    // 终态写回走 StoreThumbnailSizeWithThumbAstc 合并 upsert（依赖真实照片桶路径，由设备/CI 覆盖）；
    // 此处直接写终态模拟收缩
    SetPhotoExtThumbAstcState(row1, ThumbAstcState::ASTC_6X6_GENERATED);
    SetPhotoExtThumbAstcState(row2, ThumbAstcState::ASTC_6X6_FAILED);

    infos.clear();
    ret = ThumbnailUtils::QueryAstc6x6UpgradeInfos(opts, infos, err);
    EXPECT_EQ(ret, true);
    set<string> foundIds;
    for (auto &item : infos) foundIds.insert(item.id);
    EXPECT_EQ(foundIds.size(), static_cast<size_t>(1));
    EXPECT_EQ(foundIds.count(to_string(row3)), 1);

    // 4*4 登记走 CacheThumbDbState 的合并 upsert（StoreThumbnailSizeWithThumbAstc，依赖真实
    // 照片桶路径，由设备/CI 覆盖）；此处直接登记验证状态 1 参与下一轮查询
    int64_t row4 = 0;
    InsertAstcUpgradeRow(row4, "/test/upgrade_shrink_4.jpg", 1);
    SetPhotoExtThumbAstcState(row4, ThumbAstcState::THUMB_4X4_GENERATED);
    infos.clear();
    ret = ThumbnailUtils::QueryAstc6x6UpgradeInfos(opts, infos, err);
    EXPECT_EQ(ret, true);
    foundIds.clear();
    for (auto &item : infos) foundIds.insert(item.id);
    EXPECT_EQ(foundIds.count(to_string(row4)), 1);

    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE +
        " WHERE file_id IN (" + to_string(row1) + "," + to_string(row2) + "," + to_string(row3) + "," +
        to_string(row4) + ");");
    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoExtColumn::PHOTOS_EXT_TABLE + " WHERE " +
        PhotoExtColumn::PHOTO_ID + " IN (" + to_string(row1) + "," + to_string(row2) +
        "," + to_string(row3) + "," + to_string(row4) + ");");
}

// 6*6 失败重试集挑选语义：仅挑出 thumb_astc=-1 且 thumbnail_ready 为时间戳（4*4 就绪）的记录
HWTEST_F(MediaLibraryIthumbnailHelperTest, QueryAstc6x6RetryInfos_test_001, TestSize.Level0)
{
    // 应挑出：6*6 失败（-1）且 4*4 就绪（ready 为时间戳）
    int64_t pickRow = 0;
    InsertAstcUpgradeRow(pickRow, "/test/retry_pick.jpg", 1);
    SetPhotoExtThumbAstcState(pickRow, ThumbAstcState::ASTC_6X6_FAILED);

    // 不应挑出：-1 但 ready 为枚举态（0 未生成 / 3 枚举完成 / 8 待重建 astc，均非时间戳）
    int64_t skipReadyRows[3] = { 0, 0, 0 };
    InsertAstcUpgradeRow(skipReadyRows[0], "/test/retry_skip_ready0.jpg", 1,
        static_cast<int64_t>(ThumbnailReady::GENERATE_THUMB_LATER));
    InsertAstcUpgradeRow(skipReadyRows[1], "/test/retry_skip_ready3.jpg", 1,
        static_cast<int64_t>(ThumbnailReady::GENERATE_THUMB_COMPLETED));
    InsertAstcUpgradeRow(skipReadyRows[2], "/test/retry_skip_ready8.jpg", 1,
        static_cast<int64_t>(ThumbnailReady::THUMB_NEED_REGENERATE_ASTC));
    for (int64_t row : skipReadyRows) {
        SetPhotoExtThumbAstcState(row, ThumbAstcState::ASTC_6X6_FAILED);
    }
    // 不应挑出：待升级（1）属静默升级集而非重试集
    int64_t pendingRow = 0;
    InsertAstcUpgradeRow(pendingRow, "/test/retry_skip_pending.jpg", 1);
    SetPhotoExtThumbAstcState(pendingRow, ThumbAstcState::THUMB_4X4_GENERATED);
    // 不应挑出：-1 但 Photos visible=0（两步查询的 Photos 侧过滤）
    int64_t invisibleRow = 0;
    InsertAstcUpgradeRow(invisibleRow, "/test/retry_skip_invisible.jpg", 0);
    SetPhotoExtThumbAstcState(invisibleRow, ThumbAstcState::ASTC_6X6_FAILED);
    // 不应挑出：photo_ext 无行（未生成过 4*4）
    int64_t noRow = 0;
    InsertAstcUpgradeRow(noRow, "/test/retry_skip_norow.jpg", 1);

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    vector<ThumbnailData> infos;
    int err = 0;
    int64_t lastFileId = 0;
    bool ret = ThumbnailUtils::QueryAstc6x6RetryInfos(opts, infos, err, 0, 0, lastFileId);
    EXPECT_EQ(ret, true);

    set<string> foundIds;
    for (auto &item : infos) foundIds.insert(item.id);
    EXPECT_EQ(foundIds.count(to_string(pickRow)), 1);
    EXPECT_EQ(foundIds.count(to_string(skipReadyRows[0])), 0);
    EXPECT_EQ(foundIds.count(to_string(skipReadyRows[1])), 0);
    EXPECT_EQ(foundIds.count(to_string(skipReadyRows[2])), 0);
    EXPECT_EQ(foundIds.count(to_string(pendingRow)), 0);
    EXPECT_EQ(foundIds.count(to_string(invisibleRow)), 0);
    EXPECT_EQ(foundIds.count(to_string(noRow)), 0);
    // lastFileId 为本批最大 photo_id（含被 Photos 侧过滤掉的 -1 记录），供游标推进
    EXPECT_GE(lastFileId, pickRow);
    EXPECT_GE(lastFileId, invisibleRow);

    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE +
        " WHERE file_id IN (" + to_string(pickRow) + "," + to_string(skipReadyRows[0]) + "," +
        to_string(skipReadyRows[1]) + "," + to_string(skipReadyRows[2]) + "," +
        to_string(pendingRow) + "," + to_string(invisibleRow) + "," + to_string(noRow) + ");");
    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoExtColumn::PHOTOS_EXT_TABLE + " WHERE " +
        PhotoExtColumn::PHOTO_ID + " IN (" + to_string(pickRow) + "," + to_string(skipReadyRows[0]) + "," +
        to_string(skipReadyRows[1]) + "," + to_string(skipReadyRows[2]) + "," +
        to_string(pendingRow) + "," + to_string(invisibleRow) + ");");
}

// 6*6 失败重试游标语义：minFileId 之后的记录才参与查询；无记录时 lastFileId 保持不变
HWTEST_F(MediaLibraryIthumbnailHelperTest, QueryAstc6x6RetryInfos_cursor_001, TestSize.Level0)
{
    int64_t row1 = 0;
    InsertAstcUpgradeRow(row1, "/test/retry_cursor_1.jpg", 1);
    SetPhotoExtThumbAstcState(row1, ThumbAstcState::ASTC_6X6_FAILED);
    int64_t row2 = 0;
    InsertAstcUpgradeRow(row2, "/test/retry_cursor_2.jpg", 1);
    SetPhotoExtThumbAstcState(row2, ThumbAstcState::ASTC_6X6_FAILED);
    int64_t row3 = 0;
    InsertAstcUpgradeRow(row3, "/test/retry_cursor_3.jpg", 1);
    SetPhotoExtThumbAstcState(row3, ThumbAstcState::ASTC_6X6_FAILED);

    int64_t minId = (row1 < row2 && row1 < row3) ? row1 : ((row2 < row3) ? row2 : row3);
    int64_t maxId = (row1 > row2 && row1 > row3) ? row1 : ((row2 > row3) ? row2 : row3);

    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;
    vector<ThumbnailData> infos;
    int err = 0;
    // 全量：三条都查出，lastFileId 为最大 id
    int64_t lastFileId = 0;
    bool ret = ThumbnailUtils::QueryAstc6x6RetryInfos(opts, infos, err, 0, 0, lastFileId);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(infos.size(), static_cast<size_t>(3));
    EXPECT_EQ(lastFileId, maxId);

    // 游标推进：最小 id 之后只剩两条，最小 id 本身不再出现
    infos.clear();
    lastFileId = minId;
    ret = ThumbnailUtils::QueryAstc6x6RetryInfos(opts, infos, err, 0, minId, lastFileId);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(infos.size(), static_cast<size_t>(2));
    set<string> foundIds;
    for (auto &item : infos) foundIds.insert(item.id);
    EXPECT_EQ(foundIds.count(to_string(minId)), 0);
    EXPECT_EQ(lastFileId, maxId);

    // 游标到最大 id：空集且 lastFileId 保持 minFileId（调用方据此判断趟终）
    infos.clear();
    int64_t lastFileIdAtEnd = maxId;
    ret = ThumbnailUtils::QueryAstc6x6RetryInfos(opts, infos, err, 0, maxId, lastFileIdAtEnd);
    EXPECT_EQ(ret, true);
    EXPECT_EQ(infos.size(), static_cast<size_t>(0));
    EXPECT_EQ(lastFileIdAtEnd, maxId);

    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoColumn::PHOTOS_TABLE +
        " WHERE file_id IN (" + to_string(row1) + "," + to_string(row2) + "," + to_string(row3) + ");");
    g_rdbStore->ExecuteSql("DELETE FROM " + PhotoExtColumn::PHOTOS_EXT_TABLE + " WHERE " +
        PhotoExtColumn::PHOTO_ID + " IN (" + to_string(row1) + "," + to_string(row2) +
        "," + to_string(row3) + ");");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, CacheThumbDbState_test_001, TestSize.Level0)
{
    ThumbRdbOpt opts;
    opts.store = g_rdbStore;
    opts.table = PhotoColumn::PHOTOS_TABLE;

    // 后台场景：ready 写生成完成时间戳
    ThumbnailData data;
    data.id = "cache_thumb_db_state_001";
    data.genThumbScene = GenThumbScene::NO_THUMB_AND_GEN_IT_BACKGROUND;
    int32_t ret = IThumbnailHelper::CacheThumbDbState(opts, data);
    EXPECT_EQ(ret, E_OK);
    ValueObject vo;
    bool has = data.rdbUpdateCache.GetObject(PhotoColumn::PHOTO_THUMBNAIL_READY, vo);
    EXPECT_EQ(has, true);
    int64_t readyVal = 0;
    vo.GetLong(readyVal);
    EXPECT_GE(readyVal, VALID_READY_TIMESTAMP_MIN);

    // 前台场景：ready 同样写时间戳（原 ready=9 逻辑已删除）
    data.rdbUpdateCache.Clear();
    data.genThumbScene = GenThumbScene::ADD_OR_UPDATE_MEDIA;
    ret = IThumbnailHelper::CacheThumbDbState(opts, data);
    EXPECT_EQ(ret, E_OK);
    has = data.rdbUpdateCache.GetObject(PhotoColumn::PHOTO_THUMBNAIL_READY, vo);
    EXPECT_EQ(has, true);
    vo.GetLong(readyVal);
    EXPECT_GE(readyVal, VALID_READY_TIMESTAMP_MIN);
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, SetEncoder_success_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("SetEncoder_success_001 start");
    auto mockEncoder = make_shared<MockThumbnailEncoder>();
    bool ret = IThumbnailHelper::SetEncoder(mockEncoder);
    EXPECT_EQ(ret, true);
    MEDIA_INFO_LOG("SetEncoder_success_001 end");
}

HWTEST_F(MediaLibraryIthumbnailHelperTest, SetEncoder_null_001, TestSize.Level0)
{
    MEDIA_INFO_LOG("SetEncoder_null_001 start");
    bool ret = IThumbnailHelper::SetEncoder(nullptr);
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("SetEncoder_null_001 end");
}

} // namespace Media
} // namespace OHOS