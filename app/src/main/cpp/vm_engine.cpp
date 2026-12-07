#include "vm_engine.h"

#include <android/log.h>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <sched.h>
#include <signal.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#define LOG_TAG "HyperVM-Engine"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace hypervm {

namespace {

uint64_t EpochSeconds() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count()
    );
}

std::string FormatTimestamp() {
    struct timeval tv {};
    gettimeofday(&tv, nullptr);
    struct tm tm_now {};
    localtime_r(&tv.tv_sec, &tm_now);
    char buf[40];
    std::snprintf(
        buf,
        sizeof(buf),
        "%04d-%02d-%02d %02d:%02d:%02d.%03ld",
        tm_now.tm_year + 1900,
        tm_now.tm_mon + 1,
        tm_now.tm_mday,
        tm_now.tm_hour,
        tm_now.tm_min,
        tm_now.tm_sec,
        static_cast<long>(tv.tv_usec / 1000)
    );
    return std::string(buf);
}

bool EnsureDirRecursive(const std::string& path, mode_t mode) {
    if (path.empty()) return false;
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur.push_back(path[i]);
        if (path[i] == '/' && cur.size() > 1) {
            mkdir(cur.c_str(), mode);
        }
    }
    if (mkdir(path.c_str(), mode) != 0 && errno != EEXIST) {
        return false;
    }
    chmod(path.c_str(), mode);
    return true;
}

bool CopyFileBinary(const std::string& src, const std::string& dst, mode_t mode, int* out_errno = nullptr) {
    std::ifstream in(src, std::ios::binary);
    if (!in.is_open()) {
        if (out_errno) *out_errno = errno;
        return false;
    }
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        if (out_errno) *out_errno = errno;
        return false;
    }
    out << in.rdbuf();
    out.close();
    if (!out.good()) {
        if (out_errno) *out_errno = errno;
        return false;
    }
    chmod(dst.c_str(), mode);
    return true;
}

} // namespace

VmEngine::VmEngine() = default;

VmEngine::~VmEngine() {
    StopVm();
}

static std::string FindSuBinary() {
    const char* su_paths[] = {
        "/system/bin/su",
        "/system/xbin/su",
        "/sbin/su",
        "/sbin/.magisk/bin/su",
        "/debug_ramdisk/su",
        "/debug_ramdisk/.magisk/bin/su",
        "/data/adb/ksu/bin/su",
        "/data/adb/ap/bin/su",
        "/vendor/bin/su",
        "/su/bin/su",
    };
    for (const char* p : su_paths) {
        if (access(p, X_OK) == 0) {
            return std::string(p);
        }
    }
    return "";
}

bool VmEngine::CheckHostRoot() const {
    if (!FindSuBinary().empty()) return true;
    return access("/data/adb/magisk/magisk64", X_OK) == 0;
}

bool VmEngine::ExecuteRootCommand(const std::string& shell_cmd) const {
    const std::string su_bin = FindSuBinary();
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        if (!su_bin.empty()) {
            execl(su_bin.c_str(), "su", "-c", shell_cmd.c_str(), nullptr);
        } else if (access("/data/adb/magisk/magisk64", X_OK) == 0) {
            execl("/data/adb/magisk/magisk64", "magisk64", "su", "-c", shell_cmd.c_str(), nullptr);
        }
        execlp("su", "su", "-c", shell_cmd.c_str(), nullptr);
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void VmEngine::RotateAndPrepareLogFile(const std::string& vm_id, const std::string& rootfs_path) {
    std::lock_guard<std::mutex> lock(log_mutex_);
    const std::string sdcard_log_dir = "/sdcard/HyperVM/logs";

    if (!EnsureDirRecursive(sdcard_log_dir, 0777) && CheckHostRoot()) {
        ExecuteRootCommand("mkdir -p /sdcard/HyperVM/logs && chmod -R 0777 /sdcard/HyperVM");
    }

    std::string chosen_dir = sdcard_log_dir;
    const std::string probe_path = sdcard_log_dir + "/.probe";
    int probe_fd = open(probe_path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0666);
    if (probe_fd >= 0) {
        close(probe_fd);
        unlink(probe_path.c_str());
    } else {
        // Fallback inside rootfs /tmp if /sdcard is inaccessible
        chosen_dir = rootfs_path + "/tmp/logs";
        EnsureDirRecursive(chosen_dir, 0777);
    }

    // Keep the 3 most recent logs: latest, _1, _2
    const std::string latest = chosen_dir + "/boot_" + vm_id + "_latest.log";
    const std::string rot1 = chosen_dir + "/boot_" + vm_id + "_1.log";
    const std::string rot2 = chosen_dir + "/boot_" + vm_id + "_2.log";

    unlink(rot2.c_str());
    if (access(rot1.c_str(), F_OK) == 0) {
        rename(rot1.c_str(), rot2.c_str());
    }
    if (access(latest.c_str(), F_OK) == 0) {
        rename(latest.c_str(), rot1.c_str());
    }

    active_log_path_ = latest;
    int fd = open(active_log_path_.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0666);
    if (fd >= 0) {
        fchmod(fd, 0666);
        close(fd);
    }
}

void VmEngine::LogDiagnostic(const char* level, const char* fmt, ...) const {
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    const int prio = (std::strcmp(level, "ERROR") == 0) ? ANDROID_LOG_ERROR
                   : (std::strcmp(level, "WARN") == 0)  ? ANDROID_LOG_WARN
                                                        : ANDROID_LOG_INFO;
    __android_log_print(prio, LOG_TAG, "[%s] %s", level, msg);

    std::lock_guard<std::mutex> lock(log_mutex_);
    if (active_log_path_.empty()) return;

    FILE* fp = std::fopen(active_log_path_.c_str(), "a");
    if (fp != nullptr) {
        std::fprintf(fp, "[%s] [%s] %s\n", FormatTimestamp().c_str(), level, msg);
        std::fflush(fp);
        std::fclose(fp);
    }
}

std::string VmEngine::GetLatestLogPath() const {
    std::lock_guard<std::mutex> lock(log_mutex_);
    return active_log_path_;
}

std::string VmEngine::ReadLatestLogTail(size_t max_bytes) const {
    std::string path;
    {
        std::lock_guard<std::mutex> lock(log_mutex_);
        path = active_log_path_;
    }
    if (path.empty()) return "";

    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return "";
    }
    const std::streamoff total = in.tellg();
    if (total <= 0) return "";

    const size_t to_read = (static_cast<size_t>(total) > max_bytes)
                         ? max_bytes
                         : static_cast<size_t>(total);
    in.seekg(total - static_cast<std::streamoff>(to_read), std::ios::beg);
    std::string buf(to_read, '\0');
    in.read(&buf[0], static_cast<std::streamsize>(to_read));
    return buf;
}

bool VmEngine::DeployVirtualHals(const VmLaunchConfig& config) {
    const std::string hwc_src = config.native_lib_dir + "/hwcomposer.virtual.so";
    const std::string gralloc_src = config.native_lib_dir + "/gralloc.virtual.so";

    const std::string hw_dirs[] = {
        config.rootfs_path + "/vendor/lib64/hw",
        config.rootfs_path + "/system/lib64/hw",
    };

    for (const auto& dir : hw_dirs) {
        if (!EnsureDirRecursive(dir, 0755)) {
            const int mkdir_err = errno;
            LogDiagnostic("ERROR", "Failed creating HAL directory %s (errno=%d: %s)",
                          dir.c_str(), mkdir_err, std::strerror(mkdir_err));
            continue;
        }

        int err = 0;
        if (!CopyFileBinary(hwc_src, dir + "/hwcomposer.virtual.so", 0644, &err)) {
            LogDiagnostic("ERROR", "Failed copying hwcomposer.virtual.so -> %s (errno=%d: %s)",
                          dir.c_str(), err, std::strerror(err));
        } else {
            CopyFileBinary(hwc_src, dir + "/hwcomposer.default.so", 0644, nullptr);
        }
        if (!CopyFileBinary(gralloc_src, dir + "/gralloc.virtual.so", 0644, &err)) {
            LogDiagnostic("ERROR", "Failed copying gralloc.virtual.so -> %s (errno=%d: %s)",
                          dir.c_str(), err, std::strerror(err));
        } else {
            CopyFileBinary(gralloc_src, dir + "/gralloc.default.so", 0644, nullptr);
        }
    }
    LogDiagnostic("INFO", "Deployed virtual HWC & Gralloc HALs from %s", config.native_lib_dir.c_str());

    // Deploy guest LD_PRELOAD shim (props + binder IPC + logcat bridge) and userspace binder daemon
    const std::string shims_src = config.native_lib_dir + "/libhypervm_shims.so";
    const std::string shims_dst_dir = config.rootfs_path + "/system/lib64";
    if (EnsureDirRecursive(shims_dst_dir, 0755)) {
        int err = 0;
        if (!CopyFileBinary(shims_src, shims_dst_dir + "/libhypervm_shims.so", 0644, &err)) {
            LogDiagnostic("ERROR", "Failed copying libhypervm_shims.so -> %s (errno=%d: %s)",
                          shims_dst_dir.c_str(), err, std::strerror(err));
        } else {
            LogDiagnostic("INFO", "Deployed guest shim libhypervm_shims.so");
        }
    }

    const std::string binderd_src = config.native_lib_dir + "/libhypervm_binderd.so";
    const std::string binderd_dst_dir = config.rootfs_path + "/system/bin";
    if (EnsureDirRecursive(binderd_dst_dir, 0755)) {
        int err = 0;
        if (!CopyFileBinary(binderd_src, binderd_dst_dir + "/hypervm_binderd", 0755, &err)) {
            LogDiagnostic("ERROR", "Failed copying libhypervm_binderd.so -> %s (errno=%d: %s)",
                          binderd_dst_dir.c_str(), err, std::strerror(err));
        } else {
            LogDiagnostic("INFO", "Deployed userspace binder broker hypervm_binderd");
        }
    }
    return true;
}

static int PatchGuestEglAndProps(const std::string& rootfs) {
    // 1. Ensure software GLES fallback egl.cfg exists when vendor Adreno blobs aren't inside guest
    const std::string adreno_lib = rootfs + "/vendor/lib64/egl/libEGL_adreno.so";
    if (access(adreno_lib.c_str(), F_OK) != 0) {
        const std::string egl_cfgs[] = {
            rootfs + "/system/lib64/egl/egl.cfg",
            rootfs + "/system/lib/egl/egl.cfg",
            rootfs + "/vendor/lib64/egl/egl.cfg",
            rootfs + "/vendor/lib/egl/egl.cfg",
        };
        for (const auto& cfg : egl_cfgs) {
            const size_t slash = cfg.find_last_of('/');
            if (slash != std::string::npos) {
                EnsureDirRecursive(cfg.substr(0, slash), 0755);
            }
            std::ofstream out(cfg, std::ios::trunc);
            if (out.is_open()) {
                out << "0 0 android\n";
                out.close();
                chmod(cfg.c_str(), 0644);
            }
        }
    }

    // 2. Self-heal any already-imported ROMs that still carry ro.hardware.egl=swiftshader
    const std::string prop_files[] = {
        rootfs + "/system/build.prop",
        rootfs + "/default.prop",
        rootfs + "/prop.default",
    };
    int healed = 0;
    for (const auto& p : prop_files) {
        std::ifstream in(p);
        if (!in.is_open()) continue;
        std::string line;
        std::ostringstream rewritten;
        bool changed = false;
        while (std::getline(in, line)) {
            if (line == "ro.hardware.egl=swiftshader") {
                rewritten << "ro.hardware.egl=android\n";
                changed = true;
            } else if (line == "debug.sf.hw=1") {
                rewritten << "debug.sf.hw=0\n";
                changed = true;
            } else {
                rewritten << line << "\n";
            }
        }
        in.close();
        if (changed) {
            std::ofstream out(p, std::ios::trunc);
            if (out.is_open()) {
                out << rewritten.str();
                out.close();
                chmod(p.c_str(), 0644);
                healed++;
            }
        }
    }

    // 3. Relax isolated linker namespaces in ld.config*.txt so LD_PRELOAD and virtual HALs load seamlessly
    const std::string ld_files[] = {
        rootfs + "/linkerconfig/ld.config.txt",
        rootfs + "/system/etc/ld.config.txt",
        rootfs + "/system/etc/ld.config.28.txt",
        rootfs + "/system/etc/ld.config.30.txt",
        rootfs + "/system/etc/ld.config.31.txt",
        rootfs + "/system/etc/ld.config.32.txt",
    };
    for (const auto& ldf : ld_files) {
        std::ifstream in(ldf);
        if (!in.is_open()) continue;
        std::string line;
        std::ostringstream rewritten;
        bool changed = false;
        while (std::getline(in, line)) {
            if (line.find(".isolated = true") != std::string::npos ||
                line.find(".isolated=true") != std::string::npos) {
                const size_t pos = line.find("true");
                if (pos != std::string::npos) {
                    line.replace(pos, 4, "false");
                    changed = true;
                }
            }
            rewritten << line << "\n";
        }
        in.close();
        if (changed) {
            std::ofstream out(ldf, std::ios::trunc);
            if (out.is_open()) {
                out << rewritten.str();
                out.close();
                chmod(ldf.c_str(), 0644);
            }
        }
    }

    return healed;
}

bool VmEngine::PrepareGuestEnvironment(const VmLaunchConfig& config) {
    const std::string& r = config.rootfs_path;
    EnsureDirRecursive(r + "/dev/hypervm", 0777);
    EnsureDirRecursive(r + "/dev/input", 0755);
    EnsureDirRecursive(r + "/dev/socket", 0777);
    EnsureDirRecursive(r + "/dev/pts", 0755);
    EnsureDirRecursive(r + "/proc", 0555);
    EnsureDirRecursive(r + "/sys", 0555);

    // Essential Android /data & runtime tree so zygote/app_process64 & system_server never hit ENOENT
    EnsureDirRecursive(r + "/data/hypervm", 0777);
    EnsureDirRecursive(r + "/data/local/tmp", 0771);
    EnsureDirRecursive(r + "/data/dalvik-cache", 0771);
    EnsureDirRecursive(r + "/data/dalvik-cache/arm64", 0771);
    EnsureDirRecursive(r + "/data/dalvik-cache/arm", 0771);
    EnsureDirRecursive(r + "/data/system", 0775);
    EnsureDirRecursive(r + "/data/system/users/0", 0700);
    EnsureDirRecursive(r + "/data/misc", 01771);
    EnsureDirRecursive(r + "/data/misc/profiles/cur/0", 0771);
    EnsureDirRecursive(r + "/data/misc/profiles/ref", 0771);
    EnsureDirRecursive(r + "/data/misc/apexdata", 0711);
    EnsureDirRecursive(r + "/data/property", 0700);
    EnsureDirRecursive(r + "/data/anr", 0775);
    EnsureDirRecursive(r + "/data/tombstones", 0775);
    EnsureDirRecursive(r + "/data/app", 0771);
    EnsureDirRecursive(r + "/data/data", 0771);
    EnsureDirRecursive(r + "/data/user/0", 0700);
    EnsureDirRecursive(r + "/data/user_de/0", 0700);
    EnsureDirRecursive(r + "/cache", 0770);
    EnsureDirRecursive(r + "/mnt/runtime/default/emulated/0", 0775);
    EnsureDirRecursive(r + "/storage/emulated/0/Download", 0775);
    EnsureDirRecursive(r + "/tmp", 0777);

    // Clear stale runtime IPC state from previous boots
    unlink((r + "/data/hypervm/props.shm").c_str());
    unlink((r + "/dev/socket/hypervm_binder").c_str());
    unlink((r + "/dev/socket/hypervm_hwbinder").c_str());
    unlink((r + "/dev/socket/hypervm_vndbinder").c_str());
    unlink((r + "/dev/socket/zygote").c_str());

    const std::string sdcard_link = r + "/sdcard";
    if (access(sdcard_link.c_str(), F_OK) != 0) {
        symlink("/storage/emulated/0", sdcard_link.c_str());
    }

    const std::string sys_prop = r + "/system/build.prop";
    if (access(sys_prop.c_str(), F_OK) != 0) {
        LogDiagnostic("WARN", "Guest rootfs appears incomplete (missing %s). Checking for raw rootfs.img...",
                      sys_prop.c_str());
    }

    const int healed_props = PatchGuestEglAndProps(r);
    if (healed_props > 0) {
        LogDiagnostic("INFO", "Self-healed EGL software rendering properties across %d guest prop files", healed_props);
    }
    DeployVirtualHals(config);

    // Write runtime hypervm guest settings prop override
    const std::string runtime_prop = r + "/data/local/hypervm_runtime.prop";
    std::ofstream prop_out(runtime_prop, std::ios::trunc);
    if (prop_out.is_open()) {
        prop_out << "persist.hypervm.root=" << (config.root_enabled ? "1" : "0") << "\n";
        prop_out << "ro.product.model=" << config.spoof_model << "\n";
        prop_out << "ro.product.cpu.abi=arm64-v8a\n";
        prop_out << "ro.product.cpu.abilist=arm64-v8a,armeabi-v7a,armeabi\n";
        prop_out << "ro.product.cpu.abilist64=arm64-v8a\n";
        prop_out << "ro.product.cpu.abilist32=armeabi-v7a,armeabi\n";
        prop_out << "ro.zygote=zygote64\n";
        prop_out << "ro.dalvik.vm.isa.arm64=arm64\n";
        prop_out << "ro.dalvik.vm.isa.arm=arm\n";
        prop_out << "ro.hardware=virtual\n";
        prop_out << "ro.hardware.gralloc=virtual\n";
        prop_out << "ro.hardware.hwcomposer=virtual\n";
        prop_out << "ro.hardware.egl=android\n";
        prop_out << "ro.hardware.vulkan=none\n";
        prop_out << "ro.libagl=1\n";
        prop_out << "debug.egl.hw=0\n";
        prop_out << "debug.sf.hw=0\n";
        prop_out << "debug.renderengine.backend=skiagl\n";
        prop_out << "debug.hwui.renderer=skiagl\n";
        prop_out << "ro.opengles.version=131072\n";
        prop_out << "ro.sf.lcd_density=" << (config.width >= 1440 ? "560" : "320") << "\n";
        prop_out << "persist.hypervm.fps=" << config.fps << "\n";
        prop_out << "persist.hypervm.ram_mb=" << config.ram_mb << "\n";
        prop_out << "persist.hypervm.cam=" << (config.share_camera ? "1" : "0") << "\n";
        prop_out << "persist.hypervm.mic=" << (config.share_mic ? "1" : "0") << "\n";
        prop_out << "persist.hypervm.gps=" << (config.share_gps ? "1" : "0") << "\n";
        prop_out << "persist.hypervm.clipboard=" << (config.share_clipboard ? "1" : "0") << "\n";
        prop_out.close();
        chmod(runtime_prop.c_str(), 0644);
    } else {
        const int err = errno;
        LogDiagnostic("WARN", "Cannot write %s (errno=%d: %s)",
                      runtime_prop.c_str(), err, std::strerror(err));
    }

    // Initialize shared framebuffer in /data/hypervm/fb0.shm and symlink into /dev/hypervm/fb0.shm
    const std::string shm_file = r + "/data/hypervm/fb0.shm";
    const std::string shm_dev_link = r + "/dev/hypervm/fb0.shm";
    errno = 0;
    if (!graphics_.InitializeShm(shm_file, config.width, config.height)) {
        const int err = errno;
        LogDiagnostic("ERROR", "GraphicsBridge::InitializeShm failed at %s (%ux%u, errno=%d: %s)",
                      shm_file.c_str(), config.width, config.height, err, std::strerror(err));
        return false;
    }
    unlink(shm_dev_link.c_str());
    symlink("/data/hypervm/fb0.shm", shm_dev_link.c_str());
    graphics_.SetTargetFps(config.fps);
    LogDiagnostic("INFO", "GraphicsBridge initialized (%ux%u @ %u FPS, shm=%s)",
                  config.width, config.height, config.fps, shm_file.c_str());

    const std::string input_node = r + "/dev/input/event0";
    errno = 0;
    if (!input_.Initialize(input_node, config.width, config.height)) {
        const int err = errno;
        LogDiagnostic("WARN", "InputBridge::Initialize partial/failed at %s (errno=%d: %s)",
                      input_node.c_str(), err, std::strerror(err));
    } else {
        LogDiagnostic("INFO", "InputBridge ready at %s", input_node.c_str());
    }

    return true;
}

std::string VmEngine::BuildContainerBootScript(const VmLaunchConfig& config, bool use_root) {
    const std::string& r = config.rootfs_path;
    const std::string script_path = r + "/tmp/hypervm_boot.sh";

    // Build CPU affinity hex mask for 2, 4, or 8 cores on Snapdragon 835
    std::string cpu_mask = "ff";
    if (config.cpu_cores <= 2) cpu_mask = "03";
    else if (config.cpu_cores <= 4) cpu_mask = "0f";

    std::ostringstream ss;
    ss << "#!/system/bin/sh\n";
    ss << "ROOTFS=\"" << r << "\"\n";
    ss << "LOG_FILE=\"" << active_log_path_ << "\"\n";
    ss << "PID_FILE=\"$ROOTFS/tmp/hypervm_init.pid\"\n";
    ss << "LOGCAT_PID_FILE=\"$ROOTFS/tmp/hypervm_logcat.pid\"\n";
    ss << "exec >> \"$LOG_FILE\" 2>&1\n";
    ss << "log_step() { echo \"[$(date '+%Y-%m-%d %H:%M:%S')] [BOOT] $1\"; }\n";
    ss << "log_step \"Starting container boot script (root=" << (use_root ? 1 : 0)
       << ", cpu_mask=" << cpu_mask << ", ram_mb=" << config.ram_mb << ")\"\n";

    if (use_root) {
        ss << "setenforce 0 2>&1 || log_step \"WARN: setenforce 0 returned $?\"\n";
        ss << "log_step \"Mounting /proc, /sys, /dev/pts...\"\n";
        ss << "mount -t proc proc \"$ROOTFS/proc\" || log_step \"ERROR: mount /proc failed ($?)\"\n";
        ss << "mount -t sysfs sysfs \"$ROOTFS/sys\" || log_step \"ERROR: mount /sys failed ($?)\"\n";
        ss << "mkdir -p \"$ROOTFS/dev/pts\"\n";
        ss << "mount -t devpts devpts \"$ROOTFS/dev/pts\" || log_step \"ERROR: mount /dev/pts failed ($?)\"\n";
        ss << "for devnode in null zero urandom random ashmem binder hwbinder vndbinder; do\n";
        ss << "  if [ -e \"/dev/$devnode\" ]; then\n";
        ss << "    touch \"$ROOTFS/dev/$devnode\"\n";
        ss << "    mount --bind \"/dev/$devnode\" \"$ROOTFS/dev/$devnode\" || "
           << "log_step \"ERROR: bind /dev/$devnode failed ($?)\"\n";
        ss << "  else\n";
        ss << "    log_step \"WARN: host device /dev/$devnode missing\"\n";
        ss << "  fi\n";
        ss << "done\n";

        if (config.anti_lag_swap) {
            ss << "log_step \"Preparing 512MB anti-lag swap buffer...\"\n";
            ss << "if [ ! -f \"$ROOTFS/data/hypervm_swap.img\" ]; then\n";
            ss << "  dd if=/dev/zero of=\"$ROOTFS/data/hypervm_swap.img\" bs=1M count=512 || "
               << "log_step \"ERROR: dd swap allocation failed ($?)\"\n";
            ss << "  mkswap \"$ROOTFS/data/hypervm_swap.img\" || "
               << "log_step \"ERROR: mkswap failed ($?)\"\n";
            ss << "fi\n";
            ss << "swapon \"$ROOTFS/data/hypervm_swap.img\" || "
               << "log_step \"WARN: swapon failed ($?)\"\n";
        }

        ss << "INIT_BIN=\"/init\"\n";
        ss << "if [ ! -x \"$ROOTFS/init\" ] && [ -x \"$ROOTFS/system/bin/init\" ]; then INIT_BIN=\"/system/bin/init\"; fi\n";
        ss << "if [ ! -e \"$ROOTFS$INIT_BIN\" ]; then\n";
        ss << "  log_step \"FATAL: Guest init binary missing at $ROOTFS$INIT_BIN\"\n";
        ss << "  exit 2\n";
        ss << "fi\n";

        ss << "log_step \"Launching guest $INIT_BIN via unshare + chroot...\"\n";
        ss << "taskset " << cpu_mask << " unshare --mount --pid --uts --ipc --fork "
           << "chroot \"$ROOTFS\" \"$INIT_BIN\" >> \"$LOG_FILE\" 2>&1 &\n";
        ss << "INIT_PID=$!\n";
        ss << "echo \"$INIT_PID\" > \"$PID_FILE\"\n";
        ss << "log_step \"Guest init spawned with host PID=$INIT_PID\"\n";

        // Stream guest logcat inside container into the same boot log file in real time
        ss << "(\n";
        ss << "  sleep 2\n";
        ss << "  if [ -x \"$ROOTFS/system/bin/logcat\" ]; then\n";
        ss << "    log_step \"Attaching guest logcat stream...\"\n";
        ss << "    chroot \"$ROOTFS\" /system/bin/logcat -v threadtime >> \"$LOG_FILE\" 2>&1 &\n";
        ss << "    echo $! > \"$LOGCAT_PID_FILE\"\n";
        ss << "  else\n";
        ss << "    log_step \"WARN: guest /system/bin/logcat not executable\"\n";
        ss << "  fi\n";
        ss << ") &\n";
        ss << "wait \"$INIT_PID\"\n";
        ss << "EXIT_CODE=$?\n";
        ss << "log_step \"ERROR: Guest init exited with status=$EXIT_CODE\"\n";
        ss << "exit $EXIT_CODE\n";
    } else {
        const std::string proot_bin = config.native_lib_dir + "/libproot.so";
        const std::string proot_loader = config.native_lib_dir + "/libproot-loader.so";
        ss << "PROOT=\"" << proot_bin << "\"\n";
        ss << "export PROOT_TMP_DIR=\"$ROOTFS/tmp\"\n";
        ss << "export PROOT_LOADER=\"" << proot_loader << "\"\n";
        ss << "export PROOT_NO_SECCOMP=1\n";
        ss << "if [ ! -e \"$ROOTFS/system/bin/sh\" ] && [ ! -e \"$ROOTFS/system/bin/mksh\" ]; then\n";
        ss << "  log_step \"ERROR: Guest rootfs missing /system/bin/sh (dir contents: $(ls -la \"$ROOTFS\" 2>&1))\"\n";
        ss << "  exit 126\n";
        ss << "fi\n";
        ss << "chmod 0755 \"$ROOTFS/system/bin/sh\" \"$ROOTFS/system/bin/mksh\" \"$ROOTFS/system/bin/hypervm_binderd\" \"$ROOTFS/system/bin/servicemanager\" \"$ROOTFS/system/bin/hwservicemanager\" \"$ROOTFS/system/bin/vndservicemanager\" \"$ROOTFS/system/bin/surfaceflinger\" \"$ROOTFS/system/bin/app_process64\" 2>/dev/null || true\n";

        // Build selective /dev binds so $ROOTFS/dev/hypervm, $ROOTFS/dev/input, $ROOTFS/dev/socket stay intact
        // and host /dev/log/* does NOT flood boot logs with host app JIT lines.
        ss << "DEV_BINDS=\"\"\n";
        ss << "for devnode in null zero urandom random ashmem ptmx tty; do\n";
        ss << "  if [ -e \"/dev/$devnode\" ]; then\n";
        ss << "    touch \"$ROOTFS/dev/$devnode\" 2>/dev/null || true\n";
        ss << "    DEV_BINDS=\"$DEV_BINDS -b /dev/$devnode\"\n";
        ss << "  fi\n";
        ss << "done\n";

        // Parse BOOTCLASSPATH & SYSTEMSERVERCLASSPATH from init.environ.rc when present
        ss << "GUEST_BCP=\"\"\n";
        ss << "GUEST_SSCP=\"\"\n";
        ss << "if [ -f \"$ROOTFS/init.environ.rc\" ]; then\n";
        ss << "  GUEST_BCP=$(grep 'export BOOTCLASSPATH ' \"$ROOTFS/init.environ.rc\" | head -n1 | sed 's/.*export BOOTCLASSPATH //')\n";
        ss << "  GUEST_SSCP=$(grep 'export SYSTEMSERVERCLASSPATH ' \"$ROOTFS/init.environ.rc\" | head -n1 | sed 's/.*export SYSTEMSERVERCLASSPATH //')\n";
        ss << "fi\n";
        ss << "if [ -z \"$GUEST_BCP\" ]; then\n";
        ss << "  GUEST_BCP=\"/system/framework/core-oj.jar:/system/framework/core-libart.jar:/system/framework/framework.jar:/system/framework/ext.jar:/system/framework/telephony-common.jar:/system/framework/voip-common.jar:/system/framework/ims-common.jar:/system/framework/apache-xml.jar\"\n";
        ss << "fi\n";

        ss << "if [ -x \"$PROOT\" ]; then\n";
        ss << "  log_step \"Launching guest via proot ($PROOT, userspace binderd + shims, android EGL)...\"\n";
        ss << "  GUEST_SH=\"/system/bin/sh\"\n";
        ss << "  if [ ! -e \"$ROOTFS/system/bin/sh\" ]; then GUEST_SH=\"/system/bin/mksh\"; fi\n";
        ss << "  \"$PROOT\" -0 -r \"$ROOTFS\" $DEV_BINDS -b /proc -b /sys -w / "
           << "$GUEST_SH -c \"export ANDROID_ROOT=/system ANDROID_DATA=/data ANDROID_STORAGE=/storage "
           << "ANDROID_ASSETS=/system/app ASEC_MOUNTPOINT=/mnt/asec "
           << "BOOTCLASSPATH='$GUEST_BCP' SYSTEMSERVERCLASSPATH='$GUEST_SSCP' "
           << "PATH=/sbin:/system/bin:/system/xbin:/vendor/bin "
           << "LD_LIBRARY_PATH=/system/lib64:/system/lib64/vndk-28:/system/lib64/vndk-sp-28:/vendor/lib64:/vendor/lib64/hw:/system/lib64/hw:/apex/com.android.runtime/lib64:/apex/com.android.art/lib64; "
           << "if [ -x /system/bin/hypervm_binderd ]; then "
           << "echo '[GUEST] Starting hypervm_binderd (userspace /dev/binder,/dev/hwbinder,/dev/vndbinder)...'; "
           << "/system/bin/hypervm_binderd --daemon & BD_PID=\\$!; "
           << "I=0; while [ ! -e /dev/socket/hypervm_binder ] && [ \\$I -lt 30 ]; do sleep 0.1; I=\\$((I+1)); done; "
           << "else echo '[GUEST] WARN: /system/bin/hypervm_binderd missing'; fi; "
           << "if [ -f /system/lib64/libhypervm_shims.so ]; then export LD_PRELOAD=/system/lib64/libhypervm_shims.so; fi; "
           << "echo '[GUEST] Starting servicemanager, hwservicemanager, vndservicemanager...'; "
           << "/system/bin/servicemanager & SM_PID=\\$!; "
           << "/system/bin/hwservicemanager & HWSM_PID=\\$!; "
           << "/system/bin/vndservicemanager & VNDSM_PID=\\$!; "
           << "sleep 0.3; "
           << "echo '[GUEST] Broker check: SM='\\$(kill -0 \\$SM_PID 2>/dev/null && echo UP || echo DOWN)' HWSM='\\$(kill -0 \\$HWSM_PID 2>/dev/null && echo UP || echo DOWN); "
           << "for hal in /vendor/bin/hw/android.hardware.graphics.allocator@2.0-service /vendor/bin/hw/android.hardware.graphics.composer@2.1-service /system/bin/hw/android.hardware.graphics.allocator@2.0-service /system/bin/hw/android.hardware.graphics.composer@2.1-service; do "
           << "if [ -x \\$hal ]; then echo '[GUEST] Starting HAL '\\$hal; \\$hal & fi; "
           << "done; "
           << "echo '[GUEST] Starting surfaceflinger...'; /system/bin/surfaceflinger & SF_PID=\\$!; "
           << "sleep 0.3; "
           << "echo '[GUEST] Starting zygote (app_process64 + ANDROID_SOCKET_zygote)...'; "
           << "if [ -x /system/bin/hypervm_binderd ]; then "
           << "/system/bin/hypervm_binderd --exec-socket /dev/socket/zygote ANDROID_SOCKET_zygote -- /system/bin/app_process64 /system/bin --zygote --start-system-server & ZY_PID=\\$!; "
           << "else /system/bin/app_process64 /system/bin --zygote --start-system-server & ZY_PID=\\$!; fi; "
           << "(sleep 1; echo '[GUEST] Daemon status (1s): SF='\\$(kill -0 \\$SF_PID 2>/dev/null && echo UP || echo DOWN)' ZYGOTE='\\$(kill -0 \\$ZY_PID 2>/dev/null && echo UP || echo DOWN)) & "
           << "wait \\$ZY_PID; ZY_RC=\\$?; "
           << "echo '[GUEST] app_process64 exited with code='\\$ZY_RC; "
           << "wait\" "
           << ">> \"$LOG_FILE\" 2>&1 &\n";
        ss << "  INIT_PID=$!\n";
        ss << "  echo \"$INIT_PID\" > \"$PID_FILE\"\n";
        ss << "  log_step \"proot supervisor started PID=$INIT_PID\"\n";
        ss << "  wait \"$INIT_PID\"\n";
        ss << "  EXIT_CODE=$?\n";
        ss << "  log_step \"ERROR: proot exited with status=$EXIT_CODE\"\n";
        ss << "  exit $EXIT_CODE\n";
        ss << "else\n";
        ss << "  log_step \"ERROR: Host lacks root and proot binary ($PROOT) is missing\"\n";
        ss << "  exit 127\n";
        ss << "fi\n";
    }

    std::ofstream out(script_path, std::ios::trunc);
    if (!out.is_open()) {
        const int err = errno;
        LogDiagnostic("ERROR", "Failed writing boot script %s (errno=%d: %s)",
                      script_path.c_str(), err, std::strerror(err));
    } else {
        out << ss.str();
        out.close();
        chmod(script_path.c_str(), 0755);
    }
    return script_path;
}

bool VmEngine::StartVm(const VmLaunchConfig& config) {
    if (running_.load()) {
        StopVm();
    }

    active_config_ = config;
    unexpected_exit_.store(false);
    RotateAndPrepareLogFile(config.vm_id, config.rootfs_path);

    const bool has_root = CheckHostRoot();
    LogDiagnostic("INFO", "=== HyperVM Boot Session Start ===");
    LogDiagnostic("INFO", "vm_id=%s rootfs=%s host_root=%d cpu=%u ram_mb=%u res=%ux%u fps=%u",
                  config.vm_id.c_str(), config.rootfs_path.c_str(), has_root ? 1 : 0,
                  config.cpu_cores, config.ram_mb, config.width, config.height, config.fps);

    if (!PrepareGuestEnvironment(config)) {
        LogDiagnostic("ERROR", "PrepareGuestEnvironment failed — aborting VM launch");
        return false;
    }

    const std::string boot_script = BuildContainerBootScript(config, has_root);
    const std::string su_bin = FindSuBinary();

    pid_t pid = fork();
    if (pid < 0) {
        const int err = errno;
        LogDiagnostic("ERROR", "fork() failed starting VM (errno=%d: %s)", err, std::strerror(err));
        return false;
    }

    if (pid == 0) {
        // Redirect child stdout & stderr directly into active_log_path_
        if (!active_log_path_.empty()) {
            int log_fd = open(active_log_path_.c_str(), O_CREAT | O_WRONLY | O_APPEND, 0666);
            if (log_fd >= 0) {
                dup2(log_fd, STDOUT_FILENO);
                dup2(log_fd, STDERR_FILENO);
                close(log_fd);
            }
        }
        if (has_root) {
            if (!su_bin.empty()) {
                execl(su_bin.c_str(), "su", "-c", boot_script.c_str(), nullptr);
            } else if (access("/data/adb/magisk/magisk64", X_OK) == 0) {
                execl("/data/adb/magisk/magisk64", "magisk64", "su", "-c", boot_script.c_str(), nullptr);
            }
            execlp("su", "su", "-c", boot_script.c_str(), nullptr);
        } else {
            execlp("/system/bin/sh", "sh", boot_script.c_str(), nullptr);
        }
        _exit(127);
    }

    container_pid_.store(pid);
    running_.store(true);
    start_epoch_sec_ = EpochSeconds();
    graphics_.StartRenderLoop();

    LogDiagnostic("INFO", "Container supervisor forked PID=%d (log=%s)",
                  pid, active_log_path_.c_str());
    return true;
}

bool VmEngine::StopVm() {
    graphics_.StopRenderLoop();
    input_.Shutdown();

    if (!running_.exchange(false)) {
        return true;
    }

    LogDiagnostic("INFO", "Stopping HyperVM container...");

    const std::string& r = active_config_.rootfs_path;
    const std::string pid_file = r + "/tmp/hypervm_init.pid";
    const std::string logcat_pid_file = r + "/tmp/hypervm_logcat.pid";

    std::ifstream pf(pid_file);
    pid_t inner_pid = -1;
    if (pf.is_open()) pf >> inner_pid;

    std::ifstream lpf(logcat_pid_file);
    pid_t logcat_pid = -1;
    if (lpf.is_open()) lpf >> logcat_pid;

    if (CheckHostRoot()) {
        std::ostringstream cleanup;
        if (logcat_pid > 0) {
            cleanup << "kill -9 " << logcat_pid << " 2>/dev/null || true; ";
        }
        if (inner_pid > 0) {
            cleanup << "kill -9 " << inner_pid << " 2>/dev/null || true; ";
        }
        cleanup << "swapoff \"" << r << "/data/hypervm_swap.img\" 2>/dev/null || true; ";
        cleanup << "umount -l \"" << r << "/dev/pts\" 2>/dev/null || true; ";
        cleanup << "umount -l \"" << r << "/proc\" 2>/dev/null || true; ";
        cleanup << "umount -l \"" << r << "/sys\" 2>/dev/null || true; ";
        ExecuteRootCommand(cleanup.str());
    }

    pid_t host_pid = container_pid_.exchange(-1);
    if (host_pid > 0) {
        kill(host_pid, SIGTERM);
        int status = 0;
        waitpid(host_pid, &status, WNOHANG);
    }
    LogDiagnostic("INFO", "HyperVM stopped cleanly.");
    return true;
}

bool VmEngine::SetGuestRootEnabled(bool enabled) {
    active_config_.root_enabled = enabled;
    const std::string prop_path = active_config_.rootfs_path + "/data/local/hypervm_runtime.prop";
    std::ofstream out(prop_path, std::ios::app);
    if (out.is_open()) {
        out << "persist.hypervm.root=" << (enabled ? "1" : "0") << "\n";
        out.close();
    }
    if (running_.load() && CheckHostRoot()) {
        std::ostringstream cmd;
        cmd << "chroot \"" << active_config_.rootfs_path << "\" /system/bin/setprop persist.hypervm.root "
            << (enabled ? "1" : "0");
        return ExecuteRootCommand(cmd.str());
    }
    return true;
}

bool VmEngine::PushFileToGuest(const std::string& host_file, const std::string& guest_rel_dest) {
    if (active_config_.rootfs_path.empty()) return false;
    const std::string dst = active_config_.rootfs_path + "/" + guest_rel_dest;
    int err = 0;
    if (!CopyFileBinary(host_file, dst, 0644, &err)) {
        LogDiagnostic("ERROR", "PushFileToGuest failed %s -> %s (errno=%d: %s)",
                      host_file.c_str(), dst.c_str(), err, std::strerror(err));
        return false;
    }
    return true;
}

bool VmEngine::InstallApkInGuest(const std::string& host_apk_path) {
    if (active_config_.rootfs_path.empty()) return false;
    const std::string staged_rel = "data/local/tmp/hypervm_install.apk";
    const std::string staged_abs = active_config_.rootfs_path + "/" + staged_rel;
    int err = 0;
    if (!CopyFileBinary(host_apk_path, staged_abs, 0644, &err)) {
        LogDiagnostic("ERROR", "InstallApkInGuest stage copy failed (errno=%d: %s)",
                      err, std::strerror(err));
        return false;
    }

    if (running_.load() && CheckHostRoot()) {
        std::ostringstream cmd;
        cmd << "chroot \"" << active_config_.rootfs_path
            << "\" /system/bin/pm install -r -d /" << staged_rel;
        return ExecuteRootCommand(cmd.str());
    }
    return true;
}

bool VmEngine::CaptureScreenshot(const std::string& out_ppm_path, uint32_t* w, uint32_t* h) {
    return graphics_.CaptureFrameRgba(out_ppm_path, w, h);
}

VmRuntimeStats VmEngine::GetStats() {
    if (running_.load()) {
        const pid_t pid = container_pid_.load();
        if (pid > 0) {
            int status = 0;
            const pid_t exited = waitpid(pid, &status, WNOHANG);
            if (exited == pid) {
                running_.store(false);
                unexpected_exit_.store(true);
                container_pid_.store(-1);
                if (WIFEXITED(status)) {
                    LogDiagnostic("ERROR", "Container process PID=%d exited unexpectedly (code=%d)",
                                  pid, WEXITSTATUS(status));
                } else if (WIFSIGNALED(status)) {
                    LogDiagnostic("ERROR", "Container process PID=%d killed by signal=%d",
                                  pid, WTERMSIG(status));
                }
            }
        }
    }

    VmRuntimeStats stats{};
    stats.running = running_.load();
    stats.rooted_host = CheckHostRoot();
    stats.container_pid = container_pid_.load();
    stats.frame_seq = graphics_.CurrentFrameSeq();
    stats.uptime_sec = stats.running ? (EpochSeconds() - start_epoch_sec_) : 0;
    stats.unexpected_exit = unexpected_exit_.load();
    return stats;
}

} // namespace hypervm
