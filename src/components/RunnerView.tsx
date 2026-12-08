import React, { useEffect, useRef, useState } from 'react';
import {
  ArrowLeft,
  Camera,
  CheckCircle2,
  Home,
  Layers,
  Lock,
  Package,
  Power,
  Smartphone,
  Terminal,
} from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';
import { AppLanguage, VmInstance, VmSettings } from '../types/hypervm';

interface RunnerViewProps {
  t: TranslationStrings;
  lang: AppLanguage;
  vm: VmInstance | null;
  vms: VmInstance[];
  settings: VmSettings;
  onSelectVm: (vmId: string) => void;
  onStartVm: (vmId: string) => void;
  onStopVm: (vmId: string) => void;
  onInstallApk: (vmId: string, apkName: string) => void;
  onOpenBootLogs: () => void;
}

export const RunnerView: React.FC<RunnerViewProps> = ({
  t,
  lang,
  vm,
  vms,
  settings,
  onSelectVm,
  onStartVm,
  onStopVm,
  onInstallApk,
  onOpenBootLogs,
}) => {
  const [drawerOpen, setDrawerOpen] = useState(false);
  const [rotationLocked, setRotationLocked] = useState(true);
  const [guestScreen, setGuestScreen] = useState<'launcher' | 'settings' | 'magisk'>('launcher');
  const [actionToast, setActionToast] = useState<string | null>(null);
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const rippleRef = useRef<{ x: number; y: number; alpha: number } | null>(null);

  const resLabel = settings.resolution === 'QHD_PLUS' ? '1440×2880' : '720×1440';

  const notify = (msg: string) => {
    setActionToast(msg);
    window.setTimeout(() => setActionToast(null), 2200);
  };

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    let rafId = 0;
    let tick = 0;

    const renderFrame = () => {
      tick += 1;
      const w = canvas.width;
      const h = canvas.height;
      ctx.clearRect(0, 0, w, h);

      // Virtual ashmem framebuffer gradient
      const bg = ctx.createLinearGradient(0, 0, w, h);
      if (vm?.isRunning) {
        bg.addColorStop(0, '#0F172A');
        bg.addColorStop(0.55, '#13203E');
        bg.addColorStop(1, '#09111E');
      } else {
        bg.addColorStop(0, '#0B0D12');
        bg.addColorStop(1, '#111622');
      }
      ctx.fillStyle = bg;
      ctx.fillRect(0, 0, w, h);

      // Guest status bar
      ctx.fillStyle = 'rgba(255,255,255,0.06)';
      ctx.fillRect(0, 0, w, 30);
      ctx.fillStyle = '#E2E8F0';
      ctx.font = '600 11px "JetBrains Mono", monospace';
      ctx.fillText('16:37', 14, 19);
      ctx.textAlign = 'right';
      ctx.fillText(
        `${settings.shareWifi ? 'Wi-Fi ' : ''}${settings.targetFps}fps`,
        w - 14,
        19
      );
      ctx.textAlign = 'left';

      if (!vm?.isRunning) {
        ctx.fillStyle = '#94A3B8';
        ctx.font = '600 14px "Plus Jakarta Sans", sans-serif';
        ctx.textAlign = 'center';
        ctx.fillText(
          lang === 'vi' ? 'Máy ảo đang tắt' : 'Guest Container Halted',
          w / 2,
          h / 2 - 8
        );
        ctx.font = '400 11px "JetBrains Mono", monospace';
        ctx.fillStyle = '#64748B';
        ctx.fillText('Click Boot VM to start hwcomposer.virtual', w / 2, h / 2 + 14);
        ctx.textAlign = 'left';
      } else {
        // Subtle animated wallpaper wave
        ctx.strokeStyle = 'rgba(43, 104, 255, 0.25)';
        ctx.lineWidth = 2;
        ctx.beginPath();
        for (let x = 0; x <= w; x += 10) {
          const y = h * 0.42 + Math.sin(x * 0.02 + tick * 0.03) * 18;
          if (x === 0) ctx.moveTo(x, y);
          else ctx.lineTo(x, y);
        }
        ctx.stroke();

        // Guest screen content
        ctx.fillStyle = '#F8FAFC';
        ctx.font = '700 16px "Space Grotesk", sans-serif';
        ctx.fillText(
          guestScreen === 'launcher'
            ? vm.name
            : guestScreen === 'settings'
              ? `Device: ${settings.spoofModel}`
              : 'Magisk v27 (Guest su)',
          18,
          64
        );
        ctx.fillStyle = '#94A3B8';
        ctx.font = '400 11px "JetBrains Mono", monospace';
        ctx.fillText(
          `SurfaceFlinger GLES • ${resLabel} • ${settings.cpuCores}C/${(
            settings.ramMb / 1024
          ).toFixed(1)}G`,
          18,
          84
        );

        // App grid tiles inside guest display
        const apps = [
          { label: 'Play Store', color: '#22C55E', active: vm.hasGapps },
          { label: 'Magisk', color: '#8B5CF6', active: vm.hasMagisk },
          { label: 'Settings', color: '#2B68FF', active: true },
          { label: 'Files', color: '#06B6D4', active: true },
        ];
        apps.forEach((app, i) => {
          const col = i % 2;
          const row = Math.floor(i / 2);
          const bx = 24 + col * 136;
          const by = 114 + row * 92;
          ctx.fillStyle = 'rgba(255,255,255,0.06)';
          ctx.beginPath();
          ctx.roundRect(bx, by, 120, 74, 14);
          ctx.fill();

          ctx.fillStyle = app.active ? app.color : '#475569';
          ctx.beginPath();
          ctx.roundRect(bx + 12, by + 12, 28, 28, 8);
          ctx.fill();

          ctx.fillStyle = '#E2E8F0';
          ctx.font = '600 11px "Plus Jakarta Sans", sans-serif';
          ctx.fillText(app.label, bx + 12, by + 58);
        });

        // Installed APK chips
        ctx.fillStyle = '#94A3B8';
        ctx.font = '600 11px "JetBrains Mono", monospace';
        ctx.fillText(`Installed APKs (${vm.installedApks.length}):`, 24, 332);
        vm.installedApks.slice(0, 4).forEach((pkg, idx) => {
          ctx.fillStyle = '#CBD5E1';
          ctx.fillText(`• ${pkg}`, 24, 352 + idx * 18);
        });
      }

      // Draw touch injection ripple
      if (rippleRef.current && rippleRef.current.alpha > 0.02) {
        const rip = rippleRef.current;
        ctx.strokeStyle = `rgba(56, 189, 248, ${rip.alpha})`;
        ctx.lineWidth = 2.5;
        ctx.beginPath();
        ctx.arc(rip.x, rip.y, (1 - rip.alpha) * 34 + 6, 0, Math.PI * 2);
        ctx.stroke();
        rip.alpha *= 0.9;
      }

      rafId = window.requestAnimationFrame(renderFrame);
    };

    rafId = window.requestAnimationFrame(renderFrame);
    return () => window.cancelAnimationFrame(rafId);
  }, [vm, settings, guestScreen, resLabel, lang]);

  const handleCanvasTap = (e: React.MouseEvent<HTMLCanvasElement>) => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const rect = canvas.getBoundingClientRect();
    const x = ((e.clientX - rect.left) / rect.width) * canvas.width;
    const y = ((e.clientY - rect.top) / rect.height) * canvas.height;
    rippleRef.current = { x, y, alpha: 0.95 };

    if (!vm?.isRunning) return;
    if (y > 114 && y < 188) {
      setGuestScreen(x < 150 ? 'launcher' : 'magisk');
    } else if (y >= 206 && y < 280 && x < 150) {
      setGuestScreen('settings');
    }
  };

  const handleCaptureScreenshot = () => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const url = canvas.toDataURL('image/png');
    const a = document.createElement('a');
    a.href = url;
    a.download = `hypervm_${vm?.id ?? 'guest'}_frame.png`;
    a.click();
    notify(lang === 'vi' ? 'Đã tải ảnh chụp màn hình PNG' : 'Downloaded guest display PNG');
  };

  return (
    <div className="grid gap-6 lg:grid-cols-12">
      {/* Left: Interactive Android Virtual Framebuffer */}
      <div className="flex flex-col items-center rounded-2xl border border-slate-200 bg-white p-6 dark:border-white/10 dark:bg-[#131722] lg:col-span-6">
        <div className="mb-4 flex w-full items-center justify-between gap-2">
          <div>
            <h2 className="text-base font-semibold">{t.runnerTitle}</h2>
            <p className="text-xs text-slate-500 dark:text-slate-400">{t.runnerSubtitle}</p>
          </div>
          <select
            value={vm?.id ?? ''}
            onChange={(e) => onSelectVm(e.target.value)}
            className="rounded-xl border border-slate-200 bg-slate-50 px-3 py-1.5 text-xs font-medium dark:border-white/10 dark:bg-[#0B0D12]"
          >
            {vms.map((item) => (
              <option key={item.id} value={item.id}>
                {item.name}
              </option>
            ))}
          </select>
        </div>

        <div className="relative rounded-[32px] border-[3px] border-slate-300 bg-[#07090D] p-3 shadow-xl dark:border-white/15">
          <canvas
            ref={canvasRef}
            width={310}
            height={520}
            onClick={handleCanvasTap}
            className="cursor-crosshair rounded-[22px] border border-white/10"
          />

          {/* Floating Game Turbo Ball */}
          <button
            type="button"
            onClick={() => setDrawerOpen((o) => !o)}
            style={{ opacity: settings.floatingBallOpacity }}
            title={t.runnerGameTurbo}
            className="absolute bottom-14 right-6 flex h-12 w-12 items-center justify-center rounded-full bg-[#2B68FF] font-display text-sm font-bold text-white shadow-lg ring-2 ring-white/25 transition hover:scale-105"
          >
            HV
          </button>

          {/* Game Turbo Sidebar Drawer */}
          {drawerOpen && (
            <div className="absolute inset-y-4 left-4 z-10 flex w-56 flex-col gap-2 rounded-2xl border border-white/15 bg-[#121623]/95 p-3.5 text-white backdrop-blur-md">
              <div className="flex items-center justify-between border-b border-white/10 pb-2">
                <span className="text-xs font-bold">{t.runnerGameTurbo}</span>
                <button
                  type="button"
                  onClick={() => setDrawerOpen(false)}
                  className="text-sm text-slate-400 hover:text-white"
                >
                  ×
                </button>
              </div>
              <div className="grid grid-cols-3 gap-1.5">
                <button
                  type="button"
                  onClick={() => setGuestScreen('launcher')}
                  className="flex flex-col items-center gap-1 rounded-xl bg-white/8 py-2 text-[10px] hover:bg-white/15"
                >
                  <ArrowLeft className="h-3.5 w-3.5" />
                  Back
                </button>
                <button
                  type="button"
                  onClick={() => setGuestScreen('launcher')}
                  className="flex flex-col items-center gap-1 rounded-xl bg-white/8 py-2 text-[10px] hover:bg-white/15"
                >
                  <Home className="h-3.5 w-3.5" />
                  Home
                </button>
                <button
                  type="button"
                  onClick={() => setGuestScreen('settings')}
                  className="flex flex-col items-center gap-1 rounded-xl bg-white/8 py-2 text-[10px] hover:bg-white/15"
                >
                  <Layers className="h-3.5 w-3.5" />
                  Apps
                </button>
              </div>
              <button
                type="button"
                onClick={handleCaptureScreenshot}
                className="flex items-center gap-2 rounded-xl bg-white/8 px-3 py-2 text-xs hover:bg-white/14"
              >
                <Camera className="h-3.5 w-3.5 text-cyan-400" />
                {t.runnerScreenshot}
              </button>
              <button
                type="button"
                onClick={() => {
                  if (vm) {
                    onInstallApk(vm.id, `com.demo.tool_${Math.floor(Math.random() * 90 + 10)}`);
                    notify(lang === 'vi' ? 'Đã gửi APK vào queue PRoot' : 'Queued APK inside guest');
                  }
                }}
                className="flex items-center gap-2 rounded-xl bg-white/8 px-3 py-2 text-xs hover:bg-white/14"
              >
                <Package className="h-3.5 w-3.5 text-emerald-400" />
                {t.runnerSendApk}
              </button>
              <button
                type="button"
                onClick={() => {
                  setRotationLocked((r) => !r);
                  notify(rotationLocked ? 'Unlocked rotation' : 'Locked portrait');
                }}
                className="flex items-center gap-2 rounded-xl bg-white/8 px-3 py-2 text-xs hover:bg-white/14"
              >
                <Lock className="h-3.5 w-3.5 text-violet-400" />
                {t.runnerRotateLock}: {rotationLocked ? 'ON' : 'OFF'}
              </button>
              <button
                type="button"
                onClick={onOpenBootLogs}
                className="flex items-center gap-2 rounded-xl bg-white/8 px-3 py-2 text-xs hover:bg-white/14"
              >
                <Terminal className="h-3.5 w-3.5 text-amber-400" />
                {t.runnerQuickLog}
              </button>
              {vm?.isRunning && (
                <button
                  type="button"
                  onClick={() => {
                    onStopVm(vm.id);
                    setDrawerOpen(false);
                  }}
                  className="mt-auto flex items-center justify-center gap-2 rounded-xl bg-red-600 px-3 py-2 text-xs font-semibold text-white hover:bg-red-500"
                >
                  <Power className="h-3.5 w-3.5" />
                  {t.runnerPowerOff}
                </button>
              )}
            </div>
          )}
        </div>

        <p className="mt-3 text-center text-xs text-slate-500 dark:text-slate-400">
          {t.runnerTouchHint}
        </p>
      </div>

      {/* Right: Container Runtime Controls & Graphics Pipeline */}
      <div className="space-y-4 lg:col-span-6">
        {actionToast && (
          <div className="flex items-center gap-2 rounded-xl border border-emerald-500/35 bg-emerald-500/12 px-4 py-2.5 text-xs font-medium text-emerald-600 dark:text-emerald-300">
            <CheckCircle2 className="h-4 w-4" />
            {actionToast}
          </div>
        )}

        <div className="rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2.5">
              <Smartphone className="h-5 w-5 text-[#2B68FF]" />
              <div>
                <h3 className="text-sm font-semibold">{vm?.name ?? 'No VM selected'}</h3>
                <p className="text-xs text-slate-500">
                  {vm?.androidVersion} • {resLabel} @ {settings.targetFps} FPS
                </p>
              </div>
            </div>
            {vm && (
              <button
                type="button"
                onClick={() => (vm.isRunning ? onStopVm(vm.id) : onStartVm(vm.id))}
                className={`rounded-xl px-4 py-2 text-xs font-semibold text-white ${
                  vm.isRunning ? 'bg-red-600 hover:bg-red-500' : 'bg-[#2B68FF] hover:bg-[#1E54DB]'
                }`}
              >
                {vm.isRunning ? t.runnerPowerOff : t.vmStart}
              </button>
            )}
          </div>

          <dl className="mt-4 grid grid-cols-2 gap-3 text-xs">
            <div className="rounded-xl border border-slate-200/80 bg-slate-50 p-3 dark:border-white/8 dark:bg-[#0B0D12]">
              <dt className="text-slate-500">RenderEngine Backend</dt>
              <dd className="mt-1 font-mono font-semibold text-emerald-600 dark:text-emerald-400">
                debug.renderengine.backend=gles
              </dd>
            </div>
            <div className="rounded-xl border border-slate-200/80 bg-slate-50 p-3 dark:border-white/8 dark:bg-[#0B0D12]">
              <dt className="text-slate-500">HWUI Pipeline</dt>
              <dd className="mt-1 font-mono font-semibold">debug.hwui.renderer=skiagl</dd>
            </div>
            <div className="rounded-xl border border-slate-200/80 bg-slate-50 p-3 dark:border-white/8 dark:bg-[#0B0D12]">
              <dt className="text-slate-500">Binder & Socket Broker</dt>
              <dd className="mt-1 font-mono font-semibold">hypervm_binderd (4 netd fds)</dd>
            </div>
            <div className="rounded-xl border border-slate-200/80 bg-slate-50 p-3 dark:border-white/8 dark:bg-[#0B0D12]">
              <dt className="text-slate-500">Guest Preload Shims</dt>
              <dd className="mt-1 font-mono font-semibold">libhypervm_shims.so</dd>
            </div>
          </dl>
        </div>

        <div className="rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
          <h3 className="text-sm font-semibold">
            {lang === 'vi' ? 'Công cụ điều khiển nhanh' : 'Quick Virtual Actions'}
          </h3>
          <div className="mt-3 grid grid-cols-2 gap-2.5">
            <button
              type="button"
              onClick={handleCaptureScreenshot}
              className="flex items-center gap-2 rounded-xl border border-slate-200 bg-slate-50 px-3.5 py-2.5 text-xs font-medium hover:border-[#2B68FF] dark:border-white/10 dark:bg-[#0B0D12]"
            >
              <Camera className="h-4 w-4 text-cyan-500" />
              {t.runnerScreenshot}
            </button>
            <button
              type="button"
              onClick={onOpenBootLogs}
              className="flex items-center gap-2 rounded-xl border border-slate-200 bg-slate-50 px-3.5 py-2.5 text-xs font-medium hover:border-[#2B68FF] dark:border-white/10 dark:bg-[#0B0D12]"
            >
              <Terminal className="h-4 w-4 text-amber-500" />
              {t.runnerQuickLog}
            </button>
          </div>
        </div>
      </div>
    </div>
  );
};
