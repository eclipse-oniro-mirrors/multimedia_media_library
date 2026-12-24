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
#define MLOG_TAG "MediaLibraryMetaRecovery"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>

#include "global_scanner.h"
#include "media_unique_number_column.h"
#include "medialibrary_db_const.h"
#include "medialibrary_rdb_utils.h"
#include "medialibrary_rdbstore.h"
#include "medialibrary_unistore_manager.h"
#include "media_log.h"
#include "medialibrary_errno.h"
#include "medialibrary_type_const.h"
#include "photo_album_column.h"
#include "rdb_predicates.h"

#include "rebuild_import_promoter.h"
#include "rebuild_staging_calibrator.h"

namespace OHOS::Media {

using namespace std;
using namespace Rebuild;
using json = nlohmann::json;

static int32_t ParseUniqueNumberFromPath(const string &path)
{
    const size_t slashPos = path.find_last_of('/');
    const string fileName = (slashPos == string::npos) ? path : path.substr(slashPos + 1);
    const size_t dotPos = fileName.find_last_of('.');
    const string stem = (dotPos == string::npos) ? fileName : fileName.substr(0, dotPos);
    const size_t underPos = stem.find_last_of('_');
    if (underPos == string::npos || underPos + 1 >= stem.size()) {
        return 0;
    }
    const string_view numPart(stem.data() + underPos + 1, stem.size() - underPos - 1);
    int32_t value = 0;
    const auto parsed = from_chars(numPart.data(), numPart.data() + numPart.size(), value);
    if (parsed.ec != std::errc() || parsed.ptr != numPart.data() + numPart.size() || value <= 0) {
        return 0;
    }
    return value;
}

struct UniqueNumberCounter {
    int32_t largestNumber {0};
    int32_t fileCount {0};

    void Add(int32_t number)
    {
        ++fileCount;
        largestNumber = std::max(largestNumber, number);
    }

    int32_t Watermark() const
    {
        return std::max(largestNumber, fileCount);
    }
};

struct UniqueNumberStats {
    UniqueNumberCounter image;
    UniqueNumberCounter video;
    UniqueNumberCounter audio;
};

static int32_t ReadUniqueNumberStats(NativeRdb::RdbStore &stage, UniqueNumberStats &stats)
{
    auto rows = stage.QuerySql("SELECT media_type, data FROM Photos");
    CHECK_AND_RETURN_RET_LOG(rows != nullptr, E_HAS_DB_ERROR, "CalibrateUniqueNumber: query Photos failed");
    int32_t cursorRc;
    while ((cursorRc = rows->GoToNextRow()) == NativeRdb::E_OK) {
        int32_t mediaType = 0;
        string dataPath;
        bool isNull = false;
        int32_t readRc = rows->IsColumnNull(1, isNull);
        if (readRc == NativeRdb::E_OK && isNull) { continue; }
        if (readRc == NativeRdb::E_OK) { readRc = rows->GetInt(0, mediaType); }
        if (readRc == NativeRdb::E_OK) { readRc = rows->GetString(1, dataPath); }
        if (readRc != NativeRdb::E_OK) {
            rows->Close();
            return readRc;
        }
        const int32_t parsed = ParseUniqueNumberFromPath(dataPath);
        if (mediaType == static_cast<int32_t>(MediaType::MEDIA_TYPE_IMAGE)) {
            stats.image.Add(parsed);
        } else if (mediaType == static_cast<int32_t>(MediaType::MEDIA_TYPE_VIDEO)) {
            stats.video.Add(parsed);
        } else if (mediaType == static_cast<int32_t>(MediaType::MEDIA_TYPE_AUDIO)) {
            stats.audio.Add(parsed);
        }
    }
    rows->Close();
    CHECK_AND_RETURN_RET_LOG(cursorRc == NativeRdb::E_ROW_OUT_RANGE, cursorRc,
        "CalibrateUniqueNumber: Photos cursor failed, rc=%{public}d", cursorRc);

    return E_OK;
}

int32_t CalibrateUniqueNumberInStagingDb(NativeRdb::RdbStore &stage)
{
    UniqueNumberStats stats;
    const int32_t scanRc = ReadUniqueNumberStats(stage, stats);
    CHECK_AND_RETURN_RET(scanRc == E_OK, scanRc);
    const int32_t imageWatermark = stats.image.Watermark();
    const int32_t videoWatermark = stats.video.Watermark();
    const int32_t audioWatermark = stats.audio.Watermark();
    const auto watermarks = std::array{
        std::pair{"image", imageWatermark},
        std::pair{"video", videoWatermark},
        std::pair{"audio", audioWatermark},
    };
    const string sql = "UPDATE " + ASSET_UNIQUE_NUMBER_TABLE + " SET " + UNIQUE_NUMBER + " = MAX(" + UNIQUE_NUMBER +
        ", ?) WHERE " + ASSET_MEDIA_TYPE + " = ?";
    for (const auto &[typeName, watermark] : watermarks) {
        if (watermark <= 0) {
            continue;
        }
        const int32_t rc = stage.ExecuteSql(sql,
            {NativeRdb::ValueObject(watermark), NativeRdb::ValueObject(string(typeName))});
        CHECK_AND_RETURN_RET_LOG(rc == NativeRdb::E_OK, rc,
            "CalibrateUniqueNumber failed for %{public}s=%{public}d, rc=%{public}d", typeName, watermark, rc);
    }
    MEDIA_INFO_LOG("CalibrateUniqueNumber done: image=%{public}d video=%{public}d audio=%{public}d",
        imageWatermark, videoWatermark, audioWatermark);
    return E_OK;
}

static int32_t RestoreCloudEnhancementAssociation(NativeRdb::RdbStore &store)
{
    // A composite photo carries both versions itself. Never re-use the old paired photo's file_id.
    return store.ExecuteSql("UPDATE Photos SET strong_association=? "
        "WHERE media_type=? AND composite_display_status BETWEEN ? AND ?",
        {NativeRdb::ValueObject(static_cast<int32_t>(StrongAssociationType::CLOUD_ENHANCEMENT)),
        NativeRdb::ValueObject(static_cast<int32_t>(MEDIA_TYPE_IMAGE)),
        NativeRdb::ValueObject(static_cast<int32_t>(CompositeDisplayStatus::ORIGINAL)),
        NativeRdb::ValueObject(static_cast<int32_t>(CompositeDisplayStatus::ENHANCED_EDIT))});
}

int32_t RefreshLegacyAlbumCount()
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET_LOG(rdbStore != nullptr, E_HAS_DB_ERROR, "RefreshAlbumCount: failed to get rdb store handler");

    MediaLibraryRdbUtils::UpdateSystemAlbumInternal(rdbStore, {}, false);
    MediaLibraryRdbUtils::UpdateSysAlbumHiddenState(rdbStore);
    MediaLibraryRdbUtils::UpdateUserAlbumByUri(rdbStore, {}, false, false);
    MediaLibraryRdbUtils::UpdateSourceAlbumByUri(rdbStore, {}, false, false);
    MediaLibraryRdbUtils::UpdateShareAlbumByUri(rdbStore, {}, false, false);
    MediaLibraryRdbUtils::UpdateAnalysisAlbumByUri(rdbStore, {});
    return E_OK;
}

static int32_t RepairRecoveryOwnerAlbums(NativeRdb::RdbStore &store)
{
    int32_t albumId = 0;
    const int32_t rc = GlobalScanner::EnsureRecoveryOtherAlbum(store, albumId);
    if (rc != E_OK) {
        MEDIA_ERR_LOG("[REBUILD] cannot create other album, rc=%{public}d; fallback owner=0", rc);
    }
    int64_t changed = 0;
    const int32_t updateRc = store.ExecuteForChangedRowCount(changed,
        "UPDATE Photos SET owner_album_id=?,metadata_flags=? WHERE "
        "owner_album_id IS NULL OR owner_album_id=0 OR NOT EXISTS "
        "(SELECT 1 FROM PhotoAlbum WHERE album_id=Photos.owner_album_id)",
        {NativeRdb::ValueObject(albumId),
         NativeRdb::ValueObject(static_cast<int32_t>(MetadataFlags::TYPE_DIRTY))});
    MEDIA_INFO_LOG("[REBUILD] repair_owner_albums rc=%{public}d changed=%{public}lld", updateRc,
        static_cast<long long>(changed));
    return updateRc;
}

static int32_t RemoveRecoveryEmptyCloudAlbums(NativeRdb::RdbStore &store)
{
    // Local/system/other albums and albums with assets are protected, including deleted rows.
    const string sql = "DELETE FROM PhotoAlbum WHERE album_type IN (?,?) "
        "AND is_local IS NOT NULL AND is_local != 1 "
        "AND COALESCE(LOWER(lpath),'') != LOWER(?) "
        "AND NOT EXISTS (SELECT 1 FROM Photos WHERE owner_album_id=PhotoAlbum.album_id)";
    int64_t removed = 0;
    const int32_t rc = store.ExecuteForChangedRowCount(removed, sql,
        {NativeRdb::ValueObject(static_cast<int32_t>(PhotoAlbumType::USER)),
         NativeRdb::ValueObject(static_cast<int32_t>(PhotoAlbumType::SOURCE)),
         NativeRdb::ValueObject(string("/Pictures/其它"))});
    MEDIA_INFO_LOG("[REBUILD] remove_empty_cloud_albums rc=%{public}d removed=%{public}lld", rc,
        static_cast<long long>(removed));
    return rc;
}

static int32_t RemoveCompletedMetaCursorTable(NativeRdb::RdbStore &store)
{
    int64_t exists = 0;
    const int32_t existsRc = store.ExecuteAndGetLong(exists,
        "SELECT COUNT(1) FROM sqlite_master WHERE type='table' AND name='media_rebuild_meta_cursor'");
    CHECK_AND_RETURN_RET(existsRc == E_OK, existsRc);
    if (exists == 0) { return E_OK; }
    int64_t pending = -1;
    const int32_t countRc = store.ExecuteAndGetLong(pending, "SELECT COUNT(1) FROM media_rebuild_meta_cursor");
    CHECK_AND_RETURN_RET(countRc == E_OK, countRc);
    CHECK_AND_RETURN_RET_LOG(pending == 0, E_HAS_DB_ERROR, "[REBUILD] temporary Meta cursor has unfinished buckets");
    return store.ExecuteSql("DROP TABLE IF EXISTS media_rebuild_meta_cursor");
}

int32_t VerifyRecoveryStagingForImport(NativeRdb::RdbStore &store)
{
    const int32_t cursorRc = RemoveCompletedMetaCursorTable(store);
    CHECK_AND_RETURN_RET_LOG(cursorRc == E_OK, cursorRc, "[REBUILD] temporary Meta cursor cleanup failed");
    const int32_t dropRc = GlobalScanner::DropLakeRecoveryIndex(store);
    CHECK_AND_RETURN_RET_LOG(dropRc == E_OK, dropRc,
        "[REBUILD] temporary lake index cleanup failed rc=%{public}d", dropRc);
    int64_t count = -1;
    const int32_t queryRc = store.ExecuteAndGetLong(count,
        "SELECT COUNT(1) FROM sqlite_master WHERE type='index' AND name='idx_rebuild_tmp_storage_path'");
    CHECK_AND_RETURN_RET_LOG(queryRc == E_OK && count == 0, queryRc == E_OK ? E_HAS_DB_ERROR : queryRc,
        "[REBUILD] cannot verify absence of temporary lake index, rc=%{public}d count=%{public}lld",
        queryRc, static_cast<long long>(count));
    return CheckRecoverySchemaVersion(store) ? E_OK : E_HAS_DB_ERROR;
}

static bool VerifyRefreshedAlbumCount(NativeRdb::RdbStore &store, NativeRdb::ResultSet &album)
{
    enum AlbumCountColumn {
        ALBUM_ID,
        ALBUM_TYPE,
        ALBUM_SUBTYPE,
        ALBUM_NAME,
        STORED_COUNT,
    };
    UpdateAlbumData info {};
    int32_t albumType = 0;
    int32_t storedCount = -1;
    if (album.GetInt(ALBUM_ID, info.albumId) != NativeRdb::E_OK ||
        album.GetInt(ALBUM_TYPE, albumType) != NativeRdb::E_OK ||
        album.GetInt(ALBUM_SUBTYPE, info.albumSubtype) != NativeRdb::E_OK ||
        album.GetString(ALBUM_NAME, info.albumName) != NativeRdb::E_OK ||
        album.GetInt(STORED_COUNT, storedCount) != NativeRdb::E_OK) {
        return false;
    }
    if (albumType == static_cast<int32_t>(PhotoAlbumType::SYSTEM) &&
        info.albumSubtype == static_cast<int32_t>(PhotoAlbumSubType::HIDDEN)) {
        return true;
    }

    NativeRdb::RdbPredicates predicates(PhotoColumn::PHOTOS_TABLE);
    MediaLibraryRdbUtils::GetAlbumCountAndCoverPredicates(info, predicates, false);
    auto countRows = store.Query(predicates, {CONST_MEDIA_COLUMN_COUNT_1});
    int32_t expectedCount = -1;
    const bool ok = countRows != nullptr && countRows->GoToFirstRow() == NativeRdb::E_OK &&
        countRows->GetInt(0, expectedCount) == NativeRdb::E_OK;
    if (countRows != nullptr) {
        countRows->Close();
    }
    if (!ok || storedCount != expectedCount) {
        MEDIA_ERR_LOG("[REBUILD] stage_finalize album count mismatch id=%{public}d subtype=%{public}d "
            "stored=%{public}d expected=%{public}d", info.albumId, info.albumSubtype, storedCount, expectedCount);
        return false;
    }
    return true;
}

static int32_t VerifyRefreshedAlbumCounts(NativeRdb::RdbStore &store)
{
    auto albums = store.QuerySql(
        "SELECT album_id, album_type, album_subtype, COALESCE(album_name, ''), COALESCE(count, -1) "
        "FROM PhotoAlbum WHERE album_type IN (0, 1024, 2048) AND COALESCE(dirty, 0) != 4");
    CHECK_AND_RETURN_RET_LOG(albums != nullptr, E_HAS_DB_ERROR,
        "[REBUILD] stage_finalize album verification query failed");
    int32_t cursorRc;
    while ((cursorRc = albums->GoToNextRow()) == NativeRdb::E_OK) {
        if (!VerifyRefreshedAlbumCount(store, *albums)) {
            albums->Close();
            return E_HAS_DB_ERROR;
        }
    }
    albums->Close();
    CHECK_AND_RETURN_RET_LOG(cursorRc == NativeRdb::E_ROW_OUT_RANGE, E_HAS_DB_ERROR,
        "[REBUILD] stage_finalize album verification cursor failed rc=%{public}d", cursorRc);
    return E_OK;
}

int32_t FinalizeRecoveryStaging(NativeRdb::RdbStore &store, const string &taskId)
{
    auto rdbStore = MediaLibraryUnistoreManager::GetInstance().GetRdbStore();
    CHECK_AND_RETURN_RET(MediaLibraryRdbStore::GetRawChecked().get() == &store && rdbStore != nullptr, E_HAS_DB_ERROR);
    int32_t rc = VerifyRecoveryStagingForImport(store);
    CHECK_AND_RETURN_RET(rc == E_OK, rc);
    rc = store.ExecuteSql("DROP TABLE IF EXISTS media_rebuild_checkpoint");
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "[REBUILD] stage_finalize DROP checkpoint rc=%{public}d", rc);
    rc = RepairRecoveryOwnerAlbums(store);
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "[REBUILD] stage_finalize RepairRecoveryOwnerAlbums rc=%{public}d", rc);
    rc = RemoveRecoveryEmptyCloudAlbums(store);
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc,
        "[REBUILD] stage_finalize RemoveRecoveryEmptyCloudAlbums rc=%{public}d", rc);
    rc = RestoreCloudEnhancementAssociation(store);
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "[REBUILD] restore composite associations rc=%{public}d", rc);
    CHECK_AND_RETURN_RET(RefreshLegacyAlbumCount() == E_OK, E_HAS_DB_ERROR);
    rc = VerifyRefreshedAlbumCounts(store);
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "[REBUILD] stage_finalize album verification rc=%{public}d", rc);
    rc = CalibrateUniqueNumberInStagingDb(store);
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "Stage calibration failed, rc=%{public}d", rc);
    rc = store.ExecuteSql("CREATE TABLE IF NOT EXISTS media_rebuild_commit(task_id TEXT PRIMARY KEY)");
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "[REBUILD] stage_finalize CREATE media_rebuild_commit rc=%{public}d", rc);
    rc = store.ExecuteSql("INSERT OR REPLACE INTO media_rebuild_commit(task_id) VALUES(?)",
        {NativeRdb::ValueObject(taskId)});
    CHECK_AND_RETURN_RET_LOG(rc == E_OK, rc, "[REBUILD] stage_finalize INSERT media_rebuild_commit rc=%{public}d", rc);
    MEDIA_INFO_LOG("[REBUILD] stage_finalize completed task=%{public}s", taskId.c_str());
    return E_OK;
}
} // namespace OHOS::Media
