import React, { useRef, useState } from 'react';
import {
  Activity,
  CheckCircle2,
  CloudDownload,
  Copy,
  Cpu,
  FolderOpen,
  HardDrive,
  Package,
  Play,
  Plus,
  ShieldCheck,
  Smartphone,
  Trash2,
  Upload,
  Wifi,
  Zap,
} from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';
import { AppLanguage, HostResources, VmInstance } from '../types/hypervm';

interface DashboardViewProps {
  t: TranslationStrings;
  lang: AppLanguage;
  hostResources: HostResources;
  vms: VmInstance[];
  onStartVm: (vm: VmInstance) => void;
  onCloneVm: (vm: VmInstance) => void;
  onDeleteVm: (vmId: string) => void;
  onImportRom: (fileName: string) => void;
  onInstallApk: (vmId: string, apkName: string) => void;
  onOpenGappsForVm: (vm: VmInstance) => void;
  onOpenExplorerForVm: (vm: VmInstance) => void;
  onOpenBootLogs: () => void;
}

function CircularArcMeter({
  percent,
  color,
}: {
  percent: number;
  color: string;
}) {
  const clamped = Math.max(4, Math.min(100, percent));
  const r = 28;
  const c = 2 * Math.PI * r;
  const arcLen = c * 0.72;
  const dashOffset = arcLen * (1 - clamped / 100);
  return (
    <div className="relative flex h-20 w-20 items-center justify-center">
      <svg className="h-20 w-20 rotate-[140deg]" viewBox="0 0 72 72">
        <circle
          cx="36"
          cy="36"
          r={r}
          fill="none"
          stroke="currentColor"
          strokeWidth="6.5"
          strokeLinecap="round"
          strokeDasharray={`${arcLen} ${c}`}
          className="text-slate-200 dark:text-white/10"
        />
        <circle
          cx="36"
          cy="36"
          r={r}
          fill="none"
          stroke={color}
          strokeWidth="6.5"
          strokeLinecap="round"
          strokeDasharray={`${arcLen} ${c}`}
          strokeDashoffset={dashOffset}
        />
      </svg>
      <span className="tabular-nums absolute text-sm font-bold">{clamped}%</span>
    </div>
  );
}

export const DashboardView: React.FC<DashboardViewProps> = ({
  t,
  lang,
  hostResources,
  vms,
  onStartVm,
  onCloneVm,
  onDeleteVm,
  onImportRom,
  onInstallApk,
  onOpenGappsForVm,
  onOpenExplorerForVm,
  onOpenBootLogs,
}) => {
  const romInputRef = useRef<HTMLInputElement | null>(null);
  const apkInputRef = useRef<HTMLInputElement | null>(null);
  const [apkTargetId, setApkTargetId] = useState<string | null>(null);
  const [confirmDeleteVm, setConfirmDeleteVm] = useState<VmInstance | null>(null);
  const [importProgress, setImportProgress] = useState<{ active: boolean; pct: number; name: string }>({
    active: false,
    pct: 0,
    name: '',
  });
  const [statusBanner, setStatusBanner] = useState<string | null>(null);

  const usedRamPct = Math.round(
    ((hostResources.totalRamGb - hostResources.freeRamGb) / hostResources.totalRamGb) * 100
  );
  const usedStoragePct = Math.round(
    ((hostResources.totalStorageGb - hostResources.freeStorageGb) / hostResources.totalStorageGb) *
      100
  );

  const handleRomChosen = (fileName: string) => {
    setImportProgress({ active: true, pct: 18, name: fileName });
    const steps = [42, 68, 91, 100];
    steps.forEach((pct, idx) => {
      window.setTimeout(() => {
        if (pct < 100) {
          setImportProgress({ active: true, pct, name: fileName });
        } else {
          setImportProgress({ active: false, pct: 0, name: '' });
          onImportRom(fileName);
          setStatusBanner(
            lang === 'vi'
              ? `Đã giải nén & tạo máy ảo mới từ ${fileName}`
              : `Extracted and provisioned new container from ${fileName}`
          );
        }
      }, (idx + 1) * 260);
    });
  };

  return (
    <div className="space-y-6">
      <input
        ref={romInputRef}
        type="file"
        accept=".gz,.xz,.7z,.img,.zip"
        className="hidden"
        onChange={(e) => {
          const f = e.target.files?.[0];
          if (f) handleRomChosen(f.name);
          e.target.value = '';
        }}
      />
      <input
        ref={apkInputRef}
        type="file"
        accept=".apk"
        className="hidden"
        onChange={(e) => {
          const f = e.target.files?.[0];
          if (f && apkTargetId) {
            onInstallApk(apkTargetId, f.name.replace(/\.apk$/i, ''));
            setStatusBanner(
              lang === 'vi' ? `Đã cài đặt ${f.name} vào máy ảo` : `Installed ${f.name} inside container`
            );
          }
          setApkTargetId(null);
          e.target.value = '';
        }}
      />

      {statusBanner && (
        <div className="flex items-center justify-between rounded-xl border border-emerald-500/35 bg-emerald-500/10 px-4 py-2.5 text-xs font-medium text-emerald-700 dark:text-emerald-300">
          <div className="flex items-center gap-2">
            <CheckCircle2 className="h-4 w-4 shrink-0" />
            <span>{statusBanner}</span>
          </div>
          <button
            type="button"
            onClick={() => setStatusBanner(null)}
            className="text-xs opacity-70 hover:opacity-100"
          >
            ×
          </button>
        </div>
      )}

      {/* Host Telemetry Row */}
      <div className="grid gap-4 md:grid-cols-3">
        <div className="flex items-center gap-4 rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
          <CircularArcMeter percent={usedRamPct} color="#2B68FF" />
          <div>
            <div className="flex items-center gap-1.5 text-xs font-medium text-slate-500 dark:text-slate-400">
              <Cpu className="h-3.5 w-3.5 text-[#2B68FF]" />
              {t.hostFreeRam}
            </div>
            <div className="tabular-nums mt-1 text-lg font-bold">
              {hostResources.freeRamGb.toFixed(1)} / {hostResources.totalRamGb.toFixed(1)} GB
            </div>
            <div className="mt-1 text-xs text-slate-500 dark:text-slate-400">
              {hostResources.socName}
            </div>
          </div>
        </div>

        <div className="flex items-center gap-4 rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
          <CircularArcMeter percent={usedStoragePct} color="#8B5CF6" />
          <div>
            <div className="flex items-center gap-1.5 text-xs font-medium text-slate-500 dark:text-slate-400">
              <HardDrive className="h-3.5 w-3.5 text-violet-500" />
              {t.hostFreeStorage}
            </div>
            <div className="tabular-nums mt-1 text-lg font-bold">
              {hostResources.freeStorageGb.toFixed(1)} / {hostResources.totalStorageGb.toFixed(0)} GB
            </div>
            <div className="mt-1 text-xs text-slate-500 dark:text-slate-400">
              dataDir/HyperVM/vms
            </div>
          </div>
        </div>

        <div className="flex flex-col justify-between rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
          <div className="flex items-center justify-between">
            <span className="text-xs font-medium text-slate-500 dark:text-slate-400">
              {hostResources.deviceName}
            </span>
            <span className="inline-flex items-center gap-1 rounded-md border border-emerald-500/30 bg-emerald-500/12 px-2 py-0.5 text-[11px] font-semibold text-emerald-600 dark:text-emerald-400">
              <Wifi className="h-3 w-3" />
              {hostResources.hasWifiConnected ? t.hostWifiReady : t.hostWifiOffline}
            </span>
          </div>
          <div className="mt-2 text-xs font-medium text-slate-700 dark:text-slate-300">
            {hostResources.gpuName} • {hostResources.hostAndroid}
          </div>
          <div className="mt-3 flex items-center justify-between gap-2">
            <span className="inline-flex items-center gap-1 text-xs font-medium text-cyan-600 dark:text-cyan-400">
              <ShieldCheck className="h-3.5 w-3.5" />
              {hostResources.hasRoot ? t.hostRootReady : t.hostCompatMode}
            </span>
            <button
              type="button"
              onClick={onOpenBootLogs}
              className="inline-flex items-center gap-1 text-xs font-semibold text-[#2B68FF] hover:underline"
            >
              <Activity className="h-3.5 w-3.5" />
              {t.actionRunDiagnostics}
            </button>
          </div>
        </div>
      </div>

      {/* Active ROM Unpack Bar */}
      {importProgress.active && (
        <div className="rounded-2xl border border-[#2B68FF]/40 bg-[#2B68FF]/[0.06] p-4">
          <div className="flex items-center justify-between text-xs font-semibold">
            <span>
              {lang === 'vi'
                ? `Đang giải nén ${importProgress.name} (SafeFs)...`
                : `Unpacking ${importProgress.name} inside confined rootfs...`}
            </span>
            <span className="tabular-nums text-[#2B68FF]">{importProgress.pct}%</span>
          </div>
          <div className="mt-2 h-2 overflow-hidden rounded-full bg-slate-200 dark:bg-white/10">
            <div
              className="h-full rounded-full bg-[#2B68FF] transition-all duration-200"
              style={{ width: `${importProgress.pct}%` }}
            />
          </div>
        </div>
      )}

      {/* Section Header */}
      <div className="flex flex-wrap items-center justify-between gap-3">
        <div>
          <h2 className="text-lg font-semibold tracking-tight">
            {t.vmSectionTitle} ({vms.length})
          </h2>
        </div>
        <div className="flex items-center gap-2">
          <button
            type="button"
            onClick={() => handleRomChosen('lineage-18.1-20260408-arm64-bvN.img.gz')}
            className="inline-flex items-center gap-1.5 rounded-xl border border-slate-200 bg-white px-3.5 py-2 text-xs font-medium text-slate-700 transition hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#131722] dark:text-slate-200"
          >
            <Plus className="h-3.5 w-3.5" />
            {lang === 'vi' ? 'Tạo nhanh LineageOS 18.1' : 'Quick Provision LOS 18.1'}
          </button>
          <button
            type="button"
            onClick={() => romInputRef.current?.click()}
            className="inline-flex items-center gap-1.5 rounded-xl bg-[#2B68FF] px-4 py-2 text-xs font-semibold text-white transition hover:bg-[#1E54DB]"
          >
            <Upload className="h-3.5 w-3.5" />
            {t.actionImportRom}
          </button>
        </div>
      </div>

      {/* VM Cards */}
      {vms.length === 0 ? (
        <div className="flex flex-col items-center justify-center rounded-2xl border border-dashed border-slate-300 bg-white py-14 text-center dark:border-white/15 dark:bg-[#131722]">
          <Smartphone className="h-10 w-10 text-[#2B68FF]" />
          <h3 className="mt-3 text-base font-semibold">{t.vmEmptyTitle}</h3>
          <p className="mt-1 max-w-md text-xs text-slate-500 dark:text-slate-400">
            {t.vmEmptyDesc}
          </p>
        </div>
      ) : (
        <div className="grid gap-4 lg:grid-cols-2">
          {vms.map((vm) => (
            <div
              key={vm.id}
              className={`rounded-2xl border bg-white p-5 transition dark:bg-[#131722] ${
                vm.isRunning
                  ? 'border-emerald-500/45'
                  : 'border-slate-200 dark:border-white/10'
              }`}
            >
              <div className="flex items-start justify-between gap-3">
                <div className="flex items-start gap-3">
                  <div className="flex h-11 w-11 shrink-0 items-center justify-center rounded-xl bg-[#2B68FF]/12 text-[#2B68FF]">
                    <Smartphone className="h-5 w-5" />
                  </div>
                  <div>
                    <h3 className="text-base font-semibold">{vm.name}</h3>
                    <div className="mt-1 flex flex-wrap items-center gap-1.5 text-[11px]">
                      <span className="rounded-md bg-blue-500/12 px-2 py-0.5 font-medium text-blue-600 dark:text-blue-400">
                        {vm.androidVersion}
                      </span>
                      <span className="tabular-nums rounded-md bg-cyan-500/12 px-2 py-0.5 font-medium text-cyan-600 dark:text-cyan-400">
                        {vm.sizeMb} MB
                      </span>
                      <span
                        className={`rounded-md px-2 py-0.5 font-medium ${
                          vm.hasGapps
                            ? 'bg-emerald-500/12 text-emerald-600 dark:text-emerald-400'
                            : 'bg-amber-500/12 text-amber-600 dark:text-amber-400'
                        }`}
                      >
                        {vm.hasGapps ? t.vmGappsInstalled : t.vmNonGapps}
                      </span>
                      {vm.hasMagisk && (
                        <span className="rounded-md bg-violet-500/12 px-2 py-0.5 font-medium text-violet-600 dark:text-violet-400">
                          {t.vmMagisk}
                        </span>
                      )}
                    </div>
                  </div>
                </div>

                <span
                  className={`inline-flex shrink-0 items-center gap-1.5 rounded-md border px-2 py-0.5 text-[11px] font-semibold ${
                    vm.isRunning
                      ? 'border-emerald-500/35 bg-emerald-500/12 text-emerald-600 dark:text-emerald-400'
                      : 'border-slate-300 bg-slate-100 text-slate-600 dark:border-white/10 dark:bg-white/5 dark:text-slate-400'
                  }`}
                >
                  <span
                    className={`h-1.5 w-1.5 rounded-full ${
                      vm.isRunning ? 'bg-emerald-500' : 'bg-slate-400'
                    }`}
                  />
                  {vm.isRunning ? t.vmRunning : t.vmStopped}
                </span>
              </div>

              <div className="mt-3 truncate font-mono text-[11px] text-slate-500 dark:text-slate-400">
                {vm.rootfsPath}
              </div>

              <div className="mt-4 flex flex-wrap items-center gap-2">
                <button
                  type="button"
                  onClick={() => onStartVm(vm)}
                  className="inline-flex flex-1 items-center justify-center gap-1.5 rounded-xl bg-[#2B68FF] px-4 py-2.5 text-xs font-semibold text-white transition hover:bg-[#1E54DB]"
                >
                  {vm.isRunning ? <Zap className="h-4 w-4" /> : <Play className="h-4 w-4" />}
                  {vm.isRunning ? t.vmOpen : t.vmStart}
                </button>
                <button
                  type="button"
                  onClick={() => onCloneVm(vm)}
                  className="inline-flex items-center gap-1.5 rounded-xl border border-slate-200 bg-slate-50 px-3.5 py-2.5 text-xs font-medium text-slate-700 transition hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#1A1F2E] dark:text-slate-200"
                >
                  <Copy className="h-3.5 w-3.5" />
                  {t.vmClone}
                </button>
                <button
                  type="button"
                  onClick={() => setConfirmDeleteVm(vm)}
                  aria-label={t.vmDelete}
                  className="inline-flex items-center justify-center rounded-xl border border-red-500/25 bg-red-500/10 p-2.5 text-red-600 transition hover:bg-red-500/20 dark:text-red-400"
                >
                  <Trash2 className="h-4 w-4" />
                </button>
              </div>

              <div className="mt-2.5 grid grid-cols-3 gap-2">
                <button
                  type="button"
                  onClick={() => {
                    setApkTargetId(vm.id);
                    apkInputRef.current?.click();
                  }}
                  className="inline-flex items-center justify-center gap-1.5 rounded-xl bg-emerald-500/10 px-2.5 py-2 text-xs font-medium text-emerald-700 transition hover:bg-emerald-500/18 dark:text-emerald-300"
                >
                  <Package className="h-3.5 w-3.5" />
                  {t.vmInstallApk}
                </button>
                <button
                  type="button"
                  onClick={() => onOpenGappsForVm(vm)}
                  className="inline-flex items-center justify-center gap-1.5 rounded-xl bg-cyan-500/10 px-2.5 py-2 text-xs font-medium text-cyan-700 transition hover:bg-cyan-500/18 dark:text-cyan-300"
                >
                  <CloudDownload className="h-3.5 w-3.5" />
                  {t.vmModGapps}
                </button>
                <button
                  type="button"
                  onClick={() => onOpenExplorerForVm(vm)}
                  className="inline-flex items-center justify-center gap-1.5 rounded-xl bg-violet-500/10 px-2.5 py-2 text-xs font-medium text-violet-700 transition hover:bg-violet-500/18 dark:text-violet-300"
                >
                  <FolderOpen className="h-3.5 w-3.5" />
                  {t.vmFiles}
                </button>
              </div>
            </div>
          ))}
        </div>
      )}

      {/* Delete Confirmation Modal */}
      {confirmDeleteVm && (
        <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/60 p-4 backdrop-blur-sm">
          <div className="w-full max-w-md rounded-2xl border border-slate-200 bg-white p-6 dark:border-white/10 dark:bg-[#131722]">
            <h3 className="text-base font-semibold">
              {t.deleteConfirmTitle} ({confirmDeleteVm.name})
            </h3>
            <p className="mt-2 text-xs leading-relaxed text-slate-600 dark:text-slate-400">
              {t.deleteConfirmDesc}{' '}
              <span className="font-mono font-semibold text-slate-800 dark:text-slate-200">
                dataDir/HyperVM/vms/{confirmDeleteVm.id}
              </span>
            </p>
            <div className="mt-5 flex justify-end gap-2">
              <button
                type="button"
                onClick={() => setConfirmDeleteVm(null)}
                className="rounded-xl border border-slate-200 px-4 py-2 text-xs font-medium dark:border-white/10"
              >
                {t.cancel}
              </button>
              <button
                type="button"
                onClick={() => {
                  onDeleteVm(confirmDeleteVm.id);
                  setConfirmDeleteVm(null);
                }}
                className="rounded-xl bg-red-600 px-4 py-2 text-xs font-semibold text-white hover:bg-red-500"
              >
                {t.vmDelete}
              </button>
            </div>
          </div>
        </div>
      )}
    </div>
  );
};
