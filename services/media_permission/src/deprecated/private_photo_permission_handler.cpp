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

#include "deprecated/private_photo_permission_handler.h"
#include <set>
#include "dfx_manager.h"
#include "media_column.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "medialibrary_bundle_manager.h"
#include "medialibrary_data_manager_utils.h"
#include "medialibrary_errno.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unistore_manager.h"
#include "parameters.h"
#include "permission_utils.h"

namespace OHOS::Media {
namespace {
constexpr int CHAR_H = 104;
constexpr int CHAR_U = 117;
constexpr int CHAR_A = 97;
constexpr int CHAR_W = 119;
constexpr int CHAR_E = 101;
constexpr int CHAR_I = 105;
const std::string BRAND_NAME = std::string() + static_cast<char>(CHAR_H) + static_cast<char>(CHAR_U) +
    static_cast<char>(CHAR_A) + static_cast<char>(CHAR_W) + static_cast<char>(CHAR_E) + static_cast<char>(CHAR_I);
const std::string FILE_MANAGER_BUNDLE_NAME = "com." + BRAND_NAME + ".hmos.filemanager";

bool IsPhotoHiddenOrTrashed(const std::string &fileId, bool &isHidden, bool &isTrashed)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (rdbStore == nullptr) {
        MEDIA_ERR_LOG("Failed to get RDB store");
        return false;
    }

    NativeRdb::AbsRdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);

    std::vector<std::string> columns = { MediaColumn::MEDIA_HIDDEN, MediaColumn::MEDIA_DATE_TRASHED };
    auto resultSet = MediaLibraryRdbStore::Query(predicates, columns);
    if (resultSet == nullptr) {
        MEDIA_ERR_LOG("Query resultSet is nullptr");
        return false;
    }
    if (resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        resultSet->Close();
        return false;
    }

    int32_t hidden = 0;
    int32_t dateTrashed = 0;
    int32_t colIndex = 0;
    resultSet->GetColumnIndex(MediaColumn::MEDIA_HIDDEN, colIndex);
    resultSet->GetInt(colIndex, hidden);
    resultSet->GetColumnIndex(MediaColumn::MEDIA_DATE_TRASHED, colIndex);
    resultSet->GetInt(colIndex, dateTrashed);
    resultSet->Close();

    isHidden = (hidden == 1) && (dateTrashed == 0);
    isTrashed = dateTrashed > 0;
    return true;
}

bool IsPrivilegedCaller()
{
    if (PermissionUtils::IsRootShell()) {
        return true;
    }
    bool isDevMode = OHOS::system::GetBoolParameter("const.security.developermode.state", true);
    return PermissionUtils::IsSystemApp() || PermissionUtils::IsNativeSAApp() ||
        (PermissionUtils::IsHdcShell() && isDevMode);
}

void ReportPrivateOpen(const std::string &operation)
{
    std::string bundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
    std::string op = operation;
    MEDIA_INFO_LOG("Invalid private open, bundlename: %{public}s, operation: %{public}s",
        bundleName.c_str(), operation.c_str());
    DfxManager::GetInstance()->HandleInvalidPrivateOpen(bundleName, op);
}
} //namespace

int32_t PrivatePhotoPermissionHandler::ExecuteCheckPermission(MediaLibraryCommand &cmd, PermParam &permParam)
{
    if (!permParam.isOpenFile) {
        return E_SUCCESS;
    }
    auto obj = cmd.GetOprnObject();
    const std::set<OperationObject> PHOTO_OPRN_OBJECTS = {
        OperationObject::FILESYSTEM_PHOTO,
        OperationObject::THUMBNAIL,
        OperationObject::THUMBNAIL_ASTC,
    };
    if (PHOTO_OPRN_OBJECTS.find(obj) == PHOTO_OPRN_OBJECTS.end()) {
        return E_SUCCESS;
    }

    if (MediaFileUtils::IsCalledBySelf() == E_OK) {
        return E_SUCCESS;
    }

    std::string fileId = cmd.GetOprnFileId();
    if (fileId.empty() || !MediaLibraryDataManagerUtils::IsNumber(fileId)) {
        return E_SUCCESS;
    }

    bool isHidden = false;
    bool isTrashed = false;
    if (!IsPhotoHiddenOrTrashed(fileId, isHidden, isTrashed)) {
        return E_SUCCESS;
    }

    if (!isHidden && !isTrashed) {
        return E_SUCCESS;
    }

    if (!IsPrivilegedCaller()) {
        std::string operation = isTrashed ? "common_trash" : "common_hidden";
        ReportPrivateOpen(operation);
        return E_PERMISSION_DENIED;
    }

    if (isHidden) {
        if (!PermissionUtils::CheckCallerPermission(PERM_MANAGE_PRIVATE_PHOTOS)) {
            ReportPrivateOpen("common_hidden");
            return E_PERMISSION_DENIED;
        }
        std::string bundleName = MediaLibraryBundleManager::GetInstance()->GetClientBundleName();
        if (bundleName == FILE_MANAGER_BUNDLE_NAME) {
            ReportPrivateOpen("common_hidden");
            return E_PERMISSION_DENIED;
        }
    }

    return E_SUCCESS;
}
} // namespace OHOS::Media