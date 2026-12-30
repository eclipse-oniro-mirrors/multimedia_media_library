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

#ifndef OHOS_MEDIA_ORM_PHOTOS_ORM_FIELDS_H
#define OHOS_MEDIA_ORM_PHOTOS_ORM_FIELDS_H

/*
 * Photos 表常规字段唯一清单（X-macro）+ 统一展开宏。
 *
 * 硬约束：本文件只允许包含预处理指令与注释，禁止任何 C++ 实体。
 * 宏定义不受 include guard/作用域影响，首次包含后全翻译单元可用；
 * 若混入 C++ 实体，会在各消费点的展开位置被错误注入类体或命名空间。
 *
 * 四个参数位：
 *   COL   完整限定的列常量 token（含 MediaColumn::/PhotoColumn:: namespace），
 *         同清单内 token 不得重复（baseVersion/cloudVersion 共用列 token 即因此排除）。
 *   NAME  PhotosPo 成员名；handler 函数名统一派生为 Set_##NAME / Get_##NAME。
 *   CTYPE C++ 成员类型，仅允许 int32_t / int64_t / double / std::string
 *         （与 std::variant<int32_t, int64_t, double, std::string> 对齐）。
 *   DTYPE MediaColumnType::DataType 枚举值名：INT / LONG / DOUBLE / STRING，
 *         与 CTYPE 一一对应（int32_t<->INT、int64_t<->LONG、double<->DOUBLE、
 *         std::string<->STRING），作为列类型表展开的双重校验点。
 *
 * 准入判据（与动态列注册表一致）：单字段、纯 Get/Set 同构、列常量 token 唯一、
 * HANDLERS 已注册且有定义。跨字段耦合（多成员共列、skip 语义、精度格式化、
 * 字面量键、无 handler 走 attributes 兜底）的字段永久排除在清单之外，
 * 排除清单见 .scratch/add-field-optimization/orm-po-xmacro-design.md §3，
 * 排除字段在 photos_po.h / photos_po_writer.h / photos_po_writer.cpp 走原路径。
 *
 * 新增 Photos 表常规字段时，在本清单末尾追加一行 F(COL, NAME, CTYPE, DTYPE)，
 * 五个展开点（PO 成员、Set/Get 定义、HANDLERS、声明、列类型表）自动生成。
 */

/* X-macro 清单：77 条，顺序与原 HANDLERS 表一致（map 有序，顺序无语义） */
#define PHOTOS_PO_FIELDS_LIST(F) \
    F(PhotoColumn::MEDIA_SIZE, size, int64_t, LONG) \
    F(PhotoColumn::MEDIA_NAME, displayName, std::string, STRING) \
    F(PhotoColumn::MEDIA_TYPE, mediaType, int32_t, INT) \
    F(PhotoColumn::MEDIA_MIME_TYPE, mimeType, std::string, STRING) \
    F(PhotoColumn::MEDIA_DEVICE_NAME, deviceName, std::string, STRING) \
    F(PhotoColumn::MEDIA_DATE_ADDED, dateAdded, int64_t, LONG) \
    F(PhotoColumn::MEDIA_DATE_MODIFIED, dateModified, int64_t, LONG) \
    F(PhotoColumn::MEDIA_DATE_TAKEN, dateTaken, int64_t, LONG) \
    F(PhotoColumn::MEDIA_DURATION, duration, int32_t, INT) \
    F(PhotoColumn::MEDIA_IS_FAV, isFavorite, int32_t, INT) \
    F(PhotoColumn::MEDIA_DATE_TRASHED, dateTrashed, int64_t, LONG) \
    F(PhotoColumn::MEDIA_HIDDEN, hidden, int32_t, INT) \
    F(PhotoColumn::PHOTO_HIDDEN_TIME, hiddenTime, int64_t, LONG) \
    F(PhotoColumn::MEDIA_RELATIVE_PATH, relativePath, std::string, STRING) \
    F(PhotoColumn::MEDIA_VIRTUAL_PATH, virtualPath, std::string, STRING) \
    F(PhotoColumn::PHOTO_META_DATE_MODIFIED, metaDateModified, int64_t, LONG) \
    F(PhotoColumn::PHOTO_ORIENTATION, orientation, int32_t, INT) \
    F(PhotoColumn::PHOTO_HEIGHT, height, int32_t, INT) \
    F(PhotoColumn::PHOTO_WIDTH, width, int32_t, INT) \
    F(PhotoColumn::PHOTO_SUBTYPE, subtype, int32_t, INT) \
    F(PhotoColumn::PHOTO_BURST_COVER_LEVEL, burstCoverLevel, int32_t, INT) \
    F(PhotoColumn::PHOTO_BURST_KEY, burstKey, std::string, STRING) \
    F(PhotoColumn::PHOTO_DATE_YEAR, dateYear, std::string, STRING) \
    F(PhotoColumn::PHOTO_DATE_MONTH, dateMonth, std::string, STRING) \
    F(PhotoColumn::PHOTO_DATE_DAY, dateDay, std::string, STRING) \
    F(PhotoColumn::PHOTO_USER_COMMENT, userComment, std::string, STRING) \
    F(PhotoColumn::PHOTO_THUMB_STATUS, thumbStatus, int32_t, INT) \
    F(PhotoColumn::PHOTO_SYNC_STATUS, syncStatus, int32_t, INT) \
    F(PhotoColumn::PHOTO_SHOOTING_MODE, shootingMode, std::string, STRING) \
    F(PhotoColumn::PHOTO_SHOOTING_MODE_TAG, shootingModeTag, std::string, STRING) \
    F(PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, dynamicRangeType, int32_t, INT) \
    F(PhotoColumn::PHOTO_HDR_MODE, hdrMode, int32_t, INT) \
    F(PhotoColumn::PHOTO_VIDEO_MODE, videoMode, int32_t, INT) \
    F(PhotoColumn::PHOTO_FRONT_CAMERA, frontCamera, std::string, STRING) \
    F(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, xtStyleTemplateName, std::string, STRING) \
    F(PhotoColumn::PHOTO_DETAIL_TIME, detailTime, std::string, STRING) \
    F(PhotoColumn::PHOTO_EDIT_TIME, editTime, int64_t, LONG) \
    F(PhotoColumn::PHOTO_ORIGINAL_SUBTYPE, originalSubtype, int32_t, INT) \
    F(PhotoColumn::PHOTO_COVER_POSITION, coverPosition, int64_t, LONG) \
    F(PhotoColumn::PHOTO_IS_RECTIFICATION_COVER, isRectificationCover, int32_t, INT) \
    F(PhotoColumn::PHOTO_EXIF_ROTATE, exifRotate, int32_t, INT) \
    F(PhotoColumn::MOVING_PHOTO_EFFECT_MODE, movingPhotoEffectMode, int32_t, INT) \
    F(PhotoColumn::PHOTO_OWNER_ALBUM_ID, ownerAlbumId, int32_t, INT) \
    F(PhotoColumn::PHOTO_ORIGINAL_ASSET_CLOUD_ID, originalAssetCloudId, std::string, STRING) \
    F(PhotoColumn::PHOTO_SOURCE_PATH, sourcePath, std::string, STRING) \
    F(PhotoColumn::SUPPORTED_WATERMARK_TYPE, supportedWatermarkType, int32_t, INT) \
    F(PhotoColumn::IS_STYLE_PHOTO, isStylePhoto, int32_t, INT) \
    F(PhotoColumn::MUSIC_MASTER_MODE, musicMasterMode, int32_t, INT) \
    F(PhotoColumn::PHOTO_STRONG_ASSOCIATION, strongAssociation, int32_t, INT) \
    F(PhotoColumn::PHOTO_DIRTY, dirty, int32_t, INT) \
    F(PhotoColumn::PHOTO_POSITION, position, int32_t, INT) \
    F(PhotoColumn::PHOTO_CLOUD_VERSION, cloudVersion, int64_t, LONG) \
    F(PhotoColumn::PHOTO_LCD_SIZE, lcdSize, std::string, STRING) \
    F(PhotoColumn::PHOTO_THUMB_SIZE, thumbSize, std::string, STRING) \
    F(PhotoColumn::SUPPORTED_DEFERRED_EFFECTS, supportedDeferredEffects, int32_t, INT) \
    F(PhotoColumn::DEFERRED_EFFECT_STATUS, deferredEffectStatus, int32_t, INT) \
    F(PhotoColumn::PHOTO_FILE_SOURCE_TYPE, fileSourceType, int32_t, INT) \
    F(PhotoColumn::PHOTO_STORAGE_PATH, storagePath, std::string, STRING) \
    F(PhotoColumn::PHOTO_LCD_VISIT_TIME, lcdVisitTime, int64_t, LONG) \
    F(PhotoColumn::PHOTO_THUMBNAIL_READY, thumbnailReady, int64_t, LONG) \
    F(PhotoColumn::MEDIA_TIME_PENDING, timePending, int64_t, LONG) \
    F(PhotoColumn::PHOTO_EDIT_DATA_EXIST, editDataExist, int32_t, INT) \
    F(MediaColumn::MEDIA_PACKAGE_NAME, packageName, std::string, STRING) \
    F(PhotoColumn::PHOTO_SOUTH_DEVICE_TYPE, southDeviceType, int32_t, INT) \
    F(PhotoColumn::UNIQUE_ID, uniqueId, std::string, STRING) \
    F(PhotoColumn::PHOTO_RISK_STATUS, photoRiskStatus, int32_t, INT) \
    F(PhotoColumn::PHOTO_LCD_FILE_SIZE, lcdFileSize, int32_t, INT) \
    F(PhotoColumn::LOCAL_ASSET_SIZE, localAssetSize, int64_t, LONG) \
    F(PhotoColumn::COMPRESSION_QUALITY, compressionQuality, int32_t, INT) \
    F(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR, livePhoto4DPair, std::string, STRING) \
    F(PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS, livePhoto4dStatus, int32_t, INT) \
    F(PhotoColumn::PHOTO_IS_SHARED, isShared, int32_t, INT) \
    F(PhotoColumn::PHOTO_SHARE_OWNER_INFO, shareOwnerInfo, std::string, STRING) \
    F(PhotoColumn::PHOTO_SHARE_ALBUM_OWNER, shareAlbumOwner, std::string, STRING) \
    F(PhotoColumn::PHOTO_SHARE_DATE_DAY, shareDateDay, int64_t, LONG) \
    F(PhotoColumn::PHOTO_SHARE_GROUP, shareGroup, int64_t, LONG) \
    F(PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, xtStyleTemplateNumber, int32_t, INT)

/* ---------- 统一展开宏（各消费点直接引用） ---------- */

/* 展开点：photos_po.h 类体内成员声明 */
#define PHOTOS_PO_MEMBER(COL, NAME, CTYPE, DTYPE) std::optional<CTYPE> NAME;

/* 展开点：photos_po_writer.cpp Set/Get 定义（ToStringVal 需在展开点之前定义） */
#define PHOTOS_PO_DEFINE(COL, NAME, CTYPE, DTYPE)                                            \
    void PhotosPoWriter::Set_##NAME(std::variant<int32_t, int64_t, double, std::string> &val)    \
    {                                                                                         \
        bool errConn = !std::holds_alternative<CTYPE>(val);                                   \
        CHECK_AND_RETURN(!errConn);                                                           \
        this->photosPo_.NAME = std::get<CTYPE>(val);                                          \
    }                                                                                         \
    bool PhotosPoWriter::Get_##NAME(std::string &val)                                         \
    {                                                                                         \
        CHECK_AND_RETURN_RET(photosPo_.NAME.has_value(), false);                              \
        val = ToStringVal(photosPo_.NAME.value());                                            \
        return true;                                                                          \
    }

/* 展开点：photos_po_writer.h HANDLERS 条目 */
#define PHOTOS_PO_HANDLER(COL, NAME, CTYPE, DTYPE) \
    {COL, {&PhotosPoWriter::Get_##NAME, &PhotosPoWriter::Set_##NAME}},

/* 展开点：photos_po_writer.h private 函数声明 */
#define PHOTOS_PO_DECL(COL, NAME, CTYPE, DTYPE)                                       \
    void Set_##NAME(std::variant<int32_t, int64_t, double, std::string> &val);        \
    bool Get_##NAME(std::string &val);

/* 展开点：media_column_type.h 列类型条目 */
#define PHOTOS_PO_COLTYPE(COL, NAME, CTYPE, DTYPE) {COL, DataType::DTYPE},

#endif  // OHOS_MEDIA_ORM_PHOTOS_ORM_FIELDS_H
