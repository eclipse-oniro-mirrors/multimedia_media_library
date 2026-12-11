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

#ifndef FRAMEWORKS_ANI_SRC_INCLUDE_RESULT_SET_ANI_H
#define FRAMEWORKS_ANI_SRC_INCLUDE_RESULT_SET_ANI_H

#include <memory>
#include <mutex>

#include "ani.h"
#include "result_set.h"

namespace OHOS::Media {
class ResultSetAni final {
public:
    __attribute__((visibility("default"))) static ani_status Init(ani_env *env);
    static ani_object Create(ani_env *env, std::shared_ptr<NativeRdb::ResultSet> resultSet);
    explicit ResultSetAni(std::shared_ptr<NativeRdb::ResultSet> resultSet);

private:
    static ResultSetAni *Unwrap(ani_env *env, ani_object object);
    static std::shared_ptr<NativeRdb::ResultSet> GetResultSet(ani_env *env, ani_object object);
    static ani_boolean GoToRow(ani_env *env, ani_object object, ani_int position);
    static ani_boolean GoToFirstRow(ani_env *env, ani_object object);
    static ani_boolean GoToNextRow(ani_env *env, ani_object object);
    static ani_ref GetValue(ani_env *env, ani_object object, ani_int columnIndex);
    static ani_object GetRow(ani_env *env, ani_object object);
    static void Close(ani_env *env, ani_object object);
    static void Release(ani_env *env, ani_class cls, ani_long handle);

    std::mutex mutex_;
    std::shared_ptr<NativeRdb::ResultSet> resultSet_;
};
} // namespace OHOS::Media
#endif // FRAMEWORKS_ANI_SRC_INCLUDE_RESULT_SET_ANI_H
