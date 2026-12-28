#include <unistd.h>
#include <grp.h>
#include "vm_engine.h"
#include <chrono>
#include <iostream>
#include <thread>
int main() {
    if (setgroups(0, nullptr) || setgid(1000) || setuid(1000)) return 11;
    using namespace std::chrono_literals;
    hypervm::VmLaunchConfig config;
    config.vm_id = "vm_0123abcd";
    config.rootfs_path = "/data/HyperVM/vms/vm_0123abcd";
    config.native_lib_dir = "/data/native";
    config.cpu_cores = 4;
    config.share_wifi = false;
    hypervm::VmEngine vm;
    if (!vm.StartVm(config)) {
        std::cerr << vm.ReadLatestLogTail();
        return 1;
    }
    bool firstFrame = false, afterBoot = false;
    bool booted = false;
    size_t reported = 0;
    for (unsigned i = 0; i < 420; ++i) {
        const auto status = vm.GetStats();
        const std::string log = vm.ReadLatestLogTail(1000000);
        if (log.size() > reported) std::cout << log.substr(reported) << std::flush;
        reported = log.size();
        booted = log.find("Android reported sys.boot_completed=1") != std::string::npos;
        if (status.frame_seq) {
            if (!firstFrame) firstFrame = vm.CaptureScreenshot("/data/first-frame.png", nullptr, nullptr);
            if (booted && !afterBoot) afterBoot = vm.CaptureScreenshot("/data/after-boot.png", nullptr, nullptr);
        }
        if (!status.running || afterBoot) break;
        std::this_thread::sleep_for(1s);
    }
    vm.StopVm();
    return afterBoot ? 0 : 2;
}
