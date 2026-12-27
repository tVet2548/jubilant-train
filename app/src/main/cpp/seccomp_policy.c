#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "seccomp_policy.h"

#include <ctype.h>
#include <errno.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

#ifdef __aarch64__
#include <asm/unistd.h>
#endif

/* Canonical Linux AArch64 (__NR_*) constants verified against Android NDK arm64 <asm/unistd.h> */
enum {
    HV_ARM64_SETXATTR = 5,
    HV_ARM64_LSETXATTR = 6,
    HV_ARM64_FSETXATTR = 7,
    HV_ARM64_GETXATTR = 8,
    HV_ARM64_LGETXATTR = 9,
    HV_ARM64_FGETXATTR = 10,
    HV_ARM64_LISTXATTR = 11,
    HV_ARM64_LLISTXATTR = 12,
    HV_ARM64_FLISTXATTR = 13,
    HV_ARM64_REMOVEXATTR = 14,
    HV_ARM64_LREMOVEXATTR = 15,
    HV_ARM64_FREMOVEXATTR = 16,
    HV_ARM64_GETCWD = 17,
    HV_ARM64_EVENTFD2 = 19,
    HV_ARM64_EPOLL_CREATE1 = 20,
    HV_ARM64_EPOLL_CTL = 21,
    HV_ARM64_EPOLL_PWAIT = 22,
    HV_ARM64_DUP = 23,
    HV_ARM64_DUP3 = 24,
    HV_ARM64_FCNTL = 25,
    HV_ARM64_INOTIFY_INIT1 = 26,
    HV_ARM64_INOTIFY_ADD_WATCH = 27,
    HV_ARM64_INOTIFY_RM_WATCH = 28,
    HV_ARM64_IOCTL = 29,
    HV_ARM64_IOPRIO_GET = 31,
    HV_ARM64_FLOCK = 32,
    HV_ARM64_MKNODAT = 33,
    HV_ARM64_MKDIRAT = 34,
    HV_ARM64_UNLINKAT = 35,
    HV_ARM64_SYMLINKAT = 36,
    HV_ARM64_LINKAT = 37,
    HV_ARM64_RENAMEAT = 38,
    HV_ARM64_UMOUNT2 = 39,
    HV_ARM64_MOUNT = 40,
    HV_ARM64_PIVOT_ROOT = 41,
    HV_ARM64_STATFS = 43,
    HV_ARM64_FSTATFS = 44,
    HV_ARM64_TRUNCATE = 45,
    HV_ARM64_FTRUNCATE = 46,
    HV_ARM64_FALLOCATE = 47,
    HV_ARM64_FACCESSAT = 48,
    HV_ARM64_CHDIR = 49,
    HV_ARM64_FCHDIR = 50,
    HV_ARM64_CHROOT = 51,
    HV_ARM64_FCHMOD = 52,
    HV_ARM64_FCHMODAT = 53,
    HV_ARM64_FCHOWNAT = 54,
    HV_ARM64_FCHOWN = 55,
    HV_ARM64_OPENAT = 56,
    HV_ARM64_CLOSE = 57,
    HV_ARM64_PIPE2 = 59,
    HV_ARM64_QUOTACTL = 60,
    HV_ARM64_GETDENTS64 = 61,
    HV_ARM64_LSEEK = 62,
    HV_ARM64_READ = 63,
    HV_ARM64_WRITE = 64,
    HV_ARM64_READV = 65,
    HV_ARM64_WRITEV = 66,
    HV_ARM64_PREAD64 = 67,
    HV_ARM64_PWRITE64 = 68,
    HV_ARM64_PREADV = 69,
    HV_ARM64_PWRITEV = 70,
    HV_ARM64_SENDFILE = 71,
    HV_ARM64_PSELECT6 = 72,
    HV_ARM64_PPOLL = 73,
    HV_ARM64_SIGNALFD4 = 74,
    HV_ARM64_SPLICE = 76,
    HV_ARM64_TEE = 77,
    HV_ARM64_READLINKAT = 78,
    HV_ARM64_NEWFSTATAT = 79,
    HV_ARM64_FSTAT = 80,
    HV_ARM64_SYNC = 81,
    HV_ARM64_FSYNC = 82,
    HV_ARM64_FDATASYNC = 83,
    HV_ARM64_SYNC_FILE_RANGE = 84,
    HV_ARM64_TIMERFD_CREATE = 85,
    HV_ARM64_TIMERFD_SETTIME = 86,
    HV_ARM64_TIMERFD_GETTIME = 87,
    HV_ARM64_UTIMENSAT = 88,
    HV_ARM64_ACCT = 89,
    HV_ARM64_CAPGET = 90,
    HV_ARM64_CAPSET = 91,
    HV_ARM64_PERSONALITY = 92,
    HV_ARM64_EXIT = 93,
    HV_ARM64_EXIT_GROUP = 94,
    HV_ARM64_WAITID = 95,
    HV_ARM64_SET_TID_ADDRESS = 96,
    HV_ARM64_UNSHARE = 97,
    HV_ARM64_FUTEX = 98,
    HV_ARM64_SET_ROBUST_LIST = 99,
    HV_ARM64_GET_ROBUST_LIST = 100,
    HV_ARM64_NANOSLEEP = 101,
    HV_ARM64_GETITIMER = 102,
    HV_ARM64_SETITIMER = 103,
    HV_ARM64_KEXEC_LOAD = 104,
    HV_ARM64_INIT_MODULE = 105,
    HV_ARM64_DELETE_MODULE = 106,
    HV_ARM64_TIMER_CREATE = 107,
    HV_ARM64_TIMER_GETTIME = 108,
    HV_ARM64_TIMER_GETOVERRUN = 109,
    HV_ARM64_TIMER_SETTIME = 110,
    HV_ARM64_TIMER_DELETE = 111,
    HV_ARM64_CLOCK_SETTIME = 112,
    HV_ARM64_CLOCK_GETTIME = 113,
    HV_ARM64_CLOCK_GETRES = 114,
    HV_ARM64_CLOCK_NANOSLEEP = 115,
    HV_ARM64_SYSLOG = 116,
    HV_ARM64_PTRACE = 117,
    HV_ARM64_SCHED_SETPARAM = 118,
    HV_ARM64_SCHED_SETSCHEDULER = 119,
    HV_ARM64_SCHED_GETSCHEDULER = 120,
    HV_ARM64_SCHED_GETPARAM = 121,
    HV_ARM64_SCHED_SETAFFINITY = 122,
    HV_ARM64_SCHED_GETAFFINITY = 123,
    HV_ARM64_SCHED_YIELD = 124,
    HV_ARM64_SCHED_GET_PRIORITY_MAX = 125,
    HV_ARM64_SCHED_GET_PRIORITY_MIN = 126,
    HV_ARM64_SCHED_RR_GET_INTERVAL = 127,
    HV_ARM64_RESTART_SYSCALL = 128,
    HV_ARM64_KILL = 129,
    HV_ARM64_TKILL = 130,
    HV_ARM64_TGKILL = 131,
    HV_ARM64_SIGALTSTACK = 132,
    HV_ARM64_RT_SIGSUSPEND = 133,
    HV_ARM64_RT_SIGACTION = 134,
    HV_ARM64_RT_SIGPROCMASK = 135,
    HV_ARM64_RT_SIGPENDING = 136,
    HV_ARM64_RT_SIGTIMEDWAIT = 137,
    HV_ARM64_RT_SIGQUEUEINFO = 138,
    HV_ARM64_RT_SIGRETURN = 139,
    HV_ARM64_SETPRIORITY = 140,
    HV_ARM64_GETPRIORITY = 141,
    HV_ARM64_REBOOT = 142,
    HV_ARM64_SETREGID = 143,
    HV_ARM64_SETGID = 144,
    HV_ARM64_SETREUID = 145,
    HV_ARM64_SETUID = 146,
    HV_ARM64_SETRESUID = 147,
    HV_ARM64_GETRESUID = 148,
    HV_ARM64_SETRESGID = 149,
    HV_ARM64_GETRESGID = 150,
    HV_ARM64_TIMES = 153,
    HV_ARM64_SETPGID = 154,
    HV_ARM64_GETPGID = 155,
    HV_ARM64_GETSID = 156,
    HV_ARM64_SETSID = 157,
    HV_ARM64_GETGROUPS = 158,
    HV_ARM64_SETGROUPS = 159,
    HV_ARM64_UNAME = 160,
    HV_ARM64_GETRLIMIT = 163,
    HV_ARM64_SETRLIMIT = 164,
    HV_ARM64_GETRUSAGE = 165,
    HV_ARM64_UMASK = 166,
    HV_ARM64_PRCTL = 167,
    HV_ARM64_GETCPU = 168,
    HV_ARM64_GETTIMEOFDAY = 169,
    HV_ARM64_SETTIMEOFDAY = 170,
    HV_ARM64_ADJTIMEX = 171,
    HV_ARM64_GETPID = 172,
    HV_ARM64_GETPPID = 173,
    HV_ARM64_GETUID = 174,
    HV_ARM64_GETEUID = 175,
    HV_ARM64_GETGID = 176,
    HV_ARM64_GETEGID = 177,
    HV_ARM64_GETTID = 178,
    HV_ARM64_SYSINFO = 179,
    HV_ARM64_SOCKET = 198,
    HV_ARM64_SOCKETPAIR = 199,
    HV_ARM64_BIND = 200,
    HV_ARM64_LISTEN = 201,
    HV_ARM64_ACCEPT = 202,
    HV_ARM64_CONNECT = 203,
    HV_ARM64_GETSOCKNAME = 204,
    HV_ARM64_GETPEERNAME = 205,
    HV_ARM64_SENDTO = 206,
    HV_ARM64_RECVFROM = 207,
    HV_ARM64_SETSOCKOPT = 208,
    HV_ARM64_GETSOCKOPT = 209,
    HV_ARM64_SHUTDOWN = 210,
    HV_ARM64_SENDMSG = 211,
    HV_ARM64_RECVMSG = 212,
    HV_ARM64_READAHEAD = 213,
    HV_ARM64_BRK = 214,
    HV_ARM64_MUNMAP = 215,
    HV_ARM64_MREMAP = 216,
    HV_ARM64_ADD_KEY = 217,
    HV_ARM64_REQUEST_KEY = 218,
    HV_ARM64_KEYCTL = 219,
    HV_ARM64_CLONE = 220,
    HV_ARM64_EXECVE = 221,
    HV_ARM64_MMAP = 222,
    HV_ARM64_FADVISE64 = 223,
    HV_ARM64_SWAPON = 224,
    HV_ARM64_SWAPOFF = 225,
    HV_ARM64_MPROTECT = 226,
    HV_ARM64_MSYNC = 227,
    HV_ARM64_MLOCK = 228,
    HV_ARM64_MUNLOCK = 229,
    HV_ARM64_MINCORE = 232,
    HV_ARM64_MADVISE = 233,
    HV_ARM64_MBIND = 235,
    HV_ARM64_GET_MEMPOLICY = 236,
    HV_ARM64_SET_MEMPOLICY = 237,
    HV_ARM64_MIGRATE_PAGES = 238,
    HV_ARM64_MOVE_PAGES = 239,
    HV_ARM64_RT_TGSIGQUEUEINFO = 240,
    HV_ARM64_PERF_EVENT_OPEN = 241,
    HV_ARM64_ACCEPT4 = 242,
    HV_ARM64_RECVMMSG = 243,
    HV_ARM64_WAIT4 = 260,
    HV_ARM64_PRLIMIT64 = 261,
    HV_ARM64_NAME_TO_HANDLE_AT = 264,
    HV_ARM64_OPEN_BY_HANDLE_AT = 265,
    HV_ARM64_SYNCFS = 267,
    HV_ARM64_SETNS = 268,
    HV_ARM64_SENDMMSG = 269,
    HV_ARM64_PROCESS_VM_READV = 270,
    HV_ARM64_PROCESS_VM_WRITEV = 271,
    HV_ARM64_KCMP = 272,
    HV_ARM64_FINIT_MODULE = 273,
    HV_ARM64_SCHED_GETATTR = 275,
    HV_ARM64_RENAMEAT2 = 276,
    HV_ARM64_SECCOMP = 277,
    HV_ARM64_GETRANDOM = 278,
    HV_ARM64_MEMFD_CREATE = 279,
    HV_ARM64_BPF = 280,
    HV_ARM64_EXECVEAT = 281,
    HV_ARM64_USERFAULTFD = 282,
    HV_ARM64_MEMBARRIER = 283,
    HV_ARM64_COPY_FILE_RANGE = 285,
    HV_ARM64_PREADV2 = 286,
    HV_ARM64_PWRITEV2 = 287,
    HV_ARM64_STATX = 291,
    HV_ARM64_RSEQ = 293,
    HV_ARM64_KEXEC_FILE_LOAD = 294,
    HV_ARM64_IO_URING_SETUP = 425,
    HV_ARM64_IO_URING_ENTER = 426,
    HV_ARM64_IO_URING_REGISTER = 427,
    HV_ARM64_OPEN_TREE = 428,
    HV_ARM64_MOVE_MOUNT = 429,
    HV_ARM64_FSOPEN = 430,
    HV_ARM64_FSCONFIG = 431,
    HV_ARM64_FSMOUNT = 432,
    HV_ARM64_FSPICK = 433,
    HV_ARM64_PIDFD_OPEN = 434,
    HV_ARM64_CLONE3 = 435,
    HV_ARM64_CLOSE_RANGE = 436,
    HV_ARM64_PIDFD_GETFD = 438,
    HV_ARM64_FACCESSAT2 = 439,
    HV_ARM64_EPOLL_PWAIT2 = 441,
    HV_ARM64_MOUNT_SETATTR = 442,
};

#ifdef __aarch64__
_Static_assert(HV_ARM64_CLONE == __NR_clone, "HV_ARM64_CLONE mismatch");
_Static_assert(HV_ARM64_UNSHARE == __NR_unshare, "HV_ARM64_UNSHARE mismatch");
_Static_assert(HV_ARM64_SETNS == __NR_setns, "HV_ARM64_SETNS mismatch");
_Static_assert(HV_ARM64_MOUNT == __NR_mount, "HV_ARM64_MOUNT mismatch");
_Static_assert(HV_ARM64_UMOUNT2 == __NR_umount2, "HV_ARM64_UMOUNT2 mismatch");
_Static_assert(HV_ARM64_PIVOT_ROOT == __NR_pivot_root, "HV_ARM64_PIVOT_ROOT mismatch");
_Static_assert(HV_ARM64_CHROOT == __NR_chroot, "HV_ARM64_CHROOT mismatch");
_Static_assert(HV_ARM64_PTRACE == __NR_ptrace, "HV_ARM64_PTRACE mismatch");
_Static_assert(HV_ARM64_PRCTL == __NR_prctl, "HV_ARM64_PRCTL mismatch");
_Static_assert(HV_ARM64_SECCOMP == __NR_seccomp, "HV_ARM64_SECCOMP mismatch");
_Static_assert(HV_ARM64_SYMLINKAT == __NR_symlinkat, "HV_ARM64_SYMLINKAT mismatch");
_Static_assert(HV_ARM64_OPENAT == __NR_openat, "HV_ARM64_OPENAT mismatch");
_Static_assert(HV_ARM64_NEWFSTATAT == __NR_newfstatat, "HV_ARM64_NEWFSTATAT mismatch");
_Static_assert(HV_ARM64_FSTAT == __NR_fstat, "HV_ARM64_FSTAT mismatch");
_Static_assert(HV_ARM64_MMAP == __NR_mmap, "HV_ARM64_MMAP mismatch");
#endif

#ifndef AUDIT_ARCH_AARCH64
#define AUDIT_ARCH_AARCH64 (EM_AARCH64 | __AUDIT_ARCH_64BIT | __AUDIT_ARCH_LE)
#endif

/* Namespace creation flags disallowed in guest clone() calls */
#define HV_CLONE_NEW_MASK ( \
    0x00000080u /* CLONE_NEWTIME */ | \
    0x00020000u /* CLONE_NEWNS */ | \
    0x02000000u /* CLONE_NEWCGROUP */ | \
    0x04000000u /* CLONE_NEWUTS */ | \
    0x08000000u /* CLONE_NEWIPC */ | \
    0x10000000u /* CLONE_NEWUSER */ | \
    0x20000000u /* CLONE_NEWPID */ | \
    0x40000000u /* CLONE_NEWNET */ \
)

#ifndef PR_SET_MM
#define PR_SET_MM 35
#endif
#ifndef PR_CAP_AMBIENT
#define PR_CAP_AMBIENT 47
#endif

/* Strict whitelist of syscalls required by Android 9/11/12L container processes.
 * Excluded (explicitly blocked with EPERM): mount, umount2, pivot_root, unshare, setns,
 * chroot, ptrace, bpf, perf_event_open, kexec*, *module, swapon/swapoff, mknodat,
 * open_by_handle_at, name_to_handle_at, userfaultfd, io_uring_*, clone3, fsopen/fsmount, etc.
 */
static const uint32_t kAarch64SyscallWhitelist[] = {
    /* Filesystem / FD I/O */
    HV_ARM64_GETCWD,
    HV_ARM64_DUP,
    HV_ARM64_DUP3,
    HV_ARM64_FCNTL,
    HV_ARM64_IOCTL,
    HV_ARM64_FLOCK,
    HV_ARM64_MKDIRAT,
    HV_ARM64_UNLINKAT,
    HV_ARM64_SYMLINKAT,
    HV_ARM64_LINKAT,
    HV_ARM64_RENAMEAT,
    HV_ARM64_RENAMEAT2,
    HV_ARM64_STATFS,
    HV_ARM64_FSTATFS,
    HV_ARM64_TRUNCATE,
    HV_ARM64_FTRUNCATE,
    HV_ARM64_FALLOCATE,
    HV_ARM64_FACCESSAT,
    HV_ARM64_FACCESSAT2,
    HV_ARM64_CHDIR,
    HV_ARM64_FCHDIR,
    HV_ARM64_FCHMOD,
    HV_ARM64_FCHMODAT,
    HV_ARM64_FCHOWNAT,
    HV_ARM64_FCHOWN,
    HV_ARM64_OPENAT,
    HV_ARM64_CLOSE,
    HV_ARM64_CLOSE_RANGE,
    HV_ARM64_PIPE2,
    HV_ARM64_GETDENTS64,
    HV_ARM64_LSEEK,
    HV_ARM64_READ,
    HV_ARM64_WRITE,
    HV_ARM64_READV,
    HV_ARM64_WRITEV,
    HV_ARM64_PREAD64,
    HV_ARM64_PWRITE64,
    HV_ARM64_PREADV,
    HV_ARM64_PWRITEV,
    HV_ARM64_PREADV2,
    HV_ARM64_PWRITEV2,
    HV_ARM64_SENDFILE,
    HV_ARM64_SPLICE,
    HV_ARM64_TEE,
    HV_ARM64_COPY_FILE_RANGE,
    HV_ARM64_READLINKAT,
    HV_ARM64_NEWFSTATAT,
    HV_ARM64_FSTAT,
    HV_ARM64_STATX,
    HV_ARM64_SYNC,
    HV_ARM64_SYNCFS,
    HV_ARM64_FSYNC,
    HV_ARM64_FDATASYNC,
    HV_ARM64_SYNC_FILE_RANGE,
    HV_ARM64_UTIMENSAT,
    HV_ARM64_READAHEAD,
    HV_ARM64_UMASK,

    /* Safe xattrs (file labels / package installer) */
    HV_ARM64_SETXATTR,
    HV_ARM64_LSETXATTR,
    HV_ARM64_FSETXATTR,
    HV_ARM64_GETXATTR,
    HV_ARM64_LGETXATTR,
    HV_ARM64_FGETXATTR,
    HV_ARM64_LISTXATTR,
    HV_ARM64_LLISTXATTR,
    HV_ARM64_FLISTXATTR,
    HV_ARM64_REMOVEXATTR,
    HV_ARM64_LREMOVEXATTR,
    HV_ARM64_FREMOVEXATTR,

    /* Event / polling / timers */
    HV_ARM64_EVENTFD2,
    HV_ARM64_EPOLL_CREATE1,
    HV_ARM64_EPOLL_CTL,
    HV_ARM64_EPOLL_PWAIT,
    HV_ARM64_EPOLL_PWAIT2,
    HV_ARM64_INOTIFY_INIT1,
    HV_ARM64_INOTIFY_ADD_WATCH,
    HV_ARM64_INOTIFY_RM_WATCH,
    HV_ARM64_PSELECT6,
    HV_ARM64_PPOLL,
    HV_ARM64_SIGNALFD4,
    HV_ARM64_TIMERFD_CREATE,
    HV_ARM64_TIMERFD_SETTIME,
    HV_ARM64_TIMERFD_GETTIME,
    HV_ARM64_NANOSLEEP,
    HV_ARM64_GETITIMER,
    HV_ARM64_SETITIMER,
    HV_ARM64_TIMER_CREATE,
    HV_ARM64_TIMER_GETTIME,
    HV_ARM64_TIMER_GETOVERRUN,
    HV_ARM64_TIMER_SETTIME,
    HV_ARM64_TIMER_DELETE,
    HV_ARM64_CLOCK_GETTIME,
    HV_ARM64_CLOCK_GETRES,
    HV_ARM64_CLOCK_NANOSLEEP,
    HV_ARM64_GETTIMEOFDAY,
    HV_ARM64_TIMES,

    /* Memory & Futex */
    HV_ARM64_BRK,
    HV_ARM64_MMAP,
    HV_ARM64_MUNMAP,
    HV_ARM64_MREMAP,
    HV_ARM64_MPROTECT,
    HV_ARM64_MSYNC,
    HV_ARM64_MLOCK,
    HV_ARM64_MUNLOCK,
    HV_ARM64_MINCORE,
    HV_ARM64_MADVISE,
    HV_ARM64_FADVISE64,
    HV_ARM64_MEMFD_CREATE,
    HV_ARM64_MEMBARRIER,
    HV_ARM64_FUTEX,
    HV_ARM64_SET_ROBUST_LIST,
    HV_ARM64_GET_ROBUST_LIST,
    HV_ARM64_RSEQ,

    /* Process / Thread / Identity */
    HV_ARM64_EXIT,
    HV_ARM64_EXIT_GROUP,
    HV_ARM64_EXECVE,
    HV_ARM64_EXECVEAT,
    HV_ARM64_WAIT4,
    HV_ARM64_WAITID,
    HV_ARM64_SET_TID_ADDRESS,
    HV_ARM64_RESTART_SYSCALL,
    HV_ARM64_CAPGET,
    HV_ARM64_CAPSET,
    HV_ARM64_GETPID,
    HV_ARM64_GETPPID,
    HV_ARM64_GETUID,
    HV_ARM64_GETEUID,
    HV_ARM64_GETGID,
    HV_ARM64_GETEGID,
    HV_ARM64_GETTID,
    HV_ARM64_GETRESUID,
    HV_ARM64_GETRESGID,
    HV_ARM64_GETGROUPS,
    HV_ARM64_SETUID,
    HV_ARM64_SETREUID,
    HV_ARM64_SETRESUID,
    HV_ARM64_SETGID,
    HV_ARM64_SETREGID,
    HV_ARM64_SETRESGID,
    HV_ARM64_SETGROUPS,
    HV_ARM64_SETPGID,
    HV_ARM64_GETPGID,
    HV_ARM64_GETSID,
    HV_ARM64_SETSID,
    HV_ARM64_UNAME,
    HV_ARM64_GETRLIMIT,
    HV_ARM64_SETRLIMIT,
    HV_ARM64_PRLIMIT64,
    HV_ARM64_GETRUSAGE,
    HV_ARM64_SYSINFO,
    HV_ARM64_GETCPU,
    HV_ARM64_GETRANDOM,
    HV_ARM64_SECCOMP,

    /* Signals */
    HV_ARM64_KILL,
    HV_ARM64_TKILL,
    HV_ARM64_TGKILL,
    HV_ARM64_SIGALTSTACK,
    HV_ARM64_RT_SIGSUSPEND,
    HV_ARM64_RT_SIGACTION,
    HV_ARM64_RT_SIGPROCMASK,
    HV_ARM64_RT_SIGPENDING,
    HV_ARM64_RT_SIGTIMEDWAIT,
    HV_ARM64_RT_SIGQUEUEINFO,
    HV_ARM64_RT_TGSIGQUEUEINFO,
    HV_ARM64_RT_SIGRETURN,

    /* Scheduling (unprivileged read/yield/nice/affinity) */
    HV_ARM64_SCHED_GETSCHEDULER,
    HV_ARM64_SCHED_GETPARAM,
    HV_ARM64_SCHED_GETATTR,
    HV_ARM64_SCHED_SETAFFINITY,
    HV_ARM64_SCHED_GETAFFINITY,
    HV_ARM64_SCHED_YIELD,
    HV_ARM64_SCHED_GET_PRIORITY_MAX,
    HV_ARM64_SCHED_GET_PRIORITY_MIN,
    HV_ARM64_SCHED_RR_GET_INTERVAL,
    HV_ARM64_IOPRIO_GET,
    HV_ARM64_GETPRIORITY,
    HV_ARM64_SETPRIORITY,

    /* Networking / UNIX Sockets (Binder Broker, Zygote, Logd, DNS/Wi-Fi) */
    HV_ARM64_SOCKET,
    HV_ARM64_SOCKETPAIR,
    HV_ARM64_BIND,
    HV_ARM64_LISTEN,
    HV_ARM64_ACCEPT,
    HV_ARM64_ACCEPT4,
    HV_ARM64_CONNECT,
    HV_ARM64_GETSOCKNAME,
    HV_ARM64_GETPEERNAME,
    HV_ARM64_SENDTO,
    HV_ARM64_RECVFROM,
    HV_ARM64_SETSOCKOPT,
    HV_ARM64_GETSOCKOPT,
    HV_ARM64_SHUTDOWN,
    HV_ARM64_SENDMSG,
    HV_ARM64_RECVMSG,
    HV_ARM64_RECVMMSG,
    HV_ARM64_SENDMMSG,
};

static const uint32_t kAarch64BlockedSyscalls[] = {
    HV_ARM64_MOUNT,
    HV_ARM64_UMOUNT2,
    HV_ARM64_PIVOT_ROOT,
    HV_ARM64_CHROOT,
    HV_ARM64_UNSHARE,
    HV_ARM64_SETNS,
    HV_ARM64_CLONE3,
    HV_ARM64_PTRACE,
    HV_ARM64_PROCESS_VM_READV,
    HV_ARM64_PROCESS_VM_WRITEV,
    HV_ARM64_BPF,
    HV_ARM64_PERF_EVENT_OPEN,
    HV_ARM64_KEXEC_LOAD,
    HV_ARM64_KEXEC_FILE_LOAD,
    HV_ARM64_INIT_MODULE,
    HV_ARM64_FINIT_MODULE,
    HV_ARM64_DELETE_MODULE,
    HV_ARM64_REBOOT,
    HV_ARM64_SWAPON,
    HV_ARM64_SWAPOFF,
    HV_ARM64_MKNODAT,
    HV_ARM64_OPEN_BY_HANDLE_AT,
    HV_ARM64_NAME_TO_HANDLE_AT,
    HV_ARM64_USERFAULTFD,
    HV_ARM64_KEYCTL,
    HV_ARM64_ADD_KEY,
    HV_ARM64_REQUEST_KEY,
    HV_ARM64_ACCT,
    HV_ARM64_QUOTACTL,
    HV_ARM64_SYSLOG,
    HV_ARM64_SETTIMEOFDAY,
    HV_ARM64_CLOCK_SETTIME,
    HV_ARM64_ADJTIMEX,
    HV_ARM64_PERSONALITY,
    HV_ARM64_SCHED_SETSCHEDULER,
    HV_ARM64_SCHED_SETPARAM,
    HV_ARM64_IO_URING_SETUP,
    HV_ARM64_IO_URING_ENTER,
    HV_ARM64_IO_URING_REGISTER,
    HV_ARM64_OPEN_TREE,
    HV_ARM64_MOVE_MOUNT,
    HV_ARM64_FSOPEN,
    HV_ARM64_FSCONFIG,
    HV_ARM64_FSMOUNT,
    HV_ARM64_FSPICK,
    HV_ARM64_MOUNT_SETATTR,
    HV_ARM64_PIDFD_OPEN,
    HV_ARM64_PIDFD_GETFD,
    HV_ARM64_MIGRATE_PAGES,
    HV_ARM64_MOVE_PAGES,
    HV_ARM64_MBIND,
    HV_ARM64_SET_MEMPOLICY,
    HV_ARM64_GET_MEMPOLICY,
    HV_ARM64_KCMP,
};

const uint32_t* hypervm_get_aarch64_whitelist(size_t* out_count) {
    if (out_count) *out_count = sizeof(kAarch64SyscallWhitelist) / sizeof(kAarch64SyscallWhitelist[0]);
    return kAarch64SyscallWhitelist;
}

const uint32_t* hypervm_get_aarch64_blocked_syscalls(size_t* out_count) {
    if (out_count) *out_count = sizeof(kAarch64BlockedSyscalls) / sizeof(kAarch64BlockedSyscalls[0]);
    return kAarch64BlockedSyscalls;
}

static bool has_forbidden_guest_symlink_fragment(const char* norm) {
    if (!norm) return true;

    static const char* const kForbiddenSubstrs[] = {
        "/HyperVM",
        "com.hypervm",
        "/data/media",
        "/data/adb",
        "/debug_ramdisk",
        "/mnt/media_rw",
        "/mnt/pass_through",
        "/storage/self",
        "/sys/fs/selinux",
        "/dev/block",
        "/dev/mem",
        "/dev/kmem",
        "/dev/port",
        "/proc/kmsg",
        "/proc/kcore",
    };
    for (size_t i = 0; i < sizeof(kForbiddenSubstrs) / sizeof(kForbiddenSubstrs[0]); ++i) {
        if (strstr(norm, kForbiddenSubstrs[i]) != NULL) return true;
    }

    /* Block external storage /sdcard/ or /storage/emulated/ escape links */
    if (strncmp(norm, "/sdcard/", 8) == 0 || strcmp(norm, "/sdcard") == 0) return true;

    /* Block /proc/<pid|self|thread-self>/{root,cwd,ns,mem,exe} host breakout symlinks */
    if (strncmp(norm, "/proc/", 6) == 0) {
        const char* seg = norm + 6;
        const char* slash = strchr(seg, '/');
        if (slash != NULL) {
            const char* sub = slash + 1;
            if (strncmp(sub, "root", 4) == 0 && (sub[4] == '\0' || sub[4] == '/')) return true;
            if (strncmp(sub, "cwd", 3) == 0 && (sub[3] == '\0' || sub[3] == '/')) return true;
            if (strncmp(sub, "ns", 2) == 0 && (sub[2] == '\0' || sub[2] == '/')) return true;
            if (strncmp(sub, "mem", 3) == 0 && (sub[3] == '\0' || sub[3] == '/')) return true;
            if (strncmp(sub, "exe", 3) == 0 && (sub[3] == '\0' || sub[3] == '/')) return true;
            if (strncmp(sub, "fd", 2) == 0 && (sub[2] == '\0' || sub[2] == '/')) {
                /* Permit /proc/self/fd(/N) needed for /dev/fd, reject numeric PID /proc/1/fd */
                if (strncmp(seg, "self/", 5) != 0) return true;
            }
        }
    }

    return false;
}

static bool normalize_guest_path(const char* raw, int initial_depth, char* out, size_t out_sz, int* out_min_depth) {
    if (!raw || !out || out_sz < 4) return false;
    const char* segs[256];
    size_t seg_lens[256];
    int nsegs = 0;
    int depth = initial_depth;
    int min_depth = initial_depth;

    const char* p = raw;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char* start = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - start);
        if (len == 1 && start[0] == '.') {
            continue;
        }
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            depth--;
            if (depth < min_depth) min_depth = depth;
            if (depth < 0) {
                if (out_min_depth) *out_min_depth = min_depth;
                return false;
            }
            if (nsegs > 0) nsegs--;
            continue;
        }
        if (nsegs >= 255) return false;
        segs[nsegs] = start;
        seg_lens[nsegs] = len;
        nsegs++;
        depth++;
    }

    if (out_min_depth) *out_min_depth = min_depth;

    size_t pos = 0;
    out[pos++] = '/';
    for (int i = 0; i < nsegs; ++i) {
        if (i > 0) {
            if (pos + 1 >= out_sz) return false;
            out[pos++] = '/';
        }
        if (pos + seg_lens[i] >= out_sz) return false;
        memcpy(out + pos, segs[i], seg_lens[i]);
        pos += seg_lens[i];
    }
    out[pos] = '\0';
    return true;
}

bool hypervm_is_safe_guest_symlink(const char* target, const char* guest_parent_dir) {
    if (!target || target[0] == '\0') return false;
    size_t tlen = strlen(target);
    if (tlen >= 4096) return false;

    /* Count clean depth of guest_parent_dir inside guest rootfs */
    char norm_parent[4096];
    int parent_min_depth = 0;
    if (guest_parent_dir && guest_parent_dir[0] != '\0') {
        if (!normalize_guest_path(guest_parent_dir, 0, norm_parent, sizeof(norm_parent), &parent_min_depth)) {
            return false;
        }
    } else {
        strcpy(norm_parent, "/");
    }

    int parent_depth = 0;
    if (strcmp(norm_parent, "/") != 0) {
        const char* p = norm_parent + 1;
        while (*p) {
            parent_depth++;
            const char* slash = strchr(p, '/');
            if (!slash) break;
            p = slash + 1;
        }
    }

    char norm_target[4096];
    int target_min_depth = 0;
    if (target[0] == '/') {
        /* Absolute guest symlink: normalize from root `/` (depth 0); any `..` above `/` is rejected */
        if (!normalize_guest_path(target, 0, norm_target, sizeof(norm_target), &target_min_depth)) {
            return false;
        }
        if (target_min_depth < 0) return false;
    } else {
        /* Relative symlink: verify depth from guest_parent_dir NEVER drops below 0 (outside $ROOTFS) */
        if (!normalize_guest_path(target, parent_depth, norm_target, sizeof(norm_target), &target_min_depth)) {
            return false;
        }
        if (target_min_depth < 0) return false;

        /* Also inspect combined virtual guest path `guest_parent_dir + "/" + target` */
        char combined[4096];
        int n = snprintf(
            combined,
            sizeof(combined),
            "%s/%s",
            (strcmp(norm_parent, "/") == 0) ? "" : norm_parent,
            target
        );
        if (n <= 0 || (size_t)n >= sizeof(combined)) return false;
        if (!normalize_guest_path(combined, 0, norm_target, sizeof(norm_target), &target_min_depth)) {
            return false;
        }
    }

    if (has_forbidden_guest_symlink_fragment(norm_target)) {
        return false;
    }
    return true;
}

static bool emit_insn(
    struct hypervm_bpf_insn* buf,
    size_t max_insns,
    size_t* idx,
    uint16_t code,
    uint8_t jt,
    uint8_t jf,
    uint32_t k
) {
    if (*idx >= max_insns) return false;
    buf[*idx].code = code;
    buf[*idx].jt = jt;
    buf[*idx].jf = jf;
    buf[*idx].k = k;
    (*idx)++;
    return true;
}

#define EMIT(code, jt, jf, k) do { if (!emit_insn(out_insns, max_insns, &n, (code), (jt), (jf), (k))) return 0; } while (0)

size_t hypervm_build_seccomp_whitelist_aarch64(
    struct hypervm_bpf_insn* out_insns,
    size_t max_insns,
    bool allow_proot_avoider,
    bool allow_inet
) {
    if (!out_insns || max_insns < 64) return 0;
    size_t n = 0;

    /* 1. Validate architecture == AUDIT_ARCH_AARCH64; otherwise KILL */
    EMIT(BPF_LD | BPF_W | BPF_ABS, 0, 0, 4u /* offsetof(seccomp_data, arch) */);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 1, 0, (uint32_t)AUDIT_ARCH_AARCH64);
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_KILL);

    /* 2. Load syscall number */
    EMIT(BPF_LD | BPF_W | BPF_ABS, 0, 0, 0u /* offsetof(seccomp_data, nr) */);

    /* Optional PRoot SYSCALL_AVOIDER (-1) support when running inside userspace PRoot */
    if (allow_proot_avoider) {
        EMIT(BPF_JMP | BPF_JEQ | BPF_K, 0, 1, 0xFFFFFFFFu);
        EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ALLOW);
    }

    /* 3. Arg-filtered clone(__NR_clone = 220): forbid ANY CLONE_NEW* namespace creation flags */
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 0, 5, (uint32_t)HV_ARM64_CLONE);
    EMIT(BPF_LD | BPF_W | BPF_ABS, 0, 0, 16u /* offsetof(seccomp_data, args[0]) low word */);
    EMIT(BPF_ALU | BPF_AND | BPF_K, 0, 0, (uint32_t)HV_CLONE_NEW_MASK);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 1, 0, 0u);
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ERRNO | ((uint32_t)EPERM & 0x0000ffffu));
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ALLOW);

    /* 4. Arg-filtered prctl(__NR_prctl = 167): forbid PR_SET_MM (35) and PR_CAP_AMBIENT (47) */
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 0, 5, (uint32_t)HV_ARM64_PRCTL);
    EMIT(BPF_LD | BPF_W | BPF_ABS, 0, 0, 16u /* args[0] = option */);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 2, 0, (uint32_t)PR_SET_MM);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 1, 0, (uint32_t)PR_CAP_AMBIENT);
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ALLOW);
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ERRNO | ((uint32_t)EPERM & 0x0000ffffu));

    // Allow local Android IPC, and only expose IP sockets when enabled at launch.
    // Both socket and socketpair are inspected before the broad syscall list.
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 1, 0, (uint32_t)HV_ARM64_SOCKET);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 0, 7, (uint32_t)HV_ARM64_SOCKETPAIR);
    EMIT(BPF_LD | BPF_W | BPF_ABS, 0, 0, 16u);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 4, 0, AF_UNIX);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, 3, 0, AF_NETLINK);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, allow_inet ? 2 : 0, 0, AF_INET);
    EMIT(BPF_JMP | BPF_JEQ | BPF_K, allow_inet ? 1 : 0, 0, AF_INET6);
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ERRNO | (uint32_t)EPERM);
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ALLOW);

    /* 5. Strict whitelist checks (short forward offsets jt=0, jf=1 immune to 255-insn limit) */
    size_t wl_count = 0;
    const uint32_t* wl = hypervm_get_aarch64_whitelist(&wl_count);
    for (size_t i = 0; i < wl_count; ++i) {
        EMIT(BPF_JMP | BPF_JEQ | BPF_K, 0, 1, wl[i]);
        EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ALLOW);
    }

    /* 6. Default deny: return EPERM for every non-whitelisted syscall */
    EMIT(BPF_RET | BPF_K, 0, 0, SECCOMP_RET_ERRNO | ((uint32_t)EPERM & 0x0000ffffu));
    return n;
}

#undef EMIT

int hypervm_install_seccomp_whitelist(bool allow_proot_avoider) {
#ifdef __aarch64__
    // The Android app already inherits Android's seccomp filter. Stack ours
    // explicitly; PR_GET_SECCOMP cannot tell which policy was installed.
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        return -1;
    }

    struct hypervm_bpf_insn insns[HYPERVM_SECCOMP_MAX_INSNS];
    const char* inet = getenv("HYPERVM_ALLOW_INET");
    size_t count = hypervm_build_seccomp_whitelist_aarch64(
        insns, HYPERVM_SECCOMP_MAX_INSNS, allow_proot_avoider, inet && strcmp(inet, "1") == 0);
    if (count == 0 || count > 0xffffu) {
        errno = EINVAL;
        return -1;
    }

    struct sock_filter kfilter[HYPERVM_SECCOMP_MAX_INSNS];
    for (size_t i = 0; i < count; ++i) {
        kfilter[i].code = insns[i].code;
        kfilter[i].jt = insns[i].jt;
        kfilter[i].jf = insns[i].jf;
        kfilter[i].k = insns[i].k;
    }

    struct sock_fprog prog;
    memset(&prog, 0, sizeof(prog));
    prog.len = (unsigned short)count;
    prog.filter = kfilter;

    if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog, 0, 0) != 0) {
        return -1;
    }
    return 0;
#else
    (void)allow_proot_avoider;
    errno = ENOSYS;
    return -1;
#endif
}
