#include "../../app/src/main/cpp/seccomp_policy.h"

#include <assert.h>
#include <errno.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

#ifndef AUDIT_ARCH_AARCH64
#define AUDIT_ARCH_AARCH64 (EM_AARCH64 | __AUDIT_ARCH_64BIT | __AUDIT_ARCH_LE)
#endif
#ifndef AUDIT_ARCH_ARM
#define AUDIT_ARCH_ARM (EM_ARM | __AUDIT_ARCH_LE)
#endif
#ifndef AUDIT_ARCH_X86_64
#define AUDIT_ARCH_X86_64 (EM_X86_64 | __AUDIT_ARCH_64BIT | __AUDIT_ARCH_LE)
#endif

struct test_seccomp_data {
    int32_t nr;
    uint32_t arch;
    uint64_t instruction_pointer;
    uint64_t args[6];
};

static uint32_t eval_bpf(
    const struct hypervm_bpf_insn* insns,
    size_t count,
    const struct test_seccomp_data* data
) {
    uint32_t A = 0;
    const uint8_t* raw = (const uint8_t*)data;
    for (size_t pc = 0; pc < count; ) {
        const struct hypervm_bpf_insn* ins = &insns[pc];
        uint16_t cls = BPF_CLASS(ins->code);
        if (cls == BPF_LD && BPF_MODE(ins->code) == BPF_ABS && BPF_SIZE(ins->code) == BPF_W) {
            assert(ins->k + 4 <= sizeof(*data));
            memcpy(&A, raw + ins->k, 4);
            pc++;
        } else if (cls == BPF_ALU && BPF_OP(ins->code) == BPF_AND && BPF_SRC(ins->code) == BPF_K) {
            A &= ins->k;
            pc++;
        } else if (cls == BPF_JMP && BPF_OP(ins->code) == BPF_JEQ && BPF_SRC(ins->code) == BPF_K) {
            pc += 1 + ((A == ins->k) ? ins->jt : ins->jf);
        } else if (cls == BPF_RET && BPF_RVAL(ins->code) == BPF_K) {
            return ins->k;
        } else {
            fprintf(stderr, "Unsupported BPF insn pc=%zu code=0x%x\n", pc, ins->code);
            assert(0 && "Unexpected BPF opcode");
            return SECCOMP_RET_KILL;
        }
    }
    assert(0 && "BPF fell off end without RET");
    return SECCOMP_RET_KILL;
}

static void test_seccomp_bpf(void) {
    struct hypervm_bpf_insn prog_chroot[HYPERVM_SECCOMP_MAX_INSNS];
    size_t n_chroot = hypervm_build_seccomp_whitelist_aarch64(prog_chroot, HYPERVM_SECCOMP_MAX_INSNS, false, true);
    assert(n_chroot > 20 && n_chroot < HYPERVM_SECCOMP_MAX_INSNS);

    struct hypervm_bpf_insn prog_proot[HYPERVM_SECCOMP_MAX_INSNS];
    size_t n_proot = hypervm_build_seccomp_whitelist_aarch64(prog_proot, HYPERVM_SECCOMP_MAX_INSNS, true, true);
    assert(n_proot == n_chroot + 2);

    /* 1. Wrong architecture must immediately KILL */
    struct test_seccomp_data bad_arch = { .nr = 63, .arch = AUDIT_ARCH_ARM };
    assert(eval_bpf(prog_chroot, n_chroot, &bad_arch) == SECCOMP_RET_KILL);
    bad_arch.arch = AUDIT_ARCH_X86_64;
    assert(eval_bpf(prog_proot, n_proot, &bad_arch) == SECCOMP_RET_KILL);

    /* 2. PRoot avoider (-1) allowed ONLY when allow_proot_avoider=true */
    struct test_seccomp_data avoider = { .nr = -1, .arch = AUDIT_ARCH_AARCH64 };
    assert(eval_bpf(prog_chroot, n_chroot, &avoider) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));
    assert(eval_bpf(prog_proot, n_proot, &avoider) == SECCOMP_RET_ALLOW);

    /* 3. All whitelisted syscalls must return ALLOW */
    size_t wl_count = 0;
    const uint32_t* wl = hypervm_get_aarch64_whitelist(&wl_count);
    assert(wl_count >= 120);
    for (size_t i = 0; i < wl_count; ++i) {
        struct test_seccomp_data ok = { .nr = (int32_t)wl[i], .arch = AUDIT_ARCH_AARCH64 };
        if (ok.nr == 198 || ok.nr == 199) ok.args[0] = AF_UNIX;
        assert(eval_bpf(prog_chroot, n_chroot, &ok) == SECCOMP_RET_ALLOW);
        assert(eval_bpf(prog_proot, n_proot, &ok) == SECCOMP_RET_ALLOW);
    }

    struct hypervm_bpf_insn offline[HYPERVM_SECCOMP_MAX_INSNS];
    size_t n_offline = hypervm_build_seccomp_whitelist_aarch64(
        offline, HYPERVM_SECCOMP_MAX_INSNS, true, false);
    assert(n_offline == n_proot);
    for (int syscall_number = 198; syscall_number <= 199; ++syscall_number) {
        struct test_seccomp_data socket_call = { .nr = syscall_number, .arch = AUDIT_ARCH_AARCH64 };
        const int families[] = { AF_UNIX, AF_NETLINK, AF_INET, AF_INET6, AF_PACKET, AF_VSOCK };
        for (size_t i = 0; i < sizeof(families) / sizeof(families[0]); ++i) {
            socket_call.args[0] = families[i];
            uint32_t denied = SECCOMP_RET_ERRNO | (uint32_t)EPERM;
            assert(eval_bpf(offline, n_offline, &socket_call) ==
                   (i < 2 ? SECCOMP_RET_ALLOW : denied));
            assert(eval_bpf(prog_proot, n_proot, &socket_call) ==
                   (i < 4 ? SECCOMP_RET_ALLOW : denied));
        }
    }

    /* 4. All explicitly blocked escape syscalls must return EPERM */
    size_t blk_count = 0;
    const uint32_t* blk = hypervm_get_aarch64_blocked_syscalls(&blk_count);
    assert(blk_count >= 45);
    for (size_t i = 0; i < blk_count; ++i) {
        struct test_seccomp_data bad = { .nr = (int32_t)blk[i], .arch = AUDIT_ARCH_AARCH64 };
        assert(eval_bpf(prog_chroot, n_chroot, &bad) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));
        assert(eval_bpf(prog_proot, n_proot, &bad) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));
    }

    /* 5. Unlisted / arbitrary syscalls must also fail closed with EPERM */
    const uint32_t unlisted[] = { 18 /* lookup_dcookie */, 42 /* nfsservctl */, 999, 447 /* memfd_secret */ };
    for (size_t i = 0; i < sizeof(unlisted) / sizeof(unlisted[0]); ++i) {
        struct test_seccomp_data bad = { .nr = (int32_t)unlisted[i], .arch = AUDIT_ARCH_AARCH64 };
        assert(eval_bpf(prog_chroot, n_chroot, &bad) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));
    }

    /* 6. clone(220) argument check: allow threads/fork, block every CLONE_NEW* flag */
    struct test_seccomp_data clone_ok = {
        .nr = 220, .arch = AUDIT_ARCH_AARCH64,
        .args = { 0x00010f00ULL | 17ULL /* CLONE_VM|CLONE_FS|CLONE_FILES|CLONE_SIGHAND|CLONE_THREAD|SIGCHLD */ }
    };
    assert(eval_bpf(prog_chroot, n_chroot, &clone_ok) == SECCOMP_RET_ALLOW);

    const uint64_t new_flags[] = {
        0x00020000ULL /* CLONE_NEWNS */,
        0x02000000ULL /* CLONE_NEWCGROUP */,
        0x04000000ULL /* CLONE_NEWUTS */,
        0x08000000ULL /* CLONE_NEWIPC */,
        0x10000000ULL /* CLONE_NEWUSER */,
        0x20000000ULL /* CLONE_NEWPID */,
        0x40000000ULL /* CLONE_NEWNET */,
        0x00000080ULL /* CLONE_NEWTIME */,
    };
    for (size_t i = 0; i < sizeof(new_flags) / sizeof(new_flags[0]); ++i) {
        struct test_seccomp_data clone_esc = {
            .nr = 220, .arch = AUDIT_ARCH_AARCH64, .args = { new_flags[i] | 17ULL }
        };
        assert(eval_bpf(prog_chroot, n_chroot, &clone_esc) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));
        assert(eval_bpf(prog_proot, n_proot, &clone_esc) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));
    }

    /* 7. prctl(167) argument check */
    struct test_seccomp_data prctl_vma = { .nr = 167, .arch = AUDIT_ARCH_AARCH64, .args = { 0x53564d41ULL } };
    assert(eval_bpf(prog_chroot, n_chroot, &prctl_vma) == SECCOMP_RET_ALLOW);

    struct test_seccomp_data prctl_mm = { .nr = 167, .arch = AUDIT_ARCH_AARCH64, .args = { 35 /* PR_SET_MM */ } };
    assert(eval_bpf(prog_chroot, n_chroot, &prctl_mm) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));

    struct test_seccomp_data prctl_amb = { .nr = 167, .arch = AUDIT_ARCH_AARCH64, .args = { 47 /* PR_CAP_AMBIENT */ } };
    assert(eval_bpf(prog_chroot, n_chroot, &prctl_amb) == (SECCOMP_RET_ERRNO | (uint32_t)EPERM));

    printf("[PASS] seccomp BPF tests passed (%zu instructions without avoider, %zu instructions proot)\n", n_chroot, n_proot);
}

static void test_symlink_confinement(void) {
    /* Safe intra-guest symlinks */
    assert(hypervm_is_safe_guest_symlink("storage/emulated/0", "/"));
    assert(hypervm_is_safe_guest_symlink("/system/etc", "/"));
    assert(hypervm_is_safe_guest_symlink("toybox", "/system/bin"));
    assert(hypervm_is_safe_guest_symlink("/system/bin/toybox", "/system/xbin"));
    assert(hypervm_is_safe_guest_symlink("../../data/hypervm/fb0.shm", "/dev/hypervm"));
    assert(hypervm_is_safe_guest_symlink("../lib64/libc.so", "/system/vendor"));
    assert(hypervm_is_safe_guest_symlink("/proc/self/fd", "/dev"));

    /* Forbidden escaping / host-target symlinks */
    assert(!hypervm_is_safe_guest_symlink("", "/"));
    assert(!hypervm_is_safe_guest_symlink("../../../sdcard", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("../../escape", "/a"));
    assert(!hypervm_is_safe_guest_symlink("..", "/"));
    assert(!hypervm_is_safe_guest_symlink("/../etc/passwd", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/HyperVM/vms/vm_1", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("../HyperVM/logs", "/data/hypervm"));
    assert(!hypervm_is_safe_guest_symlink("/data/user/0/com.hypervm/files", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/sdcard/Download", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/data/media/0/Download", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/mnt/media_rw/usb", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/proc/1/root", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/proc/self/root/sdcard", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/proc/thread-self/cwd", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/proc/1/fd/3", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/sys/fs/selinux/enforce", "/tmp"));
    assert(!hypervm_is_safe_guest_symlink("/dev/block/mmcblk0", "/dev"));

    printf("[PASS] symlink confinement tests passed\n");
}

int main(void) {
    test_seccomp_bpf();
    test_symlink_confinement();
    return 0;
}
