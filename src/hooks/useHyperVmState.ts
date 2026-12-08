import { useEffect, useState } from 'react';
import {
  ContainerEntry,
  HostResources,
  MindTheGappsTargetId,
  VmInstance,
  VmSettings,
} from '../types/hypervm';

const STORAGE_KEY = 'hypervm_state_v1';

export const DEFAULT_SETTINGS: VmSettings = {
  language: 'en',
  darkMode: true,
  floatingBallOpacity: 0.85,
  cpuCores: 4,
  ramMb: 2048,
  antiLagSwap: true,
  resolution: 'HD_PLUS',
  targetFps: 60,
  guestRootEnabled: true,
  spoofModel: 'Xiaomi 14 Pro',
  shareWifi: true,
  shareCamera: true,
  shareMic: true,
  shareGps: true,
  shareClipboard: true,
};

export const DEFAULT_HOST_RESOURCES: HostResources = {
  deviceName: 'HTC U11+ (ocn)',
  socName: 'Snapdragon 835 (MSM8998)',
  gpuName: 'Adreno 540 (OpenGL ES 3.2)',
  hostAndroid: 'Android 9 (API 28)',
  freeRamGb: 2.4,
  totalRamGb: 6.0,
  freeStorageGb: 42.6,
  totalStorageGb: 128.0,
  hasRoot: false,
  hasStoragePermission: true,
  hasOverlayPermission: true,
  hasWifiConnected: true,
};

export const INITIAL_VMS: VmInstance[] = [
  {
    id: 'f80a0f3c',
    name: 'LineageOS 16.0 (HTC U11+)',
    profileTag: 'los16',
    androidVersion: 'Android 9 (Pie)',
    rootfsPath: '/data/user/0/com.hypervm/files/HyperVM/vms/f80a0f3c/rootfs',
    sizeMb: 2480,
    hasGapps: false,
    hasMagisk: true,
    isRunning: false,
    installedApks: ['com.android.vending.stub', 'com.topjohnwu.magisk'],
    createdAt: '2026-04-08 02:14',
  },
  {
    id: 'b4c91e02',
    name: 'LineageOS 19.1 + MindTheGApps',
    profileTag: 'los19_gapps',
    androidVersion: 'Android 12L',
    rootfsPath: '/data/user/0/com.hypervm/files/HyperVM/vms/b4c91e02/rootfs',
    sizeMb: 3120,
    hasGapps: true,
    hasMagisk: true,
    isRunning: false,
    installedApks: ['com.android.vending', 'com.google.android.gms'],
    createdAt: '2026-04-06 18:40',
  },
];

export const INITIAL_CONTAINER_FILES: Record<string, ContainerEntry[]> = {
  f80a0f3c: [
    { id: '1', name: 'system', parentPath: '', relPath: 'system', isDir: true, sizeBytes: 0, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '2', name: 'vendor', parentPath: '', relPath: 'vendor', isDir: true, sizeBytes: 0, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '3', name: 'data', parentPath: '', relPath: 'data', isDir: true, sizeBytes: 0, permissions: '0771', modifiedAt: '2026-04-08' },
    { id: '4', name: 'dev', parentPath: '', relPath: 'dev', isDir: true, sizeBytes: 0, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '5', name: 'build.prop', parentPath: 'system', relPath: 'system/build.prop', isDir: false, sizeBytes: 6420, permissions: '0644', modifiedAt: '2026-04-08' },
    { id: '6', name: 'etc', parentPath: 'system', relPath: 'system/etc', isDir: true, sizeBytes: 0, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '7', name: 'bin', parentPath: 'system', relPath: 'system/bin', isDir: true, sizeBytes: 0, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '8', name: 'lib64', parentPath: 'system', relPath: 'system/lib64', isDir: true, sizeBytes: 0, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '9', name: 'hypervm_profile.json', parentPath: 'system/etc', relPath: 'system/etc/hypervm_profile.json', isDir: false, sizeBytes: 412, permissions: '0644', modifiedAt: '2026-04-08' },
    { id: '10', name: 'hypervm_binderd', parentPath: 'system/bin', relPath: 'system/bin/hypervm_binderd', isDir: false, sizeBytes: 184320, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '11', name: 'netd', parentPath: 'system/bin', relPath: 'system/bin/netd', isDir: false, sizeBytes: 512000, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '12', name: 'libhypervm_shims.so', parentPath: 'system/lib64', relPath: 'system/lib64/libhypervm_shims.so', isDir: false, sizeBytes: 98304, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '13', name: 'egl', parentPath: 'system/lib64', relPath: 'system/lib64/egl', isDir: true, sizeBytes: 0, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '14', name: 'libEGL_adreno.so', parentPath: 'system/lib64/egl', relPath: 'system/lib64/egl/libEGL_adreno.so', isDir: false, sizeBytes: 428000, permissions: '0755', modifiedAt: '2026-04-08' },
    { id: '15', name: 'dalvik-cache', parentPath: 'data', relPath: 'data/dalvik-cache', isDir: true, sizeBytes: 0, permissions: '0771', modifiedAt: '2026-04-08' },
    { id: '16', name: 'local', parentPath: 'data', relPath: 'data/local', isDir: true, sizeBytes: 0, permissions: '0771', modifiedAt: '2026-04-08' },
  ],
};

interface PersistedState {
  settings: VmSettings;
  vms: VmInstance[];
  activeVmId: string | null;
  containerFiles: Record<string, ContainerEntry[]>;
  onboardingCompleted: boolean;
}

function loadState(): PersistedState {
  if (typeof window === 'undefined') {
    return {
      settings: DEFAULT_SETTINGS,
      vms: INITIAL_VMS,
      activeVmId: INITIAL_VMS[0].id,
      containerFiles: INITIAL_CONTAINER_FILES,
      onboardingCompleted: true,
    };
  }
  try {
    const raw = window.localStorage.getItem(STORAGE_KEY);
    if (!raw) throw new Error('empty');
    const parsed = JSON.parse(raw) as Partial<PersistedState>;
    return {
      settings: { ...DEFAULT_SETTINGS, ...(parsed.settings ?? {}) },
      vms: Array.isArray(parsed.vms) && parsed.vms.length > 0 ? parsed.vms : INITIAL_VMS,
      activeVmId: parsed.activeVmId ?? INITIAL_VMS[0].id,
      containerFiles: parsed.containerFiles ?? INITIAL_CONTAINER_FILES,
      onboardingCompleted: parsed.onboardingCompleted ?? true,
    };
  } catch {
    return {
      settings: DEFAULT_SETTINGS,
      vms: INITIAL_VMS,
      activeVmId: INITIAL_VMS[0].id,
      containerFiles: INITIAL_CONTAINER_FILES,
      onboardingCompleted: true,
    };
  }
}

export function useHyperVmState() {
  const [state, setState] = useState<PersistedState>(loadState);

  useEffect(() => {
    try {
      window.localStorage.setItem(STORAGE_KEY, JSON.stringify(state));
    } catch {
      // Ignore storage quota issues
    }
  }, [state]);

  useEffect(() => {
    const root = document.documentElement;
    if (state.settings.darkMode) {
      root.classList.add('dark');
    } else {
      root.classList.remove('dark');
    }
  }, [state.settings.darkMode]);

  const updateSettings = (updater: (prev: VmSettings) => VmSettings) => {
    setState((prev) => ({
      ...prev,
      settings: updater(prev.settings),
    }));
  };

  const startVm = (vmId: string) => {
    setState((prev) => ({
      ...prev,
      activeVmId: vmId,
      vms: prev.vms.map((vm) => ({
        ...vm,
        isRunning: vm.id === vmId ? true : vm.isRunning,
      })),
    }));
  };

  const stopVm = (vmId: string) => {
    setState((prev) => ({
      ...prev,
      vms: prev.vms.map((vm) => (vm.id === vmId ? { ...vm, isRunning: false } : vm)),
    }));
  };

  const cloneVm = (sourceVm: VmInstance) => {
    const suffix = Math.random().toString(16).slice(2, 6);
    const newId = `${sourceVm.id.slice(0, 4)}${suffix}`;
    const cloned: VmInstance = {
      ...sourceVm,
      id: newId,
      name: `${sourceVm.name} (Clone)`,
      rootfsPath: `/data/user/0/com.hypervm/files/HyperVM/vms/${newId}/rootfs`,
      isRunning: false,
      createdAt: new Date().toISOString().slice(0, 16).replace('T', ' '),
    };
    setState((prev) => ({
      ...prev,
      vms: [cloned, ...prev.vms],
      containerFiles: {
        ...prev.containerFiles,
        [newId]: prev.containerFiles[sourceVm.id] ?? INITIAL_CONTAINER_FILES.f80a0f3c,
      },
    }));
    return cloned;
  };

  const deleteVm = (vmId: string) => {
    setState((prev) => {
      const nextVms = prev.vms.filter((v) => v.id !== vmId);
      const nextFiles = { ...prev.containerFiles };
      delete nextFiles[vmId];
      return {
        ...prev,
        vms: nextVms,
        activeVmId: prev.activeVmId === vmId ? (nextVms[0]?.id ?? null) : prev.activeVmId,
        containerFiles: nextFiles,
      };
    });
  };

  const addImportedVm = (fileName: string) => {
    const lower = fileName.toLowerCase();
    const isPie = lower.includes('16') || lower.includes('pie') || lower.includes('9');
    const is11 = lower.includes('18') || lower.includes('11');
    const hasGapps = lower.includes('gapps');
    const id = Math.random().toString(16).slice(2, 10);
    const cleanName = fileName.replace(/\.(img\.gz|img\.xz|7z|img|zip)$/i, '');
    const created: VmInstance = {
      id,
      name: cleanName || `HyperVM ROM ${id}`,
      profileTag: isPie ? 'los16' : is11 ? 'los18' : 'los19',
      androidVersion: isPie ? 'Android 9 (Pie)' : is11 ? 'Android 11' : 'Android 12L',
      rootfsPath: `/data/user/0/com.hypervm/files/HyperVM/vms/${id}/rootfs`,
      sizeMb: 2640,
      hasGapps,
      hasMagisk: state.settings.guestRootEnabled,
      isRunning: false,
      installedApks: hasGapps ? ['com.android.vending'] : [],
      createdAt: new Date().toISOString().slice(0, 16).replace('T', ' '),
    };
    setState((prev) => ({
      ...prev,
      vms: [created, ...prev.vms],
      activeVmId: created.id,
      containerFiles: {
        ...prev.containerFiles,
        [id]: INITIAL_CONTAINER_FILES.f80a0f3c,
      },
    }));
    return created;
  };

  const installApk = (vmId: string, apkName: string) => {
    setState((prev) => ({
      ...prev,
      vms: prev.vms.map((vm) =>
        vm.id === vmId
          ? {
              ...vm,
              installedApks: Array.from(new Set([...vm.installedApks, apkName])),
              sizeMb: vm.sizeMb + 24,
            }
          : vm
      ),
    }));
  };

  const applyMindTheGapps = (vmId: string, target: MindTheGappsTargetId, sizeAddMb: number) => {
    setState((prev) => ({
      ...prev,
      vms: prev.vms.map((vm) =>
        vm.id === vmId
          ? {
              ...vm,
              hasGapps: true,
              profileTag: target === 'ANDROID_9' ? 'los16_gapps' : target === 'ANDROID_11' ? 'los18_gapps' : 'los19_gapps',
              sizeMb: vm.sizeMb + sizeAddMb,
              installedApks: Array.from(new Set([...vm.installedApks, 'com.android.vending', 'com.google.android.gms'])),
            }
          : vm
      ),
    }));
  };

  const addContainerFile = (vmId: string, parentPath: string, name: string, sizeBytes = 4096) => {
    const clean = name.replace(/[\\/\0]/g, '_');
    const relPath = parentPath ? `${parentPath}/${clean}` : clean;
    const entry: ContainerEntry = {
      id: `${Date.now()}-${Math.random().toString(16).slice(2, 6)}`,
      name: clean,
      parentPath,
      relPath,
      isDir: false,
      sizeBytes,
      permissions: '0644',
      modifiedAt: new Date().toISOString().slice(0, 10),
    };
    setState((prev) => {
      const existing = prev.containerFiles[vmId] ?? INITIAL_CONTAINER_FILES.f80a0f3c;
      return {
        ...prev,
        containerFiles: {
          ...prev.containerFiles,
          [vmId]: [...existing.filter((e) => e.relPath !== relPath), entry],
        },
      };
    });
  };

  const deleteContainerEntry = (vmId: string, relPath: string) => {
    setState((prev) => {
      const existing = prev.containerFiles[vmId] ?? INITIAL_CONTAINER_FILES.f80a0f3c;
      return {
        ...prev,
        containerFiles: {
          ...prev.containerFiles,
          [vmId]: existing.filter(
            (e) => e.relPath !== relPath && !e.relPath.startsWith(`${relPath}/`)
          ),
        },
      };
    });
  };

  const setActiveVmId = (vmId: string) => {
    setState((prev) => ({ ...prev, activeVmId: vmId }));
  };

  return {
    settings: state.settings,
    vms: state.vms,
    activeVmId: state.activeVmId,
    containerFiles: state.containerFiles,
    hostResources: DEFAULT_HOST_RESOURCES,
    updateSettings,
    startVm,
    stopVm,
    cloneVm,
    deleteVm,
    addImportedVm,
    installApk,
    applyMindTheGapps,
    addContainerFile,
    deleteContainerEntry,
    setActiveVmId,
  };
}
