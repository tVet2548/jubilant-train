#include "vm_engine.h"

#include <android/log.h>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <sched.h>
#include <signal.h>
#include <sstream>
#include <sys/stat.h>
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

void EnsureDir(const std::string& path, mode_t mode) {
    mkdir(path.c_str(), mode);
    chmod(path.c_str(), mode);
}

bool CopyFileBinary(const std::string& src, const std::string& dst, mode_t mode) {
    std::ifstream in(src, std::ios::binary);
    if (!in.is_open()) return false;
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out << in.rdbuf();
    out.close();
    chmod(dst.c_str(), mode);
    return true;
}

} // namespace

VmEngine::VmEngine() = default;

VmEngine::~VmEngine() {
    StopVm();
}

bool VmEngine::CheckHostRoot() const {
    const char* su_paths[] = {
        "/system/bin/su",
        "/system/xbin/su",
        "/sbin/su",
        "/debug_ramdisk/su",
        "/data/adb/magisk/magisk64",
    };
    for (const char* p : su_paths) {
        if (access(p, X_OK) == 0) {
            return true;
        }
    }
    return false;
}

bool VmEngine::ExecuteRootCommand(const std::string& shell_cmd) const {
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        execlp("su", "su", "-c", shell_cmd.c_str(), nullptr);
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

bool VmEngine::DeployVirtualHals(const VmLaunchConfig& config) {
    const std::string hwc_src = config.native_lib_dir + "/hwcomposer.virtual.so";
    const std::string gralloc_src = config.native_lib_dir + "/gralloc.virtual.so";

    const std::string hw_dirs[] = {
        config.rootfs_path + "/vendor/lib64/hw",
        config.rootfs_path + "/system/lib64/hw",
    };

    for (const auto& dir : hw_dirs) {
        EnsureDir(config.rootfs_path + "/vendor", 0755);
        EnsureDir(config.rootfs_path + "/vendor/lib64", 0755);
        EnsureDir(config.rootfs_path + "/system/lib64", 0755);
        EnsureDir(dir, 0755);
        CopyFileBinary(hwc_src, dir + "/hwcomposer.virtual.so", 0644);
        CopyFileBinary(gralloc_src, dir + "/gralloc.virtual.so", 0644);
    }
    return true;
}

bool VmEngine::PrepareGuestEnvironment(const VmLaunchConfig& config) {
    const std::string& r = config.rootfs_path;
    EnsureDir(r + "/dev", 0755);
    EnsureDir(r + "/dev/hypervm", 0777);
    EnsureDir(r + "/dev/input", 0755);
    EnsureDir(r + "/proc", 0555);
    EnsureDir(r + "/sys", 0555);
    EnsureDir(r + "/data", 0771);
    EnsureDir(r + "/data/local", 0751);
    EnsureDir(r + "/data/local/tmp", 0771);
    EnsureDir(r + "/storage", 0755);
    EnsureDir(r + "/storage/emulated", 0755);
    EnsureDir(r + "/storage/emulated/0", 0775);
    EnsureDir(r + "/storage/emulated/0/Download", 0775);
    EnsureDir(r + "/tmp", 0777);

    DeployVirtualHals(config);

    // Write runtime hypervm guest settings prop override
    const std::string runtime_prop = r + "/data/local/hypervm_runtime.prop";
    std::ofstream prop_out(runtime_prop, std::ios::trunc);
    if (prop_out.is_open()) {
        prop_out << "persist.hypervm.root=" << (config.root_enabled ? "1" : "0") << "\n";
        prop_out << "ro.product.model=" << config.spoof_model << "\n";
        prop_out << "ro.sf.lcd_density=" << (config.width >= 1440 ? "560" : "320") << "\n";
        prop_out << "persist.hypervm.fps=" << config.fps << "\n";
        prop_out << "persist.hypervm.ram_mb=" << config.ram_mb << "\n";
        prop_out << "persist.hypervm.cam=" << (config.share_camera ? "1" : "0") << "\n";
        prop_out << "persist.hypervm.mic=" << (config.share_mic ? "1" : "0") << "\n";
        prop_out << "persist.hypervm.gps=" << (config.share_gps ? "1" : "0") << "\n";
        prop_out << "persist.hypervm.clipboard=" << (config.share_clipboard ? "1" : "0") << "\n";
        prop_out.close();
        chmod(runtime_prop.c_str(), 0644);
    }

    // Initialize shared framebuffer and virtual input node
    const std::string shm_file = r + "/dev/hypervm/fb0.shm";
    if (!graphics_.InitializeShm(shm_file, config.width, config.height)) {
        return false;
    }
    graphics_.SetTargetFps(config.fps);

    const std::string input_node = r + "/dev/input/event0";
    input_.Initialize(input_node, config.width, config.height);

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
    ss << "PID_FILE=\"$ROOTFS/tmp/hypervm_init.pid\"\n";

    if (use_root) {
        ss << "setenforce 0 2>/dev/null || true\n";
        // Mount proc, sys, devpts, and isolate binder/ashmem devices cleanly into container
        ss << "mount -t proc proc \"$ROOTFS/proc\" 2>/dev/null || true\n";
        ss << "mount -t sysfs sysfs \"$ROOTFS/sys\" 2>/dev/null || true\n";
        ss << "mkdir -p \"$ROOTFS/dev/pts\"\n";
        ss << "mount -t devpts devpts \"$ROOTFS/dev/pts\" 2>/dev/null || true\n";
        ss << "for devnode in null zero urandom random ashmem binder hwbinder vndbinder; do\n";
        ss << "  if [ -e \"/dev/$devnode\" ]; then\n";
        ss << "    touch \"$ROOTFS/dev/$devnode\"\n";
        ss << "    mount --bind \"/dev/$devnode\" \"$ROOTFS/dev/$devnode\" 2>/dev/null || true\n";
        ss << "  fi\n";
        ss << "done\n";

        // Optional anti-lag swapfile inside VM storage
        if (config.anti_lag_swap) {
            ss << "if [ ! -f \"$ROOTFS/data/hypervm_swap.img\" ]; then\n";
            ss << "  dd if=/dev/zero of=\"$ROOTFS/data/hypervm_swap.img\" bs=1M count=512 2>/dev/null || true\n";
            ss << "  mkswap \"$ROOTFS/data/hypervm_swap.img\" 2>/dev/null || true\n";
            ss << "fi\n";
            ss << "swapon \"$ROOTFS/data/hypervm_swap.img\" 2>/dev/null || true\n";
        }

        // Launch guest /init inside isolated mount/pid/uts/ipc namespaces via unshare + chroot
        ss << "INIT_BIN=\"/init\"\n";
        ss << "if [ ! -x \"$ROOTFS/init\" ] && [ -x \"$ROOTFS/system/bin/init\" ]; then INIT_BIN=\"/system/bin/init\"; fi\n";
        ss << "taskset " << cpu_mask << " unshare --mount --pid --uts --ipc --fork "
           << "chroot \"$ROOTFS\" \"$INIT_BIN\" &\n";
        ss << "echo $! > \"$PID_FILE\"\n";
    } else {
        // Non-root fallback via bundled proot binary if available
        const std::string proot_bin = config.native_lib_dir + "/libproot.so";
        ss << "PROOT=\"" << proot_bin << "\"\n";
        ss << "if [ -x \"$PROOT\" ]; then\n";
        ss << "  \"$PROOT\" -0 -r \"$ROOTFS\" -b /dev -b /proc -b /sys -w / /system/bin/sh -c "
           << "\"/system/bin/servicemanager & /system/bin/surfaceflinger & /system/bin/app_process64 /system/bin --zygote\" &\n";
        ss << "  echo $! > \"$PID_FILE\"\n";
        ss << "else\n";
        ss << "  echo 'HyperVM: Host lacks root and proot binary; entering sandbox simulation mode' >&2\n";
        ss << "fi\n";
    }

    std::ofstream out(script_path, std::ios::trunc);
    out << ss.str();
    out.close();
    chmod(script_path.c_str(), 0755);
    return script_path;
}

bool VmEngine::StartVm(const VmLaunchConfig& config) {
    if (running_.load()) {
        StopVm();
    }

    active_config_ = config;
    if (!PrepareGuestEnvironment(config)) {
        LOGE("Failed preparing guest environment");
        return false;
    }

    const bool has_root = CheckHostRoot();
    const std::string boot_script = BuildContainerBootScript(config, has_root);

    pid_t pid = fork();
    if (pid < 0) {
        LOGE("fork() failed starting VM");
        return false;
    }

    if (pid == 0) {
        if (has_root) {
            execlp("su", "su", "-c", boot_script.c_str(), nullptr);
        } else {
            // Unprivileged namespace attempt before falling back to script
            unshare(CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWUTS);
            execlp("/system/bin/sh", "sh", boot_script.c_str(), nullptr);
        }
        _exit(127);
    }

    container_pid_.store(pid);
    running_.store(true);
    start_epoch_sec_ = EpochSeconds();
    graphics_.StartRenderLoop();

    LOGI("Started HyperVM (%s) pid=%d root=%d %ux%u@%ufps",
         config.vm_id.c_str(), pid, has_root ? 1 : 0,
         config.width, config.height, config.fps);
    return true;
}

bool VmEngine::StopVm() {
    graphics_.StopRenderLoop();
    input_.Shutdown();

    if (!running_.exchange(false)) {
        return true;
    }

    const std::string& r = active_config_.rootfs_path;
    const std::string pid_file = r + "/tmp/hypervm_init.pid";
    std::ifstream pf(pid_file);
    pid_t inner_pid = -1;
    if (pf.is_open()) {
        pf >> inner_pid;
    }

    if (CheckHostRoot()) {
        std::ostringstream cleanup;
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
    return CopyFileBinary(host_file, dst, 0644);
}

bool VmEngine::InstallApkInGuest(const std::string& host_apk_path) {
    if (active_config_.rootfs_path.empty()) return false;
    const std::string staged_rel = "data/local/tmp/hypervm_install.apk";
    const std::string staged_abs = active_config_.rootfs_path + "/" + staged_rel;
    if (!CopyFileBinary(host_apk_path, staged_abs, 0644)) {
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

VmRuntimeStats VmEngine::GetStats() const {
    VmRuntimeStats stats{};
    stats.running = running_.load();
    stats.rooted_host = CheckHostRoot();
    stats.container_pid = container_pid_.load();
    stats.frame_seq = graphics_.CurrentFrameSeq();
    stats.uptime_sec = stats.running ? (EpochSeconds() - start_epoch_sec_) : 0;
    return stats;
}

} // namespace hypervm
