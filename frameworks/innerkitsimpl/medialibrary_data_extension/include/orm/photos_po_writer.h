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

#ifndef OHOS_MEDIA_ORM_PHOTOS_PO_WRITER_H
#define OHOS_MEDIA_ORM_PHOTOS_PO_WRITER_H

#include <string>
#include <map>

#include "media_column.h"
#include "i_object_writer.h"
#include "medialibrary_errno.h"
#include "media_log.h"
#include "photos_po.h"
#include "cloud_media_define.h"
#include "photos_orm_fields.h"

namespace OHOS::Media::ORM {
class EXPORT PhotosPoWriter : public IObjectWriter {
private:
    PhotosPo &photosPo_;

public:
    explicit PhotosPoWriter(PhotosPo &photosPo) : photosPo_(photosPo)
    {}
    virtual ~PhotosPoWriter() = default;

public:
    std::map<std::string, MediaColumnType::DataType> GetColumns() override
    {
        return MediaColumnType::PHOTOS_COLUMNS;
    }
    int32_t SetMemberVariable(
        const std::string &name, std::variant<int32_t, int64_t, double, std::string> &val) override;
    /**
    * @param isIdentifyOnly true: only get identify columns; false: get all columns.
    */
    std::unordered_map<std::string, std::string> ToMap(bool isIdentifyOnly = true);

private:
    using SetHandle = void (PhotosPoWriter::*)(std::variant<int32_t, int64_t, double, std::string> &);
    using GetHandle = bool (PhotosPoWriter::*)(std::string &);
    struct GetSetNode {
        GetHandle funGetPtr;
        SetHandle funSetPtr;
    };
    const std::map<std::string, GetSetNode> HANDLERS = {
        PHOTOS_PO_FIELDS_LIST(PHOTOS_PO_HANDLER)
        // ---- 排除字段残留条目，保留原函数与原名（见 orm-po-xmacro-design.md §3） ----
        {PhotoColumn::MEDIA_FILE_PATH, {&PhotosPoWriter::GetMediaFilePath, &PhotosPoWriter::SetMediaFilePath}},
        {PhotoColumn::MEDIA_TITLE, {&PhotosPoWriter::GetMediaTitle, &PhotosPoWriter::SetMediaTitle}},
        {PhotoColumn::PHOTO_LATITUDE, {&PhotosPoWriter::GetLatitude, &PhotosPoWriter::SetLatitude}},
        {PhotoColumn::PHOTO_LONGITUDE, {&PhotosPoWriter::GetLongitude, &PhotosPoWriter::SetLongitude}},
        {MediaColumn::MEDIA_ID, {&PhotosPoWriter::GetMediaId, &PhotosPoWriter::SetMediaId}},
        {PhotoColumn::PHOTO_CLOUD_ID, {&PhotosPoWriter::GetCloudId, &PhotosPoWriter::SetCloudId}},
    };
    const std::map<std::string, GetSetNode> EXTRA_HANDLERS = {
        {"album_cloud_id", {&PhotosPoWriter::GetAlbumCloudId, &PhotosPoWriter::SetAlbumCloudId}},
        {"lpath", {&PhotosPoWriter::GetlPath, &PhotosPoWriter::SetlPath}},
    };
    const int32_t PRECISION_LOCATION = 15; // The precision of latitude and longitude is 15 digits.

private:
    PHOTOS_PO_FIELDS_LIST(PHOTOS_PO_DECL)
    // ---- 排除字段的旧声明保留，走原路径 ----
    void SetMediaFilePath(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetMediaFilePath(std::string &val);
    void SetMediaTitle(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetMediaTitle(std::string &val);
    void SetLatitude(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetLatitude(std::string &val);
    void SetLongitude(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetLongitude(std::string &val);
    void SetMediaId(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetMediaId(std::string &val);
    void SetCloudId(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetCloudId(std::string &val);
    void SetAlbumCloudId(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetAlbumCloudId(std::string &val);
    void SetlPath(std::variant<int32_t, int64_t, double, std::string> &val);
    bool GetlPath(std::string &val);
    std::string GetStringValByPrecision(const double doubleVal, const int32_t precision);
};
}  // namespace OHOS::Media::ORM
#endif  // OHOS_MEDIA_ORM_PHOTOS_PO_WRITER_H
