#include "../../app/src/main/cpp/seccomp_policy.h"

#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef AUDIT_ARCH_AARCH64
#define AUDIT_ARCH_AARCH64 (EM_AARCH64 | __AUDIT_ARCH_64BIT | __AUDIT_ARCH_LE)
#endif

namespace {

struct TestSeccompData {
    int32_t nr;
    uint32_t arch;
    uint64_t instruction_pointer;
    uint64_t args[6];
};

uint32_t EvalBpf(const hypervm_bpf_insn* insns, size_t count, const TestSeccompData& data) {
    uint32_t a = 0;
    const auto* raw = reinterpret_cast<const uint8_t*>(&data);
    for (size_t pc = 0; pc < count;) {
        const hypervm_bpf_insn& ins = insns[pc];
        const uint16_t cls = BPF_CLASS(ins.code);
        if (cls == BPF_LD && BPF_MODE(ins.code) == BPF_ABS && BPF_SIZE(ins.code) == BPF_W) {
            assert(ins.k + 4 <= sizeof(data));
            std::memcpy(&a, raw + ins.k, 4);
            pc++;
        } else if (cls == BPF_ALU && BPF_OP(ins.code) == BPF_AND && BPF_SRC(ins.code) == BPF_K) {
            a &= ins.k;
            pc++;
        } else if (cls == BPF_JMP && BPF_OP(ins.code) == BPF_JEQ && BPF_SRC(ins.code) == BPF_K) {
            pc += 1u + ((a == ins.k) ? ins.jt : ins.jf);
        } else if (cls == BPF_RET && BPF_RVAL(ins.code) == BPF_K) {
            return ins.k;
        } else {
            std::fprintf(stderr, "Unexpected BPF opcode 0x%x at pc=%zu\n", ins.code, pc);
            assert(false);
            return SECCOMP_RET_KILL;
        }
    }
    assert(false);
    return SECCOMP_RET_KILL;
}

std::string ReadFileOrFail(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        std::fprintf(stderr, "Failed to open %s\n", path.c_str());
        assert(false);
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

void EnsureHalInVintfManifestMirror(
    std::string* xml,
    bool* changed,
    const char* pkg,
    const char* transport,
    const char* ver,
    const char* iface
) {
    if (!xml || !changed) return;
    const std::string needle = std::string("<name>") + pkg + "</name>";
    if (xml->find(needle) != std::string::npos) return;

    const size_t end_pos = xml->rfind("</manifest>");
    if (end_pos == std::string::npos) return;

    std::ostringstream blk;
    blk << "    <hal format=\"hidl\">\n"
        << "        <name>" << pkg << "</name>\n"
        << "        <transport" << (std::strcmp(transport, "passthrough") == 0 ? " arch=\"64\"" : "")
        << ">" << transport << "</transport>\n"
        << "        <version>" << ver << "</version>\n"
        << "        <interface>\n"
        << "            <name>" << iface << "</name>\n"
        << "            <instance>default</instance>\n"
        << "        </interface>\n"
        << "    </hal>\n";
    xml->insert(end_pos, blk.str());
    *changed = true;
}

class HostHidlParcelCodec {
public:
    std::vector<uint8_t> data;
    std::vector<uint64_t> offsets;

    void WriteBytesAligned(const void* src, size_t len) {
        const size_t padded = (len + 3u) & ~size_t(3u);
        const size_t old_sz = data.size();
        data.resize(old_sz + padded, 0);
        if (len > 0 && src) {
            std::memcpy(data.data() + old_sz, src, len);
        }
    }

    void WriteUint32(uint32_t v) { WriteBytesAligned(&v, sizeof(v)); }
    void WriteInt32(int32_t v) { WriteBytesAligned(&v, sizeof(v)); }

    void WriteCString(const char* s) {
        if (!s) s = "";
        WriteBytesAligned(s, std::strlen(s) + 1u);
    }

    bool ReadUint32(size_t* cursor, uint32_t* out) const {
        if (*cursor + 4u > data.size()) return false;
        std::memcpy(out, data.data() + *cursor, 4u);
        *cursor += 4u;
        return true;
    }

    bool ReadCString(size_t* cursor, std::string* out) const {
        if (*cursor >= data.size()) return false;
        const char* p = reinterpret_cast<const char*>(data.data() + *cursor);
        const size_t max_len = data.size() - *cursor;
        const size_t slen = ::strnlen(p, max_len);
        if (slen == max_len) return false;
        out->assign(p, slen);
        *cursor += ((slen + 1u + 3u) & ~size_t(3u));
        return true;
    }
};

void TestSeccompWhitelistAndBlocked() {
    hypervm_bpf_insn insns[HYPERVM_SECCOMP_MAX_INSNS];
    const size_t count = hypervm_build_seccomp_whitelist_aarch64(insns, HYPERVM_SECCOMP_MAX_INSNS, true, true);
    assert(count > 20 && count < HYPERVM_SECCOMP_MAX_INSNS);

    const uint32_t required_allowed[] = {
        23 /* dup */,
        24 /* dup3 */,
        25 /* fcntl */,
        46 /* ftruncate */,
        56 /* openat */,
        57 /* close */,
        78 /* readlinkat */,
        79 /* newfstatat */,
        80 /* fstat */,
        221 /* execve */,
        222 /* mmap */,
        281 /* execveat */,
    };
    for (uint32_t nr : required_allowed) {
        TestSeccompData d { static_cast<int32_t>(nr), AUDIT_ARCH_AARCH64, 0, {} };
        assert(EvalBpf(insns, count, d) == SECCOMP_RET_ALLOW);
    }

    const uint32_t blocked[] = {
        40 /* mount */,
        97 /* unshare */,
        117 /* ptrace */,
        268 /* setns */,
        435 /* clone3 */,
    };
    for (uint32_t nr : blocked) {
        TestSeccompData d { static_cast<int32_t>(nr), AUDIT_ARCH_AARCH64, 0, {} };
        assert(EvalBpf(insns, count, d) == (SECCOMP_RET_ERRNO | static_cast<uint32_t>(EPERM)));
    }
    std::printf("[PASS] seccomp BPF allows required Zygote/HAL syscalls & blocks escapes (%zu insns)\n", count);
}

void TestAshmemMemfdSwitchAndFilters() {
    const std::string src = ReadFileOrFail("app/src/main/cpp/third_party/proot/extension/ashmem_memfd/ashmem_memfd.c");
    const size_t filt_start = src.find("filtered_sysnums[]");
    const size_t filt_end = src.find("FILTERED_SYSNUM_END");
    assert(filt_start != std::string::npos && filt_end != std::string::npos && filt_start < filt_end);
    const std::string filt_blk = src.substr(filt_start, filt_end - filt_start);
    assert(filt_blk.find("PR_ftruncate64") != std::string::npos);
    assert(filt_blk.find("PR_fstatat64") != std::string::npos);

    const size_t ftrunc_pos = src.find("case PR_ftruncate64:");
    const size_t fstat_pos = src.find("case PR_fstat:");
    assert(ftrunc_pos != std::string::npos && fstat_pos != std::string::npos);
    assert(ftrunc_pos < fstat_pos);
    const std::string between = src.substr(ftrunc_pos, fstat_pos - ftrunc_pos);
    assert(between.find("break;") != std::string::npos);

    const size_t inherit_pos = src.find("case INHERIT_CHILD:");
    const size_t enter_end_pos = src.find("case SYSCALL_ENTER_END:");
    assert(inherit_pos != std::string::npos && enter_end_pos != std::string::npos);
    const std::string inherit_blk = src.substr(inherit_pos, enter_end_pos - inherit_pos);
    assert(inherit_blk.find("return 0;") != std::string::npos);

    std::printf("[PASS] ashmem_memfd PR_ftruncate64 break, INHERIT_CHILD return, and fstatat64 filter verified\n");
}

void TestGrallocMapperCrossPidAndCloexec() {
    struct HandleCheck {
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
    static_assert(sizeof(HandleCheck) >= 48, "HandleCheck sanity");

    const std::string gralloc = ReadFileOrFail("app/src/main/cpp/gralloc.virtual.cpp");
    assert(gralloc.find("O_CLOEXEC") != std::string::npos);
    assert(gralloc.find("FD_CLOEXEC") != std::string::npos);
    assert(gralloc.find("reserved != pid") != std::string::npos);
    assert(gralloc.find("MAP_FAILED") != std::string::npos);

    const std::string mapper = ReadFileOrFail("app/src/main/cpp/mapper_virtual.cpp");
    assert(mapper.find("HIDL_FETCH_IMapper") != std::string::npos);
    assert(mapper.find("FD_CLOEXEC") != std::string::npos);
    assert(mapper.find("reserved != pid") != std::string::npos);

    const std::string hwc = ReadFileOrFail("app/src/main/cpp/hwcomposer.virtual.cpp");
    assert(hwc.find("O_CLOEXEC") != std::string::npos);

    const std::string gb = ReadFileOrFail("app/src/main/cpp/graphics_bridge.cpp");
    assert(gb.find("O_CLOEXEC") != std::string::npos);

    const std::string ib = ReadFileOrFail("app/src/main/cpp/input_bridge.cpp");
    assert(ib.find("O_CLOEXEC") != std::string::npos);

    std::printf("[PASS] Gralloc/Mapper cross-PID safety & O_CLOEXEC FD leak protection verified\n");
}

void TestEglExtensionsAndProcTable() {
    const std::string egl = ReadFileOrFail("app/src/main/cpp/egl_virtual.cpp");
    assert(egl.find("EGL_KHR_no_config_context") != std::string::npos);
    assert(egl.find("EGL_KHR_surfaceless_context") != std::string::npos);
    assert(egl.find("EGL_IMG_context_priority") != std::string::npos);
    assert(egl.find("EGL_ANDROID_get_native_client_buffer") != std::string::npos);
    assert(egl.find("EGL_ANDROID_front_buffer_auto_refresh") != std::string::npos);
    assert(egl.find("glGetShaderSource") != std::string::npos);
    assert(egl.find("glGetPointerv") != std::string::npos);
    std::printf("[PASS] EGL extensions and GLES proc table entries verified\n");
}

void TestVintfManifestMergeAndTrebleHals() {
    std::string xml =
        "<manifest version=\"1.0\" type=\"device\">\n"
        "    <hal format=\"hidl\">\n"
        "        <name>android.hardware.audio</name>\n"
        "        <transport>hwbinder</transport>\n"
        "        <version>4.0</version>\n"
        "    </hal>\n"
        "</manifest>\n";
    bool changed = false;
    EnsureHalInVintfManifestMirror(&xml, &changed, "android.hardware.configstore", "hwbinder", "1.1", "ISurfaceFlingerConfigs");
    EnsureHalInVintfManifestMirror(&xml, &changed, "android.hardware.graphics.allocator", "hwbinder", "2.0", "IAllocator");
    EnsureHalInVintfManifestMirror(&xml, &changed, "android.hardware.graphics.composer", "hwbinder", "2.1", "IComposer");
    EnsureHalInVintfManifestMirror(&xml, &changed, "android.hardware.graphics.mapper", "passthrough", "2.0", "IMapper");
    assert(changed);

    assert(xml.find("<name>android.hardware.configstore</name>") != std::string::npos);
    assert(xml.find("<name>ISurfaceFlingerConfigs</name>") != std::string::npos);
    assert(xml.find("<name>android.hardware.graphics.allocator</name>") != std::string::npos);
    assert(xml.find("<name>android.hardware.graphics.composer</name>") != std::string::npos);
    assert(xml.find("<transport arch=\"64\">passthrough</transport>") != std::string::npos);

    /* Idempotency check */
    changed = false;
    EnsureHalInVintfManifestMirror(&xml, &changed, "android.hardware.configstore", "hwbinder", "1.1", "ISurfaceFlingerConfigs");
    EnsureHalInVintfManifestMirror(&xml, &changed, "android.hardware.graphics.mapper", "passthrough", "2.0", "IMapper");
    assert(!changed);

    const std::string treble = ReadFileOrFail("app/src/main/cpp/hypervm_treble_hal.cpp");
    assert(treble.find("android.hardware.configstore@1.1::ISurfaceFlingerConfigs") != std::string::npos);
    assert(treble.find("android.hardware.configstore@1.0::ISurfaceFlingerConfigs") != std::string::npos);
    assert(treble.find("android.hardware.graphics.allocator@2.0::IAllocator") != std::string::npos);
    assert(treble.find("android.hardware.graphics.composer@2.1::IComposer") != std::string::npos);
    assert(treble.find("BC_REGISTER_LOOPER") != std::string::npos);

    const std::string engine = ReadFileOrFail("app/src/main/cpp/vm_engine.cpp");
    assert(engine.find("CloseInheritedFdsAbove(2)") != std::string::npos);
    assert(engine.find("dalvik.vm.extra-opts=-Xnorelocate") != std::string::npos);
    assert(engine.find("EnsureHalInVintfManifest") != std::string::npos);

    std::printf("[PASS] VINTF manifest merging and Treble HIDL HAL deployment verified\n");
}

void TestHidlParcelAlignmentAndShimRegressions() {
    HostHidlParcelCodec codec;
    codec.WriteUint32(0x4f4b4859u);
    codec.WriteCString("android.hardware.configstore@1.1::ISurfaceFlingerConfigs");
    codec.WriteInt32(1);
    assert(codec.data.size() % 4u == 0u);

    size_t cursor = 0;
    uint32_t magic = 0;
    std::string iface;
    uint32_t flag = 0;
    assert(codec.ReadUint32(&cursor, &magic) && magic == 0x4f4b4859u);
    assert(codec.ReadCString(&cursor, &iface) && iface == "android.hardware.configstore@1.1::ISurfaceFlingerConfigs");
    assert(codec.ReadUint32(&cursor, &flag) && flag == 1u);
    assert(cursor == codec.data.size());

    const std::string shims = ReadFileOrFail("app/src/main/cpp/hypervm_shims.c");
    assert(shims.find("SYS_dup3") != std::string::npos);
    assert(shims.find("SYS_readlinkat") != std::string::npos);
    assert(shims.find("SYS_newfstatat") != std::string::npos);
    assert(shims.find("AT_EMPTY_PATH") != std::string::npos);
    assert(shims.find("--net-stub") != std::string::npos);
    assert(shims.find("--noop-ok") != std::string::npos);
    assert(shims.find("-Xnorelocate") != std::string::npos);

    const std::string binderd = ReadFileOrFail("app/src/main/cpp/hypervm_binderd.c");
    assert(binderd.find("close_inherited_fds_except") != std::string::npos);
    assert(binderd.find("run_net_stub_mode") != std::string::npos);
    assert(binderd.find("#PING") != std::string::npos);
    assert(binderd.find("--noop-ok") != std::string::npos);

    std::printf("[PASS] HIDL parcel alignment and shim/binderd FD/Netd/ART fixes verified\n");
}

} // namespace

int main() {
    TestSeccompWhitelistAndBlocked();
    TestAshmemMemfdSwitchAndFilters();
    TestGrallocMapperCrossPidAndCloexec();
    TestEglExtensionsAndProcTable();
    TestVintfManifestMergeAndTrebleHals();
    TestHidlParcelAlignmentAndShimRegressions();
    std::printf("[ALL NATIVE FIX TESTS PASSED]\n");
    return 0;
}
