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

#include "medialibrary_meta_recovery.h"

#include "media_column.h"
#include "photo_album_column.h"

namespace OHOS::Media {
const std::unordered_set<std::string> MediaLibraryMetaRecovery::EXCLUDED_COLUMNS = {
    MediaColumn::MEDIA_ID,
    MediaColumn::MEDIA_VIRTUAL_PATH,
    PhotoColumn::PHOTO_THUMBNAIL_READY,
    PhotoColumn::PHOTO_THUMBNAIL_VISIBLE,
    PhotoColumn::PHOTO_ASSOCIATE_FILE_ID,
    PhotoColumn::PHOTO_STRONG_ASSOCIATION,
    PhotoColumn::PHOTO_DIRTY,
    PhotoColumn::PHOTO_THUMB_STATUS,
    PhotoColumn::PHOTO_LCD_VISIT_TIME,
    PhotoColumn::PHOTO_METADATA_FLAGS,
};
const std::unordered_set<std::string> MediaLibraryMetaRecovery::RECOVERY_ALBUM_EXCLUDED_COLUMNS = {
    PhotoAlbumColumns::ALBUM_ID,
    PhotoAlbumColumns::ALBUM_DIRTY,
    PhotoColumn::PHOTO_METADATA_FLAGS,
    PhotoAlbumColumns::ALBUM_COUNT,
    PhotoAlbumColumns::ALBUM_IMAGE_COUNT,
    PhotoAlbumColumns::ALBUM_VIDEO_COUNT,
    PhotoAlbumColumns::HIDDEN_COUNT,
    PhotoAlbumColumns::CONTAINS_HIDDEN,
    PhotoAlbumColumns::ALBUM_COVER_URI,
    PhotoAlbumColumns::COVER_DATE_TIME,
    PhotoAlbumColumns::HIDDEN_COVER,
    PhotoAlbumColumns::HIDDEN_COVER_DATE_TIME,
    PhotoAlbumColumns::COVER_URI_SOURCE,
    PhotoAlbumColumns::COVER_CLOUD_ID,
};
} // namespace OHOS::Media
