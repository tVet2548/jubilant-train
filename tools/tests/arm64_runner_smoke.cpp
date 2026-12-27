#include "graphics_bridge.h"

#include <cassert>
#include <cstdlib>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

void TestEglWindow();

static int RunGuest(char* proot, char* loader, char* root) {
    const pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        setenv("PROOT_LOADER", loader, 1);
        setenv("PROOT_TMP_DIR", root, 1);
        setenv("PROOT_NO_SECCOMP", "1", 1);
        setenv("HYPERVM_STRICT_SANDBOX", "1", 1);
        execl(proot, proot, "--kill-on-exit", "-0", "-r", root, "-w", "/",
              "/system/bin/hypervm-smoke", "check-display", nullptr);
        _exit(127);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status));
    return WEXITSTATUS(status);
}

int main(int argc, char** argv) {
    assert(argc == 4);
    TestEglWindow();
    const std::string root = argv[3];
    const std::string capture = root + "/capture.png";
    hypervm::GraphicsBridge graphics;
    assert(graphics.InitializeShm(root + "/data/hypervm/fb0.shm", 2, 2));
    assert(!graphics.CaptureFramePng(capture, nullptr, nullptr));
    char missing[] = "/hypervm-smoke-no-such-loader";
    assert(RunGuest(argv[1], missing, argv[3]) != 0);
    assert(RunGuest(argv[1], argv[2], argv[3]) == 0);
    assert(graphics.CurrentFrameSeq() == 1);
    uint32_t width = 0, height = 0;
    assert(graphics.CaptureFramePng(capture, &width, &height));
    assert(width == 2 && height == 2);
    // A second capture may not overwrite or truncate an existing file.
    assert(!graphics.CaptureFramePng(capture, nullptr, nullptr));
}
