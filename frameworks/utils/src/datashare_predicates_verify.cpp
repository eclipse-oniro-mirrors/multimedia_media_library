/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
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
#define LOG_TAG "datashare_predicates_verify"

#include <regex>
#include <sstream>
#include <string>

#include "datashare_predicates_verify.h"

#include "medialibrary_errno.h"

namespace OHOS {
namespace Media {
namespace {

// 去掉排序项尾部的 ASC/DESC 方向（大小写不敏感），返回字段部分；无方向时返回原串
std::string StripOrderDirection(const std::string &item)
{
    static const std::regex DIRECTION_PATTERN("\\s+(ASC|DESC)\\s*$", std::regex::icase);
    std::smatch match;
    if (std::regex_search(item, match, DIRECTION_PATTERN)) {
        return item.substr(0, match.position(0));
    }
    return item;
}

// 校验单个排序项：字段部分必须命中白名单（如 lower(lpath)）或符合字段格式
// （与 WHERE 路径 FieldFormatStrategy 同一套规则），方向仅允许 ASC/DESC。
bool IsValidOrderItem(const std::string &item)
{
    std::string field = StripOrderDirection(item);
    size_t start = field.find_first_not_of(" \t");
    if (start == std::string::npos) {
        return false; // 空字段（如 " ASC" 或空排序项）
    }
    size_t end = field.find_last_not_of(" \t");
    field = field.substr(start, end - start + 1);
    if (field.empty()) {
        return false;
    }
    return ValidatorRegistry::IsFieldWhitelisted(field) || ValidatorRegistry::IsValidFieldFormat(field);
}

// ORDER BY 子句校验：order 为逗号分隔的多个排序项，逐项校验。
// 字段格式与 WHERE 路径保持一致（ValidatorRegistry::IsValidFieldFormat），
// 拒绝任意 SQL 片段（防 ORDER BY 注入）。
bool IsValidOrderClause(const std::string &order)
{
    if (order.empty()) {
        return true;
    }
    std::stringstream ss(order);
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (!IsValidOrderItem(item)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::pair<int, int> DataSharePredicatesVerify::VerifyPredicates(
    const DataShare::DataSharePredicates &predicates)
{
    // ORDER BY 子句来自外部输入（SetOrder / QUERY_LANGUAGE），operation-list
    // 校验不覆盖 order 字段，需独立校验，防止 ORDER BY 注入。
    if (!IsValidOrderClause(predicates.GetOrder())) {
        return std::make_pair(E_OK, E_SQL_CHECK_FAIL);
    }
    const auto &operations = predicates.GetOperationList();
    for (const auto &oper : operations) {
        int32_t errCode = registry_.Validate(static_cast<DataShare::OperationType>(oper.operation), oper);
        if (errCode != E_OK) {
            int predicatesType = static_cast<int>(oper.operation);
            return std::make_pair(predicatesType, errCode);
        }
    }
    return std::make_pair(E_OK, E_OK);
}

} // namespace Media
} // namespace OHOS
