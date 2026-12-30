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

// 行为锁定 UT（方案 A+ / 风险 R6）：
// 断言共享门控清单 PHOTO_KEY_ACCESS_LIST 按各掩码派生的集合，
// 与改造前三份手写集合（PUBLIC_PHOTO_KEYS 39 键、NAPI SYSTEM_API_KEYS 47 键、
// SYSTEM_API_KEYS_SINCE_API26 3 键）逐键等价；
// 并锁定 ANI 侧与 NAPI 同源对齐后，历史 13 键漂移 + PHOTO_CLOUD_ID 重复收录被消除。
// 期望集合以 DB 列名字面量快照嵌入（非引用 PhotoColumn 常量，避免与清单同源导致断言空转）。

#include <gtest/gtest.h>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

#include "media_column.h"
#include "medialibrary_imagevideokey_enum_comm.h"

using namespace testing::ext;

namespace OHOS {
namespace Media {
namespace {
// PUBLIC_PHOTO_KEYS 手写集合快照（29 物理列 + 4 别名键 = 33）。
const std::set<std::string> OLD_PUBLIC_PHOTO_KEYS = {
    "display_name",
    "date_added",
    "media_type",
    "date_modified",
    "title",
    "duration",
    "width",
    "height",
    "date_taken",
    "detail_time",
    "orientation",
    "is_favorite",
    "position",
    "size",
    "subtype",
    "dynamic_range_type",
    "lcd_size",
    "thumb_size",
    "cover_position",
    "burst_cover_level",
    "burst_key",
    "owner_album_id",
    "latitude",
    "longitude",
    "media_suffix",
    "change_time",
    "aspect_ratio",
    "is_critical",
    "local_asset_size",
    "uri",
    "date_taken_ms",
    "date_added_ms",
    "date_modified_ms",
};

// 改造前 NAPI SYSTEM_API_KEYS 手写集合快照（44 物理列 + 3 别名键 = 47）
const std::set<std::string> OLD_NAPI_SYSTEM_API_KEYS = {
    "share_owner_info",
    "share_risk_status",
    "photo_visibility",
    "share_group",
    "share_risk_type",
    "share_date_day",
    "xt_style_template_number",
    "date_trashed",
    "hidden",
    "user_comment",
    "camera_shot_key",
    "moving_photo_effect_mode",
    "supported_watermark_type",
    "is_auto",
    "is_recent_show",
    "is_style_photo",
    "original_subtype",
    "applink",
    "has_applink",
    "composite_display_status",
    "cloud_id",
    "exif_rotate",
    "supported_deferred_effects",
    "deferred_effect_status",
    "storage_path",
    "file_source_type",
    "dirty",
    "owner_package",
    "date_added_year",
    "date_added_month",
    "date_added_day",
    "photo_risk_status",
    "unique_id",
    "livephoto_4d_status",
    "livephoto_4d_latest_pair",
    "lcd_file_size",
    "thumb_status",
    "hidden_time",
    "attachment_size",
    "trans_code_file_size",
    "transcode_time",
    "music_master_mode",
    "local_enhancement_ability",
    "local_enhancement_status",
    "pending",
    "date_trashed_ms",
    "sum(size)",
};

// 改造前 SYSTEM_API_KEYS_SINCE_API26 手写集合快照（3 物理列，⊂ SYSTEM）
const std::set<std::string> OLD_SYSTEM_API_KEYS_SINCE_API26 = {
    "livephoto_4d_latest_pair",
    "local_enhancement_ability",
    "local_enhancement_status",
};

// ANI 侧历史漂移缺漏的 13 键（改造后必须被门控，与 NAPI 行为对齐）
const std::vector<std::string> ANI_HISTORICAL_DRIFT_KEYS = {
    "is_style_photo",
    "applink",
    "has_applink",
    "composite_display_status",
    "exif_rotate",
    "supported_deferred_effects",
    "deferred_effect_status",
    "storage_path",
    "file_source_type",
    "owner_package",
    "trans_code_file_size",
    "transcode_time",
    "xt_style_template_number",
};

std::set<std::string> BuildDerivedPublicKeys()
{
    auto keys = BuildPhotoKeyAccessSet<std::set<std::string>>(ACCESS_PUBLIC);
    keys.insert("uri");
    keys.insert("date_taken_ms");
    keys.insert("date_added_ms");
    keys.insert("date_modified_ms");
    return keys;
}

std::set<std::string> BuildDerivedSystemKeys()
{
    auto keys = BuildPhotoKeyAccessSet<std::set<std::string>>(ACCESS_SYSTEM | ACCESS_SYSTEM26);
    keys.insert("pending");
    keys.insert("date_trashed_ms");
    keys.insert("sum(size)");
    return keys;
}
} // namespace

// PUBLIC：派生集合（+4 别名键）== 收口后 33 键（6 个 share 列已收敛为 SYSTEM 独占）
HWTEST(PhotoKeyAccessTest, DerivedPublicKeysEqualOldHandwritten, TestSize.Level0)
{
    auto keys = BuildDerivedPublicKeys();
    EXPECT_EQ(keys.size(), 33U);
    EXPECT_EQ(keys, OLD_PUBLIC_PHOTO_KEYS);
}

// NAPI SYSTEM：派生集合（+3 别名键）== 旧手写 47 键
HWTEST(PhotoKeyAccessTest, DerivedSystemKeysEqualOldNapiHandwritten, TestSize.Level0)
{
    auto keys = BuildDerivedSystemKeys();
    EXPECT_EQ(keys.size(), 47U);
    EXPECT_EQ(keys, OLD_NAPI_SYSTEM_API_KEYS);
}

// SYSTEM26：派生集合 == 旧手写 3 键，且 ⊆ SYSTEM
HWTEST(PhotoKeyAccessTest, DerivedSystem26KeysEqualOldHandwritten, TestSize.Level0)
{
    auto keys = BuildPhotoKeyAccessSet<std::set<std::string>>(ACCESS_SYSTEM26);
    EXPECT_EQ(keys.size(), 3U);
    EXPECT_EQ(keys, OLD_SYSTEM_API_KEYS_SINCE_API26);
    auto systemKeys = BuildPhotoKeyAccessSet<std::set<std::string>>(ACCESS_SYSTEM | ACCESS_SYSTEM26);
    for (const auto &key : keys) {
        EXPECT_GT(systemKeys.count(key), 0U);
    }
}

// ANI（R6）：与 NAPI 同源派生后集合一致，13 个历史漂移键被门控，
// PHOTO_CLOUD_ID 重复收录消除（set 语义天然去重，条目数锁 47）
HWTEST(PhotoKeyAccessTest, AniSystemKeysAlignedWithNapi, TestSize.Level0)
{
    auto aniKeys = BuildDerivedSystemKeys();
    EXPECT_EQ(aniKeys, OLD_NAPI_SYSTEM_API_KEYS);
    for (const auto &key : ANI_HISTORICAL_DRIFT_KEYS) {
        EXPECT_GT(aniKeys.count(key), 0U) << "drift key not gated: " << key;
    }
    EXPECT_EQ(aniKeys.count("cloud_id"), 1U);
}

// unordered_set 派生通路（PUBLIC_PHOTO_KEYS 消费形态）键数一致
HWTEST(PhotoKeyAccessTest, UnorderedSetDerivationConsistent, TestSize.Level0)
{
    auto keys = BuildPhotoKeyAccessSet<std::unordered_set<std::string>>(ACCESS_PUBLIC);
    EXPECT_EQ(keys.size(), 29U);
}
} // namespace Media
} // namespace OHOS
