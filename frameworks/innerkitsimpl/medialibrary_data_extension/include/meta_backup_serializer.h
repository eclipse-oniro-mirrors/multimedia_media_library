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
#ifndef OHOS_MEDIA_META_BACKUP_SERIALIZER_H
#define OHOS_MEDIA_META_BACKUP_SERIALIZER_H

#include "rebuild_session.h"
#include <filesystem>

namespace OHOS::Media {


enum class ColumnAffinity : uint8_t { INTEGER, REAL, TEXT, BLOB, NUMERIC };
} // namespace OHOS::Media

#endif // OHOS_MEDIA_META_BACKUP_SERIALIZER_H
