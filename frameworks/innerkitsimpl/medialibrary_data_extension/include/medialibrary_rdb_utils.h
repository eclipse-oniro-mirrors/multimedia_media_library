/*
 * Copyright (C) 2022 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIALIBRARY_RDB_UTILS_H
#define OHOS_MEDIALIBRARY_RDB_UTILS_H

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <map>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "medialibrary_rdbstore.h"
#include "rdb_predicates.h"
#include "rdb_store.h"
#include "userfile_manager_types.h"
#include "datashare_values_bucket.h"
#include "shooting_mode_column.h"
#include "clone_restore_define.h"
namespace OHOS::Media {
#define EXPORT __attribute__ ((visibility ("default")))
// LCOV_EXCL_START
enum NotifyAlbumType : uint16_t {
    NO_NOTIFY = 0x00,
    SYS_ALBUM = 0x01,
    SYS_ALBUM_HIDDEN = 0X02,
    USER_ALBUM = 0X04,
    SOURCE_ALBUM = 0X08,
    ANA_ALBUM = 0X10,
};

enum AlbumOperationType : int32_t {
    DEFAULT = 0,
    DELETE_PHOTO,
    RECOVER_PHOTO,
    HIDE_PHOTO,
    UNHIDE_PHOTO,
};

struct AlbumCounts {
    int count;
    int hiddenCount;
    int imageCount;
    int videoCount;
};

struct UpdateAlbumData {
    int32_t albumId;
    int32_t albumSubtype;
    int32_t hiddenCount;
    int32_t albumCount;
    int32_t albumImageCount;
    int32_t albumVideoCount;
    std::string hiddenCover;
    std::string albumCoverUri;
    uint8_t isCoverSatisfied;
    int32_t newTotalCount {0};
    bool shouldNotify {false};
    bool hasChanged {false};
    bool shouldUpdateDateModified {false};
    int32_t coverUriSource {0};
    int64_t coverDateTime;
    int64_t hiddenCoverDateTime;
    std::string albumName;
    std::string groupTag;
    std::string coverOrderKey;
    std::string coverOrderSubKey;
    int32_t coverOrderType;
    std::string hiddenCoverOrderKey;
    std::string hiddenCoverOrderSubKey;
    int32_t hiddenCoverOrderType;
};

struct UpdateAllAlbumsData {
    NotifyAlbumType type = NotifyAlbumType::NO_NOTIFY;
    bool isBackUpAndRestore = false;
    AlbumOperationType albumOperationType = AlbumOperationType::DEFAULT;
    bool shouldUpdateDateModified = false;
};

class MediaLibraryRdbUtils {
public:
    // Update count, cover_uri of albums.
    // If album id / subtype is specified, only update the specified album. Otherwise update all albums of the type.
    EXPORT static void UpdateSystemAlbumInternal(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &subtypes = {}, bool shouldNotify = false);
    EXPORT static void UpdateUserAlbumInternal(std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &userAlbumIds = {}, bool shouldNotify = false,
        bool shouldUpdateDateModified = false);
    EXPORT static void UpdateSourceAlbumInternal(std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &sourceAlbumIds = {}, bool shouldNotify = false,
        bool shouldUpdateDateModified = false);
    EXPORT static void UpdateCommonAlbumInternal(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &albumIds = {}, bool shouldNotify = false,
        bool shouldUpdateDateModified = false);
    // 共享相册全量刷新
    EXPORT static void UpdateShareAlbumInternal(std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &shareAlbumIds = {}, bool shouldNotify = false,
        bool shouldUpdateDateModified = false);
    EXPORT static void UpdateAnalysisAlbumInternal(const std::shared_ptr<MediaLibraryRdbStore>& rdbStore,
        const std::vector<std::string> &userAlbumIds = {});
    // 查询所有拍摄模式相册的 album_id 并刷新其 count/cover，供正向克隆后按 shooting_mode 重算使用
    // 形参为非 const 引用：rdbStore 为空时内部从 UnistoreManager 兜底获取并回填，供后续复用
    EXPORT static void QueryShootingModeAlbumIds(
        std::shared_ptr<MediaLibraryRdbStore>& rdbStore);
    EXPORT static int32_t UpdateAnalysisAlbumInternalWithResult(
        const std::shared_ptr<MediaLibraryRdbStore>& rdbStore,
        const std::vector<std::string> &albumIds = {},
        std::unordered_set<int32_t> *changedAlbumIds = nullptr);
    // Build default cover updates from an already selected URI without querying the database.
    EXPORT static void SetAnalysisDefaultCoverValues(int32_t subtype, const std::string &oldCover,
        const std::string &newCover, NativeRdb::ValuesBucket &values);

    // update cover_uri of albums.
    EXPORT static void UpdateCommonAlbumCover(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &albumIds = {}, bool shouldNotify = false,
        bool shouldUpdateDateModified = false);

    // Update hidden_count, hidden_cover of albums.
    // If album id / subtype is specified, only update the specified album. Otherwise update all albums of the type.
    EXPORT static void UpdateSysAlbumHiddenState(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &subtypes = {});
    EXPORT static void UpdateUserAlbumHiddenState(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &userAlbumIds = {});
    EXPORT static void UpdateSourceAlbumHiddenState(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &sourceAlbumIds = {});
    EXPORT static void UpdateCommonAlbumHiddenState(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &albumIds = {});
    // 共享相册隐藏信息刷新
    EXPORT static void UpdateShareAlbumHiddenState(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &shareAlbumIds = {});

    // Update count, cover_uri, hidden_count, hidden_cover of albums.
    // Only update albums related with specified uri assets.
    // The specified uri assets must exist at the time of calling these functions.
    // If uris is empty, all albums of the type will be updated.
    EXPORT static void UpdateSystemAlbumsByUris(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        AlbumOperationType albumOperationType, const std::vector<std::string> &uris = {},
        NotifyAlbumType type = NotifyAlbumType::NO_NOTIFY);
    EXPORT static void UpdateUserAlbumByUri(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &uris, bool shouldNotify = false, bool shouldUpdateDateModified = false);
    EXPORT static void UpdateSourceAlbumByUri(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &uris, bool shouldNotify = false, bool shouldUpdateDateModified = false);
    static void UpdateCommonAlbumByUri(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &uris, bool shouldNotify = false, bool shouldUpdateDateModified = false);
    // 共享相册根据uri刷新
    EXPORT static void UpdateShareAlbumByUri(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &uris, bool shouldNotify = false,
        bool shouldUpdateDateModified = false);
    EXPORT static void UpdateAnalysisAlbumByUri(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &uris);
    EXPORT static void UpdateAllAlbums(std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &uris = {},
        const UpdateAllAlbumsData &updateAlbumsData = UpdateAllAlbumsData(),
        bool skipAnalysisAlbum = false);

    EXPORT static int32_t QueryAnalysisAlbumIdOfAssets(const std::vector<std::string>& assetIds,
        std::set<std::string>& albumIds);
    EXPORT static std::shared_ptr<NativeRdb::ResultSet> QueryPortraitAlbumCover(
        const std::shared_ptr<MediaLibraryRdbStore>& rdbStore, const std::string &albumId);
    // HUMAN_PET_GROUP_PHOTO: face candidates first, pet-face candidates next, visible assets last.
    EXPORT static std::shared_ptr<NativeRdb::ResultSet> QueryHumanPetGroupPhotoAlbumCover(
        const std::shared_ptr<MediaLibraryRdbStore> &rdbStore, const std::string &albumId);
    // PET and PET_GROUP_PHOTO share the same query, as portrait and GROUP_PHOTO share theirs.
    EXPORT static std::shared_ptr<NativeRdb::ResultSet> QueryPetAlbumCover(
        const std::shared_ptr<MediaLibraryRdbStore> &rdbStore, const std::string &albumId);
    // Includes the visibility filters normally added by PhotosTableStrategy.
    EXPORT static std::string GetAnalysisPhotoCountClause(bool hiddenState = false);
    EXPORT static void GetPortraitAlbumCoverPredicates(const std::string &albumId,
        NativeRdb::RdbPredicates &predicates);
    // HUMAN_PET_GROUP_PHOTO cover predicates: LEFT JOIN image_face and pet_face, same-subtype siblings.
    EXPORT static void GetHumanPetGroupPhotoAlbumCoverPredicates(const std::string &albumId,
        NativeRdb::RdbPredicates &predicates);
    // PET cover predicates: INNER JOIN pet_face, tag-match ranking first; also serves PET_GROUP_PHOTO.
    EXPORT static void GetPetAlbumCoverPredicates(const std::string &albumId,
        NativeRdb::RdbPredicates &predicates);
    EXPORT static int32_t QueryAnalysisAlbumMapByAssets(const std::vector<std::string>& assetIds,
        std::unordered_map<int32_t, std::unordered_set<int32_t>>& fileToAlbums,
        std::unordered_set<int32_t>& allAlbumIds);
    EXPORT static int32_t QueryAnalysisAlbumsForAccurateRefresh(
        const std::vector<int32_t> &affectedAlbumIds,
        std::vector<UpdateAlbumData> &albumDatas,
        std::unordered_map<std::string, std::vector<int32_t>> &portraitGroupMap,
        std::unordered_map<std::string, std::vector<int32_t>> &petGroupMap);
    EXPORT static void GetAlbumCountAndCoverPredicates(const UpdateAlbumData& albumInfo,
        NativeRdb::RdbPredicates &predicates, const bool hiddenState, const bool isUpdateAlbum = false,
        bool filterVisibility = true);
    EXPORT static void DetermineQueryOrder(NativeRdb::RdbPredicates& predicates, const UpdateAlbumData& data,
        bool hiddenState, std::vector<std::string>& columns);
    EXPORT static std::string GetCover(const std::shared_ptr<NativeRdb::ResultSet> &resultSet);

    EXPORT static void UpdateAnalysisAlbumByFile(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &fileIds, const std::vector<int> &albumTypes);

    EXPORT static int32_t RefreshAllAlbums(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        std::function<void(PhotoAlbumType, PhotoAlbumSubType, int)> refreshProcessHandler,
        std::function<void()> refreshCallback);
    EXPORT static int32_t IsNeedRefreshByCheckTable(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        bool &signal);

    EXPORT static void UpdateSystemAlbumCountInternal(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &subtypes = {});
    EXPORT static void UpdateUserAlbumCountInternal(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &userAlbumIds = {});
    EXPORT static void UpdateAnalysisAlbumCountInternal(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<std::string> &subtypes = {});
    EXPORT static void UpdateAllAlbumsForCloud(const std::shared_ptr<MediaLibraryRdbStore> rdbStore);
    EXPORT static void UpdateAllAlbumsCountForCloud(const std::shared_ptr<MediaLibraryRdbStore> rdbStore);

    EXPORT static bool IsNeedRefreshAlbum();
    EXPORT static void SetNeedRefreshAlbum(bool isNeedRefresh);
    EXPORT static bool IsInRefreshTask();
    EXPORT static int32_t GetAlbumIdsForPortrait(const std::shared_ptr<MediaLibraryRdbStore>& rdbStore,
        std::vector<std::string> &portraitAlbumIds);
    EXPORT static int32_t GetAlbumIdsForPet(const std::shared_ptr<MediaLibraryRdbStore>& rdbStore,
        std::vector<std::string> &petAlbumIds);
    EXPORT static int32_t GetAlbumSubtypeArgument(const NativeRdb::RdbPredicates &predicates);
    EXPORT static void AddVirtualColumnsOfDateType(std::vector<std::string>& columns);
    EXPORT static void AddQueryIndex(NativeRdb::AbsPredicates& predicates, const std::vector<std::string>& columns);
    EXPORT static bool HasDataToAnalysis(const std::shared_ptr<MediaLibraryRdbStore> rdbStore);
    EXPORT static int32_t UpdateTrashedAssetOnAlbum(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        NativeRdb::RdbPredicates &predicates);
    EXPORT static int32_t UpdateOwnerAlbumId(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::vector<DataShare::DataShareValuesBucket> &values, std::vector<int32_t> &updateIds, bool &hidden);
    EXPORT static int32_t UpdateThumbnailRelatedDataToDefault(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const int64_t fileId);
    EXPORT static void TransformAppId2TokenId(const std::shared_ptr<MediaLibraryRdbStore> &store);
    static void TransformAppId2TokenId(NativeRdb::RdbStore &store);
    EXPORT static int32_t FillOneAlbumCountAndCoverUri(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        int32_t albumId, PhotoAlbumSubType subtype, std::string &sql);
    EXPORT static void UpdateSystemAlbumExcludeSource(bool shouldNotify = false);
    EXPORT static int32_t UpdateHighlightPlayInfo(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::string &albumId);
    EXPORT static bool AnalyzePhotosData();
    EXPORT static int32_t GetUpdateValues(const std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        UpdateAlbumData &data, NativeRdb::ValuesBucket &values, const bool hiddenState);
    EXPORT static bool QueryShootingModeAlbumIdByType(ShootingModeAlbumType type, int32_t& albumId);
    EXPORT static bool QueryAllShootingModeAlbumIds(std::vector<int32_t>& albumIds);
    EXPORT static void TransformOwnerAppIdToTokenId(NativeRdb::RdbStore &rdbStore);
    EXPORT static void CleanAmbiguousColumn(std::vector<std::string> &columns,
        DataShare::DataSharePredicates &predicates, const std::string tableName);
    EXPORT static int32_t GetAlbumIdBySubType(PhotoAlbumSubType subtype);
    EXPORT static bool ExecuteDatabaseQuickCheck(const std::shared_ptr<MediaLibraryRdbStore> &rdbStore);
    EXPORT static void UpdateAnalysisAlbumByCoverUri(const std::shared_ptr<MediaLibraryRdbStore>& rdbStore,
        const std::string& fileId);
    EXPORT static void BuildDoubleCheckPredicates(NativeRdb::RdbPredicates &rdbPredicate, int64_t tokenId,
        int32_t passCode);
    EXPORT static int32_t SetUpdateCoverValues(UpdateAlbumData &data, NativeRdb::ValuesBucket &values,
        const bool hiddenState);
    EXPORT static void UpdateAlbumCountFromDuplicateInfo(
        std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        std::unordered_map<int32_t, AlbumDuplicateInfo> &albumDuplicateInfoMap);
    EXPORT static void UpdateAnalysisAlbumCoverFromDuplicateInfo(
        std::shared_ptr<MediaLibraryRdbStore> rdbStore,
        const std::unordered_map<int32_t, AlbumDuplicateInfo> &albumDuplicateInfoMap);

private:
    static std::atomic<bool> isNeedRefreshAlbum;
    static std::atomic<bool> isInRefreshTask;
    static std::mutex sRefreshAlbumMutex_;
    static std::map<PhotoAlbumSubType, int32_t> subType2AlbumIdMap;
};
} // namespace OHOS::Media
#endif // OHOS_MEDIALIBRARY_RDB_UTILS_H
// LCOV_EXCL_STOP
