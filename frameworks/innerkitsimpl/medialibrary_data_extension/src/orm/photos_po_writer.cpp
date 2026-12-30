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
#define MLOG_TAG "Media_ORM"

#include "photos_po_writer.h"

namespace OHOS::Media::ORM {
// Get 侧统一出口：按成员类型编译期重载分派，替代逐字段手写 to_string/直赋两分支
static inline std::string ToStringVal(const std::string &v)
{
    return v;
}
static inline std::string ToStringVal(int32_t v)
{
    return std::to_string(v);
}
static inline std::string ToStringVal(int64_t v)
{
    return std::to_string(v);
}
// 占位重载：当前 double 字段（latitude/longitude）均排除在宏清单外（精度格式化走原路径），
// 若未来 double 字段需精度格式化，须走排除路径或给宏增加 GET 定制位。
static inline std::string ToStringVal(double v)
{
    return std::to_string(v);
}

int32_t PhotosPoWriter::SetMemberVariable(
    const std::string &name, std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool isIdentify = false;
    auto it = this->HANDLERS.find(name);
    if (it != this->HANDLERS.end()) {
        (this->*(it->second.funSetPtr))(val);
        isIdentify = true;
    }
    auto extraIt = this->EXTRA_HANDLERS.find(name);
    if (extraIt != this->EXTRA_HANDLERS.end()) {
        (this->*(extraIt->second.funSetPtr))(val);
        isIdentify = true;
    }
    CHECK_AND_RETURN_RET(!isIdentify, E_OK);
    // set columnName and columnValue to attributes
    std::string columnValue = "";
    if (std::holds_alternative<int32_t>(val)) {
        columnValue = std::to_string(std::get<int32_t>(val));
    } else if (std::holds_alternative<int64_t>(val)) {
        columnValue = std::to_string(std::get<int64_t>(val));
    } else if (std::holds_alternative<double>(val)) {
        columnValue = std::to_string(std::get<double>(val));
    } else if (std::holds_alternative<std::string>(val)) {
        columnValue = std::get<std::string>(val);
    } else {
        MEDIA_ERR_LOG("PhotosPoWriter: SetMemberVariable: variant type is not supported");
    }
    CHECK_AND_RETURN_RET(!columnValue.empty(), E_OK);
    this->photosPo_.attributes[name] = columnValue;
    return E_OK;
}

std::unordered_map<std::string, std::string> PhotosPoWriter::ToMap(bool isIdentifyOnly)
{
    std::string val;
    std::unordered_map<std::string, std::string> res;
    for (const auto &pair : HANDLERS) {
        CHECK_AND_CONTINUE((this->*(pair.second.funGetPtr))(val));
        res[pair.first] = val;
    }
    // isIdentifyOnly is true, only return identify column values.
    CHECK_AND_RETURN_RET(!isIdentifyOnly, res);
    bool isValid = true;
    for (const auto &pair : this->photosPo_.attributes) {
        isValid = res.find(pair.first) == res.end();
        CHECK_AND_CONTINUE(isValid);  // if key is already in res, skip to avoid overwriting.
        res[pair.first] = pair.second;
    }
    return res;
}

/* 常规字段 Set/Get：由 photos_orm_fields.h 的 X-macro 清单展开（77 对） */
PHOTOS_PO_FIELDS_LIST(PHOTOS_PO_DEFINE)

/* ---- 以下为排除字段的旧定义，保留原路径（见 orm-po-xmacro-design.md §3） ---- */

void PhotosPoWriter::SetMediaFilePath(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<std::string>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.data = std::get<std::string>(val);
}

bool PhotosPoWriter::GetMediaFilePath(std::string &val)
{
    CHECK_AND_RETURN_RET(this->photosPo_.data.has_value(), false);
    val = this->photosPo_.data.value();
    return true;
}

void PhotosPoWriter::SetMediaTitle(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<std::string>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.title = std::get<std::string>(val);
}

bool PhotosPoWriter::GetMediaTitle(std::string &val)
{
    CHECK_AND_RETURN_RET(photosPo_.title.has_value(), false);
    val = photosPo_.title.value();
    return true;
}

void PhotosPoWriter::SetLatitude(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<double>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.latitude = std::get<double>(val);
}
bool PhotosPoWriter::GetLatitude(std::string &val)
{
    CHECK_AND_RETURN_RET(photosPo_.latitude.has_value(), false);
    val = GetStringValByPrecision(photosPo_.latitude.value(), this->PRECISION_LOCATION);
    return true;
}
void PhotosPoWriter::SetLongitude(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<double>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.longitude = std::get<double>(val);
}
bool PhotosPoWriter::GetLongitude(std::string &val)
{
    CHECK_AND_RETURN_RET(photosPo_.longitude.has_value(), false);
    val = GetStringValByPrecision(photosPo_.longitude.value(), this->PRECISION_LOCATION);
    return true;
}

void PhotosPoWriter::SetMediaId(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<int32_t>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.fileId = std::get<int32_t>(val);
}
bool PhotosPoWriter::GetMediaId(std::string &val)
{
    CHECK_AND_RETURN_RET(photosPo_.fileId.has_value(), false);
    val = std::to_string(this->photosPo_.fileId.value());
    return true;
}
void PhotosPoWriter::SetCloudId(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<std::string>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.cloudId = std::get<std::string>(val);
}
bool PhotosPoWriter::GetCloudId(std::string &val)
{
    CHECK_AND_RETURN_RET(photosPo_.cloudId.has_value(), false);
    val = this->photosPo_.cloudId.value();
    return true;
}

void PhotosPoWriter::SetAlbumCloudId(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<std::string>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.albumCloudId = std::get<std::string>(val);
}
bool PhotosPoWriter::GetAlbumCloudId(std::string &val)
{
    CHECK_AND_RETURN_RET(photosPo_.albumCloudId.has_value(), false);
    val = this->photosPo_.albumCloudId.value();
    return true;
}
void PhotosPoWriter::SetlPath(std::variant<int32_t, int64_t, double, std::string> &val)
{
    bool errConn = !std::holds_alternative<std::string>(val);
    CHECK_AND_RETURN(!errConn);
    this->photosPo_.albumLPath = std::get<std::string>(val);
}
bool PhotosPoWriter::GetlPath(std::string &val)
{
    CHECK_AND_RETURN_RET(photosPo_.albumLPath.has_value(), false);
    val = this->photosPo_.albumLPath.value();
    return true;
}

std::string PhotosPoWriter::GetStringValByPrecision(const double doubleVal, const int32_t precision)
{
    std::stringstream stream;
    stream.precision(precision);
    stream << doubleVal;
    return stream.str();
}
}  // namespace OHOS::Media::ORM
