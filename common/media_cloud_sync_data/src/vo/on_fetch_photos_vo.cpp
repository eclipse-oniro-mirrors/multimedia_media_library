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

#define MLOG_TAG "Media_Cloud_Vo"

#include "on_fetch_photos_vo.h"

#include <sstream>

#include "media_itypes_utils.h"
#include "media_log.h"
#include "itypes_util.h"
#include "media_file_utils.h"
#include "sca_detail_vo.h"

namespace OHOS::Media::CloudSync {
bool OnFetchPhotosVo::MarshallingBasicInfo(Parcel &parcel) const
{
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->cloudId), false, "cloudId");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->fileName), false, "fileName");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->fileSourcePath), false, "fileSourcePath");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->mimeType), false, "mimeType");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->editDataCamera), false, "editDataCamera");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->dateYear), false, "dateYear");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->dateMonth), false, "dateMonth");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->dateDay), false, "dateDay");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->localPath), false, "localPath");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteDouble(this->latitude), false, "latitude");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteDouble(this->longitude), false, "longitude");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->description), false, "description");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteString(this->source), false, "source");
    return true;
}

bool OnFetchPhotosVo::MarshallingAttributesInfo(Parcel &parcel) const
{
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt32(this->fileId), false, "fileId");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt32(this->fileType), false, "fileType");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt32(this->duration), false, "duration");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->fixVersion), false, "fixVersion");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->version), false, "version");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->size), false, "size");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->lcdSize), false, "lcdSize");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->thmSize), false, "thmSize");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->createTime), false, "createTime");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->dualEditTime), false, "dualEditTime");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt64(this->recycledTime), false, "recycledTime");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteInt32(this->exifRotate), false, "exifRotate");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteBool(this->isDelete), false, "isDelete");
    // Safe Album: risk status for children's watch

    return true;
}

bool OnFetchPhotosVo::ReadBasicInfo(Parcel &parcel)
{
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->cloudId), false, "cloudId");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->fileName), false, "fileName");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->fileSourcePath), false, "fileSourcePath");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->mimeType), false, "mimeType");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->editDataCamera), false, "editDataCamera");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->dateYear), false, "dateYear");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->dateMonth), false, "dateMonth");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->dateDay), false, "dateDay");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->localPath), false, "localPath");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadDouble(this->latitude), false, "latitude");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadDouble(this->longitude), false, "longitude");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->description), false, "description");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadString(this->source), false, "source");
    return true;
}

bool OnFetchPhotosVo::ReadAttributesInfo(Parcel &parcel)
{
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt32(this->fileId), false, "fileId");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt32(this->fileType), false, "fileType");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt32(this->duration), false, "duration");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->fixVersion), false, "fixVersion");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->version), false, "version");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->size), false, "size");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->lcdSize), false, "lcdSize");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->thmSize), false, "thmSize");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->createTime), false, "createTime");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->dualEditTime), false, "dualEditTime");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt64(this->recycledTime), false, "recycledTime");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadInt32(this->exifRotate), false, "exifRotate");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadBool(this->isDelete), false, "isDelete");
    // Safe Album: risk status for children's watch
    return true;
}

bool OnFetchPhotosVo::Unmarshalling(MessageParcel &parcel)
{
    CHECK_AND_RETURN_RET_LOG(this->ReadBasicInfo(parcel), false, "ReadBasicInfo");
    CHECK_AND_RETURN_RET_LOG(this->ReadAttributesInfo(parcel), false, "ReadAttributesInfo");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadBool(this->hasAttributes), false, "hasAttributes");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadBool(this->hasproperties), false, "hasproperties");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadBool(this->isFavorite), false, "isFavorite");
    CHECK_AND_RETURN_RET_LOG(parcel.ReadBool(this->isRecycle), false, "isRecycle");
    CHECK_AND_RETURN_RET_LOG(
        IPC::ITypeMediaUtil::Unmarshalling<std::string>(this->sourceAlbumIds, parcel), false, "sourceAlbumIds");
    CHECK_AND_RETURN_RET_LOG(ITypesUtil::Unmarshalling(stringfields, parcel), false, "stringfields");
    CHECK_AND_RETURN_RET_LOG(ITypesUtil::Unmarshalling(int64fields, parcel), false, "int64fields");
    CHECK_AND_RETURN_RET_LOG(this->UnmarshallSharePhotoDetailVo(parcel), false, "sharePhotoDetailOp");
    return true;
}

bool OnFetchPhotosVo::Marshalling(MessageParcel &parcel) const
{
    CHECK_AND_RETURN_RET_LOG(this->MarshallingBasicInfo(parcel), false, "MarshallingBasicInfo");
    CHECK_AND_RETURN_RET_LOG(this->MarshallingAttributesInfo(parcel), false, "MarshallingAttributesInfo");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteBool(this->hasAttributes), false, "hasAttributes");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteBool(this->hasproperties), false, "hasproperties");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteBool(this->isFavorite), false, "isFavorite");
    CHECK_AND_RETURN_RET_LOG(parcel.WriteBool(this->isRecycle), false, "isRecycle");
    CHECK_AND_RETURN_RET_LOG(
        IPC::ITypeMediaUtil::Marshalling<std::string>(this->sourceAlbumIds, parcel), false, "sourceAlbumIds");
    CHECK_AND_RETURN_RET_LOG(ITypesUtil::Marshalling(stringfields, parcel), false, "stringfields");
    CHECK_AND_RETURN_RET_LOG(ITypesUtil::Marshalling(int64fields, parcel), false, "int64fields");
    CHECK_AND_RETURN_RET_LOG(this->MarshallSharePhotoDetailVo(parcel), false, "sharePhotoDetailOp");
    return true;
}

void OnFetchPhotosVo::GetBasicInfo(std::stringstream &ss) const
{
    ss << "\"cloudId\": \"" << cloudId << "\","
       << "\"fileName\": \"" << MediaFileUtils::DesensitizeName(fileName) << "\","
       << "\"mimeType\": \"" << mimeType << "\","
       << "\"editDataCamera\": \"" << editDataCamera << "\","
       << "\"dateYear\": \"" << dateYear << "\","
       << "\"dateMonth\": \"" << dateMonth << "\","
       << "\"dateDay\": \"" << dateDay << "\","
       << "\"fileId\": \"" << fileId << "\","
       << "\"fileType\": \"" << fileType << "\","
       << "\"fixVersion\": \"" << fixVersion << "\","
       << "\"duration\": \"" << duration << "\",";
    return;
}

void OnFetchPhotosVo::GetAttributesInfo(std::stringstream &ss) const
{
    ss << "\"version\": \"" << version << "\","
       << "\"size\": \"" << size << "\","
       << "\"lcdSize\": \"" << lcdSize << "\","
       << "\"thmSize\": \"" << thmSize << "\","
       << "\"createTime\": \"" << createTime << "\","
       << "\"dualEditTime\": \"" << dualEditTime << "\","
       << "\"recycledTime\": \"" << recycledTime << "\","
       << "\"exifRotate\": \"" << exifRotate << "\","
       << "\"isDelete\": \"" << isDelete << "\","
       << "\"hasAttributes\": \"" << hasAttributes << "\","
       << "\"hasproperties\": \"" << hasproperties << "\","
       << "\"isFavorite\": \"" << isFavorite << "\","
       << "\"isRecycle\": \"" << isRecycle << "\","
       << "\"description\": \"" << description << "\","
       << "\"DeviceName\": \"" << source << "\",";
    return;
}

std::string OnFetchPhotosVo::ToString() const
{
    std::stringstream ss;
    ss << "{";
    this->GetBasicInfo(ss);
    this->GetAttributesInfo(ss);
    this->GetAttributesHashMap(ss);
    ss << "\"AlbumIds\":[";
    for (uint32_t i = 0; i < sourceAlbumIds.size(); i++) {
        if (i != sourceAlbumIds.size() - 1) {
            ss << "\"" << sourceAlbumIds[i] << "\",";
            continue;
        }
        ss << "\"" << sourceAlbumIds[i] << "\"";
    }
    ss << "],";
    ss << "\"sharePhotoDetailOp\": \"" << SharePhotoDetailVoToString() << "\",";
    ss << "}";
    return ss.str();
}

void OnFetchPhotosVo::GetAttributesHashMap(std::stringstream &ss) const
{
    ss << "\"stringfields\": {";
    for (const auto &node : this->stringfields) {
        ss << "\"" << node.first << "\": ";
        ss << "\"" << node.second << "\", ";
    }
    ss << "},";
    ss << "\"int64fields\": {";
    for (const auto &node : this->int64fields) {
        ss << "\"" << node.first << "\": ";
        ss << node.second << ", ";
    }
    ss << "}";
    return;
}

void OnFetchPhotosVo::InitSharePhotoDetailVo(int32_t isShared)
{
    CHECK_AND_RETURN(isShared == 1);
    CHECK_AND_RETURN(!this->sharePhotoDetailOp.has_value());
    this->sharePhotoDetailOp = SharePhotoDetailVo();
}

// share 明细的 parcel gating 为显式 hasShareDetail 布尔：
// sharePhotoDetailOp 仅在 isShared==1 时初始化，与原 isShared==1 判断等价
bool OnFetchPhotosVo::MarshallSharePhotoDetailVo(MessageParcel &parcel) const
{
    bool hasShareDetail = this->sharePhotoDetailOp.has_value();
    CHECK_AND_RETURN_RET_LOG(parcel.WriteBool(hasShareDetail), false, "hasShareDetail");
    CHECK_AND_RETURN_RET(hasShareDetail, true);
    CHECK_AND_RETURN_RET_LOG(this->sharePhotoDetailOp.value().Marshalling(parcel), false, "sharePhotoDetailOp");
    return true;
}

bool OnFetchPhotosVo::UnmarshallSharePhotoDetailVo(MessageParcel &parcel)
{
    bool hasShareDetail = false;
    CHECK_AND_RETURN_RET_LOG(parcel.ReadBool(hasShareDetail), false, "hasShareDetail");
    CHECK_AND_RETURN_RET(hasShareDetail, true);
    this->sharePhotoDetailOp = SharePhotoDetailVo();
    CHECK_AND_RETURN_RET_LOG(this->sharePhotoDetailOp.value().Unmarshalling(parcel), false, "sharePhotoDetailOp");
    return true;
}

std::string OnFetchPhotosVo::SharePhotoDetailVoToString() const
{
    CHECK_AND_RETURN_RET(this->sharePhotoDetailOp.has_value(), "");
    return this->sharePhotoDetailOp.value().ToString();
}
}  // namespace OHOS::Media::CloudSync