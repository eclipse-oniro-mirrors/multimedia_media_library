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

#ifndef OHOS_MEDIA_LIVE_PHOTO_4D_TRANSCODE_SERVICE_STUB_H
#define OHOS_MEDIA_LIVE_PHOTO_4D_TRANSCODE_SERVICE_STUB_H

#include <cstdint>

#include "live_photo_4d_clip_formula.h"
#include "live_photo_4d_transcode_record.h"
#include "live_photo_4d_transcode_service.h"
#include "medialibrary_errno.h"

namespace OHOS {
namespace Media {
namespace LivePhoto4dTestStub {
/**
 * @brief 被测服务依赖的 LivePhoto4dTranscodeOperations / LivePhoto4dTranscodeRecordHelper
 *        测试桩状态。测试通过该结构控制依赖返回值并记录调用参数，从而覆盖成功/失败分支。
 */
struct StubState {
    int32_t generateRet = E_OK;
    int32_t updateRecordRet = E_OK;
    int32_t deleteFilesRet = E_OK;
    int32_t updateFileActiveRet = E_OK;
    int64_t queryFileSizeRet = 0;

    int32_t generateCallCount = 0;
    int32_t deleteCallCount = 0;
    int32_t updateRecordCallCount = 0;
    int32_t updateFileActiveCallCount = 0;

    LivePhoto4dClipRange lastRange {};
    LivePhoto4dTranscodeConfig lastQueryConfig {};
    LivePhoto4dTranscodeRecord lastRecord {};
    LivePhoto4dFileActive lastFileActive = LivePhoto4dFileActive::INVALID;
};

StubState &GetStubState();
void ResetStubState();
} // namespace LivePhoto4dTestStub
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIA_LIVE_PHOTO_4D_TRANSCODE_SERVICE_STUB_H
