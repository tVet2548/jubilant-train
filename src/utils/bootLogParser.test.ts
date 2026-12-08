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

test('parseBootLog tracks resolved Zygote/Netd regressions and SurfaceFlinger SIGSEGV on vm_024adb60 trace', () => {
  const vm024Log = `[2026-12-08 18:08:45.673] [INFO] vm_id=vm_024adb60 rootfs=/data/user/0/com.hypervm/HyperVM/vms/vm_024adb60 host_root=0 cpu=4 ram_mb=2048 res=720x1440 fps=60
[2026-12-08 18:08:45.726] [INFO] Selected guest EGL driver: hypervm (healed 0 prop files)
[hypervm_binderd] Ready on binder/hwbinder/vndbinder userspace sockets.
[GUEST] Broker check: SM=UP HWSM=UP
[GUEST/I/Netd] Netd 1.0 starting
[GUEST/E/android] Cannot determine initial API level of the device
[GUEST/I/SurfaceFlinger] EGLSurface: 8-8-8-8, config=0x1
libc: Fatal signal 11 (SIGSEGV), code 1 (SEGV_MAPERR), fault addr 0x0 in tid 8409 (surfaceflinger), pid 8409 (surfaceflinger)
[GUEST] Daemon status (1s): SF=UP ZYGOTE=UP
[GUEST/I/Zygote] ...preloaded 6535 classes in 3032ms.`;

  const summary = parseBootLog(vm024Log, 'boot_vm_024adb60_latest.log');
  assert.equal(summary.session.vmId, 'vm_024adb60');
  assert.equal(summary.session.eglDriver, 'hypervm');
  assert.ok(summary.primaryFinding);
  assert.equal(summary.primaryFinding.code, 'SURFACEFLINGER_SIGSEGV');
  assert.ok(summary.findings.some((f) => f.code === 'FIRST_API_LEVEL_MISSING'));
  assert.ok(!summary.findings.some((f) => f.code === 'ZYGOTE_UNSHARE_EPERM'));
  assert.ok(!summary.findings.some((f) => f.code === 'SCHEDPOLICY_TIMERSLACK_EPERM'));
  assert.ok(!summary.findings.some((f) => f.code === 'NETD_CONTROL_SOCKET_MISSING'));

  const byName = new Map(summary.daemons.map((d) => [d.name, d]));
  assert.equal(byName.get('netd')?.status, 'UP');
  assert.equal(byName.get('hwservicemanager')?.status, 'UP');
  assert.equal(byName.get('zygote64')?.status, 'UP');
  assert.equal(byName.get('surfaceflinger')?.status, 'CRASHED');
});

