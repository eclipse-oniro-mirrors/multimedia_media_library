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
#ifndef OHOS_MEDIA_LAKE_REPAIR_AUDIT_H
#define OHOS_MEDIA_LAKE_REPAIR_AUDIT_H

#include <cstdint>
#include <map>
#include <string>

#include "lake_check_decision.h"
#include "lake_repair_executor.h"

namespace OHOS::Media {

class LakeRepairSummaryAuditGuard {
public:
    explicit LakeRepairSummaryAuditGuard(const std::string &scene);
    ~LakeRepairSummaryAuditGuard();

    LakeRepairSummaryAuditGuard(const LakeRepairSummaryAuditGuard &) = delete;
    LakeRepairSummaryAuditGuard &operator=(const LakeRepairSummaryAuditGuard &) = delete;

    void SetResult(const std::string &result);
    void MarkStage(const std::string &name);
    void AddBatchResult(const RepairBatchResult &result);
    void AddResetReserved(int32_t totalChanged);
    std::string GetExtend() const;

private:
    std::string scene_;
    std::string result_ {"FAILED"};
    int64_t startMs_ {0};
    int64_t lastStageMs_ {0};
    std::map<std::string, int64_t> stageTimeCost_;
    int32_t repairedCount_ {0};
    int32_t skippedCount_ {0};
    int32_t failedCount_ {0};
    std::map<LakeRepairAction, int32_t> actionCounts_;
    std::map<int64_t, int32_t> timePendingCounts_;
};
} // namespace OHOS::Media
#endif // OHOS_MEDIA_LAKE_REPAIR_AUDIT_H
