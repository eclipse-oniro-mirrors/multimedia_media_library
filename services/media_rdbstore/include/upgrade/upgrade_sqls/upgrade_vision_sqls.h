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

#ifndef UPGRADE_VISION_SQLS_H
#define UPGRADE_VISION_SQLS_H
// table name need to be added here
#define TABLE_TAB_ANALYSIS_LABEL "tab_analysis_label"
#define TABLE_TAB_ANALYSIS_TOTAL "tab_analysis_total"
#define TABLE_TAB_ANALYSIS_OCR "tab_analysis_ocr"
#define TABLE_TAB_ANALYSIS_AFFECTIVE "tab_analysis_affective"
#define TABLE_TAB_ANALYSIS_AESTHETICS_SCORE "tab_analysis_aesthetics_score"
#define TABLE_TAB_ANALYSIS_IMAGE_FACE "tab_analysis_image_face"
#define TABLE_TAB_ANALYSIS_SALIENCY_DETECT "tab_analysis_saliency_detect"
#define TABLE_TAB_ANALYSIS_PHOTO_BEHAVIOR "tab_analysis_photo_behavior_info"
#define TABLE_TAB_ANALYSIS_PET_FACE "tab_analysis_pet_face"
#define TABLE_TAB_ANALYSIS_PET_TAG "tab_analysis_pet_tag"
// column name should be added here
#define COLUMN_ANALYSIS_CAPTION "caption"
#define COLUMN_OCR_TIME "ocr_time"
#define COLUMN_OCR_SUBTYPE "ocr_subtype"
#define COLUMN_IS_CLS_SCHED "is_cls_sched"
#define COLUMN_IS_SHEET "is_sheet"
#define COLUMN_CLS_SCHED_VERSION "cls_sched_version"
#define COLUMN_CLS_SCHED "cls_sched"
#define COLUMN_SHEET "sheet"
#define COLUMN_VALENCE_SCORE "valence_score"
#define COLUMN_AROUSAL_SCORE "arousal_score"
#define COLUMN_AUTHENTICITY "authenticity"
#define COLUMN_ATMOSPHERE "atmosphere"
#define COLUMN_AFFECTIVE_EMOTION "emotion"
#define COLUMN_INTERESTINGNESS "interestingness"
#define COLUMN_CUTENESS "cuteness"
#define COLUMN_AFFECTIVE_CAPTION "caption"
#define COLUMN_AFFECTIVE_DETECTOR_VERSION "affective_detector_version"
#define COLUMN_AFFECTIVE_DETECTOR "affective_detector"
#define COLUMN_NARRATIVE_TAGS "narrative_tags"
#define COLUMN_NARRATIVE_SCORE "narrative_score"
#define COLUMN_PORTRAIT_TAGS "portrait_tags"
#define COLUMN_PORTRAIT_SCORE "portrait_score"
#define COLUMN_COMPOSITION_TAGS "composition_tags"
#define COLUMN_COMPOSITION_SCORE "composition_score"
#define COLUMN_QUALITY_TAGS "quality_tags"
#define COLUMN_QUALITY_SCORE "quality_score"
#define COLUMN_AESTHETICS_CAPTION "caption"
#define COLUMN_VLM_SCORE "vlm_score"
#define COLUMN_AESTHETICS_VLM_VERSION "aesthetics_vlm_version"
#define COLUMN_FACIAL_EXPRESSION_SCORE "facial_expression_score"
#define COLUMN_FACIAL_EXPRESSION_DETAIL "facial_expression_detail"
#define COLUMN_FACIAL_EXPRESSION_VERSION "facial_expression_version"
#define COLUMN_AESTHETICS_VLM "aesthetics_vlm"
#define COLUMN_FACIAL_DETECTION "facial_detection"
#define COLUMN_MAIN_CHARACTER_AREA "main_character_area"
#define COLUMN_MAIN_CHARACTER_VERSION "main_character_version"
#define COLUMN_PET_BEAUTY_BOUNDER_VERSION "beauty_bounder_version"
#define COLUMN_PET_JOINT_BEAUTY_BOUNDER_X "joint_beauty_bounder_x"
#define COLUMN_PET_JOINT_BEAUTY_BOUNDER_Y "joint_beauty_bounder_y"
#define COLUMN_PET_JOINT_BEAUTY_BOUNDER_WIDTH "joint_beauty_bounder_width"
#define COLUMN_PET_JOINT_BEAUTY_BOUNDER_HEIGHT "joint_beauty_bounder_height"
#define COLUMN_PET_GROUP_VERSION "group_version"
#define COLUMN_PET_CATEGORY_ID "category_id"
#define COLUMN_PET_FACE_LANDMARKS "face_landmarks"
#define COLUMN_PET_FACE_SCORE "face_score"
#define COLUMN_PET_CATEGORY_PROB "category_prob"
#define COLUMN_PET_FACE_SCORE_VERSION "face_score_version"
#define COLUMN_PET_IS_EXCLUDED "is_excluded"
#define COLUMN_PET_FACE_CLARITY "face_clarity"
#define COLUMN_PET_FACE_LUMINANCE "face_luminance"
#define COLUMN_PET_FACE_SATURATION "face_saturation"
#define COLUMN_PET_SELF "self"
// trigger name should be added here
#define TRIGGER_ANALYSIS_UPDATE_SEARCH_TRIGGER "analysis_update_search_trigger"
#define TRIGGER_PORTRAIT_NICKNAME_DELETE "portrait_nickname_delete_trigger"
#define TRIGGER_ANALYSIS_ALBUM_UPDATE_SEARCH "analysis_album_update_search_trigger"
#define TRIGGER_ANALYSIS_ALBUM_UPDATE_ALBUM_STATUS "analysis_album_update_album_status_trigger"
// index name should be added here
#define INDEX_PET_TAG_ID "pet_tag_id_index"

// sqls only execute in upgrade progress should be added here
#define SQL_CREATE_TAB_ANALYSIS_OCR \
    "CREATE TABLE IF NOT EXISTS tab_analysis_ocr (" \
    "id INTEGER PRIMARY KEY AUTOINCREMENT, " \
    "file_id INT UNIQUE, " \
    "ocr_text TEXT, " \
    "ocr_version TEXT, " \
    "ocr_text_msg TEXT, " \
    "width INT, " \
    "height INT, " \
    "analysis_version TEXT)"

#define SQL_CREATE_TAB_ANALYSIS_LABEL \
    "CREATE TABLE IF NOT EXISTS tab_analysis_label (" \
    "id INTEGER PRIMARY KEY AUTOINCREMENT, " \
    "file_id INT UNIQUE, " \
    "category_id INT, " \
    "sub_label TEXT, " \
    "prob REAL, " \
    "feature TEXT, " \
    "sim_result TEXT, " \
    "label_version TEXT, " \
    "saliency_sub_prob TEXT, " \
    "analysis_version TEXT, " \
    "caption_result TEXT, " \
    "caption_version TEXT, " \
    "search_tag_type TEXT DEFAULT '', " \
    "search_tag_vector BLOB, " \
    "significance_score INT, " \
    "significance_score_version TEXT)"

#define SQL_CREATE_TAB_ANALYSIS_AESTHETICS \
    "CREATE TABLE IF NOT EXISTS tab_analysis_aesthetics (" \
    "id INTEGER PRIMARY KEY AUTOINCREMENT, " \
    "file_id INT UNIQUE, " \
    "aesthetics_score INT, " \
    "aesthetics_version TEXT, " \
    "prob REAL, " \
    "analysis_version TEXT, " \
    "selected_flag INT, " \
    "selected_algo_version TEXT, " \
    "selected_status INT, " \
    "negative_flag INT, " \
    "negative_algo_version TEXT, " \
    "aesthetics_all_version TEXT, " \
    "aesthetics_score_all INT NOT NULL DEFAULT 0, " \
    "is_filtered_hard BOOLEAN NOT NULL DEFAULT 0, " \
    "clarity_score_all DOUBLE NOT NULL DEFAULT 0, " \
    "saturation_score_all DOUBLE NOT NULL DEFAULT 0, " \
    "luminance_score_all DOUBLE NOT NULL DEFAULT 0, " \
    "semantics_score DOUBLE NOT NULL DEFAULT 0, " \
    "is_black_white_stripe BOOLEAN NOT NULL DEFAULT 0, " \
    "is_blurry BOOLEAN NOT NULL DEFAULT 0, " \
    "is_mosaic BOOLEAN NOT NULL DEFAULT 0)"

#define SQL_CREATE_TAB_ANALYSIS_TOTAL \
    "CREATE TABLE IF NOT EXISTS tab_analysis_total (" \
    "id INTEGER PRIMARY KEY AUTOINCREMENT, " \
    "file_id INT UNIQUE, " \
    "status INT, " \
    "ocr INT, " \
    "label INT, " \
    "aesthetics_score INT)"

#define SQL_CREATE_VISION_UPDATE_TRIGGER \
    "CREATE TRIGGER IF NOT EXISTS update_vision_trigger AFTER UPDATE ON Photos " \
    "FOR EACH ROW " \
    "WHEN ((NEW.date_trashed > 0 AND OLD.date_trashed = 0) " \
    "OR (NEW.date_trashed = 0 AND OLD.date_trashed > 0)) " \
    "AND (NEW.MEDIA_TYPE = 1 OR NEW.MEDIA_TYPE = 2) " \
    "BEGIN " \
    "UPDATE tab_analysis_total " \
    "SET status = " \
    "(CASE WHEN NEW.date_trashed > 0 THEN 2 ELSE 0 END) " \
    "WHERE file_id = OLD.file_id; " \
    "UPDATE tab_analysis_video_total " \
    "SET status = " \
    "(CASE WHEN NEW.date_trashed > 0 THEN 2 ELSE 0 END) " \
    "WHERE file_id = OLD.file_id AND OLD.media_type = 2; " \
    "END"

#define SQL_CREATE_VISION_DELETE_TRIGGER \
    "CREATE TRIGGER IF NOT EXISTS delete_vision_trigger AFTER DELETE ON Photos " \
    "FOR EACH ROW " \
    "BEGIN " \
    "UPDATE tab_analysis_total " \
    "SET status = -1 " \
    "WHERE file_id = OLD.file_id; " \
    "UPDATE tab_analysis_video_total " \
    "SET status = -1 " \
    "WHERE file_id = OLD.file_id AND OLD.media_type = 2;" \
    "END"

#define SQL_CREATE_VISION_INSERT_TRIGGER \
    "CREATE TRIGGER IF NOT EXISTS insert_vision_trigger AFTER INSERT ON Photos " \
    "FOR EACH ROW " \
    "WHEN NEW.MEDIA_TYPE = 1 " \
    "BEGIN " \
    "INSERT INTO tab_analysis_total (" \
    "file_id, status, ocr, " \
    "aesthetics_score, " \
    "label) " \
    "VALUES (" \
    "NEW.file_id, 0, 0," \
    "(CASE WHEN NEW.subtype = 1 THEN -1 ELSE 0 END)," \
    "(CASE WHEN NEW.subtype = 1 THEN -1 ELSE 0 END)); " \
    "END"

#define SQL_INIT_TAB_ANALYSIS_TOTAL \
    "INSERT INTO tab_analysis_total (" \
    "file_id, " \
    "status, " \
    "ocr, " \
    "aesthetics_score, " \
    "label) " \
    "SELECT file_id," \
    "CASE WHEN date_trashed > 0 THEN 2 ELSE 0 END," \
    "0," \
    "CASE WHEN subtype = 1 THEN -1 ELSE 0 END," \
    "CASE WHEN subtype = 1 THEN -1 ELSE 0 END" \
    "FROM Photos WHERE MEDIA_TYPE = 1"

#define SQL_UPGRADE_CREATE_TAB_ANALYSIS_CAPTION \
    "CREATE TABLE IF NOT EXISTS tab_analysis_caption (" \
    "file_id INTEGER PRIMARY KEY, " \
    "caption TEXT, " \
    "caption_version TEXT, " \
    "caption_vector TEXT, " \
    "analysis_version TEXT)"

#define SQL_UPGRADE_CREATE_TAB_ANALYSIS_PHOTO_BEHAVIOR_INFO \
    "CREATE TABLE IF NOT EXISTS tab_analysis_photo_behavior_info (" \
    "file_id INTEGER PRIMARY KEY, " \
    "score INT DEFAULT -1, " \
    "behavior INT DEFAULT 0, " \
    "view BLOB DEFAULT NULL, " \
    "deepview BLOB DEFAULT NULL, " \
    "behavior_time BIGINT, " \
    "expired_flag INT DEFAULT 0, " \
    "need_update_score INT DEFAULT 0, " \
    "version TEXT DEFAULT '1.0')"

#define SQL_UPGRADE_CREATE_ANALYSIS_UPDATE_SEARCH_TRIGGER \
    "CREATE TRIGGER IF NOT EXISTS analysis_update_search_trigger AFTER UPDATE " \
    " OF status, ocr, label, face, caption" \
    " ON tab_analysis_total FOR EACH ROW " \
    " WHEN (NEW.status = 1" \
    " OR NEW.ocr = 1 OR NEW.label = 1 OR NEW.face > 2 OR NEW.caption = 1)" \
    " BEGIN " \
    " UPDATE tab_analysis_search_index" \
    " SET cv_status = " \
    " CASE WHEN (NEW.status = 1) THEN 0" \
    " ELSE 2 END" \
    " WHERE  (file_id = old.file_id " \
    " AND cv_status = 1" \
    " AND EXISTS (SELECT 1 FROM Photos WHERE file_id = old.file_id AND media_type != 2));" \
    " END;"

#define SQL_UPGRADE_CREATE_PORTRAIT_NICKNAME_DELETE_TRIGGER "\
    CREATE TRIGGER IF NOT EXISTS portrait_nickname_delete_trigger \
    AFTER DELETE ON AnalysisAlbum \
    FOR EACH ROW WHEN OLD.album_subtype IN (4102, 4106) \
    BEGIN \
        DELETE FROM tab_analysis_nick_name WHERE album_id = OLD.album_id; \
    END;"

#define SQL_UPGRADE_CREATE_ANALYSIS_ALBUM_UPDATE_SEARCH_TRIGGER \
    "CREATE TRIGGER IF NOT EXISTS analysis_album_update_search_trigger" \
    " AFTER UPDATE OF album_name, is_me, relationship" \
    " ON AnalysisAlbum" \
    " FOR EACH ROW WHEN (NEW.album_subtype IN (4102, 4106))" \
    " BEGIN " \
    " UPDATE tab_analysis_search_index" \
    " SET cv_status = 0 " \
    " WHERE (file_id IN( " \
    " SELECT map_asset" \
    " FROM AnalysisPhotoMap" \
    " WHERE (old.album_id = AnalysisPhotoMap.map_album)" \
    ")); END;"

#define SQL_UPGRADE_CREATE_ANALYSIS_ALBUM_UPDATE_ALBUM_STATUS_TRIGGER \
    "CREATE TRIGGER IF NOT EXISTS analysis_album_update_album_status_trigger" \
    " AFTER UPDATE OF album_name, is_me, relationship, cover_uri, rank, tag_id, " \
    "user_operation, group_tag, user_display_level" \
    " ON AnalysisAlbum" \
    " FOR EACH ROW WHEN (NEW.album_subtype IN (4102, 4106))" \
    " BEGIN " \
    " UPDATE tab_analysis_search_index" \
    " SET album_status = CASE WHEN album_status != 0 THEN 2 ELSE album_status END " \
    " WHERE (file_id IN( " \
    " SELECT map_asset" \
    " FROM AnalysisPhotoMap" \
    " WHERE (old.album_id = AnalysisPhotoMap.map_album)" \
    ")); END;"

#define SQL_UPGRADE_CREATE_PET_TAG_ID_INDEX \
    "CREATE INDEX IF NOT EXISTS pet_tag_id_index ON tab_analysis_pet_face (pet_tag_id) WHERE pet_tag_id LIKE 'pet%'"

#endif // UPGRADE_VISION_SQLS_H