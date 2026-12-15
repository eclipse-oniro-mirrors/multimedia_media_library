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

#include "live_photo_4d_transcode_codec_test.h"

namespace OHOS {
namespace Media {

// 测试注入点：ClipAndTranscode 通过 TransCoderFactory::CreateTransCoder() 获取转码器。
// 测试通过覆盖该工厂方法，把 FakeTransCoder 注入被测代码，从而隔离真实转码器。
// 说明：该符号在设备构建中由 player_framework 提供；测试可执行文件内的强定义优先于
//      动态库中的同名符号（symbol interposition），因此无需依赖第三方 mock 框架。
std::shared_ptr<TransCoder> g_fakeTransCoder = nullptr;

std::shared_ptr<TransCoder> TransCoderFactory::CreateTransCoder()
{
    return g_fakeTransCoder;
}

} // namespace Media
} // namespace OHOS
