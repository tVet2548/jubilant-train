#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hypervm {

constexpr uint32_t kFrameShmMagic = 0x48564D46; // "HVMF"
constexpr uint32_t kFrameHeaderSize = 64;
constexpr uint32_t kMaxFrameWidth = 1440;
constexpr uint32_t kMaxFrameHeight = 2880;
constexpr uint32_t kBytesPerPixel = 4; // RGBA_8888
constexpr size_t kMaxFramebufferBytes =
    kFrameHeaderSize + (static_cast<size_t>(kMaxFrameWidth) * kMaxFrameHeight * kBytesPerPixel);

struct alignas(64) HyperVmFrameHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint32_t stride_pixels;
    uint32_t format;       // 1 = RGBA_8888
    uint64_t frame_seq;    // Monotonic frame counter bumped by guest HWC
    uint64_t timestamp_ns; // Steady clock timestamp
    uint32_t guest_ready;  // 1 when guest SurfaceFlinger has rendered >= 1 frame
    uint32_t frame_lock;   // Protects a frame while it is being copied
    uint32_t reserved[4];
};

static_assert(sizeof(HyperVmFrameHeader) == kFrameHeaderSize, "Header size must be 64 bytes");

class SharedFrameLock {
public:
    explicit SharedFrameLock(HyperVmFrameHeader& header) {
        uint32_t unlocked = 0;
        if (__atomic_compare_exchange_n(&header.frame_lock, &unlocked, 1, false,
                                        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
            lock_ = &header.frame_lock;
        }
    }
    ~SharedFrameLock() {
        if (lock_) __atomic_store_n(lock_, 0, __ATOMIC_RELEASE);
    }
    SharedFrameLock(const SharedFrameLock&) = delete;
    SharedFrameLock& operator=(const SharedFrameLock&) = delete;
    explicit operator bool() const { return lock_ != nullptr; }
private:
    uint32_t* lock_ = nullptr;
};

inline uint64_t PublishedFrameSequence(const HyperVmFrameHeader& header) {
    return __atomic_load_n(&header.frame_seq, __ATOMIC_ACQUIRE);
}

inline bool HasRgbaLayout(uint32_t width, uint32_t height, uint32_t stride, size_t bytes) {
    return width > 0 && width <= kMaxFrameWidth &&
           height > 0 && height <= kMaxFrameHeight &&
           stride >= width && static_cast<uint64_t>(stride) * height * kBytesPerPixel <= bytes;
}

// Call while holding the shared frame lock.
inline bool HasFramebufferLayout(const HyperVmFrameHeader& header, size_t bytes) {
    return bytes >= kFrameHeaderSize && header.magic == kFrameShmMagic &&
           header.version == 1 && header.format == 1 &&
           HasRgbaLayout(header.width, header.height, header.stride_pixels, bytes - kFrameHeaderSize);
}

inline bool PublishRgbaFrame(HyperVmFrameHeader& header, size_t capacity, const uint8_t* source,
                             size_t source_bytes, uint32_t width, uint32_t height,
                             uint32_t stride, uint64_t timestamp_ns) {
    SharedFrameLock lock(header);
    if (!lock || !HasFramebufferLayout(header, capacity) ||
        !HasRgbaLayout(width, height, stride, source_bytes)) {
        return false;
    }
    auto* dest = reinterpret_cast<uint8_t*>(&header) + kFrameHeaderSize;
    const uint32_t copy_width = width < header.width ? width : header.width;
    const uint32_t copy_height = height < header.height ? height : header.height;
    const size_t row_bytes = static_cast<size_t>(copy_width) * kBytesPerPixel;
    if (copy_width < header.width || copy_height < header.height) {
        std::memset(dest, 0, static_cast<size_t>(header.stride_pixels) * header.height * kBytesPerPixel);
    }
    for (uint32_t y = 0; y < copy_height; ++y) {
        std::memcpy(dest + static_cast<size_t>(y) * header.stride_pixels * kBytesPerPixel,
                    source + static_cast<size_t>(y) * stride * kBytesPerPixel, row_bytes);
    }
    header.timestamp_ns = timestamp_ns;
    header.guest_ready = 1;
    __atomic_add_fetch(&header.frame_seq, 1, __ATOMIC_RELEASE);
    return true;
}

enum class TouchAction : int32_t {
    Down = 0,
    Up = 1,
    Move = 2,
    Cancel = 3,
    PointerDown = 5,
    PointerUp = 6
};

} // namespace hypervm
