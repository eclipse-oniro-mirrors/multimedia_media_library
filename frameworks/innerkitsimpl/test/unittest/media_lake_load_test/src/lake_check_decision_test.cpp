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

#define MLOG_TAG "LakeCheckDecisionTest"

#include "lake_check_decision_test.h"

#include "consistency_check_data_types.h"
#include "lake_check_decision.h"
#include "medialibrary_db_const.h"
#include "userfile_manager_types.h"

namespace OHOS {
namespace Media {
using namespace testing::ext;

void LakeCheckDecisionTest::SetUpTestCase() {}
void LakeCheckDecisionTest::TearDownTestCase() {}
void LakeCheckDecisionTest::SetUp() {}
void LakeCheckDecisionTest::TearDown() {}

static ConsistencyCheck::PhotoRecord MakeRecord(int32_t position, const std::string &cloudId)
{
    ConsistencyCheck::PhotoRecord record;
    record.fileId = 1;
    record.position = position;
    record.cloudId = cloudId;
    record.size = 100;
    return record;
}

// NormalizeLakeFileStatus

/**
 * @tc.name: NormalizeLakeFileStatus_SizeZeroToNotExist_001
 * @tc.desc: SIZE_ZERO is normalized to NOT_EXIST
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, NormalizeLakeFileStatus_SizeZeroToNotExist_001, TestSize.Level1)
{
    EXPECT_EQ(static_cast<int32_t>(NormalizeLakeFileStatus(LakeFileStatus::SIZE_ZERO)),
        static_cast<int32_t>(LakeFileStatus::NOT_EXIST));
}

/**
 * @tc.name: NormalizeLakeFileStatus_PassThrough_001
 * @tc.desc: NOT_EXIST, SIZE_MATCH, SIZE_MISMATCH pass through unchanged
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, NormalizeLakeFileStatus_PassThrough_001, TestSize.Level1)
{
    EXPECT_EQ(static_cast<int32_t>(NormalizeLakeFileStatus(LakeFileStatus::NOT_EXIST)),
        static_cast<int32_t>(LakeFileStatus::NOT_EXIST));
    EXPECT_EQ(static_cast<int32_t>(NormalizeLakeFileStatus(LakeFileStatus::SIZE_MATCH)),
        static_cast<int32_t>(LakeFileStatus::SIZE_MATCH));
    EXPECT_EQ(static_cast<int32_t>(NormalizeLakeFileStatus(LakeFileStatus::SIZE_MISMATCH)),
        static_cast<int32_t>(LakeFileStatus::SIZE_MISMATCH));
}

// IsFileComplete

/**
 * @tc.name: IsFileComplete_SizeMatchTrue_001
 * @tc.desc: SIZE_MATCH returns true
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, IsFileComplete_SizeMatchTrue_001, TestSize.Level1)
{
    EXPECT_TRUE(IsFileComplete(LakeFileStatus::SIZE_MATCH));
}

/**
 * @tc.name: IsFileComplete_OthersFalse_001
 * @tc.desc: NOT_EXIST, SIZE_ZERO, SIZE_MISMATCH return false
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, IsFileComplete_OthersFalse_001, TestSize.Level1)
{
    EXPECT_FALSE(IsFileComplete(LakeFileStatus::NOT_EXIST));
    EXPECT_FALSE(IsFileComplete(LakeFileStatus::SIZE_ZERO));
    EXPECT_FALSE(IsFileComplete(LakeFileStatus::SIZE_MISMATCH));
}

// DecideLakeAction — file_source_type based

/**
 * @tc.name: DecideLakeAction_DataPathMatch_KeepData_001
 * @tc.desc: dataPathMatch (without storagePathMatch) returns DEDUP_KEEP_DATA
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_DataPathMatch_KeepData_001, TestSize.Level1)
{
    auto record = MakeRecord(1, "");
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_MATCH,
        LakeFileStatus::NOT_EXIST, record)),
        static_cast<int32_t>(LakeRepairAction::DEDUP_KEEP_DATA));
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_MATCH,
        LakeFileStatus::SIZE_MISMATCH, record)),
        static_cast<int32_t>(LakeRepairAction::DEDUP_KEEP_DATA));
}

/**
 * @tc.name: DecideLakeAction_BothMatch_FstLake_KeepStorage_001
 * @tc.desc: both match + file_source_type=MEDIA_HO_LAKE → DEDUP_KEEP_STORAGE
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_BothMatch_FstLake_KeepStorage_001, TestSize.Level1)
{
    auto record = MakeRecord(1, "");
    record.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA_HO_LAKE);
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_MATCH,
        LakeFileStatus::SIZE_MATCH, record)),
        static_cast<int32_t>(LakeRepairAction::DEDUP_KEEP_STORAGE));
}

/**
 * @tc.name: DecideLakeAction_BothMatch_FstMedia_KeepData_001
 * @tc.desc: both match + file_source_type=MEDIA → DEDUP_KEEP_DATA
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_BothMatch_FstMedia_KeepData_001, TestSize.Level1)
{
    auto record = MakeRecord(1, "");
    record.fileSourceType = static_cast<int32_t>(FileSourceType::MEDIA);
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_MATCH,
        LakeFileStatus::SIZE_MATCH, record)),
        static_cast<int32_t>(LakeRepairAction::DEDUP_KEEP_DATA));
}

/**
 * @tc.name: DecideLakeAction_StoragePathMatch_KeepStorage_001
 * @tc.desc: storagePathMatch (no dataPathMatch) returns DEDUP_KEEP_STORAGE
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_StoragePathMatch_KeepStorage_001, TestSize.Level1)
{
    auto record = MakeRecord(1, "");
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::NOT_EXIST,
        LakeFileStatus::SIZE_MATCH, record)),
        static_cast<int32_t>(LakeRepairAction::DEDUP_KEEP_STORAGE));
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_MISMATCH,
        LakeFileStatus::SIZE_MATCH, record)),
        static_cast<int32_t>(LakeRepairAction::DEDUP_KEEP_STORAGE));
}

/**
 * @tc.name: DecideLakeAction_BothNotExist_DemoteCloud_001
 * @tc.desc: neither match, both not exist, position=LOCAL_AND_CLOUD + cloudId → DEMOTE_TO_CLOUD
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_BothNotExist_DemoteCloud_001, TestSize.Level1)
{
    auto record = MakeRecord(static_cast<int32_t>(PhotoPositionType::LOCAL_AND_CLOUD), "cloud-123");
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::NOT_EXIST,
        LakeFileStatus::NOT_EXIST, record)),
        static_cast<int32_t>(LakeRepairAction::DEMOTE_TO_CLOUD));
}

/**
 * @tc.name: DecideLakeAction_BothNotExist_DeleteRow_001
 * @tc.desc: neither match, both not exist, no cloudId → DELETE_ROW
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_BothNotExist_DeleteRow_001, TestSize.Level1)
{
    auto record = MakeRecord(static_cast<int32_t>(PhotoPositionType::LOCAL), "");
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::NOT_EXIST,
        LakeFileStatus::NOT_EXIST, record)),
        static_cast<int32_t>(LakeRepairAction::DELETE_ROW));
}

/**
 * @tc.name: DecideLakeAction_SizeZeroTreatedAsNotExist_001
 * @tc.desc: SIZE_ZERO is treated as NOT_EXIST for decision
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_SizeZeroTreatedAsNotExist_001, TestSize.Level1)
{
    auto record = MakeRecord(static_cast<int32_t>(PhotoPositionType::LOCAL), "");
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_ZERO,
        LakeFileStatus::SIZE_ZERO, record)),
        static_cast<int32_t>(LakeRepairAction::DELETE_ROW));
}

/**
 * @tc.name: DecideLakeAction_Messy_Skip_001
 * @tc.desc: no SIZE_MATCH + has SIZE_MISMATCH → SKIP_MESSY
 * @tc.type: FUNC
 */
HWTEST_F(LakeCheckDecisionTest, DecideLakeAction_Messy_Skip_001, TestSize.Level1)
{
    auto record = MakeRecord(1, "");
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_MISMATCH,
        LakeFileStatus::NOT_EXIST, record)),
        static_cast<int32_t>(LakeRepairAction::SKIP_MESSY));
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::NOT_EXIST,
        LakeFileStatus::SIZE_MISMATCH, record)),
        static_cast<int32_t>(LakeRepairAction::SKIP_MESSY));
    EXPECT_EQ(static_cast<int32_t>(DecideLakeAction(LakeFileStatus::SIZE_MISMATCH,
        LakeFileStatus::SIZE_MISMATCH, record)),
        static_cast<int32_t>(LakeRepairAction::SKIP_MESSY));
}
} // namespace Media
} // namespace OHOS
