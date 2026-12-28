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

#define MLOG_TAG "GetProgressCallbackVoUnitTest"

#include "get_progress_callback_vo.h"

#include <cstdlib>
#include <string>

#include "gtest/gtest.h"
#include "message_parcel.h"
#include "parcel.h"

using namespace testing::ext;

namespace OHOS {
namespace Media {

namespace {
constexpr int32_t TWO_ENTRIES = 2;
constexpr int32_t ONE_ENTRY = 1;

class LimitedAllocator : public Allocator {
public:
    explicit LimitedAllocator(size_t limit) : limit_(limit) {}
    ~LimitedAllocator() override = default;

    void *Realloc(void *data, size_t newSize) override
    {
        if (newSize > limit_) {
            return nullptr;
        }
        return std::realloc(data, newSize);
    }

    void *Alloc(size_t size) override
    {
        return std::malloc(size);
    }

    void Dealloc(void *data) override
    {
        std::free(data);
    }

private:
    size_t limit_;
};
}  // namespace

class TestGetProgressCallbackVo : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override {}
    void TearDown() override {}
};

/**
 * @tc.desc GetProgressCallbackReqBody Marshalling test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, ReqBodyMarshallingReturnTrue, TestSize.Level1)
{
    // Given: a request body and a valid parcel.
    GetProgressCallbackReqBody reqBody;
    MessageParcel parcel;

    // When: marshalling the request body.
    bool result = reqBody.Marshalling(parcel);

    // Then: marshalling succeeds without writing data.
    EXPECT_TRUE(result);
    EXPECT_EQ(parcel.GetDataSize(), 0);
}

/**
 * @tc.desc GetProgressCallbackReqBody Unmarshalling test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, ReqBodyUnmarshallingReturnTrue, TestSize.Level1)
{
    // Given: a request body and an empty parcel.
    GetProgressCallbackReqBody reqBody;
    MessageParcel parcel;

    // When: unmarshalling the request body.
    bool result = reqBody.Unmarshalling(parcel);

    // Then: unmarshalling succeeds even when the parcel is empty.
    EXPECT_TRUE(result);
    EXPECT_EQ(parcel.GetReadPosition(), 0);
}

/**
 * @tc.desc GetProgressCallbackRespBody Unmarshalling with zero size test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespUnmarshallingZeroSizeReturnEmptyMap, TestSize.Level1)
{
    // Given: a parcel whose map size is zero.
    MessageParcel parcel;
    parcel.WriteInt32(0);
    GetProgressCallbackRespBody respBody;
    respBody.progressMap["stale"] = 1.0;

    // When: unmarshalling the response body.
    bool result = respBody.Unmarshalling(parcel);

    // Then: the method returns true and leaves the map untouched.
    EXPECT_TRUE(result);
    EXPECT_EQ(respBody.progressMap.size(), 1);
    EXPECT_DOUBLE_EQ(respBody.progressMap["stale"], 1.0);
}

/**
 * @tc.desc GetProgressCallbackRespBody Unmarshalling with negative size test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespUnmarshallingNegativeSizeReturnEmptyMap, TestSize.Level1)
{
    // Given: a parcel whose map size is negative.
    MessageParcel parcel;
    parcel.WriteInt32(-1);
    GetProgressCallbackRespBody respBody;

    // When: unmarshalling the response body.
    bool result = respBody.Unmarshalling(parcel);

    // Then: the method returns true and the map stays empty.
    EXPECT_TRUE(result);
    EXPECT_TRUE(respBody.progressMap.empty());
}

/**
 * @tc.desc GetProgressCallbackRespBody Unmarshalling when ReadString fails test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespUnmarshallingReadStringFailReturnFalse, TestSize.Level1)
{
    // Given: a parcel declaring one entry without string data.
    MessageParcel parcel;
    parcel.WriteInt32(ONE_ENTRY);
    GetProgressCallbackRespBody respBody;

    // When: unmarshalling the response body.
    bool result = respBody.Unmarshalling(parcel);

    // Then: the failed ReadString terminates unmarshalling with false.
    EXPECT_FALSE(result);
    EXPECT_TRUE(respBody.progressMap.empty());
}

/**
 * @tc.desc GetProgressCallbackRespBody Unmarshalling when ReadDouble fails test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespUnmarshallingReadDoubleFailReturnFalse, TestSize.Level1)
{
    // Given: a parcel declaring one entry with a string but no double.
    MessageParcel parcel;
    parcel.WriteInt32(ONE_ENTRY);
    parcel.WriteString("requestId");
    GetProgressCallbackRespBody respBody;

    // When: unmarshalling the response body.
    bool result = respBody.Unmarshalling(parcel);

    // Then: the failed ReadDouble terminates unmarshalling with false.
    EXPECT_FALSE(result);
    EXPECT_TRUE(respBody.progressMap.empty());
}

/**
 * @tc.desc GetProgressCallbackRespBody Unmarshalling multiple entries test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespUnmarshallingMultipleEntriesParseMap, TestSize.Level1)
{
    // Given: a parcel containing two progress entries.
    MessageParcel parcel;
    parcel.WriteInt32(TWO_ENTRIES);
    parcel.WriteString("req1");
    parcel.WriteDouble(0.25);
    parcel.WriteString("req2");
    parcel.WriteDouble(0.75);
    GetProgressCallbackRespBody respBody;

    // When: unmarshalling the response body.
    bool result = respBody.Unmarshalling(parcel);

    // Then: both entries are parsed into the progress map.
    EXPECT_TRUE(result);
    EXPECT_EQ(respBody.progressMap.size(), static_cast<size_t>(TWO_ENTRIES));
    EXPECT_DOUBLE_EQ(respBody.progressMap["req1"], 0.25);
    EXPECT_DOUBLE_EQ(respBody.progressMap["req2"], 0.75);
}

/**
 * @tc.desc GetProgressCallbackRespBody Marshalling with empty map test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespMarshallingEmptyMapReturnTrue, TestSize.Level1)
{
    // Given: a response body with an empty progress map.
    GetProgressCallbackRespBody respBody;
    MessageParcel parcel;

    // When: marshalling the response body.
    bool result = respBody.Marshalling(parcel);

    // Then: only the zero size is written.
    EXPECT_TRUE(result);
    EXPECT_EQ(parcel.GetDataSize(), static_cast<size_t>(sizeof(int32_t)));
}

/**
 * @tc.desc GetProgressCallbackRespBody Marshalling and Unmarshalling round trip test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespMarshallingRoundTripPreservesMap, TestSize.Level1)
{
    // Given: a response body with two progress entries.
    GetProgressCallbackRespBody original;
    original.progressMap["req1"] = 0.1;
    original.progressMap["req2"] = 0.9;
    MessageParcel parcel;

    // When: marshalling the body and unmarshalling it again.
    bool marshalResult = original.Marshalling(parcel);
    parcel.RewindRead(0);
    GetProgressCallbackRespBody unmarshalled;
    bool unmarshalResult = unmarshalled.Unmarshalling(parcel);

    // Then: the round trip keeps every entry unchanged.
    EXPECT_TRUE(marshalResult);
    EXPECT_TRUE(unmarshalResult);
    EXPECT_EQ(unmarshalled.progressMap.size(), original.progressMap.size());
    EXPECT_DOUBLE_EQ(unmarshalled.progressMap["req1"], 0.1);
    EXPECT_DOUBLE_EQ(unmarshalled.progressMap["req2"], 0.9);
}

/**
 * @tc.desc GetProgressCallbackRespBody Marshalling when WriteString fails test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespMarshallingWriteStringFailReturnFalse, TestSize.Level1)
{
    // Given: a response body with one entry and a parcel that cannot allocate memory.
    GetProgressCallbackRespBody respBody;
    respBody.progressMap["req1"] = 0.5;
    MessageParcel parcel(new LimitedAllocator(0));

    // When: marshalling the response body.
    bool result = respBody.Marshalling(parcel);

    // Then: the failed WriteString terminates marshalling with false.
    EXPECT_FALSE(result);
}

/**
 * @tc.desc GetProgressCallbackRespBody Marshalling when WriteDouble fails test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespMarshallingWriteDoubleFailReturnFalse, TestSize.Level1)
{
    // Given: a one-entry body whose string fills the parcel to 8188 bytes and an allocator
    // that refuses to grow beyond 8192 bytes, so the following double cannot be written.
    GetProgressCallbackRespBody respBody;
    respBody.progressMap[std::string(8179, 'a')] = 0.5;
    MessageParcel parcel(new LimitedAllocator(8192));

    // When: marshalling the response body.
    bool result = respBody.Marshalling(parcel);

    // Then: the failed WriteDouble terminates marshalling with false.
    EXPECT_FALSE(result);
}

/**
 * @tc.desc GetProgressCallbackRespBody ToString with empty map test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespToStringEmptyMapReturnEmptyArray, TestSize.Level1)
{
    // Given: a response body with an empty progress map.
    GetProgressCallbackRespBody respBody;

    // When: converting the body to a string.
    std::string result = respBody.ToString();

    // Then: an empty progress array is produced.
    EXPECT_EQ(result, "{\"progressMap\": []}");
}

/**
 * @tc.desc GetProgressCallbackRespBody ToString with a single entry test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespToStringSingleEntryHasNoSeparator, TestSize.Level1)
{
    // Given: a response body with exactly one progress entry.
    GetProgressCallbackRespBody respBody;
    respBody.progressMap["req1"] = 0.5;

    // When: converting the body to a string.
    std::string result = respBody.ToString();

    // Then: the single entry has no trailing separator.
    EXPECT_EQ(result, "{\"progressMap\": [{\"req1\":0.500000}]}");
}

/**
 * @tc.desc GetProgressCallbackRespBody ToString with multiple entries test.
 * @tc.Co-authored-by Agent
 */
HWTEST_F(TestGetProgressCallbackVo, RespToStringMultipleEntriesAddSeparator, TestSize.Level1)
{
    // Given: a response body with two progress entries.
    GetProgressCallbackRespBody respBody;
    respBody.progressMap["req1"] = 0.25;
    respBody.progressMap["req2"] = 0.75;

    // When: converting the body to a string.
    std::string result = respBody.ToString();

    // Then: every entry is serialized and separated by a comma.
    EXPECT_EQ(result, "{\"progressMap\": [{\"req1\":0.250000}, {\"req2\":0.750000}]}");
}
}  // namespace Media
}  // namespace OHOS
