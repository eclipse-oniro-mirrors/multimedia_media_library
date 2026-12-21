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

#ifndef OHOS_MEDIA_REVERSE_CLONE_KVSTORE_ABSORBER_H
#define OHOS_MEDIA_REVERSE_CLONE_KVSTORE_ABSORBER_H

#include <string>
#include <memory>
#include "rdb_store.h"
#include "reverse_clone_restore/reverse_clone_resource_plan.h"
#include "medialibrary_kvstore.h"

namespace NativeRdb {
class RdbStore;
}

namespace OHOS {
namespace Media {

// Report which stores failed to open, even if rebuilding the thumbnails succeeds.
enum class ReverseCloneKvStoreAbsorbResult {
    SUCCESS = 0,
    MASTER_CORRUPTED,
    TEMP_CORRUPTED,
    BOTH_CORRUPTED,
    FAILED,
};

struct ReverseCloneKvStoreAbsorbStats {
    // AbsorbRetainedPhotos: key migration
    int32_t copiedMonth {0};
    int32_t copiedYear {0};
    int32_t keptMonth {0};
    int32_t keptYear {0};
    int32_t missingMonth {0};
    int32_t missingYear {0};
    int32_t failedMonth {0};
    int32_t failedYear {0};
    // AbsorbDuplicationPhotos: delete duplicate donor
    int32_t deletedMonth {0};
    int32_t deletedYear {0};
    int32_t skipped {0};
    // CopyAllFromTempToMaster: whole-store copy
    int32_t copyStoreSuccess {0};
    int32_t copyStoreFailed {0};
};

class ReverseCloneKvStoreAbsorber {
public:
    ReverseCloneKvStoreAbsorber() = default;
    ~ReverseCloneKvStoreAbsorber();
    ReverseCloneKvStoreAbsorbResult Init();
    bool Absorb(const std::shared_ptr<NativeRdb::RdbStore> &destRdb,
        const std::vector<ReverseCloneResourcePlan> &duplicatePlans);

private:
    ReverseCloneKvStoreAbsorbResult InitStores();
    void RefreshThumbnail();
    void Close();
    void ResetThumbnailStatus(const std::shared_ptr<NativeRdb::RdbStore> &rdb, int32_t fileId);
    int32_t AbsorbRetainedPhotos(const std::shared_ptr<NativeRdb::RdbStore> &destRdb,
        ReverseCloneKvStoreAbsorbStats &stats);
    void AbsorbRetainedPhoto(int32_t currentFileId, int32_t originalFileId,
        int64_t dateTaken, ReverseCloneKvStoreAbsorbStats &stats,
        const std::shared_ptr<NativeRdb::RdbStore> &destRdb);
    int32_t AbsorbDuplicatePhotos(const std::vector<ReverseCloneResourcePlan> &plans,
        ReverseCloneKvStoreAbsorbStats &stats);
    void DeleteDonorKeyFromStores(const std::string &deleteKey, ReverseCloneKvStoreAbsorbStats &stats);
    int32_t CopyAllFromTempToMaster(ReverseCloneKvStoreAbsorbStats &stats);

    struct StorePair {
        std::shared_ptr<MediaLibraryKvStore> master;
        std::shared_ptr<MediaLibraryKvStore> temp;
        const char *name;
    };
    StorePair monthStores_;
    StorePair yearStores_;
    std::string masterBaseDir_;
    std::string tempBaseDir_;
};

}
} // namespace OHOS::Media

#endif // OHOS_MEDIA_REVERSE_CLONE_KVSTORE_ABSORBER_H
