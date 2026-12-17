// clipboard_1797236055781_o4sp6t.png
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

#ifndef PET_ALBUM_SOURCE_H
#define PET_ALBUM_SOURCE_H

#include <string>

#include "location_db_sqls.h"
#include "result_set_utils.h"
#include "rdb_helper.h"
#include "backup_const_column.h"

namespace OHOS {
namespace Media {
// Pet clone tests update cv_status during Preprocess cleanup, target db needs a lean copy.
const std::string CREATE_TAB_ANALYSIS_SEARCH_INDEX_FOR_ONCREATE =
    "CREATE TABLE IF NOT EXISTS " + ANALYSIS_SEARCH_INDEX_TABLE + " (" +
    "id INTEGER PRIMARY KEY AUTOINCREMENT, " +
    "file_id INTEGER, " +
    "cv_status INTEGER, " +
    "photo_status INTEGER);";

enum class InsertType {
    PHOTOS = 0,
    ANALYSIS_ALBUM,
    ANALYSIS_PHOTO_MAP,
    VISION_PET_TAG,
    VISION_PET_FACE,
    VISION_TOTAL,
};

class PetAlbumSource {
public:
    void Init(const std::string &path, const std::vector<std::string> &tableList);
    void Insert(const vector<string> &tableList, std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
    void InsertByType(InsertType insertType, std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
    void InsertPhoto(std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
    void InsertAnalysisAlbum(std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
    void InsertAnalysisPhotoMap(std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
    void InsertPetTag(std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
    void InsertPetFace(std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
    void InsertVisionTotal(std::shared_ptr<NativeRdb::RdbStore> rdbPtr);
public:
    std::shared_ptr<NativeRdb::RdbStore> cloneStorePtr_;
};

class PetAlbumOpenCall : public NativeRdb::RdbOpenCallback {
public:
    int32_t OnCreate(NativeRdb::RdbStore &rdbStore) override;
    int32_t OnUpgrade(NativeRdb::RdbStore &rdbStore, int oldVersion, int newVersion) override;
    void Init(const std::vector<std::string> &tableList);
    std::vector<std::string> createSqls_;
};
} // namespace Media
} // namespace OHOS
#endif // PET_ALBUM_SOURCE_H