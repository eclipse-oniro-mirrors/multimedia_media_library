/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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
 
#ifndef GET_HIGHLIGHT_ALBUM_INFO_TEST
#define GET_HIGHLIGHT_ALBUM_INFO_TEST
 
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "userfile_manager_types.h"
#include "value_object.h"
 
namespace OHOS {
namespace Media {
class GetHightlightAlbumInfoTest : public testing::Test {
public:
    static void SetUpTestCase(void);
    static void TearDownTestCase(void);
    void SetUp();
    void TearDown();
};
class BatchHighlightAlbumInfosTest : public GetHightlightAlbumInfoTest {
protected:
    int32_t InsertAlbumWithCovers(PhotoAlbumSubType subtype, const NativeRdb::ValueObject &highlightStatus,
        const std::vector<std::string> &ratios);
    void TearDown() override;

private:
    static void DeleteTestRows(const std::string &table, const std::string &column, int32_t id);
    std::vector<int32_t> albumIds_;
    std::vector<int32_t> highlightIds_;
};
} // namespace Media
} // namespace OHOS
#endif // GET_HIGHLIGHT_ALBUM_INFO_TEST