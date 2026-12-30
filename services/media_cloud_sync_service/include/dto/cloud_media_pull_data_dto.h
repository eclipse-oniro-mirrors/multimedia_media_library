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

#ifndef OHOS_MEDIA_CLOUDSYNC_CLOUD_MEDIA_PULL_DATA_H
#define OHOS_MEDIA_CLOUDSYNC_CLOUD_MEDIA_PULL_DATA_H

#include <optional>
#include <string>
#include <vector>
#include <sstream>

#include "cloud_media_define.h"
#include "photo_album_po.h"
#include "photos_po.h"
#include "photo_album_dto.h"


namespace OHOS::Media::CloudSync {
using namespace OHOS::Media::ORM;

class SharePhotoDetailDto {
public:
    std::string attributesShareOwnerInfo;         /* share_owner_info */
    std::string attributesShareAlbumOwner;        /* share_album_owner */
    int64_t attributesShareDateDay{0};            /* share_date_day */
    int64_t attributesShareGroup{0};              /* share_group */
    // Shared Album Risk Control
    std::vector<ScaDetailDataDto> scaDetailDataList;
    std::string currentUserId;                    /* 当前用户ID，用于角色判定 */
    std::string mediaCreateId;                    /* 资产创建者ID */

public:
    virtual ~SharePhotoDetailDto() = default;
    std::string ToString() const;
};

class EXPORT CloudMediaPullDataDto {
public:
    std::optional<PhotoAlbumPo> albumInfoOp;
    std::optional<PhotosPo> localPhotosPoOp;

public:
    // key
    std::string cloudId;
    // basic
    bool basicIsDelete{false};
    int64_t basicSize{-1};
    std::string basicDisplayName;
    std::string basicMimeType;
    std::string basicDeviceName;
    int64_t modifiedTime{-1};
    int64_t basicEditedTime{-1};
    int64_t basicCreatedTime{-1};
    int64_t dateTaken{-1};
    int32_t basicIsFavorite{-1};
    int32_t basicIsRecycle{-1};
    int64_t basicRecycledTime{-1};
    std::string basicDescription;
    int32_t basicFileType{-1};
    std::string basicFileName;
    int64_t basicCloudVersion{-1};
    int32_t duration{-1};                         /* duration */
    // "attributes"
    bool hasAttributes{false};
    std::string attributesPath;                   /* data */
    std::string attributesDateYear;               /* date_year */
    std::string attributesDateMonth;              /* date_month */
    std::string attributesDateDay;                /* date_day */
    int32_t exifRotate{-1};                       /* exif_rotate*/
    int32_t attributesFileId{-1};                 /* file_id */
    std::string attributesCloudId;                /* cloud_id */
    std::string attributesOriginCloudId;          /* origin cloud_id */

    int32_t attributesFixVersion{-1};
    std::string attributesEditDataCamera;
    std::vector<std::string> attributesSrcAlbumIds;
    int32_t attributesFileSourceType{0};          /* file_source_type */
    std::string attributesStoragePath;            /* storage_path */

    // Safe Album: critical type for children's watch
    // is_critical 落库由 CompensateAttIsCritical 从 photo_risk_status 派生（无独立云侧成员）
    std::optional<SharePhotoDetailDto> sharePhotoDetailDtoOp;  /* 共享照片风控详情，isShared时有效 */
    // "properties"
    bool hasProperties{false};
    std::string propertiesSourceFileName;
    std::string propertiesSourcePath;
    double latitude;
    double longitude;

    // local data
    int32_t localFileId{-1};
    std::string localPath;
    int64_t localSize{-1};
    int64_t lcdSize{-1};
    int64_t thmSize{-1};
    int32_t localMediaType{-1};
    std::string localDateAdded;
    std::string localDateModified;
    int32_t localDirty{-1};
    int32_t localPosition{-1};
    int32_t localOwnerAlbumId;
    int32_t localOrientation{-1};
    int32_t localThumbState{-1};
    std::string localOriginalAssetCloudId;
    int32_t localExifRotate{-1};
    int32_t localSubtype{-1};
    int32_t localMovingPhotoEffectMode{-1};
    int32_t localOriginalSubtype{-1};
    std::string localDisplayName;
    // 动态列通道：键→值的转换规格由 PHOTOS_SYNC_COLUMN_REGISTRY（photos_sync_column_registry.h）
    // 驱动，parcel 为长度前缀布局
    std::map<std::string, std::string> stringfields;
    std::map<std::string, int64_t> int64fields;

public:  // basic function
    std::string ToString() const;
    bool IsHiddenAsset() const;
    bool IsVideoAsset();
    bool FindAlbumCloudId(std::string &albumCloudId);
    bool FindAlbumUploadStatus() const;
    bool GetIsRecycleUpdated() const;
    void SetIsRecycleUpdated(bool isRecycleUpdated);

private:
    void GetBasicInfo(std::stringstream &ss) const;
    void GetAttributesInfo(std::stringstream &ss) const;
    void GetPropertiesInfo(std::stringstream &ss) const;
    void GetCloudInfo(std::stringstream &ss) const;
    void GetAlbumIds(std::stringstream &ss) const;
    bool isRecycleUpdated{false};
    void GetAttributesHashMap(std::stringstream &ss) const;
};

// 服务侧消费点统一经 maps 通道读取（键=注册表 dbColumn，缺键返回默认值）
inline int64_t GetDtoInt64Field(const CloudMediaPullDataDto &data, const std::string &key, int64_t defaultValue)
{
    auto it = data.int64fields.find(key);
    return (it != data.int64fields.end()) ? it->second : defaultValue;
}

inline std::string GetDtoStringField(const CloudMediaPullDataDto &data, const std::string &key,
    const std::string &defaultValue = "")
{
    auto it = data.stringfields.find(key);
    return (it != data.stringfields.end()) ? it->second : defaultValue;
}
}  // namespace OHOS::Media::CloudSync
#endif  // OHOS_MEDIA_CLOUDSYNC_CLOUD_MEDIA_PULL_DATA_H
