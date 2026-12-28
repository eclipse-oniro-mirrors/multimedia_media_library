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

#define MLOG_TAG "MediaDatashareExtAbilityUnitTest"

#include "media_datashare_ext_ability_test.h"

#include <chrono>
#include <cstdio>
#include <thread>
#include <unistd.h>

#define private public
#define protected public
#include "permission_utils.h"
#include "medialibrary_bundle_manager.h"
#undef private
#undef protected

#include "ability_context_impl.h"
#include "data_ability_observer_interface.h"
#include "datashare_business_error.h"
#include "datashare_helper.h"
#include "datashare_predicates.h"
#include "datashare_values_bucket.h"
#include "get_self_permissions.h"
#include "media_datashare_ext_ability.h"
#include "medialibrary_data_manager.h"
#include "medialibrary_db_const.h"
#include "medialibrary_db_const_sqls.h"
#include "medialibrary_unistore_manager.h"
#include "medialibrary_unittest_utils.h"
#include "media_column.h"
#include "media_datashare_stub_impl.h"
#include "media_file_utils.h"
#include "media_pure_file_utils.h"
#include "media_log.h"
#include "runtime.h"
#include "userfilemgr_uri.h"
#include "medialibrary_data_manager.h"
#include "cloud_media_asset_uri.h"
#include "mediatool_uri.h"
#include "cloud_enhancement_uri.h"
#include "album_operation_uri.h"
#include "data_secondary_directory_uri.h"
#include "media_app_uri_permission_column.h"
#include "medialibrary_upgrade_utils.h"
#include "media_upgrade.h"
#include "medialibrary_mock_tocken.h"
#include "ipc_skeleton.h"

using namespace std;
using namespace testing::ext;
using namespace OHOS::AbilityRuntime;
using namespace OHOS::DataShare;
namespace OHOS {
namespace Media {
static shared_ptr<MediaLibraryRdbStore> g_rdbStore;
static uint64_t g_shellToken = 0;
static MediaLibraryMockHapToken* g_mockToken = nullptr;
static const int32_t SLEEP_FOR_FIFTY_MS = 50;
static const std::vector<std::string> EXTENSION_URI_LISTS = {
    // API9 compat photo operations constants
    CONST_URI_CREATE_PHOTO,
    CONST_URI_CLOSE_PHOTO,
    CONST_URI_UPDATE_PHOTO,
    CONST_URI_QUERY_PHOTO,

    // API9 compat audio operations constants
    CONST_URI_QUERY_AUDIO,
    CONST_URI_CLOSE_AUDIO,
    CONST_URI_UPDATE_AUDIO,
    CONST_URI_CREATE_AUDIO,
    CONST_URI_CLOSE_FILE,
    CONST_URI_UPDATE_FILE,
    CONST_URI_CREATE_FILE,

    // Photo album operations constants
    CONST_URI_QUERY_PHOTO_ALBUM,
    CONST_URI_DELETE_PHOTOS,
    CONST_URI_COMPAT_DELETE_PHOTOS,

    // Photo map operations constants
    CONST_URI_QUERY_PHOTO_MAP,

    // Scanner tool operation constants
    CONST_URI_SCANNER,

    // Mediatool delete operation constants
    CONST_URI_DELETE_TOOL,

    // UserFileManager photo operation constants
    CONST_UFM_CREATE_PHOTO,
    CONST_UFM_CREATE_PHOTO_COMPONENT,
    CONST_UFM_CLOSE_PHOTO,
    CONST_UFM_UPDATE_PHOTO,
    CONST_UFM_QUERY_PHOTO,
    CONST_UFM_SET_USER_COMMENT,
    CONST_UFM_GET_INDEX,
    CONST_UFM_HIDE_PHOTO,

    // UserFileManager audio operation constants
    CONST_UFM_CREATE_AUDIO,
    CONST_UFM_CREATE_AUDIO_COMPONENT,
    CONST_UFM_CLOSE_AUDIO,
    CONST_UFM_QUERY_AUDIO,
    CONST_UFM_UPDATE_AUDIO,
    CONST_URI_DELETE_AUDIO,

    // UserFileManager album operation constants
    CONST_UFM_CREATE_PHOTO_ALBUM,
    CONST_UFM_DELETE_PHOTO_ALBUM,
    CONST_UFM_UPDATE_PHOTO_ALBUM,
    CONST_UFM_QUERY_PHOTO_ALBUM,
    CONST_UFM_QUERY_HIDDEN_ALBUM,
    CONST_UFM_PHOTO_ALBUM_ADD_ASSET,
    CONST_UFM_PHOTO_ALBUM_REMOVE_ASSET,
    CONST_UFM_QUERY_PHOTO_MAP,
    CONST_UFM_RECOVER_PHOTOS,
    CONST_UFM_DELETE_PHOTOS,

    // PhotoAccessHelper photo operation constants
    CONST_PAH_CREATE_PHOTO,
    CONST_PAH_CREATE_PHOTO_COMPONENT,
    CONST_PAH_CLOSE_PHOTO,
    CONST_PAH_UPDATE_PHOTO,
    CONST_PAH_UPDATE_PHOTO_COMPONENT,
    CONST_PAH_TRASH_PHOTO,
    CONST_PAH_QUERY_PHOTO,
    CONST_PAH_EDIT_USER_COMMENT_PHOTO,
    CONST_PAH_HIDE_PHOTOS,
    CONST_PAH_SUBMIT_CACHE,
    CONST_PAH_ADD_FILTERS,
    CONST_PAH_BATCH_UPDATE_FAVORITE,
    CONST_PAH_BATCH_UPDATE_USER_COMMENT,
    CONST_PAH_BATCH_UPDATE_OWNER_ALBUM_ID,
    CONST_PAH_GET_ANALYSIS_INDEX,
    CONST_PAH_DISCARD_CAMERA_PHOTO,
    CONST_PAH_SAVE_CAMERA_PHOTO,
    CONST_PAH_SCAN_WITHOUT_ALBUM_UPDATE,
    CONST_PATH_SAVE_PICTURE,

    // MultiStages capture related operation uri
    CONST_PAH_SET_PHOTO_QUALITY,
    CONST_PAH_PROCESS_IMAGE,
    CONST_PAH_ADD_IMAGE,
    CONST_PAH_SET_LOCATION,
    CONST_PAH_CANCEL_PROCESS_IMAGE,
    CONST_PAH_REMOVE_MSC_TASK,

    // Generate thumbnails in batches operation uri
    CONST_PAH_START_GENERATE_THUMBNAILS,
    CONST_PAH_STOP_GENERATE_THUMBNAILS,
    CONST_PAH_ADD_LOWQUALITY_IMAGE,

    // PhotoAccessHelper album operation constants
    CONST_PAH_CREATE_PHOTO_ALBUM,
    CONST_PAH_DELETE_PHOTO_ALBUM,
    CONST_PAH_UPDATE_PHOTO_ALBUM,
    CONST_PAH_SET_PHOTO_ALBUM_NAME,
    CONST_PAH_QUERY_PHOTO_ALBUM,
    CONST_PAH_QUERY_HIDDEN_ALBUM,
    CONST_PAH_PHOTO_ALBUM_ADD_ASSET,
    CONST_PAH_PHOTO_ALBUM_REMOVE_ASSET,
    CONST_PAH_QUERY_PHOTO_MAP,
    CONST_PAH_RECOVER_PHOTOS,
    CONST_PAH_DELETE_PHOTOS,
    CONST_PAH_ORDER_ALBUM,
    CONST_PAH_COMMIT_EDIT_PHOTOS,
    CONST_PAH_REVERT_EDIT_PHOTOS,
    CONST_PAH_PORTRAIT_DISPLAY_LEVLE,
    CONST_PAH_PORTRAIT_IS_ME,
    CONST_PAH_PORTRAIT_ANAALBUM_ALBUM_NAME,
    CONST_PAH_PORTRAIT_MERGE_ALBUM,
    CONST_PAH_DISMISS_ASSET,
    CONST_PAH_PORTRAIT_ANAALBUM_COVER_URI,
    CONST_PAH_GROUP_ANAALBUM_DISMISS,
    CONST_PAH_GROUP_ANAALBUM_ALBUM_NAME,
    CONST_PAH_GROUP_ANAALBUM_COVER_URI,

    CONST_PAH_QUERY_ANA_PHOTO_ALBUM,
    CONST_PAH_QUERY_ANA_PHOTO_MAP,
    CONST_PAH_INSERT_ANA_PHOTO_ALBUM,
    CONST_PAH_UPDATE_ANA_PHOTO_ALBUM,
    CONST_PAH_INSERT_ANA_PHOTO_MAP,

    CONST_PAH_QUERY_ANA_OCR,
    CONST_PAH_QUERY_ANA_ATTS,
    CONST_PAH_QUERY_ANA_LABEL,
    CONST_PAH_QUERY_ANA_VIDEO_LABEL,
    CONST_PAH_QUERY_ANA_FACE,
    CONST_PAH_QUERY_ANA_FACE_TAG,
    CONST_PAH_QUERY_ANA_OBJECT,
    CONST_PAH_QUERY_ANA_RECOMMENDATION,
    CONST_PAH_QUERY_ANA_SEGMENTATION,
    CONST_PAH_QUERY_ANA_COMPOSITION,
    CONST_PAH_QUERY_ANA_HEAD,
    CONST_PAH_QUERY_ANA_POSE,
    CONST_PAH_STORE_FORM_MAP,
    CONST_PAH_REMOVE_FORM_MAP,
    CONST_PAH_QUERY_ANA_SAL,
    CONST_PAH_QUERY_ANA_ADDRESS,
    CONST_PAH_QUERY_GEO_PHOTOS,
    CONST_PAH_QUERY_HIGHLIGHT_COVER,
    CONST_PAH_QUERY_HIGHLIGHT_PLAY,
    CONST_PAH_QUERY_ANA_TOTAL,
    CONST_PAH_QUERY_MULTI_CROP,
    CONST_PAH_UPDATE_ANA_FACE,

    // PhotoAccessHelper moving photo
    CONST_PAH_MOVING_PHOTO_SCAN,

    // PhotoAccessHelper cloud enhancement
    CONST_PAH_CLOUD_ENHANCEMENT_ADD,
    CONST_PAH_CLOUD_ENHANCEMENT_PRIORITIZE,
    CONST_PAH_CLOUD_ENHANCEMENT_CANCEL,
    CONST_PAH_CLOUD_ENHANCEMENT_CANCEL_ALL,
    CONST_PAH_CLOUD_ENHANCEMENT_SYNC,
    CONST_PAH_CLOUD_ENHANCEMENT_QUERY,
    CONST_PAH_CLOUD_ENHANCEMENT_GET_PAIR,

    // mediatool operation constants
    CONST_TOOL_CREATE_PHOTO,
    CONST_TOOL_CREATE_AUDIO,
    CONST_TOOL_CLOSE_PHOTO,
    CONST_TOOL_CLOSE_AUDIO,
    CONST_TOOL_QUERY_PHOTO,
    CONST_TOOL_QUERY_AUDIO,
    CONST_TOOL_LIST_PHOTO,
    CONST_TOOL_LIST_AUDIO,
    CONST_TOOL_UPDATE_PHOTO,
    CONST_TOOL_UPDATE_AUDIO,
    CONST_TOOL_DELETE_PHOTO,
    CONST_TOOL_DELETE_AUDIO,

    // Miscellaneous operation constants
    CONST_LOG_MOVING_PHOTO,
    CONST_PAH_FINISH_REQUEST_PICTURE,

    CONST_MEDIALIBRARY_DIRECTORY_URI,
    CONST_MEDIALIBRARY_BUNDLEPERM_URI,

    CONST_MEDIALIBRARY_CHECK_URIPERM_URI,
    CONST_MEDIALIBRARY_GRANT_URIPERM_URI,

    CONST_MEDIALIBRARY_AUDIO_URI,
    CONST_MEDIALIBRARY_VIDEO_URI,
    CONST_MEDIALIBRARY_IMAGE_URI,
    CONST_MEDIALIBRARY_FILE_URI,
    CONST_MEDIALIBRARY_ALBUM_URI,
    CONST_MEDIALIBRARY_SMARTALBUM_CHANGE_URI,
    CONST_MEDIALIBRARY_DEVICE_URI,
    CONST_MEDIALIBRARY_SMART_URI,
    CONST_MEDIALIBRARY_REMOTEFILE_URI,
};

void CleanTestTables()
{
    vector<string> dropTableList = {
        PhotoColumn::PHOTOS_TABLE,
        CONST_MEDIALIBRARY_TABLE
    };
    for (auto &dropTable : dropTableList) {
        string dropSql = "DROP TABLE " + dropTable + ";";
        int32_t ret = g_rdbStore->ExecuteSql(dropSql);
        if (ret != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("Drop %{public}s table failed", dropTable.c_str());
            return;
        }
        MEDIA_DEBUG_LOG("Drop %{public}s table success", dropTable.c_str());
    }
}

void SetTables()
{
    vector<string> createTableSqlList = {
        PhotoUpgrade::CREATE_PHOTO_TABLE,
        CREATE_MEDIA_TABLE,
    };
    for (auto &createTableSql : createTableSqlList) {
        int32_t ret = g_rdbStore->ExecuteSql(createTableSql);
        if (ret != NativeRdb::E_OK) {
            MEDIA_ERR_LOG("Execute sql %{private}s failed", createTableSql.c_str());
            return;
        }
        MEDIA_DEBUG_LOG("Execute sql %{private}s success", createTableSql.c_str());
    }
}

void ClearAndRestart()
{
    if (!MediaLibraryUnitTestUtils::IsValid()) {
        MediaLibraryUnitTestUtils::Init();
    }

    system("rm -rf /storage/cloud/files/*");
    system("rm -rf /storage/cloud/files/.thumbs");
    system("rm -rf /storage/cloud/files/.editData");
    for (const auto &dir : TEST_ROOT_DIRS) {
        string ROOT_PATH = "/storage/cloud/100/files/";
        bool ret = MediaPureFileUtils::CreateDirectory(ROOT_PATH + dir + "/");
        CHECK_AND_PRINT_LOG(ret, "make %{public}s dir failed, ret=%{public}d", dir.c_str(), ret);
    }
    CleanTestTables();
    SetTables();
}

static inline MediaDataShareExtAbility Init()
{
    const std::unique_ptr<AbilityRuntime::Runtime> runtime;
    return {(*runtime)};
}

void MediaDatashareExtAbilityTest::SetUpTestCase(void)
{
    MediaLibraryUnitTestUtils::Init();
    g_rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start MediaLibraryPhotoOperationsTest failed, can not get rdbstore");
        exit(1);
    }
    SetTables();
    MEDIA_INFO_LOG("MediaLibraryManagerTest::SetUpTestCase:: Finish");
}

void MediaDatashareExtAbilityTest::TearDownTestCase(void)
{
    if (!MediaLibraryUnitTestUtils::IsValid()) {
        MediaLibraryUnitTestUtils::Init();
    }

    system("rm -rf /storage/cloud/files/*");
    ClearAndRestart();
    g_rdbStore = nullptr;
    MediaLibraryDataManager::GetInstance()->ClearMediaLibraryMgr();
    MEDIA_INFO_LOG("Clean is finish");
    MEDIA_ERR_LOG("TearDownTestCase finish");
}

// SetUp:Execute before each test case
void MediaDatashareExtAbilityTest::SetUp()
{
    if (g_rdbStore == nullptr) {
        MEDIA_ERR_LOG("Start MediaLibraryCloudAssetDownloadTest failed, can not get rdbstore");
        exit(1);
    }
    ClearAndRestart();
}

void MediaDatashareExtAbilityTest::TearDown(void) {}

struct PhotoResult {
    int64_t fileId;
    int32_t mediaType;
    string path;
    string displayName;
};

string ReturnUri(string uriType, string mainUri, string subUri = "")
{
    if (subUri.empty()) {
        return (uriType + "/" + mainUri);
    } else {
        return (uriType + "/" + mainUri + "/" + subUri);
    }
}

void InsertAsset(PhotoResult &result)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    EXPECT_NE(rdbStore, nullptr);

    NativeRdb::ValuesBucket valuesBucket;
    valuesBucket.PutInt(MediaColumn::MEDIA_TYPE, result.mediaType);
    valuesBucket.PutString(MediaColumn::MEDIA_NAME, result.displayName);
    valuesBucket.PutString(MediaColumn::MEDIA_FILE_PATH, result.path);

    int32_t ret = rdbStore->Insert(result.fileId, PhotoColumn::PHOTOS_TABLE, valuesBucket);
    EXPECT_EQ(ret, E_OK);
}

void InsertAssetWithOwner(int64_t &fileId, const string &displayName, const string &filePath,
    const string &ownerAppid)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    EXPECT_NE(rdbStore, nullptr);

    NativeRdb::ValuesBucket valuesBucket;
    valuesBucket.PutInt(MediaColumn::MEDIA_TYPE, static_cast<int32_t>(MEDIA_TYPE_IMAGE));
    valuesBucket.PutString(MediaColumn::MEDIA_NAME, displayName);
    valuesBucket.PutString(MediaColumn::MEDIA_FILE_PATH, filePath);
    valuesBucket.PutString(MediaColumn::MEDIA_OWNER_APPID, ownerAppid);

    int32_t ret = rdbStore->Insert(fileId, PhotoColumn::PHOTOS_TABLE, valuesBucket);
    EXPECT_EQ(ret, E_OK);
}

string QueryPhotoName(int64_t fileId)
{
    auto rs = g_rdbStore->QuerySql("SELECT " + MediaColumn::MEDIA_NAME + " FROM " +
        PhotoColumn::PHOTOS_TABLE + " WHERE " + MediaColumn::MEDIA_ID + " = ?",
        { to_string(fileId) });
    if (rs == nullptr || rs->GoToFirstRow() != E_OK) {
        return "";
    }
    string name;
    rs->GetString(0, name);
    return name;
}

static void SetupClientAppIdCache(const string &bundleName, const string &appId)
{
    int32_t uid = IPCSkeleton::GetCallingUid();
    auto bundleMgr = MediaLibraryBundleManager::GetInstance();
    bundleMgr->cacheList_.push_front(make_pair(uid, bundleName));
    bundleMgr->cacheMap_[uid] = bundleMgr->cacheList_.begin();

    BundleInfo info;
    info.bundleName = bundleName;
    info.appId = appId;
    PermissionUtils::bundleInfoList_.push_front(make_pair(uid, info));
    PermissionUtils::bundleInfoMap_[uid] = PermissionUtils::bundleInfoList_.begin();
}

static void ClearClientAppIdCache()
{
    MediaLibraryBundleManager::GetInstance()->Clear();
    PermissionUtils::ClearBundleInfoInCache();
}

static constexpr int32_t GRANT_URI_TEST_FILE_ID = 999;
static constexpr int64_t GRANT_URI_TEST_TARGET_TOKEN = 999999;
static const string GRANT_URI_TEST_BUNDLE = "com.example.grantperm";

static void SetupNonSystemCaller(const string &bundleName)
{
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);
    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken(bundleName, perms, false);
    SetupClientAppIdCache(bundleName, bundleName);
}

static void RestoreSystemCaller()
{
    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
}

static string MakeGrantUriPermissionUri()
{
    return string(CONST_MEDIALIBRARY_GRANT_URIPERM_URI) + "?" + CONST_OPRN_CREATE_COMPONENT + "=1";
}

static DataShare::DataShareValuesBucket MakeGrantUriPermissionBucket()
{
    DataShare::DataShareValuesBucket bucket;
    bucket.Put(AppUriPermissionColumn::FILE_ID, GRANT_URI_TEST_FILE_ID);
    bucket.Put(AppUriPermissionColumn::TARGET_TOKENID, GRANT_URI_TEST_TARGET_TOKEN);
    bucket.Put(AppUriPermissionColumn::URI_TYPE, AppUriPermissionColumn::URI_PHOTO);
    bucket.Put(AppUriPermissionColumn::PERMISSION_TYPE, AppUriPermissionColumn::PERMISSION_PERSIST_READ_WRITE);
    return bucket;
}

static DataShare::DataSharePredicates MakeGrantUriPermissionPredicates()
{
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(AppUriPermissionColumn::FILE_ID, GRANT_URI_TEST_FILE_ID);
    return predicates;
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_Insert_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Insert_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    Uri insertUri(CONST_URI_CREATE_FILE);
    DataShare::DataShareValuesBucket valuesBucket;
    string relativePath = "Pictures/";
    string displayName = "CreateAsset_Test_001.jpg";
    MediaType mediaType = MEDIA_TYPE_IMAGE;
    valuesBucket.Put(MediaColumn::MEDIA_TYPE, mediaType);
    valuesBucket.Put(MediaColumn::MEDIA_NAME, displayName);
    valuesBucket.Put(MediaColumn::MEDIA_FILE_PATH, relativePath);
    auto retVal = extension.Insert(insertUri, valuesBucket);
    EXPECT_EQ((retVal > 0), true);
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    Uri updateUri(CONST_CMAM_CLOUD_MEDIA_ASSET_TASK_START_FORCE);
    DataShare::DataSharePredicates predicates;
    DataShare::DataShareValuesBucket valuesBucket;
    auto ret = extension.Update(updateUri, predicates, valuesBucket);
    EXPECT_EQ((ret > 0), false);
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_002::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE), "UpdateTest_002.jpg", "Pictures/"};
    InsertAsset(photoAsset);

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    string updateDisplayName = "Modify_001.jpg";
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, updateDisplayName);

    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);
    auto ret = extension.Update(updateUri, predicates, valuesBucket);
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_Delete_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Delete_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE), "DeleteTest_001.jpg", "Pictures/"};
    InsertAsset(photoAsset);

    Uri deleteUri(CONST_PAH_TRASH_PHOTO);
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);
    auto ret = extension.Delete(deleteUri, predicates);
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_Query_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Query_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE), "QueryTest_001.jpg", "Pictures/"};
    InsertAsset(photoAsset);

    Uri queryUri(CONST_PAH_QUERY_PHOTO);
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);

    vector<string> columns = {MediaColumn::MEDIA_ID, MediaColumn::MEDIA_NAME};
    DataShare::DatashareBusinessError businessError;
    extension.Query(queryUri, predicates, columns, businessError);
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_GetType_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_GetType_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    Uri getTypeUri(CONST_CMAM_CLOUD_MEDIA_ASSET_TASK_STATUS_QUERY);
    string result = extension.GetType(getTypeUri);
    EXPECT_EQ(result, "");
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_RegisterObserver_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_RegisterObserver_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    Uri registerObserverUri(CONST_MEDIALIBRARY_IMAGE_URI);
    sptr<AAFwk::IDataAbilityObserver> dataObserver;
    bool ret = extension.RegisterObserver(registerObserverUri, dataObserver);
    EXPECT_EQ(dataObserver, nullptr);

    ret = extension.UnregisterObserver(registerObserverUri, dataObserver);
    EXPECT_EQ(dataObserver, nullptr);
}

HWTEST_F(MediaDatashareExtAbilityTest, Extension_NotifyChange_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_NotifyChange_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    bool ret = false;
    for (int i = 0; i < EXTENSION_URI_LISTS.size(); i++) {
        Uri notifyChangeUri(EXTENSION_URI_LISTS[i]);
        ret = extension.NotifyChange(notifyChangeUri);
    }
    EXPECT_EQ(ret, true);
}

HWTEST_F(MediaDatashareExtAbilityTest, DataManager_Update_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("DataManager_Update_001::Start");
    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE), "UpdateTest_002.jpg", "Pictures/"};
    InsertAsset(photoAsset);

    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);
    DataShare::DataShareValuesBucket dataShareValue;
    for (int i = 0; i < EXTENSION_URI_LISTS.size(); i++) {
        Uri uri(EXTENSION_URI_LISTS[i]);
        MediaLibraryCommand cmd(uri);
        auto updateRet = MediaLibraryDataManager::GetInstance()->Update(cmd, dataShareValue, predicates);
        EXPECT_LT(updateRet, 2);
        this_thread::sleep_for(chrono::milliseconds(SLEEP_FOR_FIFTY_MS));
    }
    MEDIA_INFO_LOG("DataManager_Update_001::End");
}

HWTEST_F(MediaDatashareExtAbilityTest, DataManager_Query_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("DataManager_Query_001::Start");
    int err = 0;
    vector<string> columns = {MediaColumn::MEDIA_ID, MediaColumn::MEDIA_NAME};
    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE), "UpdateTest_002.jpg", "Pictures/"};
    InsertAsset(photoAsset);

    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);
    for (int i = 0; i < EXTENSION_URI_LISTS.size(); i++) {
        if (EXTENSION_URI_LISTS[i] == CONST_PAH_PROCESS_IMAGE ||
            EXTENSION_URI_LISTS[i] == CONST_PAH_REMOVE_MSC_TASK) {
            continue;
        }
        Uri uri(EXTENSION_URI_LISTS[i]);
        MediaLibraryCommand cmd(uri);
        auto queryRet = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, err);
        this_thread::sleep_for(chrono::milliseconds(SLEEP_FOR_FIFTY_MS));
    }
    EXPECT_LT(err, 2);
    MEDIA_INFO_LOG("DataManager_Query_001::End");
}

HWTEST_F(MediaDatashareExtAbilityTest, DataManager_Delete_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("DataManager_Delete_001::Start");
    vector<string> columns = {MediaColumn::MEDIA_ID, MediaColumn::MEDIA_NAME};
    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE), "UpdateTest_002.jpg", "Pictures/"};
    InsertAsset(photoAsset);

    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);
    for (int i = 0; i < EXTENSION_URI_LISTS.size(); i++) {
        Uri uri(EXTENSION_URI_LISTS[i]);
        MediaLibraryCommand cmd(uri);
        auto deleteRet = MediaLibraryDataManager::GetInstance()->Delete(cmd, predicates);
        EXPECT_LE(deleteRet, 2);
        this_thread::sleep_for(chrono::milliseconds(SLEEP_FOR_FIFTY_MS));
    }
    MEDIA_INFO_LOG("DataManager_Delete_001::End");
}

HWTEST_F(MediaDatashareExtAbilityTest, DataManager_GetType_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("DataManager_GetType_001::Start");
    string result;
    for (int i = 0; i < EXTENSION_URI_LISTS.size(); i++) {
        Uri uri(EXTENSION_URI_LISTS[i]);
        result = MediaLibraryDataManager::GetInstance()->GetType(uri);
        this_thread::sleep_for(chrono::milliseconds(SLEEP_FOR_FIFTY_MS));
    }
    EXPECT_EQ(result, "");
    MEDIA_INFO_LOG("DataManager_GetType_001::End");
}

HWTEST_F(MediaDatashareExtAbilityTest, DataManager_RegisterObserver_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("DataManager_RegisterObserver_001::Start");
    sptr<AAFwk::IDataAbilityObserver> dataObserver;
    auto extension = Init();
    bool ret = false;
    for (int i = 0; i < EXTENSION_URI_LISTS.size(); i++) {
        Uri uri(EXTENSION_URI_LISTS[i]);
        ret = extension.RegisterObserver(uri, dataObserver);
        this_thread::sleep_for(chrono::milliseconds(SLEEP_FOR_FIFTY_MS));
    }
    EXPECT_EQ(dataObserver, nullptr);
    MEDIA_INFO_LOG("DataManager_RegisterObserver_001::End");
}

HWTEST_F(MediaDatashareExtAbilityTest, DataManager_UpgradeUtils_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("DataManager_UpgradeUtils_001::Start");
    const  string prefPath = "/data/local/tmp/rdb_upgrade_events_ut001.xml";
    remove(prefPath.c_str);
    bool ret = RdbUpgradeUtils::HasUpgraded(0, true, prefPath);
    EXPECT_EQ(ret, false);
    RdbUpgradeUtils::SetUpgradeStatus(0, true, prefPath);
    ret = RdbUpgradeUtils::HasUpgraded(0, true, prefPath);
    EXPECT_EQ(ret, false);
    RdbUpgradeUtils::SetUpgradeStatus(VERSION_FIX_DB_UPGRADE_TO_API20, true, prefPath);
    ret = RdbUpgradeUtils::HasUpgraded(VERSION_FIX_DB_UPGRADE_TO_API20, true, prefPath);
    EXPECT_EQ(ret, true);
    RdbUpgradeUtils::HasUpgraded(VERSION_FIX_DB_UPGRADE_TO_API20, false, prefPath);
    EXPECT_EQ(ret, false);
    RdbUpgradeUtils::SetUpgradeStatus(VERSION_FIX_DB_UPGRADE_TO_API20, false, prefPath);
    ret = RdbUpgradeUtils::HasUpgraded(VERSION_FIX_DB_UPGRADE_TO_API20, true, prefPath);
    EXPECT_EQ(ret, true);
    ret = RdbUpgradeUtils::HasUpgraded(VERSION_FIX_DB_UPGRADE_TO_API20, true, "");
    EXPECT_EQ(ret, false);
    MEDIA_INFO_LOG("DataManager_UpgradeUtils_001::End");
}
 
HWTEST_F(MediaDatashareExtAbilityTest, DataManager_UpgradeUtils_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("DataManager_UpgradeUtils_002::Start");
    bool ret = RdbUpgradeUtils::HasUpgraded(0, true);
    EXPECT_EQ(ret, false);
    RdbUpgradeUtils::SetUpgradeStatus(0, true);
    RdbUpgradeUtils::SetUpgradeStatus(VERSION_FIX_DB_UPGRADE_TO_API20, true);
    MEDIA_INFO_LOG("DataManager_UpgradeUtils_002::End");
}

/**
 * @tc.name: Extension_OpenFile_001
 * @tc.desc: Test OpenFile with an unauthorized URI, verify permission check rejects
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_OpenFile_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_OpenFile_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    // Construct a photo URI without proper permission, OpenFile should return error
    string openUriStr =
        "file://media/Photo/16/IMG_1784015971_000/IMG_20260629_233527.mp4?api_version=10&time_pending=0";
    
    Uri openUri(openUriStr);
    int32_t ret = extension.OpenFile(openUri, "r");
    EXPECT_LT(ret, 0);
    MEDIA_INFO_LOG("Extension_OpenFile_001::End, ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_OpenFile_004
 * @tc.desc: Test OpenFile with Photo cache URI, verify SetOperationObjectFromUri
 *           sets FILESYSTEM_PHOTO for cache URIs
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_OpenFile_004, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_OpenFile_004::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    // PHOTO_CACHE_URI_PREFIX based URI should be recognized as FILESYSTEM_PHOTO
    string openUriStr = PhotoColumn::PHOTO_CACHE_URI_PREFIX + "cache_test.jpg";
    Uri openUri(openUriStr);
    int32_t ret = extension.OpenFile(openUri, "r");
    // Cache file does not exist on disk, so read-only open returns error
    EXPECT_LT(ret, 0);
    MEDIA_INFO_LOG("Extension_OpenFile_004::End, ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_OpenFile_005
 * @tc.desc: Test OpenFile end-to-end with a valid photo asset
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_OpenFile_005, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_OpenFile_005::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    // Insert a photo asset into DB first
    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE),
        "Pictures/OpenFileTest_005.jpg", "OpenFileTest_005.jpg"};
    InsertAsset(photoAsset);
    EXPECT_GT(photoAsset.fileId, 0);

    // Build URI from inserted asset and try to open
    string openUriStr = PhotoColumn::PHOTO_URI_PREFIX + to_string(photoAsset.fileId);
    Uri openUri(openUriStr);
    int32_t ret = extension.OpenFile(openUri, "r");
    EXPECT_EQ(ret, E_HAS_FS_ERROR);
    EXPECT_EQ(QueryPhotoName(photoAsset.fileId), "OpenFileTest_005.jpg");
    // Permission denied or file not on disk, but should not crash
    MEDIA_INFO_LOG("Extension_OpenFile_005::End ret=%{public}d", ret);
}

/**
 * @tc.name: Update_OrInjectionAttack_WrappedVsUnwrapped_001
 * @tc.desc: Test UPDATE with OR injection attack, comparing wrapped (with fix) vs unwrapped (without fix).
 *           Attack: file_id = <victimId> OR file_id = -1 (targeting victim's asset with non-existent id)
 *           Wrapped (with fix): (file_id = ? OR file_id = ?) AND owner_appid = ?
 *             = (file_id = victimId OR file_id = -1) AND owner_appid = attacker
 *             = (true OR false) AND owner_appid = attacker
 *             = owner_appid = attacker → victim's asset doesn't match → 0 rows changed
 *           Unwrapped (without fix): file_id = ? OR file_id = ? AND owner_appid = ?
 *             = file_id = victimId OR (file_id = -1 AND owner_appid = attacker)
 *             = file_id = victimId OR false
 *             = file_id = victimId → victim's asset matches → 1 row changed (attack succeeds)
 *           Verify the two return different changed row counts (攻击前后，应该返回不同的值).
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Update_OrInjectionAttack_WrappedVsUnwrapped_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Update_OrInjectionAttack_WrappedVsUnwrapped_001::Start");
    const string attackerAppid = "com.attacker.appid";
    const string victimAppid = "com.victim.appid";

    int64_t attackerFileId = -1;
    int64_t victimFileId = -1;
    InsertAssetWithOwner(attackerFileId, "AttackerAsset_001.jpg",
        "Pictures/AttackerAsset_001.jpg", attackerAppid);
    InsertAssetWithOwner(victimFileId, "VictimAsset_001.jpg",
        "Pictures/VictimAsset_001.jpg", victimAppid);
    EXPECT_GT(attackerFileId, 0);
    EXPECT_GT(victimFileId, 0);

    string victimIdStr = to_string(victimFileId);

    // --- Wrapped UPDATE (with fix): 0 rows changed ---
    NativeRdb::ValuesBucket wrappedValues;
    wrappedValues.PutString(MediaColumn::MEDIA_NAME, "WrappedHacked_001.jpg");
    string wrappedWhere = "(" + MediaColumn::MEDIA_ID + " = ? OR " + MediaColumn::MEDIA_ID +
        " = ?) AND " + MediaColumn::MEDIA_OWNER_APPID + " = ?";
    vector<string> wrappedArgs = { victimIdStr, "-1", attackerAppid };
    int wrappedChangedRows = 0;
    int wrappedRet = g_rdbStore->Update(wrappedChangedRows, PhotoColumn::PHOTOS_TABLE,
        wrappedValues, wrappedWhere, wrappedArgs);
    EXPECT_EQ(wrappedRet, E_OK);
    EXPECT_EQ(wrappedChangedRows, 0);

    // --- Unwrapped UPDATE (without fix): 1 row changed (attack succeeds) ---
    NativeRdb::ValuesBucket unwrappedValues;
    unwrappedValues.PutString(MediaColumn::MEDIA_NAME, "UnwrappedHacked_001.jpg");
    string unwrappedWhere = MediaColumn::MEDIA_ID + " = ? OR " + MediaColumn::MEDIA_ID +
        " = ? AND " + MediaColumn::MEDIA_OWNER_APPID + " = ?";
    vector<string> unwrappedArgs = { victimIdStr, "-1", attackerAppid };
    int unwrappedChangedRows = 0;
    int unwrappedRet = g_rdbStore->Update(unwrappedChangedRows, PhotoColumn::PHOTOS_TABLE,
        unwrappedValues, unwrappedWhere, unwrappedArgs);
    EXPECT_EQ(unwrappedRet, E_OK);
    EXPECT_EQ(unwrappedChangedRows, 1);

    // Verify the two return different values (攻击前后，应该返回不同的值)
    EXPECT_NE(wrappedChangedRows, unwrappedChangedRows);
    MEDIA_INFO_LOG("Update_OrInjectionAttack_WrappedVsUnwrapped_001::End wrapped=%{public}d unwrapped=%{public}d",
        wrappedChangedRows, unwrappedChangedRows);
}

/**
 * @tc.name: Extension_Update_OrInjectionAttack_001
 * @tc.desc: Test MediaDataShareExtAbility::Update with OR injection attack predicate.
 *           Without write permission, AddOwnerCheck wraps predicates with owner_appid check.
 *           Verify that the OR injection attack cannot bypass the owner check:
 *           both normal and attack predicates return E_PERMISSION_DENIED.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OrInjectionAttack_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OrInjectionAttack_001::Start");
    auto extension = Init();
    extension.InitPermissionHandler();

    struct PhotoResult photoAsset = { -1, static_cast<int32_t>(MEDIA_TYPE_IMAGE),
        "UpdateAttackTest_001.jpg", "Pictures/" };
    InsertAsset(photoAsset);

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "ModifiedAttackTest_001.jpg");

    // Normal predicate (no attack)
    DataShare::DataSharePredicates normalPredicates;
    normalPredicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);
    int normalRet = extension.Update(updateUri, normalPredicates, valuesBucket);
    EXPECT_EQ(normalRet, E_PERMISSION_DENIED);

    // OR injection attack predicate: fileId = <validId> OR fileId = -1
    DataShare::DataSharePredicates attackPredicates;
    attackPredicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId)
        .Or().EqualTo(MediaColumn::MEDIA_ID, -1);
    int attackRet = extension.Update(updateUri, attackPredicates, valuesBucket);
    EXPECT_EQ(attackRet, E_PERMISSION_DENIED);

    // The attack must not produce a different (successful) result
    EXPECT_EQ(normalRet, attackRet);
    MEDIA_INFO_LOG("Extension_Update_OrInjectionAttack_001::End normal=%{public}d attack=%{public}d",
        normalRet, attackRet);
}

/**
 * @tc.name: Update_WhereClause_OrInjection_WrappedVsUnwrapped_001
 * @tc.desc: Test UPDATE with OR injection via WhereClause path, comparing wrapped vs unwrapped.
 *           DataSharePredicates supports SetWhereClause independently from chain API.
 *           Wrapped: (file_id = ? OR file_id = ?) AND owner_appid = ? → 0 rows changed
 *           Unwrapped: file_id = ? OR file_id = ? AND owner_appid = ? → 1 row changed (attack succeeds)
 *           Verify the two return different values (攻击前后，应该返回不同的值).
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Update_WhereClause_OrInjection_WrappedVsUnwrapped_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Update_WhereClause_OrInjection_WrappedVsUnwrapped_001::Start");
    const string attackerAppid = "com.attacker.appid";
    const string victimAppid = "com.victim.appid";

    int64_t attackerFileId = -1;
    int64_t victimFileId = -1;
    InsertAssetWithOwner(attackerFileId, "AttackerAsset_002.jpg",
        "Pictures/AttackerAsset_002.jpg", attackerAppid);
    InsertAssetWithOwner(victimFileId, "VictimAsset_002.jpg",
        "Pictures/VictimAsset_002.jpg", victimAppid);
    EXPECT_GT(attackerFileId, 0);
    EXPECT_GT(victimFileId, 0);

    string victimIdStr = to_string(victimFileId);

    // --- Wrapped WhereClause (with fix): 0 rows changed ---
    NativeRdb::ValuesBucket wrappedValues;
    wrappedValues.PutString(MediaColumn::MEDIA_NAME, "WrappedHacked_002.jpg");
    string wrappedWhere = "(" + MediaColumn::MEDIA_ID + " = ? OR " + MediaColumn::MEDIA_ID +
        " = ?) AND " + MediaColumn::MEDIA_OWNER_APPID + " = ?";
    vector<string> wrappedArgs = { victimIdStr, "-1", attackerAppid };
    int wrappedChangedRows = 0;
    int wrappedRet = g_rdbStore->Update(wrappedChangedRows, PhotoColumn::PHOTOS_TABLE,
        wrappedValues, wrappedWhere, wrappedArgs);
    EXPECT_EQ(wrappedRet, E_OK);
    EXPECT_EQ(wrappedChangedRows, 0);

    // --- Unwrapped WhereClause (without fix): 1 row changed (attack succeeds) ---
    NativeRdb::ValuesBucket unwrappedValues;
    unwrappedValues.PutString(MediaColumn::MEDIA_NAME, "UnwrappedHacked_002.jpg");
    string unwrappedWhere = MediaColumn::MEDIA_ID + " = ? OR " + MediaColumn::MEDIA_ID +
        " = ? AND " + MediaColumn::MEDIA_OWNER_APPID + " = ?";
    vector<string> unwrappedArgs = { victimIdStr, "-1", attackerAppid };
    int unwrappedChangedRows = 0;
    int unwrappedRet = g_rdbStore->Update(unwrappedChangedRows, PhotoColumn::PHOTOS_TABLE,
        unwrappedValues, unwrappedWhere, unwrappedArgs);
    EXPECT_EQ(unwrappedRet, E_OK);
    EXPECT_EQ(unwrappedChangedRows, 1);

    EXPECT_NE(wrappedChangedRows, unwrappedChangedRows);
    MEDIA_INFO_LOG("Update_WhereClause_OrInjection_WrappedVsUnwrapped_001::End wrapped=%{public}d unwrapped=%{public}d",
        wrappedChangedRows, unwrappedChangedRows);
}

/**
 * @tc.name: Extension_Update_OwnerCheck_OrInjection_E2E_001
 * @tc.desc: End-to-end test: mock HAP token without write permission → permission check fails →
 *           AddOwnerCheck → WrapPredicatesWithOwnerCheck wraps predicates →
 *           MediaLibraryDataManager::Update executes wrapped SQL →
 *           verify OR injection attack is blocked (victim asset not modified).
 *           This is the only test that actually exercises WrapPredicatesWithOwnerCheck through the full path.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OwnerCheck_OrInjection_E2E_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OrInjection_E2E_001::Start");
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);

    const string attackerAppid = "com.attacker.e2e";
    int64_t victimFileId = -1;
    int64_t attackerFileId = -1;
    InsertAssetWithOwner(attackerFileId, "E2E_Attacker_001.jpg",
        "Pictures/E2E_Attacker_001.jpg", attackerAppid);
    InsertAssetWithOwner(victimFileId, "E2E_Victim_001.jpg",
        "Pictures/E2E_Victim_001.jpg", "com.victim.e2e");
    EXPECT_GT(attackerFileId, 0);
    EXPECT_GT(victimFileId, 0);
    EXPECT_EQ(QueryPhotoName(victimFileId), "E2E_Victim_001.jpg");

    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken("com.attacker.e2e", perms, false);
    auto extension = Init();
    extension.InitPermissionHandler();
    SetupClientAppIdCache(attackerAppid, attackerAppid);

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "E2E_Hacked_001.jpg");
    DataShare::DataSharePredicates attackPredicates;
    attackPredicates.EqualTo(MediaColumn::MEDIA_ID, victimFileId)
        .Or().EqualTo(MediaColumn::MEDIA_ID, -1);
    int ret = extension.Update(updateUri, attackPredicates, valuesBucket);

    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
    EXPECT_EQ(QueryPhotoName(victimFileId), "E2E_Victim_001.jpg");
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OrInjection_E2E_001::End ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_Update_OwnerCheck_OwnAsset_Allowed_001
 * @tc.desc: Caller without write permission updates its own asset → CheckAssetOwnerOrReject
 *           returns true (owner matches) → AddOwnerCheck wraps predicate → Update succeeds.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OwnerCheck_OwnAsset_Allowed_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OwnAsset_Allowed_001::Start");
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);

    const string callerAppid = "com.owner.check.allowed";
    int64_t fileId = -1;
    InsertAssetWithOwner(fileId, "OwnerCheck_Allowed_001.jpg",
        "Pictures/OwnerCheck_Allowed_001.jpg", callerAppid);
    EXPECT_GT(fileId, 0);
    EXPECT_EQ(QueryPhotoName(fileId), "OwnerCheck_Allowed_001.jpg");

    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken(callerAppid, perms, false);
    auto extension = Init();
    extension.InitPermissionHandler();
    SetupClientAppIdCache(callerAppid, callerAppid);

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "OwnerCheck_Allowed_Renamed_001.jpg");
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    int ret = extension.Update(updateUri, predicates, valuesBucket);

    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
    EXPECT_EQ(QueryPhotoName(fileId), "OwnerCheck_Allowed_Renamed_001.jpg");
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OwnAsset_Allowed_001::End ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_Update_OwnerCheck_OtherAsset_Denied_001
 * @tc.desc: Caller without write permission tries to update another user's asset →
 *           CheckAssetOwnerOrReject returns false (owner mismatch) → Update denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OwnerCheck_OtherAsset_Denied_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OtherAsset_Denied_001::Start");
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);

    const string victimAppid = "com.victim.other";
    const string attackerAppid = "com.attacker.other";
    int64_t victimFileId = -1;
    InsertAssetWithOwner(victimFileId, "OwnerCheck_Denied_Victim_001.jpg",
        "Pictures/OwnerCheck_Denied_Victim_001.jpg", victimAppid);
    EXPECT_GT(victimFileId, 0);
    EXPECT_EQ(QueryPhotoName(victimFileId), "OwnerCheck_Denied_Victim_001.jpg");

    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken(attackerAppid, perms, false);
    auto extension = Init();
    extension.InitPermissionHandler();
    SetupClientAppIdCache(attackerAppid, attackerAppid);

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "OwnerCheck_Denied_Hacked_001.jpg");
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, victimFileId);
    int ret = extension.Update(updateUri, predicates, valuesBucket);

    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
    EXPECT_EQ(QueryPhotoName(victimFileId), "OwnerCheck_Denied_Victim_001.jpg");
    EXPECT_NE(ret, E_OK);
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OtherAsset_Denied_001::End ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_Update_OwnerCheck_NoOwnerAsset_Denied_001
 * @tc.desc: Caller without write permission tries to update an asset with empty owner_appid →
 *           CheckAssetOwnerOrReject returns false (owner empty) → Update denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OwnerCheck_NoOwnerAsset_Denied_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_NoOwnerAsset_Denied_001::Start");
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);

    struct PhotoResult photoAsset = {-1, static_cast<int32_t>(MEDIA_TYPE_IMAGE),
        "Pictures/OwnerCheck_NoOwner_001.jpg", "OwnerCheck_NoOwner_001.jpg"};
    InsertAsset(photoAsset);
    EXPECT_GT(photoAsset.fileId, 0);

    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken("com.attacker.noowner", perms, false);
    auto extension = Init();
    extension.InitPermissionHandler();
    SetupClientAppIdCache("com.attacker.noowner", "com.attacker.noowner");

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "OwnerCheck_NoOwner_Hacked_001.jpg");
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, photoAsset.fileId);
    int ret = extension.Update(updateUri, predicates, valuesBucket);

    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
    EXPECT_EQ(QueryPhotoName(photoAsset.fileId), "OwnerCheck_NoOwner_001.jpg");
    EXPECT_NE(ret, E_OK);
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_NoOwnerAsset_Denied_001::End ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_Update_OwnerCheck_FileIdInValueBucket_001
 * @tc.desc: Caller without write permission updates its own asset, but the fileId is provided
 *           via the value bucket's MEDIA_DATA_DB_ID field → GetPhysicalFileIdFromOwnerCheck
 *           resolves the fileId from the value bucket (priority: id > uri > uri segment).
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OwnerCheck_FileIdInValueBucket_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_FileIdInValueBucket_001::Start");
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);

    const string callerAppid = "com.owner.valuebucket";
    int64_t fileId = -1;
    InsertAssetWithOwner(fileId, "OwnerCheck_ValueBucket_001.jpg",
        "Pictures/OwnerCheck_ValueBucket_001.jpg", callerAppid);
    EXPECT_GT(fileId, 0);

    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken(callerAppid, perms, false);
    auto extension = Init();
    extension.InitPermissionHandler();
    SetupClientAppIdCache(callerAppid, callerAppid);

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "OwnerCheck_ValueBucket_Renamed_001.jpg");
    valuesBucket.Put(MediaColumn::MEDIA_ID, static_cast<int32_t>(fileId));
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    int ret = extension.Update(updateUri, predicates, valuesBucket);

    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(QueryPhotoName(fileId), "OwnerCheck_ValueBucket_001.jpg");
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_FileIdInValueBucket_001::End ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_Update_OwnerCheck_UriInValueBucket_001
 * @tc.desc: Caller without write permission updates its own asset, but the fileId is provided
 *           via the value bucket's MEDIA_DATA_DB_URI field → GetPhysicalFileIdFromOwnerCheck
 *           resolves the fileId from the uri in the value bucket (priority: id > uri > uri segment).
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OwnerCheck_UriInValueBucket_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_UriInValueBucket_001::Start");
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);

    const string callerAppid = "com.owner.uriinvalue";
    int64_t fileId = -1;
    InsertAssetWithOwner(fileId, "OwnerCheck_UriInValue_001.jpg",
        "Pictures/OwnerCheck_UriInValue_001.jpg", callerAppid);
    EXPECT_GT(fileId, 0);

    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken(callerAppid, perms, false);
    auto extension = Init();
    extension.InitPermissionHandler();
    SetupClientAppIdCache(callerAppid, callerAppid);

    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    string assetUri = "file://media/Photo/" + to_string(fileId) +
        "/IMG_ownercheck_uriinvalue/OwnerCheck_UriInValue_001.jpg";
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "OwnerCheck_UriInValue_Renamed_001.jpg");
    valuesBucket.Put(CONST_MEDIA_DATA_DB_URI, assetUri);
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, fileId);
    int ret = extension.Update(updateUri, predicates, valuesBucket);

    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
    EXPECT_NE(ret, E_OK);
    EXPECT_EQ(QueryPhotoName(fileId), "OwnerCheck_UriInValue_001.jpg");
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_UriInValueBucket_001::End ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_Update_OwnerCheck_OtherAsset_WithUriInValue_Denied_001
 * @tc.desc: Caller without write permission provides another user's asset uri in the value bucket's
 *           MEDIA_DATA_DB_URI field → GetPhysicalFileIdFromOwnerCheck resolves victim's fileId →
 *           CheckAssetOwnerOrReject returns false (owner mismatch) → Update denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Update_OwnerCheck_OtherAsset_WithUriInValue_Denied_001,
    TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OtherAsset_WithUriInValue_Denied_001::Start");
    g_shellToken = IPCSkeleton::GetSelfTokenID();
    MediaLibraryMockTokenUtils::RestoreShellToken(g_shellToken);

    const string victimAppid = "com.victim.uriinvalue";
    const string attackerAppid = "com.attacker.uriinvalue";
    int64_t victimFileId = -1;
    InsertAssetWithOwner(victimFileId, "OwnerCheck_UriValue_Victim_001.jpg",
        "Pictures/OwnerCheck_UriValue_Victim_001.jpg", victimAppid);
    EXPECT_GT(victimFileId, 0);
    EXPECT_EQ(QueryPhotoName(victimFileId), "OwnerCheck_UriValue_Victim_001.jpg");

    vector<string> perms;
    g_mockToken = new MediaLibraryMockHapToken(attackerAppid, perms, false);
    auto extension = Init();
    extension.InitPermissionHandler();
    SetupClientAppIdCache(attackerAppid, attackerAppid);

    string victimUri = "file://media/Photo/" + to_string(victimFileId) +
        "/IMG_ownercheck_urivalue/OwnerCheck_UriValue_Victim_001.jpg";
    Uri updateUri(CONST_PAH_UPDATE_PHOTO);
    DataShare::DataShareValuesBucket valuesBucket;
    valuesBucket.Put(MediaColumn::MEDIA_NAME, "OwnerCheck_UriValue_Hacked_001.jpg");
    valuesBucket.Put(CONST_MEDIA_DATA_DB_URI, victimUri);
    DataShare::DataSharePredicates predicates;
    predicates.EqualTo(MediaColumn::MEDIA_ID, victimFileId);
    int ret = extension.Update(updateUri, predicates, valuesBucket);

    delete g_mockToken;
    g_mockToken = nullptr;
    SetSelfTokenID(g_shellToken);
    ClearClientAppIdCache();
    EXPECT_EQ(QueryPhotoName(victimFileId), "OwnerCheck_UriValue_Victim_001.jpg");
    EXPECT_NE(ret, E_OK);
    MEDIA_INFO_LOG("Extension_Update_OwnerCheck_OtherAsset_WithUriInValue_Denied_001::End ret=%{public}d", ret);
}

/**
 * @tc.name: Extension_GrantUriPermission_Insert_NonSystemApp_Denied_001
 * @tc.desc: Non-system-app caller Insert on grant-uri-permission URI is denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_GrantUriPermission_Insert_NonSystemApp_Denied_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_GrantUriPermission_Insert_NonSystemApp_Denied_001::Start");
    SetupNonSystemCaller(GRANT_URI_TEST_BUNDLE);
    auto extension = Init();
    extension.InitPermissionHandler();
    Uri grantUri(MakeGrantUriPermissionUri());
    int ret = extension.Insert(grantUri, MakeGrantUriPermissionBucket());
    RestoreSystemCaller();
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
    MEDIA_INFO_LOG("Extension_GrantUriPermission_Insert_NonSystemApp_Denied_001::End");
}

/**
 * @tc.name: Extension_GrantUriPermission_InsertExt_NonSystemApp_Denied_001
 * @tc.desc: Non-system-app caller InsertExt on grant-uri-permission URI is denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_GrantUriPermission_InsertExt_NonSystemApp_Denied_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_GrantUriPermission_InsertExt_NonSystemApp_Denied_001::Start");
    SetupNonSystemCaller(GRANT_URI_TEST_BUNDLE);
    auto extension = Init();
    extension.InitPermissionHandler();
    Uri grantUri(MakeGrantUriPermissionUri());
    string result;
    int ret = extension.InsertExt(grantUri, MakeGrantUriPermissionBucket(), result);
    RestoreSystemCaller();
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
    MEDIA_INFO_LOG("Extension_GrantUriPermission_InsertExt_NonSystemApp_Denied_001::End");
}

/**
 * @tc.name: Extension_GrantUriPermission_Update_NonSystemApp_Denied_001
 * @tc.desc: Non-system-app caller Update on grant-uri-permission URI is denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_GrantUriPermission_Update_NonSystemApp_Denied_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_GrantUriPermission_Update_NonSystemApp_Denied_001::Start");
    SetupNonSystemCaller(GRANT_URI_TEST_BUNDLE);
    auto extension = Init();
    extension.InitPermissionHandler();
    Uri grantUri(MakeGrantUriPermissionUri());
    int ret = extension.Update(grantUri, MakeGrantUriPermissionPredicates(), MakeGrantUriPermissionBucket());
    RestoreSystemCaller();
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
    MEDIA_INFO_LOG("Extension_GrantUriPermission_Update_NonSystemApp_Denied_001::End");
}

/**
 * @tc.name: Extension_GrantUriPermission_Delete_NonSystemApp_Denied_001
 * @tc.desc: Non-system-app caller Delete on grant-uri-permission URI is denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_GrantUriPermission_Delete_NonSystemApp_Denied_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_GrantUriPermission_Delete_NonSystemApp_Denied_001::Start");
    SetupNonSystemCaller(GRANT_URI_TEST_BUNDLE);
    auto extension = Init();
    extension.InitPermissionHandler();
    Uri grantUri(MakeGrantUriPermissionUri());
    int ret = extension.Delete(grantUri, MakeGrantUriPermissionPredicates());
    RestoreSystemCaller();
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
    MEDIA_INFO_LOG("Extension_GrantUriPermission_Delete_NonSystemApp_Denied_001::End");
}

/**
 * @tc.name: Extension_GrantUriPermission_BatchInsert_NonSystemApp_Denied_001
 * @tc.desc: Non-system-app caller BatchInsert on grant-uri-permission URI is denied.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_GrantUriPermission_BatchInsert_NonSystemApp_Denied_001,
    TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_GrantUriPermission_BatchInsert_NonSystemApp_Denied_001::Start");
    SetupNonSystemCaller(GRANT_URI_TEST_BUNDLE);
    auto extension = Init();
    extension.InitPermissionHandler();
    Uri grantUri(MakeGrantUriPermissionUri());
    vector<DataShare::DataShareValuesBucket> values = { MakeGrantUriPermissionBucket() };
    int ret = extension.BatchInsert(grantUri, values);
    RestoreSystemCaller();
    EXPECT_EQ(ret, E_PERMISSION_DENIED);
    MEDIA_INFO_LOG("Extension_GrantUriPermission_BatchInsert_NonSystemApp_Denied_001::End");
}

/**
 * @tc.name: Extension_Query_OrderByEmptyParams_001
 * @tc.desc: ORDER_BY_ASC with empty singleParams via CONST_UFM_GET_INDEX (empty albumId);
 *           AppendValidOrderClause skips the item and Query returns nullptr.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Query_OrderByEmptyParams_001, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_001::Start");
    // Construct an ORDER_BY_ASC operation item WITHOUT parameters (empty singleParams)
    DataShare::OperationItem orderByItem{};
    orderByItem.operation = DataShare::OperationType::ORDER_BY_ASC;
    std::vector<DataShare::OperationItem> ops = { orderByItem };
    DataShare::DataSharePredicates predicates(ops);

    // Insert a photo asset to obtain a realistic photoId
    struct PhotoResult photoAsset = { -1, static_cast<int32_t>(MEDIA_TYPE_IMAGE),
        "Pictures/OrderByEmpty_001.jpg", "OrderByEmpty_001.jpg" };
    InsertAsset(photoAsset);

    // CONST_UFM_GET_INDEX with empty albumId routes to HandleIndexOfUri, then AppendValidOrderClause
    Uri queryUri(CONST_UFM_GET_INDEX);
    MediaLibraryCommand cmd(queryUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    // columns = {photoId, albumId}; empty albumId selects the HandleAlbumIndexOfUri path
    vector<string> columns = { to_string(photoAsset.fileId), "" };
    int errCode = 0;
    auto result = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    EXPECT_EQ(result, nullptr);
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_001::End errCode=%{public}d", errCode);
}

/**
 * @tc.name: Extension_Query_OrderByEmptyParams_002
 * @tc.desc: ORDER_BY_DESC with empty singleParams via CONST_UFM_GET_INDEX (non-empty albumId);
 *           GetValidOrderClause skips the item and Query returns nullptr.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Query_OrderByEmptyParams_002, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_002::Start");
    // Construct an ORDER_BY_DESC operation item WITHOUT parameters (empty singleParams)
    DataShare::OperationItem orderByItem{};
    orderByItem.operation = DataShare::OperationType::ORDER_BY_DESC;
    std::vector<DataShare::OperationItem> ops = { orderByItem };
    DataShare::DataSharePredicates predicates(ops);

    // Insert a photo asset to obtain a realistic photoId
    struct PhotoResult photoAsset = { -1, static_cast<int32_t>(MEDIA_TYPE_IMAGE),
        "Pictures/OrderByEmpty_002.jpg", "OrderByEmpty_002.jpg" };
    InsertAsset(photoAsset);

    // CONST_UFM_GET_INDEX with non-empty albumId routes to HandleAlbumIndexOfUri, then GetValidOrderClause
    Uri queryUri(CONST_UFM_GET_INDEX);
    MediaLibraryCommand cmd(queryUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    // columns = {photoId, albumId}; non-empty albumId selects the HandleIndexOfUri path
    vector<string> columns = { to_string(photoAsset.fileId), "1" };
    int errCode = 0;
    auto result = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    EXPECT_EQ(result, nullptr);
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_002::End errCode=%{public}d", errCode);
}

/**
 * @tc.name: Extension_Query_OrderByEmptyParams_003
 * @tc.desc: ORDER_BY_ASC with empty singleParams via CONST_PAH_GET_ANALYSIS_INDEX;
 *           GetValidOrderClause skips the item and Query returns nullptr.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Query_OrderByEmptyParams_003, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_003::Start");
    // Construct an ORDER_BY_ASC operation item WITHOUT parameters (empty singleParams)
    DataShare::OperationItem orderByItem{};
    orderByItem.operation = DataShare::OperationType::ORDER_BY_ASC;
    std::vector<DataShare::OperationItem> ops = { orderByItem };
    DataShare::DataSharePredicates predicates(ops);

    // Insert a photo asset to obtain a realistic photoId
    struct PhotoResult photoAsset = { -1, static_cast<int32_t>(MEDIA_TYPE_IMAGE),
        "Pictures/OrderByEmpty_003.jpg", "OrderByEmpty_003.jpg" };
    InsertAsset(photoAsset);

    // CONST_PAH_GET_ANALYSIS_INDEX routes to HandleAnalysisIndex, then GetValidOrderClause
    Uri queryUri(CONST_PAH_GET_ANALYSIS_INDEX);
    MediaLibraryCommand cmd(queryUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    // columns = {photoId, albumId}
    vector<string> columns = { to_string(photoAsset.fileId), "1" };
    int errCode = 0;
    auto result = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    EXPECT_EQ(result, nullptr);
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_003::End errCode=%{public}d", errCode);
}

/**
 * @tc.name: Extension_Query_OrderByEmptyParams_004
 * @tc.desc: ORDER_BY_ASC with empty singleParams via API9 compat photo_operation/index URI;
 *           GetValidOrderClause skips the item and Query returns nullptr.
 * @tc.type: FUNC
 */
HWTEST_F(MediaDatashareExtAbilityTest, Extension_Query_OrderByEmptyParams_004, TestSize.Level1)
{
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_004::Start");
    // Construct an ORDER_BY_ASC operation item WITHOUT parameters (empty singleParams)
    DataShare::OperationItem orderByItem{};
    orderByItem.operation = DataShare::OperationType::ORDER_BY_ASC;
    std::vector<DataShare::OperationItem> ops = { orderByItem };
    DataShare::DataSharePredicates predicates(ops);

    // Insert a photo asset to obtain a realistic photoId
    struct PhotoResult photoAsset = { -1, static_cast<int32_t>(MEDIA_TYPE_IMAGE),
        "Pictures/OrderByEmpty_004.jpg", "OrderByEmpty_004.jpg" };
    InsertAsset(photoAsset);

    // API9 compat URI "datashare:///media/photo_operation/index" maps to
    // FILESYSTEM_PHOTO + INDEX; non-empty albumId routes to HandleAlbumIndexOfUri, then GetValidOrderClause
    Uri queryUri("datashare:///media/photo_operation/index");
    MediaLibraryCommand cmd(queryUri);
    cmd.SetOprnObject(OperationObject::FILESYSTEM_PHOTO);
    // columns = {photoId, albumId}; non-empty albumId selects the HandleIndexOfUri path
    vector<string> columns = { to_string(photoAsset.fileId), "1" };
    int errCode = 0;
    auto result = MediaLibraryDataManager::GetInstance()->Query(cmd, columns, predicates, errCode);
    EXPECT_EQ(result, nullptr);
    MEDIA_INFO_LOG("Extension_Query_OrderByEmptyParams_004::End errCode=%{public}d", errCode);
}
} // namespace Media
} // namespace OHOS