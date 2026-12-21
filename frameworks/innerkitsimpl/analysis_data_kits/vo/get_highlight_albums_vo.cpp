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

#include "get_highlight_albums_vo.h"

#include <utility>

#include "abs_result_set.h"
#include "medialibrary_client_errno.h"
#include "message_parcel.h"
#include "rdb_errno.h"

namespace OHOS::Media {
using NativeRdb::ValueObject;

static constexpr uint32_t COVER_RESULT_VERSION = 1;

class HighlightCoverResultSet final : public NativeRdb::AbsResultSet {
public:
    HighlightCoverResultSet(std::vector<std::string> columns, std::vector<HighlightCoverRow> rows)
        : columns_(std::move(columns)), rows_(std::move(rows))
    {
        rowCount_ = static_cast<int>(rows_.size());
    }

    int GoToRow(int position) override
    {
        if (IsClosed()) {
            return NativeRdb::E_ALREADY_CLOSED;
        }
        if (position < 0 || position >= rowCount_) {
            if (position >= rowCount_ && rowCount_ > 0) {
                rowPos_ = rowCount_;
            }
            return NativeRdb::E_ROW_OUT_RANGE;
        }
        rowPos_ = position;
        return NativeRdb::E_OK;
    }

    int Get(int32_t column, ValueObject &value) override
    {
        const ValueObject *cell = nullptr;
        const int status = GetCell(column, cell);
        if (status != NativeRdb::E_OK) {
            return status;
        }
        if (cell == nullptr) {
            return NativeRdb::E_ERROR;
        }
        value = *cell;
        return NativeRdb::E_OK;
    }

    int GetColumnType(int column, NativeRdb::ColumnType &type) override
    {
        using NativeRdb::ColumnType;
        static constexpr ColumnType TYPES[] = {
            ColumnType::TYPE_NULL, ColumnType::TYPE_INTEGER, ColumnType::TYPE_FLOAT,
            ColumnType::TYPE_STRING, ColumnType::TYPE_INTEGER, ColumnType::TYPE_BLOB,
        };
        const ValueObject *cell = nullptr;
        const int status = GetCell(column, cell);
        if (status != NativeRdb::E_OK) {
            return status;
        }
        if (cell == nullptr) {
            return NativeRdb::E_ERROR;
        }
        const int32_t cellType = cell->GetType();
        if (cellType < 0 || static_cast<size_t>(cellType) >= sizeof(TYPES) / sizeof(TYPES[0])) {
            return NativeRdb::E_INVALID_OBJECT_TYPE;
        }
        type = TYPES[cellType];
        return NativeRdb::E_OK;
    }

    int GetSize(int column, size_t &size) override
    {
        const ValueObject *cell = nullptr;
        const int status = GetCell(column, cell);
        if (status != NativeRdb::E_OK) {
            return status;
        }
        if (cell == nullptr) {
            return NativeRdb::E_ERROR;
        }
        if (const auto *text = std::get_if<std::string>(&cell->value)) {
            size = text->size();
        } else if (const auto *blob = std::get_if<std::vector<uint8_t>>(&cell->value)) {
            size = blob->size();
        } else {
            return NativeRdb::E_INVALID_OBJECT_TYPE;
        }
        return NativeRdb::E_OK;
    }

    int Close() override
    {
        std::vector<HighlightCoverRow>().swap(rows_);
        return AbsResultSet::Close();
    }

protected:
    std::pair<int, std::vector<std::string>> GetColumnNames() override
    {
        if (IsClosed()) {
            return {NativeRdb::E_ALREADY_CLOSED, {}};
        }
        return {NativeRdb::E_OK, columns_};
    }

private:
    int GetCell(int column, const ValueObject *&cell) const
    {
        cell = nullptr;
        if (IsClosed()) {
            return NativeRdb::E_ALREADY_CLOSED;
        }
        if (rowPos_ < 0 || rowPos_ >= rowCount_ || static_cast<size_t>(rowPos_) >= rows_.size()) {
            return NativeRdb::E_ROW_OUT_RANGE;
        }
        if (column < 0 || static_cast<size_t>(column) >= columns_.size() ||
            static_cast<size_t>(column) >= rows_[rowPos_].size()) {
            return NativeRdb::E_COLUMN_OUT_RANGE;
        }
        cell = &rows_[rowPos_][column];
        return NativeRdb::E_OK;
    }

    std::vector<std::string> columns_;
    std::vector<HighlightCoverRow> rows_;
};

static bool WriteCell(Parcel &parcel, const ValueObject &cell)
{
    const int32_t type = cell.GetType();
    if (type > ValueObject::TYPE_BLOB || !parcel.WriteInt32(type)) {
        return false;
    }
    switch (type) {
        case ValueObject::TYPE_NULL:
            return true;
        case ValueObject::TYPE_INT:
            return parcel.WriteInt64(std::get<int64_t>(cell.value));
        case ValueObject::TYPE_DOUBLE:
            return parcel.WriteDouble(std::get<double>(cell.value));
        case ValueObject::TYPE_STRING:
            return parcel.WriteString(std::get<std::string>(cell.value));
        case ValueObject::TYPE_BOOL:
            return parcel.WriteBool(std::get<bool>(cell.value));
        case ValueObject::TYPE_BLOB:
            return parcel.WriteUInt8Vector(std::get<std::vector<uint8_t>>(cell.value));
        default:
            return false;
    }
}

template<typename T>
static bool ReadCellValue(Parcel &parcel, bool (Parcel::*reader)(T &), ValueObject &cell)
{
    T value {};
    if (!(parcel.*reader)(value)) {
        return false;
    }
    cell = ValueObject(std::move(value));
    return true;
}

static bool ReadCell(Parcel &parcel, ValueObject &cell)
{
    int32_t type = 0;
    if (!parcel.ReadInt32(type)) {
        return false;
    }
    switch (type) {
        case ValueObject::TYPE_NULL:
            return true;
        case ValueObject::TYPE_INT:
            return ReadCellValue(parcel, &Parcel::ReadInt64, cell);
        case ValueObject::TYPE_DOUBLE:
            return ReadCellValue(parcel, &Parcel::ReadDouble, cell);
        case ValueObject::TYPE_STRING:
            return ReadCellValue(parcel, &Parcel::ReadString, cell);
        case ValueObject::TYPE_BOOL:
            return ReadCellValue(parcel, &Parcel::ReadBool, cell);
        case ValueObject::TYPE_BLOB: {
            std::vector<uint8_t> value;
            if (!parcel.ReadUInt8Vector(&value)) {
                return false;
            }
            cell = ValueObject(std::move(value));
            return true;
        }
        default:
            return false;
    }
}

bool GetHighlightAlbumsReqBody::Unmarshalling(MessageParcel &parcel)
{
    uint32_t count = 0;
    if (!parcel.ReadInt32(infoType) || !parcel.ReadUint32(count) || count > MAX_ALBUM_COUNT ||
        parcel.GetReadableBytes() != count * sizeof(int32_t)) {
        return false;
    }
    albumIds.resize(count);
    for (int32_t &albumId : albumIds) {
        if (!parcel.ReadInt32(albumId) || albumId <= 0) {
            return false;
        }
    }
    return true;
}

bool GetHighlightAlbumsReqBody::Marshalling(MessageParcel &parcel) const
{
    if (albumIds.size() > MAX_ALBUM_COUNT || !parcel.WriteInt32(infoType) ||
        !parcel.WriteUint32(static_cast<uint32_t>(albumIds.size()))) {
        return false;
    }
    for (int32_t albumId : albumIds) {
        if (!parcel.WriteInt32(albumId)) {
            return false;
        }
    }
    return true;
}

bool GetHighlightAlbumsRespBody::SetColumns(const std::vector<std::string> &columns)
{
    if (columns.size() != COVER_COLUMN_COUNT || payload_ != nullptr) {
        return false;
    }
    auto payload = std::make_shared<MessageParcel>();
    if (!payload->SetMaxCapacity(payload->GetRawDataCapacity()) || !payload->WriteStringVector(columns)) {
        return false;
    }
    payload_ = std::move(payload);
    return true;
}

bool GetHighlightAlbumsRespBody::AppendRow(const HighlightCoverRow &row)
{
    if (payload_ == nullptr || row.size() != COVER_COLUMN_COUNT) {
        return false;
    }
    for (const auto &value : row) {
        if (!WriteCell(*payload_, value)) {
            payload_.reset();
            rowCount_ = 0;
            return false;
        }
    }
    ++rowCount_;
    return true;
}

int32_t GetHighlightAlbumsRespBody::CreateResultSet(int32_t ipcStatus,
    std::shared_ptr<NativeRdb::ResultSet> &resultSet)
{
    resultSet.reset();
    switch (ipcStatus) {
        case E_OK: {
            auto data = std::move(coverData_);
            if (data == nullptr) {
                return JS_E_INNER_FAIL;
            }
            resultSet = std::make_shared<HighlightCoverResultSet>(std::move(data->columns), std::move(data->rows));
            return E_OK;
        }
        case E_PERMISSION_DENIED:
        case OHOS_PERMISSION_DENIED_CODE:
            return OHOS_PERMISSION_DENIED_CODE;
        case -E_CHECK_SYSTEMAPP_FAIL:
        case E_CHECK_SYSTEMAPP_FAIL:
            return E_CHECK_SYSTEMAPP_FAIL;
        case E_INVALID_PARAM:
            return JS_E_PARAM_INVALID;
        default:
            return JS_E_INNER_FAIL;
    }
}

bool GetHighlightAlbumsRespBody::Marshalling(MessageParcel &parcel) const
{
    return payload_ != nullptr && parcel.WriteUint32(COVER_RESULT_VERSION) &&
        parcel.WriteInt32(rowCount_) && parcel.WriteUint32(static_cast<uint32_t>(payload_->GetDataSize())) &&
        parcel.WriteRawData(reinterpret_cast<const void *>(payload_->GetData()), payload_->GetDataSize());
}

bool GetHighlightAlbumsRespBody::Unmarshalling(MessageParcel &parcel)
{
    coverData_.reset();
    uint32_t version = 0;
    int32_t rowCount = 0;
    uint32_t size = 0;
    if (!parcel.ReadUint32(version) || version != COVER_RESULT_VERSION ||
        !parcel.ReadInt32(rowCount) || rowCount < 0 || !parcel.ReadUint32(size) ||
        size == 0 || size > parcel.GetRawDataCapacity()) {
        return false;
    }
    const void *data = parcel.ReadRawData(size);
    Parcel payload;
    if (data == nullptr || !payload.SetMaxCapacity(parcel.GetRawDataCapacity()) || !payload.WriteBuffer(data, size)) {
        return false;
    }
    std::vector<std::string> columns;
    if (!payload.ReadStringVector(&columns) || columns.size() != COVER_COLUMN_COUNT ||
        static_cast<size_t>(rowCount) > payload.GetReadableBytes() / (COVER_COLUMN_COUNT * sizeof(int32_t))) {
        return false;
    }
    std::vector<HighlightCoverRow> rows;
    rows.reserve(rowCount);
    for (int32_t row = 0; row < rowCount; ++row) {
        HighlightCoverRow values(COVER_COLUMN_COUNT);
        for (auto &value : values) {
            if (!ReadCell(payload, value)) {
                return false;
            }
        }
        rows.push_back(std::move(values));
    }
    if (payload.GetReadableBytes() != 0) {
        return false;
    }
    coverData_ = std::make_shared<HighlightCoverData>(HighlightCoverData {std::move(columns), std::move(rows)});
    return true;
}
} // namespace OHOS::Media
