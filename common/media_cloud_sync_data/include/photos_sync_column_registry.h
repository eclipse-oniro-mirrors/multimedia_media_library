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

#ifndef OHOS_MEDIA_PHOTOS_SYNC_COLUMN_REGISTRY_H
#define OHOS_MEDIA_PHOTOS_SYNC_COLUMN_REGISTRY_H

#include <charconv>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "cloud_media_sync_const.h"

namespace OHOS::Media::CloudSync {
// 通道值：按条目 DataType 持有原始类型（STRING -> string、INT -> int32_t、LONG -> int64_t），
// INT/LONG 不压缩为同一类型——收窄只发生在解析/读取点一次，类型信息全程携带；
// variant 仅存在于转换边界，跨 IPC 仍为 stringfields/int64fields
using PhotosSyncChannelValue = std::variant<std::string, int32_t, int64_t>;

// 转换函数（上/下行共用同一函数指针类型）：
// 入参 nullopt = 缺失（上行缺列/下行缺键）；出参 nullopt = 跳过不写入通道
using PhotosSyncColumnConverter = std::optional<PhotosSyncChannelValue> (*)(
    const std::optional<PhotosSyncChannelValue> &raw);

// 共享跳过钩子：有值透传、缺失跳过
inline std::optional<PhotosSyncChannelValue> PhotosSyncSkipOnMissing(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    return raw;
}

// 0 值跳过钩子（LONG 行）：值为 0 或缺失时跳过不写入通道。
// 用途：height/width 上行为条件写入语义——0 视为无效分辨率不上传（原 HandleWidthAndHeight 逻辑）
inline std::optional<PhotosSyncChannelValue> PhotosSyncSkipOnZero(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    if (!raw.has_value() || std::holds_alternative<int64_t>(*raw) == false ||
        std::get<int64_t>(*raw) == 0) {
        return std::nullopt;
    }
    return raw;
}

// height/width 的下行 -1 哨兵钩子：云端显式下发 -1 视为"云端未下发"，跳过不写通道
// （原 CompensatePropHeight/Width 的 CHECK_AND_RETURN_RET_WARN_LOG(height != -1) 语义收口于此）。
// 缺键赋 int64_t 0（原 GetHeight().value_or(0) 语义，与 DefaultConvert 的 LONG 兜底一致）；
// 0 值透传（落库侧仅打日志、仍写入，与旧行为一致）。仅用于 LONG 行。
inline std::optional<PhotosSyncChannelValue> PhotosSyncSkipDownlinkOnNegOne(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    if (!raw.has_value()) {
        return PhotosSyncChannelValue(static_cast<int64_t>(0));
    }
    if (std::holds_alternative<int64_t>(*raw) && std::get<int64_t>(*raw) == -1) {
        return std::nullopt;
    }
    return raw;
}

// 上行缺列初值钩子：PO 快照缺列（PhotosPoWriter::ToMap 跳过空 optional）时按原
// value_or 语义赋字段初值。初值差异属单字段不对称，允许上行单侧钩子表达；
// 下行初值是数据，用 downlinkDefault 表达，不设下行钩子。
template<int32_t initialValue>
inline std::optional<PhotosSyncChannelValue> PhotosSyncUplinkInitialInt(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    if (!raw.has_value()) {
        return PhotosSyncChannelValue(static_cast<int32_t>(initialValue));
    }
    return raw;
}

// xt_style_template_name 的上行缺列初值：原 record.xtStyleTemplateName.value_or("-1")
inline std::optional<PhotosSyncChannelValue> PhotosSyncUplinkXtStyleTemplateName(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    if (!raw.has_value()) {
        return PhotosSyncChannelValue(std::string("-1"));
    }
    return raw;
}

// date_taken（fileCreateTime 行）的上行缺列初值：原 to_string(dateTaken.value_or(0)) 写 "0" 语义
inline std::optional<PhotosSyncChannelValue> PhotosSyncUplinkInitialDateTaken(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    if (!raw.has_value()) {
        return PhotosSyncChannelValue(std::string("0"));
    }
    return raw;
}

// 恒跳过钩子：单向上行字段的下行挡板——该方向任何输入（含缺失）都不写通道。
// 用于"上行写、下行无读取调用点"的改名对（sourceFileName/fileCreateTime/date_added）
inline std::optional<PhotosSyncChannelValue> PhotosSyncSkipAlways(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    return std::nullopt;
}

// orientation 上行值映射：DB 角度值(0/90/180/270) -> MDK properties.rotate EXIF 值(1/6/3/8)。
// 非法角度与缺列均归 ORIENTATION_NORMAL（原 HandleRotate default 分支 + orientation value_or(0) 语义）
inline std::optional<PhotosSyncChannelValue> PhotosSyncUplinkOrientationToExif(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    int64_t angle = 0;
    if (raw.has_value() && std::holds_alternative<int64_t>(*raw)) {
        angle = std::get<int64_t>(*raw);
    }
    int32_t exif = ORIENTATION_NORMAL;
    switch (angle) {
        case ROTATE_ANGLE_90:
            exif = ORIENTATION_ROTATE_90;
            break;
        case ROTATE_ANGLE_180:
            exif = ORIENTATION_ROTATE_180;
            break;
        case ROTATE_ANGLE_270:
            exif = ORIENTATION_ROTATE_270;
            break;
        default:
            break;  // 0 与非法值均归 ORIENTATION_NORMAL
    }
    return PhotosSyncChannelValue(exif);
}

// orientation 下行值映射：MDK properties.rotate EXIF 值 -> DB 角度值。
// 缺键归 0（原 GetRotate().value_or(ORIENTATION_NORMAL) 经 FILE_ROTATIONS 归 ROTATE_ANGLE_0 语义）；
// 非法 EXIF 值归 0（原 HandleRotation 告警后归 ROTATE_ANGLE_0 语义，告警日志随函数删除不再输出）
inline std::optional<PhotosSyncChannelValue> PhotosSyncDownlinkExifToOrientation(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    if (!raw.has_value() || !std::holds_alternative<int64_t>(*raw)) {
        return PhotosSyncChannelValue(static_cast<int32_t>(ROTATE_ANGLE_0));
    }
    int32_t rotate = static_cast<int32_t>(std::get<int64_t>(*raw));
    auto it = FILE_ROTATIONS.find(rotate);
    if (it == FILE_ROTATIONS.end()) {
        return PhotosSyncChannelValue(static_cast<int32_t>(ROTATE_ANGLE_0));
    }
    return PhotosSyncChannelValue(it->second);
}

// date_added 上行值映射：PO 毫秒值 -> MDK attributes.date_added 秒值
// （原 dateAdded / MILLISECOND_TO_SECOND 语义；缺列归 0）
inline std::optional<PhotosSyncChannelValue> PhotosSyncUplinkMilliToSecond(
    const std::optional<PhotosSyncChannelValue> &raw)
{
    int64_t milli = 0;
    if (raw.has_value() && std::holds_alternative<int64_t>(*raw)) {
        milli = std::get<int64_t>(*raw);
    }
    return PhotosSyncChannelValue(milli / MILLISECOND_TO_SECOND);
}

// 默认转换（上/下行同形）：有值透传；缺失按 DataType 赋初值（STRING -> 空串、INT -> int32_t 0、LONG -> int64_t 0）
inline std::optional<PhotosSyncChannelValue> PhotosSyncDefaultConvert(
    const std::optional<PhotosSyncChannelValue> &raw, DataType type)
{
    if (raw.has_value()) {
        return raw;
    }
    if (type == DataType::STRING) {
        return PhotosSyncChannelValue(std::string());
    }
    if (type == DataType::INT) {
        return PhotosSyncChannelValue(static_cast<int32_t>(0));
    }
    return PhotosSyncChannelValue(static_cast<int64_t>(0));
}

// 通道写入：STRING 行写 stringfields；INT/LONG 行写 int64fields（int32_t 无损宽化为 int64_t）
template<typename T>
inline void PhotosSyncWriteChannel(T &vo, const std::string &key, const PhotosSyncChannelValue &value)
{
    if (std::holds_alternative<std::string>(value)) {
        vo.stringfields[key] = std::get<std::string>(value);
    } else if (std::holds_alternative<int32_t>(value)) {
        vo.int64fields[key] = std::get<int32_t>(value);
    } else {
        vo.int64fields[key] = std::get<int64_t>(value);
    }
}

// MDK recordData 字段容器判别：attributes / properties 两个子 map。
// 用枚举而非 mdkKey 字符串前缀（如 "properties.width"）编码——字符串前缀会把 typo 的失败模式
// 从"静默丢值"升级为"静默走错容器"。顶层 recordData 字段（fileName/size 等）不进注册表，不设 TOP。
enum class PhotosSyncContainer {
    ATTRIBUTES,
    PROPERTIES,
};

// 动态列注册表条目（双钩子模型）。dbColumn 为通道键：默认行 = DB 列名；
// 钩子行可为云侧键（如 lcdAspectRatio 行的 LCD_ASPECT_RATIO，落库目标列由语义函数内部映射）。
// mdkKey 为 MDK attributes/properties 键名（归属由 container 指定），
// 本模块默认行与 DB 列名一致（见 mdk_record_photos_data.cpp）。
// 新增字段判据：纯透传 -> 默认行（双 nullptr）；缺键需跳过/取值需变换 -> 注册对应方向钩子；
// 落库带守卫（回退/映射/保护/钳制）-> service 侧语义落库函数（Compensate*）承担，
// 守卫字段经通道传递、由 Compensate* 从 maps 取值后按原逻辑写入。
// downlinkDefault：下行缺键初值，优先于 PhotosSyncDefaultConvert 的通用兜底（0/空串）；
// 初值逐字段按原始逻辑核定（DTO 哨兵在 DAO 的真实去向），是数据不是逻辑，不用钩子填。
// 不设 uplinkDefault：PO 为 RDB 查询产物，列值恒存在，通用兜底即可。
struct PhotosSyncColumnEntry {
    std::string dbColumn;                  // 通道键（默认行=DB 列名；钩子行可为云侧键）
    std::string mdkKey;                    // MDK attributes/properties 键名
    PhotosSyncContainer container;         // MDK 字段容器判别（attributes/properties）
    DataType type;                         // cloud_media_sync_const.h 中的 DataType 枚举
    PhotosSyncColumnConverter uplink;      // nullptr -> 默认：缺列赋初值
    PhotosSyncColumnConverter downlink;    // nullptr -> 默认：缺键赋初值
    std::optional<PhotosSyncChannelValue> downlinkDefault; // 缺键初值；nullopt -> 通用兜底 0/空串
};

// 注册表总说明：全部 Photos 上下行动态列的转换规格单点维护于此。
// 准入判据：上/下行转换均为单字段纯函数（含缺省、改名、值映射）的字段方可入表；
// 转换本身跨字段（联判/派生/跨容器回退/同键双写，如 date_year 三联派生、duration 双容器、
// exif_rotate 跨容器回读、position JSON 编解码）永久出表，走显式转换代码并过评审。
// 服务侧落库不设通用注册表循环——落库由 cloud_sync_convert.cpp 的 Compensate* 逐字段函数承担
// （结构保持显式，落库字段从 data.stringfields/int64fields 取值），DB 列归属无重叠之虞。
// 注意：title/burst_key/shooting_mode 的 DB 落库带守卫（本地值保护/跨字段映射/sourceFileName 兜底），
// 由 service 侧语义落库函数承担，本表只管转换透传。
// 访问器（Meyers 单例）：注册表条目从 media_column.cpp 动态初始化的 PhotoColumn/MediaColumn
// const std::string 拷贝构造，跨 TU 动态初始化顺序未指定。若用命名空间级动态初始化变量，
// 本 TU 可能先于 media_column.cpp 完成初始化，导致 dbColumn/mdkKey 固化为空串。
// 函数内局部 static 保证首次调用（运行期）晚于所有命名空间级动态初始化，
// 与 medialibrary_imagevideokey_enum_comm.h 的 PhotoKeyAccessTable 采用同等防护。
inline const std::vector<PhotosSyncColumnEntry> &GetPhotoSyncColumnRegistry()
{
    static const std::vector<PhotosSyncColumnEntry> registry = {
    { PhotoColumn::MEDIA_TITLE,             PhotoColumn::MEDIA_TITLE,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    { PhotoColumn::MEDIA_RELATIVE_PATH,     PhotoColumn::MEDIA_RELATIVE_PATH,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_BURST_KEY,         PhotoColumn::PHOTO_BURST_KEY,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_SHOOTING_MODE,     PhotoColumn::PHOTO_SHOOTING_MODE,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_SHOOTING_MODE_TAG, PhotoColumn::PHOTO_SHOOTING_MODE_TAG,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_FRONT_CAMERA,      PhotoColumn::PHOTO_FRONT_CAMERA,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    // 下行 SkipOnMissing：保持旧白名单行为——MDK 缺键时不写通道、不落库（而非赋 0 覆盖库内值）
    { PhotoColumn::MUSIC_MASTER_MODE,       PhotoColumn::MUSIC_MASTER_MODE,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr,
      PhotosSyncSkipOnMissing,              std::nullopt },
    // height/width 的 MDK 键位于 properties 子 map，为云端固定键名（非 PhotoColumn 列名）；
    // 上行 SkipOnZero：0 视为无效分辨率不上传（原 HandleWidthAndHeight 条件写入语义）；
    // 下行 SkipDownlinkOnNegOne：云端下发 -1 视为未下发不写通道（原 CompensatePropHeight/Width
    // 的 height != -1 哨兵语义，收口点在此，service 侧存在性检查为下游防线）
    { PhotoColumn::PHOTO_HEIGHT,            "height",
      PhotosSyncContainer::PROPERTIES,      DataType::LONG,   PhotosSyncSkipOnZero,
      PhotosSyncSkipDownlinkOnNegOne,       std::nullopt },
    { PhotoColumn::PHOTO_WIDTH,             "width",
      PhotosSyncContainer::PROPERTIES,      DataType::LONG,   PhotosSyncSkipOnZero,
      PhotosSyncSkipDownlinkOnNegOne,       std::nullopt },
    // attributes string 纯透传默认行：virtual_path/unique_id/package_name 全链路缺省空串
    { MediaColumn::MEDIA_VIRTUAL_PATH,      MediaColumn::MEDIA_VIRTUAL_PATH,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    { PhotoColumn::UNIQUE_ID,               PhotoColumn::UNIQUE_ID,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    { MediaColumn::MEDIA_PACKAGE_NAME,      MediaColumn::MEDIA_PACKAGE_NAME,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    // 下行 SkipOnMissing：保持旧白名单行为——MDK 缺键时不写通道、不落库（落库带本地值保护，
    // 由 CompensateLivePhoto4DPair 承担）；上行 SkipOnMissing：ToMap 缺列（PO 未设值）时跳过
    { PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR,
      PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_LATEST_PAIR,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, PhotosSyncSkipOnMissing,
      PhotosSyncSkipOnMissing,              std::nullopt },
    // 上行 SkipOnMissing：值由 HandleLcdAspectRatio 从 poMap[PHOTO_LCD_SIZE] 改名写入通道
    // （跨字段转换不入表，PO map 无 lcd_aspect_ratio 键，SkipOnMissing 防默认空串覆盖）；
    // 下行 SkipOnMissing：保持旧白名单缺键跳过（落库由 CompensatePhotoLcdSize 反向改名承担）
    { PhotoColumn::LCD_ASPECT_RATIO,        PhotoColumn::LCD_ASPECT_RATIO,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, PhotosSyncSkipOnMissing,
      PhotosSyncSkipOnMissing,              std::nullopt },
    // properties string 纯透传默认行：detail_time 的 DB 列名与 MDK properties 键同名
    { PhotoColumn::PHOTO_DETAIL_TIME,       PhotoColumn::PHOTO_DETAIL_TIME,
      PhotosSyncContainer::PROPERTIES,      DataType::STRING, nullptr, nullptr, std::nullopt },
    // 上行 SkipOnMissing：上行值为 dateAdded 派生（跨字段），显式写入保留在 HandleProperties，
    // SkipOnMissing 防默认空串覆盖派生值；下行 nullptr：缺键赋空串（同原 value_or("")）
    { FILE_FIRST_UPDATE_TIME,              FILE_FIRST_UPDATE_TIME,
      PhotosSyncContainer::PROPERTIES,      DataType::STRING, PhotosSyncSkipOnMissing,
      nullptr,                              std::nullopt },
    // attributes int64 纯透传默认行：上/下行缺省均为 0（同原 value_or(0) 链路）；
    // 下行哨兵语义（DTO -1/-2 初值在 Compensate* 的跳过检查）由 service 侧落库函数保留，
    // 云端显式下发的 -1 经 int64fields 原样传递、仍被 Compensate* 哨兵检查拦截。
    // photo_risk_status 的落库守卫（>=1 才写、is_critical 派生）由 CompensateAttRiskStatus/
    // CompensateAttIsCritical 承担，本表只管转换透传。
    { PhotoColumn::PHOTO_HIDDEN_TIME,       PhotoColumn::PHOTO_HIDDEN_TIME,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_EDIT_TIME,         PhotoColumn::PHOTO_EDIT_TIME,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_IS_RECTIFICATION_COVER,
      PhotoColumn::PHOTO_IS_RECTIFICATION_COVER,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE,
      PhotoColumn::PHOTO_DYNAMIC_RANGE_TYPE,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_HDR_MODE,          PhotoColumn::PHOTO_HDR_MODE,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::SUPPORTED_WATERMARK_TYPE,
      PhotoColumn::SUPPORTED_WATERMARK_TYPE,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::IS_STYLE_PHOTO,          PhotoColumn::IS_STYLE_PHOTO,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_STRONG_ASSOCIATION,
      PhotoColumn::PHOTO_STRONG_ASSOCIATION,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::SUPPORTED_DEFERRED_EFFECTS,
      PhotoColumn::SUPPORTED_DEFERRED_EFFECTS,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_EDIT_DATA_EXIST,   PhotoColumn::PHOTO_EDIT_DATA_EXIST,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    { PhotoColumn::PHOTO_RISK_STATUS,       PhotoColumn::PHOTO_RISK_STATUS,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr, nullptr, std::nullopt },
    // 初值钩子行：上/下行缺省均为字段原始初值（非通用 0/空串）——上行用初值钩子
    // （原 PO value_or 语义），下行用 downlinkDefault（原 MDK getter value_or 语义）；
    // 落库守卫（burst_cover_level 钳制、deferred_effect_status -2 哨兵、compression_quality
    // -1 跳过、xt_style_template_name 空串跳过）由 service 侧 Compensate* 保留承担
    { PhotoColumn::PHOTO_BURST_COVER_LEVEL, PhotoColumn::PHOTO_BURST_COVER_LEVEL,
      PhotosSyncContainer::ATTRIBUTES,      DataType::INT,    PhotosSyncUplinkInitialInt<1>,
      nullptr,                              PhotosSyncChannelValue(static_cast<int32_t>(1)) },
    { PhotoColumn::PHOTO_VIDEO_MODE,        PhotoColumn::PHOTO_VIDEO_MODE,
      PhotosSyncContainer::ATTRIBUTES,      DataType::INT,    PhotosSyncUplinkInitialInt<-1>,
      nullptr,                              PhotosSyncChannelValue(static_cast<int32_t>(-1)) },
    { PhotoColumn::DEFERRED_EFFECT_STATUS,  PhotoColumn::DEFERRED_EFFECT_STATUS,
      PhotosSyncContainer::ATTRIBUTES,      DataType::INT,    PhotosSyncUplinkInitialInt<-1>,
      nullptr,                              PhotosSyncChannelValue(static_cast<int32_t>(-1)) },
    { PhotoColumn::COMPRESSION_QUALITY,     PhotoColumn::COMPRESSION_QUALITY,
      PhotosSyncContainer::ATTRIBUTES,      DataType::INT,    PhotosSyncUplinkInitialInt<-1>,
      nullptr,                              PhotosSyncChannelValue(static_cast<int32_t>(-1)) },
    { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME,
      PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NAME,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, PhotosSyncUplinkXtStyleTemplateName,
      nullptr,                              PhotosSyncChannelValue(std::string("-1")) },
    // 改名对 + 值映射行（准入判据：双向均为单字段纯函数）：
    // displayName -> properties.sourceFileName：上行单字段改名，下行无读取调用点（SkipAlways 挡板）；
    // display_name 通道键 = PO 列名，mdkKey 为云端固定键名
    { MediaColumn::MEDIA_NAME,              "sourceFileName",
      PhotosSyncContainer::PROPERTIES,      DataType::STRING, nullptr,
      PhotosSyncSkipAlways,                 std::nullopt },
    // dateTaken -> properties.fileCreateTime：上行单字段改名（PO 毫秒值字符串原样透传，
    // 原 std::to_string(dateTaken) 与 ToMap 字符串化等价；缺列初值钩子恢复原
    // to_string(dateTaken.value_or(0)) 写 "0" 语义），下行无读取调用点（SkipAlways）
    { MediaColumn::MEDIA_DATE_TAKEN,        "fileCreateTime",
      PhotosSyncContainer::PROPERTIES,      DataType::STRING, PhotosSyncUplinkInitialDateTaken,
      PhotosSyncSkipAlways,                 std::nullopt },
    // orientation <-> properties.rotate：双向单字段值映射（角度 0/90/180/270 <-> EXIF 1/6/3/8），
    // 上/下行各一个方向钩子；下行缺键/非法值归角度 0（原 HandleRotation 语义）；
    // 落库由 CompensatePropOrientation 经 int64fields[orientation] 承担。
    // 注意：上行 VO 的 orientation 强类型成员保留——HandleAttachments 缩略图目录选择
    // （orientation 与 exifRotate 跨字段）仍需读取，与通道并存非双写（不同消费点）
    { PhotoColumn::PHOTO_ORIENTATION,       "rotate",
      PhotosSyncContainer::PROPERTIES,      DataType::INT,    PhotosSyncUplinkOrientationToExif,
      PhotosSyncDownlinkExifToOrientation,  std::nullopt },
    // dateAdded -> attributes.date_added：上行单字段值映射（毫秒 -> 秒），下行本链路无读取
    // （GetDateAdded 仅供 CreateRecord 路径），SkipAlways 挡板。
    // 同源两键：date_added 通道键本行占用，properties.first_update_time 的上行写入
    // 保留显式代码（见 cloud_file_data_convert.cpp HandleProperties）
    { MediaColumn::MEDIA_DATE_ADDED,        MediaColumn::MEDIA_DATE_ADDED,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   PhotosSyncUplinkMilliToSecond,
      PhotosSyncSkipAlways,                 std::nullopt },
    // dateModified -> attributes.editedTime_ms：上行单字段改名（毫秒原样），下行缺键赋 0
    // （原 GetEditedTimeMs().value_or(0) 语义）；落库消费方（CompensateTimeInfo 等）
    // 经 int64fields[date_modified] 读取。同源两键：attributes.date_modified（秒值）的
    // 上行写入保留显式代码（见 HandleUniqueFileds）
    { MediaColumn::MEDIA_DATE_MODIFIED,     "editedTime_ms",
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   nullptr,
      nullptr,                              std::nullopt },
    // SkipOnMissing 行：双向纯透传但保持"缺键/缺列不写通道"语义；
    // 落库守卫（日期校验回退、4d 状态钳制与本地值保护）
    // 由 CompensateDateAddedYearMonthDay/HandleLivePhoto4dStatus 保留承担
    { PhotoColumn::PHOTO_DATE_ADDED_YEAR,   PhotoColumn::PHOTO_DATE_ADDED_YEAR,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, PhotosSyncSkipOnMissing,
      PhotosSyncSkipOnMissing,              std::nullopt },
    { PhotoColumn::PHOTO_DATE_ADDED_MONTH,  PhotoColumn::PHOTO_DATE_ADDED_MONTH,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, PhotosSyncSkipOnMissing,
      PhotosSyncSkipOnMissing,              std::nullopt },
    { PhotoColumn::PHOTO_DATE_ADDED_DAY,    PhotoColumn::PHOTO_DATE_ADDED_DAY,
      PhotosSyncContainer::ATTRIBUTES,      DataType::STRING, PhotosSyncSkipOnMissing,
      PhotosSyncSkipOnMissing,              std::nullopt },
    { PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
      PhotoColumn::MOVING_PHOTO_LIVEPHOTO_4D_STATUS,
      PhotosSyncContainer::ATTRIBUTES,      DataType::LONG,   PhotosSyncSkipOnMissing,
      PhotosSyncSkipOnMissing,              std::nullopt },
    // attributes int64 默认行 + downlinkDefault：下行缺键初值精确编码原 value_or 语义
    // （media_type=-1，其余 7 列=0）；
    // 落库守卫（media_type 回退 basicFileType、meta_date_modified 回退 basicEditedTime、
    // -1 哨兵跳过、is_shared 场景一致性校验）由 Compensate* 保留承担
    { PhotoColumn::MEDIA_TYPE,               PhotoColumn::MEDIA_TYPE,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(-1)) },
    { PhotoColumn::MEDIA_HIDDEN,             PhotoColumn::MEDIA_HIDDEN,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(0)) },
    { PhotoColumn::PHOTO_META_DATE_MODIFIED, PhotoColumn::PHOTO_META_DATE_MODIFIED,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(0)) },
    { PhotoColumn::PHOTO_SUBTYPE,            PhotoColumn::PHOTO_SUBTYPE,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(0)) },
    { PhotoColumn::PHOTO_ORIGINAL_SUBTYPE,   PhotoColumn::PHOTO_ORIGINAL_SUBTYPE,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(0)) },
    { PhotoColumn::PHOTO_COVER_POSITION,     PhotoColumn::PHOTO_COVER_POSITION,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(0)) },
    { PhotoColumn::MOVING_PHOTO_EFFECT_MODE, PhotoColumn::MOVING_PHOTO_EFFECT_MODE,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(0)) },
    { PhotoColumn::PHOTO_IS_SHARED,          PhotoColumn::PHOTO_IS_SHARED,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   nullptr, nullptr,
      PhotosSyncChannelValue(static_cast<int64_t>(0)) },
    // 单向上行行（下行 SkipAlways）：owner_album_id 上行默认（PO 缺列兜底 0，与原
    // record.ownerAlbumId.value_or(0) 一致），下行全链路无读取调用点（SkipAlways 挡板）
    { PhotoColumn::PHOTO_OWNER_ALBUM_ID,     PhotoColumn::PHOTO_OWNER_ALBUM_ID,
      PhotosSyncContainer::ATTRIBUTES,       DataType::INT,    nullptr,
      PhotosSyncSkipAlways,                  std::nullopt },
    // xt_style_template_number：上行 PO 缺列初值 -2；下行云端缺键不落库；
    // 命中时经 int64fields 由服务侧 Handle* 落库（int64 -> int32 cast 在 Handle 内）
    { PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER, PhotoColumn::PHOTO_XT_STYLE_TEMPLATE_NUMBER,
      PhotosSyncContainer::ATTRIBUTES,       DataType::LONG,   PhotosSyncUplinkInitialInt<-2>,
      PhotosSyncSkipOnMissing,               std::nullopt },
    };
    return registry;
}

// 注册表启动期自检（懒加载收口，首次使用前调用一次）：
// 1. dbColumn/mdkKey 非空；2. dbColumn 无重复（通道键唯一）；3. (container, mdkKey) 无重复；
// 4. downlinkDefault 的 variant 持有类型与条目 DataType 一致（STRING->string、INT->int32_t、LONG->int64_t）。
// 返回 true 表示通过。字段名 typo 的失败模式从编译错误变为运行时静默丢值，
// 本自检 + 全列 round-trip UT 是强制补偿。返回 bool 而非 errno：本头为纯 common 层，
// 不依赖 frameworks/utils 的错误码头文件。
inline bool PhotosSyncValidateRegistry()
{
    std::set<std::string> dbColumns;
    std::set<std::pair<PhotosSyncContainer, std::string>> mdkKeys;
    for (const auto &entry : GetPhotoSyncColumnRegistry()) {
        if (entry.dbColumn.empty() || entry.mdkKey.empty()) {
            return false;
        }
        if (!dbColumns.insert(entry.dbColumn).second) {
            return false;
        }
        if (!mdkKeys.insert({ entry.container, entry.mdkKey }).second) {
            return false;
        }
        if (entry.downlinkDefault.has_value()) {
            bool typeMatch = (entry.type == DataType::STRING &&
                std::holds_alternative<std::string>(*entry.downlinkDefault)) ||
                (entry.type == DataType::INT &&
                std::holds_alternative<int32_t>(*entry.downlinkDefault)) ||
                (entry.type == DataType::LONG &&
                std::holds_alternative<int64_t>(*entry.downlinkDefault));
            if (!typeMatch) {
                return false;
            }
        }
    }
    return true;
}

// 上行 PO→VO 填充：从 PhotosPoWriter::ToMap() 的列值快照（全 string 化）按注册表抽列写通道。
// 取值链：原始值（PO 缺列 = nullopt）-> uplink 钩子（若有）-> 无钩子时 DefaultConvert（缺列赋初值）。
// 钩子返回 nullopt 即跳过不写通道（如 height/width 的 SkipOnZero）。
// PoMapType 兼容 std::unordered_map/std::map<std::string, std::string>。
template<typename T, typename PoMapType>
inline void PhotosSyncFillFromPoMap(T &vo, const PoMapType &poMap)
{
    for (const auto &entry : GetPhotoSyncColumnRegistry()) {
        std::optional<PhotosSyncChannelValue> raw;
        auto it = poMap.find(entry.dbColumn);
        if (it != poMap.end()) {
            if (entry.type == DataType::STRING) {
                raw = PhotosSyncChannelValue(it->second);
            } else {
                int64_t val = 0;
                auto [ptr, ec] = std::from_chars(it->second.data(), it->second.data() + it->second.size(), val);
                // 整串消费校验（同旧白名单循环写法）：带尾随垃圾的字符串视为解析失败，走缺列路径
                if (ec == std::errc() && ptr == it->second.data() + it->second.size()) {
                    raw = PhotosSyncChannelValue(val);
                }
            }
        }
        auto value = entry.uplink != nullptr ? entry.uplink(raw)
            : PhotosSyncDefaultConvert(raw, entry.type);
        if (value.has_value()) {
            PhotosSyncWriteChannel(vo, entry.dbColumn, *value);
        }
    }
}

// 下行取值解析：原始值（MDK 缺键 = nullopt）按注册表条目解析为通道值。
// 取值链：downlink 钩子（若有，nullopt 出参 = 跳过）-> 无钩子时 downlinkDefault ->
// DefaultConvert 通用兜底（0/空串）。返回 nullopt 表示不写通道。
inline std::optional<PhotosSyncChannelValue> PhotosSyncResolveDownlinkValue(
    const PhotosSyncColumnEntry &entry, const std::optional<PhotosSyncChannelValue> &raw)
{
    if (entry.downlink != nullptr) {
        return entry.downlink(raw);
    }
    if (!raw.has_value() && entry.downlinkDefault.has_value()) {
        return entry.downlinkDefault;
    }
    return PhotosSyncDefaultConvert(raw, entry.type);
}
}  // namespace OHOS::Media::CloudSync
#endif  // OHOS_MEDIA_PHOTOS_SYNC_COLUMN_REGISTRY_H
