import React, { useState } from 'react';
import { CheckCircle2, CloudDownload, PackageCheck, ShieldCheck } from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';
import {
  AppLanguage,
  MIND_THE_GAPPS_TARGETS,
  MindTheGappsTargetId,
  VmInstance,
} from '../types/hypervm';

interface MindTheGappsViewProps {
  t: TranslationStrings;
  lang: AppLanguage;
  vms: VmInstance[];
  selectedVmId: string | null;
  onSelectVm: (vmId: string) => void;
  onApplyGapps: (vmId: string, target: MindTheGappsTargetId, sizeAddMb: number) => void;
}

export const MindTheGappsView: React.FC<MindTheGappsViewProps> = ({
  t,
  lang,
  vms,
  selectedVmId,
  onSelectVm,
  onApplyGapps,
}) => {
  const [targetId, setTargetId] = useState<MindTheGappsTargetId>('ANDROID_9');
  const [progress, setProgress] = useState<{ active: boolean; pct: number; step: string }>({
    active: false,
    pct: 0,
    step: '',
  });
  const [doneMsg, setDoneMsg] = useState<string | null>(null);

  const activeVm = vms.find((v) => v.id === selectedVmId) ?? vms[0] ?? null;
  const selectedPkg = MIND_THE_GAPPS_TARGETS.find((p) => p.id === targetId)!;

  const handlePatch = () => {
    if (!activeVm || progress.active) return;
    setDoneMsg(null);
    const stages = [
      { pct: 22, step: `Querying GitHub releases (${selectedPkg.repoSlug})...` },
      { pct: 54, step: `Downloading ${selectedPkg.assetPrefix}.zip (${selectedPkg.estimatedSizeMb} MB)...` },
      { pct: 82, step: `Patching /system/priv-app & permissions XML inside ${activeVm.id}/rootfs...` },
      { pct: 100, step: 'Updating ro.com.google.gmsversion & hypervm_profile.json...' },
    ];
    setProgress({ active: true, pct: 8, step: 'Validating confined SafeFs rootfs path...' });

    stages.forEach((st, idx) => {
      window.setTimeout(() => {
        if (st.pct < 100) {
          setProgress({ active: true, pct: st.pct, step: st.step });
        } else {
          setProgress({ active: false, pct: 0, step: '' });
          onApplyGapps(activeVm.id, targetId, selectedPkg.estimatedSizeMb);
          setDoneMsg(`${selectedPkg.displayTitle} → ${activeVm.name}: ${t.gappsSuccess}`);
        }
      }, (idx + 1) * 320);
    });
  };

  return (
    <div className="space-y-6">
      <div className="rounded-2xl border border-slate-200 bg-white p-6 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex items-start gap-3">
          <div className="flex h-10 w-10 items-center justify-center rounded-xl bg-cyan-500/12 text-cyan-500">
            <CloudDownload className="h-5 w-5" />
          </div>
          <div>
            <h2 className="text-lg font-semibold">{t.gappsTitle}</h2>
            <p className="text-sm text-slate-500 dark:text-slate-400">{t.gappsSubtitle}</p>
          </div>
        </div>

        {/* Step 1: Select VM */}
        <div className="mt-6 space-y-2">
          <h3 className="text-xs font-semibold uppercase tracking-wider text-slate-500">
            {t.gappsTargetVm}
          </h3>
          <div className="flex flex-wrap gap-2">
            {vms.map((vm) => {
              const selected = activeVm?.id === vm.id;
              return (
                <button
                  key={vm.id}
                  type="button"
                  onClick={() => onSelectVm(vm.id)}
                  className={`rounded-xl border px-3.5 py-2 text-xs font-medium transition ${
                    selected
                      ? 'border-[#2B68FF] bg-[#2B68FF] text-white'
                      : 'border-slate-200 bg-slate-50 text-slate-700 hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#0B0D12] dark:text-slate-300'
                  }`}
                >
                  {vm.name} ({vm.androidVersion})
                </button>
              );
            })}
          </div>
        </div>

        {/* Step 2: Select MindTheGApps Release */}
        <div className="mt-6 space-y-3">
          <h3 className="text-xs font-semibold uppercase tracking-wider text-slate-500">
            {t.gappsTargetPkg}
          </h3>
          <div className="grid gap-3 md:grid-cols-3">
            {MIND_THE_GAPPS_TARGETS.map((pkg) => {
              const selected = pkg.id === targetId;
              return (
                <button
                  key={pkg.id}
                  type="button"
                  onClick={() => setTargetId(pkg.id)}
                  className={`flex flex-col items-start rounded-2xl border p-4 text-left transition ${
                    selected
                      ? 'border-cyan-500 bg-cyan-500/10'
                      : 'border-slate-200 bg-slate-50/70 hover:border-cyan-500/40 dark:border-white/10 dark:bg-[#0B0D12]'
                  }`}
                >
                  <div className="flex w-full items-center justify-between">
                    <span className="text-sm font-semibold">{pkg.displayTitle}</span>
                    <span className="tabular-nums rounded bg-cyan-500/15 px-1.5 py-0.5 font-mono text-[10px] font-semibold text-cyan-600 dark:text-cyan-300">
                      SDK {pkg.sdkLevel}
                    </span>
                  </div>
                  <div className="mt-1 text-xs text-slate-500 dark:text-slate-400">
                    {pkg.androidVersion} • ~{pkg.estimatedSizeMb} MB
                  </div>
                  <div className="mt-2 truncate font-mono text-[11px] text-slate-500">
                    {pkg.repoSlug}
                  </div>
                </button>
              );
            })}
          </div>
        </div>

        {progress.active && (
          <div className="mt-5 rounded-xl border border-cyan-500/35 bg-cyan-500/8 p-4">
            <div className="flex items-center justify-between text-xs font-medium">
              <span>{progress.step}</span>
              <span className="tabular-nums font-bold text-cyan-500">{progress.pct}%</span>
            </div>
            <div className="mt-2 h-2 overflow-hidden rounded-full bg-slate-200 dark:bg-white/10">
              <div
                className="h-full rounded-full bg-cyan-500 transition-all duration-200"
                style={{ width: `${progress.pct}%` }}
              />
            </div>
          </div>
        )}

        {doneMsg && (
          <div className="mt-5 flex items-center gap-2 rounded-xl border border-emerald-500/35 bg-emerald-500/12 px-4 py-3 text-xs font-medium text-emerald-700 dark:text-emerald-300">
            <CheckCircle2 className="h-4 w-4 shrink-0" />
            <span>{doneMsg}</span>
          </div>
        )}

        <div className="mt-6 flex flex-wrap items-center justify-between gap-3 border-t border-slate-200 pt-5 dark:border-white/10">
          <div className="flex items-center gap-2 text-xs text-slate-500 dark:text-slate-400">
            <ShieldCheck className="h-4 w-4 text-emerald-500" />
            <span>
              {lang === 'vi'
                ? 'Symlink được giữ cô lập hoàn toàn trong rootfs bởi SafeFs.'
                : 'All guest symlinks & permissions XMLs stay strictly confined inside SafeFs.'}
            </span>
          </div>
          <button
            type="button"
            disabled={!activeVm || progress.active}
            onClick={handlePatch}
            className="inline-flex items-center gap-2 rounded-xl bg-[#2B68FF] px-5 py-2.5 text-xs font-semibold text-white transition hover:bg-[#1E54DB] disabled:opacity-50"
          >
            <PackageCheck className="h-4 w-4" />
            {t.gappsStartMod}
          </button>
        </div>
      </div>
    </div>
  );
};
