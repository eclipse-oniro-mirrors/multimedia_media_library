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

#include "media_library_ani.h"
#include "media_library_rebuild_ani.h"

#include <array>
#include <mutex>

#include "accesstoken_kit.h"
#include "ani_class_name.h"
#include "ani_error.h"
#include "ipc_skeleton.h"
#include "media_library_error_code.h"
#include "media_visitor_rebuild_client.h"
#include "medialibrary_client_errno.h"
#include "permission_utils.h"
#include "js_proxy.h"
#include "rdb_result_set_bridge.h"
#include "result_set.h"
#include "securec.h"

namespace OHOS::Media {
namespace {
using NativeRdb::ResultSet;
using NativeRdb::ValueObject;
using DistributedRdb::ColumnType;

const std::string HANDLE_CLASS = PAH_CLASS_SPACE + "QueryExtResultSetHandle";
const std::string ASSET_CLASS = PAH_CLASS_SPACE + "QueryExtAsset";
constexpr char COLUMN_TYPE_CLASS[] = "@ohos.data.relationalStore.relationalStore.ColumnType";
constexpr char ASSET_STATUS_CLASS[] = "@ohos.data.relationalStore.relationalStore.AssetStatus";
constexpr int32_t RDB_INVALID_ARGUMENT = 401;
constexpr int32_t RDB_OPERATION_FAILED = 14800000;
constexpr int32_t RDB_RESULT_SET_CLOSED = 14800014;

struct QueryResult final : JSProxy::JSCreator<DataShare::ResultSetBridge> {
    std::shared_ptr<DataShare::ResultSetBridge> Create() override
    {
        std::lock_guard lock(mutex);
        return rows ? std::make_shared<RdbDataShareAdapter::RdbResultSetBridge>(rows) : nullptr;
    }

    explicit QueryResult(std::shared_ptr<ResultSet> result) : rows(std::move(result)) {}
    std::mutex mutex;
    std::shared_ptr<ResultSet> rows;
};

QueryResult *GetHandle(ani_env *env, ani_object object)
{
    ani_long handle = 0;
    if (env->Object_GetFieldByName_Long(object, "nativeHandle", &handle) != ANI_OK || handle == 0) {
        return nullptr;
    }
    return reinterpret_cast<QueryResult *>(handle);
}

void ThrowResultError(ani_env *env, int32_t rc, const char *message)
{
    int32_t error = RDB_OPERATION_FAILED;
    if (rc == NativeRdb::E_INVALID_ARGS || rc == NativeRdb::E_INVALID_ARGS_NEW) {
        error = RDB_INVALID_ARGUMENT;
    } else if (rc == NativeRdb::E_ALREADY_CLOSED) {
        error = RDB_RESULT_SET_CLOSED;
    }
    AniError::ThrowError(env, error, message);
}

template<class T, class Fn>
T WithRows(ani_env *env, ani_object object, T fallback, Fn fn)
{
    auto *handle = GetHandle(env, object);
    if (handle == nullptr) {
        ThrowResultError(env, NativeRdb::E_ALREADY_CLOSED, "Result set is closed");
        return fallback;
    }
    std::lock_guard lock(handle->mutex);
    if (!handle->rows) {
        ThrowResultError(env, NativeRdb::E_ALREADY_CLOSED, "Result set is closed");
        return fallback;
    }
    return fn(*handle->rows);
}

template<class T, auto Method, class... Args>
T ReadValue(ani_env *env, ResultSet &rows, Args... args)
{
    T value {};
    const int32_t rc = (rows.*Method)(args..., value);
    if (rc != NativeRdb::E_OK) {
        ThrowResultError(env, rc, "Read result set failed");
    }
    return value;
}

template<class T, auto Method>
T ReadProperty(ani_env *env, ani_object object)
{
    return WithRows(env, object, T {}, [&](ResultSet &rows) { return ReadValue<T, Method>(env, rows); });
}

template<class T, auto Method>
T ReadColumn(ani_env *env, ani_object object, ani_int column)
{
    return WithRows(env, object, T {}, [&](ResultSet &rows) { return ReadValue<T, Method>(env, rows, column); });
}

template<auto Method, class... Args>
ani_boolean MoveCursor(ani_env *env, ani_object object, Args... args)
{
    return WithRows(env, object, ANI_FALSE, [&](ResultSet &rows) -> ani_boolean {
        int32_t rc = (rows.*Method)(args...);
        if (rc != NativeRdb::E_OK && rc != NativeRdb::E_ROW_OUT_RANGE) {
            ThrowResultError(env, rc, "Move result set cursor failed");
        }
        return rc == NativeRdb::E_OK;
    });
}

ani_string ToArk(ani_env *env, const std::string &value)
{
    ani_string result {};
    env->String_NewUTF8(value.data(), value.size(), &result);
    return result;
}

ani_ref ToArk(ani_env *env, ValueObject::Nil)
{
    ani_ref result {};
    env->GetNull(&result);
    return result;
}

ani_ref ToArk(ani_env *env, int64_t value)
{
    ani_object result {};
    env->Primitive_Box_Long(value, &result);
    return result;
}

ani_ref ToArk(ani_env *env, double value)
{
    ani_object result {};
    env->Primitive_Box_Double(value, &result);
    return result;
}

ani_ref ToArk(ani_env *env, bool value)
{
    ani_object result {};
    env->Primitive_Box_Boolean(value, &result);
    return result;
}

template<class T, class... Args>
ani_ref CopyToBuffer(ani_env *env, const T *data, size_t count, const char *factory, Args... args)
{
    ani_arraybuffer buffer {};
    void *bytes = nullptr;
    const size_t size = count * sizeof(T);
    ani_class cls {};
    ani_ref result {};
    if (env->CreateArrayBuffer(size, &bytes, &buffer) != ANI_OK ||
        env->FindClass(HANDLE_CLASS.c_str(), &cls) != ANI_OK) {
        return nullptr;
    }
    if (size != 0 && memcpy_s(bytes, size, data, size) != EOK) {
        return nullptr;
    }
    env->Class_CallStaticMethodByName_Ref(cls, factory, nullptr, &result, buffer, args...);
    return result;
}

ani_ref ToArk(ani_env *env, const ValueObject::Blob &value)
{
    return CopyToBuffer(env, value.data(), value.size(), "blobFromBuffer");
}

ani_ref ToArk(ani_env *env, const ValueObject::FloatVector &value)
{
    return CopyToBuffer(env, value.data(), value.size(), "vectorFromBuffer");
}

ani_ref ToArk(ani_env *env, const ValueObject::BigInt &value)
{
    return CopyToBuffer(env, value.TrueForm(), value.Size(), "bigIntFromBuffer", value.Sign() < 0);
}

ani_ref AssetStatus(ani_env *env, uint32_t status)
{
    ani_ref result {};
    if (status < NativeRdb::AssetValue::STATUS_NORMAL || status >= NativeRdb::AssetValue::STATUS_BUTT) {
        env->GetUndefined(&result);
        return result;
    }
    ani_enum type {};
    ani_enum_item item {};
    if (env->FindEnum(ASSET_STATUS_CLASS, &type) != ANI_OK ||
        env->Enum_GetEnumItemByIndex(type, status - NativeRdb::AssetValue::STATUS_NORMAL, &item) != ANI_OK) {
        return nullptr;
    }
    return item;
}

ani_ref ToArk(ani_env *env, const ValueObject::Asset &value)
{
    ani_class type {};
    ani_method ctor {};
    ani_object result {};
    if (env->FindClass(ASSET_CLASS.c_str(), &type) != ANI_OK ||
        env->Class_FindMethod(type, "<ctor>", nullptr, &ctor) != ANI_OK) {
        return nullptr;
    }
    env->Object_New(type, ctor, &result, ToArk(env, value.name), ToArk(env, value.uri), ToArk(env, value.path),
        ToArk(env, value.createTime), ToArk(env, value.modifyTime), ToArk(env, value.size),
        AssetStatus(env, value.status), ToArk(env, value.extension));
    return result;
}

ani_ref ToArk(ani_env *env, const ValueObject &value);

template<class T>
ani_array ToArk(ani_env *env, const std::vector<T> &value);

template<class T>
ani_array ArrayToArk(ani_env *env, const std::vector<T> &items)
{
    ani_array array {};
    ani_ref undefined {};
    if (env->GetUndefined(&undefined) != ANI_OK ||
        env->Array_New(items.size(), undefined, &array) != ANI_OK) {
        return nullptr;
    }
    for (size_t index = 0; index < items.size(); ++index) {
        constexpr ani_size ITEM_LOCAL_REFERENCES = 32;
        if (env->CreateLocalScope(ITEM_LOCAL_REFERENCES) != ANI_OK) {
            return nullptr;
        }
        const ani_ref item = ToArk(env, items[index]);
        const ani_status status = item == nullptr ? ANI_ERROR : env->Array_Set(array, index, item);
        env->DestroyLocalScope();
        if (status != ANI_OK) {
            return nullptr;
        }
    }
    return array;
}

ani_ref ToArk(ani_env *env, const ValueObject::Assets &value)
{
    return ArrayToArk(env, value);
}

ani_ref ToArk(ani_env *env, const ValueObject &value)
{
    return std::visit([&](const auto &item) -> ani_ref { return ToArk(env, item); }, value.value);
}

template<class T>
ani_array ToArk(ani_env *env, const std::vector<T> &value)
{
    return ArrayToArk(env, value);
}

template<class T, auto Method>
ani_ref ReadColumnRef(ani_env *env, ani_object object, ani_int column)
{
    return WithRows(env, object, ani_ref {}, [&](ResultSet &rows) -> ani_ref {
        T value {};
        const int32_t rc = (rows.*Method)(column, value);
        if (rc != NativeRdb::E_OK) {
            ThrowResultError(env, rc, "Read result set column failed");
            return nullptr;
        }
        return ToArk(env, value);
    });
}

ani_long GetResultSetProxy(ani_env *env, ani_object object)
{
    auto *handle = GetHandle(env, object);
    if (handle == nullptr) {
        return 0;
    }
    std::lock_guard lock(handle->mutex);
    using Proxy = JSProxy::JSCreator<DataShare::ResultSetBridge>;
    return handle->rows ? reinterpret_cast<ani_long>(static_cast<Proxy *>(handle)) : 0;
}

bool IsClosed(ani_env *env, ani_object object)
{
    auto *handle = GetHandle(env, object);
    if (handle == nullptr) {
        return true;
    }
    std::lock_guard lock(handle->mutex);
    return handle->rows == nullptr;
}

void Close(ani_env *env, ani_object object)
{
    auto *handle = GetHandle(env, object);
    if (handle == nullptr) {
        return;
    }
    std::lock_guard lock(handle->mutex);
    if (handle->rows) {
        handle->rows->Close();
        handle->rows.reset();
    }
}

void DestroyQueryResult(ani_env *, ani_class, ani_long handle)
{
    delete reinterpret_cast<QueryResult *>(handle);
}

ani_int GetColumnIndex(ani_env *env, ani_object object, ani_string column)
{
    std::string name;
    CHECK_AND_RETURN_RET(MediaLibraryAniUtils::GetString(env, column, name) == ANI_OK, -1);
    return WithRows(env, object, -1, [&](ResultSet &rows) {
        int32_t index = -1;
        rows.GetColumnIndex(name, index);
        return index;
    });
}

ani_array GetColumnNames(ani_env *env, ani_object object)
{
    return WithRows(env, object, ani_array {}, [&](ResultSet &rows) -> ani_array {
        auto names = ReadValue<std::vector<std::string>, &ResultSet::GetAllColumnNames>(env, rows);
        return ArrayToArk(env, names);
    });
}

ani_enum_item ReadColumnType(ani_env *env, ani_object object, ani_int column)
{
    if (column < 0) {
        ThrowResultError(env, NativeRdb::E_INVALID_ARGS, "Invalid column index");
        return nullptr;
    }
    return WithRows(env, object, ani_enum_item {}, [&](ResultSet &rows) -> ani_enum_item {
        ColumnType type = ColumnType::TYPE_NULL;
        const int32_t rc = rows.GetColumnType(column, type);
        if (rc != NativeRdb::E_OK) {
            ThrowResultError(env, rc, "Read result set column type failed");
            return nullptr;
        }
        ani_enum enumType {};
        ani_enum_item item {};
        if (env->FindEnum(COLUMN_TYPE_CLASS, &enumType) != ANI_OK ||
            env->Enum_GetEnumItemByIndex(enumType, static_cast<ani_size>(type), &item) != ANI_OK) {
            return nullptr;
        }
        return item;
    });
}

ani_array ReadCurrentRow(ani_env *env, ani_object object)
{
    return WithRows(env, object, ani_array {}, [&](ResultSet &rows) -> ani_array {
        auto [rc, values] = rows.GetRowData();
        if (rc != NativeRdb::E_OK) {
            ThrowResultError(env, rc, "Read result set row failed");
            return nullptr;
        }
        return ArrayToArk(env, values);
    });
}

ani_array ReadRows(ani_env *env, ani_object object, ani_int count, ani_int position)
{
    return WithRows(env, object, ani_array {}, [&](ResultSet &rows) -> ani_array {
        if (count == 0) {
            return ArrayToArk(env, std::vector<std::vector<ValueObject>> {});
        }
        auto [rc, values] = rows.GetRowsData(count, position);
        if (rc != NativeRdb::E_OK) {
            ThrowResultError(env, rc, "Read result set rows failed");
            return nullptr;
        }
        return ArrayToArk(env, values);
    });
}

const std::array QUERY_RESULT_METHODS {
    ani_native_function {"readColumnCount", nullptr,
        reinterpret_cast<void *>(ReadProperty<ani_int, &ResultSet::GetColumnCount>)},
    ani_native_function {"readRowCount", nullptr,
        reinterpret_cast<void *>(ReadProperty<ani_int, &ResultSet::GetRowCount>)},
    ani_native_function {"readRowIndex", nullptr,
        reinterpret_cast<void *>(ReadProperty<ani_int, &ResultSet::GetRowIndex>)},
    ani_native_function {"atFirstRow", nullptr,
        reinterpret_cast<void *>(ReadProperty<bool, &ResultSet::IsAtFirstRow>)},
    ani_native_function {"atLastRow", nullptr,
        reinterpret_cast<void *>(ReadProperty<bool, &ResultSet::IsAtLastRow>)},
    ani_native_function {"ended", nullptr, reinterpret_cast<void *>(ReadProperty<bool, &ResultSet::IsEnded>)},
    ani_native_function {"started", nullptr, reinterpret_cast<void *>(ReadProperty<bool, &ResultSet::IsStarted>)},
    ani_native_function {"closed", nullptr, reinterpret_cast<void *>(IsClosed)},
    ani_native_function {"getProxy", nullptr, reinterpret_cast<void *>(GetResultSetProxy)},
    ani_native_function {"getColumnNames", nullptr, reinterpret_cast<void *>(GetColumnNames)},
    ani_native_function {"getColumnIndex", nullptr, reinterpret_cast<void *>(GetColumnIndex)},
    ani_native_function {"getColumnName", nullptr,
        reinterpret_cast<void *>(ReadColumnRef<std::string, &ResultSet::GetColumnName>)},
    ani_native_function {"readColumnType", nullptr, reinterpret_cast<void *>(ReadColumnType)},
    ani_native_function {"goTo", nullptr, reinterpret_cast<void *>(MoveCursor<&ResultSet::GoTo, ani_int>)},
    ani_native_function {"goToRow", nullptr, reinterpret_cast<void *>(MoveCursor<&ResultSet::GoToRow, ani_int>)},
    ani_native_function {"goToFirstRow", nullptr, reinterpret_cast<void *>(MoveCursor<&ResultSet::GoToFirstRow>)},
    ani_native_function {"goToLastRow", nullptr, reinterpret_cast<void *>(MoveCursor<&ResultSet::GoToLastRow>)},
    ani_native_function {"goToNextRow", nullptr, reinterpret_cast<void *>(MoveCursor<&ResultSet::GoToNextRow>)},
    ani_native_function {"goToPreviousRow", nullptr,
        reinterpret_cast<void *>(MoveCursor<&ResultSet::GoToPreviousRow>)},
    ani_native_function {"getBlob", nullptr,
        reinterpret_cast<void *>(ReadColumnRef<ValueObject::Blob, &ResultSet::GetBlob>)},
    ani_native_function {"getString", nullptr,
        reinterpret_cast<void *>(ReadColumnRef<std::string, &ResultSet::GetString>)},
    ani_native_function {"getLong", nullptr, reinterpret_cast<void *>(ReadColumn<ani_long, &ResultSet::GetLong>)},
    ani_native_function {"getDouble", nullptr,
        reinterpret_cast<void *>(ReadColumn<ani_double, &ResultSet::GetDouble>)},
    ani_native_function {"getAsset", nullptr,
        reinterpret_cast<void *>(ReadColumnRef<ValueObject::Asset, &ResultSet::GetAsset>)},
    ani_native_function {"getAssets", nullptr,
        reinterpret_cast<void *>(ReadColumnRef<ValueObject::Assets, &ResultSet::GetAssets>)},
    ani_native_function {"getValue", nullptr,
        reinterpret_cast<void *>(ReadColumnRef<ValueObject, &ResultSet::Get>)},
    ani_native_function {"getFloat32Array", nullptr,
        reinterpret_cast<void *>(ReadColumnRef<ValueObject::FloatVector, &ResultSet::GetFloat32Array>)},
    ani_native_function {"getCurrentRowData", nullptr, reinterpret_cast<void *>(ReadCurrentRow)},
    ani_native_function {"readRows", nullptr, reinterpret_cast<void *>(ReadRows)},
    ani_native_function {"isColumnNull", nullptr,
        reinterpret_cast<void *>(ReadColumn<bool, &ResultSet::IsColumnNull>)},
    ani_native_function {"close", nullptr, reinterpret_cast<void *>(Close)},
};
} // namespace

ani_status MediaRebuildAni::QueryExtResultSetInit(ani_env *env)
{
    ani_class cls {};
    auto status = env->FindClass(HANDLE_CLASS.c_str(), &cls);
    if (status != ANI_OK) {
        return status;
    }
    status = env->Class_BindNativeMethods(cls, QUERY_RESULT_METHODS.data(), QUERY_RESULT_METHODS.size());
    if (status != ANI_OK) {
        return status;
    }
    const ani_native_function release {"release", nullptr, reinterpret_cast<void *>(DestroyQueryResult)};
    return env->Class_BindStaticNativeMethods(cls, &release, 1);
}

ani_long MediaRebuildAni::QueryExt(ani_env *env, ani_object, ani_string sql)
{
    if (!MediaLibraryAniUtils::IsSystemApp()) {
        AniError::ThrowError(env, E_CHECK_SYSTEMAPP_FAIL, "This interface can be called only by system apps");
        return 0;
    }
    if (Security::AccessToken::AccessTokenKit::VerifyAccessToken(IPCSkeleton::GetSelfTokenID(),
        PERM_ACCESS_MEDIALIB_THUMB_DB) != Security::AccessToken::PermissionState::PERMISSION_GRANTED) {
        AniError::ThrowError(env, OHOS_PERMISSION_DENIED_CODE, "Permission denied");
        return 0;
    }
    std::string statement;
    if (MediaLibraryAniUtils::GetParamStringPathMax(env, sql, statement) != ANI_OK || statement.empty() ||
        statement.find('\0') != std::string::npos) {
        AniError::ThrowError(env, MEDIA_LIBRARY_INVALID_PARAMETER_ERROR, "Invalid SQL argument");
        return 0;
    }
    int32_t error = E_OK;
    auto rows = QueryVisitorByStepWithErr(statement, error);
    if (rows == nullptr) {
        AniError::ThrowError(env, error, "Media library query failed");
        return 0;
    }
    auto handle = std::make_unique<QueryResult>(std::move(rows));
    return reinterpret_cast<ani_long>(handle.release());
}
} // namespace OHOS::Media
