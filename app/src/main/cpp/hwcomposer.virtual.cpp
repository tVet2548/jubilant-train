#include "hypervm_shm.h"

#include <android/log.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define LOG_TAG "HyperVM-HWC"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

// Minimal standalone Android hardware/hwcomposer.h ABI definitions so HAL builds cleanly with NDK
extern "C" {

struct hw_module_t;
struct hw_device_t;

struct hw_module_methods_t {
    int (*open)(const struct hw_module_t* module, const char* id, struct hw_device_t** device);
};

struct hw_module_t {
    uint32_t tag;
    uint16_t module_api_version;
    uint16_t hal_api_version;
    const char* id;
    const char* name;
    const char* author;
    struct hw_module_methods_t* methods;
    void* dso;
    uintptr_t reserved[32 - 7];
};

#if defined(__LP64__)
static_assert(sizeof(hw_module_t) == 248);
#endif

struct hw_device_t {
    uint32_t tag;
    uint32_t version;
    struct hw_module_t* module;
    uintptr_t reserved[12];
    int (*close)(struct hw_device_t* device);
};

#if defined(__LP64__)
static_assert(sizeof(hw_device_t) == 120);
#endif

struct hwc_rect_t {
    int left;
    int top;
    int right;
    int bottom;
};

struct hwc_region_t {
    size_t numRects;
    const hwc_rect_t* rects;
};

struct hwc_layer_1_t {
    int32_t compositionType;
    uint32_t hints;
    uint32_t flags;
    const void* handle;
    uint32_t transform;
    int32_t blending;
    hwc_rect_t sourceCrop;
    hwc_rect_t displayFrame;
    hwc_region_t visibleRegionScreen;
    int acquireFenceFd;
    int releaseFenceFd;
    uint8_t planeAlpha;
    uint8_t padding[3];
    hwc_region_t surfaceDamage;
    uint8_t reserved[8];
};

#if defined(__LP64__)
static_assert(sizeof(hwc_layer_1_t) == 120);
#endif

struct hwc_display_contents_1_t {
    int retireFenceFd;
    const void* outbuf;
    int outbufAcquireFenceFd;
    uint32_t flags;
    size_t numHwLayers;
    hwc_layer_1_t hwLayers[0];
};

struct hwc_procs_t {
    void (*invalidate)(const struct hwc_procs_t* procs);
    void (*vsync)(const struct hwc_procs_t* procs, int disp, int64_t timestamp);
    void (*hotplug)(const struct hwc_procs_t* procs, int disp, int connected);
};

struct hwc_composer_device_1_t {
    struct hw_device_t common;
    int (*prepare)(struct hwc_composer_device_1_t* dev, size_t numDisplays,
                   hwc_display_contents_1_t** displays);
    int (*set)(struct hwc_composer_device_1_t* dev, size_t numDisplays,
               hwc_display_contents_1_t** displays);
    int (*eventControl)(struct hwc_composer_device_1_t* dev, int disp, int event, int enabled);
    int (*blank)(struct hwc_composer_device_1_t* dev, int disp, int blank);
    int (*query)(struct hwc_composer_device_1_t* dev, int what, int* value);
    void (*registerProcs)(struct hwc_composer_device_1_t* dev, hwc_procs_t const* procs);
    void (*dump)(struct hwc_composer_device_1_t* dev, char* buff, int buff_len);
    int (*getDisplayConfigs)(struct hwc_composer_device_1_t* dev, int disp, uint32_t* configs,
                             size_t* numConfigs);
    int (*getDisplayAttributes)(struct hwc_composer_device_1_t* dev, int disp, uint32_t config,
                                const uint32_t* attributes, int32_t* values);
    int (*getActiveConfig)(hwc_composer_device_1_t*, int);
    int (*setActiveConfig)(hwc_composer_device_1_t*, int, int);
    int (*setCursorPositionAsync)(hwc_composer_device_1_t*, int, int, int);
    void* reserved_proc;
};

} // extern "C"

namespace {

constexpr uint32_t HARDWARE_MODULE_TAG = 0x48574D54; // 'HWMT'
constexpr uint32_t HARDWARE_DEVICE_TAG = 0x48574454; // 'HWDT'
constexpr uint32_t HWC_DEVICE_API_VERSION_1_3 = 0x01030001;

constexpr uint32_t kNativeHandleVersion = 12u; /* sizeof(native_handle_t) = 3 * sizeof(int) */
constexpr uint32_t kGrallocHandleMagic = 0x48564748u; /* 'HVGH' */

struct HyperVmGrallocHandle {
    int version;
    int numFds;
    int numInts;
    int fd;
    uint32_t magic;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t format;
    uint32_t reserved;
    uint64_t size_bytes;
    void* mapped_ptr;
};

struct VirtualHwcDevice {
    hwc_composer_device_1_t base;
    const hwc_procs_t* procs;
    int shm_fd;
    uint8_t* shm_base;
    size_t shm_size;
    uint32_t width;
    uint32_t height;
};

static uint64_t NowNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ull + static_cast<uint64_t>(ts.tv_nsec);
}

static bool EnsureShmMapped(VirtualHwcDevice* ctx) {
    if (ctx->shm_base != nullptr) return true;
    const char* candidates[] = {"/dev/hypervm/fb0.shm", "/data/hypervm/fb0.shm"};
    ctx->shm_fd = -1;
    for (const char* shm_path : candidates) {
        ctx->shm_fd = open(shm_path, O_RDWR | O_CLOEXEC);
        if (ctx->shm_fd >= 0) break;
    }
    if (ctx->shm_fd < 0) {
        return false;
    }
    struct stat st {};
    if (fstat(ctx->shm_fd, &st) != 0 || static_cast<size_t>(st.st_size) < hypervm::kFrameHeaderSize) {
        close(ctx->shm_fd);
        ctx->shm_fd = -1;
        return false;
    }
    ctx->shm_size = static_cast<size_t>(st.st_size);
    void* ptr = mmap(nullptr, ctx->shm_size, PROT_READ | PROT_WRITE, MAP_SHARED, ctx->shm_fd, 0);
    if (ptr == MAP_FAILED) {
        close(ctx->shm_fd);
        ctx->shm_fd = -1;
        return false;
    }
    ctx->shm_base = static_cast<uint8_t*>(ptr);
    auto* hdr = reinterpret_cast<hypervm::HyperVmFrameHeader*>(ctx->shm_base);
    if (hdr->magic == hypervm::kFrameShmMagic && hdr->width > 0 && hdr->height > 0) {
        ctx->width = hdr->width;
        ctx->height = hdr->height;
    }
    return true;
}

static int HwcPrepare(hwc_composer_device_1_t* dev, size_t numDisplays,
                      hwc_display_contents_1_t** displays) {
    (void)dev;
    if (!displays || numDisplays == 0) return 0;
    for (size_t d = 0; d < numDisplays; ++d) {
        hwc_display_contents_1_t* list = displays[d];
        if (!list) continue;
        for (size_t i = 0; i < list->numHwLayers; ++i) {
            // Request SurfaceFlinger GLES composition into HWC_FRAMEBUFFER_TARGET
            if (list->hwLayers[i].compositionType != 3 /* HWC_FRAMEBUFFER_TARGET */) {
                list->hwLayers[i].compositionType = 0; // HWC_FRAMEBUFFER
            }
        }
    }
    return 0;
}

static int HwcSet(hwc_composer_device_1_t* dev, size_t numDisplays,
                  hwc_display_contents_1_t** displays) {
    auto* ctx = reinterpret_cast<VirtualHwcDevice*>(dev);
    if (!EnsureShmMapped(ctx) || !displays || numDisplays == 0) {
        return 0;
    }

    hwc_display_contents_1_t* primary = displays[0];
    if (!primary) return 0;

    // Locate HWC_FRAMEBUFFER_TARGET (type 3) or last composed layer
    const hwc_layer_1_t* target = nullptr;
    for (size_t i = 0; i < primary->numHwLayers; ++i) {
        if (primary->hwLayers[i].compositionType == 3) {
            target = &primary->hwLayers[i];
            break;
        }
    }
    if (!target && primary->numHwLayers > 0) {
        target = &primary->hwLayers[primary->numHwLayers - 1];
    }

    if (target && target->handle != nullptr) {
        const auto* h = reinterpret_cast<const HyperVmGrallocHandle*>(target->handle);
        bool ready = true;
        if (target->acquireFenceFd >= 0) {
            pollfd pfd{target->acquireFenceFd, POLLIN, 0};
            int rc;
            do { rc = poll(&pfd, 1, 1000); } while (rc < 0 && errno == EINTR);
            ready = rc > 0 && (pfd.revents & POLLIN) != 0;
        }
        if (ready && (h->version == static_cast<int>(kNativeHandleVersion) ||
             h->version == static_cast<int>(sizeof(HyperVmGrallocHandle))) &&
            h->numFds == 1 && h->numInts >= 8 && h->magic == kGrallocHandleMagic && h->fd >= 0 &&
            (h->format == 1 || h->format == 2) &&
            hypervm::HasRgbaLayout(h->width, h->height, h->stride, h->size_bytes) &&
            h->size_bytes <= (64ull * 1024ull * 1024ull)) {
            struct stat st {};
            void* src_map = MAP_FAILED;
            if (fstat(h->fd, &st) == 0 && (!S_ISREG(st.st_mode) || (st.st_size >= 0 &&
                static_cast<uint64_t>(st.st_size) >= h->size_bytes))) {
                src_map = mmap(nullptr, h->size_bytes, PROT_READ, MAP_SHARED, h->fd, 0);
            }
            if (src_map != MAP_FAILED) {
                auto* hdr = reinterpret_cast<hypervm::HyperVmFrameHeader*>(ctx->shm_base);
                hypervm::PublishRgbaFrame(*hdr, ctx->shm_size, static_cast<const uint8_t*>(src_map),
                                          h->size_bytes, h->width, h->height, h->stride, NowNs());
                munmap(src_map, h->size_bytes);
            }
        }
    }

    for (size_t d = 0; d < numDisplays; ++d) {
        if (!displays[d]) continue;
        displays[d]->retireFenceFd = -1;
        for (size_t i = 0; i < displays[d]->numHwLayers; ++i) {
            if (displays[d]->hwLayers[i].acquireFenceFd >= 0) {
                close(displays[d]->hwLayers[i].acquireFenceFd);
                displays[d]->hwLayers[i].acquireFenceFd = -1;
            }
            displays[d]->hwLayers[i].releaseFenceFd = -1;
        }
    }
    return 0;
}

static int HwcEventControl(hwc_composer_device_1_t*, int, int, int) { return 0; }
static int HwcBlank(hwc_composer_device_1_t*, int, int) { return 0; }

static int HwcQuery(hwc_composer_device_1_t*, int what, int* value) {
    if (!value) return -EINVAL;
    if (what == 0 /* HWC_BACKGROUND_LAYER_SUPPORTED */) {
        *value = 0;
        return 0;
    }
    if (what == 1 /* HWC_VSYNC_PERIOD */) {
        *value = 16666666; // 60 Hz
        return 0;
    }
    return -EINVAL;
}

static void HwcRegisterProcs(hwc_composer_device_1_t* dev, hwc_procs_t const* procs) {
    reinterpret_cast<VirtualHwcDevice*>(dev)->procs = procs;
}

static void HwcDump(hwc_composer_device_1_t*, char* buff, int buff_len) {
    if (buff && buff_len > 0) {
        snprintf(buff, static_cast<size_t>(buff_len), "HyperVM Virtual HWC 1.3 (60fps ashmem)\n");
    }
}

static int HwcGetDisplayConfigs(hwc_composer_device_1_t*, int disp, uint32_t* configs,
                                size_t* numConfigs) {
    if (disp != 0 || !configs || !numConfigs || *numConfigs == 0) return -EINVAL;
    configs[0] = 0;
    *numConfigs = 1;
    return 0;
}

static int HwcGetDisplayAttributes(hwc_composer_device_1_t* dev, int disp, uint32_t,
                                   const uint32_t* attributes, int32_t* values) {
    if (disp != 0 || !attributes || !values) return -EINVAL;
    auto* ctx = reinterpret_cast<VirtualHwcDevice*>(dev);
    EnsureShmMapped(ctx);
    for (int i = 0; attributes[i] != 0 /* HWC_DISPLAY_NO_ATTRIBUTE */; ++i) {
        switch (attributes[i]) {
            case 1: values[i] = 16666666; break; // VSYNC_PERIOD
            case 2: values[i] = static_cast<int32_t>(ctx->width); break;
            case 3: values[i] = static_cast<int32_t>(ctx->height); break;
            case 4: values[i] = 560000; break; // DPI_X
            case 5: values[i] = 560000; break; // DPI_Y
            default: values[i] = 0; break;
        }
    }
    return 0;
}

static int HwcClose(hw_device_t* dev) {
    auto* ctx = reinterpret_cast<VirtualHwcDevice*>(dev);
    if (ctx->shm_base) munmap(ctx->shm_base, ctx->shm_size);
    if (ctx->shm_fd >= 0) close(ctx->shm_fd);
    delete ctx;
    return 0;
}

static int HwcOpen(const hw_module_t* module, const char* id, hw_device_t** device) {
    if (strcmp(id, "composer") != 0) return -EINVAL;
    auto* ctx = new VirtualHwcDevice();
    std::memset(ctx, 0, sizeof(VirtualHwcDevice));
    ctx->shm_fd = -1;
    ctx->width = 720;
    ctx->height = 1440;

    ctx->base.common.tag = HARDWARE_DEVICE_TAG;
    ctx->base.common.version = HWC_DEVICE_API_VERSION_1_3;
    ctx->base.common.module = const_cast<hw_module_t*>(module);
    ctx->base.common.close = HwcClose;

    ctx->base.prepare = HwcPrepare;
    ctx->base.set = HwcSet;
    ctx->base.eventControl = HwcEventControl;
    ctx->base.blank = HwcBlank;
    ctx->base.query = HwcQuery;
    ctx->base.registerProcs = HwcRegisterProcs;
    ctx->base.dump = HwcDump;
    ctx->base.getDisplayConfigs = HwcGetDisplayConfigs;
    ctx->base.getDisplayAttributes = HwcGetDisplayAttributes;

    *device = &ctx->base.common;
    LOGI("Opened HyperVM Virtual HWComposer HAL");
    return 0;
}

static hw_module_methods_t gHwcMethods = {
    .open = HwcOpen,
};

} // namespace

extern "C" __attribute__((visibility("default"))) hw_module_t HMI = {
    .tag = HARDWARE_MODULE_TAG,
    .module_api_version = 1,
    .hal_api_version = 0,
    .id = "hwcomposer",
    .name = "HyperVM Virtual HWComposer",
    .author = "HyperVM Project",
    .methods = &gHwcMethods,
    .dso = nullptr,
    .reserved = {0},
};
