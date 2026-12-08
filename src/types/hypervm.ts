export type AppLanguage = 'vi' | 'en';

export type VmResolution = 'HD_PLUS' | 'QHD_PLUS';

export type AppTab =
  | 'dashboard'
  | 'boot-logs'
  | 'runner'
  | 'gapps'
  | 'explorer'
  | 'settings'
  | 'workspace';

export type MindTheGappsTargetId = 'ANDROID_9' | 'ANDROID_11' | 'ANDROID_12L';

export interface MindTheGappsTarget {
  id: MindTheGappsTargetId;
  profileKey: string;
  versionKey: string;
  androidVersion: string;
  displayTitle: string;
  sdkLevel: number;
  repoSlug: string;
  assetPrefix: string;
  gmsVersionProp: string;
  estimatedSizeMb: number;
}

export const MIND_THE_GAPPS_TARGETS: MindTheGappsTarget[] = [
  {
    id: 'ANDROID_9',
    profileKey: 'los16',
    versionKey: '9.0.0',
    androidVersion: 'Android 9 (Pie)',
    displayTitle: 'MindTheGapps 9.0 (ARM64)',
    sdkLevel: 28,
    repoSlug: 'MindTheGapps/9.0.0-arm64',
    assetPrefix: 'MindTheGapps-9.0.0-arm64',
    gmsVersionProp: '9.0',
    estimatedSizeMb: 124,
  },
  {
    id: 'ANDROID_11',
    profileKey: 'los18',
    versionKey: '11.0.0',
    androidVersion: 'Android 11',
    displayTitle: 'MindTheGapps 11.0 (ARM64)',
    sdkLevel: 30,
    repoSlug: 'MindTheGapps/11.0.0-arm64',
    assetPrefix: 'MindTheGapps-11.0.0-arm64',
    gmsVersionProp: '11.0',
    estimatedSizeMb: 162,
  },
  {
    id: 'ANDROID_12L',
    profileKey: 'los19_gapps',
    versionKey: '12.1.0',
    androidVersion: 'Android 12L',
    displayTitle: 'MindTheGapps 12.1 (ARM64)',
    sdkLevel: 32,
    repoSlug: 'MindTheGapps/12.1.0-arm64',
    assetPrefix: 'MindTheGapps-12.1.0-arm64',
    gmsVersionProp: '12.1',
    estimatedSizeMb: 186,
  },
];

export interface VmSettings {
  language: AppLanguage;
  darkMode: boolean;
  floatingBallOpacity: number;
  cpuCores: 2 | 4 | 8;
  ramMb: 1536 | 2048 | 3072 | 4096;
  antiLagSwap: boolean;
  resolution: VmResolution;
  targetFps: 30 | 60;
  guestRootEnabled: boolean;
  spoofModel: string;
  shareWifi: boolean;
  shareCamera: boolean;
  shareMic: boolean;
  shareGps: boolean;
  shareClipboard: boolean;
}

export interface VmInstance {
  id: string;
  name: string;
  profileTag: string;
  androidVersion: string;
  rootfsPath: string;
  sizeMb: number;
  hasGapps: boolean;
  hasMagisk: boolean;
  isRunning: boolean;
  installedApks: string[];
  createdAt: string;
}

export interface HostResources {
  deviceName: string;
  socName: string;
  gpuName: string;
  hostAndroid: string;
  freeRamGb: number;
  totalRamGb: number;
  freeStorageGb: number;
  totalStorageGb: number;
  hasRoot: boolean;
  hasStoragePermission: boolean;
  hasOverlayPermission: boolean;
  hasWifiConnected: boolean;
}

export interface ContainerEntry {
  id: string;
  name: string;
  parentPath: string;
  relPath: string;
  isDir: boolean;
  sizeBytes: number;
  permissions: string;
  modifiedAt: string;
}
