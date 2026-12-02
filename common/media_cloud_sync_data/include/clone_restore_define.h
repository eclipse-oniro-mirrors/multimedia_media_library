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
 
#ifndef OHOS_MEDIA_CLONE_RESTORE_DEFINE_H
#define OHOS_MEDIA_CLONE_RESTORE_DEFINE_H
 
#include <string>
 
namespace OHOS {
namespace Media {
 
/**
 * @brief Clone/Restore 场景中新旧机相册重复信息结构体
 * 用于在新旧机相册迁移时记录新旧相册的映射关系和数量差异
 */
struct AlbumDuplicateInfo {
    int32_t oldAlbumId;           // 旧机相册 ID
    int32_t newAlbumId;           // 新机相册 ID
    int32_t albumType {0};        // 相册类型（用于人像/合影等被重建的相册重新解析 newAlbumId）
    int32_t albumSubtype {0};     // 相册子类型
    std::string albumName;        // 相册名称
    std::string groupTag;         // 人像相册标签
    std::string tagId;            // 人像唯一标识
    bool isSame;                  // 是否为同一类型相册（新旧机都有该类型相册）
    int32_t delta;                // 新旧相册数量的差值
    int32_t oldAlbumCount;        // 旧相册数量
    int32_t newAlbumCount;        // 新相册数量
    int32_t oldCloudCount {0};    // 旧机纯云图资产数（position=2，不满足云图恢复条件时需扣减）
    int32_t newCloudCount {0};    // 新机纯云图资产数（position=2，不满足云图恢复条件时需扣减）
    bool oldIsCoverSatisfied;     // 旧机的封面是否用户手工设置 (is_cover_satisfied >= 2)
    int32_t oldIsCoverSatisfiedVal {0}; //旧机 is_cover_satisfied 原始值 （封面刷新时同步继承到新机）
    bool newIsCoverSatisfied;     // 新机的封面是否用户手工设置
    int32_t oldCoverId {0};       // 旧机封面资产 fileId
    int32_t newCoverId {0};       // 新机封面资产 fileId
};
 
} // namespace Media
} // namespace OHOS
 
#endif // OHOS_MEDIA_CLONE_RESTORE_DEFINE_H