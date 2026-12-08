import React, { useEffect, useState } from 'react';
import { Code2, FileCode, Search } from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';

interface WorkspaceViewProps {
  t: TranslationStrings;
}

interface WorkspaceFileItem {
  path: string;
  size: number;
}

export const WorkspaceView: React.FC<WorkspaceViewProps> = ({ t }) => {
  const [files, setFiles] = useState<WorkspaceFileItem[]>([]);
  const [selectedPath, setSelectedPath] = useState<string>('');
  const [fileContent, setFileContent] = useState<string>('Select a file to inspect...');
  const [filter, setFilter] = useState<string>('');

  useEffect(() => {
    fetch('/api/files')
      .then((res) => res.json())
      .then((data: { files?: WorkspaceFileItem[] }) => {
        const list = data.files ?? [];
        setFiles(list);
        const preferred =
          list.find((f) => f.path === 'app/src/main/cpp/vm_engine.cpp') ??
          list.find((f) => f.path === 'README.md') ??
          list[0];
        if (preferred) {
          void openFile(preferred.path);
        }
      })
      .catch(() => setFileContent('Failed to load workspace file tree.'));
  }, []);

  const openFile = async (filePath: string) => {
    setSelectedPath(filePath);
    try {
      const res = await fetch(`/api/file?path=${encodeURIComponent(filePath)}`);
      const data = (await res.json()) as { content?: string; error?: string };
      setFileContent(data.content ?? data.error ?? '');
    } catch {
      setFileContent('Unable to read file.');
    }
  };

  const filtered = files.filter((f) => f.path.toLowerCase().includes(filter.toLowerCase()));

  return (
    <div className="grid gap-6 lg:grid-cols-12">
      <div className="rounded-2xl border border-slate-200 bg-white p-4 dark:border-white/10 dark:bg-[#131722] lg:col-span-4">
        <div className="flex items-center justify-between gap-2">
          <div className="flex items-center gap-2">
            <Code2 className="h-4 w-4 text-[#2B68FF]" />
            <h2 className="text-sm font-semibold">{t.workspaceTitle}</h2>
          </div>
          <span className="tabular-nums rounded-md bg-[#2B68FF]/12 px-2 py-0.5 text-[11px] font-semibold text-[#2B68FF]">
            {filtered.length}
          </span>
        </div>

        <div className="relative mt-3">
          <Search className="pointer-events-none absolute left-2.5 top-1/2 h-3.5 w-3.5 -translate-y-1/2 text-slate-400" />
          <input
            type="text"
            value={filter}
            onChange={(e) => setFilter(e.target.value)}
            placeholder="Filter path..."
            className="w-full rounded-xl border border-slate-200 bg-slate-50 py-1.5 pl-8 pr-3 text-xs outline-none focus:border-[#2B68FF] dark:border-white/10 dark:bg-[#0B0D12]"
          />
        </div>

        <div className="mt-3 max-h-[520px] space-y-1 overflow-auto pr-1">
          {filtered.map((item) => {
            const active = item.path === selectedPath;
            return (
              <button
                key={item.path}
                type="button"
                onClick={() => void openFile(item.path)}
                className={`flex w-full items-center justify-between rounded-lg px-2.5 py-1.5 text-left font-mono text-[11px] transition ${
                  active
                    ? 'bg-[#2B68FF]/15 text-[#2B68FF] font-semibold'
                    : 'text-slate-600 hover:bg-slate-100 dark:text-slate-300 dark:hover:bg-white/5'
                }`}
              >
                <span className="truncate">{item.path}</span>
                <span className="tabular-nums ml-2 shrink-0 text-[10px] opacity-60">
                  {(item.size / 1024).toFixed(1)}K
                </span>
              </button>
            );
          })}
        </div>
      </div>

      <div className="rounded-2xl border border-slate-200 bg-white p-4 dark:border-white/10 dark:bg-[#131722] lg:col-span-8">
        <div className="mb-3 flex items-center gap-2 border-b border-slate-200 pb-2.5 dark:border-white/10">
          <FileCode className="h-4 w-4 text-cyan-500" />
          <span className="truncate font-mono text-xs font-semibold">
            {selectedPath || t.workspaceSubtitle}
          </span>
        </div>
        <pre className="max-h-[560px] overflow-auto rounded-xl border border-slate-200 bg-[#0B0D12] p-4 font-mono text-xs leading-relaxed text-slate-200 dark:border-white/10">
          {fileContent}
        </pre>
      </div>
    </div>
  );
};
