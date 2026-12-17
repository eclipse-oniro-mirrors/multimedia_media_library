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

#include "media_compatible_info_column.h"

namespace OHOS::Media {
using namespace std;
using namespace NativeRdb;

const string TabCompatibleInfoColumn::TOKEN_ID = "token_id";
const string TabCompatibleInfoColumn::BUNDLE_NAME = "bundle_name";
const string TabCompatibleInfoColumn::HIGH_RESOLUTION = "high_resolution";
const string TabCompatibleInfoColumn::ENCODINGS = "encodings";
const string TabCompatibleInfoColumn::PREFERRED_COMPATIBLE_MODE = "preferred_compatible_mode";
// 子弹时间能力字段：isGlobalActive 默认 false，supportedLivePhoto4d 默认 false
const string TabCompatibleInfoColumn::LIVE_PHOTO_4D_GLOBAL_ACTIVE = "live_photo_4d_global_active";
const string TabCompatibleInfoColumn::SUPPORTED_LIVE_PHOTO_4D = "supported_live_photo_4d";

// Photos 表新增 5 个 4D 转码字段，沿用 PhotoColumn 命名风格
const string TabCompatibleInfoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_TIME = "livephoto_4d_transcode_time";
const string TabCompatibleInfoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_SIZE = "livephoto_4d_transcode_file_size";
const string TabCompatibleInfoColumn::PHOTO_EXIST_LIVEPHOTO_4D_COMPATIBLE_DUPLICATE =
    "exist_livephoto_4d_compatible_duplicate";
const string TabCompatibleInfoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_COVER_POSITION =
    "livephoto_4d_transcode_cover_position";
const string TabCompatibleInfoColumn::PHOTO_LIVEPHOTO_4D_TRANSCODE_FILE_ACTIVE =
    "livephoto_4d_transcode_file_active";

const string TabCompatibleInfoColumn::TABLE = "tab_compatible_info";

const string TabCompatibleInfoColumn::CREATE_TABLE = "\
    CREATE TABLE IF NOT EXISTS tab_compatible_info ( \
        bundle_name TEXT NOT NULL PRIMARY KEY, \
        high_resolution INT NOT NULL DEFAULT 0, \
        encodings TEXT, \
        preferred_compatible_mode INT NOT NULL DEFAULT 0, \
        live_photo_4d_global_active INT NOT NULL DEFAULT 0, \
        supported_live_photo_4d INT NOT NULL DEFAULT 0 \
    );";

const string TabCompatibleInfoColumn::UPGRAE_CREATE_TABLE = "\
    CREATE TABLE IF NOT EXISTS tab_compatible_info ( \
        bundle_name TEXT NOT NULL PRIMARY KEY, \
        high_resolution INT NOT NULL DEFAULT 0, \
        encodings TEXT, \
        preferred_compatible_mode INT NOT NULL DEFAULT 0 \
    );";
const string TabCompatibleInfoColumn::DROP_TABLE =
    "DROP TABLE tab_compatible_info;";

const string TabCompatibleInfoColumn::CREATE_TABLE_NEW = "\
    CREATE TABLE IF NOT EXISTS tab_compatible_info ( \
        token_id INTEGER NOT NULL PRIMARY KEY, \
        high_resolution INT NOT NULL DEFAULT 0, \
        encodings TEXT \
    );";
}