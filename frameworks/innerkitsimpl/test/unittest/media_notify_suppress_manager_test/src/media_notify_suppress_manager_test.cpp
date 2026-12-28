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

#define MLOG_TAG "NotifySuppressManagerTest"

#include "media_notify_suppress_manager_test.h"

#include <string>
#include <utility>
#include <vector>

#include "file_scan_utils.h"
#include "media_log.h"
#include "media_notify_suppress_manager.h"

namespace OHOS {
namespace Media {
namespace {
using namespace testing::ext;

constexpr int32_t EXPIRED_TIME_MS = 1;
const std::string LAKE_PHYSICAL_PREFIX = "/storage/media/local/files/Docs/HO_DATA_EXT_MISC/";
const std::string NORMAL_PATH_PREFIX = "/data/local/tmp/";

std::string LakeLogicPrefix()
{
    return FileScanUtils::GetCurrentInLakeLogicPrefix();
}

std::string LakePhysicalPath(const std::string &relative)
{
    return LAKE_PHYSICAL_PREFIX + relative;
}

std::string LakeLogicPath(const std::string &relative)
{
    return LakeLogicPrefix() + relative;
}
} // namespace

void MediaNotifySuppressManagerTest::SetUpTestCase() {}

void MediaNotifySuppressManagerTest::TearDownTestCase() {}

void MediaNotifySuppressManagerTest::SetUp()
{
    // 每个用例从空的全局单例状态开始, 避免用例间互相污染
    MediaNotifySuppressManager::GetInstance().suppressed_.clear();
}

void MediaNotifySuppressManagerTest::TearDown()
{
    MediaNotifySuppressManager::GetInstance().suppressed_.clear();
}

/* ==================== GetInstance ==================== */

/**
 * @tc.desc GetInstance returns the same singleton instance test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, GetInstance_ReturnsSameInstance, TestSize.Level1)
{
    // Given: 清空单例状态
    MediaNotifySuppressManager &first = MediaNotifySuppressManager::GetInstance();
    first.suppressed_.clear();

    // When: 通过第一次获取的实例写入状态, 再通过再次获取的实例观察
    std::string path = NORMAL_PATH_PREFIX + "GetInstance/same.mp4";
    first.Suppress({ path });

    // Then: 再次获取的实例能看到同一份状态, 证明返回的是同一对象
    EXPECT_EQ(MediaNotifySuppressManager::GetInstance().suppressed_.size(), 1u);
    EXPECT_TRUE(MediaNotifySuppressManager::GetInstance().IsSuppressed(path));
}

/* ==================== Suppress ==================== */

/**
 * @tc.desc Suppress non-empty path registers exactly one normalized form test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Suppress_NormalPath_RegistersEntry, TestSize.Level1)
{
    // Given: 一条普通路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Suppress/normal.mp4";

    // When: 登记该路径
    inst.Suppress({ path });

    // Then: 仅登记归一化后的一个形态, 且查询命中
    EXPECT_EQ(inst.suppressed_.size(), 1u);
    EXPECT_TRUE(inst.IsSuppressed(path));
}

/**
 * @tc.desc Suppress empty path list is a no-op test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Suppress_EmptyList_NoOp, TestSize.Level1)
{
    // Given: 全局状态为空
    auto &inst = MediaNotifySuppressManager::GetInstance();

    // When: 登记空路径列表
    inst.Suppress({});

    // Then: 不产生任何登记条目
    EXPECT_TRUE(inst.suppressed_.empty());
}

/**
 * @tc.desc Suppress empty or slash-only path produces no entry test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Suppress_EmptyPathForm_NoOp, TestSize.Level1)
{
    // Given: 空串与纯斜杠路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string emptyPath = "";
    std::string slashPath = "///";

    // When: 分别登记
    inst.Suppress({ emptyPath });
    inst.Suppress({ slashPath });

    // Then: 路径展开为空, 不产生登记条目
    EXPECT_TRUE(inst.suppressed_.empty());
}

/**
 * @tc.desc Suppress lake physical path registers both physical and logic forms test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Suppress_LakePhysicalPath_ExpandsBothForms, TestSize.Level1)
{
    // Given: 湖内物理路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string physical = LakePhysicalPath("Pictures/physical.mp4");
    std::string logic = LakeLogicPath("Pictures/physical.mp4");

    // When: 登记物理形态
    inst.Suppress({ physical });

    // Then: 物理/逻辑两种形态均可命中
    EXPECT_EQ(inst.suppressed_.size(), 2u);
    EXPECT_TRUE(inst.IsSuppressed(physical));
    EXPECT_TRUE(inst.IsSuppressed(logic));
}

/**
 * @tc.desc Suppress lake logic path registers both logic and physical forms test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Suppress_LakeLogicPath_ExpandsBothForms, TestSize.Level1)
{
    // Given: 湖内逻辑路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string physical = LakePhysicalPath("Pictures/logic.mp4");
    std::string logic = LakeLogicPath("Pictures/logic.mp4");

    // When: 登记逻辑形态
    inst.Suppress({ logic });

    // Then: 逻辑/物理两种形态均可命中
    EXPECT_EQ(inst.suppressed_.size(), 2u);
    EXPECT_TRUE(inst.IsSuppressed(logic));
    EXPECT_TRUE(inst.IsSuppressed(physical));
}

/**
 * @tc.desc Suppress the same path repeatedly keeps a single entry test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Suppress_DuplicatePath_Idempotent, TestSize.Level1)
{
    // Given: 一条普通路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Suppress/duplicate.mp4";

    // When: 重复登记同一路径
    inst.Suppress({ path });
    inst.Suppress({ path });

    // Then: 仍只有一个登记条目
    EXPECT_EQ(inst.suppressed_.size(), 1u);
    EXPECT_TRUE(inst.IsSuppressed(path));
}

/**
 * @tc.desc Suppress multiple paths registers each independently test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Suppress_MultiplePaths_AllRegistered, TestSize.Level1)
{
    // Given: 两条不同路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string first = NORMAL_PATH_PREFIX + "Suppress/first.mp4";
    std::string second = NORMAL_PATH_PREFIX + "Suppress/second.mp4";

    // When: 一次登记两条路径
    inst.Suppress({ first, second });

    // Then: 两条路径均命中, 条目数为2
    EXPECT_EQ(inst.suppressed_.size(), 2u);
    EXPECT_TRUE(inst.IsSuppressed(first));
    EXPECT_TRUE(inst.IsSuppressed(second));
}

/* ==================== Release ==================== */

/**
 * @tc.desc Release registered path makes it visible again test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Release_RegisteredPath_NotSuppressed, TestSize.Level1)
{
    // Given: 已登记的路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Release/registered.mp4";
    inst.Suppress({ path });
    ASSERT_TRUE(inst.IsSuppressed(path));

    // When: 解除该路径
    inst.Release({ path });

    // Then: 不再命中且条目被清除
    EXPECT_FALSE(inst.IsSuppressed(path));
    EXPECT_TRUE(inst.suppressed_.empty());
}

/**
 * @tc.desc Release empty path list is a no-op test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Release_EmptyList_NoOp, TestSize.Level1)
{
    // Given: 已登记一条路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Release/emptyList.mp4";
    inst.Suppress({ path });

    // When: 解除空路径列表
    inst.Release({});

    // Then: 原有登记不受影响
    EXPECT_EQ(inst.suppressed_.size(), 1u);
    EXPECT_TRUE(inst.IsSuppressed(path));
}

/**
 * @tc.desc Release unregistered path keeps existing entries test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Release_UnregisteredPath_NoOp, TestSize.Level1)
{
    // Given: 已登记路径与未登记路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string registered = NORMAL_PATH_PREFIX + "Release/registeredKeep.mp4";
    std::string unregistered = NORMAL_PATH_PREFIX + "Release/unregistered.mp4";
    inst.Suppress({ registered });

    // When: 解除未登记路径
    inst.Release({ unregistered });

    // Then: 已登记路径仍处于抑制状态
    EXPECT_EQ(inst.suppressed_.size(), 1u);
    EXPECT_TRUE(inst.IsSuppressed(registered));
}

/**
 * @tc.desc Release by another expanded form removes the entry test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Release_AlternateForm_RemovesEntry, TestSize.Level1)
{
    // Given: 以物理形态登记湖内路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string physical = LakePhysicalPath("Pictures/release.mp4");
    std::string logic = LakeLogicPath("Pictures/release.mp4");
    inst.Suppress({ physical });
    ASSERT_EQ(inst.suppressed_.size(), 2u);

    // When: 以逻辑形态解除
    inst.Release({ logic });

    // Then: 物理与逻辑形态均不再命中
    EXPECT_FALSE(inst.IsSuppressed(physical));
    EXPECT_FALSE(inst.IsSuppressed(logic));
    EXPECT_TRUE(inst.suppressed_.empty());
}

/* ==================== IsSuppressed ==================== */

/**
 * @tc.desc IsSuppressed empty path returns false and does not count test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, IsSuppressed_EmptyPath_ReturnsFalse, TestSize.Level1)
{
    // Given: 已登记一条路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    inst.Suppress({ NORMAL_PATH_PREFIX + "IsSuppressed/any.mp4" });
    uint64_t before = inst.GetSkippedMsgCount();

    // When: 查询空串与纯斜杠路径
    bool emptyResult = inst.IsSuppressed("");
    bool slashResult = inst.IsSuppressed("///");

    // Then: 归一化后为空, 直接返回false且不计入跳过数
    EXPECT_FALSE(emptyResult);
    EXPECT_FALSE(slashResult);
    EXPECT_EQ(inst.GetSkippedMsgCount(), before);
}

/**
 * @tc.desc IsSuppressed unregistered path returns false test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, IsSuppressed_UnregisteredPath_ReturnsFalse, TestSize.Level1)
{
    // Given: 仅登记了其他路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string registered = NORMAL_PATH_PREFIX + "IsSuppressed/registered.mp4";
    inst.Suppress({ registered });

    // When: 查询未登记路径
    bool result = inst.IsSuppressed(NORMAL_PATH_PREFIX + "IsSuppressed/other.mp4");

    // Then: 查询不命中
    EXPECT_FALSE(result);
}

/**
 * @tc.desc IsSuppressed normalizes trailing slash before matching test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, IsSuppressed_TrailingSlash_StillMatches, TestSize.Level1)
{
    // Given: 登记不带尾斜杠的路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "IsSuppressed/slash.mp4";
    inst.Suppress({ path });

    // When: 使用带尾斜杠的路径查询
    bool result = inst.IsSuppressed(path + "/");

    // Then: 尾斜杠被归一化, 查询命中
    EXPECT_TRUE(result);
    EXPECT_EQ(inst.suppressed_.size(), 1u);
}

/**
 * @tc.desc IsSuppressed expired entry fails safe and is cleaned lazily test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, IsSuppressed_ExpiredEntry_ReturnsFalseAndErases, TestSize.Level1)
{
    // Given: 已登记但被注入过期时间的条目
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "IsSuppressed/expired.mp4";
    inst.Suppress({ path });
    for (const auto &form : FileScanUtils::ExpandPathForms(path)) {
        inst.suppressed_[form].expireAtMs = EXPIRED_TIME_MS;
    }

    // When: 查询已过期路径
    bool result = inst.IsSuppressed(path);

    // Then: 过期条目失效并触发懒清理
    EXPECT_FALSE(result);
    EXPECT_TRUE(inst.suppressed_.empty());
}

/**
 * @tc.desc IsSuppressed unexpired entry returns true test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, IsSuppressed_UnexpiredEntry_ReturnsTrue, TestSize.Level1)
{
    // Given: 正常登记的条目(过期时间为10分钟后)
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "IsSuppressed/unexpired.mp4";
    inst.Suppress({ path });

    // When: 立即查询
    bool result = inst.IsSuppressed(path);

    // Then: 未过期, 查询命中且条目保留
    EXPECT_TRUE(result);
    EXPECT_EQ(inst.suppressed_.size(), 1u);
}

/* ==================== GetSkippedMsgCount ==================== */

/**
 * @tc.desc GetSkippedMsgCount increments on hit only test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, GetSkippedMsgCount_CountsHitOnly, TestSize.Level1)
{
    // Given: 已登记路径, 记录初始计数
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Stats/hit.mp4";
    uint64_t before = inst.GetSkippedMsgCount();
    inst.Suppress({ path });

    // When: 命中一次, 未命中一次
    EXPECT_TRUE(inst.IsSuppressed(path));
    EXPECT_FALSE(inst.IsSuppressed(NORMAL_PATH_PREFIX + "Stats/miss.mp4"));

    // Then: 仅命中使计数加一
    EXPECT_EQ(inst.GetSkippedMsgCount(), before + 1);
}

/* ==================== MediaNotifySuppressScope ==================== */

/**
 * @tc.desc Scope constructor suppresses and Release removes it test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_ConstructAndRelease_Works, TestSize.Level1)
{
    // Given: 一个作用域路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Scope/explicit.mp4";
    MediaNotifySuppressScope scope({ path });

    // When: 构造后查询, 再显式解除
    ASSERT_TRUE(inst.IsSuppressed(path));
    scope.Release();

    // Then: 解除后不再命中
    EXPECT_FALSE(inst.IsSuppressed(path));
}

/**
 * @tc.desc Scope destructor releases automatically without explicit Release test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_Destructor_AutoReleases, TestSize.Level1)
{
    // Given: 作用域内登记路径
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Scope/destructor.mp4";
    {
        MediaNotifySuppressScope scope({ path });
        ASSERT_TRUE(inst.IsSuppressed(path));
    }

    // When: 离开作用域触发析构
    // Then: 登记被自动解除
    EXPECT_FALSE(inst.IsSuppressed(path));
    EXPECT_TRUE(inst.suppressed_.empty());
}

/**
 * @tc.desc Scope double Release is idempotent test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_DoubleRelease_Idempotent, TestSize.Level1)
{
    // Given: 已构造的作用域
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Scope/double.mp4";
    MediaNotifySuppressScope scope({ path });

    // When: 连续两次解除
    scope.Release();
    scope.Release();

    // Then: 状态幂等, 无残留条目
    EXPECT_FALSE(inst.IsSuppressed(path));
    EXPECT_TRUE(inst.suppressed_.empty());
}

/**
 * @tc.desc Scope move constructor transfers ownership without early release test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_MoveConstructor_OwnershipTransferred, TestSize.Level1)
{
    // Given: 已登记的作用域
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Scope/move.mp4";
    {
        MediaNotifySuppressScope first({ path });
        ASSERT_TRUE(inst.IsSuppressed(path));

        // When: 移动构造出新作用域
        MediaNotifySuppressScope second(std::move(first));

        // Then: 源对象析构不解除, 目标对象仍持有登记
        EXPECT_TRUE(inst.IsSuppressed(path));
        second.Release();
    }
    EXPECT_FALSE(inst.IsSuppressed(path));
}

/**
 * @tc.desc Scope AddPaths registers additional paths test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_AddPaths_RegistersAdditional, TestSize.Level1)
{
    // Given: 已构造的作用域
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string first = NORMAL_PATH_PREFIX + "Scope/first.mp4";
    std::string second = NORMAL_PATH_PREFIX + "Scope/second.mp4";
    MediaNotifySuppressScope scope({ first });

    // When: 追加一条新路径
    scope.AddPaths({ second });

    // Then: 原路径与新增路径均处于抑制状态
    EXPECT_TRUE(inst.IsSuppressed(first));
    EXPECT_TRUE(inst.IsSuppressed(second));
}

/**
 * @tc.desc Scope AddPaths empty list is a no-op test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_AddPathsEmpty_NoOp, TestSize.Level1)
{
    // Given: 已构造的作用域
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Scope/addEmpty.mp4";
    MediaNotifySuppressScope scope({ path });

    // When: 追加空路径列表
    scope.AddPaths({});

    // Then: 原有登记不受影响
    EXPECT_TRUE(inst.IsSuppressed(path));
    EXPECT_EQ(inst.suppressed_.size(), 1u);
}

/**
 * @tc.desc Scope AddPaths after Release is rejected test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_AddPathsAfterRelease_Rejected, TestSize.Level1)
{
    // Given: 已显式解除的作用域
    auto &inst = MediaNotifySuppressManager::GetInstance();
    std::string path = NORMAL_PATH_PREFIX + "Scope/released.mp4";
    std::string latePath = NORMAL_PATH_PREFIX + "Scope/late.mp4";
    MediaNotifySuppressScope scope({ path });
    scope.Release();

    // When: Release 后追加新路径
    scope.AddPaths({ latePath });

    // Then: 不再重新登记, 无残留条目
    EXPECT_FALSE(inst.IsSuppressed(latePath));
    EXPECT_TRUE(inst.suppressed_.empty());
}

/**
 * @tc.desc Scope constructed with empty paths is safe test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(MediaNotifySuppressManagerTest, Scope_EmptyPaths_NoOp, TestSize.Level1)
{
    // Given: 空路径列表
    auto &inst = MediaNotifySuppressManager::GetInstance();
    {
        // When: 使用空路径构造作用域
        MediaNotifySuppressScope scope({});

        // Then: 不产生登记条目
        EXPECT_TRUE(inst.suppressed_.empty());
    }
    EXPECT_TRUE(inst.suppressed_.empty());
}
} // namespace Media
} // namespace OHOS
