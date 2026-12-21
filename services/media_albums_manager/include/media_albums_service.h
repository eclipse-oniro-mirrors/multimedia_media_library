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

#ifndef OHOS_MEDIA_ALBUMS_SERVICE_H
#define OHOS_MEDIA_ALBUMS_SERVICE_H

#include <stdint.h>
#include <string>
#include <mutex>

#include "media_albums_rdb_operations.h"
#include "change_request_operate_album_attribute_dto.h"
#include "change_request_set_album_name_dto.h"
#include "change_request_set_cover_uri_dto.h"
#include "set_highlight_user_action_data_dto.h"
#include "album_commit_modify_dto.h"
#include "album_add_assets_dto.h"
#include "album_remove_assets_dto.h"
#include "album_recover_assets_dto.h"
#include "album_photo_query_vo.h"
#include "album_get_assets_dto.h"
#include "album_get_selected_assets_dto.h"
#include "get_photo_index_vo.h"
#include "get_relationship_vo.h"
#include "query_result_vo.h"
#include "query_albums_dto.h"
#include "set_photo_album_order_dto.h"
#include "change_request_move_assets_vo.h"
#include "change_request_add_assets_dto.h"
#include "change_request_remove_assets_dto.h"
#include "change_request_recover_assets_dto.h"
#include "change_request_delete_assets_dto.h"
#include "change_request_dismiss_assets_dto.h"
#include "change_request_merge_album_dto.h"
#include "change_request_place_before_dto.h"
#include "change_request_set_highlight_attribute_dto.h"
#include "get_albums_by_ids_dto.h"
#include "get_photo_album_object_dto.h"
#include "get_photo_album_object_vo.h"
#include "get_cloned_album_uris_dto.h"
#include "get_cloned_album_uris_vo.h"
#include "change_request_set_upload_status_dto.h"
#include "media_assets_delete_service.h"
#include "media_assets_recover_service.h"
#include "get_albumid_by_lpath_dto.h"
#include "get_albumid_by_lpath_vo.h"
#include "create_analysis_album_dto.h"
#include "analysis_album_get_attribute_dto.h"
#include "album_change_set_hidden_attribute_dto.h"
#include "album_change_set_album_name_by_file_dto.h"
#include "default_cover_order_info.h"
#include "set_share_album_name_vo.h"
#include "delete_share_album_vo.h"
#include "add_share_member_vo.h"
#include "delete_share_member_vo.h"
#include "delete_member_share_album_vo.h"
#include "set_share_cover_uri_vo.h"
#include "reset_share_cover_uri_vo.h"
#include "get_share_album_member_vo.h"

namespace OHOS::Media {
class MediaAlbumsService {
public:
    static MediaAlbumsService &GetInstance();

    int32_t DeletePhotoAlbums(const std::vector<std::string> &albumIds);
    int32_t CreatePhotoAlbum(const std::string& albumName);
    int32_t ChangeRequestSetAlbumName(const ChangeRequestSetAlbumNameDto& dto);
    int32_t ChangeRequestOperateAlbumAttribute(const ChangeRequestOperateAlbumAttributeDto &dto);
    int32_t ChangeRequestSetCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t ChangeRequestResetCoverUri(int32_t albumId, PhotoAlbumSubType albumSubtype);
    int32_t AlbumCommitModify(const AlbumCommitModifyDto& commitModifyDto, int32_t businessCode);
    int32_t AlbumAddAssets(const AlbumAddAssetsDto& addAssetsDto, AlbumPhotoQueryRespBody& respBody);
    int32_t AlbumRemoveAssets(const AlbumRemoveAssetsDto& removeAssetsDto, AlbumPhotoQueryRespBody& respBody);
    int32_t AlbumRecoverAssets(const AlbumRecoverAssetsDto& recoverAssetsDto);
    std::shared_ptr<DataShare::DataShareResultSet> AlbumGetAssets(AlbumGetAssetsDto &dto, int32_t passCode = 0);
    std::shared_ptr<DataShare::DataShareResultSet> AlbumGetShareAssets(AlbumGetAssetsDto &dto, int32_t passCode);
    std::shared_ptr<DataShare::DataShareResultSet> AlbumGetSelectedAssets(AlbumGetSelectedAssetsDto &dto);
    int32_t QueryAlbums(QueryAlbumsDto &dto);
    int32_t QueryShareAlbums(QueryAlbumsDto &dto);
    int32_t QueryHiddenAlbums(QueryAlbumsDto &dto);
    int32_t QueryAlbumsLpath(QueryAlbumsDto &dto);
    int32_t QueryAlbumsLpaths(QueryAlbumsDto &dto);
    int32_t GetPhotoIndex(GetPhotoIndexReqBody &reqBody, QueryResultRespBody &respBody);
    int32_t UpdatePhotoAlbumOrder(const SetPhotoAlbumOrderDto& setPhotoAlbumOrderDto);
    int32_t MoveAssets(ChangeRequestMoveAssetsDto &moveAssetsDto);
    int32_t AddAssets(ChangeRequestAddAssetsDto &addAssetsDto, ChangeRequestAddAssetsRespBody &respBody);
    int32_t RemoveAssets(ChangeRequestRemoveAssetsDto &removeAssetsDto, ChangeRequestRemoveAssetsRespBody &respBody);
    int32_t RecoverAssets(ChangeRequestRecoverAssetsDto &recoverAssetsDto);
    // Recover the assets from trash and report one result per input asset, in the same order as the input assets.
    int32_t RecoverAssetsAndGetResults(ChangeRequestRecoverAssetsDto &recoverAssetsDto,
        std::vector<AssetUriResult> &results);
    int32_t DeleteAssets(ChangeRequestDeleteAssetsDto &deleteAssetsDto);
    int32_t GetAlbumsByIds(GetAlbumsByIdsDto &getAlbumsByIdsDto, GetAlbumsByIdsRespBody &respBody);
    int32_t GetPhotoAlbumObject(GetPhotoAlbumObjectDto &getPhotoAlbumObjectDto, GetPhotoAlbumObjectRespBody &respBody);
    int32_t ChangeRequestSetUploadStatus(const ChangeRequestSetUploadStatusDto &setUploadStatusDto);
    int32_t ChangeRequestAbsorbAlbum(int32_t albumId, int32_t absorbAlbumId);
    int32_t ChangeRequestSetHighlightAttribute(ChangeRequestSetHighlightAttributeDto &dto);
    std::shared_ptr<DataShare::DataShareResultSet> GetClonedAlbumUris(GetClonedAlbumUrisDto &dto);
    int32_t GetAlbumIdByLpathOrBundleName(GetAlbumIdByLpathDto &dto, GetAlbumIdByLpathRespBody &respBody);
    int32_t SmartMoveAssets(ChangeRequestMoveAssetsDto &moveAssetsDto);
    int32_t GetAnalysisAlbumAttribute(const AnalysisAlbumGetAttributeDto &dto,
        std::vector<std::unordered_map<std::string, std::string>> &queryResults);
    void ReportFirstDbStatus();
    int32_t AlbumChangeSetHiddenAttribute(const AlbumChangeSetHiddenAttributeDto &dto);
    int32_t AlbumChangeSetAlbumNameByFile(const AlbumChangeSetAlbumNameByFileDto &dto);
    int32_t ModifyAlbumDefaultCoverOrder(const std::vector<DefaultCoverOrderInfo> &coverOrderInfos,
        bool disable, bool isAsyncRefreshAlbum);
    int32_t ModifyHiddenAlbumDefaultCoverOrder(const std::vector<DefaultCoverOrderInfo> &coverOrderInfos,
        bool disable, bool isAsyncRefreshAlbum);
    void ReportCloneDbStatus(int32_t reverseCloneStatus);
    void HandleReverseKvDbClose();
    void HandleReverseKvDbOpen();
    int32_t SetShareAlbumName(const SetShareAlbumNameReqBody &reqBody);
    int32_t DeleteSharePhotoAlbums(const std::string &owner, const std::vector<int32_t> &albumIds);
    int32_t AddShareMember(const AddShareMemberReqBody &reqBody);
    int32_t UpdateShareMemberStatus(const UpdateShareMemberStatusReqBody &reqBody);
    int32_t DeleteShareMember(const DeleteShareMemberReqBody &reqBody);
    int32_t DeleteMemberShareAlbum(const DeleteMemberShareAlbumReqBody &reqBody);
    int32_t SetShareCoverUri(const SetShareCoverUriReqBody &reqBody);
    int32_t ResetShareCoverUri(const ResetShareCoverUriReqBody &reqBody);
    int32_t GetShareAlbumMember(const GetShareAlbumMemberReqBody &reqBody, GetShareAlbumMemberRespBody &respBody);

private:
    int32_t SetPortraitAlbumName(const ChangeRequestSetAlbumNameDto& dto);
    int32_t SetPetAlbumName(const ChangeRequestSetAlbumNameDto& dto);
    int32_t SetGroupAlbumName(const ChangeRequestSetAlbumNameDto& dto);
    int32_t SetHighlightAlbumName(const ChangeRequestSetAlbumNameDto& dto);
    int32_t RenameUserAlbum(const std::string& oldAlbumId, const std::string& newAlbumName);
    int32_t SetPetCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t SetPortraitCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t SetGroupAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t SetHighlightAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t SetUserAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t SetSourceAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t SetSystemAlbumCoverUri(const ChangeRequestSetCoverUriDto& dto);
    int32_t RecoverAssetsInternal(ChangeRequestRecoverAssetsDto &recoverAssetsDto,
        std::vector<AssetUriResult> &results);
    MediaAlbumsRdbOperations rdbOperation_;
    // 串行化写 PhotoMap/PhotoAlbum 的复合操作 (modify 后 query / filter 后 update):
    // 多 IPC 线程并发进入 AlbumAddAssets/AlbumRemoveAssets/AddAssets/RemoveAssets/
    // ChangeRequestSetUploadStatus 时, "写映射表 -> 读相册计数"两步之间可被另一线程插入
    // 写操作, 使 respBody 返回与本次操作不符的计数; SetUploadStatus 的 filter+update
    // 非原子则产生 last-writer-wins。此锁在服务进程内闭合上述竞态。
    // 残余风险: 该锁只覆盖本服务内这五个入口, PhotoMapOperations 仍被其它路径直接调用,
    // 且 modify+query 仍为两条独立 SQL (无 BEGIN/COMMIT), 跨模块/跨进程的写与
    // 查询快照一致性需后续在 DB 层用 TransactionOperations 专项修复。
    std::mutex albumAssetsOpMutex_;

private:
    Common::MediaAssetsDeleteService mediaAssetsDeleteService_;
    Common::MediaAssetsRecoverService mediaAssetsRecoverService_;
};
} // namespace OHOS::Media
#endif // OHOS_MEDIA_ALBUMS_SERVICE_H
