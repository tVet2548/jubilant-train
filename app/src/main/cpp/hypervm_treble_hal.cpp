#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "hypervm_shm.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/android/binder.h>
#if __has_include(<linux/ashmem.h>)
#include <linux/ashmem.h>
#endif
#include <mutex>
#include <pthread.h>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif

namespace {

/* ============================================================================
 * HIDL Wire Protocol Constants (AOSP Android 9.0 libhwbinder / IBase)
 * ============================================================================ */
constexpr uint32_t kHidlDescriptorChainTxn   = 0x0f43484eu; /* CHN */
constexpr uint32_t kHidlDebugTxn             = 0x0f444247u; /* DBG */
constexpr uint32_t kHidlGetDescriptorTxn     = 0x0f445343u; /* DSC */
constexpr uint32_t kHidlHashChainTxn         = 0x0f485348u; /* HSH */
constexpr uint32_t kHidlSetHalInstrTxn       = 0x0f494e54u; /* INT */
constexpr uint32_t kHidlLinkToDeathTxn       = 0x0f4c5444u; /* LTD */
constexpr uint32_t kHidlPingTxn              = 0x0f504e47u; /* PNG */
constexpr uint32_t kHidlGetRefInfoTxn        = 0x0f524546u; /* REF */
constexpr uint32_t kHidlSyspropsChangedTxn   = 0x0f535953u; /* SYS */
constexpr uint32_t kHidlUnlinkToDeathTxn     = 0x0f555444u; /* UTD */

constexpr uint32_t kFirstCallTxn = 1u;

/* IServiceManager@1.0 */
constexpr uint32_t kSmGetTxn = 1u;
constexpr uint32_t kSmAddTxn = 2u;

/* ISurfaceFlingerConfigs@1.0 & @1.1 */
constexpr uint32_t kCfgVsyncEventPhaseOffsetNs        = 1u;
constexpr uint32_t kCfgVsyncSfEventPhaseOffsetNs      = 2u;
constexpr uint32_t kCfgUseContextPriority             = 3u;
constexpr uint32_t kCfgHasWideColorDisplay            = 4u;
constexpr uint32_t kCfgHasHdrDisplay                  = 5u;
constexpr uint32_t kCfgPresentTimeOffsetFromVsyncNs   = 6u;
constexpr uint32_t kCfgUseHwcForRgbToYuv              = 7u;
constexpr uint32_t kCfgMaxVirtualDisplaySize          = 8u;
constexpr uint32_t kCfgHasSyncFramework               = 9u;
constexpr uint32_t kCfgUseVrFlinger                   = 10u;
constexpr uint32_t kCfgMaxFrameBufferAcquiredBuffers  = 11u;
constexpr uint32_t kCfgStartGraphicsAllocatorService  = 12u;
constexpr uint32_t kCfgPrimaryDisplayOrientation      = 13u;

/* IAllocator@2.0 */
constexpr uint32_t kAllocDumpDebugInfoTxn = 1u;
constexpr uint32_t kAllocAllocateTxn      = 2u;

/* IComposer@2.1 */
constexpr uint32_t kCompGetCapabilitiesTxn = 1u;
constexpr uint32_t kCompDumpDebugInfoTxn   = 2u;
constexpr uint32_t kCompCreateClientTxn    = 3u;

/* IComposerClient@2.1 */
constexpr uint32_t kCliRegisterCallbackTxn          = 1u;
constexpr uint32_t kCliGetMaxVirtualDisplayCountTxn = 2u;
constexpr uint32_t kCliCreateVirtualDisplayTxn      = 3u;
constexpr uint32_t kCliDestroyVirtualDisplayTxn     = 4u;
constexpr uint32_t kCliCreateLayerTxn               = 5u;
constexpr uint32_t kCliDestroyLayerTxn              = 6u;
constexpr uint32_t kCliGetActiveConfigTxn           = 7u;
constexpr uint32_t kCliGetClientTargetSupportTxn    = 8u;
constexpr uint32_t kCliGetColorModesTxn             = 9u;
constexpr uint32_t kCliGetDisplayAttributeTxn       = 10u;
constexpr uint32_t kCliGetDisplayConfigsTxn         = 11u;
constexpr uint32_t kCliGetDisplayNameTxn            = 12u;
constexpr uint32_t kCliGetDisplayTypeTxn            = 13u;
constexpr uint32_t kCliGetDozeSupportTxn            = 14u;
constexpr uint32_t kCliGetHdrCapabilitiesTxn        = 15u;
constexpr uint32_t kCliSetClientTargetSlotCountTxn  = 16u;
constexpr uint32_t kCliSetActiveConfigTxn           = 17u;
constexpr uint32_t kCliSetColorModeTxn              = 18u;
constexpr uint32_t kCliSetPowerModeTxn              = 19u;
constexpr uint32_t kCliSetVsyncEnabledTxn           = 20u;
constexpr uint32_t kCliSetInputCommandQueueTxn      = 21u;
constexpr uint32_t kCliGetOutputCommandQueueTxn     = 22u;
constexpr uint32_t kCliExecuteCommandsTxn           = 23u;

/* IComposerCallback@2.1 */
constexpr uint32_t kCbOnHotplugTxn = 1u;
constexpr uint32_t kCbOnRefreshTxn = 2u;
constexpr uint32_t kCbOnVsyncTxn   = 3u;

/* ComposerCommandBuffer opcodes */
constexpr uint32_t kCmdSelectDisplay                 = 0x000u << 16;
constexpr uint32_t kCmdSelectLayer                   = 0x001u << 16;
constexpr uint32_t kCmdSetError                      = 0x100u << 16;
constexpr uint32_t kCmdSetChangedCompositionTypes    = 0x101u << 16;
constexpr uint32_t kCmdSetDisplayRequests            = 0x102u << 16;
constexpr uint32_t kCmdSetPresentFence               = 0x103u << 16;
constexpr uint32_t kCmdSetReleaseFences              = 0x104u << 16;
constexpr uint32_t kCmdSetPresentOrValidateResult    = 0x40bu << 16;
constexpr uint32_t kCmdSetClientTarget               = 0x201u << 16;
constexpr uint32_t kCmdValidateDisplay               = 0x203u << 16;
constexpr uint32_t kCmdAcceptDisplayChanges          = 0x204u << 16;
constexpr uint32_t kCmdPresentDisplay                = 0x205u << 16;
constexpr uint32_t kCmdPresentOrValidateDisplay      = 0x206u << 16;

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

struct HidlStringWire {
    uint64_t mBuffer;
    uint32_t mSize;
    uint32_t mOwnsBuffer;
};
static_assert(sizeof(HidlStringWire) == 16, "HidlStringWire must be 16 bytes");

struct HidlVecWire {
    uint64_t mBuffer;
    uint32_t mSize;
    uint32_t mOwnsBuffer;
};
static_assert(sizeof(HidlVecWire) == 16, "HidlVecWire must be 16 bytes");

struct HidlHandleWire {
    uint64_t mHandle;
    uint32_t mOwnsHandle;
    uint32_t mPad;
};
static_assert(sizeof(HidlHandleWire) == 16, "HidlHandleWire must be 16 bytes");

struct GrantorDescriptorWire {
    uint32_t flags;
    uint32_t fdIndex;
    uint32_t offset;
    uint32_t pad;
    uint64_t extent;
};
static_assert(sizeof(GrantorDescriptorWire) == 24, "GrantorDescriptorWire must be 24 bytes");

struct MQDescriptorSyncWire {
    HidlVecWire mGrantors;
    uint64_t mHandle;
    uint32_t mQuantum;
    uint32_t mFlags;
};
static_assert(sizeof(MQDescriptorSyncWire) == 32, "MQDescriptorSyncWire must be 32 bytes");

struct DebugInfoWire {
    int32_t pid;
    int32_t pad0;
    uint64_t ptr;
    int32_t arch;
    int32_t pad1;
};
static_assert(sizeof(DebugInfoWire) == 24, "DebugInfoWire must be 24 bytes");

struct OptionalBoolWire {
    uint8_t specified;
    uint8_t value;
};
static_assert(sizeof(OptionalBoolWire) == 2, "OptionalBoolWire must be 2 bytes");

struct OptionalInt64Wire {
    uint8_t specified;
    uint8_t pad[7];
    int64_t value;
};
static_assert(sizeof(OptionalInt64Wire) == 16, "OptionalInt64Wire must be 16 bytes");

struct OptionalUInt64Wire {
    uint8_t specified;
    uint8_t pad[7];
    uint64_t value;
};
static_assert(sizeof(OptionalUInt64Wire) == 16, "OptionalUInt64Wire must be 16 bytes");

// ConfigStore 1.1 types.hal declares DisplayOrientation as uint8_t.
struct OptionalOrientationWire {
    uint8_t specified;
    uint8_t value;
};
static_assert(sizeof(OptionalOrientationWire) == 2, "OptionalOrientationWire must be 2 bytes");

struct NativeHandleStorage {
    std::vector<int> fds;
    std::vector<uint8_t> raw;
};

static uint64_t NowNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ull + static_cast<uint64_t>(ts.tv_nsec);
}

static int CreateSharedBufferFd(const char* name, size_t size_bytes) {
    int fd = -1;
#ifdef ASHMEM_SET_SIZE
    fd = open("/dev/ashmem", O_RDWR | O_CLOEXEC);
    if (fd >= 0) {
        ioctl(fd, ASHMEM_SET_NAME, name);
        if (ioctl(fd, ASHMEM_SET_SIZE, static_cast<unsigned long>(size_bytes)) == 0) {
            return fd;
        }
        close(fd);
        fd = -1;
    }
#endif
#ifdef __NR_memfd_create
    fd = static_cast<int>(syscall(__NR_memfd_create, name, MFD_CLOEXEC));
#endif
    if (fd < 0) {
        char p1[] = "/data/hypervm/hal_XXXXXX";
        fd = mkstemp(p1);
        if (fd >= 0) unlink(p1);
    }
    if (fd < 0) {
        char p2[] = "/dev/hypervm/hal_XXXXXX";
        fd = mkstemp(p2);
        if (fd >= 0) unlink(p2);
    }
    if (fd < 0) {
        char p3[] = "/data/local/tmp/hypervm_hal_XXXXXX";
        fd = mkstemp(p3);
        if (fd >= 0) unlink(p3);
    }
    if (fd >= 0) {
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        if (ftruncate(fd, static_cast<off_t>(size_bytes)) != 0) {
            close(fd);
            return -1;
        }
    }
    return fd;
}

/* ============================================================================
 * Parcel Writer & Reader (libhwbinder / Binder Wire Format)
 * ============================================================================ */
class HidlParcelWriter {
public:
    std::vector<uint8_t> data;
    std::vector<binder_size_t> offsets;
    std::vector<std::vector<uint8_t>> sg_storage;
    std::vector<std::vector<int>> fda_storage;
    std::vector<int> owned_fds;

    ~HidlParcelWriter() {
        for (int fd : owned_fds) {
            if (fd >= 0) close(fd);
        }
    }

    void writeBytesAligned(const void* src, size_t len) {
        size_t padded = (len + 3u) & ~size_t(3u);
        size_t old_sz = data.size();
        data.resize(old_sz + padded, 0);
        if (len > 0 && src) {
            std::memcpy(data.data() + old_sz, src, len);
        }
    }

    void writeInt32(int32_t v) { writeBytesAligned(&v, sizeof(v)); }
    void writeUint32(uint32_t v) { writeBytesAligned(&v, sizeof(v)); }
    void writeInt64(int64_t v) { writeBytesAligned(&v, sizeof(v)); }
    void writeUint64(uint64_t v) { writeBytesAligned(&v, sizeof(v)); }
    void writeFloat(float v) { writeBytesAligned(&v, sizeof(v)); }
    void writeBool(bool v) { writeInt32(v ? 1 : 0); }

    void writeCString(const char* s) {
        if (!s) s = "";
        writeBytesAligned(s, std::strlen(s) + 1u);
    }

    void writeStatusOk() {
        writeInt32(0);
    }

    void writeStrongBinder(uint64_t ptr, uint64_t cookie) {
        binder_size_t off = static_cast<binder_size_t>(data.size());
        struct flat_binder_object obj {};
        obj.hdr.type = BINDER_TYPE_BINDER;
        obj.flags = FLAT_BINDER_FLAG_ACCEPTS_FDS | 0x7fu;
        obj.binder = static_cast<binder_uintptr_t>(ptr);
        obj.cookie = static_cast<binder_uintptr_t>(cookie);
        writeBytesAligned(&obj, sizeof(obj));
        offsets.push_back(off);
    }

    size_t writeBufferObj(const void* buf, size_t len, bool has_parent, size_t parent_idx, size_t parent_off) {
        std::vector<uint8_t> copy;
        if (len > 0) {
            copy.resize(len, 0);
            if (buf) std::memcpy(copy.data(), buf, len);
        } else {
            copy.resize(1, 0);
        }
        sg_storage.push_back(std::move(copy));
        const void* pinned = (len > 0) ? sg_storage.back().data() : nullptr;

        binder_size_t off = static_cast<binder_size_t>(data.size());
        struct binder_buffer_object bbo {};
        bbo.hdr.type = BINDER_TYPE_PTR;
        bbo.flags = has_parent ? static_cast<uint32_t>(BINDER_BUFFER_FLAG_HAS_PARENT) : 0u;
        bbo.buffer = reinterpret_cast<binder_uintptr_t>(pinned);
        bbo.length = static_cast<binder_size_t>(len);
        bbo.parent = static_cast<binder_size_t>(parent_idx);
        bbo.parent_offset = static_cast<binder_size_t>(parent_off);
        writeBytesAligned(&bbo, sizeof(bbo));
        size_t obj_idx = offsets.size();
        offsets.push_back(off);
        return obj_idx;
    }

    void writeFdArrayObj(size_t num_fds, size_t parent_idx, size_t parent_off) {
        binder_size_t off = static_cast<binder_size_t>(data.size());
        struct binder_fd_array_object fda {};
        fda.hdr.type = BINDER_TYPE_FDA;
        fda.pad = 0;
        fda.num_fds = static_cast<binder_size_t>(num_fds);
        fda.parent = static_cast<binder_size_t>(parent_idx);
        fda.parent_offset = static_cast<binder_size_t>(parent_off);
        writeBytesAligned(&fda, sizeof(fda));
        offsets.push_back(off);
    }

    void writeEmbeddedNativeHandle(const int* fds, uint32_t num_fds, const int* ints, uint32_t num_ints,
                                   size_t parent_idx, size_t parent_off) {
        const size_t nh_bytes = 12u + (static_cast<size_t>(num_fds) + num_ints) * sizeof(int);
        writeUint64(nh_bytes);
        std::vector<uint8_t> nh_raw(nh_bytes, 0);
        int* fields = reinterpret_cast<int*>(nh_raw.data());
        fields[0] = 12;
        fields[1] = static_cast<int>(num_fds);
        fields[2] = static_cast<int>(num_ints);
        for (uint32_t i = 0; i < num_fds; ++i) {
            fields[3 + i] = fds[i];
        }
        for (uint32_t i = 0; i < num_ints; ++i) {
            fields[3 + num_fds + i] = ints[i];
        }
        size_t nh_idx = writeBufferObj(nh_raw.data(), nh_raw.size(), true, parent_idx, parent_off);
        writeFdArrayObj(num_fds, nh_idx, 12u);
    }

    void writeHidlString(const std::string& s) {
        HidlStringWire wire {};
        wire.mSize = static_cast<uint32_t>(s.size());
        wire.mOwnsBuffer = 0;
        size_t idx = writeBufferObj(&wire, sizeof(wire), false, 0, 0);
        writeBufferObj(s.c_str(), s.size() + 1u, true, idx, 0);
    }

    void writeHidlStringVec(const std::vector<std::string>& items) {
        HidlVecWire vec_wire {};
        vec_wire.mSize = static_cast<uint32_t>(items.size());
        vec_wire.mOwnsBuffer = 0;
        size_t vec_idx = writeBufferObj(&vec_wire, sizeof(vec_wire), false, 0, 0);
        std::vector<HidlStringWire> arr(items.size());
        for (size_t i = 0; i < items.size(); ++i) {
            arr[i].mBuffer = 0;
            arr[i].mSize = static_cast<uint32_t>(items[i].size());
            arr[i].mOwnsBuffer = 0;
        }
        size_t arr_idx = writeBufferObj(arr.data(), arr.size() * sizeof(HidlStringWire), true, vec_idx, 0);
        for (size_t i = 0; i < items.size(); ++i) {
            writeBufferObj(items[i].c_str(), items[i].size() + 1u, true, arr_idx, i * sizeof(HidlStringWire));
        }
    }

    void writeHashChain(size_t count) {
        HidlVecWire vec_wire {};
        vec_wire.mSize = static_cast<uint32_t>(count);
        vec_wire.mOwnsBuffer = 0;
        size_t vec_idx = writeBufferObj(&vec_wire, sizeof(vec_wire), false, 0, 0);
        std::vector<uint8_t> zeros(count * 32u, 0);
        writeBufferObj(zeros.data(), zeros.size(), true, vec_idx, 0);
    }

    template <typename T>
    void writeHidlPrimitiveVec(const std::vector<T>& items) {
        HidlVecWire vec_wire {};
        vec_wire.mSize = static_cast<uint32_t>(items.size());
        vec_wire.mOwnsBuffer = 0;
        size_t vec_idx = writeBufferObj(&vec_wire, sizeof(vec_wire), false, 0, 0);
        // libhwbinder reads the embedded buffer object even when the vector is empty.
        writeBufferObj(items.data(), items.size() * sizeof(T), true, vec_idx, 0);
    }

    void writeHidlHandleVec(const std::vector<HyperVmGrallocHandle>& handles) {
        HidlVecWire vec_wire {};
        vec_wire.mSize = static_cast<uint32_t>(handles.size());
        vec_wire.mOwnsBuffer = 0;
        size_t vec_idx = writeBufferObj(&vec_wire, sizeof(vec_wire), false, 0, 0);
        std::vector<HidlHandleWire> h_arr(handles.size());
        size_t arr_idx = writeBufferObj(h_arr.data(), h_arr.size() * sizeof(HidlHandleWire), true, vec_idx, 0);
        for (size_t i = 0; i < handles.size(); ++i) {
            const HyperVmGrallocHandle& h = handles[i];
            const int* ints = reinterpret_cast<const int*>(&h.magic);
            writeEmbeddedNativeHandle(&h.fd, 1u, ints, 10u, arr_idx, i * sizeof(HidlHandleWire));
        }
    }

    void writeMQDescriptorSync(int fd, uint64_t ring_bytes) {
        MQDescriptorSyncWire mq {};
        mq.mGrantors.mSize = 3;
        mq.mGrantors.mOwnsBuffer = 0;
        mq.mQuantum = 4;
        mq.mFlags = 1; /* kSynchronizedReadWrite */
        size_t mq_idx = writeBufferObj(&mq, sizeof(mq), false, 0, 0);

        GrantorDescriptorWire grantors[3] {};
        grantors[0].flags = 0;
        grantors[0].fdIndex = 0;
        grantors[0].offset = 0;
        grantors[0].extent = 8;

        grantors[1].flags = 0;
        grantors[1].fdIndex = 0;
        grantors[1].offset = 8;
        grantors[1].extent = 8;

        grantors[2].flags = 0;
        grantors[2].fdIndex = 0;
        grantors[2].offset = 64;
        grantors[2].extent = ring_bytes;

        writeBufferObj(grantors, sizeof(grantors), true, mq_idx, 0);
        writeEmbeddedNativeHandle(&fd, 1u, nullptr, 0u, mq_idx, offsetof(MQDescriptorSyncWire, mHandle));
    }

    void writeEmptyMQDescriptorSync() {
        MQDescriptorSyncWire mq {};
        mq.mQuantum = sizeof(uint32_t);
        mq.mFlags = 1;
        const size_t parent = writeBufferObj(&mq, sizeof(mq), false, 0, 0);
        writeBufferObj(nullptr, 0, true, parent, 0);
        writeUint64(0); // Null native handle.
    }
};

class HidlParcelReader {
public:
    const uint8_t* data = nullptr;
    size_t data_size = 0;
    const binder_size_t* offsets = nullptr;
    size_t offsets_count = 0;
    size_t cursor = 0;
    size_t obj_cursor = 0;

    HidlParcelReader(const uint8_t* d, size_t ds, const binder_size_t* o, size_t os)
        : data(d), data_size(ds), offsets(o), offsets_count(os / sizeof(binder_size_t)) {}

    bool readBytesAligned(void* dst, size_t len) {
        size_t padded = (len + 3u) & ~size_t(3u);
        if (cursor + padded > data_size) return false;
        if (len > 0 && dst) std::memcpy(dst, data + cursor, len);
        cursor += padded;
        return true;
    }

    bool readInt32(int32_t* out) { return readBytesAligned(out, sizeof(*out)); }
    bool readUint32(uint32_t* out) { return readBytesAligned(out, sizeof(*out)); }
    bool readInt64(int64_t* out) { return readBytesAligned(out, sizeof(*out)); }
    bool readUint64(uint64_t* out) { return readBytesAligned(out, sizeof(*out)); }
    bool readBool(bool* out) {
        int32_t v = 0;
        if (!readInt32(&v)) return false;
        if (out) *out = (v != 0);
        return true;
    }

    bool readCString(std::string* out) {
        if (cursor >= data_size) return false;
        const char* s = reinterpret_cast<const char*>(data + cursor);
        size_t max_len = data_size - cursor;
        size_t n = strnlen(s, max_len);
        if (n >= max_len) return false;
        if (out) out->assign(s, n);
        size_t padded = ((n + 1u) + 3u) & ~size_t(3u);
        if (cursor + padded > data_size) return false;
        cursor += padded;
        return true;
    }

    template <typename T>
    bool readObject(T* out) {
        if (!offsets || obj_cursor >= offsets_count) return false;
        binder_size_t offset = 0;
        std::memcpy(&offset, reinterpret_cast<const uint8_t*>(offsets) +
                                  obj_cursor * sizeof(offset), sizeof(offset));
        if (offset != cursor || !readBytesAligned(out, sizeof(*out))) return false;
        ++obj_cursor;
        return true;
    }

    bool readStrongBinder(uint32_t* out_handle) {
        struct flat_binder_object object {};
        if (!readObject(&object) || object.hdr.type != BINDER_TYPE_HANDLE) return false;
        *out_handle = object.handle;
        return true;
    }

    bool readBufferPtr(const void** out, size_t expected, bool embedded = false,
                       size_t parent = 0, size_t parent_offset = 0) {
        struct binder_buffer_object object {};
        const uint32_t flags = embedded ? BINDER_BUFFER_FLAG_HAS_PARENT : 0;
        if (!readObject(&object) || object.hdr.type != BINDER_TYPE_PTR ||
            object.length != expected || object.flags != flags ||
            (embedded && (object.parent != parent || object.parent_offset != parent_offset)) ||
            (expected != 0 && object.buffer == 0)) return false;
        *out = reinterpret_cast<const void*>(static_cast<uintptr_t>(object.buffer));
        return true;
    }

    template <typename T>
    bool readVectorBytes(const HidlVecWire& vector, size_t parent, const void** out) {
        return vector.mSize <= SIZE_MAX / sizeof(T) &&
               readBufferPtr(out, static_cast<size_t>(vector.mSize) * sizeof(T), true, parent);
    }

    bool readHidlU32Vec(std::vector<uint32_t>* out) {
        const size_t parent = obj_cursor;
        const void* ptr = nullptr;
        if (!readBufferPtr(&ptr, sizeof(HidlVecWire))) return false;
        HidlVecWire wire {};
        std::memcpy(&wire, ptr, sizeof(wire));
        const void* contents = nullptr;
        if (!readVectorBytes<uint32_t>(wire, parent, &contents)) return false;
        out->resize(wire.mSize);
        if (!out->empty()) std::memcpy(out->data(), contents, out->size() * sizeof(uint32_t));
        return true;
    }

    bool readEmbeddedNativeHandle(size_t parent, size_t parent_offset, const int** out) {
        uint64_t size = 0;
        if (!readUint64(&size)) return false;
        *out = nullptr;
        if (size == 0) return true;
        constexpr size_t header_size = 3 * sizeof(int);
        if (size < header_size || size > header_size + (64 + 1024) * sizeof(int)) return false;

        const size_t handle_idx = obj_cursor;
        const void* contents = nullptr;
        if (!readBufferPtr(&contents, size, true, parent, parent_offset)) return false;
        int header[3];
        std::memcpy(header, contents, sizeof(header));
        const int fd_count = header[1];
        const int int_count = header[2];
        if (header[0] != static_cast<int>(kNativeHandleVersion) ||
            fd_count < 0 || fd_count > 64 || int_count < 0 || int_count > 1024 ||
            size != header_size + static_cast<size_t>(fd_count + int_count) * sizeof(int)) {
            return false;
        }
        struct binder_fd_array_object fd_array {};
        if (!readObject(&fd_array) || fd_array.hdr.type != BINDER_TYPE_FDA ||
            fd_array.num_fds != static_cast<size_t>(fd_count) || fd_array.parent != handle_idx ||
            fd_array.parent_offset != header_size) return false;
        *out = static_cast<const int*>(contents);
        return true;
    }

    bool readMQDescriptorSync(MQDescriptorSyncWire* out_mq, std::vector<GrantorDescriptorWire>* grants,
                              std::vector<int>* fds) {
        const size_t parent = obj_cursor;
        const void* descriptor = nullptr;
        if (!readBufferPtr(&descriptor, sizeof(*out_mq))) return false;
        std::memcpy(out_mq, descriptor, sizeof(*out_mq));
        if (out_mq->mGrantors.mSize > 4) return false;
        const void* contents = nullptr;
        if (!readVectorBytes<GrantorDescriptorWire>(out_mq->mGrantors, parent, &contents)) return false;
        const int* handle = nullptr;
        if (!readEmbeddedNativeHandle(parent, offsetof(MQDescriptorSyncWire, mHandle), &handle)) return false;
        grants->resize(out_mq->mGrantors.mSize);
        if (!grants->empty()) std::memcpy(grants->data(), contents, grants->size() * sizeof((*grants)[0]));
        fds->clear();
        if (handle) fds->assign(handle + 3, handle + 3 + handle[1]);
        return true;
    }

    bool readHidlHandleVec(std::vector<const int*>* out) {
        const size_t parent = obj_cursor;
        const void* ptr = nullptr;
        if (!readBufferPtr(&ptr, sizeof(HidlVecWire))) return false;
        HidlVecWire vector {};
        std::memcpy(&vector, ptr, sizeof(vector));
        const size_t array_idx = obj_cursor;
        const void* contents = nullptr;
        if (vector.mSize > offsets_count ||
            !readVectorBytes<HidlHandleWire>(vector, parent, &contents)) return false;
        out->clear();
        for (uint32_t i = 0; i < vector.mSize; ++i) {
            const int* handle = nullptr;
            if (!readEmbeddedNativeHandle(array_idx, i * sizeof(HidlHandleWire), &handle)) return false;
            out->push_back(handle);
        }
        return true;
    }

};

/* ============================================================================
 * Composer FMQ + Command Buffer Logic (Testable Pure Helper)
 * ============================================================================ */
struct FmqRing {
    int fd = -1;
    uint8_t* map_base = nullptr;
    size_t map_len = 0;
    std::atomic<uint64_t>* read_ptr = nullptr;
    std::atomic<uint64_t>* write_ptr = nullptr;
    uint32_t* ring = nullptr;
    size_t cap_words = 0;

    void reset() {
        if (map_base && map_base != MAP_FAILED && map_len > 0) {
            munmap(map_base, map_len);
        }
        if (fd >= 0) close(fd);
        fd = -1;
        map_base = nullptr;
        map_len = 0;
        read_ptr = nullptr;
        write_ptr = nullptr;
        ring = nullptr;
        cap_words = 0;
    }

    bool attachExisting(int passed_fd, uint32_t read_off, uint32_t write_off, uint32_t data_off, uint64_t extent) {
        constexpr uint64_t kMaxMappingBytes = 64u * 1024u * 1024u;
        if (passed_fd < 0 || extent == 0 || extent > kMaxMappingBytes ||
            read_off % alignof(uint64_t) || write_off % alignof(uint64_t) ||
            data_off % alignof(uint32_t) || extent % sizeof(uint32_t)) return false;
        const uint64_t data_end = data_off + extent;
        const uint64_t read_end = uint64_t{read_off} + sizeof(uint64_t);
        const uint64_t write_end = uint64_t{write_off} + sizeof(uint64_t);
        if (read_off == write_off || (read_off < data_end && data_off < read_end) ||
            (write_off < data_end && data_off < write_end)) return false;
        const uint64_t need = std::max({data_end, read_end, write_end});
        struct stat st {};
        if (need > kMaxMappingBytes || fstat(passed_fd, &st) != 0 ||
            (S_ISREG(st.st_mode) && st.st_size < static_cast<off_t>(need))) return false;
        const int new_fd = fcntl(passed_fd, F_DUPFD_CLOEXEC, 0);
        if (new_fd < 0) return false;
        void* m = mmap(nullptr, need, PROT_READ | PROT_WRITE, MAP_SHARED, new_fd, 0);
        if (m == MAP_FAILED) {
            close(new_fd);
            return false;
        }
        reset();
        fd = new_fd;
        map_base = static_cast<uint8_t*>(m);
        map_len = need;
        read_ptr = reinterpret_cast<std::atomic<uint64_t>*>(map_base + read_off);
        write_ptr = reinterpret_cast<std::atomic<uint64_t>*>(map_base + write_off);
        ring = reinterpret_cast<uint32_t*>(map_base + data_off);
        cap_words = static_cast<size_t>(extent / sizeof(uint32_t));
        return cap_words > 0;
    }

    bool allocateNew(size_t ring_bytes) {
        reset();
        size_t total = 64u + ring_bytes;
        fd = CreateSharedBufferFd("hypervm_composer_fmq", total);
        if (fd < 0) return false;
        void* m = mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (m == MAP_FAILED) {
            reset();
            return false;
        }
        std::memset(m, 0, total);
        map_base = static_cast<uint8_t*>(m);
        map_len = total;
        read_ptr = reinterpret_cast<std::atomic<uint64_t>*>(map_base + 0);
        write_ptr = reinterpret_cast<std::atomic<uint64_t>*>(map_base + 8);
        ring = reinterpret_cast<uint32_t*>(map_base + 64);
        cap_words = ring_bytes / sizeof(uint32_t);
        return true;
    }

    bool readWords(uint32_t count, std::vector<uint32_t>& out) {
        out.clear();
        if (!ring || cap_words == 0 || count == 0) return count == 0;
        uint64_t r = read_ptr->load(std::memory_order_acquire);
        uint64_t w = write_ptr->load(std::memory_order_acquire);
        // libfmq publishes byte positions, even for a queue of uint32_t.
        constexpr size_t word = sizeof(uint32_t);
        const uint64_t available = w - r;
        if (r % word || w % word || available / word > cap_words || count > available / word) return false;
        const size_t start = (r / word) % cap_words;
        out.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            out[i] = ring[(start + i) % cap_words];
        }
        read_ptr->store(r + count * word, std::memory_order_release);
        return true;
    }

    bool writeWords(const std::vector<uint32_t>& words) {
        if (words.empty()) return true;
        if (!ring || cap_words == 0) return false;
        uint64_t w = write_ptr->load(std::memory_order_acquire);
        uint64_t r = read_ptr->load(std::memory_order_acquire);
        constexpr size_t word = sizeof(uint32_t);
        const uint64_t used = (w - r) / word;
        if (r % word || w % word || used > cap_words || words.size() > cap_words - used) return false;
        const size_t start = (w / word) % cap_words;
        for (size_t i = 0; i < words.size(); ++i) {
            ring[(start + i) % cap_words] = words[i];
        }
        write_ptr->store(w + words.size() * word, std::memory_order_release);
        return true;
    }
};

/* ============================================================================
 * HIDL Server Objects & Hwbinder Transport
 * ============================================================================ */
class HidlServerObject {
public:
    virtual ~HidlServerObject() = default;
    virtual std::vector<std::string> interfaceChain() const = 0;
    virtual const char* descriptor() const = 0;
    virtual bool onTransact(uint32_t code, HidlParcelReader& data, HidlParcelWriter& reply) = 0;
};

class HwbinderTransport {
public:
    int binder_fd = -1;
    void* mapped_base = nullptr;
    size_t mapped_size = 2u * 1024u * 1024u;
    std::mutex reg_mutex;
    std::vector<HidlServerObject*> owned_objects;

    bool init() {
        binder_fd = open("/dev/hwbinder", O_RDWR | O_CLOEXEC);
        if (binder_fd < 0) {
            fprintf(stderr, "[hypervm_treble_hal] open(/dev/hwbinder) failed: %s\n", strerror(errno));
            return false;
        }
        mapped_base = mmap(nullptr, mapped_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, binder_fd, 0);
        if (mapped_base == MAP_FAILED) {
            mapped_base = nullptr;
        }
        struct binder_version ver {};
        ioctl(binder_fd, BINDER_VERSION, &ver);
        size_t max_threads = 4;
        ioctl(binder_fd, BINDER_SET_MAX_THREADS, &max_threads);
        return true;
    }

    void trackObject(HidlServerObject* obj) {
        std::lock_guard<std::mutex> lk(reg_mutex);
        owned_objects.push_back(obj);
    }

    bool handleBaseOrServiceTx(HidlServerObject* target, uint32_t code, HidlParcelReader& in, HidlParcelWriter& out) {
        if (!target) return false;
        switch (code) {
            case kHidlDescriptorChainTxn: {
                out.writeStatusOk();
                out.writeHidlStringVec(target->interfaceChain());
                return true;
            }
            case kHidlGetDescriptorTxn: {
                out.writeStatusOk();
                out.writeHidlString(target->descriptor());
                return true;
            }
            case kHidlHashChainTxn: {
                out.writeStatusOk();
                out.writeHashChain(target->interfaceChain().size());
                return true;
            }
            case kHidlPingTxn:
            case kHidlSetHalInstrTxn:
            case kHidlSyspropsChangedTxn:
            case kHidlDebugTxn: {
                out.writeStatusOk();
                return true;
            }
            case kHidlLinkToDeathTxn:
            case kHidlUnlinkToDeathTxn: {
                out.writeStatusOk();
                out.writeBool(true);
                return true;
            }
            case kHidlGetRefInfoTxn: {
                DebugInfoWire di {};
                di.pid = static_cast<int32_t>(getpid());
                di.ptr = reinterpret_cast<uint64_t>(target);
                di.arch = 1; /* IS_64BIT */
                out.writeStatusOk();
                out.writeBufferObj(&di, sizeof(di), false, 0, 0);
                return true;
            }
            default:
                return target->onTransact(code, in, out);
        }
    }

    bool processIncomingReadBuffer(const uint8_t* rbuf, size_t rlen, bool* out_got_reply, HidlParcelWriter* reply_copy) {
        size_t pos = 0;
        while (pos + sizeof(uint32_t) <= rlen) {
            uint32_t br = 0;
            std::memcpy(&br, rbuf + pos, sizeof(br));
            pos += sizeof(br);

            switch (br) {
                case BR_NOOP:
                case BR_TRANSACTION_COMPLETE:
                    break;
                case BR_DEAD_REPLY:
                case BR_FAILED_REPLY:
                    if (out_got_reply) *out_got_reply = true;
                    return false;
                case BR_INCREFS:
                case BR_ACQUIRE:
                case BR_RELEASE:
                case BR_DECREFS: {
                    if (pos + sizeof(struct binder_ptr_cookie) <= rlen) {
                        pos += sizeof(struct binder_ptr_cookie);
                    }
                    break;
                }
                case BR_DEAD_BINDER: {
                    if (pos + sizeof(binder_uintptr_t) <= rlen) {
                        pos += sizeof(binder_uintptr_t);
                    }
                    break;
                }
                case BR_REPLY: {
                    if (pos + sizeof(struct binder_transaction_data) > rlen) break;
                    struct binder_transaction_data tr {};
                    std::memcpy(&tr, rbuf + pos, sizeof(tr));
                    pos += sizeof(tr);
                    if (reply_copy && tr.data.ptr.buffer) {
                        const uint8_t* dp = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(tr.data.ptr.buffer));
                        reply_copy->data.assign(dp, dp + tr.data_size);
                    }
                    if (tr.data.ptr.buffer) {
                        freeBuffer(tr.data.ptr.buffer);
                    }
                    if (out_got_reply) *out_got_reply = true;
                    return true;
                }
                case BR_TRANSACTION: {
                    if (pos + sizeof(struct binder_transaction_data) > rlen) break;
                    struct binder_transaction_data tr {};
                    std::memcpy(&tr, rbuf + pos, sizeof(tr));
                    pos += sizeof(tr);

                    auto* target = reinterpret_cast<HidlServerObject*>(static_cast<uintptr_t>(tr.target.ptr));
                    const uint8_t* dp = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(tr.data.ptr.buffer));
                    const binder_size_t* op = reinterpret_cast<const binder_size_t*>(static_cast<uintptr_t>(tr.data.ptr.offsets));
                    HidlParcelReader reader(dp, tr.data_size, op, tr.offsets_size);
                    HidlParcelWriter reply;

                    bool ok = handleBaseOrServiceTx(target, tr.code, reader, reply);
                    if (!ok) {
                        fprintf(stderr, "[GUEST/E/HyperVM-TrebleHAL] Rejected %s transaction %u\n",
                                target ? target->descriptor() : "(unknown)", tr.code);
                        reply.writeInt32(-38 /* UNKNOWN_ERROR / fallback */);
                    }

                    bool is_oneway = (tr.flags & TF_ONE_WAY) != 0;
                    if (!is_oneway) {
                        sendReply(reply);
                    }
                    if (tr.data.ptr.buffer) {
                        freeBuffer(tr.data.ptr.buffer);
                    }
                    break;
                }
                default:
                    pos = rlen;
                    break;
            }
        }
        return true;
    }

    void freeBuffer(binder_uintptr_t ptr) {
        uint8_t wbuf[sizeof(uint32_t) + sizeof(binder_uintptr_t)];
        uint32_t cmd = BC_FREE_BUFFER;
        std::memcpy(wbuf, &cmd, sizeof(cmd));
        std::memcpy(wbuf + sizeof(cmd), &ptr, sizeof(ptr));
        struct binder_write_read bwr {};
        bwr.write_size = sizeof(wbuf);
        bwr.write_buffer = reinterpret_cast<binder_uintptr_t>(wbuf);
        ioctl(binder_fd, BINDER_WRITE_READ, &bwr);
    }

    bool sendReply(const HidlParcelWriter& reply) {
        struct binder_transaction_data tr {};
        tr.flags = 0;
        tr.data_size = reply.data.size();
        tr.offsets_size = reply.offsets.size() * sizeof(binder_size_t);
        tr.data.ptr.buffer = reinterpret_cast<binder_uintptr_t>(reply.data.empty() ? nullptr : reply.data.data());
        tr.data.ptr.offsets = reinterpret_cast<binder_uintptr_t>(reply.offsets.empty() ? nullptr : reply.offsets.data());

        uint8_t wbuf[sizeof(uint32_t) + sizeof(tr)];
        uint32_t cmd = BC_REPLY;
        std::memcpy(wbuf, &cmd, sizeof(cmd));
        std::memcpy(wbuf + sizeof(cmd), &tr, sizeof(tr));

        uint8_t rbuf[4096];
        struct binder_write_read bwr {};
        bwr.write_size = sizeof(wbuf);
        bwr.write_buffer = reinterpret_cast<binder_uintptr_t>(wbuf);
        bwr.read_size = sizeof(rbuf);
        bwr.read_buffer = reinterpret_cast<binder_uintptr_t>(rbuf);
        if (ioctl(binder_fd, BINDER_WRITE_READ, &bwr) != 0) return false;
        processIncomingReadBuffer(rbuf, static_cast<size_t>(bwr.read_consumed), nullptr, nullptr);
        return true;
    }

    bool transact(uint32_t handle, uint32_t code, const HidlParcelWriter& req, HidlParcelWriter* out_reply, bool oneway) {
        struct binder_transaction_data tr {};
        tr.target.handle = handle;
        tr.code = code;
        tr.flags = oneway ? static_cast<uint32_t>(TF_ONE_WAY) : 0u;
        tr.data_size = req.data.size();
        tr.offsets_size = req.offsets.size() * sizeof(binder_size_t);
        tr.data.ptr.buffer = reinterpret_cast<binder_uintptr_t>(req.data.empty() ? nullptr : req.data.data());
        tr.data.ptr.offsets = reinterpret_cast<binder_uintptr_t>(req.offsets.empty() ? nullptr : req.offsets.data());

        uint8_t wbuf[sizeof(uint32_t) + sizeof(tr)];
        uint32_t cmd = BC_TRANSACTION;
        std::memcpy(wbuf, &cmd, sizeof(cmd));
        std::memcpy(wbuf + sizeof(cmd), &tr, sizeof(tr));

        uint8_t rbuf[4096];
        struct binder_write_read bwr {};
        bwr.write_size = sizeof(wbuf);
        bwr.write_buffer = reinterpret_cast<binder_uintptr_t>(wbuf);
        bwr.read_size = sizeof(rbuf);
        bwr.read_buffer = reinterpret_cast<binder_uintptr_t>(rbuf);
        if (ioctl(binder_fd, BINDER_WRITE_READ, &bwr) != 0) return false;

        bool got_reply = false;
        if (!processIncomingReadBuffer(rbuf, static_cast<size_t>(bwr.read_consumed), &got_reply, out_reply)) {
            return false;
        }
        if (oneway || got_reply) return true;

        for (int tries = 0; tries < 256 && !got_reply; ++tries) {
            struct binder_write_read rbwr {};
            rbwr.read_size = sizeof(rbuf);
            rbwr.read_buffer = reinterpret_cast<binder_uintptr_t>(rbuf);
            if (ioctl(binder_fd, BINDER_WRITE_READ, &rbwr) != 0) return false;
            if (!processIncomingReadBuffer(rbuf, static_cast<size_t>(rbwr.read_consumed), &got_reply, out_reply)) {
                return false;
            }
        }
        return got_reply;
    }

    bool registerService(HidlServerObject* obj, const char* instance_name) {
        trackObject(obj);
        HidlParcelWriter req;
        req.writeCString("android.hidl.manager@1.0::IServiceManager");
        req.writeHidlString(instance_name ? instance_name : "default");
        req.writeStrongBinder(reinterpret_cast<uint64_t>(obj), reinterpret_cast<uint64_t>(obj));

        HidlParcelWriter reply;
        if (!transact(0u, kSmAddTxn, req, &reply, false)) return false;
        if (reply.data.size() >= 8) {
            int32_t st = 0, ok = 0;
            std::memcpy(&st, reply.data.data(), 4);
            std::memcpy(&ok, reply.data.data() + 4, 4);
            return st == 0 && ok != 0;
        }
        return false;
    }

    void enterLooper(bool pooled) {
        uint32_t cmd = pooled ? BC_REGISTER_LOOPER : BC_ENTER_LOOPER;
        uint8_t rbuf[4096];
        struct binder_write_read bwr {};
        bwr.write_size = sizeof(cmd);
        bwr.write_buffer = reinterpret_cast<binder_uintptr_t>(&cmd);
        bwr.read_size = sizeof(rbuf);
        bwr.read_buffer = reinterpret_cast<binder_uintptr_t>(rbuf);
        ioctl(binder_fd, BINDER_WRITE_READ, &bwr);
        processIncomingReadBuffer(rbuf, static_cast<size_t>(bwr.read_consumed), nullptr, nullptr);

        while (true) {
            struct binder_write_read loop_bwr {};
            loop_bwr.read_size = sizeof(rbuf);
            loop_bwr.read_buffer = reinterpret_cast<binder_uintptr_t>(rbuf);
            if (ioctl(binder_fd, BINDER_WRITE_READ, &loop_bwr) != 0) {
                if (errno == EINTR) continue;
                break;
            }
            processIncomingReadBuffer(rbuf, static_cast<size_t>(loop_bwr.read_consumed), nullptr, nullptr);
        }
    }
};

static HwbinderTransport g_transport;

/* ============================================================================
 * 1. android.hardware.configstore@1.1::ISurfaceFlingerConfigs
 * ============================================================================ */
class ConfigStoreService : public HidlServerObject {
public:
    std::vector<std::string> interfaceChain() const override {
        return {
            "android.hardware.configstore@1.1::ISurfaceFlingerConfigs",
            "android.hardware.configstore@1.0::ISurfaceFlingerConfigs",
            "android.hidl.base@1.0::IBase",
        };
    }
    const char* descriptor() const override {
        return "android.hardware.configstore@1.1::ISurfaceFlingerConfigs";
    }
    bool onTransact(uint32_t code, HidlParcelReader& data, HidlParcelWriter& reply) override {
        std::string iface;
        if (!data.readCString(&iface)) return false;

        auto writeOptBool = [&](uint8_t specified, uint8_t value) {
            OptionalBoolWire ob { specified, value };
            reply.writeStatusOk();
            reply.writeBufferObj(&ob, sizeof(ob), false, 0, 0);
            return true;
        };
        auto writeOptInt64 = [&](uint8_t specified, int64_t value) {
            OptionalInt64Wire oi {};
            oi.specified = specified;
            oi.value = value;
            reply.writeStatusOk();
            reply.writeBufferObj(&oi, sizeof(oi), false, 0, 0);
            return true;
        };
        auto writeOptUInt64 = [&](uint8_t specified, uint64_t value) {
            OptionalUInt64Wire ou {};
            ou.specified = specified;
            ou.value = value;
            reply.writeStatusOk();
            reply.writeBufferObj(&ou, sizeof(ou), false, 0, 0);
            return true;
        };

        switch (code) {
            case kCfgVsyncEventPhaseOffsetNs:       return writeOptInt64(1, 1000000);
            case kCfgVsyncSfEventPhaseOffsetNs:     return writeOptInt64(1, 1000000);
            case kCfgUseContextPriority:            return writeOptBool(1, 0);
            case kCfgHasWideColorDisplay:           return writeOptBool(1, 0);
            case kCfgHasHdrDisplay:                 return writeOptBool(1, 0);
            case kCfgPresentTimeOffsetFromVsyncNs:  return writeOptInt64(1, 0);
            case kCfgUseHwcForRgbToYuv:             return writeOptBool(1, 0);
            case kCfgMaxVirtualDisplaySize:         return writeOptUInt64(1, 0);
            case kCfgHasSyncFramework:              return writeOptBool(1, 1);
            case kCfgUseVrFlinger:                  return writeOptBool(1, 0);
            case kCfgMaxFrameBufferAcquiredBuffers: return writeOptInt64(1, 3);
            case kCfgStartGraphicsAllocatorService: return writeOptBool(1, 0);
            case kCfgPrimaryDisplayOrientation: {
                OptionalOrientationWire oo {};
                oo.specified = 1;
                oo.value = 0; /* ORIENTATION_0 */
                reply.writeStatusOk();
                reply.writeBufferObj(&oo, sizeof(oo), false, 0, 0);
                return true;
            }
            default:
                return false;
        }
    }
};

/* ============================================================================
 * 2. android.hardware.graphics.allocator@2.0::IAllocator
 * ============================================================================ */
class AllocatorService : public HidlServerObject {
public:
    std::vector<std::string> interfaceChain() const override {
        return {
            "android.hardware.graphics.allocator@2.0::IAllocator",
            "android.hidl.base@1.0::IBase",
        };
    }
    const char* descriptor() const override {
        return "android.hardware.graphics.allocator@2.0::IAllocator";
    }
    bool onTransact(uint32_t code, HidlParcelReader& data, HidlParcelWriter& reply) override {
        std::string iface;
        if (!data.readCString(&iface)) return false;

        if (code == kAllocDumpDebugInfoTxn) {
            reply.writeStatusOk();
            reply.writeHidlString("HyperVM Virtual Allocator 2.0 (Ashmem/Memfd)\n");
            return true;
        }
        if (code == kAllocAllocateTxn) {
            std::vector<uint32_t> desc;
            uint32_t count = 0;
            if (!data.readHidlU32Vec(&desc) || !data.readUint32(&count)) return false;

            uint32_t width = (desc.size() >= 1 && desc[0] > 0) ? desc[0] : 720u;
            uint32_t height = (desc.size() >= 2 && desc[1] > 0) ? desc[1] : 1440u;
            uint32_t format = (desc.size() >= 4 && desc[3] > 0) ? desc[3] : 1u;
            if (width > 4096u || height > 4096u || count == 0 || count > 16u) {
                reply.writeStatusOk();
                reply.writeInt32(3 /* BAD_VALUE */);
                reply.writeUint32(0);
                reply.writeHidlHandleVec({});
                return true;
            }

            const uint32_t stride = (width + 15u) & ~15u;
            const uint64_t size_bytes = static_cast<uint64_t>(stride) * static_cast<uint64_t>(height) * 4ull;

            std::vector<HyperVmGrallocHandle> handles;
            handles.reserve(count);
            bool oom = false;
            for (uint32_t i = 0; i < count; ++i) {
                int fd = CreateSharedBufferFd("hypervm_alloc20", static_cast<size_t>(size_bytes));
                if (fd < 0) {
                    oom = true;
                    break;
                }
                reply.owned_fds.push_back(fd);

                HyperVmGrallocHandle h {};
                h.version = static_cast<int>(kNativeHandleVersion);
                h.numFds = 1;
                h.numInts = 10;
                h.fd = fd;
                h.magic = kGrallocHandleMagic;
                h.width = width;
                h.height = height;
                h.stride = stride;
                h.format = format;
                h.reserved = 0;
                h.size_bytes = size_bytes;
                h.mapped_ptr = nullptr;
                handles.push_back(h);
            }
            if (oom) {
                reply.writeStatusOk();
                reply.writeInt32(5 /* NO_RESOURCES */);
                reply.writeUint32(0);
                reply.writeHidlHandleVec({});
                return true;
            }
            reply.writeStatusOk();
            reply.writeInt32(0 /* NONE */);
            reply.writeUint32(stride);
            reply.writeHidlHandleVec(handles);
            return true;
        }
        return false;
    }
};

/* ============================================================================
 * 3. android.hardware.graphics.composer@2.1::IComposerClient & IComposer
 * ============================================================================ */
static bool SendPrimaryHotplug(uint32_t handle) {
    HidlParcelWriter req;
    req.writeCString("android.hardware.graphics.composer@2.1::IComposerCallback");
    req.writeUint64(0u); /* primary display */
    req.writeInt32(1);   /* IComposerCallback::Connection::CONNECTED */
    HidlParcelWriter reply;
    if (!g_transport.transact(handle, kCbOnHotplugTxn, req, &reply, false) ||
        reply.data.size() < sizeof(int32_t)) return false;
    int32_t status = 0;
    std::memcpy(&status, reply.data.data(), sizeof(status));
    return status == 0;
}

class ComposerClientService : public HidlServerObject {
public:
    std::mutex mu;
    uint64_t next_layer_id = 1;
    uint64_t next_vdisp_id = 100;
    uint32_t display_width = 720;
    uint32_t display_height = 1440;
    FmqRing input_fmq;
    FmqRing output_fmq;
    int shm_fd = -1;
    uint8_t* shm_base = nullptr;
    size_t shm_size = 0;

    struct CachedTarget {
        int fd;
        uint32_t width;
        uint32_t height;
        uint32_t stride;
        uint64_t bytes;
    };
    std::unordered_map<uint32_t, CachedTarget> active_targets;
    int current_target_fd = -1;
    uint32_t current_target_w = 0;
    uint32_t current_target_h = 0;
    uint32_t current_target_stride = 0;
    uint64_t current_target_bytes = 0;

    ComposerClientService() {
        ensureShm();
    }

    ~ComposerClientService() override {
        input_fmq.reset();
        output_fmq.reset();
        for (const auto& kv : active_targets) {
            close(kv.second.fd);
        }
        if (current_target_fd >= 0) close(current_target_fd);
        if (shm_base && shm_base != MAP_FAILED) munmap(shm_base, shm_size);
        if (shm_fd >= 0) close(shm_fd);
    }

    void ensureShm() {
        if (shm_base) return;
        const char* paths[] = { "/dev/hypervm/fb0.shm", "/data/hypervm/fb0.shm" };
        for (const char* p : paths) {
            shm_fd = open(p, O_RDWR | O_CLOEXEC);
            if (shm_fd >= 0) break;
        }
        if (shm_fd < 0) return;
        struct stat st {};
        if (fstat(shm_fd, &st) != 0 || static_cast<size_t>(st.st_size) < hypervm::kFrameHeaderSize) {
            close(shm_fd);
            shm_fd = -1;
            return;
        }
        shm_size = static_cast<size_t>(st.st_size);
        void* m = mmap(nullptr, shm_size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
        if (m == MAP_FAILED) {
            close(shm_fd);
            shm_fd = -1;
            return;
        }
        shm_base = static_cast<uint8_t*>(m);
        const auto* hdr = reinterpret_cast<const hypervm::HyperVmFrameHeader*>(shm_base);
        if (hdr->magic == hypervm::kFrameShmMagic && hdr->width > 0 && hdr->height > 0) {
            display_width = hdr->width;
            display_height = hdr->height;
        }
    }

    void presentCurrentTargetToShm() {
        ensureShm();
        if (!shm_base || current_target_fd < 0 || current_target_bytes == 0 ||
            current_target_bytes > (64ull * 1024ull * 1024ull)) {
            return;
        }
        struct stat st {};
        if (fstat(current_target_fd, &st) != 0 ||
            (S_ISREG(st.st_mode) && (st.st_size < 0 ||
             static_cast<uint64_t>(st.st_size) < current_target_bytes))) return;
        void* src = mmap(nullptr, static_cast<size_t>(current_target_bytes), PROT_READ, MAP_SHARED, current_target_fd, 0);
        if (src == MAP_FAILED) return;

        auto* hdr = reinterpret_cast<hypervm::HyperVmFrameHeader*>(shm_base);
        hypervm::PublishRgbaFrame(*hdr, shm_size, static_cast<const uint8_t*>(src),
                                  current_target_bytes, current_target_w, current_target_h,
                                  current_target_stride, NowNs());
        munmap(src, static_cast<size_t>(current_target_bytes));
    }

    std::vector<std::string> interfaceChain() const override {
        return {
            "android.hardware.graphics.composer@2.1::IComposerClient",
            "android.hidl.base@1.0::IBase",
        };
    }
    const char* descriptor() const override {
        return "android.hardware.graphics.composer@2.1::IComposerClient";
    }

    bool onTransact(uint32_t code, HidlParcelReader& data, HidlParcelWriter& reply) override {
        std::string iface;
        if (!data.readCString(&iface)) return false;

        if (code == kCliRegisterCallbackTxn) {
            uint32_t callback = 0;
            // Pie processes the initial hotplug as soon as registerCallback returns.
            // Deliver it synchronously without holding mu: the client may query the display.
            if (!data.readStrongBinder(&callback) || !SendPrimaryHotplug(callback)) {
                fprintf(stderr, "[GUEST/E/HyperVM-TrebleHAL] Primary display hotplug failed\n");
                return false;
            }
            reply.writeStatusOk();
            return true;
        }

        std::lock_guard<std::mutex> lk(mu);
        switch (code) {
            case kCliGetMaxVirtualDisplayCountTxn: {
                reply.writeStatusOk();
                reply.writeUint32(1);
                return true;
            }
            case kCliCreateVirtualDisplayTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeUint64(next_vdisp_id++);
                reply.writeInt32(1 /* RGBA_8888 */);
                return true;
            }
            case kCliDestroyVirtualDisplayTxn:
            case kCliDestroyLayerTxn:
            case kCliGetClientTargetSupportTxn:
            case kCliSetClientTargetSlotCountTxn:
            case kCliSetActiveConfigTxn:
            case kCliSetColorModeTxn:
            case kCliSetPowerModeTxn:
            case kCliSetVsyncEnabledTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                return true;
            }
            case kCliCreateLayerTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeUint64(next_layer_id++);
                return true;
            }
            case kCliGetActiveConfigTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeUint32(0);
                return true;
            }
            case kCliGetColorModesTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeHidlPrimitiveVec(std::vector<int32_t>{ 0 /* ColorMode::NATIVE */ });
                return true;
            }
            case kCliGetDisplayAttributeTxn: {
                uint64_t disp = 0;
                uint32_t cfg = 0;
                int32_t attr = 0;
                data.readUint64(&disp);
                data.readUint32(&cfg);
                data.readInt32(&attr);
                (void)disp; (void)cfg;
                int32_t val = 0;
                switch (attr) {
                    case 1 /* WIDTH */: val = static_cast<int32_t>(display_width); break;
                    case 2 /* HEIGHT */: val = static_cast<int32_t>(display_height); break;
                    case 3 /* VSYNC_PERIOD */: val = 16666666; break;
                    case 4 /* DPI_X */: val = 320000; break;
                    case 5 /* DPI_Y */: val = 320000; break;
                    default: val = 0; break;
                }
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeInt32(val);
                return true;
            }
            case kCliGetDisplayConfigsTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeHidlPrimitiveVec(std::vector<uint32_t>{ 0u });
                return true;
            }
            case kCliGetDisplayNameTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeHidlString("HyperVM Display");
                return true;
            }
            case kCliGetDisplayTypeTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeInt32(1 /* PHYSICAL */);
                return true;
            }
            case kCliGetDozeSupportTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeBool(false);
                return true;
            }
            case kCliGetHdrCapabilitiesTxn: {
                reply.writeStatusOk();
                reply.writeInt32(0);
                reply.writeHidlPrimitiveVec(std::vector<int32_t>{});
                reply.writeFloat(0.0f);
                reply.writeFloat(0.0f);
                reply.writeFloat(0.0f);
                return true;
            }
            case kCliSetInputCommandQueueTxn: {
                MQDescriptorSyncWire mq {};
                std::vector<GrantorDescriptorWire> grants;
                std::vector<int> fds;
                // Pie's composer uses a single shared fd for the two cursors and the command ring.
                const bool ok = data.readMQDescriptorSync(&mq, &grants, &fds) &&
                    mq.mQuantum == sizeof(uint32_t) && mq.mFlags == 1 &&
                    grants.size() >= 3 && fds.size() == 1 &&
                    grants[0].fdIndex == 0 && grants[1].fdIndex == 0 && grants[2].fdIndex == 0 &&
                    grants[0].extent == sizeof(uint64_t) && grants[1].extent == sizeof(uint64_t) &&
                    input_fmq.attachExisting(fds.front(), grants[0].offset, grants[1].offset,
                                              grants[2].offset, grants[2].extent);
                for (const int fd : fds) close(fd);
                reply.writeStatusOk();
                reply.writeInt32(ok ? 0 : 4 /* BAD_PARAMETER */);
                return true;
            }
            case kCliGetOutputCommandQueueTxn: {
                if (!output_fmq.ring) {
                    output_fmq.allocateNew(65536u);
                }
                reply.writeStatusOk();
                if (output_fmq.fd < 0) {
                    reply.writeInt32(6 /* NO_RESOURCES */);
                    reply.writeEmptyMQDescriptorSync();
                    return true;
                }
                reply.writeInt32(0);
                reply.writeMQDescriptorSync(output_fmq.fd, 65536u);
                return true;
            }
            case kCliExecuteCommandsTxn: {
                uint32_t in_len = 0;
                std::vector<const int*> in_handles;
                if (!data.readUint32(&in_len) || !data.readHidlHandleVec(&in_handles)) return false;

                std::vector<uint32_t> words;
                const bool received = input_fmq.readWords(in_len, words);

                std::vector<uint32_t> out_words;
                uint64_t display = 0;
                size_t i = 0;
                while (i < words.size()) {
                    uint32_t header = words[i++];
                    uint32_t opcode = header & ~0xffffu;
                    uint32_t len = header & 0xffffu;
                    if (len > words.size() - i) break;

                    if (opcode == kCmdSelectDisplay && len == 2) {
                        display = words[i] | (static_cast<uint64_t>(words[i + 1]) << 32);
                    } else if (display == 0 && opcode == kCmdSetClientTarget && len >= 4) {
                        const uint32_t slot = words[i];
                        const uint32_t buf_idx = words[i + 1];
                        const uint32_t fence_idx = words[i + 2];
                        if (current_target_fd >= 0) close(current_target_fd);
                        current_target_fd = -1;
                        bool use_target = buf_idx == static_cast<uint32_t>(-2) /* CACHED */;
                        if (slot < 64 && buf_idx < in_handles.size() && in_handles[buf_idx]) {
                            const auto* gh = reinterpret_cast<const HyperVmGrallocHandle*>(in_handles[buf_idx]);
                            if (gh->version == static_cast<int>(kNativeHandleVersion) &&
                                gh->numFds == 1 && gh->numInts >= 8 &&
                                gh->magic == kGrallocHandleMagic && gh->fd >= 0 &&
                                (gh->format == 1 || gh->format == 2) &&
                                hypervm::HasRgbaLayout(gh->width, gh->height, gh->stride, gh->size_bytes)) {
                                int cloned = fcntl(gh->fd, F_DUPFD_CLOEXEC, 0);
                                if (cloned >= 0) {
                                    auto it = active_targets.find(slot);
                                    if (it != active_targets.end()) close(it->second.fd);
                                    active_targets.insert_or_assign(slot, CachedTarget{
                                        cloned, gh->width, gh->height, gh->stride, gh->size_bytes});
                                    use_target = true;
                                }
                            }
                        }
                        auto target = active_targets.find(slot);
                        if (use_target && target != active_targets.end()) {
                            bool ready = fence_idx == static_cast<uint32_t>(-1);
                            if (fence_idx < in_handles.size() && in_handles[fence_idx] &&
                                in_handles[fence_idx][1] == 1) {
                                pollfd pfd{in_handles[fence_idx][3], POLLIN, 0};
                                int rc;
                                do { rc = poll(&pfd, 1, 1000); } while (rc < 0 && errno == EINTR);
                                ready = rc > 0 && (pfd.revents & POLLIN) != 0;
                            }
                            if (ready) {
                                const auto& t = target->second;
                                current_target_fd = fcntl(t.fd, F_DUPFD_CLOEXEC, 0);
                                current_target_w = t.width;
                                current_target_h = t.height;
                                current_target_stride = t.stride;
                                current_target_bytes = t.bytes;
                            }
                        }
                    } else if (display == 0 && opcode == kCmdPresentDisplay) {
                        presentCurrentTargetToShm();
                    } else if (display == 0 && opcode == kCmdPresentOrValidateDisplay) {
                        presentCurrentTargetToShm();
                        out_words.insert(out_words.end(), {kCmdSelectDisplay | 2u, 0u, 0u,
                            kCmdSetPresentOrValidateResult | 1u, 1u /* presented */});
                    }
                    i += len;
                }

                for (const int* nh : in_handles) {
                    if (!nh) continue;
                    int nfds = nh[1];
                    for (int f = 0; f < nfds && f < 64; ++f) {
                        if (nh[3 + f] >= 0) close(nh[3 + f]);
                    }
                }

                bool queue_changed = false;
                bool written = true;
                if (!out_words.empty()) {
                    if (!output_fmq.ring) {
                        queue_changed = output_fmq.allocateNew(65536u);
                    }
                    written = output_fmq.ring && output_fmq.writeWords(out_words);
                }
                uint32_t out_len = written ? static_cast<uint32_t>(out_words.size()) : 0u;

                reply.writeStatusOk();
                reply.writeInt32(received ? (written ? 0 : 6 /* NO_RESOURCES */) : 4 /* BAD_PARAMETER */);
                reply.writeBool(queue_changed);
                reply.writeUint32(out_len);
                reply.writeHidlHandleVec({});
                return true;
            }
            default:
                return false;
        }
    }
};

class ComposerService : public HidlServerObject {
public:
    std::vector<std::string> interfaceChain() const override {
        return {
            "android.hardware.graphics.composer@2.1::IComposer",
            "android.hidl.base@1.0::IBase",
        };
    }
    const char* descriptor() const override {
        return "android.hardware.graphics.composer@2.1::IComposer";
    }
    bool onTransact(uint32_t code, HidlParcelReader& data, HidlParcelWriter& reply) override {
        std::string iface;
        if (!data.readCString(&iface)) return false;

        switch (code) {
            case kCompGetCapabilitiesTxn: {
                reply.writeStatusOk();
                reply.writeHidlPrimitiveVec(std::vector<int32_t>{});
                return true;
            }
            case kCompDumpDebugInfoTxn: {
                reply.writeStatusOk();
                reply.writeHidlString("HyperVM Virtual Composer 2.1\n");
                return true;
            }
            case kCompCreateClientTxn: {
                auto* client = new ComposerClientService();
                g_transport.trackObject(client);
                reply.writeStatusOk();
                reply.writeInt32(0 /* NONE */);
                reply.writeStrongBinder(reinterpret_cast<uint64_t>(client), reinterpret_cast<uint64_t>(client));
                return true;
            }
            default:
                return false;
        }
    }
};

static void* PooledLooperThread(void*) {
    g_transport.enterLooper(true);
    return nullptr;
}

} // namespace

int main(int argc, char** argv) {
    if (!g_transport.init()) {
        return 1;
    }

    const char* bin = (argc > 0 && argv[0]) ? argv[0] : "hypervm_treble_hal";
    const char* slash = std::strrchr(bin, '/');
    const char* base = slash ? (slash + 1) : bin;
    const char* mode = base;
    if (argc > 2 && std::strcmp(argv[1], "--service") == 0) {
        mode = argv[2];
    }

    /* Start pooled binder worker threads BEFORE registerService() so hwservicemanager's
     * synchronous interfaceChain() callback never stalls waiting for a free looper thread. */
    for (int i = 0; i < 2; ++i) {
        pthread_t tid;
        if (pthread_create(&tid, nullptr, PooledLooperThread, nullptr) == 0) {
            pthread_detach(tid);
        }
    }
    usleep(20000);

    bool run_all = (argc > 1 && std::strcmp(argv[1], "--all") == 0);
    if (run_all || std::strstr(mode, "configstore") != nullptr) {
        auto* svc = new ConfigStoreService();
        bool ok = g_transport.registerService(svc, "default");
        fprintf(stderr, "[GUEST/I/HyperVM-TrebleHAL] configstore@1.1 register=%d\n", ok ? 1 : 0);
    }
    if (run_all || std::strstr(mode, "allocator") != nullptr) {
        auto* svc = new AllocatorService();
        bool ok = g_transport.registerService(svc, "default");
        fprintf(stderr, "[GUEST/I/HyperVM-TrebleHAL] graphics.allocator@2.0 register=%d\n", ok ? 1 : 0);
    }
    if (run_all || std::strstr(mode, "composer") != nullptr) {
        auto* svc = new ComposerService();
        bool ok = g_transport.registerService(svc, "default");
        fprintf(stderr, "[GUEST/I/HyperVM-TrebleHAL] graphics.composer@2.1 register=%d\n", ok ? 1 : 0);
    }

    fflush(stderr);
    g_transport.enterLooper(false);
    return 0;
}
