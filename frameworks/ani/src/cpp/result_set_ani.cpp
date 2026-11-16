/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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

#include "result_set_ani.h"

#include <array>
#include <utility>

#include "ani_class_name.h"
#include "ani_error.h"
#include "medialibrary_ani_utils.h"
#include "medialibrary_client_errno.h"
#include "rdb_errno.h"
#include "securec.h"

namespace OHOS::Media {
static const std::string RESULT_SET_CLASS = PAH_CLASS_SPACE + "ResultSet";

ResultSetAni::ResultSetAni(std::shared_ptr<NativeRdb::ResultSet> resultSet) : resultSet_(std::move(resultSet)) {}

ani_status ResultSetAni::Init(ani_env *env)
{
    ani_class cls {};
    CHECK_STATUS_RET(env->FindClass(RESULT_SET_CLASS.c_str(), &cls), "Find ResultSet failed");
    const std::array methods = {
        ani_native_function {"goToRow", nullptr, reinterpret_cast<void *>(GoToRow)},
        ani_native_function {"goToFirstRow", nullptr, reinterpret_cast<void *>(GoToFirstRow)},
        ani_native_function {"goToNextRow", nullptr, reinterpret_cast<void *>(GoToNextRow)},
        ani_native_function {"getValue", nullptr, reinterpret_cast<void *>(GetValue)},
        ani_native_function {"getRow", nullptr, reinterpret_cast<void *>(GetRow)},
        ani_native_function {"close", nullptr, reinterpret_cast<void *>(Close)},
    };
    CHECK_STATUS_RET(env->Class_BindNativeMethods(cls, methods.data(), methods.size()),
        "Bind ResultSet methods failed");
    const ani_native_function release {"releaseInner", nullptr, reinterpret_cast<void *>(Release)};
    return env->Class_BindStaticNativeMethods(cls, &release, 1);
}

ani_object ResultSetAni::Create(ani_env *env, std::shared_ptr<NativeRdb::ResultSet> resultSet)
{
    ani_class cls {};
    ani_method ctor {};
    if (resultSet == nullptr || env->FindClass(RESULT_SET_CLASS.c_str(), &cls) != ANI_OK ||
        env->Class_FindMethod(cls, "<ctor>", "liiiz:", &ctor) != ANI_OK) {
        return nullptr;
    }

    int columnCount = 0;
    int rowCount = 0;
    int rowIndex = 0;
    bool isAtLastRow = false;
    if (resultSet->GetColumnCount(columnCount) != NativeRdb::E_OK ||
        resultSet->GetRowCount(rowCount) != NativeRdb::E_OK ||
        resultSet->GetRowIndex(rowIndex) != NativeRdb::E_OK ||
        resultSet->IsAtLastRow(isAtLastRow) != NativeRdb::E_OK) {
        ANI_ERR_LOG("Failed to read initial ResultSet fields");
        return nullptr;
    }

    auto state = std::make_unique<ResultSetAni>(std::move(resultSet));
    ani_object object {};
    if (env->Object_New(cls, ctor, &object, reinterpret_cast<ani_long>(state.get()), columnCount, rowCount, rowIndex,
        isAtLastRow ? ANI_TRUE : ANI_FALSE) != ANI_OK) {
        return nullptr;
    }
    (void)state.release();
    return object;
}

ResultSetAni *ResultSetAni::Unwrap(ani_env *env, ani_object object)
{
    ani_long handle = 0;
    if (env->Object_GetFieldByName_Long(object, "nativeValue", &handle) != ANI_OK) {
        return nullptr;
    }
    return reinterpret_cast<ResultSetAni *>(handle);
}

std::shared_ptr<NativeRdb::ResultSet> ResultSetAni::GetResultSet(ani_env *env, ani_object object)
{
    auto *state = Unwrap(env, object);
    if (state != nullptr) {
        std::lock_guard<std::mutex> lock(state->mutex_);
        if (state->resultSet_ != nullptr) {
            return state->resultSet_;
        }
    }
    AniError::ThrowError(env, JS_E_INNER_FAIL, "ResultSet is closed");
    return nullptr;
}

static bool UpdateCursorFields(ani_env *env, ani_object object, NativeRdb::ResultSet &result)
{
    int rowIndex = 0;
    bool isAtLastRow = false;
    if (result.GetRowIndex(rowIndex) != NativeRdb::E_OK || result.IsAtLastRow(isAtLastRow) != NativeRdb::E_OK ||
        env->Object_SetFieldByName_Int(object, "rowIndex", rowIndex) != ANI_OK ||
        env->Object_SetFieldByName_Boolean(object, "isAtLastRow", isAtLastRow ? ANI_TRUE : ANI_FALSE) != ANI_OK) {
        ANI_ERR_LOG("Failed to update ResultSet cursor fields");
        return false;
    }
    return true;
}

static ani_boolean HandleMove(ani_env *env, ani_object object, NativeRdb::ResultSet &result, int status,
    bool explicitPosition)
{
    // Moving past the last row can change the cursor even when RDB returns E_ROW_OUT_RANGE.
    const bool fieldsUpdated = UpdateCursorFields(env, object, result);
    if (status == NativeRdb::E_ROW_OUT_RANGE) {
        if (explicitPosition) {
            AniError::ThrowError(env, JS_E_PARAM_INVALID, "Row position is out of range");
        }
        return ANI_FALSE;
    }
    if (status != NativeRdb::E_OK) {
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to move the result cursor");
        return ANI_FALSE;
    }
    if (!fieldsUpdated) {
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to update ResultSet cursor fields");
        return ANI_FALSE;
    }
    return ANI_TRUE;
}

ani_boolean ResultSetAni::GoToRow(ani_env *env, ani_object object, ani_int position)
{
    auto result = GetResultSet(env, object);
    return result != nullptr ? HandleMove(env, object, *result, result->GoToRow(position), true) : ANI_FALSE;
}

ani_boolean ResultSetAni::GoToFirstRow(ani_env *env, ani_object object)
{
    auto result = GetResultSet(env, object);
    if (result == nullptr) {
        return ANI_FALSE;
    }
    const int status = result->GoToFirstRow();
    const bool fieldsUpdated = UpdateCursorFields(env, object, *result);
    if (status == NativeRdb::E_ROW_OUT_RANGE) {
        return ANI_FALSE;
    }
    if (status != NativeRdb::E_OK) {
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to move to the first row");
        return ANI_FALSE;
    }
    if (!fieldsUpdated) {
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to update ResultSet cursor fields");
        return ANI_FALSE;
    }
    return ANI_TRUE;
}

ani_boolean ResultSetAni::GoToNextRow(ani_env *env, ani_object object)
{
    auto result = GetResultSet(env, object);
    return result != nullptr ? HandleMove(env, object, *result, result->GoToNextRow(), false) : ANI_FALSE;
}

static ani_status ToBlob(ani_env *env, const std::vector<uint8_t> &blob, ani_ref &value)
{
    void *data = nullptr;
    ani_arraybuffer buffer {};
    CHECK_STATUS_RET(env->CreateArrayBuffer(blob.size(), &data, &buffer), "Create ArrayBuffer failed");
    if (!blob.empty()) {
        CHECK_COND_RET(data != nullptr, ANI_ERROR, "ArrayBuffer data is null");
        CHECK_COND_RET(memcpy_s(data, blob.size(), blob.data(), blob.size()) == EOK,
            ANI_ERROR, "Copy BLOB to ArrayBuffer failed");
    }
    ani_class cls {};
    CHECK_STATUS_RET(env->FindClass(RESULT_SET_CLASS.c_str(), &cls), "Find ResultSet failed");
    return env->Class_CallStaticMethodByName_Ref(cls, "wrapBlob", nullptr, &value, buffer);
}

static ani_status ToAniLong(ani_env *env, int64_t value, ani_object &result)
{
    ani_class cls {};
    ani_method ctor {};
    CHECK_STATUS_RET(env->FindClass("std.core.Long", &cls), "Find Long failed");
    CHECK_STATUS_RET(env->Class_FindMethod(cls, "<ctor>", "l:", &ctor), "Find Long constructor failed");
    return env->Object_New(cls, ctor, &result, static_cast<ani_long>(value));
}

static ani_status ToAniValue(ani_env *env, const NativeRdb::ValueObject &value, ani_ref &result)
{
    using NativeRdb::ValueObject;
    ani_object boxed {};
    ani_status status = ANI_ERROR;
    switch (value.GetType()) {
        case ValueObject::TYPE_NULL:
            return env->GetNull(&result);
        case ValueObject::TYPE_INT:
            status = ToAniLong(env, std::get<int64_t>(value.value), boxed);
            break;
        case ValueObject::TYPE_DOUBLE:
            status = MediaLibraryAniUtils::ToAniDoubleObject(env, std::get<double>(value.value), boxed);
            break;
        case ValueObject::TYPE_STRING: {
            ani_string stringValue {};
            status = MediaLibraryAniUtils::ToAniString(env, std::get<std::string>(value.value), stringValue);
            result = stringValue;
            return status;
        }
        case ValueObject::TYPE_BOOL:
            status = MediaLibraryAniUtils::ToAniBooleanObject(env, std::get<bool>(value.value), boxed);
            break;
        case ValueObject::TYPE_BLOB:
            return ToBlob(env, std::get<std::vector<uint8_t>>(value.value), result);
        default:
            break;
    }
    result = boxed;
    return status;
}

ani_ref ResultSetAni::GetValue(ani_env *env, ani_object object, ani_int columnIndex)
{
    auto result = GetResultSet(env, object);
    if (result == nullptr) {
        return nullptr;
    }
    NativeRdb::ValueObject value;
    int status = result->Get(columnIndex, value);
    if (status == NativeRdb::E_COLUMN_OUT_RANGE) {
        AniError::ThrowError(env, JS_E_PARAM_INVALID, "Column index is out of range");
        return nullptr;
    }
    ani_ref output {};
    if (status != NativeRdb::E_OK || ToAniValue(env, value, output) != ANI_OK) {
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to read column value");
        return nullptr;
    }
    return output;
}

ani_object ResultSetAni::GetRow(ani_env *env, ani_object object)
{
    auto result = GetResultSet(env, object);
    if (result == nullptr) {
        return nullptr;
    }
    NativeRdb::RowEntity row;
    ani_class cls {};
    ani_ref output {};
    ani_static_method setValue {};
    if (result->GetRow(row) != NativeRdb::E_OK || env->FindClass(RESULT_SET_CLASS.c_str(), &cls) != ANI_OK ||
        env->Class_CallStaticMethodByName_Ref(cls, "createRow", nullptr, &output) != ANI_OK ||
        env->Class_FindStaticMethod(cls, "setRowValue", nullptr, &setValue) != ANI_OK) {
        AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to read result row");
        return nullptr;
    }
    for (const auto &[name, value] : row.Get()) {
        ani_string key {};
        ani_ref field {};
        const char *failureMessage = "Failed to encode result column name";
        ani_status status = MediaLibraryAniUtils::ToAniString(env, name, key);
        if (status == ANI_OK) {
            failureMessage = "Failed to convert result column value";
            status = ToAniValue(env, value, field);
        }
        if (status == ANI_OK) {
            failureMessage = "Failed to store result column value";
            status = env->Class_CallStaticMethod_Void(cls, setValue, output, key, field);
        }
        if (status != ANI_OK) {
            ANI_ERR_LOG("%{public}s", failureMessage);
            ANI_ERR_LOG("Failed to convert result column %{public}s, type %{public}d",
                name.c_str(), static_cast<int>(value.GetType()));
            AniError::ThrowError(env, JS_E_INNER_FAIL, "Failed to convert result row");
            return nullptr;
        }
    }
    return static_cast<ani_object>(output);
}

void ResultSetAni::Close(ani_env *env, ani_object object)
{
    auto *state = Unwrap(env, object);
    if (state != nullptr) {
        std::lock_guard<std::mutex> lock(state->mutex_);
        state->resultSet_.reset();
    }
}

void ResultSetAni::Release(ani_env *, ani_class, ani_long handle)
{
    delete reinterpret_cast<ResultSetAni *>(handle);
}
} // namespace OHOS::Media
