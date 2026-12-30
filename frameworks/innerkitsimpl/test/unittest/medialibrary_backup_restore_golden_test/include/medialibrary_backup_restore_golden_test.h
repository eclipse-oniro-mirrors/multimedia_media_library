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

#ifndef OHOS_MEDIA_BACKUP_RESTORE_GOLDEN_TEST_H
#define OHOS_MEDIA_BACKUP_RESTORE_GOLDEN_TEST_H

#include "gtest/gtest.h"

namespace OHOS::Media {
/*
 * Golden snapshot UT for BaseRestore::SetValueFromMetaData and
 * CloudBackupRestore::SetValueFromMetaData (behavior lock before
 * the "configurable backup/restore fields" refactor).
 *
 * Lock contract:
 *   - The final ValuesBucket column set and each column's value (type + value)
 *     must stay bit-identical after the refactor.
 *   - All fixtures use a NON-EXISTENT file path on purpose: BackupFileUtils::
 *     FillMetadata fails at stat() and all Metadata getters return their
 *     initial values. This fallback-chain behavior is part of the lock.
 */
class BackupRestoreGoldenTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};
}  // namespace OHOS::Media
#endif  // OHOS_MEDIA_BACKUP_RESTORE_GOLDEN_TEST_H
