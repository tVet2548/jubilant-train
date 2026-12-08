#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <sys/types.h>

#include "graphics_bridge.h"
#include "input_bridge.h"

namespace hypervm {

struct VmLaunchConfig {
    std::string vm_id;
    std::string rootfs_path;
    std::string logs_dir;
    std::string native_lib_dir;
    uint32_t cpu_cores = 4;
    uint32_t ram_mb = 2048;
    bool anti_lag_swap = true;
    uint32_t width = 720;
    uint32_t height = 1440;
    uint32_t fps = 60;
    bool root_enabled = false;
    std::string spoof_model = "MI 14 Pro";
    bool share_wifi = true;
    bool share_camera = true;
    bool share_mic = true;
    bool share_gps = true;
    bool share_clipboard = true;
};

struct VmRuntimeStats {
    bool running;
    bool rooted_host;
    pid_t container_pid;
    uint64_t frame_seq;
    uint64_t uptime_sec;
    bool unexpected_exit;
};

class VmEngine {
public:
    VmEngine();
    ~VmEngine();

    bool CheckHostRoot() const;
    bool StartVm(const VmLaunchConfig& config);
    bool StopVm();

    bool SetGuestRootEnabled(bool enabled);
    bool PushFileToGuest(const std::string& host_file, const std::string& guest_rel_dest);
    bool InstallApkInGuest(const std::string& host_apk_path);
    bool CaptureScreenshot(const std::string& out_ppm_path, uint32_t* w, uint32_t* h);

    std::string GetLatestLogPath() const;
    std::string ReadLatestLogTail(size_t max_bytes = 131072) const;

    GraphicsBridge& Graphics() { return graphics_; }
    InputBridge& Input() { return input_; }
    VmRuntimeStats GetStats();

private:
    bool PrepareGuestEnvironment(const VmLaunchConfig& config);
    bool DeployVirtualHals(const VmLaunchConfig& config);
    std::string BuildContainerBootScript(const VmLaunchConfig& config, bool use_root);
    bool ExecuteRootCommand(const std::string& shell_cmd) const;

    void RotateAndPrepareLogFile(const std::string& vm_id, const std::string& rootfs_path, const std::string& logs_dir);
    void LogDiagnostic(const char* level, const char* fmt, ...) const;

    VmLaunchConfig active_config_;
    std::atomic<bool> running_{false};
    std::atomic<bool> unexpected_exit_{false};
    std::atomic<pid_t> container_pid_{-1};
    uint64_t start_epoch_sec_ = 0;

    mutable std::mutex log_mutex_;
    std::string active_log_path_;

    GraphicsBridge graphics_;
    InputBridge input_;
};

} // namespace hypervm
