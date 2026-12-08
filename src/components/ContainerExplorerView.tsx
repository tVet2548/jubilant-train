import React, { useMemo, useState } from 'react';
import {
  ArrowUp,
  File,
  Folder,
  FolderOpen,
  Plus,
  ShieldAlert,
  Trash2,
} from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';
import { AppLanguage, ContainerEntry, VmInstance } from '../types/hypervm';

interface ContainerExplorerViewProps {
  t: TranslationStrings;
  lang: AppLanguage;
  vms: VmInstance[];
  selectedVmId: string | null;
  containerFiles: Record<string, ContainerEntry[]>;
  onSelectVm: (vmId: string) => void;
  onAddFile: (vmId: string, parentPath: string, name: string) => void;
  onDeleteEntry: (vmId: string, relPath: string) => void;
}

export const ContainerExplorerView: React.FC<ContainerExplorerViewProps> = ({
  t,
  lang,
  vms,
  selectedVmId,
  containerFiles,
  onSelectVm,
  onAddFile,
  onDeleteEntry,
}) => {
  const activeVm = vms.find((v) => v.id === selectedVmId) ?? vms[0] ?? null;
  const [currentRelPath, setCurrentRelPath] = useState('');
  const [newFileName, setNewFileName] = useState('');
  const [traversalError, setTraversalError] = useState<string | null>(null);

  const entries = useMemo(() => {
    if (!activeVm) return [];
    const list = containerFiles[activeVm.id] ?? [];
    return list
      .filter((entry) => entry.parentPath === currentRelPath)
      .sort((a, b) => Number(b.isDir) - Number(a.isDir) || a.name.localeCompare(b.name));
  }, [activeVm, containerFiles, currentRelPath]);

  const navigateUp = () => {
    if (!currentRelPath) return;
    const idx = currentRelPath.lastIndexOf('/');
    setCurrentRelPath(idx === -1 ? '' : currentRelPath.slice(0, idx));
  };

  const handleAdd = (e: React.FormEvent) => {
    e.preventDefault();
    if (!activeVm) return;
    const candidate = newFileName.trim();
    if (!candidate) return;
    if (candidate.includes('..') || candidate.startsWith('/') || candidate.includes('\0')) {
      setTraversalError(t.explorerPathBlocked);
      return;
    }
    setTraversalError(null);
    onAddFile(activeVm.id, currentRelPath, candidate);
    setNewFileName('');
  };

  return (
    <div className="space-y-4">
      <div className="rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div className="flex items-center gap-2.5">
            <FolderOpen className="h-5 w-5 text-violet-500" />
            <div>
              <h2 className="text-base font-semibold">{t.explorerTitle}</h2>
              <p className="text-xs text-slate-500 dark:text-slate-400">{t.explorerSubtitle}</p>
            </div>
          </div>

          <select
            value={activeVm?.id ?? ''}
            onChange={(e) => {
              onSelectVm(e.target.value);
              setCurrentRelPath('');
            }}
            className="rounded-xl border border-slate-200 bg-slate-50 px-3 py-1.5 text-xs font-medium dark:border-white/10 dark:bg-[#0B0D12]"
          >
            {vms.map((vm) => (
              <option key={vm.id} value={vm.id}>
                {vm.name} ({vm.id})
              </option>
            ))}
          </select>
        </div>

        <div className="mt-4 flex flex-wrap items-center justify-between gap-3 rounded-xl border border-slate-200 bg-slate-50 px-3.5 py-2.5 dark:border-white/10 dark:bg-[#0B0D12]">
          <div className="flex items-center gap-2 font-mono text-xs">
            <button
              type="button"
              disabled={!currentRelPath}
              onClick={navigateUp}
              className="inline-flex items-center gap-1 rounded-lg border border-slate-200 bg-white px-2.5 py-1 text-[11px] font-medium disabled:opacity-40 dark:border-white/10 dark:bg-[#151A28]"
            >
              <ArrowUp className="h-3.5 w-3.5" />
              {t.explorerUp}
            </button>
            <span className="text-slate-600 dark:text-slate-300">
              /vms/{activeVm?.id ?? '—'}/rootfs/{currentRelPath}
            </span>
          </div>

          <form onSubmit={handleAdd} className="flex items-center gap-2">
            <input
              type="text"
              value={newFileName}
              onChange={(e) => setNewFileName(e.target.value)}
              placeholder={lang === 'vi' ? 'tên_file.conf (thử ../)' : 'filename.conf (try ../)'}
              className="rounded-lg border border-slate-200 bg-white px-2.5 py-1 text-xs outline-none focus:border-[#2B68FF] dark:border-white/10 dark:bg-[#151A28]"
            />
            <button
              type="submit"
              className="inline-flex items-center gap-1 rounded-lg bg-[#2B68FF] px-3 py-1 text-xs font-semibold text-white hover:bg-[#1E54DB]"
            >
              <Plus className="h-3.5 w-3.5" />
              {t.explorerNewFile}
            </button>
          </form>
        </div>

        {traversalError && (
          <div className="mt-3 flex items-center gap-2 rounded-xl border border-red-500/35 bg-red-500/12 px-3.5 py-2 text-xs font-medium text-red-600 dark:text-red-300">
            <ShieldAlert className="h-4 w-4 shrink-0" />
            <span>{traversalError}</span>
          </div>
        )}

        <div className="mt-4 divide-y divide-slate-200 overflow-hidden rounded-xl border border-slate-200 dark:divide-white/8 dark:border-white/10">
          {entries.length === 0 ? (
            <div className="p-6 text-center text-xs text-slate-500">
              {lang === 'vi' ? 'Thư mục trống' : 'Directory is empty'}
            </div>
          ) : (
            entries.map((entry) => (
              <div
                key={entry.id}
                className="flex items-center justify-between px-4 py-2.5 text-xs hover:bg-slate-50 dark:hover:bg-white/[0.03]"
              >
                <button
                  type="button"
                  onClick={() => {
                    if (entry.isDir) setCurrentRelPath(entry.relPath);
                  }}
                  className="flex min-w-0 flex-1 items-center gap-2.5 text-left"
                >
                  {entry.isDir ? (
                    <Folder className="h-4 w-4 shrink-0 text-amber-500" />
                  ) : (
                    <File className="h-4 w-4 shrink-0 text-slate-400" />
                  )}
                  <span className="truncate font-mono font-medium">{entry.name}</span>
                </button>
                <div className="flex items-center gap-4 text-[11px] text-slate-500">
                  <span className="font-mono">{entry.permissions}</span>
                  <span className="tabular-nums w-20 text-right">
                    {entry.isDir ? 'DIR' : `${(entry.sizeBytes / 1024).toFixed(1)} KB`}
                  </span>
                  {activeVm && (
                    <button
                      type="button"
                      onClick={() => onDeleteEntry(activeVm.id, entry.relPath)}
                      className="rounded p-1 text-red-500 hover:bg-red-500/10"
                      title="Delete"
                    >
                      <Trash2 className="h-3.5 w-3.5" />
                    </button>
                  )}
                </div>
              </div>
            ))
          )}
        </div>
      </div>
    </div>
  );
};
