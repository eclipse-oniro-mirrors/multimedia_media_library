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

/*
 * Photos 表 golden 列序 UT（core-column X-macro 设计的迁移期主防线，见设计文档 §4）。
 *
 * 核心价值：CREATE_PHOTO_TABLE 的物理列序必须与现网库列序完全一致（新列只能经
 * ALTER TABLE ADD COLUMN 追加到末尾）。本 UT 用 RdbHelper::GetRdbStore 建临时库、
 * 执行 PhotoUpgrade::CREATE_PHOTO_TABLE，再通过 pragma_table_info 逐行取
 * (name, type, notnull, dflt_value)，与下方硬编码的 golden 序列做【顺序敏感】比对。
 *
 * golden 前缀语义：历史 134 列前缀永不变化，photo_table_columns.h 的 X-macro 清单条目
 * 只允许追加在清单末尾（当前清单 116 条已全量迁入 golden）。任何人把宏条目插到清单中部、改动历史手写列序、或改动历史列的
 * 类型/约束，本 UT 立即红。新增字段走 X-macro 清单追加后，需同步在 golden 序列末尾
 * 追加对应条目（并把 GOLDEN_PHOTO_COLUMN_COUNT +1）。
 *
 * 注意：与仓内先例 media_library_upgrade_schema_test 不同，本 UT 禁止 std::sort ——
 * 比对价值恰在物理列序本身。
 */

#define MLOG_TAG "UpgradeColumnOrderTest"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "media_column.h"
#include "media_log.h"
#include "media_upgrade.h"
#include "rdb_helper.h"

using namespace testing::ext;

namespace OHOS::Media {
namespace {

/** @brief 测试数据库路径（/data/test 测试目录） */
const std::string COLUMN_ORDER_DB_PATH = "/data/test/media_library_column_order_test.db";

/** @brief 数据库连接打开版本号（任意值，仅触发 OnCreate） */
constexpr int32_t TEST_DB_VERSION = 1;

/** @brief pragma_table_info 结果集列下标（cid=0, name=1, type=2, notnull=3, dflt_value=4, pk=5） */
constexpr int32_t PRAGMA_COL_NAME = 1;
constexpr int32_t PRAGMA_COL_TYPE = 2;
constexpr int32_t PRAGMA_COL_NOTNULL = 3;
constexpr int32_t PRAGMA_COL_DFLT = 4;

/**
 * @brief golden 列属性三元组
 *
 * dfltValue == nullptr 表示该列无 DEFAULT 子句（PRAGMA 返回 SQL NULL）；
 * 有 DEFAULT 子句时为 PRAGMA 返回的原始文本（如 "0"、"'-1'"、"NULL"）。
 */
struct GoldenColumn {
    const char *name;
    const char *type;
    int notnull;
    const char *dfltValue;
};

/**
 * @brief Photos 表 golden 列序列（139 列，顺序 = CREATE_PHOTO_TABLE 物理列序）
 *
 * 逐列拷贝自 services/media_rdbstore/src/rdbstore/media_upgrade.cpp 的
 * CREATE_PHOTO_TABLE（列名取 PhotoColumn/MediaColumn 常量值），type/notnull/dfltValue
 * 按 SQLite PRAGMA table_info 的实际分离字段推导：
 *   "INT NOT NULL DEFAULT 1"      -> type=INT,  notnull=1, dflt="1"
 *   "INT DEFAULT 1"               -> type=INT,  notnull=0, dflt="1"
 *   "TEXT"                        -> type=TEXT, notnull=0, dflt=nullptr
 *   "TEXT UNIQUE"                 -> type=TEXT, notnull=0, dflt=nullptr
 *   "TEXT DEFAULT '-1'"           -> type=TEXT, notnull=0, dflt="'-1'"（保留引号）
 *   "TEXT DEFAULT NULL"           -> type=TEXT, notnull=0, dflt="NULL"（字符串，非 SQL NULL）
 *   "INTEGER PRIMARY KEY AUTOINCREMENT" -> type=INTEGER, notnull=0, dflt=nullptr
 */
const GoldenColumn GOLDEN_PHOTO_COLUMNS[] = {
    // ---- MediaColumn 基础列（1-23）----
    { "file_id", "INTEGER", 0, nullptr },                    // INTEGER PRIMARY KEY AUTOINCREMENT
    { "data", "TEXT", 0, nullptr },
    { "size", "BIGINT", 0, nullptr },
    { "title", "TEXT", 0, nullptr },
    { "display_name", "TEXT", 0, nullptr },
    { "media_type", "INT", 0, nullptr },
    { "mime_type", "TEXT", 0, nullptr },
    { "owner_package", "TEXT", 0, nullptr },
    { "owner_appid", "TEXT", 0, nullptr },
    { "package_name", "TEXT", 0, nullptr },
    { "device_name", "TEXT", 0, nullptr },
    { "date_added", "BIGINT", 0, nullptr },
    { "date_modified", "BIGINT", 0, nullptr },
    { "date_taken", "BIGINT", 0, "0" },
    { "duration", "INT", 0, nullptr },
    { "time_pending", "BIGINT", 0, "0" },
    { "is_favorite", "INT", 0, "0" },
    { "date_trashed", "BIGINT", 0, "0" },
    { "date_deleted", "BIGINT", 0, "0" },
    { "hidden", "INT", 0, "0" },
    { "parent", "INT", 0, "0" },
    { "relative_path", "TEXT", 0, nullptr },
    { "virtual_path", "TEXT", 0, nullptr },                  // TEXT UNIQUE
    // ---- PhotoColumn 历史列（24-139）----
    { "dirty", "INT", 0, "1" },
    { "cloud_id", "TEXT", 0, nullptr },
    { "meta_date_modified", "BIGINT", 0, "0" },
    { "sync_status", "INT", 0, "0" },
    { "cloud_version", "BIGINT", 0, "0" },
    { "orientation", "INT", 0, "0" },
    { "exif_rotate", "INT", 1, "0" },
    { "latitude", "DOUBLE", 0, "0" },
    { "longitude", "DOUBLE", 0, "0" },
    { "height", "INT", 0, nullptr },
    { "width", "INT", 0, nullptr },
    { "edit_time", "BIGINT", 0, "0" },
    { "lcd_visit_time", "BIGINT", 0, "0" },
    { "position", "INT", 0, "1" },
    { "subtype", "INT", 0, "0" },
    { "original_subtype", "INT", 0, nullptr },
    { "camera_shot_key", "TEXT", 0, nullptr },
    { "user_comment", "TEXT", 0, nullptr },
    { "all_exif", "TEXT", 0, nullptr },
    { "date_year", "TEXT", 0, nullptr },
    { "date_month", "TEXT", 0, nullptr },
    { "date_day", "TEXT", 0, nullptr },
    { "shooting_mode", "TEXT", 0, nullptr },
    { "shooting_mode_tag", "TEXT", 0, nullptr },
    { "last_visit_time", "BIGINT", 0, "0" },
    { "hidden_time", "BIGINT", 0, "0" },
    { "thumb_status", "INT", 0, "0" },
    { "clean_flag", "INT", 0, "0" },
    { "photo_id", "TEXT", 0, nullptr },
    { "photo_quality", "INT", 0, nullptr },
    { "first_visit_time", "BIGINT", 0, "0" },
    { "deferred_proc_type", "INT", 0, "0" },
    { "dynamic_range_type", "INT", 0, "0" },
    { "moving_photo_effect_mode", "INT", 0, "0" },
    { "cover_position", "BIGINT", 0, "0" },
    { "is_rectification_cover", "INT", 1, "0" },
    { "thumbnail_ready", "BIGINT", 0, "0" },
    { "lcd_size", "TEXT", 0, nullptr },
    { "thumb_size", "TEXT", 0, nullptr },
    { "front_camera", "TEXT", 0, nullptr },
    { "is_temp", "INT", 0, "0" },
    { "burst_cover_level", "INT", 0, "1" },
    { "burst_key", "TEXT", 0, nullptr },
    { "ce_available", "INT", 0, "0" },
    { "ce_status_code", "INT", 0, nullptr },
    { "strong_association", "INT", 0, "0" },
    { "associate_file_id", "INT", 0, "0" },
    { "has_cloud_watermark", "INT", 0, "0" },
    { "detail_time", "TEXT", 0, nullptr },
    { "owner_album_id", "INT", 0, "0" },
    { "original_asset_cloud_id", "TEXT", 0, nullptr },
    { "thumbnail_visible", "INT", 0, "0" },
    { "source_path", "TEXT", 0, nullptr },
    { "supported_watermark_type", "INT", 0, nullptr },
    { "metadata_flags", "INT", 0, "0" },
    { "check_flag", "INT", 0, "0" },
    { "stage_video_task_status", "INT", 1, "0" },
    { "is_auto", "INT", 1, "0" },
    { "media_suffix", "TEXT", 0, nullptr },
    { "is_recent_show", "INT", 1, "1" },
    { "is_style_photo", "INT", 1, "0" },
    { "real_lcd_visit_time", "BIGINT", 1, "0" },
    { "visit_count", "INT", 1, "0" },
    { "lcd_visit_count", "INT", 1, "0" },
    { "xt_style_template_name", "TEXT", 0, "'-1'" },
    { "supported_deferred_effects", "INT", 1, "0" },
    { "deferred_effect_status", "INT", 1, "-1" },
    { "south_device_type", "INT", 1, "0" },
    { "has_applink", "INT", 1, "0" },
    { "applink", "TEXT", 0, nullptr },
    { "transcode_time", "BIGINT", 1, "0" },
    { "trans_code_file_size", "BIGINT", 1, "0" },
    { "exist_compatible_duplicate", "INT", 1, "0" },
    { "composite_display_status", "INT", 1, "0" },
    { "inode", "TEXT", 0, nullptr },
    { "storage_path", "TEXT", 0, nullptr },
    { "file_source_type", "INT", 1, "0" },
    { "hdr_mode", "INT", 1, "0" },
    { "video_mode", "INT", 1, "-1" },
    { "edit_data_exist", "INT", 1, "0" },
    { "aspect_ratio", "DOUBLE", 1, "-2" },
    { "change_time", "BIGINT", 1, "0" },
    { "is_critical", "INT", 1, "0" },
    { "photo_risk_status", "INT", 1, "0" },
    { "moving_photo_enhancement_type", "INT", 1, "0" },
    { "date_added_day", "TEXT", 0, nullptr },
    { "date_added_month", "TEXT", 0, nullptr },
    { "date_added_year", "TEXT", 0, nullptr },
    { "unique_id", "TEXT", 0, "'-1'" },
    { "livephoto_4d_status", "INT", 1, "0" },
    { "livephoto_4d_latest_pair", "TEXT", 0, nullptr },
    { "lcd_file_size", "INT", 1, "0" },
    { "local_asset_size", "BIGINT", 1, "0" },
    { "compression_quality", "INT", 1, "-1" },
    { "need_thumbnail", "INT", 1, "1" },
    { "music_master_mode", "INT", 1, "0" },
    { "file_hidden", "INT", 1, "0" },
    { "attachment_size", "BIGINT", 1, "0" },
    { "local_enhancement_ability", "INT", 1, "0" },
    { "local_enhancement_status", "INT", 1, "0" },
    { "is_shared", "INT", 1, "0" },
    { "share_owner_info", "TEXT", 0, "NULL" },               // TEXT DEFAULT NULL（PRAGMA 返回字符串 "NULL"）
    { "share_album_owner", "TEXT", 0, "NULL" },              // TEXT DEFAULT NULL
    { "photo_visibility", "INT", 1, "0" },
    { "share_risk_status", "INT", 1, "0" },
    { "share_risk_type", "TEXT", 0, "NULL" },                // TEXT DEFAULT NULL
    { "share_date_day", "BIGINT", 1, "0" },
    { "share_group", "BIGINT", 1, "0" },
    { "c2pa_config_info", "TEXT", 0, nullptr },
    { "account_id", "INT", 1, "0" },
    // ---- X-macro 清单条目（photo_table_columns.h，116 条，golden 已全量包含）----
    // 新增字段在此处按清单末尾顺序追加 golden 条目。
    { "xt_style_template_number", "INT", 1, "-2" },
    // ---- X-macro 清单条目·子弹时间兜底转码字段（随清单末尾追加，5 条）----
    { "livephoto_4d_transcode_time", "BIGINT", 1, "0" },
    { "livephoto_4d_transcode_file_size", "BIGINT", 1, "0" },
    { "exist_livephoto_4d_compatible_duplicate", "INTEGER", 1, "0" },
    { "livephoto_4d_transcode_cover_position", "BIGINT", 1, "0" },
    { "livephoto_4d_transcode_file_active", "INTEGER", 1, "0" },
};

/** @brief golden 列数（当前 139：MediaColumn 基础 23 列手写 + X-macro 清单 116 列） */
constexpr size_t GOLDEN_PHOTO_COLUMN_COUNT =
    sizeof(GOLDEN_PHOTO_COLUMNS) / sizeof(GOLDEN_PHOTO_COLUMNS[0]);

/** @brief PRAGMA 实际读取的列属性（顺序保持 PRAGMA 返回序，禁止排序） */
struct ActualColumn {
    std::string name;
    std::string type;
    int notnull;
    bool dfltIsNull;
    std::string dfltValue;
};

/** @brief 测试用数据库打开回调（OnCreate/OnUpgrade 均不做任何建表操作） */
class ColumnOrderTestOpenCallback : public NativeRdb::RdbOpenCallback {
public:
    int32_t OnCreate(NativeRdb::RdbStore &rdbStore) override
    {
        (void)rdbStore;
        return NativeRdb::E_OK;
    }

    int32_t OnUpgrade(NativeRdb::RdbStore &rdbStore, int32_t oldVersion, int32_t newVersion) override
    {
        (void)rdbStore;
        (void)oldVersion;
        (void)newVersion;
        return NativeRdb::E_OK;
    }
};

/**
 * @brief 创建测试数据库存储对象
 *
 * 套 media_library_upgrade_schema_test 的 GetRdbStore 模式（设备 /data/test 临时库，
 * 非 host 内存库）。
 */
static std::shared_ptr<NativeRdb::RdbStore> MakeStore()
{
    NativeRdb::RdbStoreConfig config(COLUMN_ORDER_DB_PATH.substr(COLUMN_ORDER_DB_PATH.rfind('/') + 1));
    config.SetPath(COLUMN_ORDER_DB_PATH);
    config.SetBundleName("com.ohos.medialibrary.medialibrarydata");
    config.SetSecurityLevel(NativeRdb::SecurityLevel::S3);
    ColumnOrderTestOpenCallback callback;
    int32_t err = 0;
    return NativeRdb::RdbHelper::GetRdbStore(config, TEST_DB_VERSION, callback, err);
}

/**
 * @brief 删除测试数据库及其附属文件
 */
static void RemoveTestDb(const std::string &dbPath)
{
    const std::vector<std::string> suffixes = { "", "-wal", "-shm", "-journal" };
    for (const auto &suffix : suffixes) {
        if (std::remove((dbPath + suffix).c_str()) == 0) {
            MEDIA_INFO_LOG("Removed %{public}s", (dbPath + suffix).c_str());
        }
    }
}
} // namespace

// UpgradeColumnOrderTest 测试类生命周期函数实现

class UpgradeColumnOrderTest : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    void SetUp() override
    {
        RemoveTestDb(COLUMN_ORDER_DB_PATH);
    }

    void TearDown() override
    {
        RemoveTestDb(COLUMN_ORDER_DB_PATH);
    }
};

/**
 * @brief Photos 表 golden 列序一致性测试
 *
 * 验证 CREATE_PHOTO_TABLE 建表后的物理列序与 golden 序列逐列一致：
 * 1. 列数 == 139（历史列已全量迁入 X-macro 清单，PRAGMA 三元组与迁移前完全一致）；
 * 2. 按 PRAGMA 返回序（物理列序）逐列比对 (name, type, notnull, dflt_value) 四元组，
 *    顺序敏感、禁止 sort；
 * 3. golden 前缀语义：历史 134 列前缀永不变化，X-macro 宏条目只允许追加在
 *    photo_table_columns.h 清单末尾（新列物理位置与 ALTER TABLE ADD COLUMN 一致）。
 */
HWTEST_F(UpgradeColumnOrderTest, photo_table_column_order_test_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("photo_table_column_order_test_001 start");

    // 1. 建临时库并执行 CREATE_PHOTO_TABLE
    std::shared_ptr<NativeRdb::RdbStore> store = MakeStore();
    ASSERT_NE(store, nullptr) << "Failed to create rdb store";

    int32_t executeRet = store->ExecuteSql(PhotoUpgrade::CREATE_PHOTO_TABLE);
    ASSERT_EQ(executeRet, NativeRdb::E_OK) << "Execute CREATE_PHOTO_TABLE failed: " << executeRet;

    // 2. 逐行读取 pragma_table_info（保持 PRAGMA 返回序，禁止排序）
    std::string pragmaSql = "SELECT * FROM pragma_table_info('" + PhotoColumn::PHOTOS_TABLE + "')";
    auto resultSet = store->QuerySql(pragmaSql);
    ASSERT_NE(resultSet, nullptr) << "Query pragma_table_info failed";

    std::vector<ActualColumn> actualColumns;
    while (resultSet->GoToNextRow() == NativeRdb::E_OK) {
        ActualColumn column;
        resultSet->GetString(PRAGMA_COL_NAME, column.name);
        resultSet->GetString(PRAGMA_COL_TYPE, column.type);
        resultSet->GetInt(PRAGMA_COL_NOTNULL, column.notnull);
        bool isNull = false;
        int32_t errCode = resultSet->IsColumnNull(PRAGMA_COL_DFLT, isNull);
        ASSERT_EQ(errCode, NativeRdb::E_OK) << "IsColumnNull failed";
        column.dfltIsNull = isNull;
        if (!isNull) {
            resultSet->GetString(PRAGMA_COL_DFLT, column.dfltValue);
        }
        actualColumns.push_back(column);
    }

    // 3. 列数断言：大小必须相等后才做逐列校验（禁止 min 截断掩盖多出/缺失列）
    ASSERT_EQ(actualColumns.size(), GOLDEN_PHOTO_COLUMN_COUNT)
        << "Photos column count mismatch: expected " << GOLDEN_PHOTO_COLUMN_COUNT
        << " (MediaColumn 23 + X-macro list 116), actual " << actualColumns.size()
        << ". New fields must be appended only at the end of photo_table_columns.h list";

    // 4. 顺序敏感逐列比对（无 std::sort，按物理列序）
    for (size_t i = 0; i < GOLDEN_PHOTO_COLUMN_COUNT; i++) {
        const GoldenColumn &golden = GOLDEN_PHOTO_COLUMNS[i];
        const ActualColumn &actual = actualColumns[i];
        EXPECT_EQ(actual.name, golden.name)
            << "Column order/name mismatch at index " << i << ": expected " << golden.name
            << ", actual " << actual.name << " (historical column order must never change)";
        EXPECT_EQ(actual.type, golden.type)
            << "Column type mismatch at index " << i << " (" << golden.name << "): expected " << golden.type
            << ", actual " << actual.type;
        EXPECT_EQ(actual.notnull, golden.notnull)
            << "Column notnull mismatch at index " << i << " (" << golden.name << "): expected " << golden.notnull
            << ", actual " << actual.notnull;
        if (golden.dfltValue == nullptr) {
            EXPECT_TRUE(actual.dfltIsNull)
                << "Column dflt_value mismatch at index " << i << " (" << golden.name
                << "): expected SQL NULL, actual \"" << actual.dfltValue << "\"";
        } else {
            EXPECT_FALSE(actual.dfltIsNull)
                << "Column dflt_value mismatch at index " << i << " (" << golden.name
                << "): expected \"" << golden.dfltValue << "\", actual SQL NULL";
            EXPECT_EQ(actual.dfltValue, golden.dfltValue)
                << "Column dflt_value mismatch at index " << i << " (" << golden.name << "): expected \""
                << golden.dfltValue << "\", actual \"" << actual.dfltValue << "\"";
        }
    }

    MEDIA_INFO_LOG("photo_table_column_order_test_001 end");
}
} // namespace OHOS::Media
