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

#ifndef OHOS_MEDIA_VISITOR_REBUILD_CLIENT_H
#define OHOS_MEDIA_VISITOR_REBUILD_CLIENT_H

#include <cstdint>
#include <memory>
#include <string>
#include "rdb_store.h"

namespace OHOS::Media {
#define EXPORT __attribute__ ((visibility ("default")))

EXPORT std::shared_ptr<NativeRdb::ResultSet> QueryVisitorByStepWithErr(const std::string &sql, int32_t &errCode);
EXPORT bool IsVisitorRebuildOrRestoreInProgress();
} // namespace OHOS::Media

#endif // OHOS_MEDIA_VISITOR_REBUILD_CLIENT_H
