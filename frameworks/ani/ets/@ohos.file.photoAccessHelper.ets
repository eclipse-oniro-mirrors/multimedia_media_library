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

import { AsyncCallback, Callback, BusinessError } from '@ohos.base';
import image from '@ohos.multimedia.image';
import dataSharePredicates from '@ohos.data.dataSharePredicates';
import relationalStore from '@ohos.data.relationalStore';
import AppContext from '@ohos.app.ability.application';
import Context from 'application.Context';
import { CustomColors } from '@ohos.arkui.theme';
import bundleManager from '@ohos.bundle.bundleManager';
import deviceinfo from '@ohos.deviceInfo';
import { UIContext } from '@ohos.arkui.UIContext';  
import rpc from '@ohos.rpc';
import Want from '@ohos.app.ability.Want';
import common from '@ohos.app.ability.common';
import { ValuesBucket } from '@ohos.data.ValuesBucket';

class SizeImpl implements image.Size {
  height: int = 0;
  width: int = 0;
}

let g_PickerContext: Context | undefined = undefined;
const MAX_DELETE_NUMBER = 300;
const MIN_DELETE_NUMBER = 1;
const MAX_CONFIRM_NUMBER = 100;
const MIN_CONFIRM_NUMBER = 1;
const SECONDS_OF_ONE_DAY = 86400;
const RETRY_COUNTER = 10;
const RECENT_PHOTO_INFO_DELAY_TIME = 70;
const RPC_TOKEN_RECENT_PHOTO_INFO = 'rpcRecentPhotoInfoServiceAbility';
const RPC_MSGID_RECENT_PHOTO_INFO = 1;
const RECENT_PHOTO_INFO_BUNDLE_NAME = 'com.ohos.photos';
const RECENT_PHOTO_INFO_ABILITY_NAME = 'RecentPhotoInfoAbility';
type RejectString = (e: BusinessError<string>) => void;

function delayFunc(time: int): Promise<void> {
  return new Promise<void>((resolve: (value: void | PromiseLike<void>) => void,
    reject: (reason: Error) => void ) => {
    setTimeout((): void => {
      resolve(undefined);
    }, time);
  });
}

function convertRecentMIMETypeToFilterType(mimeType: photoAccessHelper.PhotoViewMIMETypes | undefined): string {
  if (mimeType === undefined) {
    return 'FILTER_MEDIA_TYPE_ALL';
  }
  let type: photoAccessHelper.PhotoViewMIMETypes = mimeType;
  switch (type) {
    case photoAccessHelper.PhotoViewMIMETypes.IMAGE_TYPE:
      return 'FILTER_MEDIA_TYPE_IMAGE';
    case photoAccessHelper.PhotoViewMIMETypes.VIDEO_TYPE:
      return 'FILTER_MEDIA_TYPE_VIDEO';
    case photoAccessHelper.PhotoViewMIMETypes.MOVING_PHOTO_IMAGE_TYPE:
      return 'FILTER_MEDIA_TYPE_IMAGE_MOVING_PHOTO';
    default:
      return 'FILTER_MEDIA_TYPE_ALL';
  }
}

function businessError<T = void>(c: int, d?: string): BusinessError<T> {
  let err: BusinessError<T> = new BusinessError<T>();
  err.code = c;
  err.message = d ? d : "";
  return err;
}

const REBUILD_OPERATION_FAILED: int = 23800310;
const QUERY_OPERATION_FAILED: int = 23800301;

function runDatabaseOperation<T>(operation: () => T, errorCode: int): Promise<T> {
  return new Promise<T>((resolve: (value: T) => void, reject: (error: BusinessError<T>) => void): void => {
    const work = (): T | MediaLibraryAniError => {
      try {
        return operation();
      } catch (e) {
        return e as MediaLibraryAniError;
      }
    };
    taskpool.execute(work).then((result: Any): void => {
      if (result instanceof MediaLibraryAniError) {
        reject(businessError<T>(result.code as int, result.message));
      } else {
        resolve(result as T);
      }
    }, (error: Error): void => {
      reject(businessError<T>(errorCode, error.message));
    });
  });
}

function isNullish(d: Any): boolean {
  return (d === null || d === undefined) ? true : false;
}

function getBundleInfo() {
  let flags = bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_ABILITY | // for appName
    bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_HAP_MODULE | // for appName
    bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_SIGNATURE_INFO | // for appId
    bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION; // for appInfo
  let bundleInfo: bundleManager.BundleInfo;
  try {
    bundleInfo = bundleManager.getBundleInfoForSelfSync(flags);
  } catch (error) {
    console.error('photoAccessHelper failed to get bundle info.');
    return undefined;
  }
  if (((bundleInfo === undefined) || (bundleInfo.name === undefined)) ||
      ((bundleInfo.hapModulesInfo === undefined) || (bundleInfo.hapModulesInfo.length === 0)) ||
      (bundleInfo.signatureInfo === undefined) || (bundleInfo.appInfo === undefined)) {
    console.error('photoAccessHelper failed to get bundle info.');
    return undefined;
  }
  return bundleInfo;
}

class MediaLibraryAniError extends BusinessError {
  constructor(code: int, message: string) {
    super(code, new Error(message));
    this.code = code;
    this.message = message;
  }
}

export namespace photoAccessHelper {
  export interface Progress {
    readonly processed: number;
    readonly remain: number;
  }

  export interface ResultInfo {  
    readonly code: int;
    readonly result: Array<string|null>;
  }

  export type ProgressListener = (progress: Progress) => void;
  export type ResultListener = (result: ResultInfo) => void;

  export class TaskSignal {
    native cancel(): void;
  }

  export interface BatchOperationOptions {
    sizeProgressListener?: ProgressListener;
    countProgressListener?: ProgressListener;
    taskSignal?: TaskSignal;
    resultListener?: ResultListener;
    mode?: int;
  }

  loadLibraryWithPermissionCheck("photo_access_helper_ani", "@ohos.file.photoAccessHelper");
  native function getPhotoAccessHelperInner(context: Context): PhotoAccessHelper | null;
  native function getPhotoAccessHelperWithUserIdInner(context: Context, userId: int): PhotoAccessHelper | null;

  export function getPhotoAccessHelper(context: Context): PhotoAccessHelper | null {
    g_PickerContext = context;
    return getPhotoAccessHelperInner(context);
  }

  export function getPhotoAccessHelper(context: Context, userId: int): PhotoAccessHelper | null {
    g_PickerContext = context;
    return getPhotoAccessHelperWithUserIdInner(context, userId);
  }

  export enum RebuildState {
    IDLE = 0,
    REBUILDING = 1,
    CHECKING = 2,
    IMPORTING = 3,
    COMPLETED = 4,
    FAILED = 5
  }

  export interface RebuildOptions {}

  export interface RebuildInfo {
    metaSkippedCount: int;
    recoveredFromScanCount: int;
    fieldMismatchCount: int;
    consistentCount: int;
  }

  export interface RebuildProgressInfo {
    state: RebuildState;
    processedCount: int;
    errorCode: int;
    rebuildInfo?: RebuildInfo;
  }

  class RebuildInfoHandle implements RebuildInfo {
    metaSkippedCount: int;
    recoveredFromScanCount: int;
    fieldMismatchCount: int;
    consistentCount: int;

    constructor(metaSkipped: int, recovered: int, mismatch: int, consistent: int) {
      this.metaSkippedCount = metaSkipped;
      this.recoveredFromScanCount = recovered;
      this.fieldMismatchCount = mismatch;
      this.consistentCount = consistent;
    }
  }

  class RebuildProgressInfoHandle implements RebuildProgressInfo {
    state: RebuildState;
    processedCount: int;
    errorCode: int;
    rebuildInfo?: RebuildInfo;

    constructor(state: RebuildState, processedCount: int, errorCode: int, rebuildInfo: RebuildInfo | undefined) {
      this.state = state;
      this.processedCount = processedCount;
      this.errorCode = errorCode;
      this.rebuildInfo = rebuildInfo;
    }
  }

  export enum PhotoType {
    IMAGE = 1,
    VIDEO
  }

  export enum PhotoSubtype {
    DEFAULT = 0,
    SCREENSHOT = 1,
    CAMERA = 2,
    MOVING_PHOTO = 3,
    BURST = 4,
    CINEMATIC_VIDEO = 5,
    SLOW_MOTION_VIDEO = 6,
    SPATIAL_3DGS = 7,
    CINEMATIC_VIDEO_V2 = 8,
  }

  export enum DynamicRangeType {
    SDR = 0,
    HDR = 1
  }

  enum ThumbnailVisibility {
    INVISIBLE = 0,
    VISIBLE = 1
  }

  export enum PositionType {
    LOCAL = 1,
    CLOUD = 2,
    LOCAL_AND_CLOUD = 3
  }

  export enum AnalysisType {
    ANALYSIS_AESTHETICS_SCORE = 0,
    ANALYSIS_LABEL,
    ANALYSIS_OCR,
    ANALYSIS_FACE,
    ANALYSIS_OBJECT,
    ANALYSIS_RECOMMENDATION,
    ANALYSIS_SEGMENTATION,
    ANALYSIS_COMPOSITION,
    ANALYSIS_SALIENCY,
    ANALYSIS_DETAIL_ADDRESS,
    ANALYSIS_HUMAN_FACE_TAG,
    ANALYSIS_HEAD_POSITION,
    ANALYSIS_BONE_POSE,
    ANALYSIS_VIDEO_LABEL,
    ANALYSIS_HIGHLIGHT,
    ANALYSIS_MULTI_CROP,
    ANALYSIS_SEARCH_INDEX,
    ANALYSIS_SELECTED,
    ANALYSIS_DUPLICATE_SIMILARITY,
    ANALYSIS_NEGATIVE_EMOTION,
    ANALYSIS_FACE_AESTHETICS,
    ANALYSIS_MAGIC_EMOJI,
    ANALYSIS_AI_EDIT = 22
  }

  export enum AnalysisToolType {
    ANALYSIS_BASE_TOOL_TYPE = 0,
    IMAGE_RETRIEVAL_TOOL_TYPE = 1,
    NEGATIVE_FILTER_TOOL_TYPE = 2,
    FACE_RECOGNITION_TOOL_TYPE = 3,
    BATCH_SIMILARITY_SELECTION_TOOL_TYPE = 4,
    BALANCED_SELECTION_TOOL_TYPE = 5,
    COVER_GRID_SELECTION_TOOL_TYPE = 6,
    HIGHLIGHT_TOOL_TYPE = 7,
    SEARCH_TOOL_TYPE = 8,
    SELECTION_TOOL_TYPE = 9,
    PORTRAIT_ALBUM_TOOL_TYPE = 10,
    CLASSIFY_ALBUM_TOOL_TYPE = 11,
    SIMILARITY_CLEANING_TOOL_TYPE = 12,
    EDIT_RECOMMENDATION_TOOL_TYPE = 13,
    AI_SEARCH_TOOL_TYPE = 14,
    PET_FACE_ORIENTATION_TOOL_TYPE = 15
  }

  export interface AnalysisToolResult {
    errCode: int;
    result?: string;
  }

  class AnalysisToolResultHandle implements AnalysisToolResult {
    constructor() {}
    errCode: int = 0;
    result?: string;
  }

  export interface ToolInvokeConfig {
    type: AnalysisToolType;
    param?: string;
  }

  export interface ToolCancelConfig {
    taskId: string;
    param?: string;
  }

  export enum RecommendationType {
    QR_OR_BAR_CODE = 1,
    QR_CODE = 2,
    BAR_CODE = 3,
    ID_CARD = 4,
    PROFILE_PICTURE = 5,
    PASSPORT = 6,
    BANK_CARD = 7,
    DRIVER_LICENSE = 8,
    DRIVING_LICENSE = 9,
    FEATURED_SINGLE_PORTRAIT = 10,
    COLOR_STYLE_PHOTO = 12,
    CAT = 13,
    DOG = 14,
    ARCHITECTURE = 15,
    LANDSCAPE = 16,
    GAUSSIAN_SPLAT_3D = 17
  }

  export enum DeliveryMode {
    FAST_MODE = 0,
    HIGH_QUALITY_MODE = 1,
    BALANCE_MODE = 2
  }

  export enum CompatibleMode {
    ORIGINAL_FORMAT_MODE = 0,
    COMPATIBLE_FORMAT_MODE = 1
  }

  export enum PreferredCompatibleMode {
    DEFAULT = 0,
    CURRENT = 1,
    COMPATIBLE = 2
  }

  export interface MediaAssetProgressHandler {
    onProgress(progress: int): void;
  }

  export enum SourceMode {
    ORIGINAL_MODE = 0,
    EDITED_MODE = 1
  }

  export enum PhotoPermissionType {
    TEMPORARY_READ_IMAGEVIDEO = 0,
    PERSISTENT_READ_IMAGEVIDEO = 1
  }

  export enum MediaAssetPermissionState {
    URI_FORMAT_ERROR = 0,
    FILE_NOT_EXIST = 1,
    READ_PERMISSION = 2,
    NO_READ_PERMISSION = 3
  }

  export enum HideSensitiveType {
    HIDE_LOCATION_AND_SHOOTING_PARAM = 0,
    HIDE_LOCATION_ONLY = 1,
    HIDE_SHOOTING_PARAM_ONLY = 2,
    NO_HIDE_SENSITIVE_TYPE = 3
  }

  export enum AuthorizationMode {
    SHORT_TIME_AUTHORIZATION = 0
  }

  export enum CompleteButtonText {
    TEXT_DONE = 0,
    TEXT_SEND = 1,
    TEXT_ADD = 2,
  }

  export enum WatermarkType {
    DEFAULT = 0,
    BRAND_COMMON = 1,
    COMMON = 2,
    BRAND = 3,
  }

  enum SupportedImageFormat {
    AVFILE_FORMAT_JPG = 'jpg',
  }

export class ContextRecoveryInfo {
    albumUri: string;
    time: long;
    displayName: string;
    recommendationType: int;
    selectedRecommendationType: int;
    version: int;
    gridLevel?: GridLevel;
    sortRule?: string;
    fileSize?: int;
  }

  export enum FilterOperator {
    EQUAL_TO = 0,
    NOT_EQUAL_TO = 1,
    MORE_THAN = 2,
    LESS_THAN = 3,
    MORE_THAN_OR_EQUAL_TO = 4,
    LESS_THAN_OR_EQUAL_TO = 5,
    BETWEEN = 6,
  }

  class MimeTypeFilter {
    mimeTypeArray: Array<string>;
  }

  class FileSizeFilter {
    filterOperator: FilterOperator;
    fileSize: long;
    extraFileSize?: long;
  }

  class VideoDurationFilter {
      filterOperator: FilterOperator;
      videoDuration: int;
      extraVideoDuration?: int;
  }

  export interface RequestOptions {
    deliveryMode: DeliveryMode;
    sourceMode?: SourceMode;
    compatibleMode?: CompatibleMode;
    mediaAssetProgressHandler?: MediaAssetProgressHandler;
  }

  export interface MediaAssetDataHandler<T> {
    onDataPrepared(data: T | undefined, map?: Map<string, string>): void;
  }

  export interface QuickImageDataHandler<T> {
    onDataPrepared(data: T | undefined, imageSource: image.ImageSource, map: Map<string, string>): void;
  }


  export interface PhotoProxy {}

  type MediaAssetDataType = image.ImageSource | ArrayBuffer | MovingPhoto | boolean;
  type QuickImageDataType = image.Picture;

  interface requestVideoFileParam {
    asset: PhotoAsset;
    requestOptions: RequestOptions;
    fileUri: string;
    dataHandler: MediaAssetDataHandler<boolean>;
  }

  export interface AlbumOrder {
    albumId: int;
    albumOrder: int;
    orderSection: int;
    orderType: int;
    orderStatus: int;
  }

  interface AlbumChangeInfos {
    type: NotifyChangeType;
    albumChangeDatas: Array<AlbumChangeData>| null;
    isForRecheck: boolean;
  }

  class AlbumChangeInfosHandle implements AlbumChangeInfos {
    constructor() {}
    type: NotifyChangeType;
    albumChangeDatas: Array<AlbumChangeData>| null = null;
    isForRecheck: boolean;
  }

  interface AlbumChangeData {
    albumBeforeChange: AlbumChangeInfo | null;
    albumAfterChange: AlbumChangeInfo | null;
    version: long;
  }

  class AlbumChangeDataHandle implements AlbumChangeData {
    constructor() {}
    albumBeforeChange: AlbumChangeInfo | null = null;
    albumAfterChange: AlbumChangeInfo | null = null;
    version: long = 0;
  }

  interface AlbumChangeInfo {
    albumType: AlbumType;
    albumSubtype: AlbumSubtype;
    albumName: string;
    albumUri: string;
    imageCount: int;
    videoCount: int;
    count: int;
    coverUri: string;
    hiddenCount: int;
    hiddenCoverUri: string;
    isCoverChanged: boolean;
    isHiddenCoverChanged: boolean;
    coverInfo?: PhotoAssetChangeInfo;
    hiddenCoverInfo?: PhotoAssetChangeInfo;
  }

  class AlbumChangeInfoHandle implements AlbumChangeInfo {
    constructor() {}
    albumType: AlbumType;
    albumSubtype: AlbumSubtype;
    albumName: string = "";
    albumUri: string = "";
    imageCount: int = 0;
    videoCount: int = 0;
    count: int = 0;
    coverUri: string = "";
    hiddenCount: int = 0;
    hiddenCoverUri: string = "";
    isCoverChanged: boolean;
    isHiddenCoverChanged: boolean;
    coverInfo?: PhotoAssetChangeInfo;
    hiddenCoverInfo?: PhotoAssetChangeInfo;
  }

  interface PhotoAssetChangeInfos {
    type: NotifyChangeType;
    assetChangeDatas: Array<PhotoAssetChangeData> | null;
    isForRecheck: boolean;
  }

  class PhotoAssetChangeInfosHandle implements PhotoAssetChangeInfos {
    constructor() {}
    type: NotifyChangeType;
    assetChangeDatas: Array<PhotoAssetChangeData> | null = null;
    isForRecheck: boolean;
  }

  interface PhotoAssetChangeData {
    assetBeforeChange: PhotoAssetChangeInfo | null;
    assetAfterChange: PhotoAssetChangeInfo | null;
    isContentChanged: boolean;
    isDeleted: boolean;
    thumbnailChangeStatus: ThumbnailChangeStatus;
    version: long;
  }

  class PhotoAssetChangeDataHandle implements PhotoAssetChangeData {
    constructor() {}
    assetBeforeChange: PhotoAssetChangeInfo | null = null;
    assetAfterChange: PhotoAssetChangeInfo | null = null;
    isContentChanged: boolean;
    isDeleted: boolean;
    thumbnailChangeStatus: ThumbnailChangeStatus;
    version: long = 0;
  }

  enum ThumbnailChangeStatus {
    THUMBNAIL_NOT_EXISTS = 0,
    THUMBNAIL_ADD = 1,
    THUMBNAIL_UPDATE = 2,
    THUMBNAIL_NOT_CHANGE = 3
  }

  enum StrongAssociationType {
    NORMAL = 0,
    CLOUD_ENHANCEMENT = 1
  }

  export enum DeepOptimizeState {
    RUNNING = 0,
    COMPLETED = 1,
    FAILED = 2,
    STOPPED = 3,
    INTERRUPTED = 4
  }

  export interface DeepOptimizeSpaceProgressInfo {
    state: DeepOptimizeState;
    progress: number;
  }

  interface PhotoAssetChangeInfo {
    uri: string;
    mediaType: PhotoType;
    albumUri: string;
    fileId: int;
    dateDay: string;
    isFavorite: boolean;
    isHidden: boolean;
    strongAssociation: StrongAssociationType;
    thumbnailVisible: ThumbnailVisibility;
    dateTrashedMs: long;
    dateAddedMs: long;
    dateTakenMs: long;
  }

  class PhotoAssetChangeInfoHandle implements PhotoAssetChangeInfo {
    constructor() {}
    uri: string = "";
    mediaType: PhotoType;
    albumUri: string = "";
    fileId: int = 0;
    dateDay: string = "";
    isFavorite: boolean;
    isHidden: boolean;
    strongAssociation: StrongAssociationType;
    thumbnailVisible: ThumbnailVisibility;
    dateTrashedMs: long = 0;
    dateAddedMs: long = 0;
    dateTakenMs: long = 0;
  }

  export class AlbumOrderHandle implements AlbumOrder {
    albumId: int;
    albumOrder: int;
    orderSection: int;
    orderType: int;
    orderStatus: int;
    private nativeAlbumOrder: long = 0;

    constructor(nativePtr: long) {
      if (this.nativeAlbumOrder == 0) {
          this.nativeAlbumOrder = nativePtr;
          this.albumId = this.getAlbumId();
          this.albumOrder = this.getAlbumOrder();
          this.orderSection = this.getOrderSection();
          this.orderType = this.getOrderType();
          this.orderStatus = this.getOrderStatus();
      }
    }

    native getAlbumId(): int;
    native getAlbumOrder(): int;
    native getOrderSection(): int;
    native getOrderType(): int;
    native getOrderStatus(): int;
    native setAlbumId(): int;
    native setAlbumOrder(): int;
    native setOrderSection(): int;
    native setOrderType(): int;
    native setOrderStatus(): int;
}

  export class MediaAssetManager {
    static onMediaAssetDataPrepared(data: MediaAssetDataType,
      dataHandler: MediaAssetDataHandler<MediaAssetDataType>, map?: Map<string, string>): void {
      if (dataHandler !== undefined && dataHandler !== null) {
        dataHandler.onDataPrepared(data, map);
      }
    }

    static onQuickImageDataPrepared(data: QuickImageDataType, imageSource: image.ImageSource,
      map: Map<string, string>, dataHandler: QuickImageDataHandler<QuickImageDataType>): void {
      if (dataHandler !== undefined && dataHandler !== null) {
        dataHandler.onDataPrepared(data, imageSource, map);
      }
    }

    static onMediaAssetProgress(progress: int, progressHandler: MediaAssetProgressHandler): void {
      if (progressHandler !== undefined && progressHandler !== null) {
        progressHandler.onProgress(progress);
      }
    }

    static requestImage(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: MediaAssetDataHandler<image.ImageSource>): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = MediaAssetManager.requestImageInner(context, asset, requestOptions, dataHandler);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    static quickRequestImage(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: QuickImageDataHandler<image.Picture>): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = MediaAssetManager.quickRequestImageInner(context, asset, requestOptions, dataHandler);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    static requestImageData(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: MediaAssetDataHandler<ArrayBuffer>): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = MediaAssetManager.requestImageDataInner(context, asset, requestOptions, dataHandler);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    static requestCompositeAuxiliaryImageData(context: Context, asset: PhotoAsset,
      dataHandler: MediaAssetDataHandler<ArrayBuffer>): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = MediaAssetManager.requestCompositeAuxiliaryImageDataInner(context, asset, dataHandler);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    static requestMovingPhoto(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: MediaAssetDataHandler<MovingPhoto>): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = MediaAssetManager.requestMovingPhotoInner(context, asset, requestOptions, dataHandler);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    static cancelRequest(context: Context, requestId: string): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            MediaAssetManager.cancelRequestInner(context, requestId);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    static requestVideoFile(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      fileUri: string, dataHandler: MediaAssetDataHandler<boolean>): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          let param: requestVideoFileParam = {
            asset: asset,
            requestOptions: requestOptions,
            fileUri: fileUri,
            dataHandler: dataHandler
          };
          try {
            result = MediaAssetManager.requestVideoFileInner(context, param);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    static loadMovingPhoto( context: Context, imageFileUri: string, videoFileUri: string ): Promise<MovingPhoto> {
      return new Promise<MovingPhoto>((resolve: (v: MovingPhoto) => void, reject: RejectString) => {
        let cb = (): MovingPhoto | MediaLibraryAniError => {
          let result: MovingPhoto | MediaLibraryAniError;
          try {
            result = MediaAssetManager.loadMovingPhotoInner(context, imageFileUri, videoFileUri);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as MovingPhoto);
            }
          }
        });
      });
    }

    static loadSingleFileMovingPhoto(singleFileMovingPhotoUri: string): MovingPhoto {
      return MediaAssetManager.loadSingleFileMovingPhotoInner(singleFileMovingPhotoUri);
    }

    native static requestImageInner(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: MediaAssetDataHandler<image.ImageSource>): string;
    native static quickRequestImageInner(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: QuickImageDataHandler<image.Picture>): string;
    native static requestImageDataInner(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: MediaAssetDataHandler<ArrayBuffer>): string;
    native static requestCompositeAuxiliaryImageDataInner(context: Context, asset: PhotoAsset,
      dataHandler: MediaAssetDataHandler<ArrayBuffer>): string;
    native static requestMovingPhotoInner(context: Context, asset: PhotoAsset, requestOptions: RequestOptions,
      dataHandler: MediaAssetDataHandler<MovingPhoto>): string;
    native static cancelRequestInner(context: Context, requestId: string): void;
    native static requestVideoFileInner(context: Context, param: requestVideoFileParam): string;
    native static loadMovingPhotoInner(context: Context, imageFileUri: string, videoFileUri: string): MovingPhoto;
    native static loadSingleFileMovingPhotoInner(singleFileMovingPhotoUri: string): MovingPhoto;
  }

  export class SingleFileMovingPhotoUtil {

    constructor() {}
    /**
     * 识别文件是否为单文件动态照片。入参须为应用沙箱 file uri；
     * 媒体库 uri 直接返回 false；入参为空/非字符串/无法打开时抛出 23800151。
     */
    static isSingleFileMovingPhoto(movingPhotoFileUri: string): boolean {
      return SingleFileMovingPhotoUtil.isSingleFileMovingPhotoInner(movingPhotoFileUri);
    }

    /**
     * 将单文件动态照片拆分为静态图与视频两份文件，返回 [图片路径, 视频路径]。
     * 输出入参为父目录，图片命名为“源文件主名_decode + 图片后缀”，视频为“源文件主名_decode + .mp4”；
     * 目录内已存在同名文件时追加 _时间戳(ms)。
     */
    static unpackingSingleFileMovingPhoto(movingPhotoFileUri: string, outImageParentFolder: string,
      outVideoParentFolder: string): Array<string> {
      return SingleFileMovingPhotoUtil.unpackingSingleFileMovingPhotoInner(movingPhotoFileUri,
        outImageParentFolder, outVideoParentFolder);
    }

    /**
     * 将静态图与视频打包为单文件动态照片，返回生成的合一文件路径。
     * 输出入参为父目录，输出文件命名为图片原名；目录内已存在同名文件时追加 _时间戳(ms)。
     * 图片后缀仅支持 jpg/jpeg/heic/heif，视频后缀仅支持 mp4（大小写不敏感）。
     */
    static packingSingleFileMovingPhoto(imageUri: string, videoUri: string,
      outParentFolder: string): string {
      return SingleFileMovingPhotoUtil.packingSingleFileMovingPhotoInner(imageUri, videoUri, outParentFolder);
    }

    /** 获取视频段在合一文件中的起始字节偏移；入参须为应用沙箱 file uri，媒体库 uri 抛出 23800151。 */
    static getVideoOffset(movingPhotoFileUri: string): int {
      // native 侧返回 ani_long，需显式窄化为 int（'as int' 对数值类型已废弃）
      return Long.toInt(SingleFileMovingPhotoUtil.getVideoOffsetInner(movingPhotoFileUri));
    }

    static native isSingleFileMovingPhotoInner(movingPhotoFileUri: string): boolean;
    static native unpackingSingleFileMovingPhotoInner(movingPhotoFileUri: string, outImageParentFolder: string,
      outVideoParentFolder: string): Array<string>;
    static native packingSingleFileMovingPhotoInner(imageUri: string, videoUri: string,
      outParentFolder: string): string;
    static native getVideoOffsetInner(movingPhotoFileUri: string): long;
  }

  export type MemberType = int | long | double | string | boolean;

  export interface PhotoAsset {
    readonly uri: string;
    readonly photoType: PhotoType;
    readonly displayName: string;

    get(member: string): MemberType;
    set(member: string, value: string): void;
    commitModify(callback: AsyncCallback<void>): void;
    commitModify(): Promise<void>;
    open(mode: string, callback: AsyncCallback<number | undefined>): void;
    open(mode: string): Promise<number>;
    close(fd: number, callback: AsyncCallback<void>): void;
    close(fd: number): Promise<void>;
    getThumbnail(callback: AsyncCallback<image.PixelMap | undefined>): void;
    getThumbnail(size: image.Size, callback: AsyncCallback<image.PixelMap | undefined>): void;
    getThumbnail(size?: image.Size): Promise<image.PixelMap>;
    setFavorite(favoriteState: boolean, callback: AsyncCallback<void>): void;
    setFavorite(favoriteState: boolean): Promise<void>;
    setHidden(hiddenState: boolean, callback: AsyncCallback<void>): void;
    setHidden(hiddenState: boolean): Promise<void>;
    setUserComment(userComment: string, callback: AsyncCallback<void>): void;
    setUserComment(userComment: string): Promise<void>;
    getAnalysisData(analysisType: AnalysisType): Promise<string>;
    requestEditData(callback: AsyncCallback<string | undefined>): void;
    requestEditData(): Promise<string>;
    getEditData(): Promise<MediaAssetEditData>;
    clone(title: string): Promise<PhotoAsset>;
    convertImageFormat(title: string, imageFormat: SupportedImageFormat): Promise<PhotoAsset>;
    requestSource(callback: AsyncCallback<int | undefined>): void;
    requestSource(): Promise<int>;
    commitEditedAsset(editData: string, uri: string, callback: AsyncCallback<void>): void;
    commitEditedAsset(editData: string, uri: string): Promise<void>;
    revertToOriginal(callback: AsyncCallback<void>): void;
    revertToOriginal(): Promise<void>;
    requestPhoto(callback: AsyncCallback<image.PixelMap>): string | null;
    requestPhoto(options: RequestPhotoOptions, callback: AsyncCallback<image.PixelMap>): string | null;
    cancelPhotoRequest(requestId: string): void;
    getKeyFrameThumbnail(beginFrameTimeMs: long, type: ThumbnailType): Promise<image.PixelMap>;
    isEdited(callback: AsyncCallback<boolean | undefined>): void;
    isEdited(): Promise<boolean>;
    getThumbnailData(type: ThumbnailType): Promise<ArrayBuffer>;
    getExif(callback: AsyncCallback<string | undefined>): void;
    getExif(): Promise<string>;
    setPending(pendingState: boolean, callback: AsyncCallback<void>): void;
    setPending(pendingState: boolean): Promise<void>;
    // 临时兼容性兜底（system api）：无参重载，按原 assetCompatible 兜底行为
    createTemporaryCompatibleDuplicate(): Promise<void>;
    // 临时兼容性兜底重载（system api）：compatibleConfig 必选
    // 语义：字段表示是否需要转码，true=需要转码，false=不需要
    createTemporaryCompatibleDuplicate(compatibleConfig: TemporaryCompatibleConfig): Promise<void>;
  }

  class PhotoAssetHandle implements PhotoAsset {
    readonly uri: string = "";
    readonly photoType: PhotoType;
    readonly displayName: string = "";
    readonly captureId: int = 0;
    private nativePhotoAsset: long = 0;

    constructor(context: long) {
      if (this.nativePhotoAsset == 0) {
        this.nativePhotoAsset = context;
      }
    }

    private static native transferToDynamicPhotoAsset(input: PhotoAssetHandle): Any;
    private static native transferToStaticPhotoAsset(input: ESValue): PhotoAssetHandle;

    static transferDynamic(input: Object): Any {
      return PhotoAssetHandle.transferToDynamicPhotoAsset(input as PhotoAssetHandle);
    }
    static transferStatic(input: Any): Object {
      if (input === undefined || input === null) {
        throw new Error("Input is null or undefined");
      }
      let dyESValue: ESValue = ESValue.wrap(input);
      if( dyESValue === undefined || dyESValue === null) {
        throw new Error("Input is not a valid ESValue");
      }
      let output: PhotoAssetHandle = PhotoAssetHandle.transferToStaticPhotoAsset(dyESValue);
      if (output === null) {
        throw new Error("Failed to transfer to PhotoAssetHandle");
      }
      return output as Object;
    }

    native get(member: string): MemberType;

    native set(member: string, value: string): void;

    commitModify(callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.commitModifySync();
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    commitModify(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.commitModifySync();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    open(mode: string, callback: AsyncCallback<number | undefined>): void {
      let cb = (): MediaLibraryAniError | number => {
        let result: number | MediaLibraryAniError;
        try {
          result = this.openSync(mode);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as number);
          }
        }
      });
    }

    open(mode: string): Promise<number> {
      return new Promise<number>((resolve: (v: number) => void, reject: RejectString) => {
        let cb = (): number | MediaLibraryAniError => {
          let result: number | MediaLibraryAniError;
          try {
            result = this.openSync(mode);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as number);
            }
          }
        });
      });
    }

    close(fd: number, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.closeSync(fd);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    close(fd: number): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.closeSync(fd);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getThumbnail(callback: AsyncCallback<image.PixelMap | undefined>): void {
      let cb = (): MediaLibraryAniError | image.PixelMap => {
        let result: MediaLibraryAniError | image.PixelMap;
        try {
          result = this.getThumbnailSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as image.PixelMap);
          }
        }
      });
    }

    getThumbnail(size: image.Size, callback: AsyncCallback<image.PixelMap | undefined>): void {
      let cb = (): MediaLibraryAniError | image.PixelMap => {
        let result: MediaLibraryAniError | image.PixelMap;
        try {
          result = this.getThumbnailSync(size);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as image.PixelMap);
          }
        }
      });
    }

    getThumbnail(size?: image.Size): Promise<image.PixelMap> {
      return new Promise<image.PixelMap>((resolve: (v: image.PixelMap) => void, reject: RejectString) => {
        let cb = (): image.PixelMap | MediaLibraryAniError => {
          let result: image.PixelMap | MediaLibraryAniError;
          try {
            result = this.getThumbnailSync(size);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as image.PixelMap);
            }
          }
        });
      });
    }

    setFavorite(favoriteState: boolean, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.setFavoriteSync(favoriteState);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    setFavorite(favoriteState: boolean): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setFavoriteSync(favoriteState);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    setHidden(hiddenState: boolean, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.setHiddenSync(hiddenState);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    setHidden(hiddenState: boolean): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setHiddenSync(hiddenState);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    setUserComment(userComment: string, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.setUserCommentSync(userComment);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    setUserComment(userComment: string): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setUserCommentSync(userComment);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getAnalysisData(analysisType: AnalysisType): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.getAnalysisDataSync(analysisType);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    requestEditData(callback: AsyncCallback<string | undefined>): void {
      let cb = (): MediaLibraryAniError | string => {
        let result: string | MediaLibraryAniError;
        try {
          result = this.requestEditDataSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };

      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as string);
          }
        }
      });
    }

    requestEditData(): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.requestEditDataSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    getEditData(): Promise<MediaAssetEditData> {
      return new Promise<MediaAssetEditData>((resolve: (v: MediaAssetEditData) => void, reject: RejectString) => {
        let cb = (): MediaAssetEditData | MediaLibraryAniError => {
          let result: MediaAssetEditData | MediaLibraryAniError;
          try {
            result = this.getEditDataSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as MediaAssetEditData);
            }
          }
        });
      });
    }

    clone(title: string): Promise<PhotoAsset> {
      return new Promise<PhotoAsset>((resolve: (v: PhotoAsset) => void, reject: RejectString) => {
        let cb = (): PhotoAsset | MediaLibraryAniError => {
          let result: PhotoAsset | MediaLibraryAniError;
          try {
            result = this.cloneSync(title);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as PhotoAsset);
            }
          }
        });
      });
    }

    convertImageFormat(title: string, imageFormat: SupportedImageFormat): Promise<PhotoAsset> {
      return new Promise<PhotoAsset>((resolve: (v: PhotoAsset) => void, reject: RejectString) => {
        let cb = (): PhotoAsset | MediaLibraryAniError => {
          let result: PhotoAsset | MediaLibraryAniError;
          try {
            result = this.convertImageFormatInner(title, imageFormat);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as PhotoAsset);
            }
          }
        });
      });
    }

    requestSource(callback: AsyncCallback<int | undefined>): void {
      let cb = (): MediaLibraryAniError | int => {
        let result: int | MediaLibraryAniError;
        try {
          result = this.requestSourceSync() ;
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
           if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as int);
          }
        }
      });
    }

    requestSource(): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result =  this.requestSourceSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    commitEditedAsset(editData: string, uri: string, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.commitEditedAssetSync(editData, uri);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      };

      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    commitEditedAsset(editData: string, uri: string): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.commitEditedAssetSync(editData, uri);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    revertToOriginal(callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.revertToOriginalSync();
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      };

      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    revertToOriginal(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.revertToOriginalSync();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    requestPhoto(callback: AsyncCallback<image.PixelMap>): string | null {
      return this.requestPhotoSync(callback);
    }

    requestPhoto(options: RequestPhotoOptions, callback: AsyncCallback<image.PixelMap>): string | null {
      return this.requestPhotoSync(callback, options);
    }

    getKeyFrameThumbnail(beginFrameTimeMs: long, type: ThumbnailType): Promise<image.PixelMap> {
      return new Promise<image.PixelMap>((resolve: (v: image.PixelMap) => void, reject: RejectString) => {
        let cb = (): image.PixelMap | MediaLibraryAniError => {
          let result: image.PixelMap | MediaLibraryAniError;
          try {
            result = this.getKeyFrameThumbnailSync(beginFrameTimeMs, type);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as image.PixelMap);
            }
          }
        });
      });
    }

    isEdited(callback: AsyncCallback<boolean | undefined>): void {
      let cb = (): MediaLibraryAniError | boolean => {
        let result: boolean | MediaLibraryAniError;
        try {
          result = this.isEditedSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as boolean);
          }
        }
      });
    }

    isEdited(): Promise<boolean> {
      return new Promise<boolean>((resolve: (v: boolean) => void, reject: RejectString) => {
        let cb = (): boolean | MediaLibraryAniError => {
          let result: boolean | MediaLibraryAniError;
          try {
            result = this.isEditedSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as boolean);
            }
          }
        });
      });
    }

    getThumbnailData(type: ThumbnailType): Promise<ArrayBuffer> {
      return new Promise<ArrayBuffer>((resolve: (v: ArrayBuffer) => void, reject: RejectString) => {
        let cb = (): ArrayBuffer | MediaLibraryAniError => {
          let result: ArrayBuffer | MediaLibraryAniError;
          try {
            result = this.getThumbnailDataSync(type);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as ArrayBuffer);
            }
          }
        });
      });
    }

    getExif(callback: AsyncCallback<string | undefined>): void {
      let cb = (): MediaLibraryAniError | string => {
        let result: string | MediaLibraryAniError;
        try {
          result = this.getExifSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as string);
          }
        }
      });
    }

    getExif(): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.getExifSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    setPending(pendingState: boolean, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.setPendingSync(pendingState);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    setPending(pendingState: boolean): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setPendingSync(pendingState);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    generateUniqueId(callback: AsyncCallback<string>): void {
      let cb = (): string | MediaLibraryAniError => {
        let result: string | MediaLibraryAniError;
        try {
          result = this.generateUniqueIdSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          callback(businessError(0), ret as string);
        }
      });
    }

    generateUniqueId(): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString): void => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.generateUniqueIdSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            resolve(ret as string);
          }
        });
      });
    }

    // 临时兼容性兜底（system api）：无参重载，按原 assetCompatible 兜底行为
    createTemporaryCompatibleDuplicate(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.createTemporaryCompatibleDuplicateInner(undefined);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    // 临时兼容性兜底重载（system api）：compatibleConfig 必选
    // 语义：字段表示是否需要转码，true=需要转码，false=不需要
    createTemporaryCompatibleDuplicate(compatibleConfig: TemporaryCompatibleConfig): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.createTemporaryCompatibleDuplicateInner(compatibleConfig);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    native commitModifySync(): void;
    native openSync(mode: string): number;
    native closeSync(fd: number): void;
    native getThumbnailSync(size?: image.Size): image.PixelMap;
    native setFavoriteSync(favoriteState: boolean): void;
    native setHiddenSync(hiddenState: boolean): void;
    native setUserCommentSync(userComment: string): void;
    native getAnalysisDataSync(analysisType: AnalysisType): string;
    native requestEditDataSync(): string;
    native getEditDataSync(): MediaAssetEditData;
    native cloneSync(title: string): PhotoAsset;
    native convertImageFormatInner(title: string, imageFormat: SupportedImageFormat): PhotoAsset;
    native requestSourceSync(): int;
    native commitEditedAssetSync(editData: string, uri: string): void;
    native revertToOriginalSync(): void;
    native requestPhotoSync(callback: AsyncCallback<image.PixelMap>, options?: RequestPhotoOptions): string | null;
    native cancelPhotoRequest(requestId: string): void;
    native getKeyFrameThumbnailSync(beginFrameTimeMs: long, type: ThumbnailType): image.PixelMap;
    native isEditedSync(): boolean;
    native getThumbnailDataSync(type: ThumbnailType): ArrayBuffer;
    native getExifSync(): string;
    native setPendingSync(pendingState: boolean): void;
    native generateUniqueIdSync(): string;
    // 临时兼容性兜底（含子弹时间参数）native 入口：无参重载传 undefined
    native createTemporaryCompatibleDuplicateInner(compatibleConfig?: TemporaryCompatibleConfig): void;
  }

  export enum PhotoKeys {
    URI = 'uri',
    PHOTO_TYPE = 'media_type',
    DISPLAY_NAME = 'display_name',
    SIZE = 'size',
    DATE_ADDED = 'date_added',
    DATE_MODIFIED = 'date_modified',
    DURATION = 'duration',
    WIDTH = 'width',
    HEIGHT = 'height',
    DATE_TAKEN = 'date_taken',
    ORIENTATION = 'orientation',
    FAVORITE = 'is_favorite',
    TITLE = 'title',
    POSITION = 'position',
    DATE_TRASHED = 'date_trashed',
    HIDDEN = 'hidden',
    USER_COMMENT = 'user_comment',
    CAMERA_SHOT_KEY = 'camera_shot_key',
    DATE_YEAR = 'date_year',
    DATE_MONTH = 'date_month',
    DATE_DAY = 'date_day',
    PENDING = 'pending',
    DATE_ADDED_MS = 'date_added_ms',
    DATE_MODIFIED_MS = 'date_modified_ms',
    DATE_TRASHED_MS = 'date_trashed_ms',
    PHOTO_SUBTYPE = 'subtype',
    MOVING_PHOTO_EFFECT_MODE = 'moving_photo_effect_mode',
    DYNAMIC_RANGE_TYPE = 'dynamic_range_type',
    COVER_POSITION = 'cover_position',
    BURST_KEY = 'burst_key',
    THUMBNAIL_READY = 'thumbnail_ready',
    LCD_SIZE = 'lcd_size',
    THM_SIZE = 'thumb_size',
    DETAIL_TIME = 'detail_time',
    DATE_TAKEN_MS = 'date_taken_ms',
    CE_AVAILABLE = 'ce_available',
    SUPPORTED_WATERMARK_TYPE = 'supported_watermark_type',
    THUMBNAIL_VISIBLE = 'thumbnail_visible',
    IS_CE_AUTO = 'is_auto',
    OWNER_ALBUM_ID = 'owner_album_id',
    IS_RECENT_SHOW = 'is_recent_show',
    MEDIA_SUFFIX = 'media_suffix',
    SUM_SIZE = 'sum(size)',
    CHANGE_TIME = 'change_time',
    VIDEO_MODE = 'video_mode',
    ASPECT_RATIO = 'aspect_ratio',
    DATE_ADDED_YEAR = 'date_added_year',
    DATE_ADDED_MONTH = 'date_added_month',
    DATE_ADDED_DAY = 'date_added_day',
    HIDDEN_TIME = "hidden_time",
    FILE_HIDDEN = 'file_hidden',
    ATTACHMENT_SIZE = 'attachment_size',
    MUSIC_MASTER_MODE = 'music_master_mode',
    LOCAL_ENHANCEMENT_ABILITY = 'local_enhancement_ability',
    LOCAL_ENHANCEMENT_STATUS = 'local_enhancement_status',
    PHOTO_XT_STYLE_TEMPLATE_NUMBER = 'xt_style_template_number',
  }

  export enum AlbumKeys {
    URI = 'uri',
    ALBUM_NAME = 'album_name',
    ALBUM_LPATH = 'lpath',
    BUNDLE_NAME = 'bundle_name',
    DATE_MODIFIED = 'date_modified',
    CHANGE_TIME = 'change_time',
    COVER_URI_SOURCE = 'cover_uri_source',
    FILE_HIDDEN = 'file_hidden',
  }

  export enum HiddenPhotosDisplayMode {
    ASSETS_MODE,
    ALBUMS_MODE
  }

  export interface FetchOptions {
    fetchColumns: Array<string>;
    predicates: dataSharePredicates.DataSharePredicates;
  }

  export interface PhotoCreateOptions {
    subtype?: PhotoSubtype;
    cameraShotKey?: string;
    userId?: int;
  }

  export interface PhotoCreationConfig {
    title?: string;
    fileNameExtension: string;
    photoType: PhotoType;
    subtype?: PhotoSubtype;
  }

  export interface PhotoCreationSource {
    bundleName?: string;
    appName?: string;
    appId?: string;
    tokenId?: long;
  }

  export interface CreationSetting {
    title?: string;
    fileNameExtension: string;
    photoType: PhotoType;
  }

  export interface CreateOptions {
    title?: string;
    subtype?: PhotoSubtype;
  }

  export interface RequestPhotoOptions {
    size?: image.Size;
    requestPhotoType?: RequestPhotoType;
  }

  export interface FetchResult<T> {
    getCount(): int;
    isAfterLast(): boolean;
    getFirstObject(callback: AsyncCallback<T | undefined>): void;
    getFirstObject(): Promise<T>;
    getNextObject(callback: AsyncCallback<T | undefined>): void;
    getNextObject(): Promise<T>;
    getLastObject(callback: AsyncCallback<T | undefined>): void;
    getLastObject(): Promise<T>;
    getObjectByPosition(index: int, callback: AsyncCallback<T | undefined>): void;
    getObjectByPosition(index: int): Promise<T>;
    getAllObjects(callback: AsyncCallback<Array<T> | undefined>): void;
    getAllObjects(): Promise<Array<T>>;
    close(): void;
    getIndex(object: T): Promise<int>;
    getObjectsByIndexSet(indexSet: Array<int>): Promise<Array<T>>;
    contains(object: T): Promise<boolean>;
    getRangeObjects(index: int, offset: int): Promise<T[]>;
  }

  class FetchResultHandle<T> implements FetchResult<T> {
    private nativeValue: long = 0;

    constructor(value: long) {
        this.nativeValue = value;
    }

    private static native transferToDynamicFetchResult(input: Object): Any;
    private static native transferToStaticFetchResult(input: ESValue): Object;

    static transferDynamic(input: Object): Any {
        return FetchResultHandle.transferToDynamicFetchResult(input);
    }
    static transferStatic(input: Any): Object {
      if (input === undefined || input === null) {
        throw new Error("Input is null or undefined");
      }
      let dyESValue: ESValue = ESValue.wrap(input);
      if( dyESValue === undefined || dyESValue === null) {
        throw new Error("Input is not a valid ESValue");
      }
      let output: Object = FetchResultHandle.transferToStaticFetchResult(dyESValue);
      if (output === null) {
        throw new Error("Failed to transfer to FetchResultHandle");
      }
      return output;
    }

    native getCount(): int;
    native isAfterLast(): boolean;
    getFirstObject(callback: AsyncCallback<T | undefined, void>): void {
      let cb = (): T | MediaLibraryAniError => {
        let result: T | MediaLibraryAniError;
        try {
          result = this.getFirstObjectSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1), undefined);
          } else {
            callback(businessError(0), ret as T);
          }
        }
      });
    }

    getFirstObject(): Promise<T> {
      return new Promise<T>((resolve: (v: T) => void, reject: RejectString) => {
        let cb = (): T | MediaLibraryAniError => {
          let result: T | MediaLibraryAniError;
          try {
            result = this.getFirstObjectSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as T);
            }
          }
        });
      });
    }

    getNextObject(callback: AsyncCallback<T | undefined, void>): void {
      let cb = (): T | MediaLibraryAniError => {
        let result: T | MediaLibraryAniError;
        try {
          result = this.getNextObjectSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1), undefined);
          } else {
            callback(businessError(0), ret as T);
          }
        }
      });
    }

    getNextObject(): Promise<T> {
      return new Promise<T>((resolve: (v: T) => void, reject: RejectString) => {
        let cb = (): T | MediaLibraryAniError => {
          let result: T | MediaLibraryAniError;
          try {
            result = this.getNextObjectSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as T);
            }
          }
        });
      });
    }

    getLastObject(callback: AsyncCallback<T | undefined, void>): void {
      let cb = (): T | MediaLibraryAniError => {
        let result: T | MediaLibraryAniError;
        try {
          result = this.getLastObjectSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1), undefined);
          } else {
            callback(businessError(0), ret as T);
          }
        }
      });
    }

    getLastObject(): Promise<T> {
      return new Promise<T>((resolve: (v: T) => void, reject: RejectString) => {
        let cb = (): T | MediaLibraryAniError => {
          let result: T | MediaLibraryAniError;
          try {
            result = this.getLastObjectSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as T);
            }
          }
        });
      });
    }

    getObjectByPosition(index: int, callback: AsyncCallback<T | undefined>): void {
      let cb = (): MediaLibraryAniError | T => {
        let result: MediaLibraryAniError | T;
        try {
          result = this.getObjectByPositionSync(index);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as T);
          }
        }
      });
    }

    getObjectByPosition(index: int): Promise<T> {
      return new Promise<T>((resolve: (v: T) => void, reject: RejectString) => {
        let cb = (): T | MediaLibraryAniError => {
          let result: T | MediaLibraryAniError;
          try {
            result = this.getObjectByPositionSync(index);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as T);
            }
          }
        });
      });
    }

    getAllObjects(callback: AsyncCallback<Array<T> | undefined, void>): void {
      let cb = (): Array<T> | MediaLibraryAniError => {
        let result: Array<T> | MediaLibraryAniError;
        try {
          result = this.getAllObjectsSync();
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1), undefined);
          } else {
            callback(businessError(0), ret as Array<T>);
          }
        }
      });
    }

    getAllObjects(): Promise<Array<T>> {
      return new Promise<Array<T>>((resolve: (v: Array<T>) => void, reject: RejectString) => {
        let cb = (): Array<T> | MediaLibraryAniError => {
        let result: Array<T> | MediaLibraryAniError;
          try {
            result = this.getAllObjectsSync();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<T>);
            }
          }
        });
      });
    }

    getObjectsByIndexSet(indexSet: Array<int>): Promise<Array<T>> {
      return new Promise<Array<T>>((resolve: (v: Array<T>) => void, reject: RejectString) => {
        let cb = (): Array<T> | MediaLibraryAniError => {
        let result: Array<T> | MediaLibraryAniError;
          try {
            result = this.getObjectsByIndexSetSync(indexSet);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<T>);
            }
          }
        });
      });
    }

    getIndex(object: T): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result =  this.getIndexSync(object);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    contains(object: T): Promise<boolean> {
      return new Promise<boolean>((resolve: (v: boolean) => void, reject: RejectString) => {
        let cb = (): boolean | MediaLibraryAniError => {
          let result: boolean | MediaLibraryAniError;
          try {
            result =  this.containsSync(object);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as boolean);
            }
          }
        });
      });
    }

    getRangeObjects(index: int, offset: int): Promise<T[]> {
      return new Promise<T[]>((resolve: (v: T[]) => void, reject: RejectString) => {
        let cb = (): T[] | MediaLibraryAniError => {
          let result: T[] | MediaLibraryAniError;
          try {
            result = this.getRangeObjectsSync(index, offset);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as T[]);
            }
          }
        });
      });
    }

    native close(): void;

    native getFirstObjectSync(): T;
    native getNextObjectSync(): T;
    native getLastObjectSync(): T;
    native getAllObjectsSync(): Array<T>;
    native getObjectByPositionSync(index: int): T;
    native getObjectsByIndexSetSync(indexSet: Array<int>): Array<T>;
    native getIndexSync(object: T): int;
    native containsSync(object: T): boolean;
    native getRangeObjectsSync(index: int, offset: int): Array<T>;
  }

  export enum AlbumType {
    USER = 0,
    SYSTEM = 1024,
    SOURCE = 2048,
    SMART = 4096,
    SHARE = 8192
  }

  export enum AlbumSubtype {
    USER_GENERIC = 1,
    FAVORITE = 1025,
    VIDEO,
    HIDDEN,
    TRASH,
    SCREENSHOT,
    CAMERA,
    IMAGE = 1031,
    CLOUD_ENHANCEMENT = 1032,
    LIVEPHOTO_4D = 1033,
    SOURCE_GENERIC = 2049,
    SOURCE_GENERIC_FROM_FILE_MANAGER = 2050,
    CLASSIFY = 4097,
    GEOGRAPHY_LOCATION = 4099,
    GEOGRAPHY_CITY,
    SHOOTING_MODE,
    PORTRAIT,
    GROUP_PHOTO,
    HIGHLIGHT = 4104,
    HIGHLIGHT_SUGGESTIONS,
    SHARE = 8193,
    PET = 4106,
    HUMAN_PET_GROUP_PHOTO = 4112,
    PET_GROUP_PHOTO = 4113,
    ANY = 2147483647
  }

  export enum RequestPhotoType {
    REQUEST_ALL_THUMBNAILS = 0,
    REQUEST_FAST_THUMBNAIL,
    REQUEST_QUALITY_THUMBNAIL
  }

  enum CoverUriSource {
    DEFAULT_COVER = 0,
    MANUAL_COVER = 1
  }

  export interface AbsAlbum {
    readonly albumType: AlbumType;
    readonly albumSubtype: AlbumSubtype;
    albumName: string;
    readonly albumUri: string;
    readonly count: int;
    readonly coverUri: string;
    readonly lpath?: string;
    readonly changeTime?: long;
    readonly coverUriSource?: CoverUriSource;

    getAssets(options: FetchOptions, callback: AsyncCallback<FetchResult<PhotoAsset> | undefined>): void;
    getAssets(options: FetchOptions): Promise<FetchResult<PhotoAsset>>;
    getSharedPhotoAssets(options: FetchOptions): Array<SharedPhotoAsset>;
  }

  enum NotifyChangeType {
    NOTIFY_CHANGE_ADD = 0,
    NOTIFY_CHANGE_UPDATE = 1,
    NOTIFY_CHANGE_REMOVE = 2,
    NOTIFY_CHANGE_YUV_READY = 3,
  }

  export interface Album extends AbsAlbum {
    readonly imageCount?: int;
    readonly videoCount?: int;
    readonly dateAdded?: long;
    readonly dateModified?: long;

    commitModify(callback: AsyncCallback<void>): void;
    commitModify(): Promise<void>;
    addAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void;
    addAssets(assets: Array<PhotoAsset>): Promise<void>;
    removeAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void;
    removeAssets(assets: Array<PhotoAsset>): Promise<void>;
    recoverAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void;
    recoverAssets(assets: Array<PhotoAsset>): Promise<void>;
    deleteAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void;
    deleteAssets(assets: Array<PhotoAsset>): Promise<void>;
    setCoverUri(uri: string, callback: AsyncCallback<void>): void;
    setCoverUri(uri: string): Promise<void>;
    getFaceId(): Promise<string>;
  }

  class AlbumHandle implements Album {
    readonly albumType: AlbumType;
    readonly albumSubtype: AlbumSubtype;
    albumName: string = '';
    readonly albumUri: string = '';
    readonly count: int;
    readonly coverUri: string = '';
    readonly lpath: string | undefined = undefined;
    readonly imageCount: int | undefined = undefined;
    readonly videoCount: int | undefined = undefined;
    readonly dateAdded: long | undefined = undefined;
    readonly dateModified: long | undefined = undefined;
    readonly changeTime: long | undefined = undefined;
    readonly coverUriSource: CoverUriSource | undefined = undefined;
    private nativePhotoAlbum: long = 0;

    constructor(nativePtr: long) {
      if (this.nativePhotoAlbum == 0) {
        this.nativePhotoAlbum = nativePtr;
        this.imageCount = this.getImageCount();
        this.videoCount = this.getVideoCount();
        this.dateAdded = this.getdateAdded();
        this.dateModified = this.getdateModified();
        this.changeTime = this.getChangeTime();
      }
    }


    private static native transferToDynamicAlbum(input: AlbumHandle): Any;
    private static native transferToStaticAlbum(input: ESValue): AlbumHandle;

    static transferDynamic(input: Object): Any {
      return AlbumHandle.transferToDynamicAlbum(input as AlbumHandle);
    }
    static transferStatic(input: Any): Object {
      if (input === undefined || input === null) {
        throw new Error("Input is null or undefined");
      }
      let dyESValue: ESValue = ESValue.wrap(input);
      if( dyESValue === undefined || dyESValue === null) {
        throw new Error("Input is not a valid ESValue");
      }
      let output: AlbumHandle = AlbumHandle.transferToStaticAlbum(dyESValue);
      if (output === null) {
        throw new Error("Failed to transfer to AlbumHandle");
      }
      return output as Object;
    }

    getAssets(options: FetchOptions, callback: AsyncCallback<FetchResult<PhotoAsset> | undefined>): void {
      let cb = (): MediaLibraryAniError | FetchResult<PhotoAsset> => {
        let result: MediaLibraryAniError | FetchResult<PhotoAsset>;
        try {
          result = this.getAssetsInner(options);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as FetchResult<PhotoAsset>);
          }
        }
      });
    }

    getAssets(options: FetchOptions): Promise<FetchResult<PhotoAsset>> {
      return new Promise<FetchResult<PhotoAsset>>((resolve: (v: FetchResult<PhotoAsset>) => void,
        reject: RejectString) => {
        let cb = (): FetchResult<PhotoAsset> | MediaLibraryAniError => {
          let result: FetchResult<PhotoAsset> | MediaLibraryAniError;
          try {
            result = this.getAssetsInner(options);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as FetchResult<PhotoAsset>);
            }
          }
        });
      });
    }

    commitModify(callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.commitModifyInner();
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    commitModify(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.commitModifyInner();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    addAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.addAssetsInner(assets);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    addAssets(assets: Array<PhotoAsset>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.addAssetsInner(assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    removeAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.removeAssetsInner(assets);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    removeAssets(assets: Array<PhotoAsset>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.removeAssetsInner(assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    recoverAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.recoverAssetsInner(assets);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    recoverAssets(assets: Array<PhotoAsset>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.recoverAssetsInner(assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    deleteAssets(assets: Array<PhotoAsset>, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.deleteAssetsInner(assets);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    deleteAssets(assets: Array<PhotoAsset>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.deleteAssetsInner(assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    setCoverUri(uri: string, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.setCoverUriInner(uri);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    setCoverUri(uri: string): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setCoverUriInner(uri);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getFaceId(): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.getFaceIdInner();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    getAttribute(attr: AlbumAttribute[]): Promise<Record<AlbumAttribute, AlbumAttributeInfo>> {
      return new Promise<Record<AlbumAttribute, AlbumAttributeInfo>>((resolve: (v: Record<AlbumAttribute, AlbumAttributeInfo>) => void, reject: RejectString) => {
        let cb = (): Record<AlbumAttribute, AlbumAttributeInfo> | MediaLibraryAniError => {
          let result: Record<AlbumAttribute, AlbumAttributeInfo> | MediaLibraryAniError;
          try {
            result = this.getAttributeInner(attr);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Record<AlbumAttribute, AlbumAttributeInfo>);
            }
          }
        });
      });
    }

    native getAssetsInner(options: FetchOptions): FetchResult<PhotoAsset>;
    native getAssetsSync(options: FetchOptions): Array<PhotoAsset>;
    native commitModifyInner(): void;
    native addAssetsInner(assets: Array<PhotoAsset>): void;
    native removeAssetsInner(assets: Array<PhotoAsset>): void;
    native recoverAssetsInner(assets: Array<PhotoAsset>): void;
    native deleteAssetsInner(assets: Array<PhotoAsset>): void;
    native setCoverUriInner(uri: string): void;
    native getFaceIdInner(): string;
    native getImageCount(): int;
    native getVideoCount(): int;
    native getSharedPhotoAssets(options: FetchOptions): Array<SharedPhotoAsset>;
    native getdateAdded(): long;
    native getdateModified(): long;
    native getChangeTime(): long;
    native getAttributeInner(attr: AlbumAttribute[]): Record<AlbumAttribute, AlbumAttributeInfo>;
  }

  export interface PhotoAccessHelper {
    getAssets(options: FetchOptions, callback: AsyncCallback<FetchResult<PhotoAsset> | undefined>): void;
    getAssets(options: FetchOptions): Promise<FetchResult<PhotoAsset>>;
    getAssetsSync(options: FetchOptions): Array<PhotoAsset>;
    getFileAssetsInfo(options: FetchOptions): Array<FileAssetInfo>;
    startThumbnailCreationTask(predicate: dataSharePredicates.DataSharePredicates,
      callback: AsyncCallback<void>): int;
    stopThumbnailCreationTask(taskId: int): void;
    startCreateThumbnailTask(predicate: dataSharePredicates.DataSharePredicates): int;
    getBurstAssets(burstKey: string, options: FetchOptions): Promise<FetchResult<PhotoAsset>>;
    createAsset(displayName: string, callback: AsyncCallback<PhotoAsset | undefined>): void;
    createAsset(displayName: string): Promise<PhotoAsset>;
    createAsset(displayName: string, options: PhotoCreateOptions): Promise<PhotoAsset>;
    createAsset(displayName: string, options: PhotoCreateOptions,
      callback: AsyncCallback<PhotoAsset | undefined>): void;
    createAsset(photoType: PhotoType, extension: string, options: CreateOptions,
      callback: AsyncCallback<string | undefined>): void;
    createAsset(photoType: PhotoType, extension: string, callback: AsyncCallback<string | undefined>): void;
    createAsset(photoType: PhotoType, extension: string, options?: CreateOptions): Promise<string>;
    createPhotoAsset(photoType: PhotoType, extension: string, title?: string): Promise<string>;
    getAlbums(type: AlbumType, subtype: AlbumSubtype, options: FetchOptions,
       callback: AsyncCallback<FetchResult<Album> | undefined>): void;
    getAlbums(type: AlbumType, subtype: AlbumSubtype, callback: AsyncCallback<FetchResult<Album> | undefined>): void;
    getAlbums(type: AlbumType, subtype: AlbumSubtype, options?: FetchOptions): Promise<FetchResult<Album>>;
    registerChange(uri: string, forChildUris: boolean, callback: Callback<ChangeData>): void;
    getHiddenAlbums(mode: HiddenPhotosDisplayMode, options: FetchOptions,
      callback: AsyncCallback<FetchResult<Album>| undefined>): void;
    getHiddenAlbums(mode: HiddenPhotosDisplayMode, callback: AsyncCallback<FetchResult<Album>| undefined>): void;
    getHiddenAlbums(mode: HiddenPhotosDisplayMode, options?: FetchOptions): Promise<FetchResult<Album>>;
    getDataAnalysisProgress(analysisType: AnalysisType): Promise<string>;
    getSharedPhotoAssets(options: FetchOptions): Array<SharedPhotoAsset>;
    unRegisterChange(uri: string, callback?: Callback<ChangeData>): void;
    createAssetsForApp(bundleName: string, appName: string, tokenId: long,
      photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>>;
    createAssetsForAppWithMode(bundleName: string, appName: string, appId: string, tokenId: long,
      authorizationMode: AuthorizationMode, photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>>;
    release(callback: AsyncCallback<void>): void;
    release(): Promise<void>;
    saveFormInfo(info: FormInfo, callback: AsyncCallback<void>): void;
    saveFormInfo(info: FormInfo): Promise<void>;
    saveGalleryFormInfo(info: GalleryFormInfo): Promise<void>;
    applyChanges(mediaChangeRequest: MediaChangeRequest): Promise<void>;
    applyShareAlbumChanges(mediaShareAlbumChangeRequest: MediaShareAlbumChangeRequest): Promise<Album | null>;
    cloneWithShareAlbum(owner: string, assets: PhotoAsset[], targetAlbum: Album, shareGroup: long,
      option?: BatchOperationOptions): Promise<PhotoAsset[]>;
    getIndexConstructProgress(): Promise<string>;
    grantPhotoUrisPermission(tokenId: long, uriList: Array<string>, photoPermissionType: PhotoPermissionType,
      hideSensitiveType: HideSensitiveType): Promise<int>;
    grantPhotoUriPermission(tokenId: long, uri: string, photoPermissionType: PhotoPermissionType,
      hideSensitiveType: HideSensitiveType): Promise<int>;
    cancelPhotoUriPermission(tokenId: long, uri: string,
      photoPermissionType: PhotoPermissionType): Promise<int>;
    checkPhotoUrisReadPermission(uris: Array<string>): Promise<Map<string, MediaAssetPermissionState>>;
    verifyPhotoAssetUris(uris: Array<string>): Map<string, boolean>;
    getPhotoIndex(photoUri: string, albumUri: string, options: FetchOptions,
        callback: AsyncCallback<int | undefined>): void;
    getPhotoIndex(photoUri: string, albumUri: string, options: FetchOptions): Promise<int>;
    removeFormInfo(info: FormInfo, callback: AsyncCallback<void>): void;
    removeFormInfo(info: FormInfo): Promise<void>;
    removeGalleryFormInfo(info: GalleryFormInfo): Promise<void>;
    getSupportedPhotoFormats(photoType: PhotoType): Promise<Array<string>>;
    startAssetAnalysis(type: AnalysisType, assetUris?: Array<string>): Promise<int>;
    rebuild(options?: RebuildOptions): Promise<void>;
    getRebuildInfo(): Promise<RebuildProgressInfo>;
    clearRebuildInfo(): Promise<void>;
    onRebuildProgress(callback: Callback<RebuildProgressInfo>): void;
    offRebuildProgress(callback?: Callback<RebuildProgressInfo>): void;
    queryExt(sql: string): Promise<relationalStore.ResultSet>;
    invokeAnalysisTool(config: ToolInvokeConfig, callback: Callback<AnalysisToolResult>): Promise<string>;
    cancelAnalysisTool(config: ToolCancelConfig): Promise<void>;
    createAssetsForAppWithAlbum(source: PhotoCreationSource, albumUri: string, isAuthorized: boolean,
      photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>>;
    createAssetsWithAlbum(creationSettings: Array<CreationSetting>, whetherRealTimeThumb: boolean,
      albumUri?: string): Promise<Array<string>>;
    getAlbumsByIds(albumIds: Array<int>): Promise<Map<int, Album>>;
    updateGalleryFormInfo(info: GalleryFormInfo): Promise<void>;
    acquireDebugDatabase(betaIssueId: string, betaScenario: string): Promise<Map<string, string>>;
    releaseDebugDatabase(betaIssueId: string, dbFd: int): Promise<void>;
    onSinglePhotoAlbumChange(album: Album, callback: Callback<AlbumChangeInfos>): void;
    offSinglePhotoAlbumChange(album?: Album, callback?: Callback<AlbumChangeInfos>): void;
    onSinglePhotoChange(asset: PhotoAsset, callback: Callback<PhotoAssetChangeInfos>): void;
    offSinglePhotoChange(asset?: PhotoAsset, callback?: Callback<PhotoAssetChangeInfos>): void;
    onPhotoChange(callback: Callback<PhotoAssetChangeInfos>): void;
    offPhotoChange(callback?: Callback<PhotoAssetChangeInfos>): void;
    onHiddenPhotoChange(callback: Callback<PhotoAssetChangeInfos>): void;
    offHiddenPhotoChange(callback?: Callback<PhotoAssetChangeInfos>): void;
    onTrashedPhotoChange(callback: Callback<PhotoAssetChangeInfos>): void;
    offTrashedPhotoChange(callback?: Callback<PhotoAssetChangeInfos>): void;
    onPhotoAlbumChange(callback: Callback<AlbumChangeInfos>): void;
    offPhotoAlbumChange(callback?: Callback<AlbumChangeInfos>): void;
    onHiddenAlbumChange(callback: Callback<AlbumChangeInfos>): void;
    offHiddenAlbumChange(callback?: Callback<AlbumChangeInfos>): void;
    onTrashedAlbumChange(callback: Callback<AlbumChangeInfos>): void;
    offTrashedAlbumChange(callback?: Callback<AlbumChangeInfos>): void;
    getPhotoAlbums(options?: FetchOptions): Promise<FetchResult<Album>>;
    getPhotoAlbumOrder(orderStyle: int, options?: FetchOptions): Promise<FetchResult<AlbumOrder>>;
    setPhotoAlbumOrder(orderStyle: int, albumOrders: Array<AlbumOrder>): Promise<void>;
    setPreferredCompatibleMode(bundleName: string, config: PreferredCompatibleMode): Promise<void>;
    getPreferredCompatibleMode(bundleName: string): Promise<PreferredCompatibleMode>;
    getAssetCompatibleUris(bundleName: string, assets: Array<PhotoAsset>, compatibleFlags?: int): Promise<string[]>;
    convertAssetToCompatibleAsset(assets: Array<PhotoAsset>): Promise<Array<PhotoAsset>>;
    isMediaDataReady(mediaDataKey: string): Promise<boolean>;
    setAssetCompatibleCapability(bundleName: string, config: AssetCompatibleCapability): Promise<void>;
    setAssetCompatibleCapability(config: AssetCompatibleCapability): Promise<void>;
    getAssetCompatibleCapability(bundleName: string): Promise<AssetCompatibleCapability>;
    // 子弹时间能力查询（system api）：返回 LivePhoto4dCapability，首次上库 isGlobalActive=false
    getLivePhoto4dCapability(bundleName: string): Promise<LivePhoto4dCapability>;
    createAssetWithShortTermPermission(phCreationConfig: PhotoCreationConfig): Promise<string>;
    createAssetWithShortTermPermissionEx(creationSetting: CreationSetting): Promise<string>;
    getPhotoPickerComponentDefaultAlbumName(): Promise<string>;
    showAssetsCreationDialog(srcFileUris: Array<string>,
      photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>>;
    showAssetsCreationDialogEx(srcFileUris: Array<string>,
      creationSettings: Array<CreationSetting>): Promise<Array<string>>;
    showSingleAssetCreationDialogEx(srcFileUri: string, creationSetting: CreationSetting,
      isImageFullyDisplayed: boolean): Promise<string>;
    requestPhotoUrisReadPermission(srcFileUris: Array<string>): Promise<Array<string>>;
 	  getRecentPhotoInfo(options?: RecentPhotoOptions): Promise<RecentPhotoInfo>;
    moveAssetsToDir(assets: string[], target: string, option?: BatchOperationOptions): Promise<string[]>;
    moveAssetsByPath(assets: string[], target: Album, options?: BatchOperationOptions): Promise<string[]>;
    getAlbumIdByLpath(lpath: string): Promise<int>;
    getAlbumIdByBundleName(bundleName: string): Promise<int>;
    onMediaLibraryAvailability(callback: Callback<MediaLibraryAvailability>): void;
    offMediaLibraryAvailability(callback?: Callback<MediaLibraryAvailability>): void;
    canPerformDeepOptimizeSpace(): Promise<boolean>;
    getDeepOptimizeSpace(): Promise<long>;
    startDeepOptimizeSpace(callback?: Callback<DeepOptimizeSpaceProgressInfo>): Promise<void>;
    stopDeepOptimizeSpace(): Promise<void>;
    modifyAlbumDefaultCoverOrder(coverOrderInfos: Array<DefaultCoverOrderInfo>, disableModification: boolean,
       isAsyncRefreshAlbum: boolean): Promise<void>;
    modifyHiddenAlbumDefaultCoverOrder(coverOrderInfos: Array<DefaultCoverOrderInfo>, disableModification: boolean,
       isAsyncRefreshAlbum: boolean): Promise<void>;
  }

  export class DefaultCoverOrderInfo {
    albumType: AlbumType;
    albumSubtype: AlbumSubtype;
    lpath?: string;
    orderKey: PhotoKeys;
    orderSubKey: PhotoKeys;
    orderType: int;
  }

  interface AppInfo {
    bundleName: string;
    appName: string;
    appId: string;
    tokenId: long;
  }

  interface GrantPhotoUriPermissionParam {
    tokenId: long;
    uri: string;
  }

  interface GrantPhotoUrisPermissionParam {
    tokenId: long;
    uriList: Array<string>;
  }

  class QueryExtResultSetHandle implements relationalStore.ResultSet {
    private static registry: FinalizationRegistry<long> = new FinalizationRegistry<long>(
      (handle: long): void => QueryExtResultSetHandle.release(handle)
    );
    private readonly nativeHandle: long;

    constructor(handle: long) {
      this.nativeHandle = handle;
      QueryExtResultSetHandle.registry.register(this, handle);
    }

    static create(handle: long): QueryExtResultSetHandle {
      try {
        return new QueryExtResultSetHandle(handle);
      } catch (e) {
        QueryExtResultSetHandle.release(handle);
        throw e;
      }
    }

    get columnCount(): int { return this.readColumnCount(); }
    set columnCount(_value: int) { this.rejectPropertyWrite(); }
    get rowCount(): int { return this.readRowCount(); }
    set rowCount(_value: int) { this.rejectPropertyWrite(); }
    get rowIndex(): int { return this.readRowIndex(); }
    set rowIndex(_value: int) { this.rejectPropertyWrite(); }
    get isAtFirstRow(): boolean { return this.atFirstRow(); }
    set isAtFirstRow(_value: boolean) { this.rejectPropertyWrite(); }
    get isAtLastRow(): boolean { return this.atLastRow(); }
    set isAtLastRow(_value: boolean) { this.rejectPropertyWrite(); }
    get isEnded(): boolean { return this.ended(); }
    set isEnded(_value: boolean) { this.rejectPropertyWrite(); }
    get isStarted(): boolean { return this.started(); }
    set isStarted(_value: boolean) { this.rejectPropertyWrite(); }
    get isClosed(): boolean { return this.closed(); }
    set isClosed(_value: boolean) { this.rejectPropertyWrite(); }
    get columnNames(): Array<string> { return this.getColumnNames(); }
    set columnNames(_value: Array<string>) { this.rejectPropertyWrite(); }

    private rejectPropertyWrite(): void {
      throw businessError(401, "Result set properties are read-only");
    }

    native getProxy(): long;
    native getColumnNames(): Array<string>;
    native getColumnIndex(columnName: string): int;
    native getColumnName(columnIndex: int): string;

    getColumnTypeSync(column: int | string): relationalStore.ColumnType {
      if (typeof column === 'string') {
        if ((column as string).length === 0) { throw businessError(401, "Column name must not be empty"); }
        return this.readColumnType(this.getColumnIndex(column as string));
      }
      return this.readColumnType(column as int);
    }

    async getColumnType(column: int | string): Promise<relationalStore.ColumnType> {
      return this.getColumnTypeSync(column);
    }

    native goTo(offset: int): boolean;
    native goToRow(position: int): boolean;
    native goToFirstRow(): boolean;
    native goToLastRow(): boolean;
    native goToNextRow(): boolean;
    native goToPreviousRow(): boolean;
    native getBlob(columnIndex: int): Uint8Array;
    native getString(columnIndex: int): string;
    native getLong(columnIndex: int): long;
    native getDouble(columnIndex: int): double;
    native getAsset(columnIndex: int): relationalStore.Asset;
    native getAssets(columnIndex: int): relationalStore.Assets;
    native getValue(columnIndex: int): relationalStore.ValueType;
    native getFloat32Array(columnIndex: int): Float32Array;
    native getCurrentRowData(): Array<relationalStore.ValueType>;
    native isColumnNull(columnIndex: int): boolean;
    native close(): void;

    private rowFromValues(columns: Array<string>, values: Array<relationalStore.ValueType>):
      relationalStore.ValuesBucket {
      const row = new Record<string, relationalStore.ValueType>();
      for (let index: int = 0; index < columns.length; index++) {
        row[columns[index]] = values[index];
      }
      return row;
    }

    getRow(): relationalStore.ValuesBucket {
      return this.rowFromValues(this.columnNames, this.getCurrentRowData());
    }

    getRowsSync(maxCount: int, position?: int): Array<relationalStore.ValuesBucket> {
      const rowPosition: int = position === undefined ? -1 : position as int;
      if (maxCount < 0 || (position !== undefined && rowPosition < 0)) {
        throw businessError(401, "Invalid row count or position");
      }
      const columns = this.columnNames;
      const rows = this.readRows(maxCount, rowPosition);
      return rows.map((values: Array<relationalStore.ValueType>): relationalStore.ValuesBucket =>
        this.rowFromValues(columns, values)
      );
    }

    async getRows(maxCount: int, position?: int): Promise<Array<relationalStore.ValuesBucket>> {
      return this.getRowsSync(maxCount, position);
    }

    getRowsDataSync(maxCount: int, position?: int): Array<Array<relationalStore.ValueType>> {
      const rowPosition: int = position === undefined ? -1 : position as int;
      if (maxCount <= 0 || (position !== undefined && rowPosition < 0)) {
        throw businessError(401, "Invalid row count or position");
      }
      return this.readRows(maxCount, rowPosition);
    }

    async getRowsData(maxCount: int, position?: int): Promise<Array<Array<relationalStore.ValueType>>> {
      return this.getRowsDataSync(maxCount, position);
    }

    private static native release(handle: long): void;
    private native readColumnCount(): int;
    private native readRowCount(): int;
    private native readRowIndex(): int;
    private native atFirstRow(): boolean;
    private native atLastRow(): boolean;
    private native ended(): boolean;
    private native started(): boolean;
    private native closed(): boolean;
    private native readColumnType(column: int): relationalStore.ColumnType;
    private native readRows(maxCount: int, position: int): Array<Array<relationalStore.ValueType>>;

    private static blobFromBuffer(data: ArrayBuffer): Uint8Array { return new Uint8Array(data); }
    private static vectorFromBuffer(data: ArrayBuffer): Float32Array { return new Float32Array(data); }

    private static bigIntFromBuffer(data: ArrayBuffer, negative: boolean): BigInt {
      const bytes = new Uint8Array(data);
      let value: BigInt = 0n;
      for (let index: int = bytes.length - 1; index >= 0; index--) {
        value = (value << 8n) | BigInt(bytes[index].toLong());
      }
      return negative ? -value : value;
    }
  }

  class QueryExtAsset implements relationalStore.Asset {
    name: string;
    uri: string;
    path: string;
    createTime: string;
    modifyTime: string;
    size: string;
    status: relationalStore.AssetStatus | undefined;
    extension: string | undefined;

    constructor(name: string, uri: string, path: string, createTime: string, modifyTime: string, size: string,
      status: relationalStore.AssetStatus | undefined, extension: string) {
      this.name = name;
      this.uri = uri;
      this.path = path;
      this.createTime = createTime;
      this.modifyTime = modifyTime;
      this.size = size;
      this.status = status;
      this.extension = extension;
    }
  }

  class PhotoAccessHelperHandle implements PhotoAccessHelper {
    private nativeHandle: long = 0;

    constructor(nativePtr: long) {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePtr;
      }
    }

    removeGalleryFormInfo(info: GalleryFormInfo): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.removeGalleryFormInfoInner(info);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    removeFormInfo(info: FormInfo, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.PhotoAccessRemoveFormInfo(info);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    removeFormInfo(info: FormInfo): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.PhotoAccessRemoveFormInfo(info);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getPhotoIndex(photoUri: string, albumUri: string, options: FetchOptions,
      callback: AsyncCallback<int | undefined>): void {
      let cb = (): MediaLibraryAniError | int => {
        let result: MediaLibraryAniError | int;
        try {
          result = this.getPhotoIndexInner(photoUri, albumUri, options);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as int);
          }
        }
      });
    }

    getPhotoIndex(photoUri: string, albumUri: string, options: FetchOptions): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          try {
            return this.getPhotoIndexInner(photoUri, albumUri, options);
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    getAssets(options: FetchOptions, callback: AsyncCallback<FetchResult<PhotoAsset> | undefined>): void {
      let cb = (): MediaLibraryAniError | FetchResult<PhotoAsset> => {
        let result: MediaLibraryAniError | FetchResult<PhotoAsset>;
        try {
          result = this.getAssetsInner(options);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as FetchResult<PhotoAsset>);
          }
        }
      });
    }

    getAssets(options: FetchOptions): Promise<FetchResult<PhotoAsset>> {
      return new Promise<FetchResult<PhotoAsset>>(
        (resolve: (v: FetchResult<PhotoAsset>) => void, reject: RejectString) => {
        let cb = (): FetchResult<PhotoAsset> | MediaLibraryAniError => {
          let result: FetchResult<PhotoAsset> | MediaLibraryAniError;
          try {
            result = this.getAssetsInner(options);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };

        taskpool.execute(cb).then((buffer: Any): void => {
          if (buffer instanceof MediaLibraryAniError) {
            let err = buffer as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(buffer)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(buffer as FetchResult<PhotoAsset>);
            }
          }
        });
      });
    }

    getBurstAssets(burstKey: string, options: FetchOptions): Promise<FetchResult<PhotoAsset>> {
      return new Promise<FetchResult<PhotoAsset>>((resolve: (v: FetchResult<PhotoAsset>) => void,
        reject: RejectString) => {
        let cb = (): FetchResult<PhotoAsset> | MediaLibraryAniError => {
          let result: FetchResult<PhotoAsset> | MediaLibraryAniError;
          try {
            result = this.getBurstAssetsInner(burstKey, options);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as FetchResult<PhotoAsset>);
            }
          }
        });
      });
    }

    createAsset(displayName: string, callback: AsyncCallback<PhotoAsset | undefined>): void {
      let cb = (): MediaLibraryAniError | PhotoAsset => {
        let result: MediaLibraryAniError | PhotoAsset;
        try {
          result = this.createAssetSystemInner(displayName);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as PhotoAsset);
          }
        }
      });
    }

    createAsset(displayName: string): Promise<PhotoAsset> {
      return new Promise<PhotoAsset>((resolve: (v: PhotoAsset) => void, reject: RejectString) => {
        let cb = (): PhotoAsset | MediaLibraryAniError => {
          let result: PhotoAsset | MediaLibraryAniError;
          try {
            result = this.createAssetSystemInner(displayName);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as PhotoAsset);
            }
          }
        });
      });
    }

    createAsset(displayName: string, options: PhotoCreateOptions): Promise<PhotoAsset> {
      return new Promise<PhotoAsset>((resolve: (v: PhotoAsset) => void, reject: RejectString) => {
        let cb = (): PhotoAsset | MediaLibraryAniError => {
          let result: PhotoAsset | MediaLibraryAniError;
          try {
            result = this.createAssetSystemInner(displayName, options);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as PhotoAsset);
            }
          }
        });
      });
    }

    createAsset(displayName: string, options: PhotoCreateOptions,
      callback: AsyncCallback<PhotoAsset | undefined>): void {
      let cb = (): MediaLibraryAniError | PhotoAsset => {
        let result: MediaLibraryAniError | PhotoAsset;
        try {
          result = this.createAssetSystemInner(displayName, options);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as PhotoAsset);
          }
        }
      });
    }

    createAsset(photoType: PhotoType, extension: string, options: CreateOptions,
      callback: AsyncCallback<string | undefined>): void {
      let cb = (): MediaLibraryAniError | string => {
        let result: MediaLibraryAniError | string;
        try {
          result = this.createAssetComponentInner(photoType, extension, options);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as string);
          }
        }
      });
    }

    createAsset(photoType: PhotoType, extension: string, callback: AsyncCallback<string | undefined>): void {
      let cb = (): MediaLibraryAniError | string => {
        let result: MediaLibraryAniError | string;
        try {
          result = this.createAssetComponentInner(photoType, extension);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as string);
          }
        }
      });
    }

    createAsset(photoType: PhotoType, extension: string, options?: CreateOptions): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.createAssetComponentInner(photoType, extension, options);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    createPhotoAsset(photoType: PhotoType, extension: string, title?: string): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.createPhotoAssetInner(photoType, extension, title);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    getAlbums(type: AlbumType, subtype: AlbumSubtype, options: FetchOptions,
      callback: AsyncCallback<FetchResult<Album> | undefined>): void {
      let cb = (): MediaLibraryAniError | FetchResult<Album> => {
        let result: MediaLibraryAniError | FetchResult<Album>;
        try {
          result = this.getAlbumsInner(type, subtype, options);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as FetchResult<Album>);
          }
        }
      });
    }

    getAlbums(type: AlbumType, subtype: AlbumSubtype, callback: AsyncCallback<FetchResult<Album> | undefined>): void {
      let cb = (): MediaLibraryAniError | FetchResult<Album> => {
        let result: MediaLibraryAniError | FetchResult<Album>;
        try {
          result = this.getAlbumsInner(type, subtype);
        } catch(e) {
          result = e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as FetchResult<Album>);
          }
        }
      });
    }

    getAlbums(type: AlbumType, subtype: AlbumSubtype, options?: FetchOptions): Promise<FetchResult<Album>> {
      return new Promise<FetchResult<Album>>((resolve: (v: FetchResult<Album>) => void,
        reject: RejectString) => {
          let cb = (): FetchResult<Album> | MediaLibraryAniError => {
            let result: FetchResult<Album> | MediaLibraryAniError;
            try {
              result = this.getAlbumsInner(type, subtype, options);
            } catch(e) {
              result = e as MediaLibraryAniError;
            }
            return result;
          };
          taskpool.execute(cb).then((ret: Any): void => {
            if (ret instanceof MediaLibraryAniError) {
              let err = ret as MediaLibraryAniError;
              reject(businessError<string>(err.code as int, err.message));
            } else {
              if (isNullish(ret)) {
                reject(businessError<string>(-1, "Operation failed"));
              } else {
                resolve(ret as FetchResult<Album>);
              }
            }
          });
      });
    }

    getHiddenAlbums(mode: HiddenPhotosDisplayMode, options: FetchOptions,
      callback: AsyncCallback<FetchResult<Album>| undefined>): void {
      let cb = ():MediaLibraryAniError | FetchResult<Album> => {
        let result: MediaLibraryAniError | FetchResult<Album>;
        try {
          result =  this.getHiddenAlbumsInner(mode, options);
        } catch(e) {
          result =  e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
        let err = ret as MediaLibraryAniError;
        callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as FetchResult<Album>);
          }
        }
      });
    }

    getHiddenAlbums(mode: HiddenPhotosDisplayMode, callback: AsyncCallback<FetchResult<Album>| undefined>): void {
      let cb = ():MediaLibraryAniError |FetchResult<Album> => {
        let result: MediaLibraryAniError | FetchResult<Album>;
        try {
          result =  this.getHiddenAlbumsInner(mode);
        } catch(e) {
          result =   e as MediaLibraryAniError;
        }
        return result;
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (ret instanceof MediaLibraryAniError) {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        } else {
          if (isNullish(ret)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), ret as FetchResult<Album>);
          }
        }
      });
    }

    getHiddenAlbums(mode: HiddenPhotosDisplayMode, options?: FetchOptions): Promise<FetchResult<Album>> {
      return new Promise<FetchResult<Album>>((resolve: (v: FetchResult<Album>) => void,
        reject: RejectString) => {
        let cb = (): FetchResult<Album> | MediaLibraryAniError => {
          let result: MediaLibraryAniError | FetchResult<Album>;
          try {
            result =  this.getHiddenAlbumsInner(mode, options);
          } catch(e) {
            result =  e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as FetchResult<Album>);
            }
          }
        });
      });
    }

    getDataAnalysisProgress(analysisType: AnalysisType): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.getDataAnalysisProgressInner(analysisType);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    getAlbumsByIds(albumIds: Array<int>): Promise<Map<int, Album>> {
      return new Promise<Map<int, Album>>((resolve: (v: Map<int, Album>) => void,
        reject: RejectString) => {
        let cb = (): Map<int, Album> | MediaLibraryAniError => {
          let result: Map<int, Album> | MediaLibraryAniError;
          try {
            result = this.getAlbumsByIdsInner(albumIds);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Map<int, Album>);
            }
          }
        });
      });
    }

    createAssetsForApp(bundleName: string, appName: string, tokenId: long,
      photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>> {
      let appInfo: AppInfo = {
        bundleName: bundleName,
        appName: appName,
        appId: "",
        tokenId: tokenId
      };
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString) => {
        let cb = (): Array<string> | MediaLibraryAniError => {
          let result: Array<string> | MediaLibraryAniError;
          try {
            result = this.createAssetsForAppInner(appInfo, photoCreationConfigs);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<string>);
            }
          }
        });
      });
    }

    createAssetsForAppWithAlbum(source: PhotoCreationSource, albumUri: string, isAuthorized: boolean,
      photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>> {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString) => {
        let cb = (): Array<string> | MediaLibraryAniError => {
          let result: Array<string> | MediaLibraryAniError;
          try {
            result = this.createAssetsForAppWithAlbumInner(source, albumUri, isAuthorized,
              photoCreationConfigs);
          } catch (e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };

        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<string>);
            }
          }
        });
      });
    }

    createAssetsWithAlbum(creationSettings: Array<CreationSetting>, whetherRealTimeThumb: boolean,
      albumUri?: string): Promise<Array<string>> {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString) => {
        let cb = (): Array<string> | MediaLibraryAniError => {
          let result: Array<string> | MediaLibraryAniError;
          try {
            result = this.createAssetsWithAlbumInner(creationSettings, whetherRealTimeThumb, albumUri);
          } catch (e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };

        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<string>);
            }
          }
        }).catch((err: Any): void => {
          reject(businessError<string>(-1, "taskpool execute failed: " + err));
        });
      });
    }

    createAssetsForAppWithMode(bundleName: string, appName: string, appId: string, tokenId: long,
      authorizationMode: AuthorizationMode, photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>> {
      let appInfo: AppInfo = {
        bundleName: bundleName,
        appName: appName,
        appId: appId,
        tokenId: tokenId
      };
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString) => {
        let cb = (): Array<string> | MediaLibraryAniError => {
          let result: Array<string> | MediaLibraryAniError;
          try {
            result = this.createAssetsForAppWithModeInner(appInfo, authorizationMode, photoCreationConfigs);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<string>);
            }
          }
        });
      });
    }

    release(callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.releaseInner();
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
        }
      });
    }

    release(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.releaseInner();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    saveFormInfo(info: FormInfo, callback: AsyncCallback<void>): void {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.saveFormInfoInner(info);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      }
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          callback(businessError(0), undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          callback(businessError(err.code as int, err.message), undefined);
        }
      });
    }

    saveFormInfo(info: FormInfo): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.saveFormInfoInner(info);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    updateGalleryFormInfo(info: GalleryFormInfo): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.updateGalleryFormInfoInner(info);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    saveGalleryFormInfo(info: GalleryFormInfo): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.saveGalleryFormInfoInner(info);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      })
    }

    applyChanges(mediaChangeRequest: MediaChangeRequest): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.applyChangesInner(mediaChangeRequest);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    applyShareAlbumChanges(mediaShareAlbumChangeRequest: MediaShareAlbumChangeRequest): Promise<Album | null> {
      return new Promise<Album | null>((resolve: (v: Album | null) => void,
        reject: (e: BusinessError<void>) => void): void => {
        let cb = (): Album | null | MediaLibraryAniError => {
          let result: Album | null | MediaLibraryAniError;
          try {
            result = this.applyShareAlbumChangesInner(mediaShareAlbumChangeRequest);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          } else {
            resolve(ret as Album | null);
          }
        });
      });
    }

    cloneWithShareAlbum(owner: string, assets: PhotoAsset[], targetAlbum: Album, shareGroup: long,
      option?: BatchOperationOptions): Promise<PhotoAsset[]> {
      return new Promise<PhotoAsset[]>((resolve: (v: PhotoAsset[]) => void, reject: RejectString): void => {
        let cb = (): Array<PhotoAsset> | MediaLibraryAniError => {
          let result: Array<PhotoAsset> | MediaLibraryAniError;
          try {
            result = this.cloneWithShareAlbumInner(owner, assets, targetAlbum, shareGroup, option);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            resolve(ret as PhotoAsset[]);
          }
        });
      });
    }

    getIndexConstructProgress(): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.getIndexConstructProgressInner();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    grantPhotoUrisPermission(tokenId: long, uriList: Array<string>, photoPermissionType: PhotoPermissionType,
      hideSensitiveType: HideSensitiveType): Promise<int> {
      let param: GrantPhotoUrisPermissionParam = {
        tokenId: tokenId,
        uriList: uriList
      };
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result = this.grantPhotoUrisPermissionInner(param, photoPermissionType, hideSensitiveType);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    grantPhotoUriPermission(tokenId: long, uri: string, photoPermissionType: PhotoPermissionType,
      hideSensitiveType: HideSensitiveType): Promise<int> {
      let param: GrantPhotoUriPermissionParam = {
        tokenId: tokenId,
        uri: uri
      };
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result = this.grantPhotoUriPermissionInner(param, photoPermissionType, hideSensitiveType);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    cancelPhotoUriPermission(tokenId: long, uri: string,
      photoPermissionType: PhotoPermissionType): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result = this.cancelPhotoUriPermissionInner(tokenId, uri, photoPermissionType);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    checkPhotoUrisReadPermission(uris: Array<string>): Promise<Map<string, MediaAssetPermissionState>> {
      return new Promise<Map<string, MediaAssetPermissionState>>((
        resolve: (v: Map<string, MediaAssetPermissionState>) => void, reject: RejectString) => {
        let cb = (): Map<string, MediaAssetPermissionState> | MediaLibraryAniError => {
          let result: Map<string, MediaAssetPermissionState> | MediaLibraryAniError;
          try {
            result = this.checkPhotoUrisReadPermissionInner(uris);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Map<string, MediaAssetPermissionState>);
            }
          }
        });
      });
    }

    verifyPhotoAssetUris(uris: Array<string>): Map<string, boolean> {
      return this.verifyPhotoAssetUrisInner(uris);
    }

    getSupportedPhotoFormats(photoType: PhotoType): Promise<Array<string>> {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString) => {
        let cb = (): Array<string> | MediaLibraryAniError => {
          let result: Array<string> | MediaLibraryAniError;
          try {
            result = this.getSupportedPhotoFormatsInner(photoType);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<string>);
            }
          }
        });
      });
    }

    startAssetAnalysis(type: AnalysisType, assetUris?: Array<string>): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result = this.startAssetAnalysisInner(type, assetUris);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    rebuild(options?: RebuildOptions): Promise<void> {
      return runDatabaseOperation<void>(() => { this.rebuildInner(); }, REBUILD_OPERATION_FAILED);
    }

    getRebuildInfo(): Promise<RebuildProgressInfo> {
      return runDatabaseOperation<RebuildProgressInfo>(() => this.getRebuildInfoInner(), REBUILD_OPERATION_FAILED);
    }

    clearRebuildInfo(): Promise<void> {
      return runDatabaseOperation<void>(() => { this.clearRebuildInfoInner(); }, REBUILD_OPERATION_FAILED);
    }

    queryExt(sql: string): Promise<relationalStore.ResultSet> {
      return runDatabaseOperation<long>(() => this.queryExtInner(sql), QUERY_OPERATION_FAILED)
        .then((handle: long): relationalStore.ResultSet => {
          if (handle === 0) {
            throw businessError(QUERY_OPERATION_FAILED, "Create query result failed");
          }
          try {
            return QueryExtResultSetHandle.create(handle);
          } catch (e) {
            throw businessError(QUERY_OPERATION_FAILED, "Create query result failed");
          }
        });
    }

    invokeAnalysisTool(config: ToolInvokeConfig, callback: Callback<AnalysisToolResult>): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.invokeAnalysisToolInner(config, callback);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            resolve(ret as string);
          }
        });
      });
    }

    cancelAnalysisTool(config: ToolCancelConfig): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.cancelAnalysisToolInner(config);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    checkIsPhotoCreationConfigValid(config: PhotoCreationConfig): boolean {
      if (!config) {
        console.error('photoAccessHelper invalid, config is null.');
        return false;
      }

      // check whether input is a object
      if (typeof config !== 'object') {
        console.error('photoAccessHelper invalid, config type is not object.');
        return false;
      }

      // check whether title is string if exsit
      if ((config.title) && (typeof config.title !== 'string')) {
        console.error('photoAccessHelper invalid, config.title type is not string.');
        return false;
      }

      // check whether fileNameExtension is string
      if (!config.fileNameExtension) {
        console.error('photoAccessHelper invalid, config.fileNameExtension is null.');
        return false;
      }
      if (typeof config.fileNameExtension !== 'string') {
        console.error('photoAccessHelper invalid, config.fileNameExtension type is not string.');
        return false;
      }

      // check whether photoType is int
      if (!config.photoType) {
        console.error('photoAccessHelper invalid, config.photoType is null.');
        return false;
      }
      if (typeof config.photoType !== 'int') {
        console.error('photoAccessHelper invalid, config.photoType type is not int.');
        return false;
      }

      // check whether subtype is int if exsit
      if ((config.subtype) && (typeof config.subtype !== 'int')) {
        console.error('photoAccessHelper invalid, config.subtype type is not int.');
        return false;
      }

      return true;
    }

    async getPickerAppInfo(): Promise<AppInfo | null> {
      let bundleInfo: bundleManager.BundleInfo | undefined = getBundleInfo();
       if (bundleInfo === undefined) {
        console.error('photoAccessHelper getPickerAppInfo guard: bundleInfo undefined.');
        return null;
      }
      if (bundleInfo === null) {
        console.error('photoAccessHelper getPickerAppInfo guard: bundleInfo null.');
        return null;
      }
      if (g_PickerContext === undefined) {
        console.error('photoAccessHelper getPickerAppInfo guard: g_PickerContext undefined.');
        return null;
      }
      if (g_PickerContext === null) {
        console.error('photoAccessHelper getPickerAppInfo guard: g_PickerContext null.');
        return null;
      }
      if (bundleInfo.appInfo === undefined) {
        console.error('photoAccessHelper getPickerAppInfo guard: bundleInfo.appInfo undefined.');
        return null;
      }
      if (bundleInfo.appInfo === null) {
        console.error('photoAccessHelper getPickerAppInfo guard: bundleInfo.appInfo null.');
        return null;
      }
      if (bundleInfo.hapModulesInfo === undefined) {
        console.error('photoAccessHelper getPickerAppInfo guard: bundleInfo.hapModulesInfo undefined.');
        return null;
      }
      if (bundleInfo.hapModulesInfo === null) {
        console.error('photoAccessHelper getPickerAppInfo guard: bundleInfo.hapModulesInfo null.');
        return null;
      }
      let bundleName = bundleInfo!.name;
      let appId = bundleInfo!.signatureInfo!.appId;
      let labelId = bundleInfo!.appInfo!.labelId;
      let appName = '';
      let tokenId = bundleInfo!.appInfo!.accessTokenId;
      console.info('photoAccessHelper bundleName is ' + bundleName + '.');
      console.info('photoAccessHelper appId is ' + appId + '.');
      console.info('photoAccessHelper labelId is ' + labelId + '.');
      console.info('photoAccessHelper tokenId is ' + tokenId + '.');
      let moduleName = '';
      for (let hapInfo of bundleInfo.hapModulesInfo) {
        if (labelId === hapInfo.labelId) {
          moduleName = hapInfo.name;
        }
      }
      if (moduleName === '') {
        console.error('get moduleName failed.');
        return null;
      }
      console.info('photoAccessHelper modeleName is ' + moduleName + '.');
      try{
        let appContext:Context = await AppContext.createModuleContext(g_PickerContext!,moduleName!);
        appName = await appContext.resourceManager.getStringValue(labelId);
        console.info('photoAccessHelper appName is ' + appName + '.');
        let appInformation: AppInfo = {
          bundleName: bundleName,
          appName: appName,
          appId: appId,
          tokenId: tokenId
        };
        return appInformation;
      } catch(err) {
        console.error('get appName failed.' + err + '.');
        return null;
      }
    }

    showAssetsCreationDialogResult(result: string, reject: RejectString, resolve: (v: string) => void): void {
      const errSentinelPrefix: string = '__MEDIA_LIBRARY_ERROR__:';
      if (result !== undefined && typeof result === 'string' && result.startsWith(errSentinelPrefix)) {
        let codeStr: string = result.substring(errSentinelPrefix.length);
        let errCode: int = Int.parseInt(codeStr, 10);
        console.error('photoAccessHelper createAssetWithShortTermPermission failed, errCode: ' + codeStr + '.');
        reject(businessError<string>(errCode, "medialibrary inner fail"));
        return;
      }
      if (result === undefined) {
        result = "";
      }
      resolve(result);
    }

    showAssetsCreationDialogArrayResult(result: Array<string>, reject: RejectString,
      resolve: (v: Array<string>) => void): void {
      const errSentinelPrefix: string = '__MEDIA_LIBRARY_ERROR__:';
      if (result !== undefined && result.length > 0 &&
        typeof result[0] === 'string' && result[0].startsWith(errSentinelPrefix)) {
        let codeStr: string = result[0].substring(errSentinelPrefix.length);
        let errCode: int = Int.parseInt(codeStr, 10);
        console.error('photoAccessHelper showAssetsCreationDialog failed, errCode: ' + codeStr + '.');
        reject(businessError<string>(errCode, "medialibrary inner fail"));
        return;
      }
      if (result === undefined) {
        result = [];
      }
      resolve(result);
    }

    async createAssetWithShortTermPermissionExecute(phCreationConfig: PhotoCreationConfig): Promise<string> {
      let appInfo = await this.getPickerAppInfo();
      if (appInfo === null) {
        return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
          reject(businessError<string>(-1, "getPickerAppInfo failed"));
        });
      }

      try{
        if (this.checkShortTermPermissionInner()) {
          let photoCreationConfigs = [phCreationConfig];
          let desFileUris = this.createAssetsHasPermissionInner();
          return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
            resolve(desFileUris[0]);
          });
        }

      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        this.createAssetWithShortTermPermissionInner(g_PickerContext!, phCreationConfig,
           appInfo!, (retVal:string) => {
            this.showAssetsCreationDialogResult(retVal, reject, resolve);
          }
      );
      });
      } catch(error) {
        let err = error as MediaLibraryAniError;
        return new Promise<string>((resolve: (v: string) => void, reject: RejectString)  => {
          reject(businessError<string>(err.code.toInt(), err.message));
        });
      }
    }

  createAssetWithShortTermPermission(phCreationConfig: PhotoCreationConfig): Promise<string> {
    if (!this.checkIsPhotoCreationConfigValid(phCreationConfig)) {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString)  => {
          reject(businessError<string>(401, "Param Invalid"));
        });
    }
    return this.createAssetWithShortTermPermissionExecute(phCreationConfig);
  }
  getPhotoPickerComponentDefaultAlbumName(): Promise<string> {
    return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
      this.getPhotoPickerComponentDefaultAlbumNameInner(g_PickerContext!, (retVal: string) => {
        this.showAssetsCreationDialogResult(retVal, reject, resolve);
      });
    });
  }
  // Mirrors dynamic: createAssetWithShortTermPermissionEx is an alias of createAssetWithShortTermPermission.
  createAssetWithShortTermPermissionEx(creationSetting: CreationSetting): Promise<string> {
    let config: PhotoCreationConfig = {
      title: creationSetting.title,
      fileNameExtension: creationSetting.fileNameExtension,
      photoType: creationSetting.photoType
    };
    return this.createAssetWithShortTermPermission(config);
  }

  checkArrayAndSize<T>(array: Array<T>, minSize: int , maxSize:int): boolean {
    // check whether input is array
    if (!Array.isArray(array)) {
      console.error('photoAccessHelper invalid, array is null.');
      return false;
    }

    // check whether array length is valid
    let len = array.length;
    if ((len < minSize) || (len > maxSize)) {
      console.error('photoAccessHelper invalid, array size invalid.');
      return false;
    }

    return true;
  }

  checkIsUriValid(uri: string, isAppUri: boolean): boolean {
    if (!uri) {
      console.error('photoAccessHelper invalid, uri is null.');
      return false;
    }

    // media library uri starts with 'file://media/Photo/', createDeleteReques delete media library resource should check
    if (!isAppUri) {
      return uri.includes('file://media/Photo/');
    }

    // showAssetsCreationDialog store third part application resource to media library, no need to check it
    return true;
  }

  checkConfirmBoxParams(srcFileUris: Array<string>, photoCreationConfigs: Array<PhotoCreationConfig>): boolean {
    // check whether input array is valid
    if (!this.checkArrayAndSize(srcFileUris, MIN_CONFIRM_NUMBER, MAX_CONFIRM_NUMBER)) {
      return false;
    }
    if (!this.checkArrayAndSize(photoCreationConfigs, MIN_CONFIRM_NUMBER, MAX_CONFIRM_NUMBER)) {
      return false;
    }
    if (srcFileUris.length !== photoCreationConfigs.length) {
      return false;
    }
    // check whether srcFileUris element is valid
    for (let srcFileUri of srcFileUris) {
      if (!this.checkIsUriValid(srcFileUri, true)) {
        console.error('photoAccessHelper invalid uri: ${srcFileUri}.');
        return false;
      }
    }
    // check whether photoCreationConfigs element is valid
    for (let photoCreateConfig of photoCreationConfigs) {
      if (!this.checkIsPhotoCreationConfigValid(photoCreateConfig)) {
        return false;
      }
    }
    return true;
  }

  async showAssetsCreationDialogParamsExecute(srcFileUris: Array<string>,
    photoCreationConfigs: Array<PhotoCreationConfig>, isImageFullyDisplayed: boolean): Promise<Array<string>> {
    let appInfo = await this.getPickerAppInfo();
    if (appInfo === null) {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(-1, "Param Invalid"));
      });
    }
    try {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString) => {
        this.showAssetsCreationDialogInner(g_PickerContext!, srcFileUris,
          photoCreationConfigs, appInfo!, isImageFullyDisplayed, (retVal:Array<string>) => {
            this.showAssetsCreationDialogArrayResult(retVal, reject, resolve);
          }
      );
      });
    } catch (error) {
      let err = error as MediaLibraryAniError;
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(err.code.toInt(), err.message));
      });
    }
  }

  showAssetsCreationDialog(srcFileUris: Array<string>, photoCreationConfigs: Array<PhotoCreationConfig>): Promise<Array<string>>{
    if (Array.isArray(srcFileUris) && srcFileUris.length > MAX_CONFIRM_NUMBER) {
      console.error('showAssetsCreationDialog: the srcFileUris array size over 100, actual size: ' +
        srcFileUris.length + '.');
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(401, 'Parameter error. The srcFileUris array size over 100, actual size: ' +
          srcFileUris.length + '.'));
      });
    }
    if (Array.isArray(photoCreationConfigs) && photoCreationConfigs.length > MAX_CONFIRM_NUMBER) {
      console.error('showAssetsCreationDialog: the photoCreationConfigs array size over 100, actual size: ' +
        photoCreationConfigs.length + '.');
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(401, 'Parameter error. The photoCreationConfigs array size over 100, actual size: '
          + photoCreationConfigs.length + '.'));
      });
    }
    if (!this.checkConfirmBoxParams(srcFileUris, photoCreationConfigs)) {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(401, "Param Invalid"));
      });
    }
    return this.showAssetsCreationDialogParamsExecute(srcFileUris, photoCreationConfigs, false);
  }

  // Mirrors dynamic: showAssetsCreationDialogEx wraps showAssetsCreationDialog (isImageFullyDisplayed defaults to false).
  showAssetsCreationDialogEx(srcFileUris: Array<string>,
    creationSettings: Array<CreationSetting>): Promise<Array<string>> {
    let configs: Array<PhotoCreationConfig> = creationSettings.map(
      (setting: CreationSetting): PhotoCreationConfig => {
        return {
          title: setting.title,
          fileNameExtension: setting.fileNameExtension,
          photoType: setting.photoType
        };
      });
    return this.showAssetsCreationDialog(srcFileUris, configs);
  }

  // Mirrors dynamic: showSingleAssetCreationDialogEx wraps showAssetsCreationDialog for a single asset (forwarding
  // isImageFullyDisplayed) and returns uris[0].
  async showSingleAssetCreationDialogEx(srcFileUri: string, creationSetting: CreationSetting,
    isImageFullyDisplayed: boolean): Promise<string> {
    let config: PhotoCreationConfig = {
      title: creationSetting.title,
      fileNameExtension: creationSetting.fileNameExtension,
      photoType: creationSetting.photoType
    };
    if (!this.checkConfirmBoxParams([srcFileUri], [config])) {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        reject(businessError<string>(401, "Param Invalid"));
      });
    }
    let uris: Array<string> =
      await this.showAssetsCreationDialogParamsExecute([srcFileUri], [config], isImageFullyDisplayed);
    return (uris && uris.length > 0) ? uris[0] : '';
  }

  async requestPhotoUrisReadPermission(srcFileUris: Array<string>): Promise<Array<string>> {
    console.info('requestPhotoUrisReadPermission enter');

    //check whether srcFileUris is valid
    if (srcFileUris === undefined || srcFileUris.length < MIN_CONFIRM_NUMBER) {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(-1, "photoAccessHelper invalid, array size invalid."));
      });
    }
    for (let srcFileUri of srcFileUris) {
      if (!this.checkIsUriValid(srcFileUri, true)) {
        console.error('photoAccesshelper invalid uri : ${srcFileUri}.' + srcFileUri);
        return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
          reject(businessError<string>(-1, "photoAccesshelper invalid uri"));
        });
      }
    }

    let appInfo = await this.getPickerAppInfo();
    if (appInfo === null) {
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(-1, "Param Invalid"));
      });
    }

    let context = g_PickerContext;
    if (context === undefined) {
      console.info('photoAccessHelper gContet undefined');
      // context = common.getContext(this);
    }

    try {
      let appName = appInfo!.appName;
      console.info('photoAccessHelper appName is ' + appName + '.');
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString) => {
        this.requestPhotoUrisReadPermissionInner(context!, srcFileUris, appName,
          (retVal:Array<string>) => {
            this.showAssetsCreationDialogArrayResult(retVal, reject, resolve);
        });
      });
    } catch (error) {
      let err = error as MediaLibraryAniError;
      return new Promise<Array<string>>((resolve: (v: Array<string>) => void, reject: RejectString)  => {
        reject(businessError<string>(err.code.toInt(), err.message));
      });
    }
  }

  private checkIsRecentPhotoOptionValid(option: RecentPhotoOptions): boolean {
    if (option.period === undefined || option.period === null) {
      option.period = SECONDS_OF_ONE_DAY;
    }
    if (option.period! <= 0 || option.period! > SECONDS_OF_ONE_DAY) {
      option.period = SECONDS_OF_ONE_DAY;
    }
    if (option.MIMEType === undefined || option.MIMEType === null) {
      option.MIMEType = PhotoViewMIMETypes.IMAGE_VIDEO_TYPE;
    }
    if (option.photoSource === undefined || option.photoSource === null) {
      option.photoSource = PhotoSource.ALL;
    }
    return true;
  }

  private async rpcGetRecentPhotoInfoGetProxy(): Promise<rpc.IRemoteObject | undefined> {
    let proxy: rpc.IRemoteObject | undefined = undefined;
    let want: Want = {
      bundleName: RECENT_PHOTO_INFO_BUNDLE_NAME,
      abilityName: RECENT_PHOTO_INFO_ABILITY_NAME
    };
    let connect: common.ConnectOptions = {
      onConnect: (elementName, remoteProxy: rpc.IRemoteObject) => {
        proxy = remoteProxy;
        console.info('photoAccessHelper rpc onConnect');
      },
      onDisconnect: (elementName) => {
        console.info('photoAccessHelper rpc onDisconnect');
      },
      onFailed: () => {
        console.info('photoAccessHelper rpc onFailed');
      }
    };
    if (g_PickerContext === undefined) {
      console.error('photoAccessHelper g_PickerContext undefined');
      return undefined;
    }
    try {
      let abilityContext = g_PickerContext as common.UIAbilityContext;
      abilityContext.connectServiceExtensionAbility(want, connect);
      let retryCounter: int = RETRY_COUNTER;
      while (proxy === undefined && retryCounter > 0) {
        retryCounter -= 1;
        await delayFunc(RECENT_PHOTO_INFO_DELAY_TIME);
      }
    } catch (error) {
      console.error('photoAccessHelper rpcGetRecentPhotoInfo connect error');
    }
    return proxy;
  }

  private async rpcGetRecentPhotoInfo(option: RecentPhotoOptions): Promise<RecentPhotoInfo | undefined> {
    let proxy = await this.rpcGetRecentPhotoInfoGetProxy();
    if (proxy === undefined) {
      console.error('photoAccessHelper rpcGetRecentPhotoInfo proxy undefined');
      return undefined;
    }
    let messageOption = new rpc.MessageOption();
    let data = rpc.MessageSequence.create();
    let reply = rpc.MessageSequence.create();
    try {
      data.writeInterfaceToken(RPC_TOKEN_RECENT_PHOTO_INFO);
      data.writeInt(option.period!);
      data.writeString(convertRecentMIMETypeToFilterType(option.MIMEType));
      data.writeInt(option.photoSource!.valueOf());
      let result = await proxy.sendMessageRequest(RPC_MSGID_RECENT_PHOTO_INFO, data, reply, messageOption);
      if (result.errCode !== 0) {
        console.error('photoAccessHelper sendMessageRequest failed');
        return undefined;
      }
      let info = new RecentPhotoInfo();
      info.dateTaken = result.reply.readLong();
      info.identifier = result.reply.readString();
      return info;
    } catch (err) {
      console.error('photoAccessHelper rpcGetRecentPhotoInfo error');
      return undefined;
    } finally {
      data.reclaim();
      reply.reclaim();
    }
  }

  private async getRecentPhotoInfoOk(option: RecentPhotoOptions): Promise<RecentPhotoInfo> {
    let photoInfo = await this.rpcGetRecentPhotoInfo(option);
    if (photoInfo === undefined) {
      photoInfo = new RecentPhotoInfo();
      photoInfo.dateTaken = -1;
      photoInfo.identifier = '-1';
    }
    if (photoInfo.dateTaken === 0) {
      photoInfo.identifier = '0';
    }
    return photoInfo;
  }

  getRecentPhotoInfo(options?: RecentPhotoOptions): Promise<RecentPhotoInfo> {
    let option: RecentPhotoOptions = options ? options! : new RecentPhotoOptions();
    if (!this.checkIsRecentPhotoOptionValid(option)) {
      return new Promise<RecentPhotoInfo>((resolve: (v: RecentPhotoInfo) => void, reject: RejectString) => {
        reject(businessError<string>(401, 'Param invalid'));
      });
    }
    return this.getRecentPhotoInfoOk(option);
  }
 
    acquireDebugDatabase(betaIssueId: string, betaScenario: string): Promise<Map<string, string>> {
      return new Promise<Map<string, string>>((resolve: (v: Map<string, string>) => void, reject: RejectString) => {
        let cb = (): Map<string, string> | MediaLibraryAniError => {
          let result: Map<string, string> | MediaLibraryAniError;
          try {
            result = this.acquireDebugDatabaseInner(betaIssueId, betaScenario);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Map<string, string>);
            }
          }
        });
      });
    }
 
    releaseDebugDatabase(betaIssueId: string, dbFd: int): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.releaseDebugDatabaseInner(betaIssueId, dbFd);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getPhotoAlbums(options?: FetchOptions): Promise<FetchResult<Album>> {
      return new Promise<FetchResult<Album>>((resolve: (v: FetchResult<Album>) => void, reject: RejectString) => {
        let cb = (): FetchResult<Album> | MediaLibraryAniError => {
          let result: FetchResult<Album> | MediaLibraryAniError;
          try {
            result = this.getPhotoAlbumsInner(options);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as FetchResult<Album>);
            }
          }
        });
      });
    }

    getPhotoAlbumOrder(orderStyle: int, options?: FetchOptions): Promise<FetchResult<AlbumOrder>> {
      return new Promise<FetchResult<AlbumOrder>>((resolve: (v: FetchResult<AlbumOrder>) => void,
        reject: RejectString) => {
        let cb = (): FetchResult<AlbumOrder> | MediaLibraryAniError => {
          let result: FetchResult<AlbumOrder> | MediaLibraryAniError;
          try {
            result = this.getPhotoAlbumsOrderInner(orderStyle, options);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as FetchResult<AlbumOrder>);
            }
          }
        });
      });
    }

    setPhotoAlbumOrder(orderStyle: int, albumOrders: Array<AlbumOrder>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setPhotoAlbumsOrderInner(orderStyle, albumOrders);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    setPreferredCompatibleMode(bundleName: string, config: PreferredCompatibleMode): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setPreferredCompatibleModeInner(bundleName, config);
            return undefined;
          } catch (e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getPreferredCompatibleMode(bundleName: string): Promise<PreferredCompatibleMode> {
      return new Promise<PreferredCompatibleMode>((resolve: (v: PreferredCompatibleMode) => void,
        reject: RejectString) => {
        let cb = (): PreferredCompatibleMode | MediaLibraryAniError => {
          let result: PreferredCompatibleMode | MediaLibraryAniError;
          try {
            result = this.getPreferredCompatibleModeInner(bundleName);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as PreferredCompatibleMode);
            }
          }
        });
      });
    }

    getAssetCompatibleUris(bundleName: string, assets: Array<PhotoAsset>, compatibleFlags?: int): Promise<string[]> {
      return new Promise<string[]>((resolve: (v: string[]) => void, reject: RejectString) => {
        let cb = (): string[] | MediaLibraryAniError => {
          let result: string[] | MediaLibraryAniError;
          try {
            result = this.getAssetCompatibleUrisInner(bundleName, assets, compatibleFlags);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string[]);
            }
          }
        });
      });
    }

    convertAssetToCompatibleAsset(assets: Array<PhotoAsset>): Promise<Array<PhotoAsset>> {
      return new Promise<Array<PhotoAsset>>((resolve: (v: Array<PhotoAsset>) => void, reject: RejectString) => {
        let cb = (): Array<PhotoAsset> | MediaLibraryAniError => {
          let result: Array<PhotoAsset> | MediaLibraryAniError;
          try {
            result = this.convertAssetToCompatibleAssetInner(assets);
          } catch (e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<PhotoAsset>);
            }
          }
        });
      });
    }

    isMediaDataReady(mediaDataKey: string): Promise<boolean> {
      return new Promise<boolean>((resolve: (v: boolean) => void, reject: RejectString) => {
        let cb = (): boolean | MediaLibraryAniError => {
          let result: boolean | MediaLibraryAniError;
          try {
            result = this.isMediaDataReadyInner(mediaDataKey);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as boolean);
            }
          }
        });
      });
    }

    canPerformDeepOptimizeSpace(): Promise<boolean> {
      return new Promise<boolean>((resolve: (v: boolean) => void, reject: RejectString) => {
        let cb = (): boolean | MediaLibraryAniError => {
          let result: boolean | MediaLibraryAniError;
          try {
            result = this.canPerformDeepOptimizeSpaceInner();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as boolean);
            }
          }
        });
      });
    }

    getDeepOptimizeSpace(): Promise<long> {
      return new Promise<long>((resolve: (v: long) => void, reject: RejectString) => {
        let cb = (): long | MediaLibraryAniError => {
          let result: long | MediaLibraryAniError;
          try {
            result = this.getDeepOptimizeSpaceInner();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as long);
            }
          }
        });
      });
    }

    setAssetCompatibleCapability(config: AssetCompatibleCapability): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setFileCompatibleConfigInner(config);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    setAssetCompatibleCapability(bundleName: string, config: AssetCompatibleCapability): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
              this.setFileCompatibleConfigSysInner(bundleName, config);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getAssetCompatibleCapability(bundleName: string): Promise<AssetCompatibleCapability> {
      return new Promise<AssetCompatibleCapability>((resolve: (v: AssetCompatibleCapability) => void, reject: RejectString) => {
        let cb = (): AssetCompatibleCapability | MediaLibraryAniError => {
          let result: AssetCompatibleCapability | MediaLibraryAniError;
          try {
            result = this.getAssetCompatibleConfigInner(bundleName);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as AssetCompatibleCapability);
            }
          }
        });
      });
    }

    /**
     * 查询应用子弹时间 4D 能力配置（system api）
     * 首次上库 isGlobalActive=false，supportedLivePhoto4d 按配置返回
     * @param bundleName 应用包名
     * @returns LivePhoto4dCapability
     */
    getLivePhoto4dCapability(bundleName: string): Promise<LivePhoto4dCapability> {
      return new Promise<LivePhoto4dCapability>((resolve: (v: LivePhoto4dCapability) => void,
        reject: RejectString): void => {
        let cb = (): LivePhoto4dCapability | MediaLibraryAniError => {
          let result: LivePhoto4dCapability | MediaLibraryAniError;
          try {
            result = this.getLivePhoto4dCapabilityInner(bundleName);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as LivePhoto4dCapability);
            }
          }
        });
      });
    }

    getAlbumIdByLpath(lpath: string): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result =  this.getAlbumIdByLpathInner(lpath);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    getAlbumIdByBundleName(bundleName: string): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result = this.getAlbumIdByBundleNameInner(bundleName);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    convertToAsset(path: string): Promise<PhotoAsset> {
      return new Promise<PhotoAsset>((resolve: (v: PhotoAsset) => void, reject: RejectString) => {
        let cb = (): PhotoAsset | MediaLibraryAniError => {
          let result: PhotoAsset | MediaLibraryAniError;
          try {
            result = this.convertToAssetInner(path);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as PhotoAsset);
            }
          }
        });
      });
    }

    moveAssetsToDir(assets: string[], target: string, option?: BatchOperationOptions): Promise<string[]> {
      return new Promise<string[]>((resolve: (v: string[]) => void, reject: RejectString) => {
        let cb = (): string[] | MediaLibraryAniError => {
          let result: string[] | MediaLibraryAniError;
          try {
            result = this.moveAssetsToDirInner(assets, target, option);
          } catch (e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };

        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string[]);
            }
          }
        });
      });
    }

    moveAssetsByPath(assets: string[], target: Album, options?: BatchOperationOptions): Promise<string[]> {
      return new Promise<string[]>((resolve: (v: string[]) => void, reject: RejectString) => {
        let cb = (): string[] | MediaLibraryAniError => {
          let result: string[] | MediaLibraryAniError;
          try {
            result = this.moveAssetsByPathInner(assets, target, options);
          } catch (e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };

        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string[]);
            }
          }
        });
      });
    }

    startDeepOptimizeSpace(callback?: Callback<DeepOptimizeSpaceProgressInfo>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.startDeepOptimizeSpaceInner(callback);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    stopDeepOptimizeSpace(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.stopDeepOptimizeSpaceInner();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

  modifyAlbumDefaultCoverOrder(coverOrderInfos: Array<DefaultCoverOrderInfo>, disableModification: boolean,
    isAsyncRefreshAlbum: boolean): Promise<void> {
    return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.modifyAlbumDefaultCoverOrderInner(coverOrderInfos, disableModification, isAsyncRefreshAlbum);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          resolve(undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          reject(businessError(err.code as int, err.message));
        }
      });
    });
  }

  modifyHiddenAlbumDefaultCoverOrder(coverOrderInfos: Array<DefaultCoverOrderInfo>, disableModification: boolean,
    isAsyncRefreshAlbum: boolean): Promise<void> {
    return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
      let cb = (): MediaLibraryAniError | undefined => {
        try {
          this.modifyHiddenAlbumDefaultCoverOrderInner(coverOrderInfos, disableModification, isAsyncRefreshAlbum);
          return undefined;
        } catch(e) {
          return e as MediaLibraryAniError;
        }
      };
      taskpool.execute(cb).then((ret: Any): void => {
        if (isNullish(ret)) {
          resolve(undefined);
        } else {
          let err = ret as MediaLibraryAniError;
          reject(businessError(err.code as int, err.message));
        }
      });
    });
  }

    native startThumbnailCreationTask(predicate: dataSharePredicates.DataSharePredicates,
      callback: AsyncCallback<void>): int;
    native startCreateThumbnailTask(predicate: dataSharePredicates.DataSharePredicates): int;
    native stopThumbnailCreationTask(taskId: int): void;
    native registerChange(uri: string, forChildUris: boolean, callback: Callback<ChangeData>): void;
    native unRegisterChange(uri: string, callback?: Callback<ChangeData>): void;
    native getAssetsSync(options: FetchOptions): Array<PhotoAsset>;
    native getFileAssetsInfo(options: FetchOptions): Array<FileAssetInfo>;
    native getAssetsInner(options: FetchOptions): FetchResult<PhotoAsset>;
    native getBurstAssetsInner(burstKey: string, options: FetchOptions): FetchResult<PhotoAsset>;
    native createAssetSystemInner(displayName: string, options?: PhotoCreateOptions): PhotoAsset;
    native createAssetComponentInner(photoType: PhotoType, extension: string, options?: CreateOptions): string;
    native createPhotoAssetInner(photoType: PhotoType, extension: string, title?: string): string;
    native getAlbumsInner(type: AlbumType, subtype: AlbumSubtype, options?: FetchOptions): FetchResult<Album>;
    native getHiddenAlbumsInner(mode: HiddenPhotosDisplayMode, options?: FetchOptions): FetchResult<Album>;
    native getSharedPhotoAssets(options: FetchOptions): Array<SharedPhotoAsset>;
    native getDataAnalysisProgressInner(analysisType: AnalysisType): string;
    native getAlbumsByIdsInner(albumIds: Array<int>): Map<int, Album>;
    native createAssetsForAppInner(appInfo: AppInfo, photoCreationConfigs: Array<PhotoCreationConfig>): Array<string>;
    native createAssetsForAppWithModeInner(appInfo: AppInfo, authorizationMode: AuthorizationMode,
      photoCreationConfigs: Array<PhotoCreationConfig>): Array<string>;
    native createAssetsForAppWithAlbumInner(source: PhotoCreationSource, albumUri: string, isAuthorized: boolean,
      photoCreationConfigs: Array<PhotoCreationConfig>): Array<string>;
    native createAssetsWithAlbumInner(creationSettings: Array<CreationSetting>, whetherRealTimeThumb: boolean,
      albumUri?: string): Array<string>;
    native releaseInner(): void;
    native saveFormInfoInner(info: FormInfo): void;
    native saveGalleryFormInfoInner(info: GalleryFormInfo): void;
    native applyChangesInner(mediaChangeRequest: MediaChangeRequest): void;
    native applyShareAlbumChangesInner(mediaShareAlbumChangeRequest: MediaShareAlbumChangeRequest): Album | null;
    native cloneWithShareAlbumInner(owner: string, assets: PhotoAsset[], targetAlbum: Album, shareGroup: long,
      option?: BatchOperationOptions): Array<PhotoAsset>;
    native getIndexConstructProgressInner(): string;
    native grantPhotoUrisPermissionInner(param: GrantPhotoUrisPermissionParam,
      photoPermissionType: PhotoPermissionType, hideSensitiveType: HideSensitiveType): int;
    native grantPhotoUriPermissionInner(param: GrantPhotoUriPermissionParam, photoPermissionType: PhotoPermissionType,
      hideSensitiveType: HideSensitiveType): int;
    native cancelPhotoUriPermissionInner(tokenId: long, uri: string,
      photoPermissionType: PhotoPermissionType): int;
    native checkPhotoUrisReadPermissionInner(uris: Array<string>): Map<string, MediaAssetPermissionState>;
    native verifyPhotoAssetUrisInner(uris: Array<string>): Map<string, boolean>;
    native getPhotoIndexInner(photoUri: string, albumUri: string, options: FetchOptions): int;
    native PhotoAccessRemoveFormInfo(info: FormInfo): void;
    native removeGalleryFormInfoInner(info: GalleryFormInfo): void;
    native updateGalleryFormInfoInner(info: GalleryFormInfo): void;
    native getSupportedPhotoFormatsInner(photoType: PhotoType): Array<string>;
    native startAssetAnalysisInner(type: AnalysisType, assetUris?: Array<string>): int;
    native rebuildInner(): void;
    native getRebuildInfoInner(): RebuildProgressInfo;
    native clearRebuildInfoInner(): void;
    native onRebuildProgress(callback: Callback<RebuildProgressInfo>): void;
    native offRebuildProgress(callback?: Callback<RebuildProgressInfo>): void;
    native queryExtInner(sql: string): long;
    native invokeAnalysisToolInner(config: ToolInvokeConfig, callback: Callback<AnalysisToolResult>): string;
    native cancelAnalysisToolInner(config: ToolCancelConfig): void;
    native acquireDebugDatabaseInner(betaIssueId: string, betaScenario: string): Map<string, string>;
    native releaseDebugDatabaseInner(betaIssueId: string, dbFd: int): void;
    native onSinglePhotoAlbumChange(album: Album, callback: Callback<AlbumChangeInfos>): void;
    native offSinglePhotoAlbumChange(album?: Album, callback?: Callback<AlbumChangeInfos>): void;
    native onSinglePhotoChange(asset: PhotoAsset, callback: Callback<PhotoAssetChangeInfos>): void;
    native offSinglePhotoChange(asset?: PhotoAsset, callback?: Callback<PhotoAssetChangeInfos>): void;
    native onPhotoChange(callback: Callback<PhotoAssetChangeInfos>): void;
    native offPhotoChange(callback?: Callback<PhotoAssetChangeInfos>): void;
    native onSharePhotoChange(callback: Callback<PhotoAssetChangeInfos>): void;
    native offSharePhotoChange(callback?: Callback<PhotoAssetChangeInfos>): void;
    native onHiddenPhotoChange(callback: Callback<PhotoAssetChangeInfos>): void;
    native offHiddenPhotoChange(callback?: Callback<PhotoAssetChangeInfos>): void;
    native onTrashedPhotoChange(callback: Callback<PhotoAssetChangeInfos>): void;
    native offTrashedPhotoChange(callback?: Callback<PhotoAssetChangeInfos>): void;
    native onPhotoAlbumChange(callback: Callback<AlbumChangeInfos>): void;
    native offPhotoAlbumChange(callback?: Callback<AlbumChangeInfos>): void;
    native onShareAlbumChange(callback: Callback<AlbumChangeInfos>): void;
    native offShareAlbumChange(callback?: Callback<AlbumChangeInfos>): void;
    native onHiddenAlbumChange(callback: Callback<AlbumChangeInfos>): void;
    native offHiddenAlbumChange(callback?: Callback<AlbumChangeInfos>): void;
    native onTrashedAlbumChange(callback: Callback<AlbumChangeInfos>): void;
    native offTrashedAlbumChange(callback?: Callback<AlbumChangeInfos>): void;
    native getPhotoAlbumsInner(options?: FetchOptions): FetchResult<Album>;
    native setPreferredCompatibleModeInner(bundleName: string, config: PreferredCompatibleMode): void;
    native getPreferredCompatibleModeInner(bundleName: string): PreferredCompatibleMode;
    native getPhotoAlbumsOrderInner(orderStyle: int, options?: FetchOptions): FetchResult<AlbumOrder>;
    native setPhotoAlbumsOrderInner(orderStyle: int, albumOrders: Array<AlbumOrder>): void;
    native isMediaDataReadyInner(mediaDataKey: string): boolean;
    native canPerformDeepOptimizeSpaceInner(): boolean;
    native getDeepOptimizeSpaceInner(): long;
    native setFileCompatibleConfigSysInner(bundleName: string, config: AssetCompatibleCapability): void;
    native setFileCompatibleConfigInner(config: AssetCompatibleCapability): void;
    native getAssetCompatibleConfigInner(bundleName: string): AssetCompatibleCapability;
    // 子弹时间 4D 能力查询 native 入口
    native getLivePhoto4dCapabilityInner(bundleName: string): LivePhoto4dCapability;
    native checkShortTermPermissionInner(): boolean;
    native createAssetsHasPermissionInner(): Array<string>;
    native createAssetWithShortTermPermissionInner(context: Context, phCreationConfig: PhotoCreationConfig,
      appInfo: AppInfo, result: (retVal: string) => void): string;
    native getPhotoPickerComponentDefaultAlbumNameInner(context: Context,
      result: (retVal: string) => void): string;
    native showAssetsCreationDialogInner(context: Context, srcFileUris: Array<string>,
      photoCreationConfigs: Array<PhotoCreationConfig>, appInfo: AppInfo, isImageFullyDisplayed: boolean,
      result: (retVal: Array<string>) => void): Array<string>;
    native requestPhotoUrisReadPermissionInner(context: Context, srcFileUris: Array<string>, appName: string,
      result: (retVal: Array<string>) => void): Array<string>;
    native getAlbumIdByLpathInner(lpath: string): int;
    native getAlbumIdByBundleNameInner(bundleName: string): int;
    native onMediaLibraryAvailability(callback: Callback<MediaLibraryAvailability>): void;
    native offMediaLibraryAvailability(callback?: Callback<MediaLibraryAvailability>): void;
    native getAssetCompatibleUrisInner(bundleName: string, assets: Array<PhotoAsset>, compatibleFlags?: int): string[];
    native convertAssetToCompatibleAssetInner(assets: Array<PhotoAsset>): Array<PhotoAsset>;
    native convertToAssetInner(path: string): PhotoAsset;
    native moveAssetsToDirInner(assets: string[], targetDir: string, options?: BatchOperationOptions): string[];
    native moveAssetsByPathInner(assets: string[], target: Album, option?: BatchOperationOptions): string[];
    native startDeepOptimizeSpaceInner(callback?: Callback<DeepOptimizeSpaceProgressInfo>): void;
    native stopDeepOptimizeSpaceInner(): void;
    native modifyAlbumDefaultCoverOrderInner(coverOrderInfos: Array<DefaultCoverOrderInfo>,
      disableModification: boolean, isAsyncRefreshAlbum: boolean): void;
    native modifyHiddenAlbumDefaultCoverOrderInner(coverOrderInfos: Array<DefaultCoverOrderInfo>,
      disableModification: boolean, isAsyncRefreshAlbum: boolean): void;
  }

  export interface AssetCompatibleCapability {
    supportedHighResolution: boolean;
    supportedMimeType?: Array<string>;
  }

  class AssetCompatibleCapabilityHandle implements AssetCompatibleCapability {
    constructor() {}
    supportedHighResolution: boolean;
    supportedMimeType?: Array<string>;
  }

  /**
   * 子弹时间 4D 能力配置（system api）
   * - isGlobalActive=false：图库区分朋友圈和聊天进行转码，媒体库做单次访问控制
   * - isGlobalActive=true：全场景生效，不区分入口，媒体库不做单次访问控制
   * - supportedLivePhoto4d：是否支持子弹时间
   * 首次上库 isGlobalActive=false
   */
  export interface LivePhoto4dCapability {
    isGlobalActive: boolean;
    supportedLivePhoto4d: boolean;
  }

  class LivePhoto4dCapabilityHandle implements LivePhoto4dCapability {
    constructor() {}
    isGlobalActive: boolean = false;
    supportedLivePhoto4d: boolean = false;
  }

  /**
   * 临时兼容性转码配置（system api）
   * 语义：字段表示是否需要转码，true=需要转码，false=不需要
   * - assetCompatible=true：需要原兼容性兜底转码（HEIF/200M/4K）
   * - supportedLivePhoto4d=true：需要子弹时间视频兜底转码
   * 作为 createTemporaryCompatibleDuplicate 重载的必选参数；调用无参重载时按原 assetCompatible 行为（向后兼容）
   */
  export interface TemporaryCompatibleConfig {
    assetCompatible: boolean;
    supportedLivePhoto4d: boolean;
  }

  class TemporaryCompatibleConfigHandle implements TemporaryCompatibleConfig {
    constructor() {}
    assetCompatible: boolean = false;
    supportedLivePhoto4d: boolean = true;
  }

  export interface GalleryFormInfo {
    formId: string;
    assetUris?: Array<string>;
  }

  export interface FormInfo {
    formId: string;
    uri: string;
  }

  export enum NotifyType {
    NOTIFY_ADD,
    NOTIFY_UPDATE,
    NOTIFY_REMOVE,
    NOTIFY_ALBUM_ADD_ASSET,
    NOTIFY_ALBUM_REMOVE_ASSET
  }

  export enum DefaultChangeUri {
    DEFAULT_PHOTO_URI = 'file://media/Photo',
    DEFAULT_ALBUM_URI = 'file://media/PhotoAlbum',
    DEFAULT_HIDDEN_ALBUM_URI = 'file://media/HiddenAlbum'
  }

  export interface ChangeData {
    type: NotifyType;
    uris: Array<string>;
    extraUris: Array<string>;
    sharedPhotoAssets: Array<SharedPhotoAsset>;
    sharedAlbumAssets: Array<SharedAlbumAsset>;
    sharedExtraPhotoAssets: Array<SharedPhotoAsset>;
  }

  class ChangeDataHandle implements ChangeData {
    constructor() {}
    type: NotifyType;
    uris: Array<string> = new Array<string>();
    extraUris: Array<string> = new Array<string>();
    sharedPhotoAssets: Array<SharedPhotoAsset> = new Array<SharedPhotoAsset>();
    sharedAlbumAssets: Array<SharedAlbumAsset> = new Array<SharedAlbumAsset>();
    sharedExtraPhotoAssets: Array<SharedPhotoAsset> = new Array<SharedPhotoAsset>();
  }

  export enum PhotoViewMIMETypes {
    IMAGE_TYPE = 'image/*',
    VIDEO_TYPE = 'video/*',
    IMAGE_VIDEO_TYPE = '*/*',
    MOVING_PHOTO_IMAGE_TYPE = 'image/movingPhoto'
  }

  export enum SingleSelectionMode {
    BROWSER_MODE = 0,
    SELECT_MODE = 1,
    BROWSER_AND_SELECT_MODE = 2
  }
  export enum PickerColorMode {
    AUTO = 0,
    LIGHT = 1,
    DARK = 2
  }

  export enum SortType {
    DATE_TAKEN_ASC = 0,
    DATE_TAKEN_DESC = 1,
    DATE_ADDED_ASC = 2,
    DATE_ADDED_DESC = 3,
    DISPLAY_NAME_ASC = 4,
    DISPLAY_NAME_DESC = 5,
    FILE_SIZE_ASC = 6,
    FILE_SIZE_DESC = 7
  }

  export class BaseSelectOptions {
    MIMEType: PhotoViewMIMETypes | undefined;
    maxSelectNumber: int | undefined;
    isSearchSupported: boolean | undefined;
    isPhotoTakingSupported: boolean | undefined;
    recommendationOptions: RecommendationOptions | undefined;
    preselectedUris: Array<string> | undefined;
    isPreviewForSingleSelectionSupported: boolean | undefined;
      singleSelectionMode: SingleSelectionMode | undefined;
    mimeTypeFilter: MimeTypeFilter | undefined;
    fileSizeFilter: FileSizeFilter | undefined;
    videoDurationFilter: VideoDurationFilter | undefined;
    combinedMediaTypeFilter: Array<string> | undefined;
    photoViewMimeTypeFileSizeFilters: Array<PhotoViewMimeTypeFileSizeFilter> | undefined;
    isMovingPhotoBadgeShown: boolean | undefined;
    assetFilter: Array<OperationItem> | undefined;
    autoPlayScenes: Array<AutoPlayScene> | undefined;
    gridPinchMode: GridPinchMode | undefined;
    globalMovingPhotoState: MovingPhotoBadgeStateType | undefined;
    showDateOnScrollbar: boolean | undefined;
    assetCompatibleCapability: AssetCompatibleCapability | undefined;
    preferredCompatibleMode: PreferredCompatibleMode | undefined;
    // 子弹时间相关选择参数（system 字段，承载子弹时间选择参数传递至媒体库转码流程）
    supportedLivePhoto4d: boolean | undefined;
    contextRecoveryInfo: ContextRecoveryInfo | undefined;
    isDestroyedWithNavigation: boolean | undefined;
    maxPhotoSelectNumber: int | undefined;
    maxVideoSelectNumber: int | undefined;
    isReturnToPhotoBrowserEnabled: boolean | undefined;
    isSelectionNumberVisible: boolean | undefined;
    isSelectionOrderAdjustable: boolean | undefined;
    recommendationTypeList: Array<RecommendationType> | undefined;
    defaultRecommendationType: RecommendationType | undefined;
    pickerColorMode: PickerColorMode | undefined;
    textColor?: string;
    sortType: SortType | undefined;
  }

  export class PhotoSelectOptions extends BaseSelectOptions {
    isEditSupported: boolean | undefined;
    isOriginalSupported: boolean | undefined;
    subWindowName: string | undefined;
    themeColor: CustomColors | undefined;
    completeButtonText: CompleteButtonText | undefined;
    userId: int | undefined;
    isPc: boolean | undefined;
  }

  export class RecommendationOptions {
    recommendationType: RecommendationType | undefined;
    textContextInfo: TextContextInfo | undefined;
  }

  export interface TextContextInfo {
    text?: string;
  }

  export class PhotoViewMimeTypeFileSizeFilter {
    photoViewMimeType: PhotoViewMIMETypes;
    sizeFilter: FileSizeFilter;
  }

  export type OperationValueType = long | double | string | boolean;

  export enum OperationType {
    EQUAL_TO = 1,
    NOT_EQUAL_TO = 2,
    GREATER_THAN = 3,
    LESS_THAN = 4,
    GREATER_THAN_OR_EQUAL_TO = 5,
    LESS_THAN_OR_EQUAL_TO = 6,
    AND = 7,
    OR = 8,
    IN = 9,
    NOT_IN = 10,
    BEGIN_WRAP = 11,
    END_WRAP = 12,
    BETWEEN = 13,
    NOT_BETWEEN = 14
  }

  export class OperationItem {
    operationType: OperationType;
    field?: PhotoKeys;
    value?: Array<OperationValueType>;
  }

  export class RequestReadPermissionResult {
    authorizedUris?: Array<string>;
    invalidUris?: Array<string>;
  }

  export enum GridPinchModeType {
    FULL_FUNCTION_GRID = 0
  }

  export class GridPinchMode {
    gridPinchModeType?: GridPinchModeType;
    defaultGridLevel?: GridLevel;
  }

  export class RecentPhotoOptions {
    period?: int;
    MIMEType?: PhotoViewMIMETypes;
    photoSource?: PhotoSource;
  }

  export class RecentPhotoInfo {
    dateTaken?: long;
    identifier?: string;
  }

  export enum PhotoSource {
    ALL = 0,
    CAMERA = 1,
    SCREENSHOT = 2
  }

  export class PhotoSelectResult {
    photoUris: Array<string> = new Array<string>();
    isOriginalPhoto: boolean = false;
    contextRecoveryInfo?: ContextRecoveryInfo;
    movingPhotoBadgeStates?: Array<MovingPhotoBadgeStateType>;
  }

  export class PhotoViewPicker {

    select(option?: PhotoSelectOptions): Promise<PhotoSelectResult>{
      let context: Context|undefined = undefined;
      try {
        let uicontext = UIContext.getCallingScopeUIContext();
        if (uicontext) {
          context = uicontext.getHostContext();
        }
      } catch (Error) {
        return new Promise<PhotoSelectResult>((resolve: (v: PhotoSelectResult) => void, reject: RejectString) => {
          reject(businessError<string>(-1, "getContext failed"));
        });
      }

      if (context === undefined || context === null) {
        return new Promise<PhotoSelectResult>((resolve: (v: PhotoSelectResult) => void, reject: RejectString) => {
          reject(businessError<string>(-1, "getContext Context is null") );
        });
      }

      if (option != undefined) {
        option.isPc = deviceinfo.deviceType === '2in1' ;
      } else {
        option = new PhotoSelectOptions();
      }
      const worker = new EAWorker();
      return new Promise<PhotoSelectResult>((resolve: (v: PhotoSelectResult) => void, reject: RejectString) => {
        try {
          let func = (context: Context, option: PhotoSelectOptions): PhotoSelectResult | MediaLibraryAniError => {
            let ret: PhotoSelectResult | MediaLibraryAniError;
            try{
              ret = this.startPhotoPickerInner(context, option);
            } catch(e) {
              ret = e as MediaLibraryAniError;
            }
            return ret;
          };
          let funcAsync = async (context: Context, option: PhotoSelectOptions) => {
            worker.start();
            const job = worker.run<PhotoSelectResult | MediaLibraryAniError>(func, context, option);
            let result = job.Await();
            worker.join();
            if (result instanceof MediaLibraryAniError) {
              reject(businessError<string>(result.code.toInt(), result.message));
            } else if (isNullish(result)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(result as PhotoSelectResult);
            }
          };
          funcAsync(context!, option!);
        } catch (e) {
          worker.join();
          reject(businessError<string>(-1, "Process failed"));
        }
      });
    }

    select(option: PhotoSelectOptions, callback: AsyncCallback<PhotoSelectResult | undefined>): void {
      let context: Context|undefined = undefined;
      try {
        let uicontext = UIContext.getCallingScopeUIContext();
        if (uicontext) {
          context = uicontext.getHostContext();
        }
      } catch (Error) {
        callback(businessError(-1, "getContext failed"), undefined);
        return;
      }

      if (context === undefined || context === null) {
        callback(businessError(-1, "getContext Context is nill"), undefined);
        return;
      }
      if (option != undefined) {
        option.isPc = deviceinfo.deviceType === '2in1' ;
      }

      const worker = new EAWorker();
      try {
        let func = (context: Context, option: PhotoSelectOptions): PhotoSelectResult | MediaLibraryAniError => {
          let ret: PhotoSelectResult | MediaLibraryAniError;
          try{
            ret = this.startPhotoPickerInner(context!, option);
          } catch(e) {
            ret = e as MediaLibraryAniError;
          }
          return ret;
        };
        let funcAsync = async (context: Context, option: PhotoSelectOptions) => {
          worker.start();
          const job = worker.run<PhotoSelectResult | MediaLibraryAniError>(func, context, option);
          let result = job.Await();
          worker.join();
          if (result instanceof MediaLibraryAniError) {
            callback(businessError(result.code.toInt(), result.message), undefined);
          } else if (isNullish(result)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), result as PhotoSelectResult);
          }
        };
        funcAsync(context!, option!);
      } catch (e) {
        worker.join();
        callback(businessError(-1, "Process failed"), undefined);
      }
    }

    select(callback: AsyncCallback<PhotoSelectResult | undefined>): void {
      let context: Context|undefined = undefined;
      try {
        let uicontext = UIContext.getCallingScopeUIContext();
        if (uicontext) {
          context = uicontext.getHostContext();
        }
      } catch (Error) {
        callback(businessError(-1, "getContext failed"), undefined);
        return;
      }

      if (context === undefined || context === null) {
        callback(businessError(-1, "getContext Context is nill"), undefined);
        return;
      }

      let option = new PhotoSelectOptions();
      const worker = new EAWorker();
      try {
        let func = (context: Context, option: PhotoSelectOptions): PhotoSelectResult | MediaLibraryAniError => {
          let ret: PhotoSelectResult | MediaLibraryAniError;
          try{
            ret = this.startPhotoPickerInner(context!, option);
          } catch(e) {
            ret = e as MediaLibraryAniError;
          }
          return ret;
        };
        let funcAsync = async (context: Context, option: PhotoSelectOptions) => {
          worker.start();
          const job = worker.run<PhotoSelectResult | MediaLibraryAniError>(func, context, option);
          let result = job.Await();
          worker.join();
          if (result instanceof MediaLibraryAniError) {
            callback(businessError(result.code.toInt(), result.message), undefined);
          } else if (isNullish(result)) {
            callback(businessError(-1, "Operation failed"), undefined);
          } else {
            callback(businessError(0), result as PhotoSelectResult);
          }
        };
        funcAsync(context!, option!);
      } catch (e) {
        worker.join();
        callback(businessError(-1, "Process failed"), undefined);
      }
    }

    native startPhotoPickerInner(context: Context, config: PhotoSelectOptions): PhotoSelectResult;
  }

  export enum MovingPhotoBadgeStateType {
    NOT_MOVING_PHOTO = 0,
    MOVING_PHOTO_ENABLED = 1,
    MOVING_PHOTO_DISABLED =	2
  }

  export class AutoPlayScene {
    sceneType: SceneType;
    playMode: PlayMode;
  }

  export enum SceneType {
    GRID_TO_PHOTO_BROWSER = 0,
    PHOTO_BROWSER_SWIPE = 1,
  }

  export enum PlayMode {
    DEFAULT = 0,
    AUTO_PLAY = 1,
  }
  
  export enum GridLevel {
    SPACIOUS = 0,
    STANDARD = 1,
    COMPACT = 2
  }

  export enum VideoMode {
    DEFAULT = 0,
    LOG_VIDEO = 1
  }

  export class MediaAssetEditData {
    private _compatibleFormat: string;
    private _formatVersion: string;
    private _data: string;
    private nativeHandle: long = 0;

    private native nativeConstructor(compatibleFormat: string, formatVersion: string): void;
    private native compatibleFormatSetter(format: string): void;
    private native compatibleFormatGetter(): string;
    private native formatVersionSetter(version: string): void;
    private native formatVersionGetter(): string;
    private native dataSetter(data: string): void;
    private native dataGetter(): string;

    constructor(compatibleFormat: string, formatVersion: string) {
      this.nativeConstructor(compatibleFormat, formatVersion);
    }

    private create(context: long): void {
      if (this.nativeHandle == 0) {
        this.nativeHandle = context;
      }
    }

    set compatibleFormat(format: string) {
      this.compatibleFormatSetter(format);
    }

    get compatibleFormat(): string {
      return this.compatibleFormatGetter();
    }

    set formatVersion(version: string) {
      this.formatVersionSetter(version);
    }

    get formatVersion(): string {
      return this.formatVersionGetter();
    }

    set data(data: string) {
      this.dataSetter(data);
    }

    get data(): string {
      return this.dataGetter();
    }
  }

  export enum ResourceType {
    IMAGE_RESOURCE = 1,
    VIDEO_RESOURCE = 2,
    PHOTO_PROXY = 3,
    PRIVATE_MOVING_PHOTO_RESOURCE = 4,
    PRIVATE_MOVING_PHOTO_METADATA = 5
  }

  export enum ImageFileType {
    JPEG = 1,
    HEIF = 2
  }

  export enum MovingPhotoEffectMode {
    DEFAULT = 0,
    BOUNCE_PLAY = 1,
    LOOP_PLAY = 2,
    LONG_EXPOSURE = 3,
    MULTI_EXPOSURE = 4,
    CINEMA_GRAPH = 5,
    IMAGE_ONLY = 10
  }

  export enum VideoEnhancementType {
    QUALITY_ENHANCEMENT_LOCAL = 0,
    QUALITY_ENHANCEMENT_CLOUD = 1,
    QUALITY_ENHANCEMENT_LOCAL_AND_CLOUD = 2
  }

  export interface MediaChangeRequest {
    readonly comment: string;
  }

  export type AssetType = PhotoAsset | string;

  export interface AssetUriResult {
    originalUri: string;
    resultUri: string;
    isSuccess: boolean;
  };

  class AssetUriResultHandle implements AssetUriResult {
    originalUri: string = "";
    resultUri: string = "";
    isSuccess: boolean = false;
  }

  export class MediaAssetChangeRequest implements MediaChangeRequest {
    readonly comment: string = "";
    private nativeHandle: long = 0;

    constructor(asset: PhotoAsset) {
      this.nativeConstructor(asset);
    }

    native static createImageAssetRequest(context: Context, fileUri: string): MediaAssetChangeRequest | null;

    native static createVideoAssetRequest(context: Context, fileUri: string): MediaAssetChangeRequest | null;

    static createAssetRequest(context: Context, displayName: string,
      options?: PhotoCreateOptions): MediaAssetChangeRequest | null{
      return MediaAssetChangeRequest.createAssetRequestByPhotoCreateOptions(context, displayName, options);
    }

    static createAssetRequest(context: Context, photoType: PhotoType, extension: string,
      options?: CreateOptions): MediaAssetChangeRequest | null{
      return MediaAssetChangeRequest.createAssetRequestByCreateOptions(context, photoType, extension, options);
    }

    static deleteAssets(context: Context, assets: Array<AssetType> | Array<string>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            MediaAssetChangeRequest.deleteAssetsSync(context, assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    static deleteAssetsToTrashWithUris(context: Context, assets: Array<string>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            MediaAssetChangeRequest.deleteAssetsSync(context, assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code.toInt(), err.message));
          }
        });
      });
    }
    
    getWriteCacheHandler(): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) : void => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result = this.getWriteCacheHandlerInner();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    native getAsset(): PhotoAsset | null;

    native setFavorite(favoriteState: boolean): void;
    native setHidden(hiddenState: boolean): void;
    native setUserComment(userComment: string): void;
    native setLocation(longitude: double, latitude: double): void;
    native setTitle(title: string): void;
    native setHiddenAttribute(hiddenState: boolean): void;
    native setTitleByFile(name: string): void;

    native setEditData(editData: MediaAssetEditData): void;

    native setCameraEditData(editData: MediaAssetEditData): void;

    native getWriteCacheHandlerInner(): int;

    native addResource(type: ResourceType, fileUri: string): void;

    native addResource(type: ResourceType, data: ArrayBuffer): void;

    native addResource(type: ResourceType, proxy: PhotoProxy): void;

    native setCameraShotKey(cameraShotKey: string): void;

    native saveCameraPhoto(): void;

    native saveCameraPhoto(imageFileType: ImageFileType): void;

    native discardCameraPhoto(): void;

    native setEffectMode(mode: MovingPhotoEffectMode): void;

    native setLivePhoto4dStatus(livePhoto4dStatus: int, livePhoto4dLatestPair?: string): void;

    native setOrientation(orientation: int): void;

    native setVideoEnhancementAttr(videoEnhancementType: VideoEnhancementType, photoId: string): void;

    native setSupportedWatermarkType(watermarkType: WatermarkType): void;

    native setSupportedDeferredEffects(deferredEffects: int): void;

    native setDeferredEffectsStatus(deferredEffectStatus: int): void;

    static deleteLocalAssetsPermanently(context: Context, assets: Array<PhotoAsset>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            MediaAssetChangeRequest.deleteLocalAssetsPermanentlySync(context, assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    static deleteLocalAssetsPermanentlyWithUri(context: Context, assetUris: Array<string>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            MediaAssetChangeRequest.deleteLocalAssetsPermanentlyWithUriSync(context, assetUris);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    static deleteAssetsPermanentlyWithUri(context: Context, assetUris: Array<string>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            MediaAssetChangeRequest.deleteAssetsPermanentlyWithUriSync(context, assetUris);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    static deleteLocalAssetsAndGetUris(context: Context,
      assetUris: Array<string>): Promise<Array<AssetUriResult>> {
      return new Promise<Array<AssetUriResult>>((resolve: (v: Array<AssetUriResult>) => void,
        reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | Array<AssetUriResult> => {
          try {
            return MediaAssetChangeRequest.deleteLocalAssetsAndGetUrisSync(context, assetUris);
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError(-1, "Operation failed"));
            } else {
              resolve(ret as Array<AssetUriResult>);
            }
          }
        });
      });
    }

    static recoverAssetsAndGetUris(context: Context,
      assetUris: Array<string>): Promise<Array<AssetUriResult>> {
      return new Promise<Array<AssetUriResult>>((resolve: (v: Array<AssetUriResult>) => void,
        reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | Array<AssetUriResult> => {
          try {
            return MediaAssetChangeRequest.recoverAssetsAndGetUrisSync(context, assetUris);
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError(-1, "Operation failed"));
            } else {
              resolve(ret as Array<AssetUriResult>);
            }
          }
        });
      });
    }

    private create(nativePointer: long): void {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePointer;
      }
    }

    private native nativeConstructor(asset: PhotoAsset): void;
    private native static createAssetRequestByPhotoCreateOptions(context: Context, displayName: string,
      options?: PhotoCreateOptions): MediaAssetChangeRequest | null;
    private native static createAssetRequestByCreateOptions(context: Context, photoType: PhotoType, extension: string,
      options?: CreateOptions): MediaAssetChangeRequest | null;
    private native static deleteAssetsSync(context: Context, assets: Array<AssetType> | Array<string>): void;
    private native static deleteLocalAssetsPermanentlySync(context: Context, assets: Array<PhotoAsset>): void;
    private native static deleteLocalAssetsPermanentlyWithUriSync(context: Context, assetUris: Array<string>): void;
    private native static deleteAssetsPermanentlyWithUriSync(context: Context, assetUris: Array<string>): void;
    private native static deleteLocalAssetsAndGetUrisSync(context: Context,
      assetUris: Array<string>): Array<AssetUriResult>;
    private native static recoverAssetsAndGetUrisSync(context: Context,
      assetUris: Array<string>): Array<AssetUriResult>;
  }

  export class MediaAssetsChangeRequest implements MediaChangeRequest {
    readonly comment: string = "";
    private nativeHandle: long = 0;

    constructor(assets: Array<PhotoAsset>) {
      this.nativeConstructor(assets);
    }

    native setFavorite(favoriteState: boolean): void;

    native setHidden(hiddenState: boolean): void;

    native setUserComment(userComment: string): void;
    native setIsRecentShow(isRencentShow: boolean): void;

    private create(context: long): void {
      if (this.nativeHandle == 0) {
        this.nativeHandle = context;
      }
    }

    native nativeConstructor(assets: Array<PhotoAsset>): void;
  }

  export class MediaAlbumChangeRequest implements MediaChangeRequest {
    readonly comment: string = "";
    private nativeHandle: long = 0;

    constructor(album: Album) {
      this.nativeConstructor(album);
    }

    native static createAlbumRequest(context: Context, name: string): MediaAlbumChangeRequest | null;

    static deleteAlbums(context: Context, albums: Array<Album>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: RejectString) : void => {
        let cb = (): undefined | MediaLibraryAniError => {
          try {
            return MediaAlbumChangeRequest.deleteAlbumsSync(context, albums);
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              resolve(undefined);
            } else {
              reject(businessError<string>(-1, 'Operation failed'));
            }
          }
        });
      });
    }

    static deleteAlbumsWithUri(context: Context, albumUris: Array<string>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: RejectString) : void => {
        let cb = (): undefined | MediaLibraryAniError => {
          try {
            return MediaAlbumChangeRequest.deleteAlbumsWithUriSync(context, albumUris);
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              resolve(undefined);
            } else {
              reject(businessError<string>(-1, 'Operation failed'));
            }
          }
        });
      });
    }

    native getAlbum(): Album | null;

    native setCoverUri(coverUri: string): void;

    native setAlbumName(name: string): void;

    native addAssets(assets: Array<PhotoAsset>): void;

    native moveAssets(assets: Array<PhotoAsset>, targetAlbum: Album): void;

    native moveAssetsWithUri(assetUris: Array<string>, targetAlbum: Album): void;

    native recoverAssets(assets: Array<PhotoAsset>): void;

    native recoverAssetsWithUri(assetUris: Array<string>): void;

    native deleteAssets(assets: Array<PhotoAsset>): void;

    native deleteAssetsWithUri(assetUris: Array<string>): void;

    native setIsMe(): void;

    native setDisplayLevel(displayLevel: int): void;

    native dismissAssets(assets: Array<PhotoAsset>): void;

    native mergeAlbum(album: Album): void;

    native absorbAlbum(album: Album): void;

    native placeBefore(album: Album): void;

    native dismiss(): void;

    native resetCoverUri(): void;

    native removeAssets(assets: Array<PhotoAsset>): void;

    native operateAttribute(operation: AlbumOperation): void;

    native setHiddenAttribute(hiddenState: boolean, inherited: boolean): void;

    native setAlbumNameByFile(name: string): void;

    private create(context: long): void {
      if (this.nativeHandle == 0) {
        this.nativeHandle = context;
      }
    }

    native nativeConstructor(album: Album): void;
    native static deleteAlbumsSync(context: Context, albums: Array<Album>): void;
    native static deleteAlbumsWithUriSync(context: Context, albumUris: Array<string>): void;
  }

  export class MediaAnalysisAlbumChangeRequest extends MediaAlbumChangeRequest {
    private nativeHandle: long = 0;
    constructor(album: Album) {
      super(album);
    }
    private create(context: long): void {
      if (this.nativeHandle == 0) {
        this.nativeHandle = context;
      }
    }

    native static createAnalysisAlbumRequest(context: Context, name: string ,
      subtype: AlbumSubtype): MediaAlbumChangeRequest | null;

    native setOrderPosition(assets: Array<PhotoAsset>, position: Array<int>): void;
    native setDefaultCoverUri(uri: string): void;
  }

  export class MediaShareAlbumChangeRequest implements MediaChangeRequest {
    readonly comment: string = "";
    private nativeHandle: long = 0;

    constructor(album: Album) {
      this.nativeConstructor(album);
    }

    static createShareAlbum(context: Context, owner: string, name: string,
      cloudId: string, albumConfig: ValuesBucket): MediaShareAlbumChangeRequest | null {
      return MediaShareAlbumChangeRequest.createShareAlbumByConfig(context, owner, name, cloudId, albumConfig);
    }

    static deleteShareAssets(context: Context, owner: string, assets: Array<string>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            MediaShareAlbumChangeRequest.deleteShareAssetsSync(context, owner, assets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    private create(context: long): void {
      if (this.nativeHandle == 0) {
        this.nativeHandle = context;
      }
    }

    native nativeConstructor(album: Album): void;
    native static createShareAlbumByConfig(context: Context, owner: string, name: string,
      cloudId: string, albumConfig: ValuesBucket): MediaShareAlbumChangeRequest | null;
    native static deleteShareAssetsSync(context: Context, owner: string, assets: Array<string>): void;
  }

  export interface AlbumOperation {
    attr: AlbumAttribute;
    type: AlbumOperationType;
    values: Array<string>;
  }

  export enum AlbumAttribute {
    NICK_NAME_ATTR = "nickname",
    IS_REMOVED_ATTR = "is_removed",
    EXTRA_INFO_ATTR = "extra_info",
    FRIEND_ID_ATTR = "friend_id",
    CONTACT_INFO_ATTR = "contact_info",
    HIDDEN_ATTR = "hidden",
  }

  export interface AlbumAttributeInfo {
    attrValue?: string;
  }

  class AlbumAttributeInfoHandler implements AlbumAttributeInfo {
    constructor() {}
    attrValue?: string;
  }

  export enum AlbumOperationType {
    ADD = "add",
    REMOVE = "remove",
    UPDATE = "update",
  }

  export interface SharedPhotoAsset {
    fileId: int;
    uri: string;
    data: string;
    mediaType: PhotoType;
    displayName: string;
    size: long;
    dateAdded: long;
    dateModified: long;
    duration: int;
    width: int;
    height: int;
    dateTaken: long;
    orientation: int;
    isFavorite: boolean;
    title: string;
    position: PositionType;
    dateTrashed: long;
    hidden: boolean;
    userComment: string;
    cameraShotKey: string;
    dateYear: string;
    dateMonth: string;
    dateDay: string;
    pending: boolean;
    dateAddedMs: long;
    dateModifiedMs: long;
    dateTrashedMs: long;
    subtype: PhotoSubtype;
    movingPhotoEffectMode: MovingPhotoEffectMode;
    dynamicRangeType: DynamicRangeType;
    thumbnailReady: boolean;
    lcdSize: string;
    thmSize: string;
    thumbnailModifiedMs?: long;
    thumbnailVisible: ThumbnailVisibility;
  }

  class SharedPhotoAssetHandle implements SharedPhotoAsset {
    fileId: int;
    uri: string = "";
    data: string = "";
    mediaType: PhotoType;
    displayName: string = "";
    size: long;
    dateAdded: long;
    dateModified: long;
    duration: int;
    width: int;
    height: int;
    dateTaken: long;
    orientation: int;
    isFavorite: boolean;
    title: string = "";
    position: PositionType;
    dateTrashed: long;
    hidden: boolean;
    userComment: string = "";
    cameraShotKey: string = "";
    dateYear: string = "";
    dateMonth: string = "";
    dateDay: string = "";
    pending: boolean;
    dateAddedMs: long;
    dateModifiedMs: long;
    dateTrashedMs: long;
    subtype: PhotoSubtype;
    movingPhotoEffectMode: MovingPhotoEffectMode;
    dynamicRangeType: DynamicRangeType;
    thumbnailReady: boolean;
    lcdSize: string = "";
    thmSize: string = "";
    thumbnailModifiedMs?: long;
    thumbnailVisible: ThumbnailVisibility;
  }

  export interface SharedAlbumAsset {
    albumId: int;
    albumType: AlbumType;
    albumSubtype: AlbumSubtype;
    albumName: string;
    coverUri: string;
    count: int;
    imageCount: int;
    videoCount: int;
  }

  class SharedAlbumAssetHandle implements SharedAlbumAsset {
    albumId: int;
    albumType: AlbumType;
    albumSubtype: AlbumSubtype;
    albumName: string = "";
    coverUri: string = "";
    count: int;
    imageCount: int;
    videoCount: int;
    coverSharedPhotoAsset: SharedPhotoAsset;
  }

  export interface MovingPhoto {
    requestContent(imageFileUri: string, videoFileUri: string): Promise<void>;
    requestContent(resourceType: ResourceType, fileUri: string): Promise<void>;
    requestContent(resourceType: ResourceType): Promise<ArrayBuffer>;
    getUri(): string | null;
    isVideoReady(): Promise<boolean>;
  }

  export interface FileAssetInfo {
    file_id: int;
    uri: string;
    media_type: PhotoType;
    display_name: string;
    size: long;
    date_added: long;
    date_modified: long;
    duration: int;
    width: int;
    height: int;
    date_taken: long;
    orientation: int;
    is_favorite: boolean;
    title: string;
    position: PositionType;
    date_trashed: long;
    hidden: boolean;
    user_comment: string;
    camera_shot_key: string;
    date_year: string;
    date_month: string;
    date_day: string;
    pending: boolean;
    date_added_ms: long;
    date_modified_ms: long;
    date_trashed_ms: long;
    subtype: PhotoSubtype;
  }

  class FileAssetInfoHandle implements FileAssetInfo {
    file_id: int;
    uri: string = "";
    media_type: PhotoType;
    display_name: string = "";
    size: long;
    date_added: long;
    date_modified: long;
    duration: int;
    width: int;
    height: int;
    date_taken: long;
    orientation: int;
    is_favorite: boolean;
    title: string = "";
    position: PositionType;
    date_trashed: long;
    hidden: boolean;
    user_comment: string = "";
    camera_shot_key: string = "";
    date_year: string = "";
    date_month: string = "";
    date_day: string = "";
    pending: boolean;
    date_added_ms: long;
    date_modified_ms: long;
    date_trashed_ms: long;
    subtype: PhotoSubtype;
  }

  class MovingPhotoHandle implements MovingPhoto {
    private nativeMovingPhoto: long = 0;

    constructor(context: long) {
      if (this.nativeMovingPhoto == 0) {
        this.nativeMovingPhoto = context;
      }
    }

    private static native transferToDynamicMovingPhoto(input: MovingPhotoHandle): Any;
    private static native transferToStaticMovingPhoto(input: ESValue): MovingPhotoHandle;

    static transferDynamic(input: Object): Any {
      return MovingPhotoHandle.transferToDynamicMovingPhoto(input as MovingPhotoHandle);
    }
    static transferStatic(input: Any): Object {
      if (input === undefined || input === null) {
        throw new Error("Input is null or undefined");
      }
      let dyESValue: ESValue = ESValue.wrap(input);
      if( dyESValue === undefined || dyESValue === null) {
        throw new Error("Input is not a valid ESValue");
      }
      let output: MovingPhotoHandle = MovingPhotoHandle.transferToStaticMovingPhoto(dyESValue);
      if (output === null) {
        throw new Error("Failed to transfer to MovingPhotoHandle");
      }
      return output as Object;
    }


    requestContent(imageFileUri: string, videoFileUri: string): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): undefined | MediaLibraryAniError => {
          try {
            this.requestContentByImageFileAndVideoFile(imageFileUri, videoFileUri);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    requestContent(resourceType: ResourceType, fileUri: string): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): undefined | MediaLibraryAniError => {
          try {
            this.requestContentByResourceTypeAndFile(resourceType, fileUri);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    requestContent(resourceType: ResourceType): Promise<ArrayBuffer> {
      return new Promise<ArrayBuffer>((resolve: (v: ArrayBuffer) => void, reject: RejectString): void => {
        let cb = (): ArrayBuffer | MediaLibraryAniError => {
          let result: ArrayBuffer | MediaLibraryAniError;
          try {
            result = this.requestContentByResourceType(resourceType);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as ArrayBuffer);
            }
          }
        });
      });
    }

    isVideoReady(): Promise<boolean> {
      return new Promise<boolean>((resolve: (v: boolean) => void, reject: RejectString) => {
        let cb = (): boolean | MediaLibraryAniError => {
          let result: boolean | MediaLibraryAniError;
          try {
            result = this.isVideoReadyInner();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as boolean);
            }
          }
        });
      });
    }

    native getUri(): string | null;
    native requestContentByImageFileAndVideoFile(imageFileUri: string, videoFileUri: string): void;
    native requestContentByResourceTypeAndFile(resourceType: ResourceType, fileUri: string): void;
    native requestContentByResourceType(resourceType: ResourceType): ArrayBuffer;
    native isVideoReadyInner(): boolean;
  }

  export enum HighlightAlbumInfoType {
    COVER_INFO = 0,
    PLAY_INFO = 1,
    ALBUM_INFO = 2
  }

  export type ValueType = int | long | double | string | boolean | Uint8Array | null;
  export type ValuesBucket = Record<string, ValueType>;

  export class ResultSet {
    private static readonly cleaner = new FinalizationRegistry<long>((handle: long): void => {
      ResultSet.releaseInner(handle);
    });
    columnCount: int;
    rowCount: int;
    rowIndex: int;
    isAtLastRow: boolean;

    private readonly nativeValue: long;

    private constructor(handle: long, columnCount: int, rowCount: int, rowIndex: int, isAtLastRow: boolean) {
      this.nativeValue = handle;
      this.columnCount = columnCount;
      this.rowCount = rowCount;
      this.rowIndex = rowIndex;
      this.isAtLastRow = isAtLastRow;
      ResultSet.cleaner.register(this, handle);
    }

    native goToRow(position: int): boolean;
    native goToFirstRow(): boolean;
    native goToNextRow(): boolean;
    native getValue(columnIndex: int): ValueType;
    native getRow(): ValuesBucket;
    native close(): void;

    private static native releaseInner(handle: long): void;

    private static wrapBlob(buffer: ArrayBuffer): Uint8Array {
      return new Uint8Array(buffer);
    }

    private static createRow(): ValuesBucket {
      return {};
    }

    private static setRowValue(row: ValuesBucket, key: string, value: ValueType): void {
      row[key] = value;
    }
  }

  export enum HighlightUserActionType {
    INSERTED_PIC_COUNT = 0,
    REMOVED_PIC_COUNT,
    SHARED_SCREENSHOT_COUNT,
    SHARED_COVER_COUNT,
    RENAMED_COUNT,
    CHANGED_COVER_COUNT,
    RENDER_VIEWED_TIMES = 100,
    RENDER_VIEWED_DURATION,
    ART_LAYOUT_VIEWED_TIMES,
    ART_LAYOUT_VIEWED_DURATION
  }

  export enum ThumbnailType {
    LCD = 1,
    THM = 2
  }

  export class HighlightAlbum {
    private nativePhotoAlbum: long = 0;

    constructor(album: Album) {
      let nativePtr: long = this.nativeConstructor(album);
      if (nativePtr != 0) {
        this.nativePhotoAlbum = nativePtr;
      }
    }

    getHighlightAlbumInfo(type: HighlightAlbumInfoType): Promise<string> {
      return new Promise<string>((resolve: (v: string) => void, reject: RejectString) => {
        let cb = (): string | MediaLibraryAniError => {
          let result: string | MediaLibraryAniError;
          try {
            result = this.getHighlightAlbumInfoInner(type);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as string);
            }
          }
        });
      });
    }

    getHighlightResource(resourceUri: string): Promise<ArrayBuffer> {
      return new Promise<ArrayBuffer>((resolve: (v: ArrayBuffer) => void, reject: RejectString) => {
        let cb = (): ArrayBuffer | MediaLibraryAniError => {
          let result: ArrayBuffer | MediaLibraryAniError;
          try {
            result = this.getHighlightResourceInner(resourceUri);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve (ret as ArrayBuffer);
            }
          }
        });
      });
    }

    setHighlightUserActionData(type: HighlightUserActionType, actionData: int): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setHighlightUserActionDataInner(type, actionData);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    setSubTitle(subTitle: string): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.setSubTitleInner(subTitle);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    static getHighlightAlbumInfos(context: Context, type: HighlightAlbumInfoType,
      uris: string[]): Promise<ResultSet> {
      return new Promise<ResultSet>((resolve: (v: ResultSet) => void, reject: RejectString): void => {
        let cb = (): ResultSet | MediaLibraryAniError => {
          try {
            return HighlightAlbum.getHighlightAlbumInfosInner(context, type, uris);
          } catch (e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            resolve(ret as ResultSet);
          }
        });
      });
    }

    static deleteHighlightAlbums(context: Context, albums: Array<Album>): Promise<int> {
      return new Promise<int>((resolve: (v: int) => void, reject: RejectString) : void => {
        let cb = (): int | MediaLibraryAniError => {
          let result: int | MediaLibraryAniError;
          try {
            result = HighlightAlbum.deleteHighlightAlbumsInner(context, albums);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as int);
            }
          }
        });
      });
    }

    native nativeConstructor(album: Album): long;
    native getHighlightAlbumInfoInner(type: HighlightAlbumInfoType): string;
    native getHighlightResourceInner(resourceUri: string): ArrayBuffer;
    native setHighlightUserActionDataInner(type: HighlightUserActionType, actionData: int): void;
    native setSubTitleInner(subTitle: string): void;
    native static deleteHighlightAlbumsInner(context: Context, albums: Array<Album>): int;
    native static getHighlightAlbumInfosInner(context: Context, type: HighlightAlbumInfoType,
      uris: string[]): ResultSet;
  }

  export class AnalysisAlbum {
    private nativePhotoAlbum: long = 0;

    constructor(album: Album) {
      let nativePtr: long = this.nativeConstructor(album);
      if (nativePtr != 0) {
        this.nativePhotoAlbum = nativePtr;
      }
    }

    getOrderPosition(assets: Array<PhotoAsset>): Promise<Array<int>> {
      return new Promise<Array<int>>((resolve: (v: Array<int>) => void, reject: RejectString) => {
        let cb = (): Array<int> | MediaLibraryAniError => {
          let result: Array<int> | MediaLibraryAniError;
          try {
            result = this.getOrderPositionInner(assets);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<int>);
            }
          }
        });
      });
    }

    native nativeConstructor(album: Album): long;
    native getOrderPositionInner(assets: Array<PhotoAsset>): Array<int>;
  }

  export enum CloudEnhancementTaskStage {
    TASK_STAGE_EXCEPTION = -1,
    TASK_STAGE_PREPARING,
    TASK_STAGE_UPLOADING,
    TASK_STAGE_EXECUTING,
    TASK_STAGE_DOWNLOADING,
    TASK_STAGE_FAILED,
    TASK_STAGE_COMPLETED
  }

  export interface CloudEnhancementTaskState {
    readonly taskStage: CloudEnhancementTaskStage;
    readonly transferredFileSize?: int;
    readonly totalFileSize?: int;
    readonly expectedDuration?: int;
    readonly statusCode?: int;
  }

  export interface LocalEnhancementTaskState {
    readonly progress: int;
  }

  class CloudEnhancementTaskStateHandle implements CloudEnhancementTaskState {
    readonly taskStage: CloudEnhancementTaskStage = CloudEnhancementTaskStage.TASK_STAGE_EXCEPTION;
    readonly transferredFileSize: int | undefined = undefined;
    readonly totalFileSize: int | undefined = undefined;
    readonly expectedDuration: int | undefined = undefined;
    readonly statusCode: int | undefined = undefined;
    private nativeHandle: long = 0;

    private constructor(nativePointer: long) {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePointer;
        let undefinedValue: int = -1;
        this.transferredFileSize =
          this.getTransferredFileSize() == undefinedValue ? undefined : this.getTransferredFileSize();
        this.totalFileSize = this.getTotalFileSize() == undefinedValue ? undefined : this.getTotalFileSize();
        this.expectedDuration = this.getExpectedDuration() == undefinedValue ? undefined : this.getExpectedDuration();
        this.statusCode = this.getStatusCode() == undefinedValue ? undefined : this.getStatusCode();
      }
    }

    private native getTransferredFileSize(): int;
    private native getTotalFileSize(): int;
    private native getExpectedDuration(): int;
    private native getStatusCode(): int;
  }

  class LocalEnhancementTaskStateHandle implements LocalEnhancementTaskState {
    readonly progress: int = 0;
    private nativeHandle: long = 0;

    private constructor(nativePointer: long) {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePointer;
        this.progress = this.getProgress();
      }
    }

    private native getProgress(): int;
  }

  export class CloudEnhancement {
    private nativeHandle: long = 0;

    constructor(nativePointer: long) {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePointer;
      }
    }

    native static getCloudEnhancementInstance(context: Context): CloudEnhancement | null;

    submitCloudEnhancementTasks(photoAssets: Array<PhotoAsset>, hasCloudWatermark: boolean): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.submitCloudEnhancementTasksSync(photoAssets, hasCloudWatermark);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError (err.code as int, err.message));
          }
        });
      });
    }

    submitCloudEnhancementTasks(photoAssets: Array<PhotoAsset>, hasCloudWatermark: boolean,
      triggerMode?: int): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.submitCloudEnhancementTasksSync(photoAssets, hasCloudWatermark, triggerMode);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    prioritizeCloudEnhancementTask(photoAsset: PhotoAsset): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.prioritizeCloudEnhancementTaskSync(photoAsset);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    cancelCloudEnhancementTasks(photoAssets: Array<PhotoAsset>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.cancelCloudEnhancementTasksSync(photoAssets);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    cancelAllCloudEnhancementTasks(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.cancelAllCloudEnhancementTasksSync();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    queryCloudEnhancementTaskState(photoAsset: PhotoAsset): Promise<CloudEnhancementTaskState> {
      return new Promise<CloudEnhancementTaskState>((
        resolve: (v: CloudEnhancementTaskState) => void, reject: RejectString) => {
        let cb = (): CloudEnhancementTaskState | MediaLibraryAniError => {
          let result: CloudEnhancementTaskState | MediaLibraryAniError;
          try {
            result = this.queryCloudEnhancementTaskStateSync(photoAsset);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if(ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as CloudEnhancementTaskState);
            }
          }
        });
      });
    }

    queryLocalEnhancementTaskState(photoAsset: PhotoAsset): Promise<LocalEnhancementTaskState> {
      return new Promise<LocalEnhancementTaskState>((
        resolve: (v: LocalEnhancementTaskState) => void, reject: RejectString) => {
        let cb = (): LocalEnhancementTaskState | MediaLibraryAniError => {
          let result: LocalEnhancementTaskState | MediaLibraryAniError;
          try {
            result = this.queryLocalEnhancementTaskStateSync(photoAsset);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if(ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as LocalEnhancementTaskState);
            }
          }
        });
      });
    }

    syncCloudEnhancementTaskStatus(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.syncCloudEnhancementTaskStatusSync();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getCloudEnhancementPair(asset: PhotoAsset): Promise<PhotoAsset> {
      return new Promise<PhotoAsset>((resolve: (v: PhotoAsset) => void, reject: RejectString) => {
        let cb = (): PhotoAsset | MediaLibraryAniError => {
          let result: PhotoAsset | MediaLibraryAniError;
          try {
            result = this.getCloudEnhancementPairSync(asset);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as PhotoAsset);
            }
          }
        });
      });
    }

    private native submitCloudEnhancementTasksSync(photoAssets: Array<PhotoAsset>, hasCloudWatermark: boolean,
                                                   triggerMode?: int): void;
    private native prioritizeCloudEnhancementTaskSync(photoAsset: PhotoAsset): void;
    private native cancelCloudEnhancementTasksSync(photoAssets: Array<PhotoAsset>): void;
    private native cancelAllCloudEnhancementTasksSync(): void;
    private native queryCloudEnhancementTaskStateSync(photoAsset: PhotoAsset): CloudEnhancementTaskState;
    private native queryLocalEnhancementTaskStateSync(photoAsset: PhotoAsset): LocalEnhancementTaskState;
    private native syncCloudEnhancementTaskStatusSync(): void;
    private native getCloudEnhancementPairSync(asset: PhotoAsset): PhotoAsset;
  }

  export enum CloudEnhancementState {
    UNAVAILABLE = 0,
    AVAILABLE,
    EXECUTING,
    COMPLETED
  }

  export enum CloudMediaAssetTaskStatus  {
    DOWNLOADING = 0,
    PAUSED,
    IDLE,
  };

  export enum CloudMediaTaskPauseCause {
    NO_PAUSE = 0,
    TEMPERATURE_LIMIT,
    ROM_LIMIT,
    NETWORK_FLOW_LIMIT,
    WIFI_UNAVAILABLE,
    POWER_LIMIT,
    BACKGROUND_TASK_UNAVAILABLE,
    FREQUENT_USER_REQUESTS,
    CLOUD_ERROR,
    USER_PAUSED,
  };

  export interface CloudMediaAssetStatus {
    readonly taskStatus: CloudMediaAssetTaskStatus;
    readonly taskInfo: string;
    readonly errorCode: CloudMediaTaskPauseCause;
  };

  class CloudMediaAssetStatusHandle implements CloudMediaAssetStatus {
    readonly taskStatus: CloudMediaAssetTaskStatus = CloudMediaAssetTaskStatus.IDLE;
    readonly taskInfo: string = "";
    readonly errorCode: CloudMediaTaskPauseCause = CloudMediaTaskPauseCause.NO_PAUSE;
    private nativeHandle: long = 0;

    private constructor(nativePointer: long) {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePointer;
        this.taskStatus = this.gettaskStatus();
        this.taskInfo = this.gettaskInfo();
        this.errorCode = this.geterrorCode();
      }
    }

    private native gettaskStatus(): CloudMediaAssetTaskStatus;
    private native gettaskInfo(): string;
    private native geterrorCode(): CloudMediaTaskPauseCause;
  }

  export enum CloudMediaDownloadType{
    DOWNLOAD_FORCE = 0,
    DOWNLOAD_GENTLE,
  };

  export enum CloudMediaRetainType{
    RETAIN_FORCE = 0,
  };

  export class CloudMediaAssetManager {
    private nativeHandle: long = 0;

    constructor(nativePointer: long) {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePointer;
      }
    }
    native static getCloudMediaAssetManagerInstance(context: Context): CloudMediaAssetManager | null;

    startDownloadCloudMedia(downloadType: CloudMediaDownloadType): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.startDownloadCloudMediaInner(downloadType);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    pauseDownloadCloudMedia(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.pauseDownloadCloudMediaInner();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    cancelDownloadCloudMedia(): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.cancelDownloadCloudMediaInner();
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    retainCloudMediaAsset(retainType: CloudMediaRetainType): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.retainCloudMediaAssetInner(retainType);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    getCloudMediaAssetStatus(): Promise<CloudMediaAssetStatus> {
      return new Promise<CloudMediaAssetStatus>(
        (resolve: (v: CloudMediaAssetStatus) => void, reject: RejectString) => {
        let cb = (): CloudMediaAssetStatus | MediaLibraryAniError => {
          let result: CloudMediaAssetStatus | MediaLibraryAniError;
          try {
            result = this.getCloudMediaAssetStatusInner();
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as CloudMediaAssetStatus);
            }
          }
        });
      });
    }

    private native startDownloadCloudMediaInner(downloadType: CloudMediaDownloadType): void;
    private native pauseDownloadCloudMediaInner(): void;
    private native cancelDownloadCloudMediaInner(): void;
    private native retainCloudMediaAssetInner(retainType: CloudMediaRetainType): void;
    private native getCloudMediaAssetStatusInner(): CloudMediaAssetStatus;
}

  export enum RankingMethod {
    RANDOM_VOTE
  }

  export enum FieldType {
    NONE = 0,
    ANALYSIS_PEOPLE,
    ANALYSIS_LABEL,
    ANALYSIS_CITY,
    YEAR,
    MONTH,
    DAY,
    HOLIDAY,
    MEDIA_TYPE
  }

  export interface ContextMap {
    topicField: FieldType[];
  }

  export interface Options {
    rankingMethod?: RankingMethod;
    recommendationCount?: number;
    suggestionFields: Array<FieldType>;
  }

  export interface Entity {
    id: string;
    name: string;
    field: FieldType;
    alias: Array<string>;
  }

  export class KnowledgeContent {
  }

  export interface PhotoAssetCustomRecord {
    readonly fileId: int;
    readonly shareCount: int;
    readonly lcdJumpCount: int;
  }

  export class PhotoAssetCustomRecordHandle implements PhotoAssetCustomRecord {
    readonly fileId: int;
    readonly shareCount: int;
    readonly lcdJumpCount: int;
    private nativePhotoAssetCustomRecord: long = 0;

    constructor(nativeHandle: long) {
      if (this.nativePhotoAssetCustomRecord == 0) {
          this.nativePhotoAssetCustomRecord = nativeHandle;
          this.fileId = this.getFileId();
          this.shareCount = this.getShareCount();
          this.lcdJumpCount = this.getLcdJumpCount();
      }
    }

    native getFileId(): int;
    native getShareCount(): int;
    native getLcdJumpCount(): int;
  }

  export interface MediaLibraryAvailability {
    availabilityStatus: AvailabilityStatus;
    unavailabilityReason: string;
  }

  class MediaLibraryAvailabilityHandle implements MediaLibraryAvailability {
    constructor() {}
    availabilityStatus: AvailabilityStatus;
    unavailabilityReason: string;
  }

  export enum AvailabilityStatus {
    AVAILABLE = 'available',
    UNAVAILABLE = 'unavailable'
  }

  export class PhotoAssetCustomRecordManager {
    private nativeHandle: long = 0;

    constructor(nativePointer: long) {
      if (this.nativeHandle == 0) {
        this.nativeHandle = nativePointer;
      }
    }
    native static getCustomRecordManagerInstance(context: Context): PhotoAssetCustomRecordManager | null;

    createCustomRecords(customRecords: Array<PhotoAssetCustomRecord>): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.createCustomRecordsInner(customRecords);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    addShareCount(ids: Array<int>): Promise<Array<int>> {
      return new Promise<Array<int>>((resolve: (v: Array<int>) => void, reject: RejectString) => {
        let cb = (): Array<int> | MediaLibraryAniError => {
          let result: Array<int> | MediaLibraryAniError;
          try {
            result = this.addShareCountInner(ids);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<int>);
            }
          }
        });
      });
    }

    addLcdJumpCount(ids: Array<int>): Promise<Array<int>> {
      return new Promise<Array<int>>((resolve: (v: Array<int>) => void, reject: RejectString) => {
        let cb = (): Array<int> | MediaLibraryAniError => {
          let result: Array<int> | MediaLibraryAniError;
          try {
            result = this.addLcdJumpCountInner(ids);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<int>);
            }
          }
        });
      });
    }

    removeCustomRecords(optionCheck: FetchOptions): Promise<void> {
      return new Promise<void>((resolve: (v: undefined) => void, reject: (e: BusinessError<void>) => void): void => {
        let cb = (): MediaLibraryAniError | undefined => {
          try {
            this.removeCustomRecordsInner(optionCheck);
            return undefined;
          } catch(e) {
            return e as MediaLibraryAniError;
          }
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (isNullish(ret)) {
            resolve(undefined);
          } else {
            let err = ret as MediaLibraryAniError;
            reject(businessError(err.code as int, err.message));
          }
        });
      });
    }

    setCustomRecords(customRecords: Array<PhotoAssetCustomRecord>): Promise<Array<int>> {
      return new Promise<Array<int>>((resolve: (v: Array<int>) => void, reject: RejectString) => {
        let cb = (): Array<int> | MediaLibraryAniError => {
          let result: Array<int> | MediaLibraryAniError;
          try {
            result = this.setCustomRecordsInner(customRecords);
          } catch(e) {
            result = e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as Array<int>);
            }
          }
        });
      });
    }

    getCustomRecords(optionCheck: FetchOptions): Promise<FetchResult<PhotoAssetCustomRecord>> {
      return new Promise<FetchResult<PhotoAssetCustomRecord>>((resolve: (v: FetchResult<PhotoAssetCustomRecord>) => void,
        reject: RejectString) => {
        let cb = (): FetchResult<PhotoAssetCustomRecord> | MediaLibraryAniError => {
          let result: MediaLibraryAniError | FetchResult<PhotoAssetCustomRecord>;
          try {
            result =  this.getCustomRecordsInner(optionCheck);
          } catch(e) {
            result =  e as MediaLibraryAniError;
          }
          return result;
        };
        taskpool.execute(cb).then((ret: Any): void => {
          if (ret instanceof MediaLibraryAniError) {
            let err = ret as MediaLibraryAniError;
            reject(businessError<string>(err.code as int, err.message));
          } else {
            if (isNullish(ret)) {
              reject(businessError<string>(-1, "Operation failed"));
            } else {
              resolve(ret as FetchResult<PhotoAssetCustomRecord>);
            }
          }
        });
      });
    }

    private native createCustomRecordsInner(customRecords: Array<PhotoAssetCustomRecord>): void;
    private native addShareCountInner(ids: Array<int>): Array<int>;
    private native addLcdJumpCountInner(ids: Array<int>): Array<int>;
    private native removeCustomRecordsInner(optionCheck: FetchOptions): void;
    private native setCustomRecordsInner(customRecords: Array<PhotoAssetCustomRecord>): Array<int>;
    private native getCustomRecordsInner(optionCheck: FetchOptions): FetchResult<PhotoAssetCustomRecord>;
  }
}
