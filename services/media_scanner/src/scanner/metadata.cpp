/*
 * Copyright (C) 2021 Huawei Device Co., Ltd.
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

#include "metadata.h"
#include "medialibrary_db_const.h"
#include "media_log.h"
#include "fetch_result.h"

namespace OHOS {
namespace Media {
using namespace std;
const MediaType FILE_MEDIA_TYPE_DEFAULT = MEDIA_TYPE_FILE;
const MediaType FILE_MEDIA_TYPE_MAX = MEDIA_TYPE_DEFAULT;

namespace {
// 清单 StorageType/ReturnType → ResultSetDataType 分派（metadata_fields.h 展开点 6/7 消费）。
// 历史清单条目冻结、不允许加参数，故在展开宏内以模板特化派生枚举；未特化类型编译期报错。
template<typename T> constexpr ResultSetDataType ResultSetDataTypeOf();
template<> constexpr ResultSetDataType ResultSetDataTypeOf<int32_t>()
{
    return ResultSetDataType::TYPE_INT32;
}
template<> constexpr ResultSetDataType ResultSetDataTypeOf<int64_t>()
{
    return ResultSetDataType::TYPE_INT64;
}
template<> constexpr ResultSetDataType ResultSetDataTypeOf<std::string>()
{
    return ResultSetDataType::TYPE_STRING;
}
template<> constexpr ResultSetDataType ResultSetDataTypeOf<double>()
{
    return ResultSetDataType::TYPE_DOUBLE;
}
} // namespace

// LCOV_EXCL_START
Metadata::Metadata()
    : mediaType_(FILE_MEDIA_TYPE_DEFAULT)
{}

// static const member: column → (dataType, setter) for ResultSet→Metadata direction。
// 全实例恒等只读——static 共享、构造零插入（曾为每对象重建 ~59 项，检视意见 2）。
// 须用 operator[] 赋值构建（非初始化列表）：MEDIA_FILE_PATH("data") 别名行依赖
// 后写覆盖 LEGACY 生成块中 filePath_ 条目——保留改造前"先 SetFilePath 后
// SetMovingPhotoImagePath、后者覆盖"的既有别名映射时序（初始化列表遇重复 key
// 后项被忽略，无法表达覆盖）。
const Metadata::MemberFuncMap Metadata::memberFuncMap_ = []() {
    MemberFuncMap funcMap;
    funcMap[CONST_MEDIA_DATA_DB_MEDIA_TYPE] =
        std::make_pair(ResultSetDataType::TYPE_INT32, &Metadata::SetFileMediaType);
    // 层1 LEGACY 清单生成条目（ResultSet→Metadata 方向，展开点 6）+ 行为追加说明：
    // exif_rotate/last_visit_time/local_asset_size/cover_position 4 列改造前不在表
    // （ExtractMetaFromColumn 打 invalid column 错误日志后跳过）；补入后唯一消费方
    // FillMetadata 的现行查询列集（GetQueryParamsByPath）不含这些列，故无运行行为变化；
    // UT golden（medialibrary_metadata_fields_test）固化在表事实。
    METADATA_LEGACY_FIELD_LIST(METADATA_FIELD_MEMBER_FUNC_MAP_ENTRY)
    // 层1 清单生成条目（展开点 6）。行为追加说明：hdr_mode/music_master_mode/
    // shooting_mode_tag/aspect_ratio/media_suffix/shooting_mode 6 列改造前不在表
    // （同上，无运行行为变化；UT golden 固化在表事实）。
    METADATA_FIELD_LIST(METADATA_FIELD_MEMBER_FUNC_MAP_ENTRY)
    METADATA_OPTIONAL_FIELD_LIST(METADATA_OPTIONAL_FIELD_MEMBER_FUNC_MAP_ENTRY)
    // "data" 别名行：必须在 LEGACY 生成块之后（operator[] 后写覆盖语义）
    funcMap[PhotoColumn::MEDIA_FILE_PATH] = std::make_pair(ResultSetDataType::TYPE_STRING,
        &Metadata::SetMovingPhotoImagePath);
    return funcMap;
}();

// static const member: column -> (dataType, getter) for Metadata -> ValuesBucket direction
const std::unordered_map<std::string, std::pair<ResultSetDataType, Metadata::MetadataGetter>>
    Metadata::valueFuncMap_ = {
        // MediaType getter (converts to int32_t in GetValue)；保持手写（不入清单，见 LEGACY 准入规则）
        {CONST_MEDIA_DATA_DB_MEDIA_TYPE,
         {ResultSetDataType::TYPE_INT32, Metadata::Getter<MediaType>{&Metadata::GetFileMediaType}}},
        // 层1 X-macro 清单生成条目（Metadata→ValuesBucket 方向，展开点 7）。
        // 行为追加说明：music_master_mode/xt_style_template_number 改造前不在表（GetValue 对该列
        // 返回空 ValueObject）；唯一生产消费方 custom_restore 的 directFields 白名单循环不含这两列
        //（该两列在 ConvertToValues 中显式 Put），补入无生产行为变化；GetValue 新行为由 UT golden 固化。
        METADATA_FIELD_LIST(METADATA_FIELD_VALUE_FUNC_MAP_ENTRY)
        METADATA_OPTIONAL_FIELD_LIST(METADATA_OPTIONAL_FIELD_VALUE_FUNC_MAP_ENTRY)
        // 层1 LEGACY 清单生成条目（Metadata→ValuesBucket 方向，展开点 7）。
        // accountId 条目经 METADATA_LEGACY_ACCOUNT_FIELD 条件编译（= 改造前 #ifdef 包裹语义）。
        METADATA_LEGACY_FIELD_LIST(METADATA_FIELD_VALUE_FUNC_MAP_ENTRY)
    };

NativeRdb::ValueObject Metadata::GetValue(const std::string &column) const
{
    auto it = valueFuncMap_.find(column);
    if (it == valueFuncMap_.end()) {
        return NativeRdb::ValueObject{};
    }
    return std::visit([this](auto &&fn) -> NativeRdb::ValueObject {
        using T = std::decay_t<decltype(fn)>;
        if constexpr (std::is_same_v<T, Getter<MediaType>>) {
            return NativeRdb::ValueObject(static_cast<int32_t>((this->*fn)()));
        } else {
            return NativeRdb::ValueObject((this->*fn)());
        }
        }, it->second.second);
}

void Metadata::SetFileMediaType(const VariantData &mediaType)
{
    if (std::get<int32_t>(mediaType) < FILE_MEDIA_TYPE_DEFAULT || std::get<int32_t>(mediaType) > FILE_MEDIA_TYPE_MAX) {
        mediaType_ = FILE_MEDIA_TYPE_DEFAULT;
        MEDIA_ERR_LOG("Invalid media type %{public}d, set DEFAULT instead", std::get<int32_t>(mediaType));
        return;
    }
    mediaType_ = static_cast<MediaType>(std::get<int32_t>(mediaType));
}

MediaType Metadata::GetFileMediaType() const
{
    return mediaType_;
}

void Metadata::SetTableName(const string &tableName)
{
    tableName_ = tableName;
}

string Metadata::GetTableName()
{
    return tableName_;
}

void Metadata::SetForAdd(bool forAdd)
{
    forAdd_ = forAdd;
}

bool Metadata::GetForAdd() const
{
    return forAdd_;
}

void Metadata::SetMovingPhotoImagePath(const VariantData &imagePath)
{
    movingPhotoImagePath_ = std::get<string>(imagePath);
}

const std::string &Metadata::GetMovingPhotoImagePath() const
{
    return movingPhotoImagePath_;
}

void Metadata::SetFrameIndex(const VariantData &frameIndex)
{
    frameIndex_ = std::get<int32_t>(frameIndex);
}

int32_t Metadata::GetFrameIndex() const
{
    return frameIndex_;
}

void Metadata::SetLivePhoto4dStatus(const VariantData &livePhoto4dStatus)
{
    livePhoto4dStatus_ = std::get<int32_t>(livePhoto4dStatus);
}

int32_t Metadata::GetLivePhoto4dStatus() const
{
    return livePhoto4dStatus_;
}

// ---- 层1 X-macro 清单生成：访问器实现（清单与条目格式见 metadata_fields.h） ----
METADATA_FIELD_LIST(METADATA_FIELD_DEFINE)
METADATA_OPTIONAL_FIELD_LIST(METADATA_OPTIONAL_FIELD_DEFINE)
// 存量字段生成专用清单（仅展开点 1/2/3/6/7，不进层2 透传，见 metadata_fields.h）
METADATA_LEGACY_FIELD_LIST(METADATA_FIELD_DEFINE)

// 层2（备份恢复 SetValueFromMetaData 透传 Put）消费：配置字段查询列清单（清单序）
const std::vector<std::string> &Metadata::GetConfigFieldColumns()
{
    static const std::vector<std::string> columns = {
        METADATA_FIELD_LIST(METADATA_FIELD_COLUMN_ENTRY)
        METADATA_OPTIONAL_FIELD_LIST(METADATA_OPTIONAL_FIELD_COLUMN_ENTRY)
    };
    return columns;
}

// 层2 消费：配置字段取值表（metadata_fields.h 展开点 5 生成条目）。
// 消费方一次遍历经函数指针直接调用各 getter，无列名比较分派（O(n)）；
// 可选字段无值策略见展开点 5 注释。
const std::vector<Metadata::ConfigFieldGetter> &Metadata::GetConfigFieldGetters()
{
    static const std::vector<ConfigFieldGetter> getters = {
        METADATA_FIELD_LIST(METADATA_FIELD_GETTER_ENTRY)
        METADATA_OPTIONAL_FIELD_LIST(METADATA_OPTIONAL_FIELD_GETTER_ENTRY)
    };
    return getters;
}
} // namespace Media
} // namespace OHOS
// LCOV_EXCL_STOP
