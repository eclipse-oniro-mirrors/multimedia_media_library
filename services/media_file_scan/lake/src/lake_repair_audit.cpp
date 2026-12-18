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
#define MLOG_TAG "LakeRepairAudit"

#include "lake_repair_audit.h"

#include <unordered_map>

#include "check_audit_reporter.h"
#include "media_log.h"
#include "media_time_utils.h"
#include "medialibrary_type_const.h"

namespace OHOS::Media {
namespace {
const char *LakeRepairActionName(LakeRepairAction action)
{
    static const std::unordered_map<LakeRepairAction, const char *> names = {
        {LakeRepairAction::NONE, "NONE"},
        {LakeRepairAction::NORMALIZE_TO_LAKE, "NORMALIZE_TO_LAKE"},
        {LakeRepairAction::NORMALIZE_TO_DATA, "NORMALIZE_TO_DATA"},
        {LakeRepairAction::DEDUP_KEEP_STORAGE, "DEDUP_KEEP_STORAGE"},
        {LakeRepairAction::DEDUP_KEEP_DATA, "DEDUP_KEEP_DATA"},
        {LakeRepairAction::SKIP_MESSY, "SKIP_MESSY"},
        {LakeRepairAction::RESET_RESERVED, "RESET_RESERVED"},
    };
    auto it = names.find(action);
    return it != names.end() ? it->second : "UNKNOWN";
}
} // namespace

LakeRepairSummaryAuditGuard::LakeRepairSummaryAuditGuard(const std::string &scene) : scene_(scene)
{
    startMs_ = MediaTimeUtils::UTCTimeMilliSeconds();
    lastStageMs_ = startMs_;
}

LakeRepairSummaryAuditGuard::~LakeRepairSummaryAuditGuard()
{
    uint32_t totalCount = static_cast<uint32_t>(repairedCount_ + skippedCount_ + failedCount_);
    MEDIA_INFO_LOG("LakeRepairSummaryAudit scene=%{public}s result=%{public}s total=%{public}u repaired=%{public}d "
        "skipped=%{public}d failed=%{public}d", scene_.c_str(), result_.c_str(), totalCount, repairedCount_,
        skippedCount_, failedCount_);
    CheckAuditReporter::ReportLakeRepairSummary(scene_, result_, totalCount, GetExtend());
}

void LakeRepairSummaryAuditGuard::SetResult(const std::string &result)
{
    result_ = result;
}

void LakeRepairSummaryAuditGuard::MarkStage(const std::string &name)
{
    int64_t now = MediaTimeUtils::UTCTimeMilliSeconds();
    stageTimeCost_[name] = now - lastStageMs_;
    lastStageMs_ = now;
}

void LakeRepairSummaryAuditGuard::AddBatchResult(const RepairBatchResult &result)
{
    repairedCount_ += result.repairedCount;
    skippedCount_ += result.skippedCount;
    failedCount_ += result.failedCount;
    for (const auto &[action, count] : result.actionCounts) {
        actionCounts_[action] += count;
    }
    for (const auto &[tp, count] : result.timePendingCounts) {
        timePendingCounts_[tp] += count;
    }
}

void LakeRepairSummaryAuditGuard::AddResetReserved(int32_t totalChanged)
{
    if (totalChanged <= 0) {
        return;
    }
    actionCounts_[LakeRepairAction::RESET_RESERVED] += totalChanged;
    repairedCount_ += totalChanged;
    timePendingCounts_[TIME_PENDING_HIDE_RESERVED] += totalChanged;
}

std::string LakeRepairSummaryAuditGuard::GetExtend() const
{
    int64_t totalMs = MediaTimeUtils::UTCTimeMilliSeconds() - startMs_;
    std::string s = "totalTime=" + std::to_string(totalMs);
    s += ";stages=";
    bool first = true;
    for (const auto &[name, ms] : stageTimeCost_) {
        s += (first ? "" : "|") + name + ":" + std::to_string(ms);
        first = false;
    }
    s += ";timePending=";
    first = true;
    for (const auto &[tp, count] : timePendingCounts_) {
        s += (first ? "" : ",") + std::to_string(tp) + ":" + std::to_string(count);
        first = false;
    }
    s += ";action=";
    first = true;
    for (const auto &[action, count] : actionCounts_) {
        s += (first ? "" : "|") + std::string(LakeRepairActionName(action)) + ":" + std::to_string(count);
        first = false;
    }
    s += ";repaired=" + std::to_string(repairedCount_);
    s += ";skipped=" + std::to_string(skippedCount_);
    s += ";failed=" + std::to_string(failedCount_);
    return s;
}
} // namespace OHOS::Media
