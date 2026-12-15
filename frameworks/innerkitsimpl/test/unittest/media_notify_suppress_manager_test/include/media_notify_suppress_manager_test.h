/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef MEDIA_NOTIFY_SUPPRESS_MANAGER_TEST_H
#define MEDIA_NOTIFY_SUPPRESS_MANAGER_TEST_H

#include <gtest/gtest.h>

namespace OHOS {
namespace Media {
class MediaNotifySuppressManagerTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp() override;
    void TearDown() override;
};
} // namespace Media
} // namespace OHOS
#endif // MEDIA_NOTIFY_SUPPRESS_MANAGER_TEST_H
