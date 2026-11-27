/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#define MLOG_TAG "MediaLibraryMultiStagesVideoCaptureTest"

#include "medialibrary_multistages_capture_test.h"
#include "media_pure_file_utils.h"

#include <fcntl.h>

#include "directory_ex.h"
#include "media_file_utils.h"
#include "media_log.h"
#include "media_column.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_db_const_sqls.h"
#include "medialibrary_photo_operations.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "result_set_utils.h"
#include "process_video_dto.h"
#include "media_edit_utils.h"
#include "media_path_utils.h"
#include "preferences.h"
#include "preferences_helper.h"

#define private public
#define protected public
#include "mock_deferred_video_proc_adapter.h"
#include "multistages_capture_deferred_video_proc_session_callback.h"
#include "multistages_capture_manager.h"
#include "multistages_video_capture_manager.h"
#undef private
#undef protected

using namespace std;
using namespace OHOS;
using namespace testing::ext;
using namespace testing;

namespace OHOS {
namespace Media {
static shared_ptr<MediaLibraryRdbStore> g_rdbStore;
namespace {

const string BASE_VIDEO_FILE_INNER = "I am base video file";
static constexpr int32_t SLEEP_FIVE_SECONDS = 5;

string GetTempFilePath(const string &filePath)
{
    size_t indexPrefixEnd = filePath.rfind('/');
    size_t indexSubfixStart = filePath.rfind('.');
    CHECK_AND_RETURN_RET_LOG(indexSubfixStart != std::string::npos && indexPrefixEnd != std::string::npos, "",
        "Failed to parse the path %{private}s", filePath.c_str());
    std::string fileNamePrefix = filePath.substr(indexPrefixEnd, indexSubfixStart - indexPrefixEnd); // /Vid
    std::string fileNameSubfix = filePath.substr(indexSubfixStart); // .mp4
    std::string tempFilePath = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES +
        fileNamePrefix + "_tmp1" + fileNameSubfix;
    return tempFilePath;
}

void PrepareBaseVideoFile(const string &filePath)
{
    int fd = open(filePath.c_str(), O_WRONLY | O_CREAT, 0644);
    EXPECT_NE(fd, -1);

    ssize_t written = write(fd, BASE_VIDEO_FILE_INNER.c_str(), BASE_VIDEO_FILE_INNER.size());
    EXPECT_NE(written, -1);

    close(fd);
}

int32_t SetVideoId(int fileId, const string &photoId)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_ID, photoId);
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    return MediaLibraryPhotoOperations::Update(cmd);
}

int32_t SetEdited(int fileId)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_EDIT_TIME, 1);
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    return MediaLibraryPhotoOperations::Update(cmd);
}

string ReadFileContent(const string &filePath)
{
    int fileFd = open(filePath.c_str(), O_RDONLY | O_CLOEXEC);
    if (fileFd == -1) {
        return "";
    }

    char buffer[1024];
    ssize_t bytesRead = read(fileFd, buffer, sizeof(buffer));
    if (bytesRead == -1) {
        close(fileFd);
        return "";
    }

    close(fileFd);

    return string(buffer, bytesRead);
}

int32_t GetQuality(int fileId)
{
    if (fileId < 0) {
        MEDIA_ERR_LOG("this file id %{private}d is invalid", fileId);
        return -1;
    }

    vector<string> columns = { PhotoColumn::PHOTO_QUALITY };
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("can not get rdbstore");
        return -1;
    }
    auto resultSet = g_rdbStore->Query(cmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get file Path");
        return -1;
    }

    int32_t quality = GetInt32Val(PhotoColumn::PHOTO_QUALITY, resultSet);
    return quality;
}

int32_t GetDirty(int fileId)
{
    if (fileId < 0) {
        MEDIA_ERR_LOG("this file id %{private}d is invalid", fileId);
        return -1;
    }

    vector<string> columns = { PhotoColumn::PHOTO_DIRTY };
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::PHOTO_DIRTY, to_string(fileId));
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("can not get rdbstore");
        return -1;
    }
    auto resultSet = g_rdbStore->Query(cmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get file Path");
        return -1;
    }

    int32_t dirty = GetInt32Val(PhotoColumn::PHOTO_DIRTY, resultSet);
    return dirty;
}

int32_t GetDirtyByFileId(int fileId)
{
    if (fileId < 0) {
        MEDIA_ERR_LOG("this file id %{private}d is invalid", fileId);
        return -1;
    }

    vector<string> columns = { PhotoColumn::PHOTO_DIRTY };
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("can not get rdbstore");
        return -1;
    }
    auto resultSet = g_rdbStore->Query(cmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get dirty of file");
        return -1;
    }

    int32_t dirty = GetInt32Val(PhotoColumn::PHOTO_DIRTY, resultSet);
    return dirty;
}

int32_t SetVideoSubType(int fileId, PhotoSubType subtype)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.PutInt(PhotoColumn::PHOTO_SUBTYPE, static_cast<int32_t>(subtype));
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    return MediaLibraryPhotoOperations::Update(cmd);
}

string GetMovingPhotoVideoPath(const string &imagePath)
{
    size_t splitIndex = imagePath.find_last_of('.');
    size_t lastSlashIndex = imagePath.find_last_of('/');
    if (splitIndex == string::npos || (lastSlashIndex != string::npos && lastSlashIndex > splitIndex)) {
        return "";
    }
    return imagePath.substr(0, splitIndex) + ".mp4";
}

string GetFilePath(int fileId)
{
    if (fileId < 0) {
        MEDIA_ERR_LOG("this file id %{private}d is invalid", fileId);
        return "";
    }

    vector<string> columns = { PhotoColumn::MEDIA_FILE_PATH };
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::QUERY,
        MediaLibraryApi::API_10);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("can not get rdbstore");
        return "";
    }
    auto resultSet = g_rdbStore->Query(cmd, columns);
    if (resultSet == nullptr || resultSet->GoToFirstRow() != NativeRdb::E_OK) {
        MEDIA_ERR_LOG("Can not get file Path");
        return "";
    }
    string path = GetStringVal(PhotoColumn::MEDIA_FILE_PATH, resultSet);
    return path;
}

inline int32_t CreatePhotoApi10(int mediaType, const string &displayName)
{
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE,
        MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, displayName);
    values.PutInt(MediaColumn::MEDIA_TYPE, mediaType);
    cmd.SetValueBucket(values);
    return MediaLibraryPhotoOperations::Create(cmd);
}

int32_t PrepareVideoData()
{
    int fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "MultiStagesCaptureVideoTest.mp4");
    EXPECT_GT(fileId, 0);

    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::UPDATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.Put(PhotoColumn::PHOTO_QUALITY, static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    cmd.SetValueBucket(values);
    cmd.GetAbsRdbPredicates()->EqualTo(PhotoColumn::MEDIA_ID, to_string(fileId));
    EXPECT_GT(MediaLibraryPhotoOperations::Update(cmd), E_OK);

    return fileId;
}

} // namespace

void MediaLibraryMultiStagesVideoCaptureTest::SetUpTestCase(void)
{
    MediaLibraryUnitTestUtils::Init();
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start MediaLibraryMultiStagesVideoCaptureTest failed, can not get rdbstore");
        exit(1);
    }
}

void MediaLibraryMultiStagesVideoCaptureTest::TearDownTestCase(void)
{
    if (!MediaLibraryUnitTestUtils::IsValid()) {
        MediaLibraryUnitTestUtils::Init();
    }
    std::this_thread::sleep_for(std::chrono::seconds(SLEEP_FIVE_SECONDS));
}

// SetUp:Execute before each test case
void MediaLibraryMultiStagesVideoCaptureTest::SetUp()
{
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start MediaLibraryMultiStagesVideoCaptureTest failed, can not get rdbstore");
        exit(1);
    }
}

void MediaLibraryMultiStagesVideoCaptureTest::TearDown(void) {}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_001 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408011800";

    PrepareBaseVideoFile(filePath);
    // /storage/cloud/files/Photo/14/VID_1779891774_030.mp4
    MEDIA_INFO_LOG("manager_add_video_001 filePath %{public}s", filePath.c_str());
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    VideoInfo videoInfo = {fileId, VideoCount::SINGLE, filePath, "", ""};
    instance.AddVideo(videoId, to_string(fileId), videoInfo);

    string absFilePath;
    string absTempFilePath;
    // old /storage/cloud/files/Photo/14/VID_1779891774_030_tmp.mp4
    // new /storage/cloud/files/cameraCache/temp/VID_1779891774_030_tmp1.mp4
    string tempFilePath = GetTempFilePath(filePath);
    MEDIA_INFO_LOG("manager_add_video_001 tempFilePath %{public}s", tempFilePath.c_str());
    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    EXPECT_TRUE(PathToRealPath(tempFilePath, absTempFilePath));

    int32_t quality = GetQuality(fileId);
    EXPECT_EQ(quality, static_cast<int32_t>(MultiStagesPhotoQuality::LOW));

    MEDIA_INFO_LOG("manager_add_video_001 End");
}
// AddVideoInternal DoubleSrc video
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_002 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202507241800";
    int32_t videoCount = 2;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);

    string absFilePath;
    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::fileId2PhotoId_.count(fileId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    EXPECT_EQ(GetDirty(fileId), -1);

    MEDIA_INFO_LOG("manager_add_video_002 End");
}
// AddVideoInternal SingleSrc video
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_003, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_003 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202507242200";
    int32_t videoCount = 1;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);

    string absFilePath;
    string absTempFilePath;

    string tempFilePath = GetTempFilePath(filePath);
    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    EXPECT_TRUE(PathToRealPath(tempFilePath, absTempFilePath));

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::fileId2PhotoId_.count(fileId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));

    MEDIA_INFO_LOG("manager_add_video_003 End");
}
// AddVideoInternal DoubleSrc moving_photo_video
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_004, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_004 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202507242300";
    int32_t videoCount = 2;
    string movingPhotoVideoPath = GetMovingPhotoVideoPath(filePath);
    PrepareBaseVideoFile(movingPhotoVideoPath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false, true);

    string absFilePath;
    string absTempFilePath;

    string tempFilePath = GetTempFilePath(movingPhotoVideoPath);
    EXPECT_TRUE(PathToRealPath(movingPhotoVideoPath, absFilePath));

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::fileId2PhotoId_.count(fileId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    EXPECT_EQ(GetDirty(fileId), -1);

    MEDIA_INFO_LOG("manager_add_video_004 End");
}
// AddVideoInternal SingleSrc moving_photo_video
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_005, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_005 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202507242400";
    int32_t videoCount = 1;
    string movingPhotoVideoPath = GetMovingPhotoVideoPath(filePath);
    PrepareBaseVideoFile(movingPhotoVideoPath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false, true);

    string absFilePath;
    string absTempFilePath;

    string tempFilePath = GetTempFilePath(filePath);
    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    EXPECT_TRUE(PathToRealPath(tempFilePath, absTempFilePath));

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::fileId2PhotoId_.count(fileId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));

    MEDIA_INFO_LOG("manager_add_video_005 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_with_error_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_with_error_001 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408021800";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t quality = -10;

    string absFilePath;
    string absTempFilePath;

    PrepareBaseVideoFile(filePath);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    VideoInfo videoInfo = {fileId, VideoCount::SINGLE, filePath, "", ""};
    instance.AddVideo("", to_string(fileId), videoInfo);

    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    EXPECT_TRUE(!PathToRealPath(tempFilePath, absTempFilePath));

    quality = GetQuality(fileId);
    EXPECT_EQ(quality, static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    instance.AddVideo(videoId, "", videoInfo);

    EXPECT_TRUE(!PathToRealPath(tempFilePath, absTempFilePath));

    MEDIA_INFO_LOG("manager_add_video_with_error_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_with_error_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_with_error_002 Start");

    int32_t fileId = 22345678;
    string filePath = "/a/b/c/d.mp4";
    string videoId = "202408031800";

    string tempFilePath = GetTempFilePath(filePath);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    VideoInfo videoInfo = {fileId, VideoCount::SINGLE, filePath, "", ""};
    instance.AddVideo(videoId, to_string(fileId), videoInfo);

    string absTempFilePath;

    EXPECT_TRUE(!PathToRealPath(tempFilePath, absTempFilePath));

    MEDIA_INFO_LOG("manager_add_video_with_error_002 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_with_error_003, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_with_error_003 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = "/a/b/c/d.mp4";
    string videoId = "202507250957";
    int32_t videoCount = 2;
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    string absTempFilePath;
    string tempFilePath = GetTempFilePath(filePath);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);

    EXPECT_TRUE(!PathToRealPath(tempFilePath, absTempFilePath));
    EXPECT_EQ(GetDirty(fileId), -1);

    MEDIA_INFO_LOG("manager_add_video_with_error_003 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_with_error_004, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_with_error_004 Start");

    int32_t fileId = 22345678;
    string filePath;
    string videoId = "202510241536";

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    VideoInfo videoInfo = {fileId, VideoCount::SINGLE, filePath, "", ""};
    instance.AddVideo(videoId, to_string(fileId), videoInfo);

    int32_t quality = GetQuality(fileId);
    EXPECT_EQ(quality, -1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 0);

    MEDIA_INFO_LOG("manager_add_video_with_error_004 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_remove_video_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_remove_video_001 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408051800";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    string absFilePath;
    PrepareBaseVideoFile(filePath);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.RemoveVideo(videoId, true);

    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    MEDIA_INFO_LOG("manager_remove_video_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_remove_video_with_error_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_remove_video_with_error_001 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408061800";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    string absFilePath;
    PrepareBaseVideoFile(filePath);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.RemoveVideo(videoId, true);

    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    instance.RemoveVideo("32345678", true);
    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    MEDIA_INFO_LOG("manager_remove_video_with_error_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_process_video_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_process_video_001 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202508061800";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t videoCount = 2;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    ProcessVideoDto mockDto;
    mockDto.fileId = fileId;
    mockDto.deliveryMode = 1;
    mockDto.photoId = videoId;
    mockDto.requestId = "request_id_001";

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);
    MultiStagesVideoCaptureManager &instance_1 = MultiStagesVideoCaptureManager::GetInstance();
    instance_1.ProcessVideo(mockDto);

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_[videoId]->requestCount, 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    EXPECT_EQ(GetDirty(fileId), -1);


    MEDIA_INFO_LOG("manager_process_video_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_process_video_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_process_video_002 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408061900";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t videoCount = 2;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    ProcessVideoDto mockDto;
    mockDto.fileId = fileId;
    mockDto.deliveryMode = 2;
    mockDto.photoId = videoId;
    mockDto.requestId = "request_id_002";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);
    MultiStagesVideoCaptureManager &instance_1 = MultiStagesVideoCaptureManager::GetInstance();
    instance_1.ProcessVideo(mockDto);

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_[videoId]->requestCount, 1);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    EXPECT_EQ(GetDirty(fileId), -1);

    MEDIA_INFO_LOG("manager_process_video_002 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_process_video_error_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_process_video_error_001 Start");

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408061900";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t videoCount = 2;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    ProcessVideoDto mockDto;
    mockDto.fileId = fileId;
    mockDto.deliveryMode = 2;
    mockDto.photoId = videoId;
    mockDto.requestId = "request_id_003";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.ProcessVideo(mockDto);

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    EXPECT_EQ(GetDirty(fileId), -1);

    MEDIA_INFO_LOG("manager_process_video_error_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_cancel_process_request_001, TestSize.Level1)
{
    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408062000";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t videoCount = 2;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);
    ProcessVideoDto dto;
    dto.fileId = fileId;
    dto.photoId = videoId;
    dto.deliveryMode = 1;
    instance.ProcessVideo(dto);
    instance.CancelProcessRequest(videoId);

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_[videoId]->requestCount, 0);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    EXPECT_EQ(GetDirty(fileId), -1);
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_cancel_process_request_error_001, TestSize.Level1)
{
    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408062100";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t videoCount = 2;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.CancelProcessRequest(videoId);

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 0);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 0);
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::LOW));
    EXPECT_EQ(GetDirty(fileId), -1);
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, callback_on_process_video_done_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("callback_on_process_video_done_001 Start");

    MultiStagesCaptureDeferredVideoProcSessionCallback *callback =
        new MultiStagesCaptureDeferredVideoProcSessionCallback();

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408071800";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    string absFilePath;

    PrepareBaseVideoFile(filePath);

    callback->OnProcessVideoDone(videoId);
    delete callback;

    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    int32_t quality = GetQuality(fileId);
    EXPECT_EQ(quality, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));

    MEDIA_INFO_LOG("callback_on_process_video_done_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, callback_on_process_video_done_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("callback_on_process_video_done_002 Start");

    MultiStagesCaptureDeferredVideoProcSessionCallback *callback =
        new MultiStagesCaptureDeferredVideoProcSessionCallback();

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408081800";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    string absFilePath;
    string absTempFilePath;

    PrepareBaseVideoFile(filePath);

    SetEdited(fileId);

    callback->OnProcessVideoDone(videoId);
    delete callback;

    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    EXPECT_EQ(ReadFileContent(filePath), BASE_VIDEO_FILE_INNER);

    int32_t quality = GetQuality(fileId);
    EXPECT_EQ(quality, static_cast<int32_t>(MultiStagesPhotoQuality::FULL));

    MEDIA_INFO_LOG("callback_on_process_video_done_002 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest,
    callback_on_process_video_done_with_error_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("callback_on_process_video_done_with_error_001 Start");

    MultiStagesCaptureDeferredVideoProcSessionCallback *callback =
        new MultiStagesCaptureDeferredVideoProcSessionCallback();

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408091800";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    string absFilePath;
    PrepareBaseVideoFile(filePath);

    callback->OnProcessVideoDone("42345678");
    delete callback;

    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    EXPECT_EQ(ReadFileContent(filePath), BASE_VIDEO_FILE_INNER);

    int32_t quality = GetQuality(fileId);
    EXPECT_EQ(quality, static_cast<int32_t>(MultiStagesPhotoQuality::LOW));

    MEDIA_INFO_LOG("callback_on_process_video_done_with_error_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, callback_on_error_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("callback_on_error_001 Start");

    MultiStagesCaptureDeferredVideoProcSessionCallback *callback =
        new MultiStagesCaptureDeferredVideoProcSessionCallback();
    
    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408101800";

    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);

    string absFilePath;
    string absTempFilePath;

    PrepareBaseVideoFile(filePath);

    callback->OnError(videoId, CameraStandard::ERROR_SESSION_SYNC_NEEDED);
    delete callback;

    EXPECT_TRUE(PathToRealPath(filePath, absFilePath));
    EXPECT_EQ(ReadFileContent(filePath), BASE_VIDEO_FILE_INNER);

    int32_t quality = GetQuality(fileId);
    EXPECT_EQ(quality, static_cast<int32_t>(MultiStagesPhotoQuality::LOW));

    MEDIA_INFO_LOG("callback_on_error_001 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_remove_video_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_remove_video_002 Start");
    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408051801";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);
    PrepareBaseVideoFile(filePath);
    EXPECT_EQ(ReadFileContent(filePath), BASE_VIDEO_FILE_INNER);
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.RemoveVideo(videoId, filePath, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO), true);
    EXPECT_EQ(MediaPureFileUtils::IsFileExists(filePath), true);
    MEDIA_INFO_LOG("manager_remove_video_002 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_remove_video_003, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_remove_video_003 Start");
    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408051802";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);
    PrepareBaseVideoFile(filePath);
    EXPECT_EQ(ReadFileContent(filePath), BASE_VIDEO_FILE_INNER);
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.RemoveVideo(videoId, filePath, static_cast<int32_t>(PhotoSubType::DEFAULT), false);
    EXPECT_EQ(MediaPureFileUtils::IsFileExists(filePath), true);
    MEDIA_INFO_LOG("manager_remove_video_003 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_remove_video_004, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_remove_video_004 Start");
    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202408051803";
    string tempFilePath = GetTempFilePath(filePath);
    int32_t result = SetVideoId(fileId, videoId);
    EXPECT_GT(result, E_OK);
    PrepareBaseVideoFile(filePath);
    EXPECT_EQ(ReadFileContent(filePath), BASE_VIDEO_FILE_INNER);
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.RemoveVideo(videoId, filePath, static_cast<int32_t>(PhotoSubType::MOVING_PHOTO), false);
    EXPECT_EQ(MediaPureFileUtils::IsFileExists(filePath), true);
    MEDIA_INFO_LOG("manager_remove_video_004 End");
}

// AddVideoInternal directory not exist tests
// Test case 001: cameraCache not exist, temp not exist, enhanced not exist
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_dir_not_exist_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_001 Start");

    // Clean up directories if they exist
    string cameraCacheDir = ROOT_MEDIA_CAMERA_CACHE_DIR;
    string tempDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES;
    string enhancedDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_ENHANCE_DIR_VALUES;

    MediaFileUtils::DeleteDir(enhancedDir);
    MediaFileUtils::DeleteDir(tempDir);
    MediaFileUtils::DeleteDir(cameraCacheDir);

    // Verify directories don't exist
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(cameraCacheDir));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(tempDir));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(enhancedDir));

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202606030001";
    int32_t videoCount = 1;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);

    // Verify temp and enhanced directories are created
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(tempDir));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(enhancedDir));
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_001 End");
}

// Test case 002: cameraCache exists, temp not exist, enhanced not exist
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_dir_not_exist_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_002 Start");

    string cameraCacheDir = ROOT_MEDIA_CAMERA_CACHE_DIR;
    string tempDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES;
    string enhancedDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_ENHANCE_DIR_VALUES;

    // Create cameraCache directory only
    MediaFileUtils::DeleteDir(enhancedDir);
    MediaFileUtils::DeleteDir(tempDir);
    MediaPureFileUtils::CreateDirectory(cameraCacheDir);

    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(cameraCacheDir));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(tempDir));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(enhancedDir));

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202606030002";
    int32_t videoCount = 1;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);

    // Verify temp and enhanced directories are created
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(tempDir));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(enhancedDir));
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_002 End");
}

// Test case 003: cameraCache exists, temp exists, enhanced not exist
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_dir_not_exist_003, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_003 Start");

    string cameraCacheDir = ROOT_MEDIA_CAMERA_CACHE_DIR;
    string tempDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES;
    string enhancedDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_ENHANCE_DIR_VALUES;

    // Create cameraCache and temp directories only
    MediaFileUtils::DeleteDir(enhancedDir);
    MediaPureFileUtils::CreateDirectory(cameraCacheDir);
    MediaPureFileUtils::CreateDirectory(tempDir);

    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(cameraCacheDir));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(tempDir));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(enhancedDir));

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202606030003";
    int32_t videoCount = 1;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);

    // Verify enhanced directory is created
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(enhancedDir));
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_003 End");
}

// Test case 004: cameraCache exists, temp not exist, enhanced exists
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_video_dir_not_exist_004, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_004 Start");

    string cameraCacheDir = ROOT_MEDIA_CAMERA_CACHE_DIR;
    string tempDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_TEMP_DIR_VALUES;
    string enhancedDir = ROOT_MEDIA_CAMERA_CACHE_DIR + SLASH_STR + CAMERA_CACHE_ENHANCE_DIR_VALUES;

    // Create cameraCache and enhanced directories only
    MediaFileUtils::DeleteDir(tempDir);
    MediaPureFileUtils::CreateDirectory(cameraCacheDir);
    MediaPureFileUtils::CreateDirectory(enhancedDir);

    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(cameraCacheDir));
    EXPECT_FALSE(MediaPureFileUtils::IsFileExists(tempDir));
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(enhancedDir));

    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    string videoId = "202606030004";
    int32_t videoCount = 1;
    PrepareBaseVideoFile(filePath);
    VideoInfo videoInfo = {fileId, static_cast<VideoCount>(videoCount), filePath, "", ""};

    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false);

    // Verify temp directory is created
    EXPECT_TRUE(MediaPureFileUtils::IsFileExists(tempDir));
    MEDIA_INFO_LOG("manager_add_video_dir_not_exist_004 End");
}

HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, callback_on_process_video_done_cinematic_v2_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("callback_on_process_video_done_cinematic_v2_001 Start");

    MultiStagesCaptureDeferredVideoProcSessionCallback *callback =
        new MultiStagesCaptureDeferredVideoProcSessionCallback();

    int32_t fileId = PrepareVideoData();
    ASSERT_GT(fileId, 0);
    string filePath = GetFilePath(fileId);
    ASSERT_FALSE(filePath.empty());
    string videoId = "202408071801";

    // 将该视频标记为电影模式V2(CINEMATIC_VIDEO_V2), 触发UpdateVideoQuality中V2分支
    EXPECT_GT(SetVideoSubType(fileId, PhotoSubType::CINEMATIC_VIDEO_V2), E_OK);
    EXPECT_GT(SetVideoId(fileId, videoId), E_OK);
    PrepareBaseVideoFile(filePath);

    callback->OnProcessVideoDone(videoId);
    delete callback;

    // V2电影模式: UpdateVideoQuality走V1/V2分支, quality置FULL, dirty置TYPE_NEW
    EXPECT_EQ(GetQuality(fileId), static_cast<int32_t>(MultiStagesPhotoQuality::FULL));
    EXPECT_EQ(GetDirtyByFileId(fileId), static_cast<int32_t>(DirtyType::TYPE_NEW));

    MEDIA_INFO_LOG("callback_on_process_video_done_cinematic_v2_001 End");
}

// 新增分支: SetSupportLuminanceTransfer 常规赋值 + GetSupportLuminanceTransfer 读取
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_support_luminance_transfer_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_support_luminance_transfer_001 Start");
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 0);

    instance.SetSupportLuminanceTransfer(0);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 0);

    instance.SetSupportLuminanceTransfer(1);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 1);

    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    MEDIA_INFO_LOG("manager_support_luminance_transfer_001 End");
}

// 新增分支: supportLuminanceTransfer_ 已锁定为 1 时忽略后续写入
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_support_luminance_transfer_lock_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_support_luminance_transfer_lock_002 Start");
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);

    // 已锁定: 写入 0 或 1 都保持 1
    instance.supportLuminanceTransfer_ = 1;
    instance.SetSupportLuminanceTransfer(0);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 1);
    instance.SetSupportLuminanceTransfer(1);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 1);

    // 未锁定: 正常改写
    instance.supportLuminanceTransfer_ = 0;
    instance.SetSupportLuminanceTransfer(0);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 0);
    instance.SetSupportLuminanceTransfer(1);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 1);

    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    MEDIA_INFO_LOG("manager_support_luminance_transfer_lock_002 End");
}

// 新增分支: SaveSupportLuminanceTransferToXml / LoadSupportLuminanceTransferFromXml
// prefs 可用时验证 xml 往返, prefs 为 nullptr 时验证内存值保持不变
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_support_luminance_transfer_xml_003, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_support_luminance_transfer_xml_003 Start");
    string xmlPath = MediaPathUtils::AdaptPreferencesPathForAllDevice(
        "/data/storage/el2/base/preferences/support_luminance_transfer.xml", true);
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);

    instance.SaveSupportLuminanceTransferToXml(1);
    int32_t errCode = E_OK;
    shared_ptr<NativePreferences::Preferences> prefs =
        NativePreferences::PreferencesHelper::GetPreferences(xmlPath, errCode);
    if (prefs == nullptr) {
        // prefs == nullptr 分支: Load 不修改内存值
        instance.supportLuminanceTransfer_ = 0;
        instance.LoadSupportLuminanceTransferFromXml();
        EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 0);
    } else {
        EXPECT_EQ(prefs->GetInt("support_luminance_transfer", 0), 1);
        instance.supportLuminanceTransfer_ = 0;
        instance.LoadSupportLuminanceTransferFromXml();
        EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 1);
    }

    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    MEDIA_INFO_LOG("manager_support_luminance_transfer_xml_003 End");
}

// 新增分支: AddSingleVideo isMovingPhoto=true, 图片路径转换为 mp4 并按 mp4 派生临时文件
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_single_video_moving_photo_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_single_video_moving_photo_001 Start");
    int32_t fileId = CreatePhotoApi10(MediaType::MEDIA_TYPE_IMAGE, "MultiStagesMovingPhotoImage.jpg");
    ASSERT_GT(fileId, 0);
    string imagePath = GetFilePath(fileId);
    ASSERT_FALSE(imagePath.empty());
    PrepareBaseVideoFile(imagePath);

    string videoId = "202607010001";
    VideoInfo videoInfo = {fileId, VideoCount::SINGLE, imagePath, "", ""};
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false, true);

    // isMovingPhoto 分支将图片路径转换为同名 mp4 作为视频路径
    string expectedVideoPath = GetMovingPhotoVideoPath(imagePath);
    ASSERT_FALSE(expectedVideoPath.empty());
    EXPECT_EQ(videoInfo.videoPath, expectedVideoPath);

    // isMovingPhoto 分支下临时文件按转换后的 mp4 路径派生
    string temp1Path = GetTempFilePath(expectedVideoPath);
    string temp2Path = temp1Path;
    size_t tmp1Index = temp2Path.rfind("_tmp1");
    ASSERT_NE(tmp1Index, string::npos);
    temp2Path.replace(tmp1Index, string("_tmp1").size(), "_tmp2");
    string absTempPath;
    EXPECT_TRUE(PathToRealPath(temp1Path, absTempPath));
    EXPECT_TRUE(PathToRealPath(temp2Path, absTempPath));

    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::fileId2PhotoId_.count(fileId), 1);
    EXPECT_EQ(MultiStagesCaptureRequestTaskManager::photoIdInProcess_.count(videoId), 1);
    EXPECT_EQ(MultiStagesVideoCaptureManager::videoInfoMap_.count(videoId), 1);

    MEDIA_INFO_LOG("manager_add_single_video_moving_photo_001 End");
}

// 新增分支: AddSingleVideo isMovingPhoto=false, 保持原视频路径并走原 4 参 AddVideo 流程
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_add_single_video_not_moving_photo_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_add_single_video_not_moving_photo_002 Start");
    int32_t fileId = PrepareVideoData();
    string filePath = GetFilePath(fileId);
    ASSERT_FALSE(filePath.empty());
    PrepareBaseVideoFile(filePath);

    string videoId = "202607010002";
    VideoInfo videoInfo = {fileId, VideoCount::SINGLE, filePath, "", ""};
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.AddVideoInternal(videoId, videoInfo, false, false);

    // else 分支保持原视频路径
    EXPECT_EQ(videoInfo.videoPath, filePath);
    string absTempPath;
    EXPECT_TRUE(PathToRealPath(GetTempFilePath(filePath), absTempPath));

    MEDIA_INFO_LOG("manager_add_single_video_not_moving_photo_002 End");
}

// 新增分支: SetSupportLuminanceTransferFromCmd 从 ValuesBucket 取到亮度迁移标记
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_create_photo_luminance_transfer_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_create_photo_luminance_transfer_001 Start");
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 0);

    // SetFileAssetFromCmd 在 FillAssetInfo 重建落库 ValuesBucket 之前执行, 此处校验进程级标记
    MediaLibraryCommand cmd(OperationObject::FILESYSTEM_PHOTO, OperationType::CREATE, MediaLibraryApi::API_10);
    NativeRdb::ValuesBucket values;
    values.PutString(MediaColumn::MEDIA_NAME, "MultiStagesLuminanceTransfer.mp4");
    values.PutInt(MediaColumn::MEDIA_TYPE, MediaType::MEDIA_TYPE_VIDEO);
    values.PutInt("support_luminance_transfer", 1);
    cmd.SetValueBucket(values);
    EXPECT_GT(MediaLibraryPhotoOperations::Create(cmd), 0);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 1);

    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    MEDIA_INFO_LOG("manager_create_photo_luminance_transfer_001 End");
}

// 新增分支: SetSupportLuminanceTransferFromCmd 未取到亮度迁移标记时按 0 处理
HWTEST_F(MediaLibraryMultiStagesVideoCaptureTest, manager_create_photo_luminance_transfer_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("manager_create_photo_luminance_transfer_002 Start");
    MultiStagesVideoCaptureManager &instance = MultiStagesVideoCaptureManager::GetInstance();
    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    // 非锁定值用于区分"未取到字段按 0 处理"与"保留旧值"
    instance.supportLuminanceTransfer_ = 2;

    EXPECT_GT(CreatePhotoApi10(MediaType::MEDIA_TYPE_VIDEO, "MultiStagesLuminanceTransferNoKey.mp4"), 0);
    EXPECT_EQ(instance.GetSupportLuminanceTransfer(), 0);

    instance.supportLuminanceTransfer_ = 0;
    instance.SaveSupportLuminanceTransferToXml(0);
    MEDIA_INFO_LOG("manager_create_photo_luminance_transfer_002 End");
}
} // Media
} // OHOS