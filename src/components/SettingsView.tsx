import React from 'react';
import { Cpu, Monitor, Palette, Shield } from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';
import { VmSettings } from '../types/hypervm';

interface SettingsViewProps {
  t: TranslationStrings;
  settings: VmSettings;
  onUpdateSettings: (updater: (prev: VmSettings) => VmSettings) => void;
}

const MODEL_PRESETS = ['Xiaomi 14 Pro', 'Pixel 8 Pro', 'ROG Phone 8'];

function ToggleRow({
  title,
  desc,
  checked,
  onChange,
}: {
  title: string;
  desc?: string;
  checked: boolean;
  onChange: (val: boolean) => void;
}) {
  return (
    <div className="flex items-center justify-between gap-4 py-2">
      <div>
        <div className="text-sm font-medium">{title}</div>
        {desc && <p className="mt-0.5 text-xs text-slate-500 dark:text-slate-400">{desc}</p>}
      </div>
      <button
        type="button"
        role="switch"
        aria-checked={checked}
        onClick={() => onChange(!checked)}
        className={`relative h-6 w-11 shrink-0 rounded-full transition-colors ${
          checked ? 'bg-[#2B68FF]' : 'bg-slate-300 dark:bg-white/15'
        }`}
      >
        <span
          className={`absolute top-0.5 left-0.5 h-5 w-5 rounded-full bg-white transition-transform ${
            checked ? 'translate-x-5' : 'translate-x-0'
          }`}
        />
      </button>
    </div>
  );
}

export const SettingsView: React.FC<SettingsViewProps> = ({
  t,
  settings,
  onUpdateSettings,
}) => {
  return (
    <div className="grid gap-6 lg:grid-cols-2">
      {/* 1. Appearance & Language */}
      <div className="space-y-4 rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex items-center gap-2.5 text-[#2B68FF]">
          <Palette className="h-5 w-5" />
          <h3 className="text-base font-semibold">{t.settingsGroupUi}</h3>
        </div>

        <div className="space-y-2">
          <div className="text-sm font-medium">{t.settingsLanguage}</div>
          <div className="grid grid-cols-2 gap-2 rounded-xl bg-slate-100 p-1 dark:bg-[#0B0D12]">
            {(['vi', 'en'] as const).map((langOpt) => (
              <button
                key={langOpt}
                type="button"
                onClick={() => onUpdateSettings((s) => ({ ...s, language: langOpt }))}
                className={`rounded-lg py-2 text-xs font-semibold transition ${
                  settings.language === langOpt
                    ? 'bg-[#2B68FF] text-white'
                    : 'text-slate-600 dark:text-slate-400'
                }`}
              >
                {langOpt === 'vi' ? 'Tiếng Việt' : 'English'}
              </button>
            ))}
          </div>
        </div>

        <ToggleRow
          title={t.settingsDarkMode}
          checked={settings.darkMode}
          onChange={(val) => onUpdateSettings((s) => ({ ...s, darkMode: val }))}
        />

        <div className="space-y-2 border-t border-slate-200 pt-3 dark:border-white/10">
          <div className="flex items-center justify-between text-sm font-medium">
            <span>{t.settingsBallOpacity}</span>
            <span className="tabular-nums font-mono text-xs text-[#2B68FF]">
              {Math.round(settings.floatingBallOpacity * 100)}%
            </span>
          </div>
          <input
            type="range"
            min={0.25}
            max={1}
            step={0.05}
            value={settings.floatingBallOpacity}
            onChange={(e) =>
              onUpdateSettings((s) => ({
                ...s,
                floatingBallOpacity: Number.parseFloat(e.target.value),
              }))
            }
            className="w-full accent-[#2B68FF]"
          />
        </div>
      </div>

      {/* 2. CPU & Memory */}
      <div className="space-y-4 rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex items-center gap-2.5 text-cyan-500">
          <Cpu className="h-5 w-5" />
          <h3 className="text-base font-semibold">{t.settingsGroupHardware}</h3>
        </div>

        <div className="space-y-2">
          <div className="text-sm font-medium">{t.settingsCpuCores}</div>
          <div className="grid grid-cols-3 gap-2 rounded-xl bg-slate-100 p-1 dark:bg-[#0B0D12]">
            {([2, 4, 8] as const).map((cores) => (
              <button
                key={cores}
                type="button"
                onClick={() => onUpdateSettings((s) => ({ ...s, cpuCores: cores }))}
                className={`tabular-nums rounded-lg py-2 text-xs font-semibold ${
                  settings.cpuCores === cores
                    ? 'bg-[#2B68FF] text-white'
                    : 'text-slate-600 dark:text-slate-400'
                }`}
              >
                {cores} CPU
              </button>
            ))}
          </div>
        </div>

        <div className="space-y-2">
          <div className="text-sm font-medium">{t.settingsRamLimit}</div>
          <div className="grid grid-cols-4 gap-2 rounded-xl bg-slate-100 p-1 dark:bg-[#0B0D12]">
            {([1536, 2048, 3072, 4096] as const).map((mb) => (
              <button
                key={mb}
                type="button"
                onClick={() => onUpdateSettings((s) => ({ ...s, ramMb: mb }))}
                className={`tabular-nums rounded-lg py-2 text-xs font-semibold ${
                  settings.ramMb === mb
                    ? 'bg-[#2B68FF] text-white'
                    : 'text-slate-600 dark:text-slate-400'
                }`}
              >
                {(mb / 1024).toFixed(mb % 1024 === 0 ? 0 : 1)} GB
              </button>
            ))}
          </div>
        </div>

        <ToggleRow
          title={t.settingsAntiLag}
          desc={t.settingsAntiLagDesc}
          checked={settings.antiLagSwap}
          onChange={(val) => onUpdateSettings((s) => ({ ...s, antiLagSwap: val }))}
        />
      </div>

      {/* 3. Display & FPS */}
      <div className="space-y-4 rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex items-center gap-2.5 text-violet-500">
          <Monitor className="h-5 w-5" />
          <h3 className="text-base font-semibold">{t.settingsGroupDisplay}</h3>
        </div>

        <div className="space-y-2">
          <div className="text-sm font-medium">{t.settingsResolution}</div>
          <div className="grid grid-cols-2 gap-2 rounded-xl bg-slate-100 p-1 dark:bg-[#0B0D12]">
            {([
              { id: 'HD_PLUS', label: 'HD+ (720×1440)' },
              { id: 'QHD_PLUS', label: '2K+ (1440×2880)' },
            ] as const).map((opt) => (
              <button
                key={opt.id}
                type="button"
                onClick={() => onUpdateSettings((s) => ({ ...s, resolution: opt.id }))}
                className={`tabular-nums rounded-lg py-2 text-xs font-semibold ${
                  settings.resolution === opt.id
                    ? 'bg-[#2B68FF] text-white'
                    : 'text-slate-600 dark:text-slate-400'
                }`}
              >
                {opt.label}
              </button>
            ))}
          </div>
        </div>

        <div className="space-y-2">
          <div className="text-sm font-medium">{t.settingsFps}</div>
          <div className="grid grid-cols-2 gap-2 rounded-xl bg-slate-100 p-1 dark:bg-[#0B0D12]">
            {([30, 60] as const).map((fps) => (
              <button
                key={fps}
                type="button"
                onClick={() => onUpdateSettings((s) => ({ ...s, targetFps: fps }))}
                className={`tabular-nums rounded-lg py-2 text-xs font-semibold ${
                  settings.targetFps === fps
                    ? 'bg-[#2B68FF] text-white'
                    : 'text-slate-600 dark:text-slate-400'
                }`}
              >
                {fps} FPS
              </button>
            ))}
          </div>
        </div>
      </div>

      {/* 4. Privacy, Root & Hardware Bridges */}
      <div className="space-y-3 rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex items-center gap-2.5 text-emerald-500">
          <Shield className="h-5 w-5" />
          <h3 className="text-base font-semibold">{t.settingsGroupPrivacy}</h3>
        </div>

        <ToggleRow
          title={t.settingsGuestRoot}
          desc={t.settingsGuestRootDesc}
          checked={settings.guestRootEnabled}
          onChange={(val) => onUpdateSettings((s) => ({ ...s, guestRootEnabled: val }))}
        />

        <div className="space-y-2 border-t border-slate-200 pt-3 dark:border-white/10">
          <div className="text-sm font-medium">{t.settingsSpoofModel}</div>
          <div className="grid grid-cols-3 gap-2">
            {MODEL_PRESETS.map((preset) => (
              <button
                key={preset}
                type="button"
                onClick={() => onUpdateSettings((s) => ({ ...s, spoofModel: preset }))}
                className={`rounded-xl py-1.5 text-xs font-medium ${
                  settings.spoofModel === preset
                    ? 'bg-[#2B68FF] text-white'
                    : 'bg-slate-100 text-slate-600 dark:bg-[#0B0D12] dark:text-slate-400'
                }`}
              >
                {preset}
              </button>
            ))}
          </div>
          <input
            type="text"
            value={settings.spoofModel}
            onChange={(e) => onUpdateSettings((s) => ({ ...s, spoofModel: e.target.value }))}
            className="w-full rounded-xl border border-slate-200 bg-slate-50 px-3 py-2 text-xs outline-none focus:border-[#2B68FF] dark:border-white/10 dark:bg-[#0B0D12]"
          />
        </div>

        <div className="divide-y divide-slate-200 border-t border-slate-200 pt-2 dark:divide-white/8 dark:border-white/10">
          <ToggleRow
            title={t.settingsShareWifi}
            checked={settings.shareWifi}
            onChange={(val) => onUpdateSettings((s) => ({ ...s, shareWifi: val }))}
          />
          <ToggleRow
            title={t.settingsShareCamera}
            checked={settings.shareCamera}
            onChange={(val) => onUpdateSettings((s) => ({ ...s, shareCamera: val }))}
          />
          <ToggleRow
            title={t.settingsShareMic}
            checked={settings.shareMic}
            onChange={(val) => onUpdateSettings((s) => ({ ...s, shareMic: val }))}
          />
          <ToggleRow
            title={t.settingsShareGps}
            checked={settings.shareGps}
            onChange={(val) => onUpdateSettings((s) => ({ ...s, shareGps: val }))}
          />
          <ToggleRow
            title={t.settingsShareClipboard}
            checked={settings.shareClipboard}
            onChange={(val) => onUpdateSettings((s) => ({ ...s, shareClipboard: val }))}
          />
        </div>
      </div>
    </div>
  );
};
