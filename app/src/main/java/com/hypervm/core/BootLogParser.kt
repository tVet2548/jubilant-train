package com.hypervm.core

import java.io.File

enum class LogSeverity {
    FATAL,
    ERROR,
    WARNING,
    INFO
}

enum class DaemonStatus {
    UP,
    CRASHED,
    FAILED,
    MISSING,
    UNKNOWN
}

data class BootSessionInfo(
    val vmId: String = "",
    val rootfs: String = "",
    val hostRoot: Boolean = false,
    val cpuCores: Int = 0,
    val ramMb: Int = 0,
    val resolution: String = "",
    val fps: Int = 0,
    val eglDriver: String = ""
)

data class HighlightedLogFinding(
    val lineNumber: Int,
    val lineText: String,
    val severity: LogSeverity,
    val code: String,
    val title: String,
    val cause: String,
    val remediation: String,
    val isPrimaryTrigger: Boolean
)

data class DaemonHealthEntry(
    val name: String,
    val status: DaemonStatus,
    val detail: String
)

data class BootLogSummary(
    val fileName: String,
    val totalLines: Int,
    val session: BootSessionInfo,
    val daemons: List<DaemonHealthEntry>,
    val findings: List<HighlightedLogFinding>,
    val primaryFinding: HighlightedLogFinding?,
    val fatalCount: Int,
    val errorCount: Int,
    val warningCount: Int
)

object BootLogParser {

    private val sessionRegex = Regex(
        """vm_id=(\S+)\s+rootfs=(\S+)\s+host_root=(\d+)\s+cpu=(\d+)\s+ram_mb=(\d+)\s+res=(\S+)\s+fps=(\d+)"""
    )
    private val eglRegex = Regex("""Selected guest EGL driver:\s*(\S+)""")

    fun parseBootLogFile(file: File): BootLogSummary {
        val text = if (file.exists() && file.canRead()) file.readText() else ""
        return parseBootLog(text, file.name)
    }

    fun parseBootLog(rawLog: String, fileName: String = "boot_vm_latest.log"): BootLogSummary {
        val lines = if (rawLog.isEmpty()) emptyList() else rawLog.lines()
        var session = BootSessionInfo()

        val daemonMap = linkedMapOf(
            "hypervm_binderd" to DaemonHealthEntry("hypervm_binderd", DaemonStatus.UNKNOWN, "Not started"),
            "servicemanager" to DaemonHealthEntry("servicemanager", DaemonStatus.UNKNOWN, "Not checked"),
            "hwservicemanager" to DaemonHealthEntry("hwservicemanager", DaemonStatus.UNKNOWN, "Not checked"),
            "netd" to DaemonHealthEntry("netd", DaemonStatus.UNKNOWN, "Disabled or not launched"),
            "surfaceflinger" to DaemonHealthEntry("surfaceflinger", DaemonStatus.UNKNOWN, "Not started"),
            "zygote64" to DaemonHealthEntry("zygote64", DaemonStatus.UNKNOWN, "Not started")
        )

        val findings = mutableListOf<HighlightedLogFinding>()
        var fatalCount = 0
        var errorCount = 0
        var warningCount = 0

        lines.forEachIndexed { index, rawLine ->
            val lineNum = index + 1
            val line = rawLine.trim()
            if (line.isEmpty()) return@forEachIndexed

            sessionRegex.find(line)?.let { m ->
                session = session.copy(
                    vmId = m.groupValues[1],
                    rootfs = m.groupValues[2],
                    hostRoot = m.groupValues[3] == "1",
                    cpuCores = m.groupValues[4].toIntOrNull() ?: 0,
                    ramMb = m.groupValues[5].toIntOrNull() ?: 0,
                    resolution = m.groupValues[6],
                    fps = m.groupValues[7].toIntOrNull() ?: 0
                )
            }
            eglRegex.find(line)?.let { m ->
                session = session.copy(eglDriver = m.groupValues[1])
            }

            // Track daemon health transitions
            if (line.contains("[hypervm_binderd] Ready")) {
                daemonMap["hypervm_binderd"] = DaemonHealthEntry("hypervm_binderd", DaemonStatus.UP, "Binder sockets online")
            }
            if (line.contains("Broker check:")) {
                val smUp = line.contains("SM=UP")
                val hwUp = line.contains("HWSM=UP")
                daemonMap["servicemanager"] = DaemonHealthEntry(
                    "servicemanager",
                    if (smUp) DaemonStatus.UP else DaemonStatus.FAILED,
                    if (smUp) "SM=UP" else "SM=DOWN"
                )
                daemonMap["hwservicemanager"] = DaemonHealthEntry(
                    "hwservicemanager",
                    if (hwUp) DaemonStatus.UP else DaemonStatus.FAILED,
                    if (hwUp) "HWSM=UP" else "HWSM=DOWN"
                )
            }
            if (line.contains("[GUEST/I/Netd] Netd 1.0 starting")) {
                daemonMap["netd"] = DaemonHealthEntry("netd", DaemonStatus.UP, "Running")
            }
            if (line.contains("Daemon status (1s):") || line.contains("Daemon status (3s):")) {
                val tag = if (line.contains("(3s)")) "3s" else "1s"
                val sfUp = line.contains("SF=UP")
                val zyUp = line.contains("ZYGOTE=UP")
                if (daemonMap["surfaceflinger"]?.status != DaemonStatus.CRASHED) {
                    daemonMap["surfaceflinger"] = DaemonHealthEntry(
                        "surfaceflinger",
                        if (sfUp) DaemonStatus.UP else DaemonStatus.CRASHED,
                        if (sfUp) "SF=UP ($tag)" else "SF=DOWN ($tag)"
                    )
                }
                if (daemonMap["zygote64"]?.status != DaemonStatus.CRASHED) {
                    daemonMap["zygote64"] = DaemonHealthEntry(
                        "zygote64",
                        if (zyUp) DaemonStatus.UP else DaemonStatus.CRASHED,
                        if (zyUp) "ZYGOTE=UP ($tag)" else "ZYGOTE=DOWN ($tag)"
                    )
                }
            }

            // Match specific fatal/error patterns and record highlighted findings
            when {
                line.contains("env: exec --kill-on-exit: Permission denied") ||
                    (line.contains("exec") && line.contains("--kill-on-exit") && line.contains("Permission denied")) -> {
                    fatalCount++
                    daemonMap["hypervm_binderd"] = DaemonHealthEntry("hypervm_binderd", DaemonStatus.FAILED, "Blocked at proot exec")
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.FATAL,
                            code = "EXEC_KILL_ON_EXIT_EACCES",
                            title = "PRoot launch command blocked (env: exec --kill-on-exit: Permission denied)",
                            cause = "Toybox `env` or `sh -c 'exec \"\$@\"'` attempted to execute `--kill-on-exit` (due to empty/unquoted wrapper or PROOT failure) while host `/sbin` in `PATH` returned SELinux `EACCES` on search.",
                            remediation = "Remove `/sbin` from host `env -i PATH=...`, verify `-n \"\$PROOT\" && -x \"\$PROOT\"` and `-x \"\$PROOT_LOADER_PATH\"` before invoking PRoot.",
                            isPrimaryTrigger = true
                        )
                    )
                }

                line.contains("Failed to unshare()") -> {
                    fatalCount++
                    daemonMap["zygote64"] = DaemonHealthEntry("zygote64", DaemonStatus.CRASHED, "Aborted at unshare(CLONE_NEWNS)")
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.FATAL,
                            code = "ZYGOTE_UNSHARE_EPERM",
                            title = "Zygote crashed on Failed to unshare()",
                            cause = "`Zygote.nativeUnmountStorageOnInit()` called `unshare(CLONE_NEWNS)`, which returned `EPERM` from the container seccomp/user-namespace boundary.",
                            remediation = "Emulate `unshare()`, `mount()`, and `umount2()` safely inside `libhypervm_shims.so` when `HYPERVM_PROOT=1`, keeping kernel seccomp BPF intact.",
                            isPrimaryTrigger = true
                        )
                    )
                }

                line.contains("Fatal signal 11 (SIGSEGV)") && line.contains("surfaceflinger") -> {
                    fatalCount++
                    daemonMap["surfaceflinger"] = DaemonHealthEntry("surfaceflinger", DaemonStatus.CRASHED, "SIGSEGV fault addr 0x0")
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.FATAL,
                            code = "SURFACEFLINGER_SIGSEGV",
                            title = "SurfaceFlinger crashed with SIGSEGV (fault addr 0x0)",
                            cause = "EGL display setup succeeded (`EGLSurface: 8-8-8-8, config=0x1`), then `RenderEngine::create()` dereferenced a null HIDL proxy because `hwservicemanager` could not locate `android.hardware.configstore@1.0::ISurfaceFlingerConfigs/default` or `graphics.allocator`/`composer` HALs in VINTF manifest.",
                            remediation = "Deploy binderized `configstore@1.1`, `graphics.allocator@2.0`, and `graphics.composer@2.1` (`libhypervm_treble_hal.so`) plus passthrough `graphics.mapper@2.0` (`libhypervm_mapper.so`), inject entries into `/vendor/manifest.xml`, and start HAL services before SurfaceFlinger.",
                            isPrimaryTrigger = true
                        )
                    )
                }

                line.contains("Unable to stat ") -> {
                    fatalCount++
                    daemonMap["zygote64"] = DaemonHealthEntry("zygote64", DaemonStatus.CRASHED, "Zygote FD table stat failed")
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.FATAL,
                            code = "ZYGOTE_FD_STAT_FAIL",
                            title = "Zygote aborted checking open FDs before forkSystemServer",
                            cause = "`fd_utils.cpp` failed `fstat()` on an inherited host/subshell descriptor or virtual binder/ashmem FD (`ashmem_memfd` switch fallthrough / missing `fstat` + `dup` + `readlink` FD shims).",
                            remediation = "Close inherited FDs >= 3 before exec (`CloseInheritedFdsAbove`), enforce `O_CLOEXEC` on bridges/HALs, fix `ashmem_memfd.c` `PR_ftruncate` fallthrough, and virtualize `fstat*`/`dup*`/`readlink*` for binder FDs in `libhypervm_shims.so`.",
                            isPrimaryTrigger = true
                        )
                    )
                }

                line.contains("Cannot determine initial API level of the device") -> {
                    errorCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.ERROR,
                            code = "FIRST_API_LEVEL_MISSING",
                            title = "Guest missing ro.product.first_api_level property",
                            cause = "`libsurfaceflinger` / `libgui` queried `ro.product.first_api_level` before defaults were populated.",
                            remediation = "Set `ro.product.first_api_level=28` and `debug.sf.no_hw_vsync=1` in `PrepareGuestEnvironment()` and `seed_essential_defaults_locked()`.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("Fatal signal ") -> {
                    fatalCount++
                    val isAbort = line.contains("SIGABRT")
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.FATAL,
                            code = if (isAbort) "NATIVE_SIGABRT" else "NATIVE_FATAL_SIGNAL",
                            title = if (isAbort) "Process aborted (SIGABRT)" else "Native fatal signal",
                            cause = line,
                            remediation = "Inspect the preceding `[GUEST/F/...]` line or native stack trace above this signal.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("set_timerslack_ns write failed") -> {
                    errorCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.ERROR,
                            code = "SCHEDPOLICY_TIMERSLACK_EPERM",
                            title = "SchedPolicy failed writing /proc/*/timerslack_ns",
                            cause = "Kernel permits `open()` on `/proc/<tid>/timerslack_ns` but rejects `write()` with `EPERM` inside unprivileged container.",
                            remediation = "Redirect `timerslack_ns` write opens directly to `/dev/null` in `libhypervm_shims.so`.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("Can't get fd flags for control socket") -> {
                    errorCount++
                    daemonMap["netd"] = DaemonHealthEntry("netd", DaemonStatus.FAILED, "Missing ANDROID_SOCKET_* fds")
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.ERROR,
                            code = "NETD_CONTROL_SOCKET_MISSING",
                            title = "Netd missing pre-bound control sockets",
                            cause = "`netd` was launched directly without `ANDROID_SOCKET_netd`, `dnsproxyd`, `fwmarkd`, and `mdns` file descriptors.",
                            remediation = "Launch `/system/bin/netd` via `hypervm_binderd --exec-socket ...` for all four control sockets.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("unable to initialize table 'filter'") ||
                    line.contains("Failed to list existing costly tables") ||
                    (line.contains("iptables-restore") && line.contains("status=512")) -> {
                    errorCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.ERROR,
                            code = "NETD_IPTABLES_RESTORE_FAIL",
                            title = "Netd iptables-restore / BandwidthController netfilter denied",
                            cause = "Unprivileged container lacks `CAP_NET_ADMIN` / kernel netfilter table access for `iptables-restore` and `iptables -L`/`-S`.",
                            remediation = "Intercept `iptables`, `ip6tables`, `iptables-restore`, `ip6tables-restore`, and `tc` exec calls in `libhypervm_shims.so` -> `hypervm_binderd --net-stub` supporting `#PING` and chain listing.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("Failed to execve(/system/bin/patchoat") ||
                    line.contains("Cannot relocate image /system/framework/boot.art") -> {
                    warningCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.WARNING,
                            code = "ART_PATCHOAT_MISSING",
                            title = "ART boot image relocation failed (missing patchoat)",
                            cause = "Zygote invoked `/system/bin/patchoat` to relocate `boot.art`, hitting `ENOENT` in ROMs without `patchoat`.",
                            remediation = "Set `dalvik.vm.extra-opts=-Xnorelocate` and route `/system/bin/patchoat` execs to `hypervm_binderd --noop-ok`.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("Only the zygote can create the global boot image") -> {
                    errorCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.ERROR,
                            code = "ART_BOOT_IMAGE_RELOCATE",
                            title = "ART fell back to imageless mode (boot.art relocation denied)",
                            cause = "ART declined global `/data/dalvik-cache` relocation outside privileged init context.",
                            remediation = "Ensure `/data/dalvik-cache/arm64` is writable and allow imageless fallback or pre-relocated image.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("/proc/sys/net/") && line.contains("Permission denied") -> {
                    errorCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.ERROR,
                            code = "NETD_PROC_SYS_NET_EACCES",
                            title = "Netd TetherController blocked writing /proc/sys/net/*",
                            cause = "`netd` attempted to open `/proc/sys/net/ipv4/ip_forward` or `ipv6/conf/all/forwarding` for writing inside an unprivileged container.",
                            remediation = "Redirect container write opens on `/proc/sys/net/`, `/proc/sys/vm/`, and `/proc/sys/kernel/` to `/dev/null` on `EPERM`/`EACCES`/`EROFS` inside `libhypervm_shims.so`.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                line.contains("getTransport: Cannot find entry") ||
                    (line.contains("hwservicemanager") && line.contains("Cannot find entry")) -> {
                    warningCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.WARNING,
                            code = "HWSM_MANIFEST_MISSING",
                            title = "hwservicemanager missing VINTF HAL manifest entry",
                            cause = "A HAL interface queried via `hwservicemanager` was absent from `/vendor/manifest.xml` or `/vendor/etc/vintf/manifest.xml`.",
                            remediation = "Populate `/vendor/manifest.xml` dynamically in `PrepareGuestEnvironment()` for present ConfigStore/Allocator/Composer/Mapper HALs and start `@1.0`/`@4.0`/`@2.3`/`@2.4` HAL services before SurfaceFlinger.",
                            isPrimaryTrigger = false
                        )
                    )
                }

                (line.contains("capset") || line.contains("setresuid") || line.contains("selinux_android_setcontext") || line.contains("-Xzygote")) &&
                    (line.contains("failed") || line.contains("Permission denied") || line.contains("Operation not permitted") || line.contains("abort")) -> {
                    fatalCount++
                    daemonMap["zygote64"] = DaemonHealthEntry("zygote64", DaemonStatus.CRASHED, "Zygote capset/SELinux init failure")
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.FATAL,
                            code = "ZYGOTE_CAP_SELINUX_FAIL",
                            title = "Zygote initialization blocked on capability/SELinux transition",
                            cause = "`app_process64` / Zygote failed a capability (`capset`/`prctl`), `setresuid`, or `libselinux` context check in the unprivileged container, or lacked `-Xzygote`.",
                            remediation = "Launch `/system/bin/app_process64 -Xzygote /system/bin --zygote --start-system-server`, wrap `capset`/`prctl`/`setresuid`/SELinux symbols in `libhypervm_shims.so`, and pass PRoot `fake_id0` virtual UIDs.",
                            isPrimaryTrigger = true
                        )
                    )
                }

                line.contains("proot exited with status=") || line.contains("ERROR:") || line.contains("[BOOT] FATAL:") -> {
                    errorCount++
                    findings.add(
                        HighlightedLogFinding(
                            lineNumber = lineNum,
                            lineText = rawLine,
                            severity = LogSeverity.ERROR,
                            code = "BOOT_SUPERVISOR_ERROR",
                            title = "Container supervisor error",
                            cause = line,
                            remediation = "Review PRoot and guest binary permissions inside the VM rootfs.",
                            isPrimaryTrigger = line.contains("Permission denied")
                        )
                    )
                }

                line.contains("[GUEST/F/") -> {
                    fatalCount++
                }

                line.contains("[GUEST/E/") -> {
                    errorCount++
                }

                line.contains("[GUEST/W/") || line.contains("[WARN]") -> {
                    warningCount++
                }
            }
        }

        val primary = findings.firstOrNull { it.isPrimaryTrigger }
            ?: findings.firstOrNull { it.severity == LogSeverity.FATAL }
            ?: findings.firstOrNull()

        return BootLogSummary(
            fileName = fileName,
            totalLines = lines.size,
            session = session,
            daemons = daemonMap.values.toList(),
            findings = findings,
            primaryFinding = primary,
            fatalCount = fatalCount,
            errorCount = errorCount,
            warningCount = warningCount
        )
    }

    fun formatSummaryText(summary: BootLogSummary): String {
        val sb = StringBuilder()
        sb.appendLine("Boot Summary (${summary.fileName}, ${summary.totalLines} lines)")
        if (summary.session.vmId.isNotBlank()) {
            sb.appendLine(
                "VM=${summary.session.vmId} | CPU=${summary.session.cpuCores} | RAM=${summary.session.ramMb}MB | " +
                    "${summary.session.resolution}@${summary.session.fps}fps | EGL=${summary.session.eglDriver.ifBlank { "auto" }}"
            )
        }
        sb.appendLine("Fatal: ${summary.fatalCount}  Errors: ${summary.errorCount}  Warnings: ${summary.warningCount}")
        summary.primaryFinding?.let { pf ->
            sb.appendLine("Primary Trigger [Line ${pf.lineNumber}]: ${pf.title}")
            sb.appendLine("  > ${pf.lineText.trim()}")
        }
        return sb.toString().trimEnd()
    }
}
