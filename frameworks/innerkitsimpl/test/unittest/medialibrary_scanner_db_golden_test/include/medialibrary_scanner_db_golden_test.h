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

#ifndef OHOS_MEDIA_SCANNER_DB_GOLDEN_TEST_H
#define OHOS_MEDIA_SCANNER_DB_GOLDEN_TEST_H

#include "gtest/gtest.h"

namespace OHOS::Media {
/*
 * Golden behavior-lock UT for the file-static function
 * SetImageVideoValuesFromMetaDataApi10 (media_scanner_db.cpp), taken BEFORE
 * the "configurable backup/restore fields" refactor converts it into a
 * "skip-list + METADATA_FIELD_LIST generated loop" (base_restore.cpp pattern).
 *
 * Lock contract (observation point = final ValuesBucket column->value set):
 *   - The exact column set present in the bucket, per input condition matrix.
 *   - Each column's type and value (PutInt/PutLong/PutString/PutDouble).
 *   - PutNull semantics for PHOTO_LONGITUDE/PHOTO_LATITUDE when
 *     HasLongitude()/HasLatitude() is false (UPDATE clears old value; the
 *     column IS present with a null ValueObject, NOT omitted).
 *   - Double-source specials: PHOTO_MEDIA_SUFFIX comes from
 *     ScannerUtils::GetFileExtension(metadata.GetFileName()) (NOT the
 *     fileExt_ member); PHOTO_ASPECT_RATIO is recomputed via
 *     MediaFileUtils::CalculateAspectRatio(height, width) (NOT the
 *     aspectRatio_ member).
 *   - Conditional segments: PHOTO_USER_COMMENT (skipPhoto && non-empty),
 *     PHOTO_SUBTYPE (!= 0), LOCAL_ASSET_SIZE (!= 0).
 *   - PHOTO_META_DATE_MODIFIED is a current timestamp (non-deterministic):
 *     locked as "column present && value > 0", never an exact value.
 */
class MediaScannerDbGoldenTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};
}  // namespace OHOS::Media
#endif  // OHOS_MEDIA_SCANNER_DB_GOLDEN_TEST_H
