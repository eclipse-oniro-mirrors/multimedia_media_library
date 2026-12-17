/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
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

#include "analysis_data_pet_dao.h"

#include "medialibrary_unistore_manager.h"

#include "media_log.h"

namespace OHOS::Media::AnalysisData {
int32_t AnalysisDataPetDao::FixPetAnalysisDataAfterEdit(const std::string &fileId)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_ERR, "rdbStore is null");
    std::string resetStatusAndPet = RESET_TOTAL_PET_BY_FILE_ID;
    const std::vector<NativeRdb::ValueObject> bindArgs = {fileId};
    int64_t changedRowCount = 0;
    auto errCode = rdbStore->ExecuteForChangedRowCount(changedRowCount, resetStatusAndPet, bindArgs);
    CHECK_AND_RETURN_RET_LOG(errCode == NativeRdb::E_OK, errCode,
        "Failed to reset pet analysis status, fileId: %{public}s", fileId.c_str());
    CHECK_AND_RETURN_RET(changedRowCount > 0, E_OK);

    std::string clearPetFaceByFileId = DELETE_PET_FACE_BY_FILE_ID;
    errCode = rdbStore->ExecuteSql(clearPetFaceByFileId, bindArgs);
    CHECK_AND_RETURN_RET_LOG(errCode == NativeRdb::E_OK, errCode,
        "Failed to clear tab_analysis_pet_face, fileId: %{public}s", fileId.c_str());
    return E_OK;
}
} // namespace OHOS::Media::AnalysisData
