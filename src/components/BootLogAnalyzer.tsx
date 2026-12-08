import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  AlertTriangle,
  ArrowRight,
  CheckCircle2,
  ClipboardCopy,
  FileCode2,
  FileText,
  Filter,
  Search,
  ShieldCheck,
  Terminal,
  Upload,
  XCircle,
} from 'lucide-react';
import { TranslationStrings } from '../i18n/translations';
import { AppLanguage } from '../types/hypervm';
import {
  DaemonStatus,
  HighlightedLogFinding,
  LogSeverity,
  SAMPLE_KILL_ON_EXIT_LOG,
  formatBootSummaryText,
  parseBootLog,
} from '../utils/bootLogParser';

interface BootLogAnalyzerProps {
  t: TranslationStrings;
  lang: AppLanguage;
}

const ATTACHED_LOG_URL = '/assets/aistudio/boot_vm_f80a0f3c_latest_05a81774.log';

function daemonBadgeClass(status: DaemonStatus): string {
  switch (status) {
    case 'UP':
      return 'bg-emerald-500/12 text-emerald-600 dark:text-emerald-400 border-emerald-500/30';
    case 'CRASHED':
    case 'FAILED':
      return 'bg-red-500/12 text-red-600 dark:text-red-400 border-red-500/30';
    case 'MISSING':
      return 'bg-amber-500/12 text-amber-600 dark:text-amber-400 border-amber-500/30';
    default:
      return 'bg-slate-500/10 text-slate-600 dark:text-slate-400 border-slate-500/25';
  }
}

function severityBadgeClass(sev: LogSeverity): string {
  switch (sev) {
    case 'FATAL':
      return 'bg-red-500/15 text-red-600 dark:text-red-400 border-red-500/35';
    case 'ERROR':
      return 'bg-amber-500/15 text-amber-600 dark:text-amber-400 border-amber-500/35';
    case 'WARNING':
      return 'bg-yellow-500/12 text-yellow-700 dark:text-yellow-300 border-yellow-500/30';
    default:
      return 'bg-blue-500/12 text-blue-600 dark:text-blue-400 border-blue-500/25';
  }
}

export const BootLogAnalyzer: React.FC<BootLogAnalyzerProps> = ({ t, lang }) => {
  const [fileName, setFileName] = useState('boot_vm_f80a0f3c_latest_05a81774.log');
  const [rawLog, setRawLog] = useState<string>('');
  const [loadingAttached, setLoadingAttached] = useState<boolean>(true);
  const [showRawEditor, setShowRawEditor] = useState<boolean>(false);
  const [filterMode, setFilterMode] = useState<'all' | 'issues'>('all');
  const [searchQuery, setSearchQuery] = useState<string>('');
  const [selectedLine, setSelectedLine] = useState<number | null>(null);
  const [copied, setCopied] = useState<boolean>(false);

  const fileInputRef = useRef<HTMLInputElement | null>(null);
  const lineRefs = useRef<Map<number, HTMLDivElement>>(new Map());

  const loadAttachedLog = async () => {
    setLoadingAttached(true);
    try {
      const res = await fetch(ATTACHED_LOG_URL);
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const text = await res.text();
      setFileName('boot_vm_f80a0f3c_latest_05a81774.log');
      setRawLog(text);
    } catch {
      setFileName('boot_vm_f80a0f3c_latest.log');
      setRawLog(SAMPLE_KILL_ON_EXIT_LOG);
    } finally {
      setLoadingAttached(false);
    }
  };

  useEffect(() => {
    void loadAttachedLog();
  }, []);

  const summary = useMemo(() => parseBootLog(rawLog, fileName), [rawLog, fileName]);

  useEffect(() => {
    if (summary.primaryFinding) {
      setSelectedLine(summary.primaryFinding.lineNumber);
    } else {
      setSelectedLine(null);
    }
  }, [summary.primaryFinding]);

  const visibleLines = useMemo(() => {
    const q = searchQuery.trim().toLowerCase();
    return summary.lines.filter((line) => {
      if (filterMode === 'issues' && line.severity === 'INFO' && !line.finding) {
        return false;
      }
      if (q.length > 0 && !line.text.toLowerCase().includes(q)) {
        return false;
      }
      return true;
    });
  }, [summary.lines, filterMode, searchQuery]);

  const jumpToLine = (lineNum: number) => {
    setFilterMode('all');
    setSearchQuery('');
    setSelectedLine(lineNum);
    window.setTimeout(() => {
      const node = lineRefs.current.get(lineNum);
      if (node) {
        node.scrollIntoView({ behavior: 'smooth', block: 'center' });
      }
    }, 40);
  };

  const handleCopySummary = async () => {
    try {
      await navigator.clipboard.writeText(formatBootSummaryText(summary));
      setCopied(true);
      window.setTimeout(() => setCopied(false), 1800);
    } catch {
      // Ignore clipboard failure in restricted iframes
    }
  };

  const handleFileUpload = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = () => {
      const content = typeof reader.result === 'string' ? reader.result : '';
      setFileName(file.name);
      setRawLog(content);
      setShowRawEditor(false);
    };
    reader.readAsText(file);
    e.target.value = '';
  };

  const renderLineWithHighlight = (text: string, finding?: HighlightedLogFinding) => {
    if (!finding || finding.highlightEnd <= finding.highlightStart) {
      return <span>{text || ' '}</span>;
    }
    const before = text.slice(0, finding.highlightStart);
    const match = text.slice(finding.highlightStart, finding.highlightEnd);
    const after = text.slice(finding.highlightEnd);
    return (
      <span>
        {before}
        <mark className="rounded bg-red-500/25 px-1 py-0.5 font-semibold text-red-700 ring-1 ring-red-500/50 dark:bg-red-500/30 dark:text-red-200">
          {match}
        </mark>
        {after}
      </span>
    );
  };

  return (
    <div className="space-y-6">
      {/* Toolbar */}
      <div className="flex flex-col gap-3 rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex flex-wrap items-start justify-between gap-4">
          <div className="space-y-1">
            <div className="flex items-center gap-2">
              <Terminal className="h-5 w-5 text-[#2B68FF]" />
              <h2 className="text-lg font-semibold tracking-tight">{t.bootLogTitle}</h2>
            </div>
            <p className="text-sm text-slate-600 dark:text-slate-400">{t.bootLogSubtitle}</p>
          </div>

          <div className="flex flex-wrap items-center gap-2">
            <input
              ref={fileInputRef}
              type="file"
              accept=".log,.txt"
              onChange={handleFileUpload}
              className="hidden"
            />
            <button
              type="button"
              onClick={() => void loadAttachedLog()}
              className="inline-flex items-center gap-1.5 rounded-xl border border-slate-200 bg-slate-50 px-3 py-2 text-xs font-medium text-slate-700 transition hover:border-[#2B68FF]/50 hover:text-[#2B68FF] dark:border-white/10 dark:bg-[#1A1F2E] dark:text-slate-200"
            >
              <FileText className="h-3.5 w-3.5" />
              {t.bootLogLoadAttached}
            </button>
            <button
              type="button"
              onClick={() => {
                setFileName('boot_vm_f80a0f3c_latest.log');
                setRawLog(SAMPLE_KILL_ON_EXIT_LOG);
                setLoadingAttached(false);
              }}
              className="inline-flex items-center gap-1.5 rounded-xl border border-red-500/30 bg-red-500/10 px-3 py-2 text-xs font-medium text-red-600 transition hover:bg-red-500/15 dark:text-red-300"
            >
              <AlertTriangle className="h-3.5 w-3.5" />
              {t.bootLogLoadKillSample}
            </button>
            <button
              type="button"
              onClick={() => fileInputRef.current?.click()}
              className="inline-flex items-center gap-1.5 rounded-xl border border-slate-200 bg-slate-50 px-3 py-2 text-xs font-medium text-slate-700 transition hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#1A1F2E] dark:text-slate-200"
            >
              <Upload className="h-3.5 w-3.5" />
              {t.bootLogUpload}
            </button>
            <button
              type="button"
              onClick={() => setShowRawEditor((v) => !v)}
              className="inline-flex items-center gap-1.5 rounded-xl border border-slate-200 bg-slate-50 px-3 py-2 text-xs font-medium text-slate-700 transition hover:border-[#2B68FF]/50 dark:border-white/10 dark:bg-[#1A1F2E] dark:text-slate-200"
            >
              <FileCode2 className="h-3.5 w-3.5" />
              {t.bootLogPasteToggle}
            </button>
            <button
              type="button"
              onClick={() => void handleCopySummary()}
              className="inline-flex items-center gap-1.5 rounded-xl bg-[#2B68FF] px-3 py-2 text-xs font-medium text-white transition hover:bg-[#1E54DB]"
            >
              <ClipboardCopy className="h-3.5 w-3.5" />
              {copied ? t.bootLogCopied : t.bootLogCopySummary}
            </button>
          </div>
        </div>

        {showRawEditor && (
          <div className="pt-2">
            <textarea
              value={rawLog}
              onChange={(e) => setRawLog(e.target.value)}
              rows={8}
              spellCheck={false}
              placeholder="Paste boot_vm_<id>_latest.log contents here..."
              className="w-full rounded-xl border border-slate-300 bg-slate-50 p-3 font-mono text-xs text-slate-800 outline-none focus:border-[#2B68FF] dark:border-white/15 dark:bg-[#0B0D12] dark:text-slate-200"
            />
          </div>
        )}
      </div>

      {/* KPI Strip */}
      <div className="grid grid-cols-2 gap-4 lg:grid-cols-4">
        <div className="rounded-2xl border border-slate-200 bg-white p-4 dark:border-white/10 dark:bg-[#131722]">
          <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
            {lang === 'vi' ? 'Tổng số dòng' : 'Parsed Log Lines'}
          </div>
          <div className="mt-1 flex items-baseline justify-between">
            <span className="tabular-nums text-2xl font-bold">{summary.totalLines}</span>
            <span className="truncate font-mono text-[11px] text-slate-500">{summary.fileName}</span>
          </div>
        </div>
        <div className="rounded-2xl border border-red-500/25 bg-white p-4 dark:bg-[#131722]">
          <div className="text-xs font-medium text-red-600 dark:text-red-400">
            {lang === 'vi' ? 'Lỗi Nghiêm trọng (Fatal)' : 'Fatal Triggers'}
          </div>
          <div className="mt-1 flex items-baseline justify-between">
            <span className="tabular-nums text-2xl font-bold text-red-600 dark:text-red-400">
              {summary.fatalCount}
            </span>
            <span className="text-xs text-slate-500">SIGSEGV / EACCES / unshare</span>
          </div>
        </div>
        <div className="rounded-2xl border border-amber-500/25 bg-white p-4 dark:bg-[#131722]">
          <div className="text-xs font-medium text-amber-600 dark:text-amber-400">
            {lang === 'vi' ? 'Lỗi Runtime (Errors)' : 'Runtime Errors'}
          </div>
          <div className="mt-1 flex items-baseline justify-between">
            <span className="tabular-nums text-2xl font-bold text-amber-600 dark:text-amber-400">
              {summary.errorCount}
            </span>
            <span className="text-xs text-slate-500">Netd / timerslack / ART</span>
          </div>
        </div>
        <div className="rounded-2xl border border-slate-200 bg-white p-4 dark:border-white/10 dark:bg-[#131722]">
          <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
            {lang === 'vi' ? 'Cảnh báo (Warnings)' : 'Warnings'}
          </div>
          <div className="mt-1 flex items-baseline justify-between">
            <span className="tabular-nums text-2xl font-bold">{summary.warningCount}</span>
            <span className="text-xs text-slate-500">Guest HAL / props</span>
          </div>
        </div>
      </div>

      {/* Primary Highlight Callout */}
      {summary.primaryFinding && (
        <div className="rounded-2xl border border-red-500/40 bg-red-500/[0.06] p-5 dark:bg-red-500/[0.08]">
          <div className="flex flex-wrap items-start justify-between gap-3">
            <div className="space-y-1.5">
              <div className="flex flex-wrap items-center gap-2">
                <span className="inline-flex items-center gap-1 rounded-md border border-red-500/35 bg-red-500/15 px-2 py-0.5 text-[11px] font-semibold text-red-600 dark:text-red-300">
                  <XCircle className="h-3.5 w-3.5" />
                  {t.bootLogPrimaryTrigger} • Line {summary.primaryFinding.lineNumber}
                </span>
                {summary.primaryFinding.fixAppliedInCodebase && (
                  <span className="inline-flex items-center gap-1 rounded-md border border-emerald-500/35 bg-emerald-500/15 px-2 py-0.5 text-[11px] font-semibold text-emerald-700 dark:text-emerald-300">
                    <ShieldCheck className="h-3.5 w-3.5" />
                    {t.bootLogFixApplied}
                  </span>
                )}
              </div>
              <h3 className="text-base font-semibold text-slate-900 dark:text-white">
                {lang === 'vi' ? summary.primaryFinding.titleVi : summary.primaryFinding.title}
              </h3>
            </div>
            <button
              type="button"
              onClick={() => jumpToLine(summary.primaryFinding!.lineNumber)}
              className="inline-flex items-center gap-1.5 rounded-xl bg-red-600 px-3 py-1.5 text-xs font-medium text-white transition hover:bg-red-500"
            >
              {t.bootLogJumpToLine} #{summary.primaryFinding.lineNumber}
              <ArrowRight className="h-3.5 w-3.5" />
            </button>
          </div>

          <div className="mt-3 overflow-x-auto rounded-xl border border-red-500/30 bg-[#0B0D12] px-3.5 py-2.5 font-mono text-xs text-slate-200">
            <span className="mr-3 select-none text-slate-500 tabular-nums">
              {String(summary.primaryFinding.lineNumber).padStart(4, ' ')}
            </span>
            {renderLineWithHighlight(summary.primaryFinding.lineText, summary.primaryFinding)}
          </div>

          <div className="mt-3 grid gap-3 md:grid-cols-2">
            <div className="text-xs leading-relaxed text-slate-700 dark:text-slate-300">
              <span className="font-semibold text-slate-900 dark:text-white">
                {t.bootLogCauseLabel}:{' '}
              </span>
              {lang === 'vi' ? summary.primaryFinding.causeVi : summary.primaryFinding.cause}
            </div>
            <div className="text-xs leading-relaxed text-slate-700 dark:text-slate-300">
              <span className="font-semibold text-emerald-700 dark:text-emerald-400">
                {t.bootLogFixLabel}:{' '}
              </span>
              {lang === 'vi'
                ? summary.primaryFinding.remediationVi
                : summary.primaryFinding.remediation}
            </div>
          </div>
        </div>
      )}

      {/* Session Profile & Daemon Matrix */}
      <div className="grid gap-6 lg:grid-cols-12">
        <div className="rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722] lg:col-span-5">
          <h3 className="text-sm font-semibold">{t.bootLogSessionTitle}</h3>
          <dl className="mt-4 grid grid-cols-2 gap-x-4 gap-y-3 text-xs">
            <div>
              <dt className="text-slate-500 dark:text-slate-400">VM ID</dt>
              <dd className="mt-0.5 font-mono font-semibold">{summary.session.vmId || '—'}</dd>
            </div>
            <div>
              <dt className="text-slate-500 dark:text-slate-400">Host Root</dt>
              <dd className="mt-0.5 font-medium">
                {summary.session.hostRoot ? 'Enabled (su)' : 'PRoot Non-Root'}
              </dd>
            </div>
            <div>
              <dt className="text-slate-500 dark:text-slate-400">CPU / RAM</dt>
              <dd className="mt-0.5 tabular-nums font-semibold">
                {summary.session.cpuCores || 0} Cores • {summary.session.ramMb || 0} MB
              </dd>
            </div>
            <div>
              <dt className="text-slate-500 dark:text-slate-400">Display</dt>
              <dd className="mt-0.5 tabular-nums font-semibold">
                {summary.session.resolution || '—'} @ {summary.session.fps || 0} FPS
              </dd>
            </div>
            <div className="col-span-2">
              <dt className="text-slate-500 dark:text-slate-400">Selected EGL Driver</dt>
              <dd className="mt-0.5 truncate font-mono text-[11px]">
                {summary.session.eglDriver || 'auto'}
              </dd>
            </div>
            <div className="col-span-2">
              <dt className="text-slate-500 dark:text-slate-400">Rootfs Path</dt>
              <dd className="mt-0.5 truncate font-mono text-[11px] text-slate-600 dark:text-slate-300">
                {summary.session.rootfs || '—'}
              </dd>
            </div>
          </dl>
        </div>

        <div className="rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722] lg:col-span-7">
          <h3 className="text-sm font-semibold">{t.bootLogDaemonsTitle}</h3>
          <div className="mt-4 grid gap-2.5 sm:grid-cols-2">
            {summary.daemons.map((daemon) => (
              <div
                key={daemon.name}
                className="flex items-center justify-between rounded-xl border border-slate-200/80 bg-slate-50/70 px-3 py-2.5 dark:border-white/8 dark:bg-[#0E111A]"
              >
                <div className="min-w-0 pr-2">
                  <div className="font-mono text-xs font-semibold">{daemon.name}</div>
                  <div className="truncate text-[11px] text-slate-500 dark:text-slate-400">
                    {daemon.detail}
                  </div>
                </div>
                <span
                  className={`shrink-0 rounded-md border px-2 py-0.5 text-[10px] font-bold tracking-wide ${daemonBadgeClass(
                    daemon.status
                  )}`}
                >
                  {daemon.status}
                </span>
              </div>
            ))}
          </div>
        </div>
      </div>

      {/* Findings List */}
      <div className="rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex items-center justify-between">
          <h3 className="text-sm font-semibold">
            {t.bootLogFindingsTitle} ({summary.findings.length})
          </h3>
        </div>
        {summary.findings.length === 0 ? (
          <div className="mt-3 flex items-center gap-2 text-sm text-emerald-600 dark:text-emerald-400">
            <CheckCircle2 className="h-4 w-4" />
            {lang === 'vi'
              ? 'Không phát hiện lỗi khởi động nghiêm trọng nào.'
              : 'No boot blocker signatures detected in this log.'}
          </div>
        ) : (
          <div className="mt-3 space-y-3">
            {summary.findings.map((finding) => (
              <div
                key={`${finding.code}-${finding.lineNumber}`}
                className="rounded-xl border border-slate-200 bg-slate-50/70 p-3.5 dark:border-white/10 dark:bg-[#0E111A]"
              >
                <div className="flex flex-wrap items-center justify-between gap-2">
                  <div className="flex flex-wrap items-center gap-2">
                    <span
                      className={`rounded-md border px-2 py-0.5 text-[10px] font-bold ${severityBadgeClass(
                        finding.severity
                      )}`}
                    >
                      {finding.severity}
                    </span>
                    <span className="font-mono text-xs text-slate-500 tabular-nums">
                      L{finding.lineNumber}
                    </span>
                    <span className="text-xs font-semibold">
                      {lang === 'vi' ? finding.titleVi : finding.title}
                    </span>
                  </div>
                  <button
                    type="button"
                    onClick={() => jumpToLine(finding.lineNumber)}
                    className="inline-flex items-center gap-1 rounded-lg border border-slate-200 bg-white px-2.5 py-1 text-[11px] font-medium text-slate-700 hover:border-[#2B68FF] hover:text-[#2B68FF] dark:border-white/10 dark:bg-[#171C2B] dark:text-slate-200"
                  >
                    {t.bootLogJumpToLine}
                    <ArrowRight className="h-3 w-3" />
                  </button>
                </div>
                <p className="mt-2 text-xs text-slate-600 dark:text-slate-400">
                  <strong className="text-slate-800 dark:text-slate-200">{t.bootLogCauseLabel}:</strong>{' '}
                  {lang === 'vi' ? finding.causeVi : finding.cause}
                </p>
                <p className="mt-1 text-xs text-emerald-700 dark:text-emerald-400">
                  <strong>{t.bootLogFixLabel}:</strong>{' '}
                  {lang === 'vi' ? finding.remediationVi : finding.remediation}
                </p>
              </div>
            ))}
          </div>
        )}
      </div>

      {/* Interactive Line-by-Line Log Viewer */}
      <div className="rounded-2xl border border-slate-200 bg-white p-5 dark:border-white/10 dark:bg-[#131722]">
        <div className="flex flex-wrap items-center justify-between gap-3 pb-3">
          <h3 className="text-sm font-semibold">{t.bootLogViewerTitle}</h3>
          <div className="flex flex-wrap items-center gap-2">
            <div className="relative">
              <Search className="pointer-events-none absolute left-2.5 top-1/2 h-3.5 w-3.5 -translate-y-1/2 text-slate-400" />
              <input
                type="text"
                value={searchQuery}
                onChange={(e) => setSearchQuery(e.target.value)}
                placeholder={lang === 'vi' ? 'Lọc từ khóa...' : 'Filter log text...'}
                className="rounded-xl border border-slate-200 bg-slate-50 py-1.5 pl-8 pr-3 text-xs outline-none focus:border-[#2B68FF] dark:border-white/10 dark:bg-[#0B0D12]"
              />
            </div>
            <button
              type="button"
              onClick={() => setFilterMode((m) => (m === 'all' ? 'issues' : 'all'))}
              className={`inline-flex items-center gap-1.5 rounded-xl border px-3 py-1.5 text-xs font-medium ${
                filterMode === 'issues'
                  ? 'border-[#2B68FF] bg-[#2B68FF]/12 text-[#2B68FF]'
                  : 'border-slate-200 bg-slate-50 text-slate-600 dark:border-white/10 dark:bg-[#0B0D12] dark:text-slate-300'
              }`}
            >
              <Filter className="h-3.5 w-3.5" />
              {filterMode === 'issues' ? t.bootLogFilterIssues : t.bootLogFilterAll}
            </button>
          </div>
        </div>

        <div className="max-h-[460px] overflow-auto rounded-xl border border-slate-200 bg-[#0B0D12] p-2 font-mono text-xs leading-relaxed text-slate-300 dark:border-white/10">
          {loadingAttached ? (
            <div className="p-4 text-slate-400">Loading boot_vm_f80a0f3c_latest_05a81774.log...</div>
          ) : visibleLines.length === 0 ? (
            <div className="p-4 text-slate-400">No matching lines.</div>
          ) : (
            visibleLines.map((line) => {
              const isSelected = selectedLine === line.lineNumber;
              const isFatal = line.severity === 'FATAL';
              const isError = line.severity === 'ERROR';
              const rowHighlight = isSelected
                ? 'bg-red-500/20 ring-1 ring-red-500/50'
                : isFatal
                  ? 'bg-red-500/12'
                  : isError
                    ? 'bg-amber-500/10'
                    : 'hover:bg-white/[0.04]';
              return (
                <div
                  key={line.lineNumber}
                  ref={(el) => {
                    if (el) lineRefs.current.set(line.lineNumber, el);
                  }}
                  onClick={() => setSelectedLine(line.lineNumber)}
                  className={`flex cursor-pointer items-start gap-3 rounded px-2 py-0.5 ${rowHighlight}`}
                >
                  <span className="w-10 shrink-0 select-none text-right text-slate-500 tabular-nums">
                    {line.lineNumber}
                  </span>
                  <span
                    className={`min-w-0 flex-1 whitespace-pre-wrap break-all ${
                      isFatal
                        ? 'text-red-200'
                        : isError
                          ? 'text-amber-200'
                          : line.severity === 'WARNING'
                            ? 'text-yellow-200'
                            : 'text-slate-300'
                    }`}
                  >
                    {renderLineWithHighlight(line.text, line.finding)}
                  </span>
                </div>
              );
            })
          )}
        </div>
      </div>
    </div>
  );
};
