#ifndef HYPERVM_SECCOMP_POLICY_H
#define HYPERVM_SECCOMP_POLICY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Canonical Linux sock_filter compatible layout (works on Android NDK & Linux x86_64/arm64 hosts) */
struct hypervm_bpf_insn {
    uint16_t code;
    uint8_t jt;
    uint8_t jf;
    uint32_t k;
};

struct hypervm_seccomp_spec {
    uint32_t audit_arch;
    bool allow_proot_avoider;
};

#define HYPERVM_SECCOMP_MAX_INSNS 512

/**
 * Validates that creating a symlink with `target` inside `guest_parent_dir` (e.g., "/system/bin",
 * "/data/data/app", or "/") cannot climb outside the guest root filesystem (`..` underflow) and
 * does not target known host-escape paths (/HyperVM, /data/media, /sys/fs/selinux, /proc/..root).
 */
bool hypervm_is_safe_guest_symlink(const char* target, const char* guest_parent_dir);

/**
 * Returns a read-only array of whitelisted Linux aarch64 syscall numbers permitted inside
 * the isolated Android container (excluding arg-inspected syscalls like clone/prctl which are
 * handled explicitly in the BPF program).
 */
const uint32_t* hypervm_get_aarch64_whitelist(size_t* out_count);

/**
 * Returns a read-only array of explicitly forbidden host/namespace-escape Linux aarch64 syscall
 * numbers that must ALWAYS fail with EPERM inside the guest container.
 */
const uint32_t* hypervm_get_aarch64_blocked_syscalls(size_t* out_count);

/**
 * Builds the classic-BPF strict syscall whitelist program targeting Linux aarch64.
 * Returns the instruction count on success, or 0 on error/insufficient buffer capacity.
 */
size_t hypervm_build_seccomp_whitelist_aarch64(
    struct hypervm_bpf_insn* out_insns,
    size_t max_insns,
    bool allow_proot_avoider,
    bool allow_inet
);

/**
 * Installs PR_SET_NO_NEW_PRIVS + SECCOMP_MODE_FILTER with the strict container whitelist
 * on the calling process/thread (and all future threads/children).
 * Stacks on the existing Android policy; call once in the guest launch process.
 * Returns 0 on success or -1 with errno set.
 */
int hypervm_install_seccomp_whitelist(bool allow_proot_avoider);

#ifdef __cplusplus
}
#endif

#endif /* HYPERVM_SECCOMP_POLICY_H */
