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

#define MLOG_TAG "ThumbRetryRecord"

#include "thumb_retry_record.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <sstream>
#include <utility>

#include "media_log.h"
#include "preferences.h"
#include "preferences_errno.h"
#include "preferences_helper.h"

namespace OHOS {
namespace Media {
namespace {
// 两类待重试记录的总量上限，超限后新记录丢弃
constexpr size_t MAX_RETRY_RECORD_SIZE = 5000;
// 两个固定 key 分别存放 thumb / lcd 的待重试 id 列表，value 为裸 id 的 CSV（如 "123,456"）
constexpr const char *KEY_RETRY_THUMB = "retry_thumb";
constexpr const char *KEY_RETRY_LCD = "retry_lcd";

int64_t NowMilliSeconds()
{
    auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

bool IsValidId(const std::string &token)
{
    return !token.empty() && std::all_of(token.begin(), token.end(),
        [](unsigned char c) { return std::isdigit(c) != 0; });
}

// 解析裸 id CSV；非法条目（空段/非数字）跳过；入队时间由调用方统一填充
void DeserializeIds(const std::string &csv, std::map<std::string, int64_t> &records, int64_t enqueueMs)
{
    std::stringstream ss(csv);
    std::string token;
    while (std::getline(ss, token, ',')) {
        if (IsValidId(token)) {
            records[token] = enqueueMs;
        }
    }
}

std::string SerializeIds(const std::map<std::string, int64_t> &records)
{
    std::string csv;
    for (auto it = records.begin(); it != records.end(); ++it) {
        if (it != records.begin()) {
            csv += ",";
        }
        csv += it->first;
    }
    return csv;
}
} // namespace

std::string ThumbRetryRecord::DefaultFilePath()
{
    return "/data/storage/el2/base/preferences/thumb_retry_record.xml";
}

std::map<std::string, int64_t> &ThumbRetryRecord::RecordsOf(RetryType type)
{
    return type == RetryType::THUMB ? thumbRecords_ : lcdRecords_;
}

const std::map<std::string, int64_t> &ThumbRetryRecord::RecordsOf(RetryType type) const
{
    return type == RetryType::THUMB ? thumbRecords_ : lcdRecords_;
}

ThumbRetryRecord::ThumbRetryRecord(const std::string &filePath) : filePath_(filePath)
{
    int32_t errCode = 0;
    auto preferences = OHOS::NativePreferences::PreferencesHelper::GetPreferences(filePath_, errCode);
    if (preferences == nullptr || errCode != 0) {
        MEDIA_ERR_LOG("Load preferences failed, errCode: %{public}d", errCode);
        return;
    }
    // 入队时间不持久化，加载时刻作为恢复记录的入队时间
    int64_t now = NowMilliSeconds();
    DeserializeIds(preferences->GetString(KEY_RETRY_THUMB, ""), thumbRecords_, now);
    DeserializeIds(preferences->GetString(KEY_RETRY_LCD, ""), lcdRecords_, now);
    MEDIA_INFO_LOG("Load retry records, thumb: %{public}zu, lcd: %{public}zu",
        thumbRecords_.size(), lcdRecords_.size());
}

void ThumbRetryRecord::Record(const std::string &id, RetryType type)
{
    CHECK_AND_RETURN_LOG(IsValidId(id), "Record id is invalid: %{public}s", id.c_str());
    std::lock_guard<std::mutex> lock(mtx_);
    auto &records = RecordsOf(type);
    if (thumbRecords_.size() + lcdRecords_.size() >= MAX_RETRY_RECORD_SIZE && records.find(id) == records.end()) {
        MEDIA_ERR_LOG("Retry record is full, size: %{public}zu, drop id: %{public}s",
            thumbRecords_.size() + lcdRecords_.size(), id.c_str());
        return;
    }
    records[id] = NowMilliSeconds();
    PersistLocked();
}

void ThumbRetryRecord::Remove(const std::string &id, RetryType type)
{
    std::lock_guard<std::mutex> lock(mtx_);
    if (RecordsOf(type).erase(id) == 0) {
        return;
    }
    PersistLocked();
}

std::vector<RetryEntry> ThumbRetryRecord::GetRecords(uint32_t limit) const
{
    std::vector<RetryEntry> out;
    std::lock_guard<std::mutex> lock(mtx_);
    auto collect = [&out, limit](const std::map<std::string, int64_t> &records, RetryType type) {
        for (const auto &item : records) {
            if (limit > 0 && out.size() >= limit) {
                return;
            }
            RetryEntry entry;
            entry.id = item.first;
            entry.type = type;
            entry.enqueueMs = item.second;
            out.push_back(std::move(entry));
        }
    };
    collect(thumbRecords_, RetryType::THUMB);
    collect(lcdRecords_, RetryType::LCD);
    return out;
}

size_t ThumbRetryRecord::Size() const
{
    std::lock_guard<std::mutex> lock(mtx_);
    return thumbRecords_.size() + lcdRecords_.size();
}

void ThumbRetryRecord::PersistLocked()
{
    int32_t errCode = 0;
    auto preferences = OHOS::NativePreferences::PreferencesHelper::GetPreferences(filePath_, errCode);
    if (preferences == nullptr || errCode != 0) {
        MEDIA_ERR_LOG("Get preferences failed, errCode: %{public}d", errCode);
        return;
    }
    int32_t ret = preferences->PutString(KEY_RETRY_THUMB, SerializeIds(thumbRecords_));
    CHECK_AND_RETURN_LOG(ret == NativePreferences::E_OK, "Put thumb retry ids failed, ret: %{public}d", ret);
    ret = preferences->PutString(KEY_RETRY_LCD, SerializeIds(lcdRecords_));
    CHECK_AND_RETURN_LOG(ret == NativePreferences::E_OK, "Put lcd retry ids failed, ret: %{public}d", ret);
    ret = preferences->FlushSync();
    CHECK_AND_RETURN_LOG(ret == NativePreferences::E_OK, "FlushSync failed, ret: %{public}d", ret);
}
} // namespace Media
} // namespace OHOS
