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

#ifndef SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_PREFERENCES_THUMB_RETRY_RECORD_H_
#define SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_PREFERENCES_THUMB_RETRY_RECORD_H_

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace OHOS {
namespace Media {

// 待重试生成的缩略图类型
enum class RetryType : int32_t {
    THUMB = 0,
    LCD,
};

// 一条待重试记录：资产 id、重试类型、入队时间
// 入队时间仅存在于内存：Record 时为入队时刻，重启加载后为加载时刻，
// 用于消费侧打印进程内等待时长（pendingMs），不做跨重启的精确年龄
struct RetryEntry {
    std::string id;
    RetryType type;
    int64_t enqueueMs = 0;
};

// 底层持久化组件：记录需要后台重试生成的资产 id，不依赖缩略图业务。
// 由 ThumbnailService 创建并注入：IThumbnailHelper 失败时 Record，
// BackgroundGenerateManager 后台重试流消费，重试完成后无论成败 Remove。
// 持久化基于 preferences，两个固定 key（retry_thumb / retry_lcd）分别存放
// thumb / lcd 的裸 id CSV（如 "123,456"），枚举即读取这两个 key。
// 崩溃窗口最坏导致多重试一次，生成幂等。
class ThumbRetryRecord {
public:
    // 持久化文件默认路径，值定义在 cpp；测试可显式传路径覆盖
    static std::string DefaultFilePath();
    // filePath 省略时使用默认路径
    explicit ThumbRetryRecord(const std::string &filePath = DefaultFilePath());

    // 生成失败入队；同 id 同类型覆盖去重；超上限丢弃并打错误日志
    void Record(const std::string &id, RetryType type);

    // 重试完成后调用（无论成败）移除记录
    void Remove(const std::string &id, RetryType type);

    // 只读取待重试记录，不删除；limit 为 0 表示不限制；顺序：先 thumb 后 lcd，各自按 id 字典序
    std::vector<RetryEntry> GetRecords(uint32_t limit) const;

    size_t Size() const;

private:
    // 以下两个方法须持 mtx_ 调用
    std::map<std::string, int64_t> &RecordsOf(RetryType type);
    const std::map<std::string, int64_t> &RecordsOf(RetryType type) const;
    // 全量持久化两个 key
    void PersistLocked();

    mutable std::mutex mtx_;
    std::string filePath_;
    // id -> 入队时间（毫秒，仅内存）
    std::map<std::string, int64_t> thumbRecords_;
    std::map<std::string, int64_t> lcdRecords_;
};
} // namespace Media
} // namespace OHOS

#endif  // SERVICES_MEDIA_THUMBNAIL_INFRASTRUCTURE_PREFERENCES_THUMB_RETRY_RECORD_H_
