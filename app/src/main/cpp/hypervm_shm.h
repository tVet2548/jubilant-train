#pragma once

#include <cstddef>
#include <cstdint>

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
    uint32_t reserved[5];
};

static_assert(sizeof(HyperVmFrameHeader) == kFrameHeaderSize, "Header size must be 64 bytes");

enum class TouchAction : int32_t {
    Down = 0,
    Up = 1,
    Move = 2,
    Cancel = 3,
    PointerDown = 5,
    PointerUp = 6
};

} // namespace hypervm
