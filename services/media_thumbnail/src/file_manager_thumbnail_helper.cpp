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

#define MLOG_TAG "FileManagerThumbnailHelper"

#include "file_manager_thumbnail_helper.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>

#include "dfx_utils.h"
#include "media_log.h"
#include "media_func_timer.h"
#include "media_path_utils.h"
#include "ithumbnail_helper.h"
#include "thumbnail_const.h"
#include "thumbnail_power_notification_helper.h"
#include "thumbnail_utils.h"
#include "thumbnail_generation_post_process.h"
#include "thumbnail_generate_worker_manager.h"
#include "thumbnail_source_loading.h"
#include "media_column.h"
#include "photo_album_column.h"
#include "result_set_utils.h"
#include "display_manager.h"
#include "parameters.h"

#ifdef HAS_THERMAL_MANAGER_PART
#include "thermal_mgr_client.h"
#endif

#ifdef HAS_BATTERY_MANAGER_PART
#include "battery_srv_client.h"
#endif

#ifdef HAS_POWER_MANAGER_PART
#include "power_mgr_client.h"
#endif

using namespace OHOS::NativeRdb;

namespace OHOS {
namespace Media {

// FileManager任务完成通知机制
// 使用计数器追踪FileManager任务，不依赖队列是否完全空
static std::condition_variable g_taskCompleteCv;
static std::mutex g_taskCompleteMutex;
static std::atomic<int32_t> g_activeTaskCount{0};
static std::atomic<bool> g_isRestoring{false};
static std::atomic<bool> g_cancelRestore{false};

// 功耗提示卡片会话状态（仅统计实时生成任务；温/电或充电优化转存的任务不计数）
static std::atomic<int32_t> g_arrivedTaskCount{0};
static std::atomic<int32_t> g_finishedTaskCount{0};
// 本会话是否已触发过卡片发布（首次超过阈值时发布一次，成败均不重试）
static std::atomic<bool> g_powerCardTriggered{false};
// "充电时优化"模式：开启后新到任务转存专用SP，息屏充电条件满足后恢复
static std::atomic<bool> g_chargingOptimizeMode{false};
static std::atomic<bool> g_chargingModeLoaded{false};
static std::atomic<bool> g_isChargingRestoring{false};
static std::atomic<bool> g_cancelChargingRestore{false};

// 温度和电量检查实现
// LCOV_EXCL_START
bool FileManagerThumbnailHelper::CheckTemperatureBatteryConditionForRealtime()
{
#ifdef HAS_THERMAL_MANAGER_PART
    auto &thermalMgrClient = PowerMgr::ThermalMgrClient::GetInstance();
    int32_t temperatureLevel = static_cast<int32_t>(thermalMgrClient.GetThermalLevel());
    if (temperatureLevel > PROPER_DEVICE_TEMPERATURE_LEVEL_43) {
        MEDIA_INFO_LOG("Temperature level %{public}d exceeds 43, stop thumbnail generation", temperatureLevel);
        return false;
    }
#endif

#ifdef HAS_BATTERY_MANAGER_PART
    auto &batteryClient = PowerMgr::BatterySrvClient::GetInstance();
    int32_t batteryCapacity = batteryClient.GetCapacity();
    if (batteryCapacity <= PROPER_DEVICE_BATTERY_CAPACITY_THUMBNAIL) {
        MEDIA_INFO_LOG("Battery capacity %{public}d below 20, stop thumbnail generation", batteryCapacity);
        return false;
    }
#endif

    return true;
}

bool FileManagerThumbnailHelper::CheckTemperatureBatteryRestoreCondition()
{
#ifdef HAS_THERMAL_MANAGER_PART
    auto &thermalMgrClient = PowerMgr::ThermalMgrClient::GetInstance();
    int32_t temperatureLevel = static_cast<int32_t>(thermalMgrClient.GetThermalLevel());
    if (temperatureLevel > PROPER_DEVICE_TEMPERATURE_LEVEL_37) {
        MEDIA_INFO_LOG("Temperature level %{public}d exceeds 37, not ready to restore", temperatureLevel);
        return false;
    }
#endif

#ifdef HAS_BATTERY_MANAGER_PART
    auto &batteryClient = PowerMgr::BatterySrvClient::GetInstance();
    int32_t batteryCapacity = batteryClient.GetCapacity();
    if (batteryCapacity <= PROPER_DEVICE_BATTERY_CAPACITY_RESTORE) {
        MEDIA_INFO_LOG("Battery capacity %{public}d%% not above 30%%, not ready to restore", batteryCapacity);
        return false;
    }
#endif

    return true;
}

// "充电时优化"任务SP与模式标志操作

static std::shared_ptr<NativePreferences::Preferences> GetChargingTaskPrefs()
{
    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(
        FileManagerThumbnailHelper::FILE_MANAGER_THUMB_CHARGING_TASK_SP, errCode);
    CHECK_AND_RETURN_RET_LOG(prefs != nullptr, nullptr,
        "Failed to get charging preferences, errCode: %{public}d", errCode);
    return prefs;
}

static void SetChargingOptimizeModeEnabled(bool enabled)
{
    g_chargingOptimizeMode.store(enabled);
    auto prefs = GetChargingTaskPrefs();
    CHECK_AND_RETURN_LOG(prefs != nullptr, "Failed to persist charging optimize mode");
    if (enabled) {
        prefs->PutBool(FileManagerThumbnailHelper::CHARGING_OPTIMIZE_MODE_KEY, true);
    } else {
        // 关闭时删除标志键，避免重启后误判模式开启，也避免周期事件反复写SP
        prefs->Delete(FileManagerThumbnailHelper::CHARGING_OPTIMIZE_MODE_KEY);
    }
    prefs->Flush();
    MEDIA_INFO_LOG("Charging optimize mode set to %{public}d", enabled);
}

bool FileManagerThumbnailHelper::IsChargingOptimizeModeOn()
{
    if (!g_chargingModeLoaded.exchange(true)) {
        auto prefs = GetChargingTaskPrefs();
        if (prefs != nullptr) {
            g_chargingOptimizeMode.store(prefs->GetBool(CHARGING_OPTIMIZE_MODE_KEY, false));
        }
    }
    return g_chargingOptimizeMode.load();
}

static void SaveChargingTaskToSP(const std::string &fileId)
{
    auto prefs = GetChargingTaskPrefs();
    CHECK_AND_RETURN_LOG(prefs != nullptr, "Charging preferences is null");
    prefs->PutString(fileId, fileId);
    prefs->Flush();
    MEDIA_DEBUG_LOG("Saved thumbnail task to charging SP, fileId: %{public}s", fileId.c_str());
}

static void RemoveChargingTaskFromSP(const std::string &fileId)
{
    auto prefs = GetChargingTaskPrefs();
    CHECK_AND_RETURN_LOG(prefs != nullptr, "Charging preferences is null");
    prefs->Delete(fileId);
    prefs->Flush();
}

void FileManagerThumbnailHelper::HandleChargingOptimizeClicked()
{
    MEDIA_INFO_LOG("User chose charging optimize, pause realtime thumbnail generation");
    SetChargingOptimizeModeEnabled(true);
    StopPowerCardAndResetSession();
}

void FileManagerThumbnailHelper::StopPowerCardAndResetSession()
{
    g_arrivedTaskCount.store(0);
    g_finishedTaskCount.store(0);
    g_powerCardTriggered.store(false);
    ThumbnailPowerNotificationHelper::GetInstance().Cancel();
}

// "充电时优化"恢复条件：息屏 + 充电 + 温控<43度 + 电量>20%
static bool CheckChargingOptimizeRestoreCondition()
{
#ifdef HAS_POWER_MANAGER_PART
    if (PowerMgr::PowerMgrClient::GetInstance().IsScreenOn()) {
        MEDIA_INFO_LOG("Screen is on, not ready to restore charging optimized tasks");
        return false;
    }
#endif

#ifdef HAS_BATTERY_MANAGER_PART
    auto &batteryClient = PowerMgr::BatterySrvClient::GetInstance();
    auto chargeState = batteryClient.GetChargingStatus();
    bool isCharging = (chargeState == PowerMgr::BatteryChargeState::CHARGE_STATE_ENABLE) ||
        (chargeState == PowerMgr::BatteryChargeState::CHARGE_STATE_FULL);
    if (!isCharging) {
        MEDIA_INFO_LOG("Not charging, not ready to restore charging optimized tasks");
        return false;
    }
#endif

    return FileManagerThumbnailHelper::CheckTemperatureBatteryConditionForRealtime();
}

static FileManagerThumbnailHelper::RestoreResult RestoreChargingSingleThumbnailTask(
    std::shared_ptr<NativePreferences::Preferences> prefs,
    const std::string &fileId,
    std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    RemoveChargingTaskFromSP(fileId);

    ThumbRdbOpt opts = {
        .store = rdbStorePtr,
        .table = PhotoColumn::PHOTOS_TABLE,
        .row = fileId
    };
    int err = 0;
    ThumbnailData data;
    ThumbnailUtils::QueryThumbnailDataFromFileId(opts, fileId, data, err);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, FileManagerThumbnailHelper::RestoreResult::FILE_DELETED,
        "QueryThumbnailDataFromFileId failed, fileId: %{public}s", fileId.c_str());

    // 恢复执行绑中小核（CPU 0-3），降低息屏充电恢复期间的功耗
    FileManagerThumbnailHelper::AddFileManagerThumbnailTask(opts, data, rdbStorePtr);
    MEDIA_DEBUG_LOG("Restored charging optimized thumbnail task, fileId: %{public}s", fileId.c_str());
    return FileManagerThumbnailHelper::RestoreResult::SUCCESS;
}

static bool HasChargingTasks(
    const std::map<std::string, NativePreferences::PreferencesValue> &prefsMap)
{
    for (const auto &entry : prefsMap) {
        if (entry.first != FileManagerThumbnailHelper::CHARGING_OPTIMIZE_MODE_KEY) {
            return true;
        }
    }
    return false;
}

// 无任务时无条件清除模式标志（幂等：键已删除且模式已关时不再写SP）
static void ClearChargingOptimizeModeIfNoTask(
    const std::map<std::string, NativePreferences::PreferencesValue> &prefsMap)
{
    if (g_chargingOptimizeMode.load() ||
        prefsMap.count(FileManagerThumbnailHelper::CHARGING_OPTIMIZE_MODE_KEY) != 0) {
        SetChargingOptimizeModeEnabled(false);
    }
}

// 循环恢复充电优化任务，条件不符或收到取消信号时终止
static int32_t ProcessChargingRestoreTasks(
    std::shared_ptr<NativePreferences::Preferences> prefs,
    const std::map<std::string, NativePreferences::PreferencesValue> &prefsMap,
    std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    constexpr int32_t BATCH_SIZE = 200;
    constexpr int32_t MAX_WAIT_MS = 3000;
    int32_t restoreCount = 0;
    for (const auto &entry : prefsMap) {
        if (g_cancelChargingRestore.load()) {
            MEDIA_INFO_LOG("Charging restore canceled, restored %{public}d tasks", restoreCount);
            break;
        }
        if (entry.first == FileManagerThumbnailHelper::CHARGING_OPTIMIZE_MODE_KEY) {
            continue;
        }
        if (!CheckChargingOptimizeRestoreCondition()) {
            MEDIA_INFO_LOG("Charging restore conditions no longer met, restored %{public}d tasks", restoreCount);
            break;
        }
        if (RestoreChargingSingleThumbnailTask(prefs, entry.first, rdbStorePtr) ==
            FileManagerThumbnailHelper::RestoreResult::SUCCESS) {
            restoreCount++;
            if (restoreCount % BATCH_SIZE == 0) {
                MEDIA_INFO_LOG("Charging restore added batch %{public}d tasks, waiting for completion",
                    BATCH_SIZE);
                FileManagerThumbnailHelper::WaitUntilAllTasksComplete(MAX_WAIT_MS);
            }
        }
    }
    return restoreCount;
}

// 恢复线程收尾：剩余任务为空时关闭充电优化模式，并复位恢复状态标志
static void FinishChargingRestore()
{
    auto latestPrefs = GetChargingTaskPrefs();
    if (latestPrefs != nullptr && !HasChargingTasks(latestPrefs->GetAll())) {
        SetChargingOptimizeModeEnabled(false);
    }
    g_isChargingRestoring.store(false);
    g_cancelChargingRestore.store(false);
}

void FileManagerThumbnailHelper::StartAsyncRestoreChargingTasks(
    std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    if (!CheckChargingOptimizeRestoreCondition()) {
        if (g_isChargingRestoring.load()) {
            MEDIA_INFO_LOG("Charging restore in progress but conditions no longer met, signaling cancel");
            g_cancelChargingRestore.store(true);
        }
        return;
    }

    if (g_isChargingRestoring.load()) {
        MEDIA_DEBUG_LOG("Charging restore already in progress, skip this request");
        return;
    }

    auto prefs = GetChargingTaskPrefs();
    CHECK_AND_RETURN_LOG(prefs != nullptr, "Failed to get charging preferences");

    auto prefsMap = prefs->GetAll();
    if (!HasChargingTasks(prefsMap)) {
        ClearChargingOptimizeModeIfNoTask(prefsMap);
        return;
    }

    g_isChargingRestoring.store(true);
    g_cancelChargingRestore.store(false);

    std::thread restoreThread([prefs, prefsMap, rdbStorePtr]() {
        int32_t restoreCount = ProcessChargingRestoreTasks(prefs, prefsMap, rdbStorePtr);
        FinishChargingRestore();
        MEDIA_INFO_LOG("Charging restore finished, restored %{public}d thumbnail tasks", restoreCount);
    });
    restoreThread.detach();
}

// SP存储操作实现

void FileManagerThumbnailHelper::SaveThumbnailTaskToSP(const std::string &fileId)
{
    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(FILE_MANAGER_THUMB_TASK_SP, false), errCode);
    if (prefs == nullptr) {
        MEDIA_ERR_LOG("Failed to get preferences for thumbnail task, errCode: %{public}d", errCode);
        return;
    }

    prefs->PutString(fileId, fileId);
    prefs->Flush();
    MEDIA_DEBUG_LOG("Saved thumbnail task to SP, fileId: %{public}s", fileId.c_str());
}

void FileManagerThumbnailHelper::RemoveThumbnailTaskFromSP(const std::string &fileId)
{
    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(FILE_MANAGER_THUMB_TASK_SP, false), errCode);
    if (prefs == nullptr) {
        MEDIA_ERR_LOG("Failed to get preferences for thumbnail task, errCode: %{public}d", errCode);
        return;
    }

    prefs->Delete(fileId);
    prefs->Flush();
    MEDIA_DEBUG_LOG("Removed thumbnail task from SP, fileId: %{public}s", fileId.c_str());
}

// 任务执行实现

int32_t FileManagerThumbnailHelper::CreateThumbnailForFileManager(const ThumbnailInfo &fileInfo,
    std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    MEDIA_INFO_LOG("CreateThumbnailForFileManager called, fileId: %{public}d", fileInfo.fileId);

    CHECK_AND_RETURN_RET_LOG(rdbStorePtr != nullptr, E_HAS_DB_ERROR,
        "rdbStorePtr is nullptr, fileId: %{public}d", fileInfo.fileId);

    if (IsChargingOptimizeModeOn()) {
        MEDIA_INFO_LOG("Charging optimize mode on, save task to charging SP, fileId: %{public}d", fileInfo.fileId);
        SaveChargingTaskToSP(std::to_string(fileInfo.fileId));
        return E_OK;
    }

    if (!CheckTemperatureBatteryConditionForRealtime()) {
        MEDIA_INFO_LOG("Temperature or battery condition not met, save task to SP, fileId: %{public}d",
            fileInfo.fileId);
        SaveThumbnailTaskToSP(std::to_string(fileInfo.fileId));
        return E_OK;
    }

    // 实时生成任务计数，首次超过阈值时发布一次功耗提示卡片（成败均不重试）
    int32_t arrived = g_arrivedTaskCount.fetch_add(1) + 1;
    if (arrived > DEFAULT_THUMB_POWER_CARD_THRESHOLD && !g_powerCardTriggered.exchange(true)) {
        MEDIA_INFO_LOG("Arrived tasks %{public}d exceed the threshold, publish power notification", arrived);
        ThumbnailPowerNotificationHelper::GetInstance().Publish();
    }

    g_activeTaskCount.fetch_add(1);

    std::string uri = PhotoColumn::PHOTO_URI_PREFIX + std::to_string(fileInfo.fileId);
    ThumbRdbOpt opts = {
        .store = rdbStorePtr,
        .path = fileInfo.path,
        .table = PhotoColumn::PHOTOS_TABLE,
        .row = std::to_string(fileInfo.fileId),
        .dateTaken = std::to_string(fileInfo.dateTaken),
        .dateModified = std::to_string(fileInfo.dateModified),
        .fileUri = uri
    };

    ThumbnailData thumbData;
    ThumbnailUtils::GetThumbnailInfo(opts, thumbData);
    thumbData.needResizeLcd = false;
    thumbData.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    thumbData.genThumbScene = GenThumbScene::FILE_MANAGER_THUMB;

    IThumbnailHelper::AddThumbnailGenerateTask(
        FileManagerThumbnailTaskExecutor,
        opts, thumbData, ThumbnailTaskType::FOREGROUND, ThumbnailTaskPriority::MID);

    MEDIA_INFO_LOG("Successfully added thumbnail task to thumbnail worker, fileId: %{public}d",
        fileInfo.fileId);
    return E_OK;
}

void FileManagerThumbnailHelper::FileManagerThumbnailTaskExecutor(std::shared_ptr<ThumbnailTaskData> &data)
{
    if (data == nullptr) {
        MEDIA_ERR_LOG("Thumbnail task data is nullptr");
        return;
    }

    bool isRealtimeScene = data->thumbnailData_.genThumbScene == GenThumbScene::FILE_MANAGER_THUMB;

    if (data->opts_.store == nullptr) {
        MEDIA_ERR_LOG("rdbStore is nullptr, fileId: %{public}s", data->opts_.row.c_str());
        NotifyTaskComplete(isRealtimeScene);
        return;
    }

    MEDIA_DEBUG_LOG("Start executing FileManager thumbnail generate task, fileId: %{public}s",
        data->opts_.row.c_str());

    // 充电优化模式下，仍在队列中的实时任务不再生成，转存专用SP等待息屏充电恢复
    if (isRealtimeScene && g_chargingOptimizeMode.load()) {
        MEDIA_INFO_LOG("Charging optimize mode on, park queued task, fileId: %{public}s", data->opts_.row.c_str());
        SaveChargingTaskToSP(data->opts_.row);
        NotifyTaskComplete(isRealtimeScene);
        return;
    }

    if (!CheckTemperatureBatteryConditionForRealtime()) {
        MEDIA_INFO_LOG("Temperature or battery condition not met, skip execution, fileId: %{public}s",
            data->opts_.row.c_str());
        // 充电优化模式下的恢复任务回落到充电SP；其余任务沿用温/电自动暂停SP
        if (g_chargingOptimizeMode.load()) {
            SaveChargingTaskToSP(data->opts_.row);
        } else {
            SaveThumbnailTaskToSP(data->opts_.row);
        }
        NotifyTaskComplete(isRealtimeScene);
        return;
    }

    data->thumbnailData_.needResizeLcd = false;
    data->thumbnailData_.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;

    ThumbnailUtils::RecordStartGenerateStats(
        data->thumbnailData_.stats, GenerateScene::LOCAL, LoadSourceType::LOCAL_PHOTO);

    IThumbnailHelper::DoCreateThumbnail(data->opts_, data->thumbnailData_);
    {
        MediaFuncTimer timer("PostProcess id:%s", data->thumbnailData_.id.c_str());
        int32_t ret = ThumbnailGenerationPostProcess::PostProcess(data->thumbnailData_, data->opts_);
        if (ret != E_OK) {
            MEDIA_ERR_LOG("Failed to create thumbnail for fileId: %{public}s, ret: %{public}d",
                data->opts_.row.c_str(), ret);
        } else {
            MEDIA_DEBUG_LOG("Successfully created thumbnail for fileId: %{public}s", data->opts_.row.c_str());
        }
    }

    ThumbnailUtils::RecordCostTimeAndReport(data->thumbnailData_.stats);

    // 任务完成后，减少计数器，到0时通知等待的恢复线程
    NotifyTaskComplete(isRealtimeScene);
}

// 任务恢复辅助函数实现

void FileManagerThumbnailHelper::StartAsyncRestoreTasks(std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    bool conditionsMet = CheckTemperatureBatteryRestoreCondition();
    if (!conditionsMet) {
        if (g_isRestoring.load()) {
            MEDIA_INFO_LOG("Restore in progress but conditions no longer met, signaling cancel");
            g_cancelRestore.store(true);
        }
        return;
    }

    if (g_isRestoring.load()) {
        MEDIA_DEBUG_LOG("Restore already in progress, skip this request");
        return;
    }

    int32_t errCode = 0;
    auto prefs = NativePreferences::PreferencesHelper::GetPreferences(
        MediaPathUtils::AdaptPreferencesPathForAllDevice(FILE_MANAGER_THUMB_TASK_SP, false), errCode);
    CHECK_AND_RETURN_LOG(prefs != nullptr, "Failed to get preferences, errCode: %{public}d", errCode);

    auto prefsMap = prefs->GetAll();
    CHECK_AND_RETURN(!prefsMap.empty());

    g_isRestoring.store(true);
    g_cancelRestore.store(false);

    std::thread restoreThread([prefs, prefsMap, rdbStorePtr]() {
        int32_t restoreCount = ProcessThumbnailRestoreTasks(prefs, prefsMap, rdbStorePtr);
        MEDIA_INFO_LOG("Async restore completed, restored %{public}d thumbnail tasks from SP", restoreCount);
        g_isRestoring.store(false);
        g_cancelRestore.store(false);
    });
    restoreThread.detach();
}

int32_t FileManagerThumbnailHelper::ProcessThumbnailRestoreTasks(
    std::shared_ptr<NativePreferences::Preferences> prefs,
    const std::map<std::string, NativePreferences::PreferencesValue> &prefsMap,
    std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    int32_t restoreCount = 0;
    constexpr int32_t BATCH_SIZE = 200;
    constexpr int32_t MAX_WAIT_MS = 3000;

    for (const auto &entry : prefsMap) {
        if (g_cancelRestore.load()) {
            MEDIA_INFO_LOG("Restore canceled, stopping at %{public}d tasks", restoreCount);
            break;
        }

        if (!CheckTemperatureBatteryRestoreCondition()) {
            MEDIA_INFO_LOG("Conditions no longer met, stopping at %{public}d tasks", restoreCount);
            break;
        }

        auto result = RestoreSingleThumbnailTask(prefs, entry.first, rdbStorePtr);
        if (result == RestoreResult::SUCCESS) {
            restoreCount++;

            if (restoreCount % BATCH_SIZE == 0) {
                MEDIA_INFO_LOG("Added batch %{public}d tasks, waiting for completion", BATCH_SIZE);
                WaitUntilAllTasksComplete(MAX_WAIT_MS);
            }
        }
    }

    return restoreCount;
}

void FileManagerThumbnailHelper::WaitUntilAllTasksComplete(int32_t maxWaitMs)
{
    std::unique_lock<std::mutex> lock(g_taskCompleteMutex);

    bool completed = g_taskCompleteCv.wait_for(lock, std::chrono::milliseconds(maxWaitMs), [&]() {
        return g_activeTaskCount.load() == 0 || g_cancelRestore.load();
    });
    if (completed && g_activeTaskCount.load() == 0) {
        MEDIA_DEBUG_LOG("All tasks completed, continue adding next batch");
    } else if (g_cancelRestore.load()) {
        MEDIA_ERR_LOG("Restore canceled while waiting for tasks");
    } else {
        int32_t remaining = g_activeTaskCount.load();
        MEDIA_WARN_LOG("Tasks still pending %{public}d after %{public}d ms, continue adding", remaining, maxWaitMs);
    }
}

void FileManagerThumbnailHelper::NotifyTaskComplete(bool isRealtimeScene)
{
    int32_t prevCount = g_activeTaskCount.fetch_sub(1);
    if (prevCount == 1) {
        std::lock_guard<std::mutex> lock(g_taskCompleteMutex);
        g_taskCompleteCv.notify_all();
        MEDIA_DEBUG_LOG("All FileManager tasks completed, notified waiting threads");
    }

    // 实时导入场景任务到达终态（生成完成/跳过转存）后累计会话完成数，
    // 全部到达任务完成时结束导入会话并取消功耗卡片
    if (!isRealtimeScene) {
        return;
    }
    int32_t finished = g_finishedTaskCount.fetch_add(1) + 1;
    if (finished >= g_arrivedTaskCount.load() && g_activeTaskCount.load() == 0) {
        MEDIA_INFO_LOG("All realtime thumbnail tasks finished, end import session");
        StopPowerCardAndResetSession();
    }
}

FileManagerThumbnailHelper::RestoreResult FileManagerThumbnailHelper::RestoreSingleThumbnailTask(
    std::shared_ptr<NativePreferences::Preferences> prefs,
    const std::string &fileId,
    std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    RemoveThumbnailTaskFromSP(fileId);

    ThumbRdbOpt opts = {
        .store = rdbStorePtr,
        .table = PhotoColumn::PHOTOS_TABLE,
        .row = fileId
    };
    int err = 0;
    ThumbnailData data;
    ThumbnailUtils::QueryThumbnailDataFromFileId(opts, fileId, data, err);
    CHECK_AND_RETURN_RET_LOG(err == E_OK, FileManagerThumbnailHelper::RestoreResult::FILE_DELETED,
        "QueryThumbnailDataFromFileId failed, path: %{public}s", DfxUtils::GetSafePath(data.path).c_str());

    AddFileManagerThumbnailTask(opts, data, rdbStorePtr);
    MEDIA_DEBUG_LOG("Restored thumbnail task, fileId: %{public}s", fileId.c_str());
    return FileManagerThumbnailHelper::RestoreResult::SUCCESS;
}

void FileManagerThumbnailHelper::AddFileManagerThumbnailTask(ThumbRdbOpt &opts, ThumbnailData &thumbData,
    std::shared_ptr<MediaLibraryRdbStore> rdbStorePtr)
{
    g_activeTaskCount.fetch_add(1);

    thumbData.needResizeLcd = false;
    thumbData.loaderOpts.loadingStates = SourceLoader::LOCAL_SOURCE_LOADING_STATES;
    thumbData.genThumbScene = GenThumbScene::FILE_MANAGER_THUMB_RESTORE;

    IThumbnailHelper::AddThumbnailGenerateTask(
        FileManagerThumbnailTaskExecutor,
        opts, thumbData, ThumbnailTaskType::FOREGROUND, ThumbnailTaskPriority::MID);
}
// LCOV_EXCL_STOP
} // namespace Media
} // namespace OHOS