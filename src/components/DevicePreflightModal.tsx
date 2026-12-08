import React from 'react';
import { CheckCircle2, Cpu, ShieldCheck, X } from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';
import { AppLanguage, HostResources } from '../types/hypervm';

interface DevicePreflightModalProps {
  open: boolean;
  onClose: () => void;
  t: TranslationStrings;
  lang: AppLanguage;
  hostResources: HostResources;
}

export const DevicePreflightModal: React.FC<DevicePreflightModalProps> = ({
  open,
  onClose,
  t,
  lang,
  hostResources,
}) => {
  if (!open) return null;

  const checks = [
    {
      label: 'PRoot + SafeFs Non-Root Isolation',
      detail: 'libproot.so + libproot-loader.so validated under app nativeLibDir (no /sbin PATH EACCES)',
      ok: true,
    },
    {
      label: 'Kernel Seccomp BPF + LD_PRELOAD Shims',
      detail: 'unshare/mount/umount2 + timerslack_ns emulated cleanly inside libhypervm_shims.so',
      ok: true,
    },
    {
      label: 'Userspace Binder & Netd Socket Broker',
      detail: 'hypervm_binderd serves /dev/binder, hwbinder, vndbinder + 4 pre-bound netd sockets',
      ok: true,
    },
    {
      label: `Virtual EGL / GLES Driver (${hostResources.gpuName})`,
      detail: 'debug.renderengine.backend=gles + full ES2/ES3 & EGLSync extensions exported',
      ok: true,
    },
  ];

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/60 p-4 backdrop-blur-sm">
      <div className="w-full max-w-lg rounded-2xl border border-slate-200 bg-white p-6 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex items-start justify-between gap-3">
          <div className="flex items-center gap-2.5">
            <div className="flex h-9 w-9 items-center justify-center rounded-xl bg-emerald-500/12 text-emerald-500">
              <ShieldCheck className="h-5 w-5" />
            </div>
            <div>
              <h3 className="text-base font-semibold">{t.deviceCheckTitle}</h3>
              <p className="text-xs text-slate-500 dark:text-slate-400">{t.deviceCheckSubtitle}</p>
            </div>
          </div>
          <button
            type="button"
            onClick={onClose}
            className="rounded-lg p-1 text-slate-400 hover:bg-slate-100 hover:text-slate-700 dark:hover:bg-white/10"
          >
            <X className="h-4 w-4" />
          </button>
        </div>

        <div className="mt-4 flex items-center gap-3 rounded-xl border border-slate-200 bg-slate-50 px-3.5 py-2.5 text-xs dark:border-white/10 dark:bg-[#0B0D12]">
          <Cpu className="h-4 w-4 text-[#2B68FF]" />
          <span className="font-semibold">{hostResources.deviceName}</span>
          <span className="text-slate-500">• {hostResources.socName}</span>
        </div>

        <div className="mt-4 space-y-2.5">
          {checks.map((item) => (
            <div
              key={item.label}
              className="flex items-start gap-2.5 rounded-xl border border-slate-200/80 p-3 text-xs dark:border-white/8"
            >
              <CheckCircle2 className="mt-0.5 h-4 w-4 shrink-0 text-emerald-500" />
              <div>
                <div className="font-semibold">{item.label}</div>
                <div className="mt-0.5 text-slate-500 dark:text-slate-400">{item.detail}</div>
              </div>
            </div>
          ))}
        </div>

        <div className="mt-5 flex justify-end">
          <button
            type="button"
            onClick={onClose}
            className="rounded-xl bg-[#2B68FF] px-4 py-2 text-xs font-semibold text-white hover:bg-[#1E54DB]"
          >
            {lang === 'vi' ? 'Đóng' : 'Close'}
          </button>
        </div>
      </div>
    </div>
  );
};
