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

#include "media_asset_manager_adapter_test.h"

#include <memory>
#include <string>
#include <vector>

#include "datashare_helper.h"
#include "datashare_predicates.h"
#include "datashare_result_set.h"
#include "image_type.h"
#include "media_asset_manager_adapter.h"
#include "media_asset_manager_adapter_const.h"
#include "media_asset_rdbstore.h"
#include "media_column.h"
#include "media_resp_vo.h"
#include "medialibrary_errno.h"
#include "message_option.h"
#include "message_parcel.h"
#include "medialibrary_operation.h"
#include "medialibrary_type_const.h"
#include "picture.h"
#include "pixel_map.h"
#include "query_local_enhancement_status_vo.h"
#include "query_photo_vo.h"
#include "request_picture_vo.h"
#include "uri.h"

#include "mock_datashare_helper.h"
#include "mock_datashare_result_set.h"

using namespace testing::ext;
using namespace OHOS::DataShare;

namespace OHOS {
namespace Media {

namespace {
// ---------------------------------------------------------------------------
// Sandbox (MediaAssetRdbStore) controllable state. The methods below are
// re-defined in this test executable so that the static adapter can be driven
// without a real media RDB store / running media service.
// ---------------------------------------------------------------------------
MediaAssetRdbStore* g_rdbStoreInstance = nullptr;
bool g_accessibleViaSandbox = true;
std::shared_ptr<DataShare::DataShareResultSet> g_queryResultSet = nullptr;

// ---------------------------------------------------------------------------
// IPC response controllable state. A MockDataShareHelper::UserDefineFunc
// implementation marshals the configured response back to the caller.
// ---------------------------------------------------------------------------
enum class RespKind {
    QUERY_PHOTO,
    LOCAL_ENHANCE,
    REQUEST_PICTURE,
};

RespKind g_respKind = RespKind::QUERY_PHOTO;
int32_t g_respErrCode = E_OK;
std::string g_respPhotoId = "";
int32_t g_respPhotoQuality = -1;
int32_t g_respAbility = 0;
int32_t g_respStatus = 0;
bool g_respIsHighQuality = false;
std::shared_ptr<Media::Picture> g_respPicture = nullptr;

constexpr int32_t DUMMY_RDB_PTR = 0x1000;
} // namespace

// ---------------------------------------------------------------------------
// Link-time substitution of MediaAssetRdbStore. These definitions live in the
// test executable and take precedence over the ones in libmedia_library_client
// so that the sandbox query path can be exercised deterministically.
// ---------------------------------------------------------------------------
MediaAssetRdbStore* MediaAssetRdbStore::GetInstance()
{
    return g_rdbStoreInstance;
}

bool MediaAssetRdbStore::IsQueryAccessibleViaSandBox(Uri& uri, OperationObject& object,
    const DataShare::DataSharePredicates& predicates, bool isIgnoreSELinux)
{
    (void)uri;
    (void)object;
    (void)predicates;
    (void)isIgnoreSELinux;
    return g_accessibleViaSandbox;
}

std::shared_ptr<DataShare::DataShareResultSet> MediaAssetRdbStore::Query(
    const DataShare::DataSharePredicates& predicates, std::vector<std::string>& columns,
    OperationObject& object, int& errCode)
{
    (void)predicates;
    (void)columns;
    (void)object;
    errCode = E_OK;
    return g_queryResultSet;
}

namespace {

class TestDataShareHelper : public MockDataShareHelper {
public:
    int32_t UserDefineFunc(MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)data;
        (void)option;
        switch (g_respKind) {
            case RespKind::QUERY_PHOTO: {
                IPC::MediaRespVo<QueryPhotoRespBody> respVo;
                respVo.SetErrCode(g_respErrCode);
                QueryPhotoRespBody body;
                body.photoId = g_respPhotoId;
                body.photoQuality = g_respPhotoQuality;
                respVo.SetBody(body);
                respVo.Marshalling(reply);
                break;
            }
            case RespKind::LOCAL_ENHANCE: {
                IPC::MediaRespVo<QueryLocalEnhancementStatusRespBody> respVo;
                respVo.SetErrCode(g_respErrCode);
                QueryLocalEnhancementStatusRespBody body;
                body.localEnhancementAbility = g_respAbility;
                body.localEnhancementStatus = g_respStatus;
                body.photoId = g_respPhotoId;
                respVo.SetBody(body);
                respVo.Marshalling(reply);
                break;
            }
            case RespKind::REQUEST_PICTURE: {
                IPC::MediaRespVo<RequestPictureRespBody> respVo;
                respVo.SetErrCode(g_respErrCode);
                RequestPictureRespBody body;
                body.isHighQuality = g_respIsHighQuality;
                body.picture = g_respPicture;
                respVo.SetBody(body);
                respVo.Marshalling(reply);
                break;
            }
            default:
                break;
        }
        return E_OK;
    }
};

std::shared_ptr<DataShare::DataShareHelper> MakeHelper()
{
    return std::make_shared<TestDataShareHelper>();
}

std::shared_ptr<MockDataShareResultSet> MakeResultSet(int32_t quality, const std::string &photoId,
    int goToFirstRowRet = E_OK)
{
    auto resultSet = std::make_shared<MockDataShareResultSet>();
    EXPECT_CALL(*resultSet, GoToFirstRow()).WillRepeatedly(testing::Return(goToFirstRowRet));
    EXPECT_CALL(*resultSet, GetColumnIndex(testing::_, testing::_))
        .WillRepeatedly(testing::DoAll(testing::SetArgReferee<1>(0), testing::Return(E_OK)));
    EXPECT_CALL(*resultSet, GetString(testing::_, testing::_))
        .WillRepeatedly(testing::DoAll(testing::SetArgReferee<1>(photoId), testing::Return(E_OK)));
    EXPECT_CALL(*resultSet, GetInt(testing::_, testing::_))
        .WillRepeatedly(testing::DoAll(testing::SetArgReferee<1>(quality), testing::Return(E_OK)));
    return resultSet;
}

std::shared_ptr<Media::Picture> MakePicture()
{
    constexpr int32_t width = 2;
    constexpr int32_t height = 2;
    constexpr uint32_t bufferLength = 4;
    const uint32_t color[bufferLength] = { 0x80, 0x02, 0x04, 0x08 };
    OHOS::Media::InitializationOptions options;
    options.size.width = width;
    options.size.height = height;
    options.srcPixelFormat = OHOS::Media::PixelFormat::UNKNOWN;
    options.pixelFormat = OHOS::Media::PixelFormat::UNKNOWN;
    options.alphaType = OHOS::Media::AlphaType::IMAGE_ALPHA_TYPE_OPAQUE;
    std::unique_ptr<OHOS::Media::PixelMap> tmpPixelMap =
        OHOS::Media::PixelMap::Create(color, bufferLength, options);
    if (tmpPixelMap == nullptr) {
        return nullptr;
    }
    std::shared_ptr<OHOS::Media::PixelMap> pixelMap = std::move(tmpPixelMap);
    std::unique_ptr<Media::Picture> picture = Media::Picture::Create(pixelMap);
    return std::shared_ptr<Media::Picture>(std::move(picture));
}

void ResetState()
{
    g_rdbStoreInstance = nullptr;
    g_accessibleViaSandbox = true;
    g_queryResultSet = nullptr;
    g_respKind = RespKind::QUERY_PHOTO;
    g_respErrCode = E_OK;
    g_respPhotoId = "";
    g_respPhotoQuality = -1;
    g_respAbility = 0;
    g_respStatus = 0;
    g_respIsHighQuality = false;
    g_respPicture = nullptr;
}

} // namespace

void MediaAssetManagerAdapterTest::SetUpTestCase(void) {}
void MediaAssetManagerAdapterTest::TearDownTestCase(void) {}
void MediaAssetManagerAdapterTest::SetUp(void)
{
    ResetState();
}
void MediaAssetManagerAdapterTest::TearDown(void)
{
    ResetState();
}

// ===========================================================================
// QueryPhotoStatusWithDfx - sandbox path
// ===========================================================================

/*
 * Feature: MediaAssetManagerAdapter
 * Function: QueryPhotoStatusWithDfx
 * SubFunction: QueryPhotoStatusViaSandBoxWithoutDfx
 * CaseDescription: rdbStore is null -> sandbox returns QUERY_INNER_FAIL -> fall back to IPC.
 *                  IPC uses null helper -> ret < 0 -> HIGH_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Sandbox_RdbStoreNull, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = nullptr;
    g_rdbStoreInstance = nullptr;

    std::string photoId = "init";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
}

/*
 * CaseDescription: hasReadPermission = true, accessible, userId == -1, valid result set,
 *                  quality FULL -> HIGH_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Sandbox_ReadPermissionTrue_Full, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = nullptr;
    g_rdbStoreInstance = reinterpret_cast<MediaAssetRdbStore*>(DUMMY_RDB_PTR);
    g_accessibleViaSandbox = true;
    g_queryResultSet = MakeResultSet(static_cast<int32_t>(MultiStagesPhotoQuality::FULL), "photo_full");

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
    EXPECT_EQ(photoId, "photo_full");
}

/*
 * CaseDescription: hasReadPermission = false (uses photoUri), quality LOW -> LOW_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Sandbox_ReadPermissionFalse_Low, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = false;
    param.photoUri = "file://media/Photo/1/IMG_1/IMG_1.jpg";
    param.userId = -1;
    param.datashareHelper = nullptr;
    g_rdbStoreInstance = reinterpret_cast<MediaAssetRdbStore*>(DUMMY_RDB_PTR);
    g_accessibleViaSandbox = true;
    g_queryResultSet = MakeResultSet(static_cast<int32_t>(MultiStagesPhotoQuality::LOW), "photo_low");

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS);
    EXPECT_EQ(photoId, "photo_low");
}

/*
 * CaseDescription: IsQueryAccessibleViaSandBox returns false -> QUERY_INNER_FAIL -> IPC.
 *                  IPC non-null helper returns quality LOW -> LOW_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Sandbox_NotAccessible_IpcLow, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = MakeHelper();
    g_rdbStoreInstance = reinterpret_cast<MediaAssetRdbStore*>(DUMMY_RDB_PTR);
    g_accessibleViaSandbox = false;
    g_respKind = RespKind::QUERY_PHOTO;
    g_respErrCode = E_OK;
    g_respPhotoQuality = static_cast<int32_t>(MultiStagesPhotoQuality::LOW);
    g_respPhotoId = "ipc_low";

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS);
    EXPECT_EQ(photoId, "ipc_low");
}

/*
 * CaseDescription: userId != -1 -> QUERY_INNER_FAIL -> IPC.
 *                  IPC non-null helper returns quality FULL -> HIGH_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Sandbox_UserIdNotMinusOne_IpcFull, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = 100;
    param.datashareHelper = MakeHelper();
    g_rdbStoreInstance = reinterpret_cast<MediaAssetRdbStore*>(DUMMY_RDB_PTR);
    g_accessibleViaSandbox = true;
    g_respKind = RespKind::QUERY_PHOTO;
    g_respErrCode = E_OK;
    g_respPhotoQuality = static_cast<int32_t>(MultiStagesPhotoQuality::FULL);
    g_respPhotoId = "ipc_full";

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
    EXPECT_EQ(photoId, "ipc_full");
}

/*
 * CaseDescription: query result set is null -> HIGH_QUALITY_STATUS (no IPC).
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Sandbox_ResultSetNull, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = nullptr;
    g_rdbStoreInstance = reinterpret_cast<MediaAssetRdbStore*>(DUMMY_RDB_PTR);
    g_accessibleViaSandbox = true;
    g_queryResultSet = nullptr;

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
}

/*
 * CaseDescription: GoToFirstRow fails -> HIGH_QUALITY_STATUS (no IPC).
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Sandbox_GoToFirstRowFail, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = nullptr;
    g_rdbStoreInstance = reinterpret_cast<MediaAssetRdbStore*>(DUMMY_RDB_PTR);
    g_accessibleViaSandbox = true;
    g_queryResultSet = MakeResultSet(static_cast<int32_t>(MultiStagesPhotoQuality::FULL), "x", E_ERR);

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
}

// ===========================================================================
// QueryPhotoStatusWithDfx - IPC path
// ===========================================================================

/*
 * CaseDescription: hasReadPermission = false (photoUri path), rdbStore null -> sandbox
 *                  QUERY_INNER_FAIL -> IPC null helper ret < 0 -> HIGH_QUALITY_STATUS,
 *                  photoId is reset by the sandbox path.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Ipc_NullHelper_PhotoUriPath, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = false;
    param.photoUri = "file://media/Photo/1/IMG_1/IMG_1.jpg";
    param.userId = -1;
    param.datashareHelper = nullptr;
    g_rdbStoreInstance = nullptr;

    std::string photoId = "init";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
    EXPECT_EQ(photoId, "");
}

/*
 * CaseDescription: IPC non-null helper returns quality FULL -> HIGH_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Ipc_QualityFull, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = MakeHelper();
    g_rdbStoreInstance = nullptr;
    g_respKind = RespKind::QUERY_PHOTO;
    g_respErrCode = E_OK;
    g_respPhotoQuality = static_cast<int32_t>(MultiStagesPhotoQuality::FULL);
    g_respPhotoId = "ipc_full2";

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
    EXPECT_EQ(photoId, "ipc_full2");
}

/*
 * CaseDescription: IPC non-null helper returns quality LOW -> LOW_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Ipc_QualityLow, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = MakeHelper();
    g_rdbStoreInstance = nullptr;
    g_respKind = RespKind::QUERY_PHOTO;
    g_respErrCode = E_OK;
    g_respPhotoQuality = static_cast<int32_t>(MultiStagesPhotoQuality::LOW);
    g_respPhotoId = "ipc_low2";

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::LOW_QUALITY_STATUS);
    EXPECT_EQ(photoId, "ipc_low2");
}

/*
 * CaseDescription: IPC non-null helper returns an unknown quality -> QUERY_INNER_FAIL.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Ipc_QualityOther, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = MakeHelper();
    g_rdbStoreInstance = nullptr;
    g_respKind = RespKind::QUERY_PHOTO;
    g_respErrCode = E_OK;
    g_respPhotoQuality = 99;
    g_respPhotoId = "ipc_other";

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::QUERY_INNER_FAIL);
    EXPECT_EQ(photoId, "ipc_other");
}

/*
 * CaseDescription: IPC non-null helper returns negative errCode -> ret < 0 -> HIGH_QUALITY_STATUS.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryPhotoStatus_Ipc_ErrCodeNegative, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.hasReadPermission = true;
    param.userId = -1;
    param.datashareHelper = MakeHelper();
    g_rdbStoreInstance = nullptr;
    g_respKind = RespKind::QUERY_PHOTO;
    g_respErrCode = -5;
    g_respPhotoQuality = static_cast<int32_t>(MultiStagesPhotoQuality::LOW);

    std::string photoId = "";
    auto status = MediaAssetManagerAdapter::QueryPhotoStatusWithDfx(param, photoId);
    EXPECT_EQ(status, MultiStagesCapturePhotoStatus::HIGH_QUALITY_STATUS);
}

// ===========================================================================
// QueryLocalEnhancementStatus
// ===========================================================================

/*
 * CaseDescription: datashareHelper is null -> falls back to global IPC path. The server side
 * rejects non-system-app callers of CAMERA_MAM_QUERY_LOCAL_ENHANCEMENT_STATUS with
 * -E_CHECK_SYSTEMAPP_FAIL, which the adapter returns directly.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_NullHelper, TestSize.Level1)
{
    IpcCallContext param;
    param.userId = -1;
    param.datashareHelper = nullptr;
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, -E_CHECK_SYSTEMAPP_FAIL);
}

/*
 * CaseDescription: IPC returns negative errCode -> returned directly.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_ErrCodeNegative, TestSize.Level1)
{
    IpcCallContext param;
    param.userId = -1;
    param.datashareHelper = MakeHelper();
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;
    g_respKind = RespKind::LOCAL_ENHANCE;
    g_respErrCode = -7;

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, -7);
}

/*
 * CaseDescription: ability out of range (high) -> NOT_SUPPORT_ENHANCE.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_AbilityHigh, TestSize.Level1)
{
    IpcCallContext param;
    param.datashareHelper = MakeHelper();
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;
    g_respKind = RespKind::LOCAL_ENHANCE;
    g_respErrCode = E_OK;
    g_respAbility = 3;
    g_respStatus = 0;
    g_respPhotoId = "enhance_high";

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, static_cast<int32_t>(LocalEnhanceStatus::NOT_SUPPORT_ENHANCE));
    EXPECT_EQ(photoId, "enhance_high");
}

/*
 * CaseDescription: ability negative -> NOT_SUPPORT_ENHANCE.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_AbilityNegative, TestSize.Level1)
{
    IpcCallContext param;
    param.datashareHelper = MakeHelper();
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;
    g_respKind = RespKind::LOCAL_ENHANCE;
    g_respErrCode = E_OK;
    g_respAbility = 0;
    g_respStatus = 0;

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, static_cast<int32_t>(LocalEnhanceStatus::NOT_SUPPORT_ENHANCE));
}

/*
 * CaseDescription: status out of range (high) -> NOT_SUPPORT_ENHANCE.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_StatusHigh, TestSize.Level1)
{
    IpcCallContext param;
    param.datashareHelper = MakeHelper();
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;
    g_respKind = RespKind::LOCAL_ENHANCE;
    g_respErrCode = E_OK;
    g_respAbility = 1;
    g_respStatus = 4;

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, static_cast<int32_t>(LocalEnhanceStatus::NOT_SUPPORT_ENHANCE));
}

/*
 * CaseDescription: status negative -> NOT_SUPPORT_ENHANCE.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_StatusNegative, TestSize.Level1)
{
    IpcCallContext param;
    param.datashareHelper = MakeHelper();
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;
    g_respKind = RespKind::LOCAL_ENHANCE;
    g_respErrCode = E_OK;
    g_respAbility = 1;
    g_respStatus = -1;

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, static_cast<int32_t>(LocalEnhanceStatus::NOT_SUPPORT_ENHANCE));
}

/*
 * CaseDescription: valid ability/status -> PROCESSING_ENHANCE.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_ValidProcessing, TestSize.Level1)
{
    IpcCallContext param;
    param.datashareHelper = MakeHelper();
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;
    g_respKind = RespKind::LOCAL_ENHANCE;
    g_respErrCode = E_OK;
    g_respAbility = 1;
    g_respStatus = 0;
    g_respPhotoId = "enhance_processing";

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, static_cast<int32_t>(LocalEnhanceStatus::PROCESSING_ENHANCE));
    EXPECT_EQ(photoId, "enhance_processing");
}

/*
 * CaseDescription: valid ability/status -> SUCCESS_ENHANCE.
 */
HWTEST_F(MediaAssetManagerAdapterTest, QueryLocalEnhancement_ValidSuccess, TestSize.Level1)
{
    IpcCallContext param;
    param.datashareHelper = MakeHelper();
    QueryLocalEnhancementStatusReqBody reqBody;
    reqBody.fileId = 1;
    g_respKind = RespKind::LOCAL_ENHANCE;
    g_respErrCode = E_OK;
    g_respAbility = 2;
    g_respStatus = 3;
    g_respPhotoId = "enhance_success";

    std::string photoId = "";
    int32_t ret = MediaAssetManagerAdapter::QueryLocalEnhancementStatus(param, reqBody, photoId);
    EXPECT_EQ(ret, static_cast<int32_t>(LocalEnhanceStatus::SUCCESS_ENHANCE));
    EXPECT_EQ(photoId, "enhance_success");
}

// ===========================================================================
// RequestPicture
// ===========================================================================

/*
 * CaseDescription: datashareHelper null -> IPC ret != E_OK -> nullptr.
 */
HWTEST_F(MediaAssetManagerAdapterTest, RequestPicture_NullHelper_RetNotOk, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.datashareHelper = nullptr;
    bool isHighQuality = false;

    auto picture = MediaAssetManagerAdapter::RequestPicture(param, isHighQuality);
    EXPECT_EQ(picture, nullptr);
}

/*
 * CaseDescription: IPC returns negative errCode -> nullptr.
 */
HWTEST_F(MediaAssetManagerAdapterTest, RequestPicture_ErrCodeNegative, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.datashareHelper = MakeHelper();
    g_respKind = RespKind::REQUEST_PICTURE;
    g_respErrCode = -3;
    g_respPicture = nullptr;
    bool isHighQuality = false;

    auto picture = MediaAssetManagerAdapter::RequestPicture(param, isHighQuality);
    EXPECT_EQ(picture, nullptr);
}

/*
 * CaseDescription: IPC returns E_OK but picture is null -> nullptr, isHighQuality assigned.
 */
HWTEST_F(MediaAssetManagerAdapterTest, RequestPicture_PictureNull, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.datashareHelper = MakeHelper();
    g_respKind = RespKind::REQUEST_PICTURE;
    g_respErrCode = E_OK;
    g_respPicture = nullptr;
    g_respIsHighQuality = true;
    bool isHighQuality = false;

    auto picture = MediaAssetManagerAdapter::RequestPicture(param, isHighQuality);
    EXPECT_EQ(picture, nullptr);
    EXPECT_TRUE(isHighQuality);
}

/*
 * CaseDescription: IPC returns E_OK with a valid picture -> picture returned, isHighQuality assigned.
 */
HWTEST_F(MediaAssetManagerAdapterTest, RequestPicture_PictureNonNull, TestSize.Level1)
{
    IpcCallContext param;
    param.fileId = 1;
    param.datashareHelper = MakeHelper();
    g_respKind = RespKind::REQUEST_PICTURE;
    g_respErrCode = E_OK;
    g_respPicture = MakePicture();
    ASSERT_NE(g_respPicture, nullptr);
    g_respIsHighQuality = true;
    bool isHighQuality = false;

    auto picture = MediaAssetManagerAdapter::RequestPicture(param, isHighQuality);
    EXPECT_NE(picture, nullptr);
    EXPECT_TRUE(isHighQuality);
}

} // namespace Media
} // namespace OHOS
