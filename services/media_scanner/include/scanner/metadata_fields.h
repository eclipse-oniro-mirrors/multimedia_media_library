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

#ifndef METADATA_FIELDS_H
#define METADATA_FIELDS_H
// 层1 — 扫描 Metadata 字段 X-macro 清单（spec: .scratch/backup-restore-field-config/spec.md 层1）。
// 硬约束：本文件只含预处理指令与注释，禁止任何 C++ 实体（同 photo_table_columns.h 约定）。
//
// 常规条目 7 参数：F(member, StorageType, ReturnType, Setter, Getter, Column, Init)
//   StorageType 取 int32_t/std::string/double；ReturnType 为 getter 返回类型；
//   Setter 签名 void Setter(const VariantData &)；Getter 签名 ReturnType Getter() const；
//   Column 为层2 透传 Put 目标列（同源于 photo_table_columns.h）；Init 为 NSDMI 初值
//   （scanner_utils.h 的 FILE_*_DEFAULT 常量优先）。
//
// 可选字段条目 7 参数：F(member, ValueType, Setter, Getter, HasGetter, Column, ValueOrDefault)
//   存储类型固定 std::optional<ValueType>；ValueOrDefault 为 getter 的 value_or 兜底值。
//   层2 无值策略：默认不 Put（建表 DEFAULT 兜底）；cloud/互操作恢复传
//   putDefaultWhenAbsent=true 保持改造前 value_or 透传。
//
// 准入规则：仅扫描链路纯透传字段入表；带特殊恢复语义（日期回退链/Find* 推导/extra data
//   I/O/Delete+Put 覆盖等）的字段保持手写。
// 顺序约束：清单序即成员声明序与查询列序；只允许末尾追加，禁止改动历史条目。
// 展开点：metadata.h（访问器/成员声明）、metadata.cpp（访问器实现、层2 查询列与
//   字段取值表、memberFuncMap_/valueFuncMap_ 条目）。

#define METADATA_FIELD_LIST(F) \
    F(height_, int32_t, int32_t, SetFileHeight, GetFileHeight, \
        PhotoColumn::PHOTO_HEIGHT, FILE_HEIGHT_DEFAULT) \
    F(width_, int32_t, int32_t, SetFileWidth, GetFileWidth, \
        PhotoColumn::PHOTO_WIDTH, FILE_WIDTH_DEFAULT) \
    F(dynamicRangeType_, int32_t, int32_t, SetDynamicRangeType, GetDynamicRangeType, \
        PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE, FILE_DYNAMIC_RANGE_TYPE_DEFAULT) \
    F(hdrMode_, int32_t, int32_t, SetHdrMode, GetHdrMode, \
        PhotoColumn::PHOTO_HDR_MODE, FILE_HDR_MODE_DEFAULT) \
    /* scanner_utils.h 无对应常量，初值与建表 DEFAULT 0 保持一致 */ \
    F(musicMasterMode_, int32_t, int32_t, SetMusicMasterMode, GetMusicMasterMode, \
        PhotoColumn::MUSIC_MASTER_MODE, 0) \
    F(xtStyleTemplateNumber_, int32_t, int32_t, SetXtStyleTemplateNumber, GetXtStyleTemplateNumber, \
        PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, FILE_XT_STYLE_TEMPLATE_NUMBER_DEFAULT) \
    F(xtStyleTemplateName_, std::string, const std::string&, SetXtStyleTemplateName, \
        GetXtStyleTemplateName, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME, \
        FILE_XT_STYLE_TEMPLATE_NAME_DEFAULT) \
    F(shootingModeTag_, std::string, const std::string&, SetShootingModeTag, GetShootingModeTag, \
        PhotoColumn::PHOTO_SHOOTING_MODE_TAG, "") \
    F(allExif_, std::string, const std::string&, SetAllExif, GetAllExif, \
        PhotoColumn::PHOTO_ALL_EXIF, FILE_All_EXIF_DEFAULT) \
    F(aspectRatio_, double, double, SetFileAspectRatio, GetFileAspectRatio, \
        PhotoColumn::PHOTO_ASPECT_RATIO, FILE_ASPECT_RATIO_DEFAULT) \
    /* fileExt_ 的 getter 名（GetFileExtension）与目标列名（PHOTO_MEDIA_SUFFIX）不对称， \
       属历史命名，保持不变 */ \
    F(fileExt_, std::string, const std::string&, SetFileExtension, GetFileExtension, \
        PhotoColumn::PHOTO_MEDIA_SUFFIX, FILE_EXTENSION_DEFAULT) \
    F(shootingMode_, std::string, const std::string&, SetShootingMode, GetShootingMode, \
        PhotoColumn::PHOTO_SHOOTING_MODE, FILE_SHOOTINGMODE_DEFAULT) \
    F(frontcamera_, std::string, const std::string&, SetFrontCamera, GetFrontCamera, \
        PhotoColumn::PHOTO_FRONT_CAMERA, FILE_FRONT_CAMERA_DEFAULT) \
    /* base_restore 走 InsertUserComment 特殊路径（跳过表排除），cloud 纯透传经生成循环 */ \
    F(userComment_, std::string, const std::string&, SetUserComment, GetUserComment, \
        PhotoColumn::PHOTO_USER_COMMENT, FILE_USER_COMMENT_DEFAULT)

#define METADATA_OPTIONAL_FIELD_LIST(F) \
    F(longitude_, double, SetLongitude, GetLongitude, HasLongitude, \
        PhotoColumn::PHOTO_LONGITUDE, FILE_LONGITUDE_DEFAULT) \
    F(latitude_, double, SetLatitude, GetLatitude, HasLatitude, \
        PhotoColumn::PHOTO_LATITUDE, FILE_LATITUDE_DEFAULT)

// ---- 存量字段生成专用清单 ----
// 准入规则：仅消除 Metadata 存量字段的生成类样板（成员/访问器/双 map），条目不进层2
//   透传（严禁接展开点 4/5 COLUMN_ENTRY/GETTER_ENTRY；GetConfigFieldColumns/
//   GetConfigFieldGetters 保持 16 条红线）。新增字段默认进 METADATA_FIELD_LIST。
// 条目格式同常规条目（7 参数），Column 与改造前手写双 map key 等值。
// 排除（保持手写，不入本清单）：
//   - mediaType_：setter 带范围校验+日志（生成 setter 是裸 std::get，丢校验语义）；
//   - movingPhotoImagePath_：以 MEDIA_FILE_PATH 为 key 注册，与 filePath_ 条目同串冲突；
//     手写行保留在 Init() 生成块之后以维持覆盖时序；
//   - livePhoto4dStatus_：改造前双 map 均无条目，且 metadata_fields_test 008 以其缺席
//     作 valueFuncMap_ 负对照 golden；
//   - frameIndex_/forAdd_/tableName_：非 VariantData 访问器形态。
// 行为追加：exif_rotate/last_visit_time/local_asset_size/cover_position 补入 memberFuncMap_；
//   唯一消费方 FillMetadata 查询列集不含这些列，无运行行为变化（同 METADATA_FIELD_LIST 先例）。
#define METADATA_LEGACY_FIELD_LIST(F) \
    /* B 桶：PhotoColumn 体系 */ \
    F(orientation_, int32_t, int32_t, SetOrientation, GetOrientation, \
        CONST_MEDIA_DATA_DB_ORIENTATION, FILE_ORIENTATION_DEFAULT) \
    F(exifRotate_, int32_t, int32_t, SetExifRotate, GetExifRotate, \
        PhotoColumn::PHOTO_EXIF_ROTATE, 0) \
    F(lastVisitTime_, int64_t, int64_t, SetLastVisitTime, GetLastVisitTime, \
        PhotoColumn::PHOTO_LAST_VISIT_TIME, FILE_LAST_VISIT_TIME_DEFAULT) \
    F(localAssetSize_, int64_t, int64_t, SetLocalAssetSize, GetLocalAssetSize, \
        PhotoColumn::LOCAL_ASSET_SIZE, 0) \
    F(videoMode_, int32_t, int32_t, SetVideoMode, GetVideoMode, \
        PhotoColumn::PHOTO_VIDEO_MODE, FILE_VIDEO_MODE_DEFAULT) \
    F(albumId_, int32_t, int32_t, SetAlbumId, GetAlbumId, \
        PhotoColumn::PHOTO_OWNER_ALBUM_ID, FILE_ALBUM_ID_DEFAULT) \
    F(photoSubType_, int32_t, int32_t, SetPhotoSubType, GetPhotoSubType, \
        PhotoColumn::PHOTO_SUBTYPE, 0) \
    F(movingPhotoEffectMode_, int32_t, int32_t, SetMovingPhotoEffectMode, \
        GetMovingPhotoEffectMode, PhotoColumn::MOVING_PHOTO_EFFECT_MODE, 0) \
    F(coverPosition_, int64_t, int64_t, SetCoverPosition, GetCoverPosition, \
        PhotoColumn::PHOTO_COVER_POSITION, 0) \
    F(isTemp_, int32_t, int32_t, SetIsTemp, GetIsTemp, \
        PhotoColumn::PHOTO_IS_TEMP, FILE_IS_TEMP_DEFAULT) \
    F(photoQuality_, int32_t, int32_t, SetPhotoQuality, GetPhotoQuality, \
        PhotoColumn::PHOTO_QUALITY, 0) \
    F(dirty_, int32_t, int32_t, SetDirty, GetDirty, \
        PhotoColumn::PHOTO_DIRTY, 0) \
    F(detailTime_, std::string, const std::string&, SetDetailTime, GetDetailTime, \
        PhotoColumn::PHOTO_DETAIL_TIME, FILE_DETAIL_TIME_DEFAULT) \
    F(dateYear_, std::string, const std::string&, SetDateYear, GetDateYear, \
        PhotoColumn::PHOTO_DATE_YEAR, "") \
    F(dateMonth_, std::string, const std::string&, SetDateMonth, GetDateMonth, \
        PhotoColumn::PHOTO_DATE_MONTH, "") \
    F(dateDay_, std::string, const std::string&, SetDateDay, GetDateDay, \
        PhotoColumn::PHOTO_DATE_DAY, "") \
    F(isStylePhoto_, int32_t, int32_t, SetIsStylePhoto, GetIsStylePhoto, \
        PhotoColumn::IS_STYLE_PHOTO, FILE_IS_STYLE_PHOTO_DEFAULT) \
    F(burstCoverLevel_, int32_t, int32_t, SetBurstCoverLevel, GetBurstCoverLevel, \
        PhotoColumn::PHOTO_BURST_COVER_LEVEL, BURST_COVER_LEVEL_DEFAULT) \
    F(stageVideoTaskStatus_, int32_t, int32_t, SetStageVideoTaskStatus, \
        GetStageVideoTaskStatus, PhotoColumn::STAGE_VIDEO_TASK_STATUS, STAGE_VIDEO_TASK_STATUS) \
    F(fileSourceType_, int32_t, int32_t, SetFileSourceType, GetFileSourceType, \
        PhotoColumn::PHOTO_FILE_SOURCE_TYPE, FILE_FILE_SOURCE_TYPE_DEFAULT) \
    F(needThumbnail_, int32_t, int32_t, SetNeedThumbnail, GetNeedThumbnail, \
        PhotoColumn::PHOTO_NEED_THUMBNAIL, 1) \
    METADATA_LEGACY_ACCOUNT_FIELD(F) \
    /* C 桶：MediaColumn 体系（mediaType_ 排除，见上方准入规则） */ \
    F(id_, int32_t, int32_t, SetFileId, GetFileId, \
        CONST_MEDIA_DATA_DB_ID, FILE_ID_DEFAULT) \
    F(uri_, std::string, const std::string&, SetUri, GetUri, \
        CONST_MEDIA_DATA_DB_URI, URI_DEFAULT) \
    F(filePath_, std::string, const std::string&, SetFilePath, GetFilePath, \
        CONST_MEDIA_DATA_DB_FILE_PATH, FILE_PATH_DEFAULT) \
    F(relativePath_, std::string, const std::string&, SetRelativePath, GetRelativePath, \
        CONST_MEDIA_DATA_DB_RELATIVE_PATH, FILE_RELATIVE_PATH_DEFAULT) \
    F(mimeType_, std::string, const std::string&, SetFileMimeType, GetFileMimeType, \
        CONST_MEDIA_DATA_DB_MIME_TYPE, DEFAULT_FILE_MIME_TYPE) \
    F(name_, std::string, const std::string&, SetFileName, GetFileName, \
        CONST_MEDIA_DATA_DB_NAME, FILE_NAME_DEFAULT) \
    F(size_, int64_t, int64_t, SetFileSize, GetFileSize, \
        CONST_MEDIA_DATA_DB_SIZE, FILE_SIZE_DEFAULT) \
    F(dateModified_, int64_t, int64_t, SetFileDateModified, GetFileDateModified, \
        CONST_MEDIA_DATA_DB_DATE_MODIFIED, FILE_DATE_MODIFIED_DEFAULT) \
    F(dateAdded_, int64_t, int64_t, SetFileDateAdded, GetFileDateAdded, \
        CONST_MEDIA_DATA_DB_DATE_ADDED, FILE_DATE_ADDED_DEFAULT) \
    F(parentId_, int32_t, int32_t, SetParentId, GetParentId, \
        CONST_MEDIA_DATA_DB_PARENT_ID, FILE_ID_DEFAULT) \
    F(title_, std::string, const std::string&, SetFileTitle, GetFileTitle, \
        CONST_MEDIA_DATA_DB_TITLE, FILE_TITLE_DEFAULT) \
    F(duration_, int32_t, int32_t, SetFileDuration, GetFileDuration, \
        CONST_MEDIA_DATA_DB_DURATION, FILE_DURATION_DEFAULT) \
    F(dateTaken_, int64_t, int64_t, SetDateTaken, GetDateTaken, \
        CONST_MEDIA_DATA_DB_DATE_TAKEN, FILE_DATE_TAKEN_DEFAULT) \
    F(albumName_, std::string, const std::string&, SetAlbumName, GetAlbumName, \
        CONST_MEDIA_DATA_DB_BUCKET_NAME, FILE_ALBUM_NAME_DEFAULT) \
    F(recyclePath_, std::string, const std::string&, SetRecyclePath, GetRecyclePath, \
        CONST_MEDIA_DATA_DB_RECYCLE_PATH, FILE_RECYCLE_PATH_DEFAULT) \
    F(timePending_, int64_t, int64_t, SetTimePending, GetTimePending, \
        CONST_MEDIA_DATA_DB_TIME_PENDING, FILE_TIME_PENDING_DEFAULT) \
    F(ownerPackage_, std::string, const std::string&, SetOwnerPackage, GetOwnerPackage, \
        PhotoColumn::MEDIA_OWNER_PACKAGE, "") \
    /* D 桶：AudioColumn 体系 */ \
    F(album_, std::string, const std::string&, SetAlbum, GetAlbum, \
        CONST_MEDIA_DATA_DB_AUDIO_ALBUM, FILE_ALBUM_NAME_DEFAULT) \
    F(artist_, std::string, const std::string&, SetFileArtist, GetFileArtist, \
        CONST_MEDIA_DATA_DB_ARTIST, FILE_ARTIST_DEFAULT)

// accountId 条目条件编译：宏定义内不允许 #ifdef，故以"条件定义为空/非空"的辅助宏表达
// （与改造前手写条目的 #ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT 包裹语义一致）。
#ifdef MEDIALIBRARY_MULTI_ACCOUNT_SUPPORT
#define METADATA_LEGACY_ACCOUNT_FIELD(F) \
    F(accountId, int32_t, int32_t, SetAccountId, GetAccountId, \
        PhotoColumn::PHOTO_ACCOUNT_ID, -1)
#else
#define METADATA_LEGACY_ACCOUNT_FIELD(F)
#endif

/* ---------- 统一展开宏（各消费点直接引用，无需本地 #define/#undef） ---------- */

/* 展开点 1：metadata.h 类体内访问器声明 */
#define METADATA_FIELD_DECLARE(member, StorageType, ReturnType, Setter, Getter, Column, Init) \
    EXPORT void Setter(const VariantData &value); \
    EXPORT ReturnType Getter() const;

#define METADATA_OPTIONAL_FIELD_DECLARE(member, ValueType, Setter, Getter, HasGetter, Column, \
    ValueOrDefault) \
    EXPORT void Setter(const VariantData &value); \
    EXPORT ValueType Getter() const; \
    EXPORT bool HasGetter() const;

/* 展开点 2：metadata.h 类体内成员声明（NSDMI 初值；构造初始化列表不再包含清单成员） */
#define METADATA_FIELD_DECLARE_MEMBER(member, StorageType, ReturnType, Setter, Getter, Column, Init) \
    StorageType member{Init};

#define METADATA_OPTIONAL_FIELD_DECLARE_MEMBER(member, ValueType, Setter, Getter, HasGetter, \
    Column, ValueOrDefault) \
    std::optional<ValueType> member;

/* 展开点 3：metadata.cpp 访问器实现 */
#define METADATA_FIELD_DEFINE(member, StorageType, ReturnType, Setter, Getter, Column, Init) \
    void Metadata::Setter(const VariantData &value) \
    { \
        member = std::get<StorageType>(value); \
    } \
    \
    ReturnType Metadata::Getter() const \
    { \
        return member; \
    }

#define METADATA_OPTIONAL_FIELD_DEFINE(member, ValueType, Setter, Getter, HasGetter, Column, \
    ValueOrDefault) \
    void Metadata::Setter(const VariantData &value) \
    { \
        member = std::get<ValueType>(value); \
    } \
    \
    ValueType Metadata::Getter() const \
    { \
        return member.value_or(ValueOrDefault); \
    } \
    \
    bool Metadata::HasGetter() const \
    { \
        return member.has_value(); \
    }

/* 展开点 4：metadata.cpp 层2 查询列清单条目 */
#define METADATA_FIELD_COLUMN_ENTRY(member, StorageType, ReturnType, Setter, Getter, Column, Init) \
    Column,

#define METADATA_OPTIONAL_FIELD_COLUMN_ENTRY(member, ValueType, Setter, Getter, HasGetter, Column, \
    ValueOrDefault) \
    Column,

/* 展开点 5：metadata.cpp 层2 字段取值表条目（GetConfigFieldGetters 静态表）。
   每条目 = {列名, 取值函数指针}，函数指针编译期绑定各自 getter，消费方一次
   遍历直接调用，无列名比较分派（O(n)）。写入模式（生成循环体）：HasColumn
   守卫（已存在列跳过，保持与改造前类型化 PutXXX 一致的首写生效）→ entry.get
   取值 → ValuesBucket::Put 落库。守卫不可省略——Put 同 key 后写覆盖。
   可选字段无值：putDefaultWhenAbsent=false 返回 false（不 Put，建表 DEFAULT
   兜底）；true 写 value_or 兜底值（改造前透传行为，golden 锁定）。 */
#define METADATA_FIELD_GETTER_ENTRY(member, StorageType, ReturnType, Setter, Getter, Column, Init) \
    { Column, [](const Metadata &m, NativeRdb::ValueObject &v, bool) { \
        v = NativeRdb::ValueObject(m.Getter()); \
        return true; \
    } },

#define METADATA_OPTIONAL_FIELD_GETTER_ENTRY(member, ValueType, Setter, Getter, HasGetter, Column, \
    ValueOrDefault) \
    { Column, [](const Metadata &m, NativeRdb::ValueObject &v, bool putDefaultWhenAbsent) { \
        if (!m.HasGetter() && !putDefaultWhenAbsent) { \
            return false; \
        } \
        v = NativeRdb::ValueObject(m.Getter()); \
        return true; \
    } },

/* 展开点 6：metadata.cpp memberFuncMap_ 静态构建 lambda 体内条目（funcMap 局部表）。
   须用 operator[] 赋值（非初始化列表）：MEDIA_FILE_PATH("data") 别名行依赖
   后写覆盖 LEGACY 生成块中 filePath_ 条目（初始化列表遇重复 key 后项被忽略）。
   ResultSetDataType 由 StorageType 经 ResultSetDataTypeOf<T>() 特化分派
   （int32_t/std::string/double，int64_t 备用），未特化类型编译期报错。 */
#define METADATA_FIELD_MEMBER_FUNC_MAP_ENTRY(member, StorageType, ReturnType, Setter, Getter, Column, Init) \
    funcMap[Column] = std::make_pair(ResultSetDataTypeOf<StorageType>(), &Metadata::Setter);

#define METADATA_OPTIONAL_FIELD_MEMBER_FUNC_MAP_ENTRY(member, ValueType, Setter, Getter, HasGetter, \
    Column, ValueOrDefault) \
    funcMap[Column] = std::make_pair(ResultSetDataTypeOf<ValueType>(), &Metadata::Setter);

/* 展开点 7：metadata.cpp valueFuncMap_ 静态初始化条目（GetValue 消费）。
   Getter 模板实参 = 清单 ReturnType；类型经 decay 后按 ResultSetDataTypeOf<T>() 分派。
   形参必须命名 GetterFn/SetterFn：宏体引用 Metadata::Getter<R>，形参若同名会被
   预处理器替换成清单 getter 名导致编译错误。 */
#define METADATA_FIELD_VALUE_FUNC_MAP_ENTRY(member, StorageType, ReturnType, SetterFn, GetterFn, Column, Init) \
    {Column, {ResultSetDataTypeOf<std::decay_t<ReturnType>>(), \
        Metadata::Getter<ReturnType>{&Metadata::GetterFn}}},

#define METADATA_OPTIONAL_FIELD_VALUE_FUNC_MAP_ENTRY(member, ValueType, SetterFn, GetterFn, HasGetter, \
    Column, ValueOrDefault) \
    {Column, {ResultSetDataTypeOf<ValueType>(), Metadata::Getter<ValueType>{&Metadata::GetterFn}}},

#endif // METADATA_FIELDS_H
