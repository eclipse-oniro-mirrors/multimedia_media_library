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
 
#define MLOG_TAG "Analysis_Data_Controller"
 
#include "media_analysis_data_controller_service.h"
 
#include "media_analysis_data_service.h"
#include "medialibrary_business_code.h"
#include "dfx_timer.h"
#include "media_log.h"
#include "start_active_analysis_dto.h"
#include "start_active_analysis_vo.h"
#include "start_asset_analysis_dto.h"
#include "start_asset_analysis_vo.h"
#include "stop_active_analysis_dto.h"
#include "stop_active_analysis_vo.h"
#include "invoke_analysis_tool_dto.h"
#include "invoke_analysis_tool_vo.h"
#include "cancel_analysis_tool_dto.h"
#include "cancel_analysis_tool_vo.h"
#include "get_asset_analysis_data_vo.h"
#include "get_asset_analysis_data_dto.h"
#include "get_index_construct_progress_vo.h"
#include "change_request_set_order_position_vo.h"
#include "change_request_set_order_position_dto.h"
#include "photo_album.h"
#include "change_request_set_relationship_vo.h"
#include "get_analysis_process_vo.h"
#include "query_result_vo.h"
#include "get_face_id_vo.h"
#include "get_highlight_album_info_vo.h"
#include "set_highlight_user_action_data_vo.h"
#include "story_album_column.h"
#include "set_subtitle_vo.h"
#include "media_file_utils.h"
#include "delete_highlight_albums_vo.h"
#include "parameter_utils.h"
#include "get_highlight_albums_vo.h"
#include "change_request_set_is_me_vo.h"
#include "change_request_set_display_level_vo.h"
#include "change_request_dismiss_assets_vo.h"
#include "change_request_dismiss_vo.h"
#include "medialibrary_data_manager_utils.h"
#include "change_request_set_default_cover_uri_vo.h"
#include "prepare_lcd_vo.h"
#include "remove_cloud_lcd_vo.h"
#include "get_assets_analysis_metadata_vo.h"
#include "ipc_skeleton.h"
// LCOV_EXCL_START
namespace OHOS::Media::AnalysisData {
using namespace std;
bool MediaAnalysisDataControllerService::Accept(uint32_t code)
{
    return HANDLERS.find(code) != HANDLERS.end();
}
 
int32_t MediaAnalysisDataControllerService::OnRemoteRequest(
    uint32_t code, MessageParcel &data, MessageParcel &reply, OHOS::Media::IPC::IPCContext &context)
{
    auto handlersIt = HANDLERS.find(code);
    if (handlersIt != HANDLERS.end()) {
        return (this->*(handlersIt->second))(data, reply);
    }
    return IPC::UserDefineIPC().WriteResponseBody(reply, E_IPC_SEVICE_NOT_FOUND);
}

static inline PhotoAlbumType GetPhotoAlbumType(int32_t albumType)
{
    return static_cast<PhotoAlbumType>(albumType);
}

static inline PhotoAlbumSubType GetPhotoAlbumSubType(int32_t albumSubType)
{
    return static_cast<PhotoAlbumSubType>(albumSubType);
}
 
int32_t MediaAnalysisDataControllerService::GetAssetAnalysisData(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::PAH_GET_ASSET_ANALYSIS_DATA);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    GetAssetAnalysisDataReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GetAssetAnalysisData Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
 
    GetAssetAnalysisDataDto dto;
    dto.fileId = reqBody.fileId;
    dto.language = reqBody.language;
    dto.analysisType = reqBody.analysisType;
    dto.analysisTotal = reqBody.analysisTotal;
    ret = MediaAnalysisDataService::GetInstance().GetAssetAnalysisData(dto);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GetAssetAnalysisData failed, ret:%{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
 
    GetAssetAnalysisDataRespBody respBody;
    respBody.resultSet = std::move(dto.resultSet);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody);
}
 
int32_t MediaAnalysisDataControllerService::GetIndexConstructProgress(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::GET_INDEX_CONSTRUCT_PROGRESS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    std::string indexProgress;
    auto ret = MediaAnalysisDataService::GetInstance().GetIndexConstructProgress(indexProgress);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("get index construct progress failed, ret: %{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    GetIndexConstructProgressRespBody respBody;
    respBody.indexProgress = indexProgress;
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody);
}
 
int32_t MediaAnalysisDataControllerService::StartAssetAnalysis(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::START_ASSET_ANALYSIS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    StartAssetAnalysisReqBody reqBody;
    StartAssetAnalysisRespBody respBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("StartAssetAnalysis Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    StartAssetAnalysisDto dto;
    dto.uri = reqBody.uri;
    dto.predicates = reqBody.predicates;
    ret = MediaAnalysisDataService::GetInstance().StartAssetAnalysis(dto, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::StartActiveAnalysis(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::START_ACTIVE_ANALYSIS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    StartActiveAnalysisReqBody reqBody;
    StartActiveAnalysisRespBody respBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("StartActiveAnalysis read request error, ret=%{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    StartActiveAnalysisDto dto;
    dto.analysisTypes = reqBody.analysisTypes;
    dto.fileIds = reqBody.fileIds;
    dto.param = reqBody.param;
    dto.callbackRemote = reqBody.callbackRemote;
    ret = MediaAnalysisDataService::GetInstance().StartActiveAnalysis(dto, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::StopActiveAnalysis(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::STOP_ACTIVE_ANALYSIS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    StopActiveAnalysisReqBody reqBody;
    StopActiveAnalysisRespBody respBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("StopActiveAnalysis read request error, ret=%{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    StopActiveAnalysisDto dto;
    dto.analysisTypes = reqBody.analysisTypes;
    dto.fileIds = reqBody.fileIds;
    dto.param = reqBody.param;
    ret = MediaAnalysisDataService::GetInstance().StopActiveAnalysis(dto, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::InvokeAnalysisTool(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_ERR_LOG("ControllerService InvokeAnalysisTool");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INVOKE_ANALYSIS_TOOL);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    InvokeAnalysisToolReqBody reqBody;
    InvokeAnalysisToolRespBody respBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("InvokeAnalysisTool read request error,, ret=%{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    InvokeAnalysisToolDto dto;
    dto.type = reqBody.type;
    dto.param = reqBody.param;
    dto.taskId = reqBody.taskId;
    dto.callbackRemote = reqBody.callbackRemote;
    ret = MediaAnalysisDataService::GetInstance().InvokeAnalysisTool(dto, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::CancelAnalysisTool(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_ERR_LOG("ControllerService CancelAnalysisTool");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::CANCEL_ANALYSIS_TOOL);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    CancelAnalysisToolReqBody reqBody;
    CancelAnalysisToolRespBody respBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("CancelAnalysisTool read request error, ret=%{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    CancelAnalysisToolDto dto;
    dto.taskId = reqBody.taskId;
    dto.param = reqBody.param;
    ret = MediaAnalysisDataService::GetInstance().CancelAnalysisTool(dto, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::SetOrderPosition(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("enter PlaceBefore");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::CHANGE_REQUEST_SET_ORDER_POSITION);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    ChangeRequestSetOrderPositionReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("PlaceBefore Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    ChangeRequestSetOrderPositionDto dto;
    dto.FromVo(reqBody);
    ret = MediaAnalysisDataService::GetInstance().SetOrderPosition(dto);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::GetOrderPosition(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("enter GetOrderPosition");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::PAH_GET_ORDER_POSITION);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    GetOrderPositionReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GetOrderPosition Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    if (!PhotoAlbum::IsAnalysisAlbum(albumType, albumSubtype)) {
        MEDIA_ERR_LOG("Only analysis album can get asset order positions");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }

    if (reqBody.assetIdArray.size() <= 0) {
        MEDIA_ERR_LOG("needs at least one asset id");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }
    std::set<std::string> idSet(reqBody.assetIdArray.begin(), reqBody.assetIdArray.end());
    if (reqBody.assetIdArray.size() != idSet.size()) {
        MEDIA_ERR_LOG("has same assets");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }

    GetOrderPositionRespBody respBody;
    GetOrderPositionDto getOrderPositionDto;
    getOrderPositionDto.albumId = reqBody.albumId;
    getOrderPositionDto.assetIdArray = reqBody.assetIdArray;

    ret = MediaAnalysisDataService::GetInstance().GetOrderPosition(getOrderPositionDto, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::SetRelationship(MessageParcel &data, MessageParcel &reply)
{
    ChangeRequestSetRelationshipReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("SetRelationship Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    bool cond = PhotoAlbum::IsSmartPortraitPhotoAlbum(albumType, albumSubtype);
    if (!cond) {
        MEDIA_ERR_LOG("params is invalid");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }
    ret = MediaAnalysisDataService::GetInstance().SetPortraitRelationship(
        reqBody.albumId, reqBody.relationship, reqBody.isMe);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::GetRelationship(MessageParcel &data, MessageParcel &reply)
{
    GetRelationshipReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GetRelationship Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    bool cond = PhotoAlbum::IsSmartPortraitPhotoAlbum(albumType, albumSubtype);
    if (!cond) {
        MEDIA_ERR_LOG("params is invalid");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }

    GetRelationshipRespBody respBody;
    ret = MediaAnalysisDataService::GetInstance().GetPortraitRelationship(reqBody.albumId, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::GetAnalysisProcess(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::GET_ANALYSIS_PROCESS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    GetAnalysisProcessReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GetAnalysisProcess Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    QueryResultRespBody respBody;
    ret = MediaAnalysisDataService::GetInstance().GetAnalysisProcess(reqBody, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::GetFaceId(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("enter GetFaceId");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::GET_FACE_ID);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    GetFaceIdReqBody reqBody;
    GetFaceIdRespBody respBody;

    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GetFaceId Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    if (reqBody.albumSubType != PhotoAlbumSubType::PORTRAIT && reqBody.albumSubType != PhotoAlbumSubType::GROUP_PHOTO &&
        reqBody.albumSubType != PhotoAlbumSubType::HUMAN_PET_GROUP_PHOTO &&
        reqBody.albumSubType != PhotoAlbumSubType::PET_GROUP_PHOTO && reqBody.albumSubType != PhotoAlbumSubType::PET) {
        MEDIA_WARN_LOG("albumSubType: %{public}d, not support getFaceId", reqBody.albumSubType);
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }

    string groupTag;
    ret = MediaAnalysisDataService::GetInstance().GetFaceId(reqBody.albumId, groupTag);
    respBody.groupTag = groupTag;
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::GetHighlightAlbumInfo(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::GET_HIGHLIGHT_ALBUM_INFO);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    GetHighlightAlbumReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("GetHighlightAlbumInfo Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    QueryResultRespBody respBody;
    ret = MediaAnalysisDataService::GetInstance().GetHighlightAlbumInfo(reqBody, respBody);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::GetHighlightAlbumInfos(MessageParcel &data, MessageParcel &reply)
{
    GetHighlightAlbumsReqBody request;
    IPC::UserDefineIPC ipc;
    if (ipc.ReadRequestBody(data, request) != E_OK) {
        return ipc.WriteResponseBody(reply, E_INVALID_PARAM);
    }

    GetHighlightAlbumsRespBody response;
    const int32_t status = MediaAnalysisDataService::GetInstance().GetHighlightAlbumInfos(request, response);
    if (status != E_OK) {
        return ipc.WriteResponseBody(reply, status);
    }

    IPC::MediaRespVo<IPC::MediaEmptyObjVo> header;
    header.SetErrCode(E_OK);
    header.SetSuccess(true);
    const auto writePosition = reply.GetWritePosition();
    if (!header.Marshalling(reply) || !response.Marshalling(reply)) {
        if (!reply.RewindWrite(writePosition)) {
            return E_RDB;
        }
        return ipc.WriteResponseBody(reply, E_RDB);
    }
    return E_OK;
}

int32_t MediaAnalysisDataControllerService::SetHighlightUserActionData(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_HIGH_LIGHT_USER_ACTION_DATA);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    SetHighlightUserActionDataReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("SetHighlightUserActionData Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    const map<int32_t, std::string> HIGHLIGHT_USER_ACTION_MAP = {
        { INSERTED_PIC_COUNT, HIGHLIGHT_INSERT_PIC_COUNT },
        { REMOVED_PIC_COUNT, HIGHLIGHT_REMOVE_PIC_COUNT },
        { SHARED_SCREENSHOT_COUNT, HIGHLIGHT_SHARE_SCREENSHOT_COUNT },
        { SHARED_COVER_COUNT, HIGHLIGHT_SHARE_COVER_COUNT },
        { RENAMED_COUNT, HIGHLIGHT_RENAME_COUNT },
        { CHANGED_COVER_COUNT, HIGHLIGHT_CHANGE_COVER_COUNT },
        { RENDER_VIEWED_TIMES, HIGHLIGHT_RENDER_VIEWED_TIMES },
        { RENDER_VIEWED_DURATION, HIGHLIGHT_RENDER_VIEWED_DURATION },
        { ART_LAYOUT_VIEWED_TIMES, HIGHLIGHT_ART_LAYOUT_VIEWED_TIMES },
        { ART_LAYOUT_VIEWED_DURATION, HIGHLIGHT_ART_LAYOUT_VIEWED_DURATION },
    };
    if (HIGHLIGHT_USER_ACTION_MAP.find(reqBody.userActionType) == HIGHLIGHT_USER_ACTION_MAP.end()) {
        MEDIA_ERR_LOG("Invalid highlightUserActionType");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }
    string userActionColumn = HIGHLIGHT_USER_ACTION_MAP.at(reqBody.userActionType);
    if (!PhotoAlbum::IsHighlightAlbum(GetPhotoAlbumType(reqBody.albumType),
        GetPhotoAlbumSubType(reqBody.albumSubType))) {
        MEDIA_ERR_LOG("params is invalid");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }
    SetHighlightUserActionDataDto dto;
    dto.albumId = reqBody.albumId;
    dto.userActionType = userActionColumn;
    dto.actionData = reqBody.actionData;
    ret = MediaAnalysisDataService::GetInstance().SetHighlightUserActionData(dto);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::SetSubtitle(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::SET_SUBTITLE);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    SetSubtitleReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("SetSubtitle Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    bool cond = MediaFileUtils::CheckHighlightSubtitle(reqBody.subtitle) == E_OK &&
        PhotoAlbum::IsHighlightAlbum(GetPhotoAlbumType(reqBody.albumType),
        GetPhotoAlbumSubType(reqBody.albumSubType));
    if (!cond) {
        MEDIA_ERR_LOG("params is invalid");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }
    ret = MediaAnalysisDataService::GetInstance().SetSubtitle(reqBody.albumId, reqBody.subtitle);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::DeleteHighlightAlbums(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("enter DeleteHighlightAlbums");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::DELETE_HIGH_LIGHT_ALBUMS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    DeleteHighLightAlbumsReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("DeleteHighlightAlbums Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    size_t albumIdSize = reqBody.albumIds.size();
    size_t photoAlbumTypeSize = reqBody.photoAlbumTypes.size();
    size_t photoAlbumSubtypeSize = reqBody.photoAlbumSubtypes.size();
    vector<string> albumIds;
    bool checkResult = ParameterUtils::CheckHighlightAlbum(reqBody, albumIds);

    bool cond = checkResult && (albumIdSize == photoAlbumTypeSize) && (photoAlbumTypeSize == photoAlbumSubtypeSize)
        && (albumIdSize > 0) && (photoAlbumTypeSize > 0) && (photoAlbumSubtypeSize > 0);
    if (!cond) {
        MEDIA_ERR_LOG("params is not valid, checkResult:%{public}d", checkResult);
        ret = E_GET_PRAMS_FAIL;
    }
    if (ret == E_OK) {
        ret = MediaAnalysisDataService::GetInstance().DeleteHighlightAlbums(albumIds);
    }
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::ChangeRequestSetIsMe(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::CHANGE_REQUEST_SET_IS_ME);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    ChangeRequestSetIsMeReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("ChangeRequestSetIsMe Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    int32_t albumId = atoi(reqBody.albumId.c_str());
    bool cond = PhotoAlbum::IsSmartPortraitPhotoAlbum(albumType, albumSubtype);
    if (!cond) {
        MEDIA_ERR_LOG("params is invalid");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }

    ret = MediaAnalysisDataService::GetInstance().ChangeRequestSetIsMe(albumId);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::ChangeRequestSetDisplayLevel(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::CHANGE_REQUEST_SET_DISPLAY_LEVEL);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    ChangeRequestSetDisplayLevelReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("ChangeRequestSetIsMe Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    int32_t albumId = atoi(reqBody.albumId.c_str());
    bool cond = (PhotoAlbum::IsSmartPortraitPhotoAlbum(albumType, albumSubtype) ||
        PhotoAlbum::IsSmartGroupPhotoAlbum(albumType, albumSubtype) ||
        PhotoAlbum::IsPetAlbum(albumType, albumSubtype)) &&
        MediaFileUtils::CheckDisplayLevel(reqBody.displayLevel) && albumId > 0;
    if (!cond) {
        MEDIA_ERR_LOG("params is invalid");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }

    ret = MediaAnalysisDataService::GetInstance().ChangeRequestSetDisplayLevel(reqBody.displayLevel, albumId);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::DismissAssets(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("enter DismissAssets");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::CHANGE_REQUEST_DISMISS_ASSETS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    ChangeRequestDismissAssetsReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("DismissAssets Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    ChangeRequestDismissAssetsDto dto;
    dto.FromVo(reqBody);
    ret = MediaAnalysisDataService::GetInstance().DismissAssets(dto);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::MergeAlbum(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("enter MergeAlbum");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::CHANGE_REQUEST_MERGE_ALBUM);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    ChangeRequestMergeAlbumReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("MergeAlbum Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }

    ChangeRequestMergeAlbumDto dto;
    dto.FromVo(reqBody);
    ret = MediaAnalysisDataService::GetInstance().MergeAlbum(dto);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::PlaceBefore(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("enter PlaceBefore");
    ChangeRequestPlaceBeforeReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("PlaceBefore Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    if (PhotoAlbum::IsShareAlbum(albumType, albumSubtype)) {
        MEDIA_ERR_LOG("PlaceBefore does not support share album, albumType=%{public}d, albumSubType=%{public}d",
            reqBody.albumType, reqBody.albumSubType);
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }

    ChangeRequestPlaceBeforeDto dto;
    dto.FromVo(reqBody);
    ret = MediaAnalysisDataService::GetInstance().PlaceBefore(dto);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::ChangeRequestDismiss(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::CHANGE_REQUEST_DISMISS);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    ChangeRequesDismissReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("ChangeRequestDismiss Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    int32_t albumId = atoi(reqBody.albumId.c_str());
    bool cond = PhotoAlbum::IsSmartGroupPhotoAlbum(albumType, albumSubtype) ||
        PhotoAlbum::IsSmartPortraitPhotoAlbum(albumType, albumSubtype)
        || PhotoAlbum::IsPetAlbum(albumType, albumSubtype);
    CHECK_AND_RETURN_RET_LOG(cond, IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES),
        "params is invalid");

    ret = MediaAnalysisDataService::GetInstance().ChangeRequestDismiss(albumId, albumSubtype);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::ChangeRequestSetDefaultCoverUri(MessageParcel &data,
    MessageParcel &reply)
{
    MEDIA_INFO_LOG("ChangeRequestSetDefaultCoverUri start");
    ChangeRequestSetDefaultCoverUriReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("ChangeRequestSetDefaultCoverUri Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    PhotoAlbumType albumType = GetPhotoAlbumType(reqBody.albumType);
    PhotoAlbumSubType albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    bool cond = (PhotoAlbum::IsSmartPortraitPhotoAlbum(albumType, albumSubtype) ||
        PhotoAlbum::IsPetAlbum(albumType, albumSubtype)) &&
        !reqBody.coverUri.empty() && !reqBody.albumId.empty() &&
        MediaLibraryDataManagerUtils::IsNumber(reqBody.albumId);
    if (!cond) {
        MEDIA_ERR_LOG("params is invalid");
        return IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES);
    }
    ChangeRequestSetDefaultCoverUriDto dto;
    dto.albumSubtype = GetPhotoAlbumSubType(reqBody.albumSubType);
    dto.coverUri = reqBody.coverUri;
    dto.albumId = reqBody.albumId;
    ret = MediaAnalysisDataService::GetInstance().ChangeRequestSetDefaultCoverUri(dto);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::CreateAnalysisAlbum(MessageParcel &data, MessageParcel &reply)
{
    MEDIA_INFO_LOG("CreateAnalysisAlbum start");
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::PAH_CREATE_ANALYSIS_ALBUM);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    CreateAnalysisAlbumReqBody reqBody;
    CreateAnalysisAlbumRespBody respBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("CreateAnalysisAlbum Read Request Error: %{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    CHECK_AND_RETURN_RET_LOG(reqBody.subType == static_cast<int32_t>(PORTRAIT) ||
        reqBody.subType == static_cast<int32_t>(PET),
        IPC::UserDefineIPC().WriteResponseBody(reply, E_INVALID_VALUES), "subtype failed");
    CreateAnalysisAlbumDto dto;
    dto.FromVo(reqBody);
    ret = MediaAnalysisDataService::GetInstance().CreateAnalysisAlbum(dto, respBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("CreateAnalysisAlbum Error: %{public}d", ret);
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::PrepareLcd(MessageParcel &data, MessageParcel &reply)
{
    PrepareLcdReqBody reqBody;
    PrepareLcdRespBody respBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("PrepareLcd Read Request Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    const std::vector<int64_t> fileIds = reqBody.fileIds;
    const uint32_t netBearerBitmap = reqBody.netBearerBitmap;
    MEDIA_INFO_LOG("PrepareLcd: fileIds.size()=%{public}zu, netBearerBitmap=%{public}u",
        fileIds.size(), netBearerBitmap);
    if (fileIds.empty()) {
        MEDIA_ERR_LOG("PrepareLcd failed: fileIds is empty");
        return E_ERR;
    }
    const int32_t MAX_BATCH_SIZE = 500;
    if (fileIds.size() > static_cast<size_t>(MAX_BATCH_SIZE)) {
        MEDIA_ERR_LOG("PrepareLcd failed: fileIds.size()=%{public}zu exceeds max batch size=%{public}d",
                      fileIds.size(), MAX_BATCH_SIZE);
        return E_ERR;
    }
    std::unordered_map<uint64_t, int32_t> results;
    ret = MediaAnalysisDataService::GetInstance().PrepareLcd(
        fileIds, netBearerBitmap, results);
    respBody.ret = ret;
    respBody.results = results;
    MEDIA_INFO_LOG("PrepareLcd result: %{public}d, results.size()=%{public}zu",
        ret, results.size());
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody);
}

int32_t MediaAnalysisDataControllerService::RemoveCloudLcd(MessageParcel &data, MessageParcel &reply)
{
    RemoveCloudLcdReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    if (ret != E_OK) {
        MEDIA_ERR_LOG("RemoveCloudLcd Read Req Error");
        return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
    }
    const std::vector<int64_t> fileIds = reqBody.fileIds;
    if (fileIds.empty()) {
        MEDIA_ERR_LOG("RemoveCloudLcd failed: fileIds is empty");
        return E_ERR;
    }
    const int32_t MAX_BATCH_SIZE = 500;
    if (fileIds.size() > static_cast<size_t>(MAX_BATCH_SIZE)) {
        MEDIA_ERR_LOG("RemoveCloudLcd failed: fileIds.size()=%{public}zu exceeds max batch size=%{public}d",
                      fileIds.size(), MAX_BATCH_SIZE);
        return E_ERR;
    }
    ret = MediaAnalysisDataService::GetInstance().RemoveCloudLcd(fileIds);

    MEDIA_INFO_LOG("RemoveCloudLcd result: %{public}d", ret);
    return IPC::UserDefineIPC().WriteResponseBody(reply, ret);
}

int32_t MediaAnalysisDataControllerService::GetAssetsLabel(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_ASSETS_LABEL);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    GetAssetsAnalysisMetadataReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, IPC::UserDefineIPC().WriteResponseBody(reply, ret),
        "GetAssetsLabel Read Request Error");
    GetAssetsAnalysisMetadataRespBody respBody;
    ret = MediaAnalysisDataService::GetInstance().GetAssetsLabel(reqBody, respBody);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret),
        "GetAssetsLabel query failed, businessCode: %{public}u, file count: %{public}zu, ret: %{public}d",
        operationCode, reqBody.fileIds.size(), ret);
    MEDIA_INFO_LOG("GetAssetsLabel finished, businessCode: %{public}u, file count: %{public}zu, "
        "row count: %{public}zu, ret: %{public}d",
        operationCode, reqBody.fileIds.size(), respBody.fileIds.size(), ret);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

int32_t MediaAnalysisDataControllerService::GetAssetsCaption(MessageParcel &data, MessageParcel &reply)
{
    uint32_t operationCode = static_cast<uint32_t>(MediaLibraryBusinessCode::INNER_GET_ASSETS_CAPTION);
    int64_t timeout = DfxTimer::GetOperationCodeTimeout(operationCode);
    DfxTimer dfxTimer(operationCode, timeout, true);
    constexpr int32_t CAPTION_QUERY_ALLOWED_UID = 3553;
    const int32_t callingUid = IPCSkeleton::GetCallingUid();
    MEDIA_INFO_LOG("GetAssetsCaption GetCallingUid: %{public}d", callingUid);
    CHECK_AND_RETURN_RET_LOG(callingUid == CAPTION_QUERY_ALLOWED_UID,
        IPC::UserDefineIPC().WriteResponseBody(reply, E_PERMISSION_DENIED),
        "GetAssetsCaption denied, callingUid: %{public}d", callingUid);
    GetAssetsAnalysisMetadataReqBody reqBody;
    int32_t ret = IPC::UserDefineIPC().ReadRequestBody(data, reqBody);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, IPC::UserDefineIPC().WriteResponseBody(reply, ret),
        "GetAssetsCaption Read Request Error");
    GetAssetsAnalysisMetadataRespBody respBody;
    ret = MediaAnalysisDataService::GetInstance().GetAssetsCaption(reqBody, respBody);
    CHECK_AND_RETURN_RET_LOG(ret == E_OK, IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret),
        "GetAssetsCaption query failed, businessCode: %{public}u, file count: %{public}zu, ret: %{public}d",
        operationCode, reqBody.fileIds.size(), ret);
    MEDIA_INFO_LOG("GetAssetsCaption finished, businessCode: %{public}u, file count: %{public}zu, "
        "row count: %{public}zu, ret: %{public}d",
        operationCode, reqBody.fileIds.size(), respBody.fileIds.size(), ret);
    return IPC::UserDefineIPC().WriteResponseBody(reply, respBody, ret);
}

} // namespace OHOS::Media::AnalysisData
// LCOV_EXCL_STOP