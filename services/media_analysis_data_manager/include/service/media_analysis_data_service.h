/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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
 
#ifndef MEDIA_ANALYSIS_DATA_SERVICE_H
#define MEDIA_ANALYSIS_DATA_SERVICE_H
 
#include <stdint.h>
#include <string>
 
#include "get_asset_analysis_data_dto.h"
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
#include "change_request_set_order_position_dto.h"
#include "get_order_position_dto.h"
#include "get_order_position_vo.h"
#include "get_relationship_vo.h"
#include "get_analysis_process_vo.h"
#include "analysis_data_album_dao.h"
#include "query_result_vo.h"
#include "photo_album.h"
#include "get_highlight_album_info_vo.h"
#include "get_highlight_albums_vo.h"
#include "set_highlight_user_action_data_dto.h"
#include "change_request_dismiss_assets_dto.h"
#include "change_request_merge_album_dto.h"
#include "change_request_place_before_dto.h"
#include "change_request_set_default_cover_uri_dto.h"
#include "create_analysis_album_dto.h"
#include "analysis_lcd_aging_dao.h"
#include "get_assets_analysis_metadata_vo.h"
 
namespace OHOS::Media::AnalysisData {
class MediaAnalysisDataService {
public:
    static MediaAnalysisDataService &GetInstance();
    MediaAnalysisDataService(const MediaAnalysisDataService&) = delete;
    MediaAnalysisDataService& operator=(const MediaAnalysisDataService&) = delete;
 
    int32_t GetAssetAnalysisData(GetAssetAnalysisDataDto &dto);
    int32_t GetIndexConstructProgress(std::string &indexProgress);
    int32_t StartAssetAnalysis(const StartAssetAnalysisDto &dto, StartAssetAnalysisRespBody &respBody);
    int32_t StartActiveAnalysis(const StartActiveAnalysisDto &dto, StartActiveAnalysisRespBody &respBody);
    int32_t StopActiveAnalysis(const StopActiveAnalysisDto &dto, StopActiveAnalysisRespBody &respBody);
    int32_t InvokeAnalysisTool(const InvokeAnalysisToolDto &dto, InvokeAnalysisToolRespBody &respBody);
    int32_t CancelAnalysisTool(const CancelAnalysisToolDto &dto, CancelAnalysisToolRespBody &respBody);
    int32_t SetOrderPosition(ChangeRequestSetOrderPositionDto &setOrderPositionDto);
    int32_t GetOrderPosition(const GetOrderPositionDto& getOrderPositionDto, GetOrderPositionRespBody& resp);
    int32_t SetPortraitRelationship(const int32_t albumId, const std::string& relationship, const int32_t isMe);
    int32_t GetPortraitRelationship(const int32_t albumId, GetRelationshipRespBody& respBody);
    int32_t GetAnalysisProcess(GetAnalysisProcessReqBody &reqBody, QueryResultRespBody &respBody);
    int32_t GetFaceId(int32_t albumId, std::string& groupTag);
    int32_t GetHighlightAlbumInfo(GetHighlightAlbumReqBody &reqBody, QueryResultRespBody &respBody);
    int32_t GetHighlightAlbumInfos(const GetHighlightAlbumsReqBody &reqBody, GetHighlightAlbumsRespBody &respBody);
    int32_t SetHighlightUserActionData(const SetHighlightUserActionDataDto& dto);
    int32_t SetSubtitle(const std::string& highlightAlbumId, const std::string& albumSubtitle);
    int32_t DeleteHighlightAlbums(const std::vector<std::string>& albumIds);
    int32_t ChangeRequestSetIsMe(int32_t albumId);
    int32_t ChangeRequestSetDisplayLevel(int32_t displayLevelValue, int32_t albumId);
    int32_t DismissAssets(ChangeRequestDismissAssetsDto &dismissAssetsDto);
    int32_t MergeAlbum(ChangeRequestMergeAlbumDto &mergeAlbumDto);
    int32_t PlaceBefore(ChangeRequestPlaceBeforeDto &placeBeforeDto);
    int32_t ChangeRequestDismiss(int32_t albumId, PhotoAlbumSubType albumSubtype);
    int32_t ChangeRequestSetDefaultCoverUri(const ChangeRequestSetDefaultCoverUriDto& dto);
    int32_t CreateAnalysisAlbum(CreateAnalysisAlbumDto &dto, CreateAnalysisAlbumRespBody &respBody);
    int32_t PrepareLcd(const std::vector<int64_t> &fileIds, uint32_t netBearerBitmap,
        std::unordered_map<uint64_t, int32_t> &results);
    int32_t RemoveCloudLcd(const std::vector<int64_t> &fileIds);

    int32_t GetAssetsLabel(const GetAssetsAnalysisMetadataReqBody &reqBody,
        GetAssetsAnalysisMetadataRespBody &respBody);
    int32_t GetAssetsCaption(const GetAssetsAnalysisMetadataReqBody &reqBody,
        GetAssetsAnalysisMetadataRespBody &respBody);

private:
    MediaAnalysisDataService() = default;
    AnalysisDataAlbumDao albumDao_;
    AnalysisLcdAgingDao lcdAgingDao_;
};
} // namespace OHOS::Media::AnalysisData
#endif  // MEDIA_ANALYSIS_DATA_SERVICE_H
