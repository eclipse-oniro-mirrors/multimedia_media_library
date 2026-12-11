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

#ifndef OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_OPERATIONS_H
#define OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_OPERATIONS_H

#include <cstdint>
#include <string>

#include "live_photo_4d_clip_formula.h"
#include "live_photo_4d_transcode_service.h"

namespace OHOS {
namespace Media {
#define EXPORT __attribute__ ((visibility ("default")))

/**
 * @brief 子弹时间兜底转码具体操作
 *
 * 职责：
 * 1. 生成 livephoto_4d_transcode_video.mp4 裁剪后视频兜底文件（<=4s），
 *    存储路径通过 MediaEditUtils::GetLivePhoto4dTranscodeDir(photoPath, userId) 获取，
 *    图片兜底复用原有 HEIF 兜底（transcode.jpg），不单独生成；
 * 2. 触发原兼容性兜底（重叠兜底协同）；
 * 3. 查询兜底视频文件大小，用于写 Photos 表 livephoto_4d_transcode_file_size 字段。
 *
 * 依赖方向：frameworks/innerkitsimpl/medialibrary_data_extension（本类）
 *           -> frameworks/innerkitsimpl/media_library_helper（MediaEditUtils）
 *
 * 注意：本类为静态工具类，无实例状态，线程安全由调用方保证。
 */
class EXPORT LivePhoto4dTranscodeOperations {
public:
    /**
     * @brief 生成子弹时间兜底视频文件
     *
     * 生成的文件：
     * - livephoto_4d_transcode_video.mp4   裁剪后视频（<=4s）
     *
     * 图片兜底复用原有 HEIF 兜底（transcode.jpg），本方法不生成图片文件。
     * 不生成 extraData 文件。
     *
     * 存储路径：MediaEditUtils::GetLivePhoto4dTranscodeDir(photoPath, userId)
     *
     * @param photoPath 资产文件路径（用于通过 MediaEditUtils 获取兜底目录）
     * @param userId    用户 id（用于 editdata 路径隔离）
     * @param range     裁剪区间（由 LivePhoto4dClipFormula 计算）
     * @return 0 成功，其余失败
     */
    static int32_t GenerateDuplicateFiles(const std::string &photoPath, int32_t userId,
        const LivePhoto4dClipRange &range);

    /**
     * @brief 按 config 转码组合查询兜底后完整动图大小（单位字节）
     *
     * config 语义：字段表示是否需要转码，true=需要转码 → 取兜底文件：
     * - 仅 supportedLivePhoto4d=true（视频兜底）：原照片文件 + 原 extraData + 兜底视频；
     * - 仅 assetCompatible=true（图片兜底，即原 HEIF 兜底 transcode.jpg）：兜底图片 +
     *   原 extraData + 原视频（与 HEIF 兜底 SetMovingPhotoSize 口径一致）；
     * - assetCompatible=true 且 supportedLivePhoto4d=true（图片+视频同时兜底）：
     *   兜底图片 + 原 extraData + 兜底视频；
     * - 两者均为 false（均不需要转码）：按原文件组合（该场景下调用方不会触发转码，
     *   不会生成兜底记录）。
     * extraData 在图片/视频兜底中均保留原文件（仅原视频完整转码时才需重建 extraData）。
     *
     * @param photoPath 资产文件路径（图片部分）
     * @param userId    用户 id
     * @param config    转码配置（字段=是否需要转码，true=需要 → 取对应兜底文件）
     * @return 兜底后完整动图大小，查询失败对应部分按 0 计
     */
    static int64_t QueryDuplicateFileSize(const std::string &photoPath, int32_t userId,
        const LivePhoto4dTranscodeConfig &config);

    /**
     * @brief 删除子弹时间兜底视频文件（清理任务调用）
     *
     * 仅删除 video 文件；图片文件复用 HEIF 兜底，由原兜底清理逻辑管理。
     *
     * @param photoPath 资产文件路径
     * @param userId    用户 id
     * @return 0 成功，其余失败
     */
    static int32_t DeleteDuplicateFiles(const std::string &photoPath, int32_t userId);

private:
    /**
     * @brief 构造兜底文件存储目录（通过 MediaEditUtils 获取）
     * @param photoPath 资产文件路径
     * @param userId    用户 id
     * @return 目录绝对路径
     */
    static std::string BuildDuplicateDir(const std::string &photoPath, int32_t userId);

    /**
     * @brief 校验目录真实路径是否在 editdata 根目录之内（深度防御，防符号链接绕过）
     * @param dir 待校验目录绝对路径
     * @return true 在根目录内；false 非法
     */
    static bool IsDirWithinEditData(const std::string &dir);
};
} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIALIBRARY_LIVE_PHOTO_4D_TRANSCODE_OPERATIONS_H
