#include "graphics_bridge.h"

#include <algorithm>
#include <android/log.h>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <cstdio>
#include <vector>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <zlib.h>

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
    std::scoped_lock lock(framebuffer_mutex_, window_mutex_);
    if (width == 0 || height == 0) {
        errno = EINVAL;
        return false;
    }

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

    // The guest opens the same file by path, so a private fallback mapping cannot work.
    shm_fd_ = open(shm_path.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0666);
    if (shm_fd_ < 0) {
        LOGE("Unable to open shared framebuffer memory");
        return false;
    }
    struct stat file_stat {};
    if (fstat(shm_fd_, &file_stat) != 0 || !S_ISREG(file_stat.st_mode) ||
        ftruncate(shm_fd_, static_cast<off_t>(shm_size_)) != 0) {
        LOGE("Unable to size shared framebuffer %s", shm_path.c_str());
        close(shm_fd_);
        shm_fd_ = -1;
        return false;
    }
    fchmod(shm_fd_, 0666);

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

    if (window_) {
        ANativeWindow_setBuffersGeometry(window_, static_cast<int32_t>(target_width_),
                                         static_cast<int32_t>(target_height_), WINDOW_FORMAT_RGBA_8888);
    }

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
    std::lock_guard<std::mutex> lock(framebuffer_mutex_);
    if (!shm_base_) return 0;
    return PublishedFrameSequence(*reinterpret_cast<const HyperVmFrameHeader*>(shm_base_));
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


                SharedFrameLock frame_lock(*hdr);
                ANativeWindow_Buffer buffer{};
                if (frame_lock && ANativeWindow_lock(window_, &buffer, nullptr) == 0) {
                    auto* dst = static_cast<uint32_t*>(buffer.bits);
                    if (HasFramebufferLayout(*hdr, shm_size_) &&
                        hdr->guest_ready == 1 && PublishedFrameSequence(*hdr) != 0) {
                        const auto* src = reinterpret_cast<const uint32_t*>(shm_base_ + kFrameHeaderSize);
                        const uint32_t copy_w = std::min<uint32_t>(buffer.width, hdr->width);
                        const uint32_t copy_h = std::min<uint32_t>(buffer.height, hdr->height);
                        for (uint32_t y = 0; y < copy_h; ++y) {
                            std::memcpy(dst + static_cast<size_t>(y) * buffer.stride,
                                        src + static_cast<size_t>(y) * hdr->stride_pixels,
                                        copy_w * kBytesPerPixel);
                        }
                    } else {
                        RenderBootProgressOverlay(dst, static_cast<uint32_t>(buffer.stride),
                                                  static_cast<uint32_t>(buffer.height), boot_tick++);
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

namespace {

void WritePngUint32(uint8_t* out, uint32_t value) {
    out[0] = static_cast<uint8_t>(value >> 24);
    out[1] = static_cast<uint8_t>(value >> 16);
    out[2] = static_cast<uint8_t>(value >> 8);
    out[3] = static_cast<uint8_t>(value);
}

bool WritePngChunk(FILE* file, const char* type, const uint8_t* payload, uint32_t size) {
    uint8_t size_bytes[4];
    WritePngUint32(size_bytes, size);
    uLong crc = crc32(0, reinterpret_cast<const Bytef*>(type), 4);
    if (size) crc = crc32(crc, payload, size);
    uint8_t crc_bytes[4];
    WritePngUint32(crc_bytes, static_cast<uint32_t>(crc));
    return std::fwrite(size_bytes, 1, sizeof(size_bytes), file) == sizeof(size_bytes) &&
           std::fwrite(type, 1, 4, file) == 4 &&
           (size == 0 || std::fwrite(payload, 1, size, file) == size) &&
           std::fwrite(crc_bytes, 1, sizeof(crc_bytes), file) == sizeof(crc_bytes);
}

} // namespace

bool GraphicsBridge::CaptureFramePng(
    const std::string& output_png, uint32_t* out_w, uint32_t* out_h
) {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgb;
    {
        std::lock_guard<std::mutex> lock(framebuffer_mutex_);
        if (!shm_base_) return false;
        auto* hdr = reinterpret_cast<HyperVmFrameHeader*>(shm_base_);
        SharedFrameLock frame_lock(*hdr);
        if (!frame_lock || !HasFramebufferLayout(*hdr, shm_size_) ||
            hdr->guest_ready != 1 || PublishedFrameSequence(*hdr) == 0) {
            return false;
        }
        width = hdr->width;
        height = hdr->height;
        // Each PNG scanline starts with a zero byte (no pixel filter).
        const size_t scanline = static_cast<size_t>(width) * 3 + 1;
        rgb.resize(scanline * height, 0);
        const uint8_t* src = shm_base_ + kFrameHeaderSize;
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* row = src + static_cast<size_t>(y) * hdr->stride_pixels * kBytesPerPixel;
            for (uint32_t x = 0; x < width; ++x) {
                std::memcpy(rgb.data() + static_cast<size_t>(y) * scanline + 1 + x * 3,
                            row + x * kBytesPerPixel, 3);
            }
        }
    }

    uLongf compressed_size = compressBound(rgb.size());
    std::vector<uint8_t> compressed(compressed_size);
    if (compress2(compressed.data(), &compressed_size, rgb.data(), rgb.size(), Z_BEST_SPEED) != Z_OK) {
        return false;
    }

    int out_fd = open(output_png.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (out_fd < 0) return false;
    FILE* out = fdopen(out_fd, "wb");
    if (!out) {
        close(out_fd);
        unlink(output_png.c_str());
        return false;
    }

    constexpr uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    uint8_t ihdr[13]{};
    WritePngUint32(ihdr, width);
    WritePngUint32(ihdr + 4, height);
    ihdr[8] = 8; // bits per channel
    ihdr[9] = 2; // RGB, with no alpha
    const bool written = std::fwrite(signature, 1, sizeof(signature), out) == sizeof(signature) &&
                         WritePngChunk(out, "IHDR", ihdr, sizeof(ihdr)) &&
                         WritePngChunk(out, "IDAT", compressed.data(), static_cast<uint32_t>(compressed_size)) &&
                         WritePngChunk(out, "IEND", nullptr, 0);
    const bool closed = std::fclose(out) == 0;
    if (!written || !closed) {
        unlink(output_png.c_str());
        return false;
    }
    if (out_w) *out_w = width;
    if (out_h) *out_h = height;
    return true;
}

} // namespace hypervm
