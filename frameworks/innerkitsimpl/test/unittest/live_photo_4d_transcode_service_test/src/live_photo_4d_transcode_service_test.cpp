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

#define MLOG_TAG "LivePhoto4dTranscodeServiceTest"

#include "live_photo_4d_transcode_service_test.h"

#include <memory>
#include <string>
#include <vector>

#include "live_photo_4d_clip_formula.h"
#include "live_photo_4d_transcode_service.h"
#include "live_photo_4d_transcode_service_stub.h"
#include "media_column.h"
#include "medialibrary_errno.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_type_const.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "media_upgrade.h"
#include "rdb_predicates.h"
#include "values_bucket.h"

namespace OHOS {
namespace Media {
using namespace testing::ext;
using namespace OHOS::NativeRdb;

static std::shared_ptr<MediaLibraryRdbStore> g_rdbStore = nullptr;

static void InitDbStore(void)
{
    MediaLibraryUnitTestUtils::InitUnistore();
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_rdbStore != nullptr) {
        MediaLibraryUnitTestUtils::CreateTestTables(g_rdbStore, {PhotoUpgrade::CREATE_PHOTO_TABLE});
    }
}

static void ClearPhotosTable(void)
{
    if (g_rdbStore == nullptr) {
        return;
    }
    int32_t deletedRows = 0;
    RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    g_rdbStore->Delete(deletedRows, predicates);
}

static int32_t InsertPhoto(int32_t fileId, int32_t livePhoto4dStatus, int64_t coverPositionUs,
    int32_t durationMs)
{
    ValuesBucket values;
    values.PutInt(MediaColumn::MEDIA_ID, fileId);
    values.PutInt(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, livePhoto4dStatus);
    values.PutLong(PhotoColumn::PHOTO_COVER_POSITION, coverPositionUs);
    values.PutInt(MediaColumn::MEDIA_DURATION, durationMs);
    int64_t rowId = 0;
    return g_rdbStore->Insert(rowId, PhotoColumn::PHOTOS_TABLE, values);
}

void LivePhoto4dTranscodeServiceTest::SetUpTestCase(void)
{
    InitDbStore();
    ASSERT_NE(g_rdbStore, nullptr);
}

void LivePhoto4dTranscodeServiceTest::TearDownTestCase(void)
{
    MediaLibraryUnitTestUtils::StopUnistore();
    g_rdbStore = nullptr;
}

void LivePhoto4dTranscodeServiceTest::SetUp(void)
{
    if (g_rdbStore == nullptr) {
        InitDbStore();
    }
    ClearPhotosTable();
    LivePhoto4dTestStub::ResetStubState();
}

void LivePhoto4dTranscodeServiceTest::TearDown(void)
{
    // 部分用例会主动 StopUnistore/删表以覆盖异常分支，此处恢复共享 DB，避免影响后续用例。
    if (g_rdbStore == nullptr) {
        InitDbStore();
    }
    LivePhoto4dTestStub::ResetStubState();
}

/**
 * @tc.name: CalcClipRange_RotateShrink_001
 * @tc.desc: 左旋/右旋/上旋/缩小类型走 CalcRotateShrink 分支，返回 3.1s 裁剪区间
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, CalcClipRange_RotateShrink_001, TestSize.Level1)
{
    // Given: 覆盖四种旋转/缩小 4D 类型
    const std::vector<LivePhoto4dType> types = {
        LivePhoto4dType::LEFT_ROTATE, LivePhoto4dType::RIGHT_ROTATE,
        LivePhoto4dType::UP_ROTATE, LivePhoto4dType::SHRINK,
    };
    LivePhoto4dTranscodeConfig config;
    config.coverPosition = 1000000;
    config.totalDuration = 5000000;
    auto &service = LivePhoto4dTranscodeService::GetInstance();

    for (auto type : types) {
        // When: 计算裁剪区间
        config.type = type;
        LivePhoto4dClipRange range = service.CalcClipRange(config);

        // Then: start=max(cover-0.5s,0)=0.5s，区间长度 3.1s
        EXPECT_EQ(range.startTime, 500000LL);
        EXPECT_EQ(range.endTime, 3600000LL);
    }
}

/**
 * @tc.name: CalcClipRange_HitchcockGrammy_002
 * @tc.desc: 希区柯克/格莱美类型走高光帧前 1s 到动图结束的裁剪分支
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, CalcClipRange_HitchcockGrammy_002, TestSize.Level1)
{
    // Given: 希区柯克场景，高光帧位置 2s、总时长 5s
    LivePhoto4dTranscodeConfig config;
    config.type = LivePhoto4dType::HITCHCOCK;
    config.frontMotionDuration = 2000000;
    config.totalDuration = 5000000;

    // When: 计算裁剪区间
    LivePhoto4dClipRange range = LivePhoto4dTranscodeService::GetInstance().CalcClipRange(config);

    // Then: 从高光帧前 1s 到动图结束
    EXPECT_EQ(range.startTime, 1000000LL);
    EXPECT_EQ(range.endTime, 5000000LL);
}

/**
 * @tc.name: TriggerTranscode_InvalidFileId_003
 * @tc.desc: fileId<=0 时 TriggerTranscode 直接返回 E_INVALID_ARGUMENTS，不触发转码
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, TriggerTranscode_InvalidFileId_003, TestSize.Level1)
{
    // Given: 非法 fileId
    LivePhoto4dTranscodeConfig config;
    auto &stub = LivePhoto4dTestStub::GetStubState();

    // When: 触发转码
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().TriggerTranscode(0, "/data/test/a.jpg", 0, config);

    // Then: 参数校验失败且未调用依赖
    EXPECT_EQ(ret, E_INVALID_ARGUMENTS);
    EXPECT_EQ(stub.generateCallCount, 0);
}

/**
 * @tc.name: TriggerTranscode_EmptyPhotoPath_004
 * @tc.desc: photoPath 为空时 TriggerTranscode 返回 E_INVALID_ARGUMENTS，不触发转码
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, TriggerTranscode_EmptyPhotoPath_004, TestSize.Level1)
{
    // Given: 合法 fileId 但空路径
    LivePhoto4dTranscodeConfig config;
    auto &stub = LivePhoto4dTestStub::GetStubState();

    // When: 触发转码
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().TriggerTranscode(1, "", 0, config);

    // Then: 参数校验失败且未调用依赖
    EXPECT_EQ(ret, E_INVALID_ARGUMENTS);
    EXPECT_EQ(stub.generateCallCount, 0);
}

/**
 * @tc.name: TriggerTranscode_FillConfigFailed_UseInputConfig_005
 * @tc.desc: Photos 表无对应记录时 FillConfigFromAsset 失败，保留入参 config 继续转码
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, TriggerTranscode_FillConfigFailed_UseInputConfig_005, TestSize.Level1)
{
    // Given: DB 中无 fileId=2 的记录，入参为希区柯克配置
    LivePhoto4dTranscodeConfig config;
    config.type = LivePhoto4dType::HITCHCOCK;
    config.coverPosition = 2000000;
    config.totalDuration = 7000000;
    config.frontMotionDuration = 2000000;
    auto &stub = LivePhoto4dTestStub::GetStubState();
    stub.generateRet = E_OK;
    stub.updateRecordRet = E_OK;

    // When: 触发转码
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().TriggerTranscode(2, "/data/test/b.jpg", 0, config);

    // Then: 查询失败不阻断，使用入参 config 计算区间并转码成功
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(stub.lastQueryConfig.type, LivePhoto4dType::HITCHCOCK);
    EXPECT_EQ(stub.lastQueryConfig.totalDuration, 7000000LL);
    EXPECT_EQ(stub.lastRange.startTime, 1000000LL);
    EXPECT_EQ(stub.lastRange.endTime, 7000000LL);
}

/**
 * @tc.name: TriggerTranscode_NormalWithDbRecord_006
 * @tc.desc: 命中 Photos 记录时按 status/cover_position/duration 填充 config 并转码成功
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, TriggerTranscode_NormalWithDbRecord_006, TestSize.Level1)
{
    // Given: fileId=100 状态为左旋，高光帧 1s，时长 5000ms
    ASSERT_EQ(InsertPhoto(100, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LEFT_ROTATE), 1000000, 5000),
        NativeRdb::E_OK);
    LivePhoto4dTranscodeConfig config;
    auto &stub = LivePhoto4dTestStub::GetStubState();
    stub.generateRet = E_OK;
    stub.updateRecordRet = E_OK;
    stub.queryFileSizeRet = 4096;

    // When: 触发转码
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().TriggerTranscode(100, "/data/test/c.jpg", 0, config);

    // Then: config 被 DB 元数据覆写（duration 毫秒换算为微秒）
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(stub.lastQueryConfig.type, LivePhoto4dType::LEFT_ROTATE);
    EXPECT_EQ(stub.lastQueryConfig.coverPosition, 1000000LL);
    EXPECT_EQ(stub.lastQueryConfig.totalDuration, 5000000LL);
    EXPECT_EQ(stub.lastQueryConfig.frontMotionDuration, 1000000LL);
    EXPECT_EQ(stub.lastRange.startTime, 500000LL);
    EXPECT_EQ(stub.lastRange.endTime, 3600000LL);
}

/**
 * @tc.name: FillConfigFromAsset_InvalidFileId_007
 * @tc.desc: fileId<=0 时 FillConfigFromAsset 返回 E_INVALID_ARGUMENTS 且不修改 config
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, FillConfigFromAsset_InvalidFileId_007, TestSize.Level1)
{
    // Given: 非法 fileId 与带哨兵值的 config
    LivePhoto4dTranscodeConfig config;
    config.type = LivePhoto4dType::GRAMMY;
    config.coverPosition = 123456;

    // When: 填充配置
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().FillConfigFromAsset(0, config);

    // Then: 参数校验失败且 config 原值保留
    EXPECT_EQ(ret, E_INVALID_ARGUMENTS);
    EXPECT_EQ(config.type, LivePhoto4dType::GRAMMY);
    EXPECT_EQ(config.coverPosition, 123456LL);
}

/**
 * @tc.name: FillConfigFromAsset_RdbNull_008
 * @tc.desc: RDB 未初始化时 FillConfigFromAsset 返回 E_HAS_DB_ERROR
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, FillConfigFromAsset_RdbNull_008, TestSize.Level1)
{
    // Given: 停止 Unistore，使 GetRdbStore 返回 nullptr
    MediaLibraryUnitTestUtils::StopUnistore();
    g_rdbStore = nullptr;
    LivePhoto4dTranscodeConfig config;

    // When: 填充配置
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().FillConfigFromAsset(1, config);

    // Then: 返回数据库不可用错误
    EXPECT_EQ(ret, E_HAS_DB_ERROR);
}

/**
 * @tc.name: FillConfigFromAsset_NoRow_009
 * @tc.desc: Photos 表中无对应 fileId 记录时 FillConfigFromAsset 返回 E_DB_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, FillConfigFromAsset_NoRow_009, TestSize.Level1)
{
    // Given: 清空 Photos 表，查询不存在的 fileId
    LivePhoto4dTranscodeConfig config;

    // When: 填充配置
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().FillConfigFromAsset(999, config);

    // Then: 无记录返回查询失败
    EXPECT_EQ(ret, E_DB_FAIL);
}

/**
 * @tc.name: FillConfigFromAsset_QueryFailed_010
 * @tc.desc: Photos 表不存在导致查询结果集为空时 FillConfigFromAsset 返回 E_DB_FAIL
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, FillConfigFromAsset_QueryFailed_010, TestSize.Level1)
{
    // Given: 删除 Photos 表制造查询失败
    ASSERT_NE(g_rdbStore, nullptr);
    ASSERT_EQ(g_rdbStore->ExecuteSql("DROP TABLE IF EXISTS Photos"), NativeRdb::E_OK);
    LivePhoto4dTranscodeConfig config;

    // When: 填充配置
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().FillConfigFromAsset(1, config);

    // Then: 查询失败返回 E_DB_FAIL
    EXPECT_EQ(ret, E_DB_FAIL);
    // 恢复表结构供后续用例使用
    MediaLibraryUnitTestUtils::CreateTestTables(g_rdbStore, {PhotoUpgrade::CREATE_PHOTO_TABLE});
}

/**
 * @tc.name: FillConfigFromAsset_StatusMapping_011
 * @tc.desc: livephoto_4d_status 显式映射为 LivePhoto4dType，并对 duration 做毫秒转微秒
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, FillConfigFromAsset_StatusMapping_011, TestSize.Level1)
{
    // Given: 覆盖 status 全部分支：0 默认、左旋、上旋、缩小、希区柯克、格莱美
    struct StatusCase {
        int32_t fileId;
        int32_t status;
        LivePhoto4dType expectedType;
    };
    const std::vector<StatusCase> cases = {
        { 201, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UNIDENTIFIED), LivePhoto4dType::LEFT_ROTATE },
        { 202, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_LEFT_ROTATE), LivePhoto4dType::LEFT_ROTATE },
        { 203, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_UP_ROTATE), LivePhoto4dType::UP_ROTATE },
        { 204, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_ZOOM_OUT), LivePhoto4dType::SHRINK },
        { 205, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_HITCHCOCK), LivePhoto4dType::HITCHCOCK },
        { 206, static_cast<int32_t>(LivePhoto4dStatusType::TYPE_GRAMMY), LivePhoto4dType::GRAMMY },
    };
    for (const auto &item : cases) {
        ASSERT_EQ(InsertPhoto(item.fileId, item.status, 800000, 3000), NativeRdb::E_OK);
    }

    // When/Then: 逐个校验映射结果与字段换算
    for (const auto &item : cases) {
        LivePhoto4dTranscodeConfig config;
        int32_t ret = LivePhoto4dTranscodeService::GetInstance().FillConfigFromAsset(item.fileId, config);
        EXPECT_EQ(ret, E_OK);
        EXPECT_EQ(config.type, item.expectedType);
        EXPECT_EQ(config.coverPosition, 800000LL);
        EXPECT_EQ(config.totalDuration, 3000000LL);
        EXPECT_EQ(config.frontMotionDuration, 800000LL);
    }
}

/**
 * @tc.name: GenerateDuplicateAndRecord_GenerateFailed_012
 * @tc.desc: 兜底文件生成失败时回退：删除重复文件并将 file_active 置 INVALID
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, GenerateDuplicateAndRecord_GenerateFailed_012, TestSize.Level1)
{
    // Given: 生成兜底文件返回失败
    LivePhoto4dTranscodeConfig config;
    config.type = LivePhoto4dType::LEFT_ROTATE;
    config.coverPosition = 1000000;
    config.totalDuration = 5000000;
    auto &stub = LivePhoto4dTestStub::GetStubState();
    stub.generateRet = E_FAIL;

    // When: 生成并写记录
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().GenerateDuplicateAndRecord(
        300, "/data/test/d.jpg", 0, config);

    // Then: 返回生成失败并执行回退清理
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(stub.generateCallCount, 1);
    EXPECT_EQ(stub.deleteCallCount, 1);
    EXPECT_EQ(stub.updateFileActiveCallCount, 1);
    EXPECT_EQ(stub.lastFileActive, LivePhoto4dFileActive::INVALID);
}

/**
 * @tc.name: GenerateDuplicateAndRecord_UpdateRecordFailed_013
 * @tc.desc: 写转码记录失败时回退：删除重复文件并将 file_active 置 INVALID
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, GenerateDuplicateAndRecord_UpdateRecordFailed_013, TestSize.Level1)
{
    // Given: 生成成功但写记录失败
    LivePhoto4dTranscodeConfig config;
    config.type = LivePhoto4dType::LEFT_ROTATE;
    auto &stub = LivePhoto4dTestStub::GetStubState();
    stub.generateRet = E_OK;
    stub.updateRecordRet = E_FAIL;

    // When: 生成并写记录
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().GenerateDuplicateAndRecord(
        301, "/data/test/e.jpg", 0, config);

    // Then: 返回写记录失败并执行回退清理
    EXPECT_EQ(ret, E_FAIL);
    EXPECT_EQ(stub.updateRecordCallCount, 1);
    EXPECT_EQ(stub.deleteCallCount, 1);
    EXPECT_EQ(stub.updateFileActiveCallCount, 1);
    EXPECT_EQ(stub.lastFileActive, LivePhoto4dFileActive::INVALID);
}

/**
 * @tc.name: GenerateDuplicateAndRecord_Success_014
 * @tc.desc: 生成成功且写记录成功时返回 E_OK，记录字段按 config/文件大小正确填充
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, GenerateDuplicateAndRecord_Success_014, TestSize.Level1)
{
    // Given: 生成与写记录均成功，文件大小为 4096
    LivePhoto4dTranscodeConfig config;
    config.type = LivePhoto4dType::LEFT_ROTATE;
    config.coverPosition = 1000000;
    config.totalDuration = 5000000;
    auto &stub = LivePhoto4dTestStub::GetStubState();
    stub.generateRet = E_OK;
    stub.updateRecordRet = E_OK;
    stub.queryFileSizeRet = 4096;

    // When: 生成并写记录
    int32_t ret = LivePhoto4dTranscodeService::GetInstance().GenerateDuplicateAndRecord(
        302, "/data/test/f.jpg", 0, config);

    // Then: 成功且记录 5 字段正确
    EXPECT_EQ(ret, E_OK);
    EXPECT_EQ(stub.updateRecordCallCount, 1);
    EXPECT_EQ(stub.deleteCallCount, 0);
    EXPECT_EQ(stub.lastRecord.fileId, 302);
    EXPECT_EQ(stub.lastRecord.transcodeFileSize, 4096LL);
    EXPECT_EQ(stub.lastRecord.existCompatibleDuplicate, 1);
    EXPECT_EQ(stub.lastRecord.transcodeCoverPosition, 1000000LL);
    EXPECT_EQ(stub.lastRecord.fileActive, static_cast<int32_t>(LivePhoto4dFileActive::VALID));
    EXPECT_EQ(stub.lastQueryConfig.coverPosition, 1000000LL);
}

/**
 * @tc.name: HandleTranscodeFailure_AllSuccess_015
 * @tc.desc: 回退清理全部成功时删除文件并把 file_active 置 INVALID
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, HandleTranscodeFailure_AllSuccess_015, TestSize.Level1)
{
    // Given: 删除与更新均成功
    auto &stub = LivePhoto4dTestStub::GetStubState();
    stub.deleteFilesRet = E_OK;
    stub.updateFileActiveRet = E_OK;

    // When: 执行失败回退
    LivePhoto4dTranscodeService::GetInstance().HandleTranscodeFailure(400, "/data/test/g.jpg", 0, E_FAIL);

    // Then: 删除文件并置 file_active=INVALID
    EXPECT_EQ(stub.deleteCallCount, 1);
    EXPECT_EQ(stub.updateFileActiveCallCount, 1);
    EXPECT_EQ(stub.lastFileActive, LivePhoto4dFileActive::INVALID);
}

/**
 * @tc.name: HandleTranscodeFailure_DeleteAndUpdateFailed_016
 * @tc.desc: 回退清理删除/更新均失败时仍完成两项清理调用并记录错误
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, HandleTranscodeFailure_DeleteAndUpdateFailed_016, TestSize.Level1)
{
    // Given: 删除与更新均失败
    auto &stub = LivePhoto4dTestStub::GetStubState();
    stub.deleteFilesRet = E_FAIL;
    stub.updateFileActiveRet = E_FAIL;

    // When: 执行失败回退
    LivePhoto4dTranscodeService::GetInstance().HandleTranscodeFailure(401, "/data/test/h.jpg", 0, E_DB_FAIL);

    // Then: 两项清理均被调用（失败仅记录日志不中断）
    EXPECT_EQ(stub.deleteCallCount, 1);
    EXPECT_EQ(stub.updateFileActiveCallCount, 1);
    EXPECT_EQ(stub.lastFileActive, LivePhoto4dFileActive::INVALID);
}

/**
 * @tc.name: MarkFileAccessed_InvalidFileId_017
 * @tc.desc: fileId<=0 时 MarkFileAccessed 直接返回，不更新 file_active
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, MarkFileAccessed_InvalidFileId_017, TestSize.Level1)
{
    // Given: 先以合法 fileId 触发一次更新，作为非法输入的对照
    auto &stub = LivePhoto4dTestStub::GetStubState();
    LivePhoto4dTranscodeService::GetInstance().MarkFileAccessed(500);
    ASSERT_EQ(stub.updateFileActiveCallCount, 1);

    // When: 以非法 fileId 标记访问
    LivePhoto4dTranscodeService::GetInstance().MarkFileAccessed(-1);

    // Then: 非法 fileId 直接返回，未新增更新，计数保持 1
    EXPECT_EQ(stub.updateFileActiveCallCount, 1);
    EXPECT_EQ(stub.lastFileActive, LivePhoto4dFileActive::INVALID);
}

/**
 * @tc.name: MarkFileAccessed_ValidFileId_018
 * @tc.desc: 合法 fileId 时 MarkFileAccessed 将 file_active 置 INVALID（消费一次）
 */
HWTEST_F(LivePhoto4dTranscodeServiceTest, MarkFileAccessed_ValidFileId_018, TestSize.Level1)
{
    // Given: 合法 fileId
    auto &stub = LivePhoto4dTestStub::GetStubState();

    // When: 标记访问
    LivePhoto4dTranscodeService::GetInstance().MarkFileAccessed(500);

    // Then: file_active 被置为 INVALID
    EXPECT_EQ(stub.updateFileActiveCallCount, 1);
    EXPECT_EQ(stub.lastFileActive, LivePhoto4dFileActive::INVALID);
}
} // namespace Media
} // namespace OHOS
