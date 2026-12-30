/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIA_CLOUD_SYNC_ON_FETCH_PHOTOS_VO_H
#define OHOS_MEDIA_CLOUD_SYNC_ON_FETCH_PHOTOS_VO_H

#include <string>
#include <vector>
#include <sstream>

#include "i_media_parcelable.h"
#include "photos_vo.h"
#include "media_itypes_utils.h"
#include "cloud_media_define.h"
#include "sca_detail_vo.h"

namespace OHOS::Media::CloudSync {
class EXPORT OnFetchPhotosVo : public IPC::IMediaParcelable {
public:
    std::string cloudId;
    std::string fileName;
    std::string fileSourcePath;
    std::string mimeType;

    std::string editDataCamera;
    std::string dateYear;
    std::string dateMonth;
    std::string dateDay;
    std::string localPath;
    double latitude;
    double longitude;
    std::string description;
    std::string source;  // decice_name
    int32_t fileId;
    int32_t fileType;
    int32_t duration;
    int64_t fixVersion;
    int64_t version;
    int64_t size;
    int64_t lcdSize;
    int64_t thmSize;
    int64_t createTime;
    int64_t dualEditTime;
    int64_t recycledTime;
    int32_t exifRotate;
    bool isDelete;
    bool hasAttributes;
    bool hasproperties;
    bool isFavorite;
    bool isRecycle;
    std::vector<std::string> sourceAlbumIds;
    // 动态列通道：键→值的转换规格由 PHOTOS_SYNC_COLUMN_REGISTRY（photos_sync_column_registry.h）
    // 驱动，parcel 为长度前缀布局
    std::map<std::string, std::string> stringfields;
    std::map<std::string, int64_t> int64fields;
    // Safe Album: risk status for children's watch
    // is_critical 落库由 CompensateAttIsCritical 从 photo_risk_status 派生（client 侧无独立 isCritical 值）
    std::optional<SharePhotoDetailVo> sharePhotoDetailOp;

public:  // functions of Parcelable.
    virtual ~OnFetchPhotosVo() = default;
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;

public:  // basic functions
    std::string ToString() const;

public:
    void InitSharePhotoDetailVo(int32_t isShared);

private:
    bool MarshallSharePhotoDetailVo(MessageParcel &parcel) const;
    bool UnmarshallSharePhotoDetailVo(MessageParcel &parcel);
    std::string SharePhotoDetailVoToString() const;

private:
    bool MarshallingBasicInfo(Parcel &parcel) const;
    bool MarshallingAttributesInfo(Parcel &parcel) const;
    bool ReadBasicInfo(Parcel &parcel);
    bool ReadAttributesInfo(Parcel &parcel);
    void GetBasicInfo(std::stringstream &ss) const;
    void GetAttributesInfo(std::stringstream &ss) const;
    void GetAttributesHashMap(std::stringstream &ss) const;
};
}  // namespace OHOS::Media::CloudSync
#endif  // OHOS_MEDIA_CLOUD_SYNC_ON_FETCH_PHOTOS_VO_H