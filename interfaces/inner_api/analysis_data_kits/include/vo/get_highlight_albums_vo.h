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

#ifndef OHOS_MEDIA_GET_HIGHLIGHT_ALBUMS_VO_H
#define OHOS_MEDIA_GET_HIGHLIGHT_ALBUMS_VO_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "i_media_parcelable.h"
#include "value_object.h"

namespace OHOS::NativeRdb {
class ResultSet;
}

namespace OHOS::Media {
class GetHighlightAlbumsReqBody final : public IPC::IMediaParcelable {
public:
    static constexpr uint32_t MAX_ALBUM_COUNT = 100;

    int32_t infoType = 0;
    std::vector<int32_t> albumIds;

    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;
};

using HighlightCoverRow = std::vector<NativeRdb::ValueObject>;

struct HighlightCoverData {
    std::vector<std::string> columns;
    std::vector<HighlightCoverRow> rows;
};

class GetHighlightAlbumsRespBody final : public IPC::IMediaParcelable {
public:
    static constexpr uint32_t COVER_COLUMN_COUNT = 40;

    bool SetColumns(const std::vector<std::string> &columns);
    bool AppendRow(const HighlightCoverRow &row);
    int32_t CreateResultSet(int32_t ipcStatus, std::shared_ptr<NativeRdb::ResultSet> &resultSet);
    bool Unmarshalling(MessageParcel &parcel) override;
    bool Marshalling(MessageParcel &parcel) const override;

private:
    std::shared_ptr<MessageParcel> payload_;
    std::shared_ptr<HighlightCoverData> coverData_;
    int32_t rowCount_ = 0;
};
} // namespace OHOS::Media
#endif // OHOS_MEDIA_GET_HIGHLIGHT_ALBUMS_VO_H
