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
#define MLOG_TAG "LakeRepairAuditTest"

#include "lake_repair_audit_test.h"

#include "lake_check_decision.h"
#include "lake_repair_audit.h"
#include "media_log.h"

namespace OHOS {
namespace Media {
using namespace testing::ext;

void LakeRepairSummaryAuditGuardTest::SetUpTestCase() {}
void LakeRepairSummaryAuditGuardTest::TearDownTestCase() {}
void LakeRepairSummaryAuditGuardTest::SetUp() {}
void LakeRepairSummaryAuditGuardTest::TearDown() {}

namespace {
RepairBatchResult MakeBatchResult(int32_t repaired, int32_t skipped, int32_t failed)
{
    RepairBatchResult r;
    r.repairedCount = repaired;
    r.skippedCount = skipped;
    r.failedCount = failed;
    r.actionCounts[LakeRepairAction::NORMALIZE_TO_LAKE] = repaired;
    r.timePendingCounts[-7] = repaired + skipped; // -7 = TIME_PENDING_HIDE_PROCESSING
    return r;
}
} // namespace

HWTEST_F(LakeRepairSummaryAuditGuardTest, DefaultResult_AllZero_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("STARTUP_REPAIR");
    std::string ext = guard.GetExtend();
    EXPECT_TRUE(ext.find("repaired=0") != std::string::npos);
    EXPECT_TRUE(ext.find("skipped=0") != std::string::npos);
    EXPECT_TRUE(ext.find("failed=0") != std::string::npos);
    EXPECT_TRUE(ext.find("totalTime=") != std::string::npos);
}

HWTEST_F(LakeRepairSummaryAuditGuardTest, AddBatchResult_AccumulatesCounts_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("CLONE");
    guard.AddBatchResult(MakeBatchResult(3, 1, 0));
    guard.AddBatchResult(MakeBatchResult(2, 0, 0));
    std::string ext = guard.GetExtend();
    EXPECT_TRUE(ext.find("repaired=5") != std::string::npos);
    EXPECT_TRUE(ext.find("skipped=1") != std::string::npos);
    EXPECT_TRUE(ext.find("failed=0") != std::string::npos);
}

HWTEST_F(LakeRepairSummaryAuditGuardTest, AddBatchResult_FoldsMaps_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("CONSISTENCY_CHECK");
    guard.AddBatchResult(MakeBatchResult(3, 1, 0));
    std::string ext = guard.GetExtend();
    EXPECT_TRUE(ext.find("NORMALIZE_TO_LAKE:3") != std::string::npos);
    EXPECT_TRUE(ext.find("-7:4") != std::string::npos);
}

HWTEST_F(LakeRepairSummaryAuditGuardTest, AddResetReserved_FoldsIntoRepairedAndBuckets_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("STARTUP_REPAIR");
    guard.AddResetReserved(5);
    std::string ext = guard.GetExtend();
    EXPECT_TRUE(ext.find("RESET_RESERVED:5") != std::string::npos);
    EXPECT_TRUE(ext.find("repaired=5") != std::string::npos);
    EXPECT_TRUE(ext.find("-6:5") != std::string::npos); // -6 = TIME_PENDING_HIDE_RESERVED
}

HWTEST_F(LakeRepairSummaryAuditGuardTest, AddResetReserved_ZeroOrNegativeIsNoop_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("STARTUP_REPAIR");
    guard.AddResetReserved(0);
    guard.AddResetReserved(-1);
    std::string ext = guard.GetExtend();
    EXPECT_TRUE(ext.find("repaired=0") != std::string::npos);
    EXPECT_TRUE(ext.find("RESET_RESERVED") == std::string::npos);
}

HWTEST_F(LakeRepairSummaryAuditGuardTest, MarkStage_RecordsStages_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("STARTUP_REPAIR");
    guard.MarkStage("scope");
    guard.MarkStage("reserved");
    std::string ext = guard.GetExtend();
    EXPECT_TRUE(ext.find("stages=") != std::string::npos);
    EXPECT_TRUE(ext.find("scope:") != std::string::npos);
    EXPECT_TRUE(ext.find("reserved:") != std::string::npos);
}

HWTEST_F(LakeRepairSummaryAuditGuardTest, SetResult_WellFormedExtend_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("CONSISTENCY_CHECK");
    guard.SetResult("INTERRUPTED");
    std::string ext = guard.GetExtend();
    EXPECT_FALSE(ext.empty());
    EXPECT_TRUE(ext.find("totalTime=") != std::string::npos);
    EXPECT_TRUE(ext.find("repaired=") != std::string::npos);
}

HWTEST_F(LakeRepairSummaryAuditGuardTest, Combined_StartupFlow_001, TestSize.Level1)
{
    LakeRepairSummaryAuditGuard guard("STARTUP_REPAIR");
    guard.MarkStage("scope");
    guard.AddResetReserved(5);
    guard.MarkStage("reserved");
    guard.AddBatchResult(MakeBatchResult(3, 1, 0));
    guard.MarkStage("processing");
    guard.SetResult("FINISHED");
    std::string ext = guard.GetExtend();
    EXPECT_TRUE(ext.find("repaired=8") != std::string::npos); // 5 reset + 3 batch
    EXPECT_TRUE(ext.find("skipped=1") != std::string::npos);
    EXPECT_TRUE(ext.find("NORMALIZE_TO_LAKE:3") != std::string::npos);
    EXPECT_TRUE(ext.find("RESET_RESERVED:5") != std::string::npos);
    EXPECT_TRUE(ext.find("-7:4") != std::string::npos);
    EXPECT_TRUE(ext.find("-6:5") != std::string::npos);
}
} // namespace Media
} // namespace OHOS
