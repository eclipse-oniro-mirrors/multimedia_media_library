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

#define MLOG_TAG "Thumbnail"

#include "background_generate_flows.h"
#include "background_generate_flow_common.h"

#include "media_log.h"
#include "thumbnail_const.h"
#include "thumbnail_file_utils.h"
#include "thumbnail_generate_helper.h"
#include "thumbnail_utils.h"

namespace OHOS {
namespace Media {
namespace {
ThumbnailGenerateExecute MakeAstcSilentUpgradeExecutor()
{
    return [](std::shared_ptr<ThumbnailTaskData> &data) {
        CHECK_AND_RETURN_LOG(data != nullptr, "SilentUpgradeAstcBackgroundTask data is null");
        // 6*6 重编码为替换写（旧 4*4 删除，净效应释放空间），空间阈值放宽至剩余 2%；
        // 空间不足时直接跳过：不写失败状态，记录保持待升级（0），下轮空间恢复后自动重试
        if (!ThumbnailFileUtils::CheckRemainSpaceMeetCondition(THUMBNAIL_FREE_SIZE_LIMIT_2)) {
            MEDIA_ERR_LOG("SilentUpgradeAstcBackgroundTask free size is not enough, limit:%{public}d",
                THUMBNAIL_FREE_SIZE_LIMIT_2);
            return;
        }
        ThumbnailGenerateHelper::SilentUpgradeAstcTask(data);
    };
}

void PrepareAstcSilentUpgradeItem(ThumbnailData &item, ThumbRdbOpt &opts)
{
    item.genThumbScene = GenThumbScene::ASTC_SILENT_UPGRADE_BACKGROUND;
    opts.row = item.id;
}

// 空间检查：6*6 重编码净释放空间，阈值放宽至剩余 2%
bool CheckSilentUpgradeSpaceCondition()
{
    if (!ThumbnailFileUtils::CheckRemainSpaceMeetCondition(THUMBNAIL_FREE_SIZE_LIMIT_2)) {
        MEDIA_ERR_LOG("RunAstcSilentUpgradeFlow free size is not enough, limit %{public}d",
            THUMBNAIL_FREE_SIZE_LIMIT_2);
        return false;
    }
    return true;
}

// 查询一批待升级记录（thumb_astc 为待升级状态）；返回 false 表示查询失败或已无可升级记录（终止主循环）
bool QuerySilentUpgradeBatch(ThumbRdbOpt &opts, std::vector<ThumbnailData> &infos, int32_t &err)
{
    if (!ThumbnailUtils::QueryAstcUpgradeInfos(opts, infos, err, THUMBNAIL_QUERY_BATCH)) {
        MEDIA_ERR_LOG("RunAstcSilentUpgradeFlow QueryAstcUpgradeInfos failed %{public}d", err);
        return false;
    }
    if (infos.empty()) {
        MEDIA_INFO_LOG("RunAstcSilentUpgradeFlow no need upgrade Astc");
        return false;
    }
    return true;
}

// 成对提交整批任务并等待完成，返回最后一条已提交记录的索引（开区间）；
// 返回 0 表示未提交任何记录即被中断
size_t SubmitSilentUpgradeBatch(BatchSyncCtx &ctx, std::vector<ThumbnailData> &infos,
    std::atomic<bool> &running)
{
    size_t lastSubmitted = 0;
    for (size_t i = 0; i < infos.size() && running.load(); i += BG_SUBMIT_PAIR_COUNT) {
        PrepareAstcSilentUpgradeItem(infos[i], ctx.opts);
        size_t count = 1;
        if (i + 1 < infos.size()) {
            PrepareAstcSilentUpgradeItem(infos[i + 1], ctx.opts);
            count = BG_SUBMIT_PAIR_COUNT;
        }
        SubmitPairAndAwait(ctx, infos, i, count);
        lastSubmitted = i + count;
    }
    return lastSubmitted;
}
} // namespace

// 后台 astc 6*6 静默升级流：逐批处理 tab_photos_ext 中 thumb_astc 为 1（4*4 已生成）的记录，
// 仅重编码日视图 astc 纹理文件（不发精准通知），结果写回 thumb_astc（成功 2/失败 -1 为终态，
// 空间不足不写状态保持 1 由下一轮重试）。待升级集合随状态写入自然收缩，无需游标。
// 待升级集合随状态写入自然收缩，无需游标。
void RunAstcSilentUpgradeFlow(ThumbRdbOpt &opts, std::atomic<bool> &running,
    std::shared_ptr<std::mutex> waitMtx, std::shared_ptr<std::condition_variable> waitCv)
{
    if (opts.store == nullptr) {
        MEDIA_ERR_LOG("rdbStore is not init");
        return;
    }
    if (!CheckSilentUpgradeSpaceCondition()) {
        return;
    }
    ThumbnailGenerateExecute executor = MakeAstcSilentUpgradeExecutor();
    BatchSyncCtx ctx{running, waitMtx, waitCv, executor, opts};
    int32_t loopCount = 0;
    while (running.load()) {
        std::vector<ThumbnailData> infos;
        int32_t err = 0;
        if (!QuerySilentUpgradeBatch(opts, infos, err)) {
            return;
        }
        loopCount++;
        if (loopCount > static_cast<int32_t>(THUMBNAIL_GENERATE_MAX_COUNT / THUMBNAIL_QUERY_BATCH)) {
            MEDIA_INFO_LOG("RunAstcSilentUpgradeFlow loop count exceeded limit, stop upgrading");
            return;
        }
        MEDIA_INFO_LOG("RunAstcSilentUpgradeFlow batch size: %{public}d", static_cast<int>(infos.size()));
        size_t lastSubmitted = SubmitSilentUpgradeBatch(ctx, infos, running);
        if (lastSubmitted == 0) {
            return;
        }
        // 批间复查空间：批中途耗尽时结束本轮，避免同一批待升级记录被反复提交空转
        if (!CheckSilentUpgradeSpaceCondition()) {
            return;
        }
    }
}
} // namespace Media
} // namespace OHOS
