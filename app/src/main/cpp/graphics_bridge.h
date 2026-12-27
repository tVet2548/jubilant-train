#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <android/native_window.h>

#include "hypervm_shm.h"

namespace hypervm {

class GraphicsBridge {
public:
    GraphicsBridge();
    ~GraphicsBridge();

    bool InitializeShm(const std::string& shm_path, uint32_t width, uint32_t height);
    void AttachWindow(ANativeWindow* window);
    void DetachWindow();
    void SetTargetFps(uint32_t fps);
    void StartRenderLoop();
    void StopRenderLoop();

    bool CaptureFramePng(const std::string& output_png, uint32_t* out_w, uint32_t* out_h);
    uint64_t CurrentFrameSeq() const;

private:
    void RenderLoop();
    void RenderBootProgressOverlay(uint32_t* pixels, uint32_t width, uint32_t height, uint64_t tick);

    mutable std::mutex framebuffer_mutex_;
    std::string shm_path_;
    int shm_fd_ = -1;
    uint8_t* shm_base_ = nullptr;
    size_t shm_size_ = 0;

    uint32_t target_width_ = 720;
    uint32_t target_height_ = 1440;
    std::atomic<uint32_t> target_fps_{60};

    std::mutex window_mutex_;
    ANativeWindow* window_ = nullptr;

    std::atomic<bool> running_{false};
    std::thread render_thread_;
};

} // namespace hypervm
