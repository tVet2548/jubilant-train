import React, { useState } from 'react';
import {
  CloudDownload,
  Code2,
  FolderOpen,
  LayoutDashboard,
  Menu,
  MonitorPlay,
  Moon,
  Settings,
  ShieldCheck,
  Smartphone,
  Sun,
  Terminal,
  X,
} from 'lucide-react';
import { BootLogAnalyzer } from './components/BootLogAnalyzer';
import { ContainerExplorerView } from './components/ContainerExplorerView';
import { DashboardView } from './components/DashboardView';
import { DevicePreflightModal } from './components/DevicePreflightModal';
import { MindTheGappsView } from './components/MindTheGappsView';
import { RunnerView } from './components/RunnerView';
import { SettingsView } from './components/SettingsView';
import { WorkspaceView } from './components/WorkspaceView';
import { useHyperVmState } from './hooks/useHyperVmState';
import { TRANSLATIONS } from './i18n/translations';
import { AppTab } from './types/hypervm';

export function App() {
  const {
    settings,
    vms,
    activeVmId,
    containerFiles,
    hostResources,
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
  } = useHyperVmState();

  const [activeTab, setActiveTab] = useState<AppTab>('dashboard');
  const [mobileMenuOpen, setMobileMenuOpen] = useState(false);
  const [preflightOpen, setPreflightOpen] = useState(false);

  const t = TRANSLATIONS[settings.language];
  const activeVm = vms.find((v) => v.id === activeVmId) ?? vms[0] ?? null;

  const navItems: { id: AppTab; label: string; icon: React.ComponentType<{ className?: string }> }[] = [
    { id: 'dashboard', label: t.navDashboard, icon: LayoutDashboard },
    { id: 'boot-logs', label: t.navBootLogs, icon: Terminal },
    { id: 'runner', label: t.navRunner, icon: MonitorPlay },
    { id: 'gapps', label: t.navGapps, icon: CloudDownload },
    { id: 'explorer', label: t.navExplorer, icon: FolderOpen },
    { id: 'settings', label: t.navSettings, icon: Settings },
    { id: 'workspace', label: t.navWorkspace, icon: Code2 },
  ];

  const activeNavLabel = navItems.find((n) => n.id === activeTab)?.label ?? t.navDashboard;

  const navigate = (tab: AppTab) => {
    setActiveTab(tab);
    setMobileMenuOpen(false);
  };

  return (
    <div className="min-h-screen bg-slate-50 text-slate-900 dark:bg-[#0B0D12] dark:text-[#EEF1F7]">
      {/* Mobile Sidebar Drawer */}
      {mobileMenuOpen && (
        <div className="fixed inset-0 z-40 flex lg:hidden">
          <div
            className="fixed inset-0 bg-black/60 backdrop-blur-xs"
            onClick={() => setMobileMenuOpen(false)}
          />
          <aside className="relative z-10 flex w-64 flex-col border-r border-slate-200 bg-white p-4 dark:border-white/10 dark:bg-[#10131D]">
            <div className="flex items-center justify-between pb-4">
              <div className="flex items-center gap-2.5">
                <div className="flex h-8 w-8 items-center justify-center rounded-xl bg-[#2B68FF] text-white">
                  <Smartphone className="h-4 w-4" />
                </div>
                <span className="font-display text-base font-bold">{t.appName}</span>
              </div>
              <button type="button" onClick={() => setMobileMenuOpen(false)}>
                <X className="h-5 w-5 text-slate-400" />
              </button>
            </div>
            <nav className="space-y-1">
              {navItems.map((item) => {
                const Icon = item.icon;
                const active = activeTab === item.id;
                return (
                  <button
                    key={item.id}
                    type="button"
                    onClick={() => navigate(item.id)}
                    className={`flex w-full items-center gap-2.5 rounded-xl px-3 py-2.5 text-xs font-medium transition ${
                      active
                        ? 'bg-[#2B68FF] text-white'
                        : 'text-slate-600 hover:bg-slate-100 dark:text-slate-300 dark:hover:bg-white/6'
                    }`}
                  >
                    <Icon className="h-4 w-4 shrink-0" />
                    <span>{item.label}</span>
                  </button>
                );
              })}
            </nav>
          </aside>
        </div>
      )}

      <div className="flex min-h-screen">
        {/* Desktop Fixed 240px Sidebar */}
        <aside className="hidden w-60 shrink-0 flex-col border-r border-slate-200 bg-white p-4 dark:border-white/10 dark:bg-[#10131D] lg:flex">
          <div className="flex items-center gap-3 px-1 pb-6">
            <div className="flex h-9 w-9 items-center justify-center rounded-xl bg-[#2B68FF] text-white">
              <Smartphone className="h-5 w-5" />
            </div>
            <div>
              <div className="font-display text-base font-bold tracking-tight">{t.appName}</div>
              <div className="text-[11px] text-slate-500 dark:text-slate-400">
                ARM64 Container VM
              </div>
            </div>
          </div>

          <nav className="flex-1 space-y-1">
            {navItems.map((item) => {
              const Icon = item.icon;
              const active = activeTab === item.id;
              return (
                <button
                  key={item.id}
                  type="button"
                  onClick={() => navigate(item.id)}
                  className={`flex w-full items-center gap-2.5 rounded-xl px-3 py-2.5 text-xs font-medium transition ${
                    active
                      ? 'bg-[#2B68FF] text-white'
                      : 'text-slate-600 hover:bg-slate-100 dark:text-slate-300 dark:hover:bg-white/6'
                  }`}
                >
                  <Icon className="h-4 w-4 shrink-0" />
                  <span>{item.label}</span>
                </button>
              );
            })}
          </nav>

          <button
            type="button"
            onClick={() => setPreflightOpen(true)}
            className="mt-4 flex items-center gap-2 rounded-xl border border-slate-200 bg-slate-50 px-3 py-2.5 text-left text-xs font-medium text-slate-700 transition hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#151A28] dark:text-slate-200"
          >
            <ShieldCheck className="h-4 w-4 shrink-0 text-emerald-500" />
            <div className="min-w-0">
              <div className="truncate font-semibold">{t.navDeviceCheck}</div>
              <div className="truncate text-[10px] text-slate-500">HTC U11+ • Adreno 540</div>
            </div>
          </button>
        </aside>

        {/* Main Content Column */}
        <div className="flex min-w-0 flex-1 flex-col">
          {/* Crisp 56px Top Bar */}
          <header className="sticky top-0 z-20 flex h-14 items-center justify-between border-b border-slate-200 bg-white/90 px-4 backdrop-blur-md dark:border-white/10 dark:bg-[#0B0D12]/90 lg:px-6">
            <div className="flex items-center gap-3">
              <button
                type="button"
                onClick={() => setMobileMenuOpen(true)}
                className="rounded-lg p-1.5 text-slate-600 hover:bg-slate-100 dark:text-slate-300 dark:hover:bg-white/8 lg:hidden"
              >
                <Menu className="h-5 w-5" />
              </button>
              <div className="flex items-center gap-2 text-xs">
                <span className="font-semibold text-slate-500 dark:text-slate-400">HyperVM</span>
                <span className="text-slate-400">/</span>
                <span className="font-semibold text-slate-900 dark:text-white">{activeNavLabel}</span>
              </div>
            </div>

            <div className="flex items-center gap-2">
              <button
                type="button"
                onClick={() =>
                  updateSettings((s) => ({
                    ...s,
                    language: s.language === 'en' ? 'vi' : 'en',
                  }))
                }
                className="rounded-lg border border-slate-200 bg-slate-50 px-2.5 py-1.5 text-xs font-semibold text-slate-700 hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#131722] dark:text-slate-200"
              >
                {settings.language === 'en' ? 'EN / VI' : 'VI / EN'}
              </button>
              <button
                type="button"
                onClick={() => updateSettings((s) => ({ ...s, darkMode: !s.darkMode }))}
                aria-label={settings.darkMode ? t.actionThemeLight : t.actionThemeDark}
                className="rounded-lg border border-slate-200 bg-slate-50 p-1.5 text-slate-700 hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#131722] dark:text-slate-200"
              >
                {settings.darkMode ? <Sun className="h-4 w-4" /> : <Moon className="h-4 w-4" />}
              </button>
              <button
                type="button"
                onClick={() => navigate('boot-logs')}
                className="hidden items-center gap-1.5 rounded-lg bg-[#2B68FF] px-3 py-1.5 text-xs font-semibold text-white hover:bg-[#1E54DB] sm:inline-flex"
              >
                <Terminal className="h-3.5 w-3.5" />
                {t.actionRunDiagnostics}
              </button>
            </div>
          </header>

          <main className="mx-auto w-full max-w-6xl flex-1 p-4 lg:p-6">
            {activeTab === 'dashboard' && (
              <DashboardView
                t={t}
                lang={settings.language}
                hostResources={hostResources}
                vms={vms}
                onStartVm={(vm) => {
                  startVm(vm.id);
                  navigate('runner');
                }}
                onCloneVm={(vm) => {
                  cloneVm(vm);
                }}
                onDeleteVm={deleteVm}
                onImportRom={addImportedVm}
                onInstallApk={installApk}
                onOpenGappsForVm={(vm) => {
                  setActiveVmId(vm.id);
                  navigate('gapps');
                }}
                onOpenExplorerForVm={(vm) => {
                  setActiveVmId(vm.id);
                  navigate('explorer');
                }}
                onOpenBootLogs={() => navigate('boot-logs')}
              />
            )}

            {activeTab === 'boot-logs' && (
              <BootLogAnalyzer t={t} lang={settings.language} />
            )}

            {activeTab === 'runner' && (
              <RunnerView
                t={t}
                lang={settings.language}
                vm={activeVm}
                vms={vms}
                settings={settings}
                onSelectVm={setActiveVmId}
                onStartVm={startVm}
                onStopVm={stopVm}
                onInstallApk={installApk}
                onOpenBootLogs={() => navigate('boot-logs')}
              />
            )}

            {activeTab === 'gapps' && (
              <MindTheGappsView
                t={t}
                lang={settings.language}
                vms={vms}
                selectedVmId={activeVm?.id ?? null}
                onSelectVm={setActiveVmId}
                onApplyGapps={applyMindTheGapps}
              />
            )}

            {activeTab === 'explorer' && (
              <ContainerExplorerView
                t={t}
                lang={settings.language}
                vms={vms}
                selectedVmId={activeVm?.id ?? null}
                containerFiles={containerFiles}
                onSelectVm={setActiveVmId}
                onAddFile={addContainerFile}
                onDeleteEntry={deleteContainerEntry}
              />
            )}

            {activeTab === 'settings' && (
              <SettingsView
                t={t}
                settings={settings}
                onUpdateSettings={updateSettings}
              />
            )}

            {activeTab === 'workspace' && <WorkspaceView t={t} />}
          </main>
        </div>
      </div>

      <DevicePreflightModal
        open={preflightOpen}
        onClose={() => setPreflightOpen(false)}
        t={t}
        lang={settings.language}
        hostResources={hostResources}
      />
    </div>
  );
}

export default App;
