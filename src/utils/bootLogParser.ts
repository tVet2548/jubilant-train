export type LogSeverity = 'FATAL' | 'ERROR' | 'WARNING' | 'INFO';

export type DaemonStatus = 'UP' | 'CRASHED' | 'FAILED' | 'MISSING' | 'UNKNOWN';

export interface BootSessionInfo {
  vmId: string;
  rootfs: string;
  hostRoot: boolean;
  cpuCores: number;
  ramMb: number;
  resolution: string;
  fps: number;
  eglDriver: string;
  startedAt: string;
}

export interface HighlightedLogFinding {
  lineNumber: number;
  lineText: string;
  highlightToken: string;
  highlightStart: number;
  highlightEnd: number;
  severity: LogSeverity;
  code: string;
  title: string;
  titleVi: string;
  cause: string;
  causeVi: string;
  remediation: string;
  remediationVi: string;
  isPrimaryTrigger: boolean;
  fixAppliedInCodebase: boolean;
}

export interface DaemonHealthEntry {
  name: string;
  status: DaemonStatus;
  detail: string;
}

export interface BootLogLineInfo {
  lineNumber: number;
  text: string;
  severity: LogSeverity;
  finding?: HighlightedLogFinding;
}

export interface BootLogSummary {
  fileName: string;
  totalLines: number;
  session: BootSessionInfo;
  daemons: DaemonHealthEntry[];
  findings: HighlightedLogFinding[];
  primaryFinding: HighlightedLogFinding | null;
  lines: BootLogLineInfo[];
  fatalCount: number;
  errorCount: number;
  warningCount: number;
}

const SESSION_REGEX =
  /vm_id=(\S+)\s+rootfs=(\S+)\s+host_root=(\d+)\s+cpu=(\d+)\s+ram_mb=(\d+)\s+res=(\S+)\s+fps=(\d+)/;
const EGL_REGEX = /Selected guest EGL driver:\s*(\S+)/;
const STARTED_AT_REGEX = /=== HyperVM Boot Log \((\d+)\s+([^)]+)\)\s*===/;

function computeTokenSpan(lineText: string, token: string): { start: number; end: number } {
  if (!token) return { start: 0, end: lineText.length };
  const idx = lineText.indexOf(token);
  if (idx === -1) return { start: 0, end: lineText.length };
  return { start: idx, end: idx + token.length };
}

export function parseBootLog(
  rawLog: string,
  fileName = 'boot_vm_latest.log'
): BootLogSummary {
  const rawLines = rawLog.length === 0 ? [] : rawLog.replace(/\r\n/g, '\n').split('\n');
  if (rawLines.length > 0 && rawLines[rawLines.length - 1] === '') {
    rawLines.pop();
  }

  const session: BootSessionInfo = {
    vmId: '',
    rootfs: '',
    hostRoot: false,
    cpuCores: 0,
    ramMb: 0,
    resolution: '',
    fps: 0,
    eglDriver: '',
    startedAt: '',
  };

  const daemonMap = new Map<string, DaemonHealthEntry>([
    ['hypervm_binderd', { name: 'hypervm_binderd', status: 'UNKNOWN', detail: 'Not started' }],
    ['servicemanager', { name: 'servicemanager', status: 'UNKNOWN', detail: 'Not checked' }],
    ['hwservicemanager', { name: 'hwservicemanager', status: 'UNKNOWN', detail: 'Not checked' }],
    ['netd', { name: 'netd', status: 'UNKNOWN', detail: 'Disabled or not launched' }],
    ['surfaceflinger', { name: 'surfaceflinger', status: 'UNKNOWN', detail: 'Not started' }],
    ['zygote64', { name: 'zygote64', status: 'UNKNOWN', detail: 'Not started' }],
  ]);

  const findings: HighlightedLogFinding[] = [];
  const parsedLines: BootLogLineInfo[] = [];
  let fatalCount = 0;
  let errorCount = 0;
  let warningCount = 0;

  rawLines.forEach((rawLine, index) => {
    const lineNumber = index + 1;
    const trimmed = rawLine.trim();

    if (trimmed.length > 0) {
      const startedMatch = STARTED_AT_REGEX.exec(trimmed);
      if (startedMatch) {
        session.startedAt = startedMatch[2].trim();
      }

      const sessionMatch = SESSION_REGEX.exec(trimmed);
      if (sessionMatch) {
        session.vmId = sessionMatch[1];
        session.rootfs = sessionMatch[2];
        session.hostRoot = sessionMatch[3] === '1';
        session.cpuCores = Number.parseInt(sessionMatch[4], 10) || 0;
        session.ramMb = Number.parseInt(sessionMatch[5], 10) || 0;
        session.resolution = sessionMatch[6];
        session.fps = Number.parseInt(sessionMatch[7], 10) || 0;
      }

      const eglMatch = EGL_REGEX.exec(trimmed);
      if (eglMatch) {
        session.eglDriver = eglMatch[1];
      }

      if (trimmed.includes('[hypervm_binderd] Ready')) {
        daemonMap.set('hypervm_binderd', {
          name: 'hypervm_binderd',
          status: 'UP',
          detail: 'Binder sockets online',
        });
      }

      if (trimmed.includes('Broker check:')) {
        const smUp = trimmed.includes('SM=UP');
        const hwUp = trimmed.includes('HWSM=UP');
        daemonMap.set('servicemanager', {
          name: 'servicemanager',
          status: smUp ? 'UP' : 'FAILED',
          detail: smUp ? 'SM=UP' : 'SM=DOWN',
        });
        daemonMap.set('hwservicemanager', {
          name: 'hwservicemanager',
          status: hwUp ? 'UP' : 'FAILED',
          detail: hwUp ? 'HWSM=UP' : 'HWSM=DOWN',
        });
      }

      if (trimmed.includes('[GUEST/I/Netd] Netd 1.0 starting')) {
        daemonMap.set('netd', {
          name: 'netd',
          status: 'UP',
          detail: 'Running',
        });
      }

      if (trimmed.includes('Daemon status (1s):') || trimmed.includes('Daemon status (3s):')) {
        const tag = trimmed.includes('(3s)') ? '3s' : '1s';
        const sfUp = trimmed.includes('SF=UP');
        const zyUp = trimmed.includes('ZYGOTE=UP');
        if (daemonMap.get('surfaceflinger')?.status !== 'CRASHED') {
          daemonMap.set('surfaceflinger', {
            name: 'surfaceflinger',
            status: sfUp ? 'UP' : 'CRASHED',
            detail: sfUp ? `SF=UP (${tag})` : `SF=DOWN (${tag})`,
          });
        }
        if (daemonMap.get('zygote64')?.status !== 'CRASHED') {
          daemonMap.set('zygote64', {
            name: 'zygote64',
            status: zyUp ? 'UP' : 'CRASHED',
            detail: zyUp ? `ZYGOTE=UP (${tag})` : `ZYGOTE=DOWN (${tag})`,
          });
        }
      }
    }

    let lineSeverity: LogSeverity = 'INFO';
    let finding: HighlightedLogFinding | undefined;

    if (
      trimmed.includes('env: exec --kill-on-exit: Permission denied') ||
      (trimmed.includes('exec') &&
        trimmed.includes('--kill-on-exit') &&
        trimmed.includes('Permission denied'))
    ) {
      fatalCount += 1;
      lineSeverity = 'FATAL';
      daemonMap.set('hypervm_binderd', {
        name: 'hypervm_binderd',
        status: 'FAILED',
        detail: 'Blocked at proot exec',
      });
      const token = trimmed.includes('env: exec --kill-on-exit: Permission denied')
        ? 'env: exec --kill-on-exit: Permission denied'
        : '--kill-on-exit';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'FATAL',
        code: 'EXEC_KILL_ON_EXIT_EACCES',
        title: 'PRoot launch command blocked (env: exec --kill-on-exit: Permission denied)',
        titleVi: 'Lệnh khởi chạy PRoot bị chặn (env: exec --kill-on-exit: Permission denied)',
        cause:
          'Toybox `env` called `execvp` and failed with EACCES when executing `--kill-on-exit` (caused by unquoted/empty `$PROOT` or wrapper slot shifting `--kill-on-exit` into `argv[0]`, compounded by SELinux-restricted `/sbin` in host `PATH`).',
        causeVi:
          'Toybox `env` gọi `execvp` và gặp lỗi EACCES khi thực thi `--kill-on-exit` (do `$PROOT` hoặc wrapper rỗng làm dịch `--kill-on-exit` sang `argv[0]`, kết hợp với `/sbin` trong `PATH` host bị SELinux chặn `EACCES`).',
        remediation:
          'Strip `/sbin` from host `env -i PATH=/system/bin:/vendor/bin`, verify `[ -n "$PROOT" ] && [ -x "$PROOT" ]` and `[ -x "$PROOT_LOADER_PATH" ]` before launching PRoot.',
        remediationVi:
          'Loại bỏ `/sbin` khỏi `env -i PATH=/system/bin:/vendor/bin` ở host, kiểm tra `[ -n "$PROOT" ] && [ -x "$PROOT" ]` và `[ -x "$PROOT_LOADER_PATH" ]` trước khi chạy PRoot.',
        isPrimaryTrigger: true,
        fixAppliedInCodebase: true,
      };
    } else if (trimmed.includes('Failed to unshare()')) {
      fatalCount += 1;
      lineSeverity = 'FATAL';
      daemonMap.set('zygote64', {
        name: 'zygote64',
        status: 'CRASHED',
        detail: 'Aborted at unshare(CLONE_NEWNS)',
      });
      const token = 'Failed to unshare()';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'FATAL',
        code: 'ZYGOTE_UNSHARE_EPERM',
        title: 'Zygote crashed on Failed to unshare()',
        titleVi: 'Zygote sập tại Failed to unshare()',
        cause:
          '`Zygote.nativeUnmountStorageOnInit()` invoked `unshare(CLONE_NEWNS)`, which hit EPERM inside the seccomp/unprivileged container namespace.',
        causeVi:
          '`Zygote.nativeUnmountStorageOnInit()` gọi `unshare(CLONE_NEWNS)` nhưng bị trả về `EPERM` bởi ranh giới seccomp/user-namespace của container.',
        remediation:
          'Intercept and safely emulate `unshare(CLONE_NEWNS)`, `mount()`, and `umount2()` inside `libhypervm_shims.so` when `HYPERVM_PROOT=1` while preserving kernel seccomp BPF rules.',
        remediationVi:
          'Giả lập an toàn `unshare(CLONE_NEWNS)`, `mount()`, và `umount2()` trong `libhypervm_shims.so` khi `HYPERVM_PROOT=1`, vẫn giữ nguyên seccomp BPF.',
        isPrimaryTrigger: true,
        fixAppliedInCodebase: true,
      };
    } else if (
      trimmed.includes('Fatal signal 11 (SIGSEGV)') &&
      trimmed.toLowerCase().includes('surfaceflinger')
    ) {
      fatalCount += 1;
      lineSeverity = 'FATAL';
      daemonMap.set('surfaceflinger', {
        name: 'surfaceflinger',
        status: 'CRASHED',
        detail: 'SIGSEGV fault addr 0x0',
      });
      const token = 'Fatal signal 11 (SIGSEGV)';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'FATAL',
        code: 'SURFACEFLINGER_SIGSEGV',
        title: 'SurfaceFlinger crashed with SIGSEGV (fault addr 0x0)',
        titleVi: 'SurfaceFlinger sập với lỗi SIGSEGV (fault addr 0x0)',
        cause:
          'EGL display config succeeded (`EGLSurface: 8-8-8-8, config=0x1`), then `RenderEngine::create()` dereferenced a null HIDL proxy because `hwservicemanager` lacked `android.hardware.configstore@1.0::ISurfaceFlingerConfigs/default` (and graphics Allocator/Composer HALs) in VINTF manifest.',
        causeVi:
          'Cấu hình EGL đã thành công (`EGLSurface: 8-8-8-8, config=0x1`), nhưng `RenderEngine::create()` giải tham chiếu con trỏ HIDL NULL do `hwservicemanager` không tìm thấy `android.hardware.configstore@1.0::ISurfaceFlingerConfigs/default` và các graphics HAL trong VINTF manifest.',
        remediation:
          'Deploy binderized `configstore@1.1`, `graphics.allocator@2.0`, and `graphics.composer@2.1` (`libhypervm_treble_hal.so`) plus passthrough `graphics.mapper@2.0` (`libhypervm_mapper.so`), merge into `/vendor/manifest.xml`, and start HALs before SurfaceFlinger.',
        remediationVi:
          'Triển khai `configstore@1.1`, `graphics.allocator@2.0`, `graphics.composer@2.1` (`libhypervm_treble_hal.so`) cùng `graphics.mapper@2.0` (`libhypervm_mapper.so`), cập nhật `/vendor/manifest.xml` và khởi chạy HAL trước SurfaceFlinger.',
        isPrimaryTrigger: true,
        fixAppliedInCodebase: true,
      };
    } else if (trimmed.includes('Unable to stat ')) {
      fatalCount += 1;
      lineSeverity = 'FATAL';
      daemonMap.set('zygote64', {
        name: 'zygote64',
        status: 'CRASHED',
        detail: 'Zygote FD table stat failed',
      });
      const token = 'Unable to stat';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'FATAL',
        code: 'ZYGOTE_FD_STAT_FAIL',
        title: 'Zygote aborted checking open FDs before forkSystemServer',
        titleVi: 'Zygote tự hủy khi kiểm tra bảng FD trước lúc forkSystemServer',
        cause:
          '`fd_utils.cpp` failed `fstat()` on an inherited non-CLOEXEC host/shell FD or a virtual binder/ashmem FD (`ashmem_memfd` switch fallthrough / missing `fstat`+`dup`+`readlink` shims).',
        causeVi:
          '`fd_utils.cpp` gọi `fstat()` thất bại trên FD rò rỉ từ host/shell hoặc FD binder/ashmem ảo (`ashmem_memfd` rơi nhánh switch / thiếu shim `fstat`+`dup`+`readlink`).',
        remediation:
          'Close inherited FDs >= 3 before exec, apply `O_CLOEXEC` across bridges/HALs, fix `ashmem_memfd.c`, and intercept `fstat*`/`dup*`/`readlink*` in `libhypervm_shims.so`.',
        remediationVi:
          'Đóng các FD kế thừa >= 3 trước exec, bật `O_CLOEXEC` cho bridge/HAL, sửa `ashmem_memfd.c`, và shim `fstat*`/`dup*`/`readlink*` trong `libhypervm_shims.so`.',
        isPrimaryTrigger: true,
        fixAppliedInCodebase: true,
      };
    } else if (trimmed.includes('Cannot determine initial API level of the device')) {
      errorCount += 1;
      lineSeverity = 'ERROR';
      const token = 'Cannot determine initial API level of the device';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'ERROR',
        code: 'FIRST_API_LEVEL_MISSING',
        title: 'Guest missing ro.product.first_api_level property',
        titleVi: 'Guest thiếu thuộc tính ro.product.first_api_level',
        cause:
          '`surfaceflinger` / `libgui` queried `ro.product.first_api_level` when building graphics pipeline defaults.',
        causeVi:
          '`surfaceflinger` / `libgui` đọc `ro.product.first_api_level` khi khởi tạo cấu hình đồ họa mặc định.',
        remediation:
          'Set `ro.product.first_api_level=28` and `debug.sf.no_hw_vsync=1` in `PrepareGuestEnvironment()` and `seed_essential_defaults_locked()`.',
        remediationVi:
          'Thêm `ro.product.first_api_level=28` và `debug.sf.no_hw_vsync=1` trong `PrepareGuestEnvironment()` và `seed_essential_defaults_locked()`.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (trimmed.includes('Fatal signal ')) {
      fatalCount += 1;
      lineSeverity = 'FATAL';
      const isAbort = trimmed.includes('SIGABRT');
      const token = isAbort ? 'SIGABRT' : 'Fatal signal';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'FATAL',
        code: isAbort ? 'NATIVE_SIGABRT' : 'NATIVE_FATAL_SIGNAL',
        title: isAbort ? 'Process aborted (SIGABRT)' : 'Native fatal signal',
        titleVi: isAbort ? 'Tiến trình tự hủy (SIGABRT)' : 'Tín hiệu lỗi native nghiêm trọng',
        cause: trimmed,
        causeVi: trimmed,
        remediation:
          'Inspect the preceding `[GUEST/F/...]` line or native stack trace above this signal.',
        remediationVi:
          'Kiểm tra dòng `[GUEST/F/...]` hoặc stack trace ngay phía trên tín hiệu lỗi này.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: false,
      };
    } else if (trimmed.includes('set_timerslack_ns write failed')) {
      errorCount += 1;
      lineSeverity = 'ERROR';
      const token = 'set_timerslack_ns write failed';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'ERROR',
        code: 'SCHEDPOLICY_TIMERSLACK_EPERM',
        title: 'SchedPolicy failed writing /proc/*/timerslack_ns',
        titleVi: 'SchedPolicy lỗi ghi /proc/*/timerslack_ns',
        cause:
          'Host kernel permits opening `/proc/<tid>/timerslack_ns` but rejects `write()` with EPERM from unprivileged container processes.',
        causeVi:
          'Kernel host cho phép mở `/proc/<tid>/timerslack_ns` nhưng chặn `write()` bằng lỗi `EPERM` từ tiến trình container.',
        remediation:
          'Redirect write opens to `/proc/*/timerslack_ns` directly to `/dev/null` inside `libhypervm_shims.so`.',
        remediationVi:
          'Chuyển hướng các lệnh mở ghi vào `/proc/*/timerslack_ns` sang `/dev/null` trong `libhypervm_shims.so`.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (trimmed.includes("Can't get fd flags for control socket")) {
      errorCount += 1;
      lineSeverity = 'ERROR';
      daemonMap.set('netd', {
        name: 'netd',
        status: 'FAILED',
        detail: 'Missing ANDROID_SOCKET_* fds',
      });
      const token = "Can't get fd flags for control socket";
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'ERROR',
        code: 'NETD_CONTROL_SOCKET_MISSING',
        title: 'Netd missing pre-bound control sockets',
        titleVi: 'Netd thiếu control socket được bind sẵn',
        cause:
          '`netd` started directly without `ANDROID_SOCKET_netd`, `dnsproxyd`, `fwmarkd`, and `mdns` pre-bound file descriptors.',
        causeVi:
          '`netd` bị chạy trực tiếp mà không có file descriptor `ANDROID_SOCKET_netd`, `dnsproxyd`, `fwmarkd`, `mdns`.',
        remediation:
          'Launch `/system/bin/netd` via `hypervm_binderd --exec-socket ...` for all four control sockets.',
        remediationVi:
          'Khởi chạy `/system/bin/netd` qua `hypervm_binderd --exec-socket ...` cho cả 4 socket điều khiển.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (
      trimmed.includes("unable to initialize table 'filter'") ||
      trimmed.includes('Failed to list existing costly tables') ||
      (trimmed.includes('iptables-restore') && trimmed.includes('status=512'))
    ) {
      errorCount += 1;
      lineSeverity = 'ERROR';
      const token = trimmed.includes('Failed to list existing costly tables')
        ? 'Failed to list existing costly tables'
        : trimmed.includes('status=512')
          ? 'status=512'
          : "unable to initialize table 'filter'";
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'ERROR',
        code: 'NETD_IPTABLES_RESTORE_FAIL',
        title: 'Netd iptables-restore / BandwidthController netfilter denied',
        titleVi: 'Netd iptables-restore / BandwidthController bị chặn netfilter',
        cause:
          'Unprivileged container lacks `CAP_NET_ADMIN` / kernel netfilter tables for `iptables-restore` and `iptables` chain queries.',
        causeVi:
          'Container không có quyền `CAP_NET_ADMIN` / bảng netfilter kernel cho `iptables-restore` và truy vấn chain `iptables`.',
        remediation:
          'Intercept `iptables*`, `ip6tables*`, and `tc` execs in `libhypervm_shims.so` -> `hypervm_binderd --net-stub` supporting `#PING` and chain listing.',
        remediationVi:
          'Chặn exec `iptables*`, `ip6tables*`, và `tc` trong `libhypervm_shims.so` sang `hypervm_binderd --net-stub` hỗ trợ `#PING` và liệt kê chain.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (
      trimmed.includes('Failed to execve(/system/bin/patchoat') ||
      trimmed.includes('Cannot relocate image /system/framework/boot.art')
    ) {
      warningCount += 1;
      lineSeverity = 'WARNING';
      const token = trimmed.includes('patchoat') ? '/system/bin/patchoat' : 'boot.art';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'WARNING',
        code: 'ART_PATCHOAT_MISSING',
        title: 'ART boot image relocation failed (missing patchoat)',
        titleVi: 'Relocate boot image ART thất bại (thiếu patchoat)',
        cause: 'Zygote invoked `/system/bin/patchoat` to relocate `boot.art`, hitting `ENOENT` in ROMs lacking `patchoat`.',
        causeVi: 'Zygote gọi `/system/bin/patchoat` để relocate `boot.art` nhưng gặp `ENOENT` vì ROM không có `patchoat`.',
        remediation: 'Set `dalvik.vm.extra-opts=-Xnorelocate` and redirect `/system/bin/patchoat` execs to `hypervm_binderd --noop-ok`.',
        remediationVi: 'Đặt `dalvik.vm.extra-opts=-Xnorelocate` và chuyển hướng exec `/system/bin/patchoat` sang `hypervm_binderd --noop-ok`.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (trimmed.includes('Only the zygote can create the global boot image')) {
      errorCount += 1;
      lineSeverity = 'ERROR';
      const token = 'Only the zygote can create the global boot image';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'ERROR',
        code: 'ART_BOOT_IMAGE_RELOCATE',
        title: 'ART fell back to imageless mode (boot.art relocation denied)',
        titleVi: 'ART chuyển về chế độ không boot image (từ chối relocate boot.art)',
        cause: 'ART declined global `/data/dalvik-cache` relocation outside privileged init context.',
        causeVi: 'ART từ chối relocate `/data/dalvik-cache` toàn cục ngoài ngữ cảnh init đặc quyền.',
        remediation: 'Ensure `/data/dalvik-cache/arm64` is writable and allow imageless fallback.',
        remediationVi: 'Đảm bảo `/data/dalvik-cache/arm64` có quyền ghi và cho phép fallback không image.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (trimmed.includes('/proc/sys/net/') && trimmed.includes('Permission denied')) {
      errorCount += 1;
      lineSeverity = 'ERROR';
      const token = 'Permission denied';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'ERROR',
        code: 'NETD_PROC_SYS_NET_EACCES',
        title: 'Netd TetherController blocked writing /proc/sys/net/*',
        titleVi: 'Netd TetherController bị chặn ghi /proc/sys/net/*',
        cause:
          '`netd` failed opening `/proc/sys/net/ipv4/ip_forward` or `ipv6/conf/all/forwarding` for writing inside an unprivileged container.',
        causeVi:
          '`netd` bị từ chối quyền ghi `/proc/sys/net/ipv4/ip_forward` hoặc `ipv6/conf/all/forwarding` trong container không có quyền root.',
        remediation:
          'Redirect container write opens on `/proc/sys/net/`, `/proc/sys/vm/`, and `/proc/sys/kernel/` to `/dev/null` on `EPERM`/`EACCES`/`EROFS` in `libhypervm_shims.so`.',
        remediationVi:
          'Chuyển hướng lệnh mở ghi `/proc/sys/net/`, `/proc/sys/vm/`, `/proc/sys/kernel/` sang `/dev/null` khi gặp `EPERM`/`EACCES`/`EROFS` trong `libhypervm_shims.so`.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (
      trimmed.includes('getTransport: Cannot find entry') ||
      (trimmed.includes('hwservicemanager') && trimmed.includes('Cannot find entry'))
    ) {
      warningCount += 1;
      lineSeverity = 'WARNING';
      const token = 'Cannot find entry';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'WARNING',
        code: 'HWSM_MANIFEST_MISSING',
        title: 'hwservicemanager missing VINTF HAL manifest entry',
        titleVi: 'hwservicemanager thiếu khai báo VINTF HAL trong manifest',
        cause:
          'A HIDL service queried via `hwservicemanager` was not declared in `/vendor/manifest.xml` or `/vendor/etc/vintf/manifest.xml`.',
        causeVi:
          'Một HIDL HAL được `hwservicemanager` tra cứu chưa được khai báo trong `/vendor/manifest.xml` hoặc `/vendor/etc/vintf/manifest.xml`.',
        remediation:
          'Generate `/vendor/manifest.xml` dynamically in `PrepareGuestEnvironment()` for present ConfigStore/Allocator/Composer/Mapper HALs and start `@1.0`/`@4.0`/`@2.3`/`@2.4` HAL services before SurfaceFlinger.',
        remediationVi:
          'Tự động tạo `/vendor/manifest.xml` trong `PrepareGuestEnvironment()` cho các HAL có sẵn và khởi chạy dịch vụ HAL `@1.0`/`@4.0`/`@2.3`/`@2.4` trước SurfaceFlinger.',
        isPrimaryTrigger: false,
        fixAppliedInCodebase: true,
      };
    } else if (
      (trimmed.includes('capset') ||
        trimmed.includes('setresuid') ||
        trimmed.includes('selinux_android_setcontext') ||
        trimmed.includes('-Xzygote')) &&
      (trimmed.includes('failed') ||
        trimmed.includes('Permission denied') ||
        trimmed.includes('Operation not permitted') ||
        trimmed.includes('abort'))
    ) {
      fatalCount += 1;
      lineSeverity = 'FATAL';
      daemonMap.set('zygote64', {
        name: 'zygote64',
        status: 'CRASHED',
        detail: 'Zygote capset/SELinux init failure',
      });
      const token = trimmed.includes('capset')
        ? 'capset'
        : trimmed.includes('setresuid')
          ? 'setresuid'
          : trimmed.includes('selinux_android_setcontext')
            ? 'selinux_android_setcontext'
            : '-Xzygote';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: 'FATAL',
        code: 'ZYGOTE_CAP_SELINUX_FAIL',
        title: 'Zygote initialization blocked on capability/SELinux transition',
        titleVi: 'Khởi tạo Zygote bị chặn ở bước capability/SELinux',
        cause:
          '`app_process64` / Zygote failed a capability (`capset`/`prctl`), `setresuid`, or `libselinux` check in the unprivileged container, or lacked `-Xzygote`.',
        causeVi:
          '`app_process64` / Zygote gặp lỗi capability (`capset`/`prctl`), `setresuid`, hoặc `libselinux` trong container, hoặc thiếu cờ `-Xzygote`.',
        remediation:
          'Pass `-Xzygote` to `/system/bin/app_process64`, shim `capset`/`prctl`/`setresuid`/SELinux entrypoints in `libhypervm_shims.so`, and enforce PRoot `fake_id0` virtual UIDs.',
        remediationVi:
          'Truyền `-Xzygote` cho `/system/bin/app_process64`, shim `capset`/`prctl`/`setresuid`/SELinux trong `libhypervm_shims.so`, và dùng UID ảo `fake_id0` trong PRoot.',
        isPrimaryTrigger: true,
        fixAppliedInCodebase: true,
      };
    } else if (
      trimmed.includes('proot exited with status=') ||
      trimmed.includes('ERROR:') ||
      trimmed.includes('[BOOT] FATAL:')
    ) {
      errorCount += 1;
      lineSeverity = trimmed.includes('FATAL') || trimmed.includes('Permission denied') ? 'FATAL' : 'ERROR';
      const token = trimmed.includes('Permission denied')
        ? 'Permission denied'
        : trimmed.includes('ERROR:')
          ? 'ERROR:'
          : 'proot exited with status=';
      const span = computeTokenSpan(rawLine, token);
      finding = {
        lineNumber,
        lineText: rawLine,
        highlightToken: token,
        highlightStart: span.start,
        highlightEnd: span.end,
        severity: lineSeverity,
        code: 'BOOT_SUPERVISOR_ERROR',
        title: 'Container supervisor error',
        titleVi: 'Lỗi trình giám sát container',
        cause: trimmed,
        causeVi: trimmed,
        remediation: 'Inspect PRoot binary and loader execute permissions inside app nativeLibDir.',
        remediationVi: 'Kiểm tra quyền thực thi của PRoot và loader trong thư mục nativeLibDir.',
        isPrimaryTrigger: trimmed.includes('Permission denied'),
        fixAppliedInCodebase: trimmed.includes('Permission denied'),
      };
    } else if (trimmed.includes('[GUEST/F/')) {
      fatalCount += 1;
      lineSeverity = 'FATAL';
    } else if (trimmed.includes('[GUEST/E/')) {
      errorCount += 1;
      lineSeverity = 'ERROR';
    } else if (trimmed.includes('[GUEST/W/') || trimmed.includes('[WARN]')) {
      warningCount += 1;
      lineSeverity = 'WARNING';
    }

    if (finding) {
      findings.push(finding);
    }

    parsedLines.push({
      lineNumber,
      text: rawLine,
      severity: lineSeverity,
      finding,
    });
  });

  const primaryFinding =
    findings.find((item) => item.isPrimaryTrigger) ??
    findings.find((item) => item.severity === 'FATAL') ??
    findings[0] ??
    null;

  return {
    fileName,
    totalLines: rawLines.length,
    session,
    daemons: Array.from(daemonMap.values()),
    findings,
    primaryFinding,
    lines: parsedLines,
    fatalCount,
    errorCount,
    warningCount,
  };
}

export function formatBootSummaryText(summary: BootLogSummary): string {
  const out: string[] = [
    `Boot Summary (${summary.fileName}, ${summary.totalLines} lines)`,
  ];
  if (summary.session.vmId) {
    out.push(
      `VM=${summary.session.vmId} | CPU=${summary.session.cpuCores} | RAM=${summary.session.ramMb}MB | ${summary.session.resolution}@${summary.session.fps}fps | EGL=${summary.session.eglDriver || 'auto'}`
    );
  }
  out.push(
    `Fatal: ${summary.fatalCount}  Errors: ${summary.errorCount}  Warnings: ${summary.warningCount}`
  );
  if (summary.primaryFinding) {
    out.push(
      `Primary Trigger [Line ${summary.primaryFinding.lineNumber}]: ${summary.primaryFinding.title}`
    );
    out.push(`  > ${summary.primaryFinding.lineText.trim()}`);
  }
  return out.join('\n');
}

export const SAMPLE_KILL_ON_EXIT_LOG = `=== HyperVM Boot Log (1775641020 / 2026-04-08 16:37:00) ===
vm_id=f80a0f3c rootfs=/data/user/0/com.hypervm/files/HyperVM/vms/f80a0f3c/rootfs host_root=0 cpu=4 ram_mb=2048 res=720x1440 fps=60
[BOOT] Using bundled libproot.so from /data/app/com.hypervm-1/lib/arm64/libproot.so
[BOOT] Selected guest EGL driver: /system/lib64/egl/libEGL_adreno.so
[BOOT] Starting userspace Binder/Ashmem broker (/system/bin/hypervm_binderd)
[hypervm_binderd] Ready: /dev/binder, /dev/hwbinder, /dev/vndbinder, /dev/ashmem
[BOOT] Launching PRoot guest init (non-root mode, PATH=/system/bin:/vendor/bin:/sbin)
env: exec --kill-on-exit: Permission denied
proot exited with status=126
[BOOT] FATAL: Guest init terminated unexpectedly before Zygote registration`;
