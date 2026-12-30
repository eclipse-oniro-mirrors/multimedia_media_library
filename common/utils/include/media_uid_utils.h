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

#ifndef COMMON_UTILS_MEDIA_UID_UTILS_H_
#define COMMON_UTILS_MEDIA_UID_UTILS_H_

#include <cstdint>

namespace OHOS::Media {
#define EXPORT __attribute__ ((visibility ("default")))

/**
 * media uid utils which the ability process uid
 */
class MediaUidUtils {
public:
    EXPORT MediaUidUtils() {}
    EXPORT ~MediaUidUtils() {}

    /**
     * @brief Get userId by uid.
     * @param uid The uid returned by IPCSkeleton::GetCallingUid() or IPCSkeleton::GetCallingAppUid().
     * @return The userId which the uid belongs to.
     */
    EXPORT static int32_t GetUserIdByUid(int32_t uid)
    {
        return uid / BASE_USER_RANGE;
    }

    /**
     * @brief Get userId by unsigned uid, such as uid_t returned by getuid().
     * @param uid The unsigned uid.
     * @return The userId which the uid belongs to.
     */
    EXPORT static uint32_t GetUserIdByUid(uint32_t uid)
    {
        return uid / static_cast<uint32_t>(BASE_USER_RANGE);
    }

private:
    static constexpr int32_t BASE_USER_RANGE = 200000;
};
} // namespace OHOS::Media

#endif // COMMON_UTILS_MEDIA_UID_UTILS_H_
