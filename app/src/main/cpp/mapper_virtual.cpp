#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/ashmem.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

/*
 * Passthrough HAL implementation of android.hardware.graphics.mapper@2.0::IMapper
 * (deployed as <rootfs>/vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl.so).
 * Adapts dynamically to the loaded AOSP android.hardware.graphics.mapper@2.0.so
 * vtable & RefBase ABI so Gralloc2::Mapper works seamlessly in-process.
 */

namespace {

constexpr uint32_t kNativeHandleVersion = 12u;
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

struct HidlStatusWire {
    int32_t mException = 0;
    int32_t mErrorCode = 0;
    uint64_t mMessage[3] = {0, 0, 0};
    ~HidlStatusWire() noexcept {}
};

struct HidlReturnBaseWire {
    HidlStatusWire mStatus;
    mutable bool mCheckedStatus = false;
    ~HidlReturnBaseWire() noexcept {}
};

struct ReturnVoidWire : public HidlReturnBaseWire {};

struct ReturnErrorWire : public HidlReturnBaseWire {
    int32_t mVal = 0;
};

struct HidlVecWire {
    uint64_t mBuffer;
    uint32_t mSize;
    uint32_t mOwnsBuffer;
};

struct HidlHandleWire {
    const int* mHandle;
    bool mOwnsHandle;
};

struct BufferDescriptorInfoWire {
    uint32_t width;
    uint32_t height;
    uint32_t layerCount;
    int32_t format;
    uint64_t usage;
};

struct RectWire {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
};

struct YCbCrLayoutWire {
    void* y;
    void* cb;
    void* cr;
    uint32_t yStride;
    uint32_t cStride;
    uint32_t chromaStep;
};

/* Exact LLVM libc++ ABI v1 std::__1::function<R(Args...)> base slot layout */
template <typename R, typename... Args>
struct LibcxxFnBase {
    virtual ~LibcxxFnBase() = default;
    virtual void* cloneAlloc() const = 0;
    virtual void cloneInto(void*) const = 0;
    virtual void destroy() noexcept = 0;
    virtual void destroyDeallocate() noexcept = 0;
    virtual R operator()(Args...) = 0;
};

template <typename R, typename... Args>
static inline void InvokeLibcxxStdFunction(const void* std_fn_ptr, Args... args) {
    if (!std_fn_ptr) return;
    /* libc++ __value_func places __f_ right after 3-word inline __buf_ (offset 24 on 64-bit). */
    void* f_obj = *reinterpret_cast<void* const*>(
        reinterpret_cast<const uint8_t*>(std_fn_ptr) + 24
    );
    if (!f_obj) return;
    auto* base = reinterpret_cast<LibcxxFnBase<R, Args...>*>(f_obj);
    (*base)(args...);
}

static bool IsValidHandle(const HyperVmGrallocHandle* h) {
    return h != nullptr &&
           (h->version == static_cast<int>(kNativeHandleVersion) ||
            h->version == static_cast<int>(sizeof(HyperVmGrallocHandle))) &&
           h->numFds >= 1 &&
           h->magic == kGrallocHandleMagic;
}

/* ============================================================================
 * IMapper@2.0 Method Implementations
 * ============================================================================ */
static ReturnVoidWire MapperCreateDescriptor(void*, const BufferDescriptorInfoWire& info, const void* cb) {
    uint32_t words[7] = {
        info.width > 0 ? info.width : 1u,
        info.height > 0 ? info.height : 1u,
        info.layerCount > 0 ? info.layerCount : 1u,
        static_cast<uint32_t>(info.format),
        static_cast<uint32_t>(info.usage & 0xffffffffull),
        static_cast<uint32_t>(info.usage >> 32),
        0x48564244u /* 'HVBD' */
    };
    HidlVecWire vec { reinterpret_cast<uint64_t>(words), 7u, 0u };
    InvokeLibcxxStdFunction<void, int32_t, const HidlVecWire&>(cb, 0 /* Error::NONE */, vec);
    return ReturnVoidWire{};
}

static ReturnVoidWire MapperImportBuffer(void*, const HidlHandleWire& raw_handle, const void* cb) {
    const auto* src = reinterpret_cast<const HyperVmGrallocHandle*>(raw_handle.mHandle);
    if (!IsValidHandle(src) || src->fd < 0) {
        InvokeLibcxxStdFunction<void, int32_t, void*>(cb, 2 /* BAD_BUFFER */, nullptr);
        return ReturnVoidWire{};
    }
    int dup_fd = dup(src->fd);
    if (dup_fd < 0) {
        InvokeLibcxxStdFunction<void, int32_t, void*>(cb, 5 /* NO_RESOURCES */, nullptr);
        return ReturnVoidWire{};
    }
    fcntl(dup_fd, F_SETFD, FD_CLOEXEC);

    auto* imported = new HyperVmGrallocHandle(*src);
    imported->fd = dup_fd;
    imported->reserved = 0;
    imported->mapped_ptr = nullptr;
    InvokeLibcxxStdFunction<void, int32_t, void*>(cb, 0 /* NONE */, imported);
    return ReturnVoidWire{};
}

static ReturnErrorWire MapperFreeBuffer(void*, void* buffer) {
    auto* h = reinterpret_cast<HyperVmGrallocHandle*>(buffer);
    if (!IsValidHandle(h)) {
        ReturnErrorWire err;
        err.mVal = 2 /* BAD_BUFFER */;
        return err;
    }
    const uint32_t pid = static_cast<uint32_t>(getpid());
    if (h->mapped_ptr && h->mapped_ptr != MAP_FAILED && h->reserved == pid) {
        munmap(h->mapped_ptr, static_cast<size_t>(h->size_bytes));
    }
    h->mapped_ptr = nullptr;
    h->reserved = 0;
    if (h->fd >= 0) close(h->fd);
    delete h;
    ReturnErrorWire ok;
    ok.mVal = 0;
    return ok;
}

static ReturnVoidWire MapperLock(void*, void* buffer, uint64_t, const RectWire&,
                                 const HidlHandleWire&, const void* cb) {
    auto* h = reinterpret_cast<HyperVmGrallocHandle*>(buffer);
    if (!IsValidHandle(h) || h->fd < 0 || h->size_bytes == 0 ||
        h->size_bytes > (64ull * 1024ull * 1024ull)) {
        InvokeLibcxxStdFunction<void, int32_t, void*>(cb, 2 /* BAD_BUFFER */, nullptr);
        return ReturnVoidWire{};
    }
    const uint32_t pid = static_cast<uint32_t>(getpid());
    if (!h->mapped_ptr || h->mapped_ptr == MAP_FAILED || h->reserved != pid) {
        void* ptr = mmap(nullptr, static_cast<size_t>(h->size_bytes), PROT_READ | PROT_WRITE, MAP_SHARED, h->fd, 0);
        if (ptr == MAP_FAILED) {
            InvokeLibcxxStdFunction<void, int32_t, void*>(cb, 5 /* NO_RESOURCES */, nullptr);
            return ReturnVoidWire{};
        }
        h->mapped_ptr = ptr;
        h->reserved = pid;
    }
    InvokeLibcxxStdFunction<void, int32_t, void*>(cb, 0 /* NONE */, h->mapped_ptr);
    return ReturnVoidWire{};
}

static ReturnVoidWire MapperLockYCbCr(void*, void* buffer, uint64_t, const RectWire&,
                                      const HidlHandleWire&, const void* cb) {
    YCbCrLayoutWire empty {};
    auto* h = reinterpret_cast<HyperVmGrallocHandle*>(buffer);
    if (!IsValidHandle(h) || h->fd < 0) {
        InvokeLibcxxStdFunction<void, int32_t, const YCbCrLayoutWire&>(cb, 2 /* BAD_BUFFER */, empty);
        return ReturnVoidWire{};
    }
    const uint32_t pid = static_cast<uint32_t>(getpid());
    if (!h->mapped_ptr || h->mapped_ptr == MAP_FAILED || h->reserved != pid) {
        void* ptr = mmap(nullptr, static_cast<size_t>(h->size_bytes), PROT_READ | PROT_WRITE, MAP_SHARED, h->fd, 0);
        if (ptr == MAP_FAILED) {
            InvokeLibcxxStdFunction<void, int32_t, const YCbCrLayoutWire&>(cb, 5 /* NO_RESOURCES */, empty);
            return ReturnVoidWire{};
        }
        h->mapped_ptr = ptr;
        h->reserved = pid;
    }
    uint8_t* base = static_cast<uint8_t*>(h->mapped_ptr);
    YCbCrLayoutWire yuv {};
    yuv.y = base;
    yuv.yStride = h->stride;
    yuv.cStride = h->stride / 2u;
    yuv.cb = base + static_cast<size_t>(h->stride) * h->height;
    yuv.cr = base + static_cast<size_t>(h->stride) * h->height;
    yuv.chromaStep = 2u;
    InvokeLibcxxStdFunction<void, int32_t, const YCbCrLayoutWire&>(cb, 0 /* NONE */, yuv);
    return ReturnVoidWire{};
}

static ReturnVoidWire MapperUnlock(void*, void* buffer, const void* cb) {
    auto* h = reinterpret_cast<HyperVmGrallocHandle*>(buffer);
    if (!IsValidHandle(h)) {
        HidlHandleWire empty { nullptr, false };
        InvokeLibcxxStdFunction<void, int32_t, const HidlHandleWire&>(cb, 2 /* BAD_BUFFER */, empty);
        return ReturnVoidWire{};
    }
    HidlHandleWire release { nullptr, false };
    InvokeLibcxxStdFunction<void, int32_t, const HidlHandleWire&>(cb, 0 /* NONE */, release);
    return ReturnVoidWire{};
}

/* ============================================================================
 * Runtime AOSP IMapper VTable Adapter
 * ============================================================================ */
struct ClonedMapperVtable {
    uintptr_t words[64];
    uintptr_t vbase_offset;
    uintptr_t refbase_vtable_offset;
    bool initialized;
};

static ClonedMapperVtable g_vtable {};
static pthread_once_t g_vtable_once = PTHREAD_ONCE_INIT;

static bool IsPureVirtualSlot(uintptr_t fn_addr) {
    if (fn_addr == 0) return true;
    Dl_info info {};
    if (dladdr(reinterpret_cast<const void*>(fn_addr), &info) != 0 && info.dli_sname) {
        if (std::strstr(info.dli_sname, "__cxa_pure_virtual") != nullptr) {
            return true;
        }
    }
    return false;
}

static void InitMapperVtable() {
    const uintptr_t* base_vtv = static_cast<const uintptr_t*>(
        dlsym(RTLD_DEFAULT, "_ZTVN7android8hardware8graphics6mapper4V2_07IMapperE")
    );
    if (!base_vtv) {
        g_vtable.initialized = false;
        return;
    }

    /* Itanium ABI vtable header: [0] = vbase_offset, [1] = offset_to_top (0), [2] = RTTI ptr */
    g_vtable.vbase_offset = base_vtv[0];
    uintptr_t rtti_ptr = base_vtv[2];

    for (size_t i = 0; i < 64; ++i) {
        g_vtable.words[i] = base_vtv[i];
        if (i >= 4 && base_vtv[i] == rtti_ptr &&
            static_cast<intptr_t>(base_vtv[i - 1]) == -static_cast<intptr_t>(g_vtable.vbase_offset)) {
            g_vtable.refbase_vtable_offset = i + 1;
            break;
        }
    }

    uintptr_t impls[6] = {
        reinterpret_cast<uintptr_t>(&MapperCreateDescriptor),
        reinterpret_cast<uintptr_t>(&MapperImportBuffer),
        reinterpret_cast<uintptr_t>(&MapperFreeBuffer),
        reinterpret_cast<uintptr_t>(&MapperLock),
        reinterpret_cast<uintptr_t>(&MapperLockYCbCr),
        reinterpret_cast<uintptr_t>(&MapperUnlock),
    };

    size_t pure_idx = 0;
    size_t scan_end = g_vtable.refbase_vtable_offset > 3 ? g_vtable.refbase_vtable_offset - 2 : 24;
    for (size_t i = 3; i < scan_end && pure_idx < 6; ++i) {
        Dl_info info {};
        if (dladdr(reinterpret_cast<const void*>(base_vtv[i]), &info) != 0 && info.dli_sname) {
            if (std::strstr(info.dli_sname, "createDescriptor")) { g_vtable.words[i] = impls[0]; continue; }
            if (std::strstr(info.dli_sname, "importBuffer"))     { g_vtable.words[i] = impls[1]; continue; }
            if (std::strstr(info.dli_sname, "freeBuffer"))       { g_vtable.words[i] = impls[2]; continue; }
            if (std::strstr(info.dli_sname, "lockYCbCr"))        { g_vtable.words[i] = impls[4]; continue; }
            if (std::strstr(info.dli_sname, "unlock"))           { g_vtable.words[i] = impls[5]; continue; }
            if (std::strstr(info.dli_sname, "4lockE"))           { g_vtable.words[i] = impls[3]; continue; }
        }
        if (IsPureVirtualSlot(base_vtv[i])) {
            g_vtable.words[i] = impls[pure_idx++];
        }
    }
    g_vtable.initialized = true;
}

} // namespace

extern "C" __attribute__((visibility("default")))
void* HIDL_FETCH_IMapper(const char* name) {
    (void)name;
    pthread_once(&g_vtable_once, InitMapperVtable);
    if (!g_vtable.initialized) {
        return nullptr;
    }

    const size_t total_bytes = static_cast<size_t>(g_vtable.vbase_offset) + 16u;
    void* mem = std::calloc(1, total_bytes);
    if (!mem) return nullptr;

    using RefBaseCtor = void (*)(void*);
    auto refbase_ctor = reinterpret_cast<RefBaseCtor>(dlsym(RTLD_DEFAULT, "_ZN7android7RefBaseC2Ev"));
    if (refbase_ctor) {
        refbase_ctor(static_cast<uint8_t*>(mem) + g_vtable.vbase_offset);
    }

    /* Install primary IMapper vptr and secondary RefBase construction vptr */
    *reinterpret_cast<uintptr_t**>(mem) = &g_vtable.words[3];
    if (g_vtable.refbase_vtable_offset > 0) {
        *reinterpret_cast<uintptr_t**>(static_cast<uint8_t*>(mem) + g_vtable.vbase_offset) =
            &g_vtable.words[g_vtable.refbase_vtable_offset];
    }

    return mem;
}
