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

#ifndef LIVE_PHOTO_4D_BUNDLE_INFO_CACHE_H
#define LIVE_PHOTO_4D_BUNDLE_INFO_CACHE_H

#include <cstdint>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace OHOS {
namespace Media {

#define EXPORT __attribute__ ((visibility ("default")))

/**
 * @brief 子弹时间 4D 应用版本校验结果缓存（与 HeifBundleInfoCache 一致）
 *
 * 缓存 key=bundleName，value=应用安装版本是否不低于 4D 名单配置版本。
 * 配置更新（ReadCheckList）时统一清空，避免配置版本变化后命中旧结果。
 */
class LivePhoto4dBundleInfoCache {
public:
    LivePhoto4dBundleInfoCache() = delete;
    ~LivePhoto4dBundleInfoCache() = delete;
    EXPORT static void ClearBundleInfoInCache();
    EXPORT static bool GetBundleCacheInfo(const std::string &bundleName, bool &isVersionAtLeast);
    EXPORT static void InsertBundleCacheInfo(const std::string &bundleName, bool isVersionAtLeast);
private:
    static inline std::mutex cacheMutex_;
    static inline std::list<std::pair<std::string, bool>> bundleInfoList_;
    static inline std::unordered_map<std::string, std::list<std::pair<std::string, bool>>::iterator> bundleInfoMap_;
};

} // namespace Media
} // namespace OHOS

#endif // LIVE_PHOTO_4D_BUNDLE_INFO_CACHE_H
