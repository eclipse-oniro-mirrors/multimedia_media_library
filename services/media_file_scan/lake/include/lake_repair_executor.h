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
#ifndef LAKE_REPAIR_EXECUTOR_H
#define LAKE_REPAIR_EXECUTOR_H

#include <cstdint>
#include <memory>
#include <vector>

#include "consistency_check_data_types.h"

#ifndef EXPORT
#define EXPORT __attribute__((visibility("default")))
#endif

namespace OHOS {
namespace NativeRdb {
class RdbStore;
}
namespace Media {

struct RepairBatchResult {
    std::vector<ConsistencyCheck::PhotoRecord> repairedRecords;
    int32_t repairedCount {0};
    int32_t skippedCount {0};
    int32_t failedCount {0};
};

class EXPORT LakeRepairExecutor {
public:
    RepairBatchResult RepairBatch(std::shared_ptr<NativeRdb::RdbStore> rdbStore,
        const std::vector<ConsistencyCheck::PhotoRecord> &records, bool notify = true);
};
} // namespace Media
} // namespace OHOS
#endif // LAKE_REPAIR_EXECUTOR_H
