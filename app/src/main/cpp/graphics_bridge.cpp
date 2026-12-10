#include "graphics_bridge.h"

#include <algorithm>
#include <android/log.h>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <linux/ashmem.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>

#define LOG_TAG "HyperVM-Graphics"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace hypervm {

GraphicsBridge::GraphicsBridge() = default;

GraphicsBridge::~GraphicsBridge() {
    StopRenderLoop();
    DetachWindow();
    if (shm_base_ != nullptr && shm_base_ != MAP_FAILED) {
        munmap(shm_base_, shm_size_);
        shm_base_ = nullptr;
    }
    if (shm_fd_ >= 0) {
        close(shm_fd_);
        shm_fd_ = -1;
    }
}

bool GraphicsBridge::InitializeShm(const std::string& shm_path, uint32_t width, uint32_t height) {
    StopRenderLoop();

    if (shm_base_ != nullptr && shm_base_ != MAP_FAILED) {
        munmap(shm_base_, shm_size_);
        shm_base_ = nullptr;
    }
    if (shm_fd_ >= 0) {
        close(shm_fd_);
        shm_fd_ = -1;
    }

    target_width_ = (width > kMaxFrameWidth) ? kMaxFrameWidth : width;
    target_height_ = (height > kMaxFrameHeight) ? kMaxFrameHeight : height;
    shm_path_ = shm_path;
    shm_size_ = kFrameHeaderSize +
                static_cast<size_t>(target_width_) * target_height_ * kBytesPerPixel;

    struct stat shm_st {};
    if (lstat(shm_path.c_str(), &shm_st) == 0 && S_ISLNK(shm_st.st_mode)) {
        LOGE("Refusing symlink shm path %s", shm_path.c_str());
        errno = ELOOP;
        return false;
    }

    // Create file-backed shared framebuffer inside rootfs /data/hypervm/fb0.shm
    // so both Host and Guest container processes can mmap it with zero binder overhead,
    // and fall back to /dev/ashmem if path creation fails.
    shm_fd_ = open(shm_path.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0666);
    if (shm_fd_ >= 0) {
        fchmod(shm_fd_, 0666);
        if (ftruncate(shm_fd_, static_cast<off_t>(shm_size_)) != 0) {
            LOGE("ftruncate failed on %s", shm_path.c_str());
            close(shm_fd_);
            shm_fd_ = -1;
        }
    }

    if (shm_fd_ < 0) {
        shm_fd_ = open("/dev/ashmem", O_RDWR | O_CLOEXEC);
        if (shm_fd_ >= 0) {
            ioctl(shm_fd_, ASHMEM_SET_NAME, "hypervm_fb0");
            ioctl(shm_fd_, ASHMEM_SET_SIZE, shm_size_);
        }
    }

    if (shm_fd_ < 0) {
        LOGE("Unable to open shared framebuffer memory");
        return false;
    }

    void* mapped = mmap(nullptr, shm_size_, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd_, 0);
    if (mapped == MAP_FAILED) {
        LOGE("mmap failed for framebuffer");
        close(shm_fd_);
        shm_fd_ = -1;
        return false;
    }

    shm_base_ = static_cast<uint8_t*>(mapped);
    auto* hdr = reinterpret_cast<HyperVmFrameHeader*>(shm_base_);
    std::memset(hdr, 0, sizeof(HyperVmFrameHeader));
    hdr->magic = kFrameShmMagic;
    hdr->version = 1;
    hdr->width = target_width_;
    hdr->height = target_height_;
    hdr->stride_pixels = target_width_;
    hdr->format = 1; // RGBA_8888
    hdr->frame_seq = 0;
    hdr->guest_ready = 0;

    LOGI("Initialized shared framebuffer %ux%u (%zu bytes) at %s",
         target_width_, target_height_, shm_size_, shm_path.c_str());
    return true;
}

void GraphicsBridge::AttachWindow(ANativeWindow* window) {
    std::lock_guard<std::mutex> lock(window_mutex_);
    if (window_ != nullptr) {
        ANativeWindow_release(window_);
        window_ = nullptr;
    }
    if (window != nullptr) {
        window_ = window;
        ANativeWindow_acquire(window_);
        ANativeWindow_setBuffersGeometry(
            window_,
            static_cast<int32_t>(target_width_),
            static_cast<int32_t>(target_height_),
            WINDOW_FORMAT_RGBA_8888
        );
        LOGI("Attached ANativeWindow (%ux%u)", target_width_, target_height_);
    }
}

void GraphicsBridge::DetachWindow() {
    std::lock_guard<std::mutex> lock(window_mutex_);
    if (window_ != nullptr) {
        ANativeWindow_release(window_);
        window_ = nullptr;
        LOGI("Detached ANativeWindow");
    }
}

void GraphicsBridge::SetTargetFps(uint32_t fps) {
    target_fps_.store(fps == 30 ? 30 : 60, std::memory_order_relaxed);
}

void GraphicsBridge::StartRenderLoop() {
    if (running_.exchange(true)) {
        return;
    }
    render_thread_ = std::thread(&GraphicsBridge::RenderLoop, this);
}

void GraphicsBridge::StopRenderLoop() {
    if (!running_.exchange(false)) {
        return;
    }
    if (render_thread_.joinable()) {
        render_thread_.join();
    }
}

uint64_t GraphicsBridge::CurrentFrameSeq() const {
    if (!shm_base_) return 0;
    const auto* hdr = reinterpret_cast<const HyperVmFrameHeader*>(shm_base_);
    return hdr->frame_seq;
}

void GraphicsBridge::RenderBootProgressOverlay(
    uint32_t* pixels, uint32_t width, uint32_t height, uint64_t tick
) {
    // Deep obsidian HyperOS gradient background while guest initializes
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t grad = static_cast<uint8_t>((y * 14) / (height > 0 ? height : 1));
        const uint32_t bg = (0xFFu << 24) | (static_cast<uint32_t>(16 + grad) << 16)
                          | (static_cast<uint32_t>(11 + (grad / 2)) << 8)
                          | static_cast<uint32_t>(8 + (grad / 3));
        uint32_t* row = pixels + static_cast<size_t>(y) * width;
        for (uint32_t x = 0; x < width; ++x) {
            row[x] = bg;
        }
    }

    // Subtle lower-center HyperOS activity indicator bar (the Compose HUD shows rich text/emblem on top)
    const uint32_t bar_w = (width * 45) / 100;
    const uint32_t bar_h = 6;
    const uint32_t bar_x0 = (width - bar_w) / 2;
    const uint32_t bar_y0 = (height * 68) / 100;
    const uint32_t segment = 72;
    const uint32_t pulse_pos = static_cast<uint32_t>((tick * 10) % (bar_w + segment));

    for (uint32_t y = bar_y0; y < bar_y0 + bar_h && y < height; ++y) {
        uint32_t* row = pixels + static_cast<size_t>(y) * width;
        for (uint32_t x = bar_x0; x < bar_x0 + bar_w && x < width; ++x) {
            const uint32_t rel = x - bar_x0;
            const bool active = (rel + segment >= pulse_pos) && (rel <= pulse_pos);
            row[x] = active ? 0xFFFF6229u : 0xFF28241Eu;
        }
    }
}

void GraphicsBridge::RenderLoop() {
    uint64_t boot_tick = 0;
    while (running_.load(std::memory_order_relaxed)) {
        const auto frame_start = std::chrono::steady_clock::now();
        const uint32_t fps = target_fps_.load(std::memory_order_relaxed);
        const auto frame_period = std::chrono::microseconds(1000000 / fps);

        {
            std::lock_guard<std::mutex> lock(window_mutex_);
            if (window_ != nullptr && shm_base_ != nullptr) {
                auto* hdr = reinterpret_cast<HyperVmFrameHeader*>(shm_base_);
                const bool guest_ready = (hdr->magic == kFrameShmMagic && hdr->guest_ready == 1);

                ANativeWindow_Buffer buffer{};
                if (ANativeWindow_lock(window_, &buffer, nullptr) == 0) {
                    auto* dst = static_cast<uint32_t*>(buffer.bits);
                    const uint32_t copy_w = std::min<uint32_t>(
                        static_cast<uint32_t>(buffer.width), hdr->width
                    );
                    const uint32_t copy_h = std::min<uint32_t>(
                        static_cast<uint32_t>(buffer.height), hdr->height
                    );

                    if (guest_ready) {
                        const auto* src = reinterpret_cast<const uint32_t*>(
                            shm_base_ + kFrameHeaderSize
                        );
                        for (uint32_t y = 0; y < copy_h; ++y) {
                            std::memcpy(
                                dst + static_cast<size_t>(y) * buffer.stride,
                                src + static_cast<size_t>(y) * hdr->stride_pixels,
                                copy_w * kBytesPerPixel
                            );
                        }
                        last_posted_seq_ = hdr->frame_seq;
                    } else {
                        RenderBootProgressOverlay(
                            dst,
                            static_cast<uint32_t>(buffer.stride),
                            static_cast<uint32_t>(buffer.height),
                            boot_tick++
                        );
                    }
                    ANativeWindow_unlockAndPost(window_);
                }
            }
        }

        const auto elapsed = std::chrono::steady_clock::now() - frame_start;
        if (elapsed < frame_period) {
            std::this_thread::sleep_for(frame_period - elapsed);
        }
    }
}

bool GraphicsBridge::CaptureFrameRgba(
    const std::string& output_ppm, uint32_t* out_w, uint32_t* out_h
) {
    if (!shm_base_) return false;
    const auto* hdr = reinterpret_cast<const HyperVmFrameHeader*>(shm_base_);
    if (hdr->magic != kFrameShmMagic || hdr->width == 0 || hdr->height == 0) {
        return false;
    }

    if (out_w) *out_w = hdr->width;
    if (out_h) *out_h = hdr->height;

    struct stat ppm_st {};
    if (lstat(output_ppm.c_str(), &ppm_st) == 0 && S_ISLNK(ppm_st.st_mode)) {
        LOGE("Refusing symlink screenshot path %s", output_ppm.c_str());
        return false;
    }

    int out_fd = open(output_ppm.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (out_fd < 0) return false;
    FILE* out = fdopen(out_fd, "wb");
    if (!out) {
        close(out_fd);
        return false;
    }

    std::fprintf(out, "P6\n%u %u\n255\n", hdr->width, hdr->height);
    const uint8_t* src = shm_base_ + kFrameHeaderSize;
    for (uint32_t y = 0; y < hdr->height; ++y) {
        const uint8_t* row = src + static_cast<size_t>(y) * hdr->stride_pixels * 4;
        for (uint32_t x = 0; x < hdr->width; ++x) {
            std::fwrite(row + x * 4, 1, 3, out); // RGB
        }
    }
    std::fclose(out);
    return true;
}

} // namespace hypervm
