import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import path from 'node:path';
import {
  parseBootLog,
  formatBootSummaryText,
  SAMPLE_KILL_ON_EXIT_LOG,
} from './bootLogParser.ts';

test('parseBootLog highlights exact env: exec --kill-on-exit: Permission denied line', () => {
  const summary = parseBootLog(SAMPLE_KILL_ON_EXIT_LOG, 'boot_vm_f80a0f3c_latest.log');

  assert.ok(summary.primaryFinding, 'Expected a primary finding');
  assert.equal(summary.primaryFinding.code, 'EXEC_KILL_ON_EXIT_EACCES');
  assert.equal(summary.primaryFinding.lineNumber, 8);
  assert.equal(summary.primaryFinding.severity, 'FATAL');
  assert.equal(
    summary.primaryFinding.lineText.slice(
      summary.primaryFinding.highlightStart,
      summary.primaryFinding.highlightEnd
    ),
    'env: exec --kill-on-exit: Permission denied'
  );
  assert.match(formatBootSummaryText(summary), /Primary Trigger \[Line 8\]/);
});

test('parseBootLog extracts session, daemons, and root causes from real boot_vm_f80a0f3c_latest log', async () => {
  const logPath = path.resolve('public/assets/aistudio/boot_vm_f80a0f3c_latest_05a81774.log');
  const raw = await fs.readFile(logPath, 'utf-8');
  const summary = parseBootLog(raw, 'boot_vm_f80a0f3c_latest_05a81774.log');

  assert.equal(summary.session.vmId, 'vm_f80a0f3c');
  assert.equal(summary.session.cpuCores, 4);
  assert.equal(summary.session.ramMb, 2048);
  assert.equal(summary.session.resolution, '720x1440');
  assert.equal(summary.session.fps, 60);
  assert.equal(summary.session.eglDriver, 'hypervm');

  assert.ok(summary.findings.some((f) => f.code === 'ZYGOTE_UNSHARE_EPERM'));
  assert.ok(summary.findings.some((f) => f.code === 'SURFACEFLINGER_SIGSEGV'));
  assert.ok(summary.findings.some((f) => f.code === 'SCHEDPOLICY_TIMERSLACK_EPERM'));
  assert.ok(summary.findings.some((f) => f.code === 'NETD_CONTROL_SOCKET_MISSING'));
});
