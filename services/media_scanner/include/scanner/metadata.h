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

#ifndef METADATA_H
#define METADATA_H

#include <unordered_map>
#include <optional>
#include <variant>
#include <vector>
#include "scanner_utils.h"
#include "fetch_result.h"
#include "abs_shared_result_set.h"
#include "values_bucket.h"
#include "metadata_fields.h"

namespace OHOS {
namespace Media {
#define EXPORT __attribute__ ((visibility ("default")))
class Metadata {
public:
    EXPORT Metadata();
    EXPORT ~Metadata() = default;
    using VariantData = std::variant<int32_t, std::string, int64_t, double>;

    // 以下访问器保持手写（不入 X-macro 清单，原因见 metadata_fields.h LEGACY 清单准入规则）：
    EXPORT void SetFileMediaType(const VariantData &mediaType);
    EXPORT MediaType GetFileMediaType() const;

    void SetMovingPhotoImagePath(const VariantData &imagePath);
    EXPORT const std::string &GetMovingPhotoImagePath() const;

    void SetFrameIndex(const VariantData &frameIndex);
    int32_t GetFrameIndex() const;

    EXPORT void SetForAdd(bool forAdd);
    EXPORT bool GetForAdd() const;
    EXPORT void SetTableName(const std::string &tableName);
    EXPORT std::string GetTableName();

    EXPORT void SetLivePhoto4dStatus(const VariantData &livePhoto4dStatus);
    EXPORT int32_t GetLivePhoto4dStatus() const;

    // ---- 层1 X-macro 清单生成：访问器（清单与条目格式见 metadata_fields.h） ----
    METADATA_FIELD_LIST(METADATA_FIELD_DECLARE)
    METADATA_OPTIONAL_FIELD_LIST(METADATA_OPTIONAL_FIELD_DECLARE)
    // 存量字段生成专用清单（仅展开点 1/2/3/6/7，不进层2 透传，见 metadata_fields.h）
    METADATA_LEGACY_FIELD_LIST(METADATA_FIELD_DECLARE)

    // 层2 消费：配置字段查询列清单（清单序）
    EXPORT static const std::vector<std::string> &GetConfigFieldColumns();
    // 层2 消费：配置字段取值表条目（列名 + 取值函数指针，清单序）
    struct ConfigFieldGetter {
        const std::string &column;
        bool (*get)(const Metadata &metadata, NativeRdb::ValueObject &value, bool putDefaultWhenAbsent);
    };
    // 层2 消费：配置字段取值表（清单序）。写入模式（生成循环体）：HasColumn 守卫
    // （已存在列跳过，保持与改造前类型化 PutXXX 一致的首写生效）→ entry.get 取值
    // → ValuesBucket::Put 落库。守卫不可省略——Put 同 key 后写覆盖。
    // get 返回 false（可选字段无值且 putDefaultWhenAbsent=false）则不 Put。
    EXPORT static const std::vector<ConfigFieldGetter> &GetConfigFieldGetters();

    using MetadataFnPtr = void (Metadata::*)(const VariantData &);
    // static const member: column → (dataType, setter) for ResultSet→Metadata direction
    //（展开点 6，见 metadata_fields.h）。全实例恒等只读——static 共享、构造零插入
    //（曾为每对象重建 ~59 项，检视意见 2）。
    using MemberFuncMap = std::unordered_map<std::string, std::pair<ResultSetDataType, MetadataFnPtr>>;
    EXPORT static const MemberFuncMap memberFuncMap_;

    // Reverse mapping: column → (dataType, getter) for Metadata → ValuesBucket direction
    template<typename R>
    using Getter = R (Metadata::*)() const;
    using MetadataGetter = std::variant<Getter<int32_t>, Getter<int64_t>,
        Getter<const std::string&>, Getter<double>, Getter<MediaType>>;
    static const std::unordered_map<std::string, std::pair<ResultSetDataType, MetadataGetter>> valueFuncMap_;
    EXPORT NativeRdb::ValueObject GetValue(const std::string &column) const;

private:
    // ---- 层1 X-macro 清单生成：成员（NSDMI 初值；构造初始化列表不再包含清单成员） ----
    METADATA_FIELD_LIST(METADATA_FIELD_DECLARE_MEMBER)
    METADATA_OPTIONAL_FIELD_LIST(METADATA_OPTIONAL_FIELD_DECLARE_MEMBER)
    // 存量字段生成专用清单（仅展开点 1/2/3/6/7，不进层2 透传，见 metadata_fields.h）
    METADATA_LEGACY_FIELD_LIST(METADATA_FIELD_DECLARE_MEMBER)

    // 以下成员保持手写（不入清单，原因见 metadata_fields.h LEGACY 清单准入规则）
    MediaType mediaType_;

    // image path of moving photo
    std::string movingPhotoImagePath_;

    // frame index of live photo
    int32_t frameIndex_ = 0;
    int32_t livePhoto4dStatus_ = 0;

    bool forAdd_ = false;
    std::string tableName_;

};
} // namespace Media
} // namespace OHOS

#endif // METADATA_H
