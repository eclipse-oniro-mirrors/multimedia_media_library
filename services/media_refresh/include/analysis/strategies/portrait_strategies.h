/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
#ifndef OHOS_MEDIALIBRARY_PORTRAIT_STRATEGIES_H
#define OHOS_MEDIALIBRARY_PORTRAIT_STRATEGIES_H

#include <memory>
#include <string>

#include "analysis_album_impact_analyzer.h"
#include "analysis_strategy_registry.h"
#include "count_strategy.h"
#include "cover_strategy.h"
#include "cover_picker_strategy.h"
#include "effective_strategy.h"

namespace OHOS {
namespace Media {
namespace AccurateRefresh {

// 人像相册默认有效策略（直接复用默认）
using PortraitAlbumEffectiveStrategy = AlbumEffectiveStrategyBase;

// 人像计数策略（默认）
using PortraitCountStrategy = CountStrategyBase;

// 人像封面策略
class PortraitCoverStrategy : public CoverStrategyBase {
private:
    bool ShouldRefreshCover(const UpdateAlbumData &oldAlbum, const AnalysisAlbumRefreshInfo &info) override;
};

// 专用封面挑选器
class PortraitCoverPickerStrategy : public CoverPickerStrategyBase {
public:
    bool PickCover(const UpdateAlbumData &baseInfo, AnalysisAlbumRefreshInfo &info) override;
};

// 人宠合影封面挑选器：人脸候选优先，宠物脸候选次之、可见资产兜底
class HumanPetGroupPhotoCoverPickerStrategy : public CoverPickerStrategyBase {
public:
  bool PickCover(const UpdateAlbumData &baseInfo, AnalysisAlbumRefreshInfo &info) override;
};

// 宠物封面挑选器：宠物脸候选按标签命中/未排除/评分/单宠排序；人宠合影复用
class PetCoverPickerStrategy : public CoverPickerStrategyBase {
public:
  bool PickCover(const UpdateAlbumData &baseInfo, AnalysisAlbumRefreshInfo &info) override;
};

} // namespace AccurateRefresh
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIALIBRARY_PORTRAIT_STRATEGIES_H
