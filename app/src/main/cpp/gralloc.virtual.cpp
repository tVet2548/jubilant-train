#include <android/log.h>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/ashmem.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif

#define LOG_TAG "HyperVM-Gralloc"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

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

struct alloc_device_t {
    hw_device_t common;
    int (*alloc)(alloc_device_t* dev, int w, int h, int format, int usage,
                 const void** handle, int* stride);
    int (*free)(alloc_device_t* dev, const void* handle);
    void (*dump)(alloc_device_t* dev, char* buff, int buff_len);
};

struct gralloc_module_t {
    hw_module_t common;
    int (*registerBuffer)(const gralloc_module_t* module, const void* handle);
    int (*unregisterBuffer)(const gralloc_module_t* module, const void* handle);
    int (*lock)(const gralloc_module_t* module, const void* handle, int usage,
                int l, int t, int w, int h, void** vaddr);
    int (*unlock)(const gralloc_module_t* module, const void* handle);
};

} // extern "C"

namespace {

constexpr uint32_t HARDWARE_MODULE_TAG = 0x48574D54;
constexpr uint32_t HARDWARE_DEVICE_TAG = 0x48574454;

static int GrallocAlloc(alloc_device_t*, int w, int h, int format, int,
                        const void** handle, int* stride) {
    if (w <= 0 || h <= 0 || !handle || !stride) return -EINVAL;
    const uint32_t aligned_stride = static_cast<uint32_t>((w + 15) & ~15);
    const uint64_t size_bytes = static_cast<uint64_t>(aligned_stride) * static_cast<uint64_t>(h) * 4ull;

    int fd = open("/dev/ashmem", O_RDWR | O_CLOEXEC);
    if (fd >= 0) {
        ioctl(fd, ASHMEM_SET_NAME, "hypervm_gralloc_buf");
        ioctl(fd, ASHMEM_SET_SIZE, size_bytes);
    } else {
#ifdef __NR_memfd_create
        fd = static_cast<int>(syscall(__NR_memfd_create, "hypervm_gralloc", MFD_CLOEXEC));
#endif
        if (fd < 0) {
            char hypervm_tmp[] = "/data/hypervm/gralloc_XXXXXX";
            fd = mkstemp(hypervm_tmp);
            if (fd >= 0) {
                unlink(hypervm_tmp);
            }
        }
        if (fd < 0) {
            char tmp_name[] = "/dev/hypervm/gralloc_XXXXXX";
            fd = mkstemp(tmp_name);
            if (fd >= 0) {
                unlink(tmp_name);
            }
        }
        if (fd < 0) {
            char data_tmp[] = "/data/local/tmp/hypervm_gralloc_XXXXXX";
            fd = mkstemp(data_tmp);
            if (fd >= 0) unlink(data_tmp);
        }
        if (fd >= 0) {
            fcntl(fd, F_SETFD, FD_CLOEXEC);
            if (ftruncate(fd, static_cast<off_t>(size_bytes)) != 0) {
                close(fd);
                fd = -1;
            }
        }
    }
    if (fd < 0) return -ENOMEM;

    auto* buf = new HyperVmGrallocHandle();
    buf->version = static_cast<int>(kNativeHandleVersion);
    buf->numFds = 1;
    buf->numInts = 10;
    buf->fd = fd;
    buf->magic = kGrallocHandleMagic;
    buf->width = static_cast<uint32_t>(w);
    buf->height = static_cast<uint32_t>(h);
    buf->stride = aligned_stride;
    buf->format = static_cast<uint32_t>(format);
    buf->reserved = 0;
    buf->size_bytes = size_bytes;
    buf->mapped_ptr = nullptr;

    *handle = buf;
    *stride = static_cast<int>(aligned_stride);
    return 0;
}

static bool IsValidHandle(const HyperVmGrallocHandle* buf) {
    return buf != nullptr &&
           (buf->version == static_cast<int>(kNativeHandleVersion) ||
            buf->version == static_cast<int>(sizeof(HyperVmGrallocHandle))) &&
           buf->numFds == 1 &&
           buf->magic == kGrallocHandleMagic;
}

static int GrallocFree(alloc_device_t*, const void* handle) {
    auto* buf = const_cast<HyperVmGrallocHandle*>(
        reinterpret_cast<const HyperVmGrallocHandle*>(handle)
    );
    if (!IsValidHandle(buf)) return -EINVAL;
    const uint32_t pid = static_cast<uint32_t>(getpid());
    if (buf->mapped_ptr != nullptr && buf->mapped_ptr != MAP_FAILED && buf->reserved == pid) {
        munmap(buf->mapped_ptr, buf->size_bytes);
    }
    buf->mapped_ptr = nullptr;
    buf->reserved = 0;
    if (buf->fd >= 0) close(buf->fd);
    delete buf;
    return 0;
}

static int GrallocRegisterBuffer(const gralloc_module_t*, const void*) { return 0; }
static int GrallocUnregisterBuffer(const gralloc_module_t*, const void* handle) {
    auto* buf = const_cast<HyperVmGrallocHandle*>(
        reinterpret_cast<const HyperVmGrallocHandle*>(handle)
    );
    const uint32_t pid = static_cast<uint32_t>(getpid());
    if (IsValidHandle(buf) && buf->mapped_ptr != nullptr && buf->mapped_ptr != MAP_FAILED && buf->reserved == pid) {
        munmap(buf->mapped_ptr, buf->size_bytes);
        buf->mapped_ptr = nullptr;
        buf->reserved = 0;
    }
    return 0;
}

static int GrallocLock(const gralloc_module_t*, const void* handle, int,
                       int, int, int, int, void** vaddr) {
    auto* buf = const_cast<HyperVmGrallocHandle*>(
        reinterpret_cast<const HyperVmGrallocHandle*>(handle)
    );
    if (!IsValidHandle(buf) || buf->fd < 0 || !vaddr) return -EINVAL;
    const uint32_t pid = static_cast<uint32_t>(getpid());
    if (buf->mapped_ptr == nullptr || buf->mapped_ptr == MAP_FAILED || buf->reserved != pid) {
        void* ptr = mmap(nullptr, buf->size_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, buf->fd, 0);
        if (ptr == MAP_FAILED) return -errno;
        buf->mapped_ptr = ptr;
        buf->reserved = pid;
    }
    *vaddr = buf->mapped_ptr;
    return 0;
}

static int GrallocUnlock(const gralloc_module_t*, const void*) {
    return 0;
}

static int GrallocClose(hw_device_t* dev) {
    delete reinterpret_cast<alloc_device_t*>(dev);
    return 0;
}

static int GrallocOpen(const hw_module_t* module, const char* id, hw_device_t** device) {
    if (strcmp(id, "gpu0") != 0) return -EINVAL;
    auto* dev = new alloc_device_t();
    std::memset(dev, 0, sizeof(alloc_device_t));
    dev->common.tag = HARDWARE_DEVICE_TAG;
    dev->common.version = 0;
    dev->common.module = const_cast<hw_module_t*>(module);
    dev->common.close = GrallocClose;
    dev->alloc = GrallocAlloc;
    dev->free = GrallocFree;
    *device = &dev->common;
    LOGI("Opened HyperVM Virtual Gralloc HAL");
    return 0;
}

static hw_module_methods_t gGrallocMethods = {
    .open = GrallocOpen,
};

} // namespace

extern "C" __attribute__((visibility("default"))) gralloc_module_t HMI = {
    .common = {
        .tag = HARDWARE_MODULE_TAG,
        .module_api_version = 1,
        .hal_api_version = 0,
        .id = "gralloc",
        .name = "HyperVM Virtual Gralloc (Ashmem)",
        .author = "HyperVM Project",
        .methods = &gGrallocMethods,
        .dso = nullptr,
        .reserved = {0},
    },
    .registerBuffer = GrallocRegisterBuffer,
    .unregisterBuffer = GrallocUnregisterBuffer,
    .lock = GrallocLock,
    .unlock = GrallocUnlock,
};
