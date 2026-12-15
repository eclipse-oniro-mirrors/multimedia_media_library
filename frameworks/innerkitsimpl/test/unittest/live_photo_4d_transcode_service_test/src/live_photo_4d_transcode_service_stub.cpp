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

#include "live_photo_4d_transcode_service_stub.h"

#include "live_photo_4d_transcode_operations.h"

namespace OHOS {
namespace Media {
namespace LivePhoto4dTestStub {
namespace {
StubState g_stubState;
} // namespace

StubState &GetStubState()
{
    return g_stubState;
}

void ResetStubState()
{
    g_stubState = StubState();
}
} // namespace LivePhoto4dTestStub

// 以下为被测服务依赖的静态工具类测试桩：通过 LivePhoto4dTestStub 状态控制返回值并记录入参。
int32_t LivePhoto4dTranscodeOperations::GenerateDuplicateFiles(const std::string &photoPath, int32_t userId,
    const LivePhoto4dClipRange &range)
{
    auto &state = LivePhoto4dTestStub::GetStubState();
    state.generateCallCount++;
    state.lastRange = range;
    return state.generateRet;
}

int64_t LivePhoto4dTranscodeOperations::QueryDuplicateFileSize(const std::string &photoPath, int32_t userId,
    const LivePhoto4dTranscodeConfig &config)
{
    auto &state = LivePhoto4dTestStub::GetStubState();
    state.lastQueryConfig = config;
    return state.queryFileSizeRet;
}

int32_t LivePhoto4dTranscodeOperations::DeleteDuplicateFiles(const std::string &photoPath, int32_t userId)
{
    auto &state = LivePhoto4dTestStub::GetStubState();
    state.deleteCallCount++;
    return state.deleteFilesRet;
}

int32_t LivePhoto4dTranscodeRecordHelper::UpdateRecord(int32_t fileId,
    const LivePhoto4dTranscodeRecord &record)
{
    auto &state = LivePhoto4dTestStub::GetStubState();
    state.updateRecordCallCount++;
    state.lastRecord = record;
    return state.updateRecordRet;
}

int32_t LivePhoto4dTranscodeRecordHelper::UpdateFileActive(int32_t fileId,
    LivePhoto4dFileActive active)
{
    auto &state = LivePhoto4dTestStub::GetStubState();
    state.updateFileActiveCallCount++;
    state.lastFileActive = active;
    return state.updateFileActiveRet;
}
} // namespace Media
} // namespace OHOS
