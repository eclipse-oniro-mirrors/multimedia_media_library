/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIA_ORM_PHOTOS_PO_H
#define OHOS_MEDIA_ORM_PHOTOS_PO_H

#include <string>
#include <vector>
#include <sstream>
#include "cloud_media_define.h"
#include "photo_album_po.h"
#include "photos_orm_fields.h"

namespace OHOS::Media::ORM {
class EXPORT PhotosPo {
public:
    /* 常规字段：由 photos_orm_fields.h 的 X-macro 清单展开（77 个成员） */
    PHOTOS_PO_FIELDS_LIST(PHOTOS_PO_MEMBER)

    /* ---- 以下为排除字段，保留原声明（见 orm-po-xmacro-design.md §3） ---- */
    std::optional<std::string> data;                  // PhotoColumn::MEDIA_FILE_PATH,
    std::optional<std::string> title;                 // PhotoColumn::MEDIA_TITLE;
    std::optional<double> latitude;                   // PhotoColumn::PHOTO_LATITUDE;
    std::optional<double> longitude;                  // PhotoColumn::PHOTO_LONGITUDE;
    std::optional<int64_t> baseVersion;               // PhotoColumn::PHOTO_CLOUD_VERSION
    std::optional<std::string> recordType;            // PhotoColumn::PHOTO_CLOUD_ID
    std::optional<std::string> recordId;              // PhotoColumn::PHOTO_CLOUD_ID
    std::optional<bool> isNew;
    std::optional<int32_t> shareRiskStatus;
    std::optional<std::string> shareRiskType;
    std::optional<int32_t> photoVisibility;            // PhotoColumn::PHOTO_VISIBILITY

    /* keep cloud_id at the last; so RecordToValueBucket can skip it*/
    std::optional<int32_t> fileId;       //  MediaColumn::MEDIA_ID;
    std::optional<std::string> cloudId;  // PhotoColumn::PHOTO_CLOUD_ID

    /* Photo Album */
    std::optional<std::string> albumCloudId;  // SetSourceAlbum()函数相关
    std::optional<std::string> albumLPath;

    /* exit transcode file */
    std::optional<int32_t> exitTranscodeFile;

    /* Photo Map */
    std::vector<std::string> removeAlbumCloudId;

    // All the properties in the photo table are optional.
    // If they are not set, they will not be updated in the database.
    std::unordered_map<std::string, std::string> attributes;

    // 资产关联的相册信息
    std::optional<PhotoAlbumPo> albumInfoOp;

private:
    void GetAlbumInfo(std::stringstream &ss) const;
    void GetBasicInfo(std::stringstream &ss) const;
    void GetPropertiesInfo(std::stringstream &ss) const;
    void GetAttributesInfo(std::stringstream &ss) const;
    void GetCloudInfo(std::stringstream &ss) const;
    void GetRemoveAlbumCloudInfo(std::stringstream &ss) const;

public:  // basic function
    std::string ToString() const;
    bool IsCloudAsset() const;
    int32_t TryGetMdirty() const;
    bool ShouldHandleAsMediaFile() const;
    bool ShouldHandleAsLakeFile() const;
    bool ShouldHandleAsFileManager() const;
    std::string BuildFileUri() const;
};
}  // namespace OHOS::Media::ORM
#endif  // OHOS_MEDIA_ORM_PHOTOS_PO_H
