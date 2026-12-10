#define _GNU_SOURCE
#define BIONIC_IOCTL_NO_SIGNEDNESS_OVERLOAD
#include "hypervm_binder_proto.h"
#include "seccomp_policy.h"

#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/android/binder.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

/* ============================================================================
 * Real libc function pointers resolved via dlsym(RTLD_NEXT)
 * ============================================================================ */
typedef int (*fn_open_t)(const char*, int, ...);
typedef int (*fn_openat_t)(int, const char*, int, ...);
typedef int (*fn_open_2_t)(const char*, int);
typedef int (*fn_openat_2_t)(int, const char*, int);
typedef FILE* (*fn_fopen_t)(const char*, const char*);
typedef int (*fn_close_t)(int);
typedef int (*fn_dup_t)(int);
typedef int (*fn_dup2_t)(int, int);
typedef int (*fn_dup3_t)(int, int, int);
typedef int (*fn_fcntl_t)(int, int, ...);
typedef int (*fn_fstat_t)(int, struct stat*);
typedef int (*fn_fstat64_t)(int, struct stat64*);
typedef ssize_t (*fn_readlink_t)(const char*, char*, size_t);
typedef ssize_t (*fn_readlinkat_t)(int, const char*, char*, size_t);
typedef int (*fn_execve_t)(const char*, char* const[], char* const[]);
typedef int (*fn_execv_t)(const char*, char* const[]);
typedef int (*fn_execvp_t)(const char*, char* const[]);
typedef int (*fn_execvpe_t)(const char*, char* const[], char* const[]);
typedef int (*fn_ioctl_t)(int, int, ...);
typedef void* (*fn_mmap_t)(void*, size_t, int, int, int, off_t);
typedef void* (*fn_mmap64_t)(void*, size_t, int, int, int, off64_t);
typedef int (*fn_munmap_t)(void*, size_t);

static fn_open_t real_open = NULL;
static fn_open_t real_open64 = NULL;
static fn_openat_t real_openat = NULL;
static fn_openat_t real_openat64 = NULL;
static fn_open_2_t real_open_2 = NULL;
static fn_openat_2_t real_openat_2 = NULL;
static fn_fopen_t real_fopen = NULL;
static fn_fopen_t real_fopen64 = NULL;
static fn_close_t real_close = NULL;
static fn_dup_t real_dup = NULL;
static fn_dup2_t real_dup2 = NULL;
static fn_dup3_t real_dup3 = NULL;
static fn_fcntl_t real_fcntl = NULL;
static fn_fstat_t real_fstat = NULL;
static fn_fstat64_t real_fstat64 = NULL;
static fn_readlink_t real_readlink = NULL;
static fn_readlinkat_t real_readlinkat = NULL;
static fn_execve_t real_execve = NULL;
static fn_execv_t real_execv = NULL;
static fn_execvp_t real_execvp = NULL;
static fn_execvpe_t real_execvpe = NULL;
static fn_ioctl_t real_ioctl = NULL;
static fn_mmap_t real_mmap = NULL;
static fn_mmap64_t real_mmap64 = NULL;
static fn_munmap_t real_munmap = NULL;

static pthread_once_t g_syms_once = PTHREAD_ONCE_INIT;

static void resolve_real_syms(void) {
    real_open = (fn_open_t)dlsym(RTLD_NEXT, "open");
    real_open64 = (fn_open_t)dlsym(RTLD_NEXT, "open64");
    real_openat = (fn_openat_t)dlsym(RTLD_NEXT, "openat");
    real_openat64 = (fn_openat_t)dlsym(RTLD_NEXT, "openat64");
    real_open_2 = (fn_open_2_t)dlsym(RTLD_NEXT, "__open_2");
    real_openat_2 = (fn_openat_2_t)dlsym(RTLD_NEXT, "__openat_2");
    real_fopen = (fn_fopen_t)dlsym(RTLD_NEXT, "fopen");
    real_fopen64 = (fn_fopen_t)dlsym(RTLD_NEXT, "fopen64");
    real_close = (fn_close_t)dlsym(RTLD_NEXT, "close");
    real_dup = (fn_dup_t)dlsym(RTLD_NEXT, "dup");
    real_dup2 = (fn_dup2_t)dlsym(RTLD_NEXT, "dup2");
    real_dup3 = (fn_dup3_t)dlsym(RTLD_NEXT, "dup3");
    real_fcntl = (fn_fcntl_t)dlsym(RTLD_NEXT, "fcntl");
    real_fstat = (fn_fstat_t)dlsym(RTLD_NEXT, "fstat");
    real_fstat64 = (fn_fstat64_t)dlsym(RTLD_NEXT, "fstat64");
    real_readlink = (fn_readlink_t)dlsym(RTLD_NEXT, "readlink");
    real_readlinkat = (fn_readlinkat_t)dlsym(RTLD_NEXT, "readlinkat");
    real_execve = (fn_execve_t)dlsym(RTLD_NEXT, "execve");
    real_execv = (fn_execv_t)dlsym(RTLD_NEXT, "execv");
    real_execvp = (fn_execvp_t)dlsym(RTLD_NEXT, "execvp");
    real_execvpe = (fn_execvpe_t)dlsym(RTLD_NEXT, "execvpe");
    real_ioctl = (fn_ioctl_t)dlsym(RTLD_NEXT, "ioctl");
    real_mmap = (fn_mmap_t)dlsym(RTLD_NEXT, "mmap");
    real_mmap64 = (fn_mmap64_t)dlsym(RTLD_NEXT, "mmap64");
    real_munmap = (fn_munmap_t)dlsym(RTLD_NEXT, "munmap");
}

static inline void ensure_syms(void) {
    pthread_once(&g_syms_once, resolve_real_syms);
}

static inline uint32_t current_tid(void) {
    return (uint32_t)syscall(SYS_gettid);
}

/* ============================================================================
 * Part 1: Shared-memory Android System Properties (/data/hypervm/props.shm)
 * ============================================================================ */
#define PROP_AREA_MAGIC 0x48565052u /* 'HVPR' */
#define MAX_PROPS 2048
#define HYPERVM_PROP_NAME_MAX 128
#define HYPERVM_PROP_VALUE_MAX 92

struct prop_info {
    volatile uint32_t serial;
    char name[HYPERVM_PROP_NAME_MAX];
    char value[HYPERVM_PROP_VALUE_MAX];
};

struct HyperPropArea {
    uint32_t magic;
    volatile uint32_t global_serial;
    volatile uint32_t count;
    uint32_t reserved;
    struct prop_info slots[MAX_PROPS];
};

static struct HyperPropArea* g_prop_area = NULL;
static pthread_mutex_t g_prop_mutex = PTHREAD_MUTEX_INITIALIZER;

static void prop_upsert_locked(const char* name, const char* value) {
    if (!g_prop_area || !name || !name[0]) return;
    if (!value) value = "";

    uint32_t cnt = g_prop_area->count;
    for (uint32_t i = 0; i < cnt; ++i) {
        if (strcmp(g_prop_area->slots[i].name, name) == 0) {
            snprintf(g_prop_area->slots[i].value, HYPERVM_PROP_VALUE_MAX, "%s", value);
            __sync_fetch_and_add(&g_prop_area->slots[i].serial, 1);
            __sync_fetch_and_add(&g_prop_area->global_serial, 1);
            return;
        }
    }

    if (cnt >= MAX_PROPS) return;
    struct prop_info* slot = &g_prop_area->slots[cnt];
    snprintf(slot->name, HYPERVM_PROP_NAME_MAX, "%s", name);
    snprintf(slot->value, HYPERVM_PROP_VALUE_MAX, "%s", value);
    slot->serial = 1;
    __sync_synchronize();
    g_prop_area->count = cnt + 1;
    __sync_fetch_and_add(&g_prop_area->global_serial, 1);
}

static void load_prop_file_locked(const char* path) {
    int fd = real_open(path, O_RDONLY);
    if (fd < 0) return;

    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0 || st.st_size > 2 * 1024 * 1024) {
        real_close(fd);
        return;
    }

    size_t len = (size_t)st.st_size;
    char* buf = (char*)malloc(len + 1);
    if (!buf) {
        real_close(fd);
        return;
    }

    size_t off = 0;
    while (off < len) {
        ssize_t r = read(fd, buf + off, len - off);
        if (r <= 0) break;
        off += (size_t)r;
    }
    real_close(fd);
    buf[off] = '\0';

    char* p = buf;
    while (*p) {
        char* nl = strchr(p, '\n');
        if (nl) *nl = '\0';

        /* Trim leading whitespace */
        while (*p == ' ' || *p == '\t' || *p == '\r') p++;
        if (*p != '\0' && *p != '#') {
            char* eq = strchr(p, '=');
            if (eq) {
                *eq = '\0';
                char* key = p;
                char* val = eq + 1;
                size_t kl = strlen(key);
                while (kl > 0 && (key[kl - 1] == ' ' || key[kl - 1] == '\t')) key[--kl] = '\0';
                size_t vl = strlen(val);
                while (vl > 0 && (val[vl - 1] == '\r' || val[vl - 1] == ' ' || val[vl - 1] == '\t')) {
                    val[--vl] = '\0';
                }
                if (key[0] != '\0') {
                    prop_upsert_locked(key, val);
                }
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    free(buf);
}

static const char* detect_guest_egl_tag(void) {
    if (access("/vendor/lib64/egl/libGLES_hypervm.so", F_OK) == 0 ||
        access("/system/lib64/egl/libGLES_hypervm.so", F_OK) == 0 ||
        access("/vendor/lib64/egl/libEGL_hypervm.so", F_OK) == 0 ||
        access("/system/lib64/egl/libEGL_hypervm.so", F_OK) == 0) {
        return "hypervm";
    }
    if (access("/system/lib64/egl/libEGL_swiftshader.so", F_OK) == 0 ||
        access("/vendor/lib64/egl/libEGL_swiftshader.so", F_OK) == 0) {
        return "swiftshader";
    }
    if (access("/dev/kgsl-3d0", R_OK | W_OK) == 0 &&
        access("/vendor/lib64/egl/libEGL_adreno.so", F_OK) == 0 &&
        access("/vendor/lib64/egl/libGLESv2_adreno.so", F_OK) == 0) {
        return "adreno";
    }
    if (access("/system/lib64/egl/libGLES_android.so", F_OK) == 0) {
        return "android";
    }
    return "hypervm";
}

static void seed_essential_defaults_locked(void) {
    prop_upsert_locked("ro.product.cpu.abi", "arm64-v8a");
    prop_upsert_locked("ro.product.cpu.abilist", "arm64-v8a,armeabi-v7a,armeabi");
    prop_upsert_locked("ro.product.cpu.abilist64", "arm64-v8a");
    prop_upsert_locked("ro.product.cpu.abilist32", "armeabi-v7a,armeabi");
    prop_upsert_locked("ro.zygote", "zygote64");
    prop_upsert_locked("ro.dalvik.vm.isa.arm64", "arm64");
    prop_upsert_locked("ro.dalvik.vm.isa.arm", "arm");
    prop_upsert_locked("dalvik.vm.isa.arm64.variant", "kryo");
    prop_upsert_locked("dalvik.vm.isa.arm64.features", "default");
    prop_upsert_locked("dalvik.vm.isa.arm.variant", "cortex-a53");
    prop_upsert_locked("dalvik.vm.isa.arm.features", "default");
    prop_upsert_locked("ro.build.version.sdk", "28");
    prop_upsert_locked("ro.product.first_api_level", "28");
    prop_upsert_locked("ro.board.api_level", "28");
    prop_upsert_locked("ro.build.version.release", "9");
    prop_upsert_locked("ro.hardware", "virtual");
    prop_upsert_locked("ro.hardware.gralloc", "virtual");
    prop_upsert_locked("ro.hardware.hwcomposer", "virtual");
    prop_upsert_locked("ro.hardware.egl", detect_guest_egl_tag());
    prop_upsert_locked("ro.hardware.vulkan", "none");
    prop_upsert_locked("ro.libagl", "1");
    prop_upsert_locked("debug.egl.hw", "0");
    prop_upsert_locked("debug.sf.hw", "0");
    prop_upsert_locked("debug.sf.no_hw_vsync", "1");
    prop_upsert_locked("debug.sf.latch_unsignaled", "1");
    prop_upsert_locked("debug.sf.disable_backpressure", "1");
    prop_upsert_locked("debug.renderengine.backend", "gles");
    prop_upsert_locked("debug.hwui.renderer", "skiagl");
    prop_upsert_locked("ro.opengles.version", "131072");
    prop_upsert_locked("ro.sf.lcd_density", "320");
    prop_upsert_locked("ro.crypto.state", "unsupported");
    prop_upsert_locked("ro.boot.veritymode", "disabled");
    prop_upsert_locked("ro.boot.verifiedbootstate", "green");
    prop_upsert_locked("vold.decrypt", "trigger_restart_framework");
    prop_upsert_locked("sys.use_memfd", "true");
    prop_upsert_locked("dalvik.vm.extra-opts", "-Xnorelocate");
    prop_upsert_locked("ro.setupwizard.mode", "DISABLED");
    prop_upsert_locked("persist.hypervm.container", "1");
    prop_upsert_locked("wifi.interface", "wlan0");
    prop_upsert_locked("wlan.driver.status", "ok");
    prop_upsert_locked("net.dns1", "8.8.8.8");
    prop_upsert_locked("net.dns2", "1.1.1.1");
    prop_upsert_locked("ro.radio.noril", "yes");
}

static void lock_fd(int fd, short type) {
    struct flock fl;
    memset(&fl, 0, sizeof(fl));
    fl.l_type = type;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0;
    while (fcntl(fd, F_SETLKW, &fl) != 0 && errno == EINTR) {}
}

static struct HyperPropArea* ensure_props(void) {
    ensure_syms();
    if (g_prop_area && g_prop_area->magic == PROP_AREA_MAGIC) {
        return g_prop_area;
    }

    pthread_mutex_lock(&g_prop_mutex);
    if (g_prop_area && g_prop_area->magic == PROP_AREA_MAGIC) {
        pthread_mutex_unlock(&g_prop_mutex);
        return g_prop_area;
    }

    const size_t area_size = sizeof(struct HyperPropArea);
    int fd = real_open("/data/hypervm/props.shm", O_CREAT | O_RDWR, 0666);
    if (fd >= 0) {
        fchmod(fd, 0666);
        lock_fd(fd, F_WRLCK);
        struct stat st;
        if (fstat(fd, &st) == 0 && (size_t)st.st_size < area_size) {
            ftruncate(fd, (off_t)area_size);
        }
        void* ptr = real_mmap(NULL, area_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (ptr != MAP_FAILED) {
            struct HyperPropArea* area = (struct HyperPropArea*)ptr;
            if (area->magic != PROP_AREA_MAGIC) {
                memset(area, 0, area_size);
                g_prop_area = area;
                seed_essential_defaults_locked();
                load_prop_file_locked("/default.prop");
                load_prop_file_locked("/prop.default");
                load_prop_file_locked("/system/etc/prop.default");
                load_prop_file_locked("/vendor/default.prop");
                load_prop_file_locked("/vendor/build.prop");
                load_prop_file_locked("/product/build.prop");
                load_prop_file_locked("/product/etc/build.prop");
                load_prop_file_locked("/system_ext/etc/build.prop");
                load_prop_file_locked("/system/build.prop");
                load_prop_file_locked("/data/local/hypervm_runtime.prop");
                __sync_synchronize();
                area->magic = PROP_AREA_MAGIC;
            } else {
                g_prop_area = area;
            }
        }
        lock_fd(fd, F_UNLCK);
        real_close(fd);
    }

    if (!g_prop_area) {
        void* anon = real_mmap(NULL, area_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (anon != MAP_FAILED) {
            struct HyperPropArea* area = (struct HyperPropArea*)anon;
            memset(area, 0, area_size);
            g_prop_area = area;
            seed_essential_defaults_locked();
            load_prop_file_locked("/default.prop");
            load_prop_file_locked("/system/build.prop");
            load_prop_file_locked("/data/local/hypervm_runtime.prop");
            area->magic = PROP_AREA_MAGIC;
        }
    }

    pthread_mutex_unlock(&g_prop_mutex);
    return g_prop_area;
}

__attribute__((visibility("default")))
const struct prop_info* __system_property_find(const char* name) {
    if (!name || !name[0]) return NULL;
    struct HyperPropArea* area = ensure_props();
    if (!area) return NULL;
    uint32_t cnt = area->count;
    if (cnt > MAX_PROPS) cnt = MAX_PROPS;
    for (uint32_t i = 0; i < cnt; ++i) {
        if (strcmp(area->slots[i].name, name) == 0) {
            return &area->slots[i];
        }
    }
    return NULL;
}

__attribute__((visibility("default")))
int __system_property_get(const char* name, char* value) {
    if (!value) return 0;
    value[0] = '\0';
    const struct prop_info* pi = __system_property_find(name);
    if (!pi) return 0;
    snprintf(value, HYPERVM_PROP_VALUE_MAX, "%s", pi->value);
    return (int)strlen(value);
}

__attribute__((visibility("default")))
int __system_property_read(const struct prop_info* pi, char* name, char* value) {
    if (!pi) return 0;
    if (name) snprintf(name, HYPERVM_PROP_NAME_MAX, "%s", pi->name);
    if (value) {
        snprintf(value, HYPERVM_PROP_VALUE_MAX, "%s", pi->value);
        return (int)strlen(value);
    }
    return (int)strlen(pi->value);
}

__attribute__((visibility("default")))
void __system_property_read_callback(
    const struct prop_info* pi,
    void (*callback)(void* cookie, const char* name, const char* value, uint32_t serial),
    void* cookie
) {
    if (!pi || !callback) return;
    callback(cookie, pi->name, pi->value, pi->serial);
}

__attribute__((visibility("default")))
int __system_property_foreach(
    void (*callback)(const struct prop_info* pi, void* cookie),
    void* cookie
) {
    if (!callback) return 0;
    struct HyperPropArea* area = ensure_props();
    if (!area) return 0;
    uint32_t cnt = area->count;
    if (cnt > MAX_PROPS) cnt = MAX_PROPS;
    for (uint32_t i = 0; i < cnt; ++i) {
        callback(&area->slots[i], cookie);
    }
    return 0;
}

__attribute__((visibility("default")))
const struct prop_info* __system_property_find_nth(unsigned n) {
    struct HyperPropArea* area = ensure_props();
    if (!area || n >= area->count || n >= MAX_PROPS) return NULL;
    return &area->slots[n];
}

__attribute__((visibility("default")))
unsigned int __system_property_serial(const struct prop_info* pi) {
    return pi ? pi->serial : 0u;
}

__attribute__((visibility("default")))
unsigned int __system_property_area_serial(void) {
    struct HyperPropArea* area = ensure_props();
    return area ? area->global_serial : 0u;
}

__attribute__((visibility("default")))
int __system_property_set(const char* key, const char* value) {
    if (!key || !key[0]) return -1;
    struct HyperPropArea* area = ensure_props();
    if (!area) return -1;

    pthread_mutex_lock(&g_prop_mutex);
    int fd = real_open("/data/hypervm/props.shm", O_RDWR);
    if (fd >= 0) lock_fd(fd, F_WRLCK);
    prop_upsert_locked(key, value ? value : "");
    if (fd >= 0) {
        lock_fd(fd, F_UNLCK);
        real_close(fd);
    }
    pthread_mutex_unlock(&g_prop_mutex);
    return 0;
}

__attribute__((visibility("default")))
int __system_property_add(const char* name, unsigned int namelen, const char* value, unsigned int valuelen) {
    (void)namelen;
    (void)valuelen;
    return __system_property_set(name, value);
}

__attribute__((visibility("default")))
int __system_property_update(struct prop_info* pi, const char* value, unsigned int len) {
    (void)len;
    if (!pi) return -1;
    return __system_property_set(pi->name, value);
}

__attribute__((visibility("default")))
bool __system_property_wait(
    const struct prop_info* pi,
    uint32_t old_serial,
    uint32_t* new_serial_ptr,
    const struct timespec* relative_timeout
) {
    struct HyperPropArea* area = ensure_props();
    uint64_t wait_ns = 1000000000ull; /* 1s default cap */
    if (relative_timeout) {
        wait_ns = (uint64_t)relative_timeout->tv_sec * 1000000000ull + (uint64_t)relative_timeout->tv_nsec;
    }
    uint64_t waited = 0;
    const uint64_t step_ns = 5000000ull; /* 5ms */
    while (waited <= wait_ns) {
        uint32_t cur = pi ? pi->serial : (area ? area->global_serial : 0u);
        if (cur != old_serial) {
            if (new_serial_ptr) *new_serial_ptr = cur;
            return true;
        }
        struct timespec ts = { .tv_sec = 0, .tv_nsec = (long)step_ns };
        nanosleep(&ts, NULL);
        waited += step_ns;
    }
    if (new_serial_ptr) *new_serial_ptr = pi ? pi->serial : (area ? area->global_serial : 0u);
    return false;
}

__attribute__((visibility("default")))
uint32_t __system_property_wait_any(uint32_t old_serial) {
    uint32_t next = old_serial;
    __system_property_wait(NULL, old_serial, &next, NULL);
    return next;
}

/* ============================================================================
 * Part 2: Guest liblog -> stderr forwarding so boot log captures ALOG* lines
 * ============================================================================ */
static __thread int tls_in_log = 0;

static char prio_char(int prio) {
    switch (prio) {
        case ANDROID_LOG_VERBOSE: return 'V';
        case ANDROID_LOG_DEBUG:   return 'D';
        case ANDROID_LOG_INFO:    return 'I';
        case ANDROID_LOG_WARN:    return 'W';
        case ANDROID_LOG_ERROR:   return 'E';
        case ANDROID_LOG_FATAL:   return 'F';
        default:                  return 'I';
    }
}

static void emit_guest_log(int prio, const char* tag, const char* text) {
    if (tls_in_log || prio < ANDROID_LOG_INFO || !text || !text[0]) return;
    tls_in_log = 1;
    char line[1024];
    int n = snprintf(
        line,
        sizeof(line),
        "[GUEST/%c/%s] %s\n",
        prio_char(prio),
        (tag && tag[0]) ? tag : "android",
        text
    );
    if (n > 0) {
        size_t wn = (size_t)n >= sizeof(line) ? sizeof(line) - 1 : (size_t)n;
        ssize_t ignored = write(STDERR_FILENO, line, wn);
        (void)ignored;
    }
    tls_in_log = 0;
}

__attribute__((visibility("default")))
int __android_log_write(int prio, const char* tag, const char* text) {
    emit_guest_log(prio, tag, text);
    return 1;
}

__attribute__((visibility("default")))
int __android_log_buf_write(int bufID, int prio, const char* tag, const char* text) {
    (void)bufID;
    emit_guest_log(prio, tag, text);
    return 1;
}

__attribute__((visibility("default")))
int __android_log_vprint(int prio, const char* tag, const char* fmt, va_list ap) {
    char buf[1024];
    vsnprintf(buf, sizeof(buf), fmt ? fmt : "", ap);
    emit_guest_log(prio, tag, buf);
    return 1;
}

__attribute__((visibility("default")))
int __android_log_print(int prio, const char* tag, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = __android_log_vprint(prio, tag, fmt, ap);
    va_end(ap);
    return r;
}

__attribute__((visibility("default")))
int __android_log_buf_print(int bufID, int prio, const char* tag, const char* fmt, ...) {
    (void)bufID;
    va_list ap;
    va_start(ap, fmt);
    int r = __android_log_vprint(prio, tag, fmt, ap);
    va_end(ap);
    return r;
}

__attribute__((visibility("default")))
void __android_log_assert(const char* cond, const char* tag, const char* fmt, ...) {
    char buf[1024];
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
    } else {
        snprintf(buf, sizeof(buf), "Assertion failed: %s", cond ? cond : "?");
    }
    emit_guest_log(ANDROID_LOG_FATAL, tag, buf);
    abort();
}

/* ============================================================================
 * Part 3: Userspace Binder Client Shim (hooks /dev/binder, hwbinder, vndbinder)
 * ============================================================================ */
#define MAX_TRACKED_FDS 4096
#define ARENA_SLOTS 256

struct ArenaBlock {
    bool used;
    uintptr_t ptr;
    size_t len;
};

struct BinderFdState {
    bool active;
    int refcount;
    uint32_t domain;
    uint32_t owner_pid;
    uint8_t* arena_base;
    size_t arena_size;
    size_t arena_cursor;
    struct ArenaBlock blocks[ARENA_SLOTS];
    pthread_mutex_t lock;
    pthread_mutex_t read_lock;
};

static struct BinderFdState* g_binder_fds[MAX_TRACKED_FDS];
static pthread_mutex_t g_fds_table_lock = PTHREAD_MUTEX_INITIALIZER;

static inline struct BinderFdState* get_binder_state(int fd) {
    if (fd < 0 || fd >= MAX_TRACKED_FDS) return NULL;
    struct BinderFdState* st = g_binder_fds[fd];
    if (!st || !st->active || st->owner_pid != (uint32_t)getpid()) return NULL;
    return st;
}

static void destroy_binder_state(struct BinderFdState* st, uint8_t* arena_base, size_t arena_size) {
    if (arena_base && arena_base != MAP_FAILED && arena_size > 0) {
        if (real_munmap) {
            real_munmap(arena_base, arena_size);
        } else {
            munmap(arena_base, arena_size);
        }
    }
    if (st) {
        pthread_mutex_destroy(&st->lock);
        pthread_mutex_destroy(&st->read_lock);
        free(st);
    }
}

static struct BinderFdState* release_binder_fd_locked(
    int fd,
    uint8_t** out_arena,
    size_t* out_len
) {
    *out_arena = NULL;
    *out_len = 0;
    if (fd < 0 || fd >= MAX_TRACKED_FDS) return NULL;
    struct BinderFdState* st = g_binder_fds[fd];
    g_binder_fds[fd] = NULL;
    if (!st) return NULL;
    st->refcount--;
    if (st->refcount > 0) return NULL;

    st->active = false;
    pthread_mutex_lock(&st->lock);
    *out_arena = st->arena_base;
    *out_len = st->arena_size;
    st->arena_base = NULL;
    st->arena_size = 0;
    st->arena_cursor = 0;
    pthread_mutex_unlock(&st->lock);
    return st;
}

static void clone_binder_fd_mapping(int oldfd, int newfd) {
    if (newfd < 0 || newfd >= MAX_TRACKED_FDS || oldfd == newfd) return;
    uint8_t* old_arena = NULL;
    size_t old_len = 0;
    struct BinderFdState* destroy_st = NULL;

    pthread_mutex_lock(&g_fds_table_lock);
    destroy_st = release_binder_fd_locked(newfd, &old_arena, &old_len);
    if (oldfd >= 0 && oldfd < MAX_TRACKED_FDS) {
        struct BinderFdState* src = g_binder_fds[oldfd];
        if (src && src->active && src->owner_pid == (uint32_t)getpid()) {
            src->refcount++;
            g_binder_fds[newfd] = src;
        }
    }
    pthread_mutex_unlock(&g_fds_table_lock);

    if (destroy_st || old_arena) {
        destroy_binder_state(destroy_st, old_arena, old_len);
    }
}

static __thread int tls_thread_socks[HYPERVM_DOMAIN_COUNT] = { -1, -1, -1 };
static __thread int tls_reply_wait_depth[HYPERVM_DOMAIN_COUNT] = { 0, 0, 0 };
static __thread bool tls_is_pooled_looper[HYPERVM_DOMAIN_COUNT] = { false, false, false };
static __thread uint32_t tls_sock_pid = 0;
static __thread uint64_t tls_active_incoming_tx[32];
static __thread int tls_incoming_depth = 0;
static __thread uint64_t tls_local_seq = 1;
static int g_virtual_keepcaps = 0;

typedef int (*fn_access_t)(const char*, int);
typedef int (*fn_faccessat_t)(int, const char*, int, int);
typedef int (*fn_stat_t)(const char*, struct stat*);
typedef int (*fn_fstatat_t)(int, const char*, struct stat*, int);
typedef int (*fn_stat64_t)(const char*, struct stat64*);
typedef int (*fn_fstatat64_t)(int, const char*, struct stat64*, int);
typedef int (*fn_symlink_t)(const char*, const char*);
typedef int (*fn_symlinkat_t)(const char*, int, const char*);
typedef int (*fn_sched_setscheduler_t)(pid_t, int, const struct sched_param*);
typedef int (*fn_sched_setparam_t)(pid_t, const struct sched_param*);
typedef int (*fn_pthread_setschedparam_t)(pthread_t, int, const struct sched_param*);
typedef int (*fn_setpriority_t)(int, id_t, int);
typedef int (*fn_prctl_t)(int, unsigned long, unsigned long, unsigned long, unsigned long);
typedef int (*fn_unshare_t)(int);
typedef int (*fn_mount_t)(const char*, const char*, const char*, unsigned long, const void*);
typedef int (*fn_umount_t)(const char*);
typedef int (*fn_umount2_t)(const char*, int);
typedef int (*fn_setgroups_t)(size_t, const gid_t*);
typedef int (*fn_setresuid_t)(uid_t, uid_t, uid_t);
typedef int (*fn_setresgid_t)(gid_t, gid_t, gid_t);
typedef int (*fn_setuid_t)(uid_t);
typedef int (*fn_setgid_t)(gid_t);
typedef int (*fn_setreuid_t)(uid_t, uid_t);
typedef int (*fn_setregid_t)(gid_t, gid_t);

static fn_access_t real_access_fn = NULL;
static fn_faccessat_t real_faccessat_fn = NULL;
static fn_stat_t real_stat_fn = NULL;
static fn_stat_t real_lstat_fn = NULL;
static fn_fstatat_t real_fstatat_fn = NULL;
static fn_stat64_t real_stat64_fn = NULL;
static fn_stat64_t real_lstat64_fn = NULL;
static fn_fstatat64_t real_fstatat64_fn = NULL;
static fn_symlink_t real_symlink_fn = NULL;
static fn_symlinkat_t real_symlinkat_fn = NULL;
static fn_sched_setscheduler_t real_sched_setscheduler_fn = NULL;
static fn_sched_setparam_t real_sched_setparam_fn = NULL;
static fn_pthread_setschedparam_t real_pthread_setschedparam_fn = NULL;
static fn_setpriority_t real_setpriority_fn = NULL;
static fn_prctl_t real_prctl_fn = NULL;
static fn_unshare_t real_unshare_fn = NULL;
static fn_mount_t real_mount_fn = NULL;
static fn_umount_t real_umount_fn = NULL;
static fn_umount2_t real_umount2_fn = NULL;
static fn_setgroups_t real_setgroups_fn = NULL;
static fn_setresuid_t real_setresuid_fn = NULL;
static fn_setresgid_t real_setresgid_fn = NULL;
static fn_setuid_t real_setuid_fn = NULL;
static fn_setgid_t real_setgid_fn = NULL;
static fn_setreuid_t real_setreuid_fn = NULL;
static fn_setregid_t real_setregid_fn = NULL;

static void resolve_extra_fs_syms(void) {
    real_access_fn = (fn_access_t)dlsym(RTLD_NEXT, "access");
    real_faccessat_fn = (fn_faccessat_t)dlsym(RTLD_NEXT, "faccessat");
    real_stat_fn = (fn_stat_t)dlsym(RTLD_NEXT, "stat");
    real_lstat_fn = (fn_stat_t)dlsym(RTLD_NEXT, "lstat");
    real_fstatat_fn = (fn_fstatat_t)dlsym(RTLD_NEXT, "fstatat");
    real_stat64_fn = (fn_stat64_t)dlsym(RTLD_NEXT, "stat64");
    real_lstat64_fn = (fn_stat64_t)dlsym(RTLD_NEXT, "lstat64");
    real_fstatat64_fn = (fn_fstatat64_t)dlsym(RTLD_NEXT, "fstatat64");
    real_symlink_fn = (fn_symlink_t)dlsym(RTLD_NEXT, "symlink");
    real_symlinkat_fn = (fn_symlinkat_t)dlsym(RTLD_NEXT, "symlinkat");
    real_sched_setscheduler_fn = (fn_sched_setscheduler_t)dlsym(RTLD_NEXT, "sched_setscheduler");
    real_sched_setparam_fn = (fn_sched_setparam_t)dlsym(RTLD_NEXT, "sched_setparam");
    real_pthread_setschedparam_fn = (fn_pthread_setschedparam_t)dlsym(RTLD_NEXT, "pthread_setschedparam");
    real_setpriority_fn = (fn_setpriority_t)dlsym(RTLD_NEXT, "setpriority");
    real_prctl_fn = (fn_prctl_t)dlsym(RTLD_NEXT, "prctl");
    real_unshare_fn = (fn_unshare_t)dlsym(RTLD_NEXT, "unshare");
    real_mount_fn = (fn_mount_t)dlsym(RTLD_NEXT, "mount");
    real_umount_fn = (fn_umount_t)dlsym(RTLD_NEXT, "umount");
    real_umount2_fn = (fn_umount2_t)dlsym(RTLD_NEXT, "umount2");
    real_setgroups_fn = (fn_setgroups_t)dlsym(RTLD_NEXT, "setgroups");
    real_setresuid_fn = (fn_setresuid_t)dlsym(RTLD_NEXT, "setresuid");
    real_setresgid_fn = (fn_setresgid_t)dlsym(RTLD_NEXT, "setresgid");
    real_setuid_fn = (fn_setuid_t)dlsym(RTLD_NEXT, "setuid");
    real_setgid_fn = (fn_setgid_t)dlsym(RTLD_NEXT, "setgid");
    real_setreuid_fn = (fn_setreuid_t)dlsym(RTLD_NEXT, "setreuid");
    real_setregid_fn = (fn_setregid_t)dlsym(RTLD_NEXT, "setregid");
}

#define MAX_PENDING_BROKER_MSGS 32

struct PendingBrokerMsg {
    bool used;
    struct HyperBinderMsgHdr hdr;
    uint8_t* payload;
    int fds[HYPERVM_MAX_PASS_FDS];
    uint32_t num_fds;
};

static __thread struct PendingBrokerMsg tls_pending_msgs[MAX_PENDING_BROKER_MSGS];

static void clear_tls_pending_msgs(void) {
    for (int i = 0; i < MAX_PENDING_BROKER_MSGS; ++i) {
        if (tls_pending_msgs[i].used) {
            for (uint32_t f = 0; f < tls_pending_msgs[i].num_fds; ++f) {
                if (tls_pending_msgs[i].fds[f] >= 0) real_close(tls_pending_msgs[i].fds[f]);
            }
            if (tls_pending_msgs[i].payload) free(tls_pending_msgs[i].payload);
            tls_pending_msgs[i].payload = NULL;
            tls_pending_msgs[i].num_fds = 0;
            tls_pending_msgs[i].used = false;
        }
    }
}

static void on_fork_child(void) {
    for (int i = 0; i < HYPERVM_DOMAIN_COUNT; ++i) {
        tls_thread_socks[i] = -1;
        tls_reply_wait_depth[i] = 0;
        tls_is_pooled_looper[i] = false;
    }
    tls_sock_pid = (uint32_t)getpid();
    tls_incoming_depth = 0;
    clear_tls_pending_msgs();
    for (int f = 0; f < MAX_TRACKED_FDS; ++f) {
        g_binder_fds[f] = NULL;
    }
}

__attribute__((constructor))
static void hypervm_shims_ctor(void) {
    ensure_syms();
    resolve_extra_fs_syms();
    pthread_atfork(NULL, NULL, on_fork_child);
    if (getenv("HYPERVM_SECCOMP") && strcmp(getenv("HYPERVM_SECCOMP"), "1") == 0) {
        bool proot_mode = (getenv("HYPERVM_PROOT") && strcmp(getenv("HYPERVM_PROOT"), "1") == 0);
        hypervm_install_seccomp_whitelist(proot_mode);
    }
}

static int domain_from_path(const char* path) {
    if (!path) return -1;
    if (strcmp(path, "/dev/binder") == 0) return HYPERVM_DOMAIN_BINDER;
    if (strcmp(path, "/dev/hwbinder") == 0) return HYPERVM_DOMAIN_HWBINDER;
    if (strcmp(path, "/dev/vndbinder") == 0) return HYPERVM_DOMAIN_VNDBINDER;
    return -1;
}

static bool is_selinuxfs_path(const char* path) {
    if (!path) return false;
    return (strcmp(path, "/sys/fs/selinux") == 0 ||
            strncmp(path, "/sys/fs/selinux/", 16) == 0 ||
            strcmp(path, "/selinux") == 0 ||
            strncmp(path, "/selinux/", 9) == 0);
}

static bool is_timerslack_path(const char* path) {
    if (!path || strncmp(path, "/proc/", 6) != 0) return false;
    const char* tail = strstr(path, "/timerslack_ns");
    return (tail && tail[14] == '\0');
}

static bool is_sched_control_path(const char* path) {
    if (!path) return false;
    if (strncmp(path, "/dev/stune", 10) == 0 || strncmp(path, "/dev/cpuctl", 11) == 0) {
        return true;
    }
    return is_timerslack_path(path);
}

static bool in_guest_container_mode(void) {
    const char* p = getenv("HYPERVM_PROOT");
    const char* s = getenv("HYPERVM_STRICT_SANDBOX");
    return (p && strcmp(p, "1") == 0) || (s && strcmp(s, "1") == 0);
}

static bool is_container_writable_sysctl_fallback(const char* path) {
    if (!path || !in_guest_container_mode()) return false;
    return strncmp(path, "/proc/sys/net/", 14) == 0 ||
           strncmp(path, "/proc/sys/vm/", 13) == 0 ||
           strncmp(path, "/proc/sys/kernel/", 17) == 0;
}

static bool is_guest_storage_mount_path(const char* target) {
    if (!target) return false;
    return (strcmp(target, "/storage") == 0 || strncmp(target, "/storage/", 9) == 0 ||
            strcmp(target, "/mnt") == 0 || strncmp(target, "/mnt/", 5) == 0 ||
            strncmp(target, "/data/media", 11) == 0 || strcmp(target, "/") == 0);
}

static void fill_virtual_binder_stat(int dom, struct stat* st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->st_mode = S_IFCHR | 0666;
    st->st_nlink = 1;
    st->st_rdev = ((dev_t)(10u << 8) | (dev_t)(59u + (unsigned)dom));
    st->st_blksize = 4096;
}

/* ============================================================================
 * Part 2B: Guest SELinux & SchedPolicy Permissive Overrides
 * Stops host /sys/fs/selinux Permission denied, hwservicemanager unknown class,
 * DispSync/SurfaceFlinger SCHED_FIFO, and set_timerslack_ns EPERM errors.
 * ============================================================================ */
static char g_fake_selabel_sentinel = 1;
static void* g_fake_sid = (void*)&g_fake_selabel_sentinel;

__attribute__((visibility("default"))) int is_selinux_enabled(void) { return 0; }
__attribute__((visibility("default"))) int is_selinux_mls_enabled(void) { return 0; }
__attribute__((visibility("default"))) int security_getenforce(void) { return 0; }
__attribute__((visibility("default"))) int security_setenforce(int value) { (void)value; return 0; }
__attribute__((visibility("default"))) int security_get_checkreqprot(void) { return 0; }
__attribute__((visibility("default"))) int security_deny_unknown(void) { return 0; }
__attribute__((visibility("default")))
int selinux_check_access(const char* scon, const char* tcon, const char* tclass,
                         const char* perm, void* auditdata) {
    (void)scon; (void)tcon; (void)tclass; (void)perm; (void)auditdata;
    return 0;
}
__attribute__((visibility("default")))
int selinux_check_passwd_access(unsigned int requested) { (void)requested; return 0; }
__attribute__((visibility("default"))) int selinux_status_open(int fallback) { (void)fallback; return 0; }
__attribute__((visibility("default"))) int selinux_status_updated(void) { return 0; }
__attribute__((visibility("default"))) void selinux_status_close(void) {}
__attribute__((visibility("default"))) int selinux_status_getenforce(void) { return 0; }
__attribute__((visibility("default"))) int selinux_status_policyload(void) { return 0; }
__attribute__((visibility("default"))) int selinux_status_deny_unknown(void) { return 0; }
__attribute__((visibility("default")))
int getcon(char** con) {
    if (con) *con = strdup("u:r:su:s0");
    return con && *con ? 0 : -1;
}
__attribute__((visibility("default"))) int getcon_raw(char** con) { return getcon(con); }
__attribute__((visibility("default")))
int getpidcon(pid_t pid, char** con) { (void)pid; return getcon(con); }
__attribute__((visibility("default")))
int getpidcon_raw(pid_t pid, char** con) { (void)pid; return getcon(con); }
__attribute__((visibility("default")))
int getprevcon(char** con) { return getcon(con); }
__attribute__((visibility("default")))
int getprevcon_raw(char** con) { return getcon(con); }
__attribute__((visibility("default")))
int getpeercon(int fd, char** con) { (void)fd; return getcon(con); }
__attribute__((visibility("default")))
int getpeercon_raw(int fd, char** con) { (void)fd; return getcon(con); }
__attribute__((visibility("default"))) int setcon(const char* con) { (void)con; return 0; }
__attribute__((visibility("default"))) int setcon_raw(const char* con) { (void)con; return 0; }
__attribute__((visibility("default"))) int setexeccon(const char* con) { (void)con; return 0; }
__attribute__((visibility("default"))) int setexeccon_raw(const char* con) { (void)con; return 0; }
__attribute__((visibility("default"))) void freecon(char* con) { free(con); }
__attribute__((visibility("default")))
ssize_t getfilecon(const char* path, char** con) {
    (void)path;
    if (!con) { errno = EINVAL; return -1; }
    *con = strdup("u:object_r:system_file:s0");
    return *con ? (ssize_t)strlen(*con) : -1;
}
__attribute__((visibility("default"))) ssize_t lgetfilecon(const char* path, char** con) { return getfilecon(path, con); }
__attribute__((visibility("default"))) ssize_t fgetfilecon(int fd, char** con) { (void)fd; return getfilecon(NULL, con); }
__attribute__((visibility("default"))) ssize_t getfilecon_raw(const char* path, char** con) { return getfilecon(path, con); }
__attribute__((visibility("default"))) ssize_t lgetfilecon_raw(const char* path, char** con) { return getfilecon(path, con); }
__attribute__((visibility("default"))) ssize_t fgetfilecon_raw(int fd, char** con) { (void)fd; return getfilecon(NULL, con); }
__attribute__((visibility("default"))) int setfilecon(const char* path, const char* con) { (void)path; (void)con; return 0; }
__attribute__((visibility("default"))) int lsetfilecon(const char* path, const char* con) { (void)path; (void)con; return 0; }
__attribute__((visibility("default"))) int fsetfilecon(int fd, const char* con) { (void)fd; (void)con; return 0; }
__attribute__((visibility("default"))) int setfilecon_raw(const char* path, const char* con) { (void)path; (void)con; return 0; }
__attribute__((visibility("default"))) int lsetfilecon_raw(const char* path, const char* con) { (void)path; (void)con; return 0; }
__attribute__((visibility("default"))) int fsetfilecon_raw(int fd, const char* con) { (void)fd; (void)con; return 0; }
__attribute__((visibility("default"))) int selinux_android_setcon(const char* con) { (void)con; return 0; }
__attribute__((visibility("default")))
int selinux_android_setcontext(uid_t uid, int isSystemServer, const char* seinfo, const char* name) {
    (void)uid; (void)isSystemServer; (void)seinfo; (void)name;
    return 0;
}
__attribute__((visibility("default")))
int selinux_android_restorecon(const char* file, unsigned int flags) {
    (void)file; (void)flags;
    return 0;
}
__attribute__((visibility("default")))
int selinux_android_restorecon_pkgdir(const char* pkgdir, const char* seinfo, uid_t uid, unsigned int flags) {
    (void)pkgdir; (void)seinfo; (void)uid; (void)flags;
    return 0;
}
__attribute__((visibility("default")))
int selinux_android_setfilecon(const char* pkgdir, const char* pkgname, const char* seinfo, uid_t uid) {
    (void)pkgdir; (void)pkgname; (void)seinfo; (void)uid;
    return 0;
}
__attribute__((visibility("default"))) int selinux_android_seapp_context_reload(void) { return 0; }
__attribute__((visibility("default"))) int selinux_set_mapping(void* map) { (void)map; return 0; }
__attribute__((visibility("default"))) void selinux_set_callback(int type, void* cb) { (void)type; (void)cb; }
__attribute__((visibility("default")))
int selinux_raw_to_trans_context(const char* raw, char** trans) {
    if (!trans) return -1;
    *trans = raw ? strdup(raw) : strdup("u:r:su:s0");
    return *trans ? 0 : -1;
}
__attribute__((visibility("default")))
int selinux_trans_to_raw_context(const char* trans, char** raw) {
    return selinux_raw_to_trans_context(trans, raw);
}
__attribute__((visibility("default")))
void* selabel_open(unsigned int backend, const void* opts, unsigned int nopts) {
    (void)backend; (void)opts; (void)nopts;
    return (void*)&g_fake_selabel_sentinel;
}
__attribute__((visibility("default"))) void selabel_close(void* handle) { (void)handle; }
__attribute__((visibility("default")))
int selabel_lookup(void* handle, char** con, const char* key, int type) {
    (void)handle; (void)key; (void)type;
    if (!con) { errno = EINVAL; return -1; }
    *con = strdup("u:object_r:default_android_service:s0");
    return *con ? 0 : -1;
}
__attribute__((visibility("default")))
int selabel_lookup_raw(void* handle, char** con, const char* key, int type) {
    return selabel_lookup(handle, con, key, type);
}
__attribute__((visibility("default")))
int selabel_lookup_best_match(void* handle, char** con, const char* key, const char** aliases, int type) {
    (void)aliases;
    return selabel_lookup(handle, con, key, type);
}
__attribute__((visibility("default")))
int selabel_lookup_best_match_raw(void* handle, char** con, const char* key, const char** aliases, int type) {
    (void)aliases;
    return selabel_lookup(handle, con, key, type);
}
__attribute__((visibility("default")))
int selabel_lookup_best_match_partial(void* handle, char** con, const char* key, const char** aliases, int type) {
    (void)aliases;
    return selabel_lookup(handle, con, key, type);
}
__attribute__((visibility("default")))
int selabel_lookup_with_options(void* handle, char** con, const void* opts, int nopts, const char* key, int type) {
    (void)opts; (void)nopts;
    return selabel_lookup(handle, con, key, type);
}
__attribute__((visibility("default"))) void* selinux_android_service_context_handle(void) { return (void*)&g_fake_selabel_sentinel; }
__attribute__((visibility("default"))) void* selinux_android_hw_service_context_handle(void) { return (void*)&g_fake_selabel_sentinel; }
__attribute__((visibility("default"))) void* selinux_android_vendor_service_context_handle(void) { return (void*)&g_fake_selabel_sentinel; }
__attribute__((visibility("default"))) void* selinux_vendor_service_contexts_handle(void) { return (void*)&g_fake_selabel_sentinel; }
__attribute__((visibility("default"))) void* selinux_android_file_context_handle(void) { return (void*)&g_fake_selabel_sentinel; }
__attribute__((visibility("default"))) void* selinux_android_prop_context_handle(void) { return (void*)&g_fake_selabel_sentinel; }
__attribute__((visibility("default"))) int selinux_android_seapp_context_init(void) { return 0; }
__attribute__((visibility("default"))) int avc_open(void* opts, unsigned int nopts) { (void)opts; (void)nopts; return 0; }
__attribute__((visibility("default")))
int avc_init(const char* prefix, const void* mem_cb, const void* log_cb, const void* thread_cb, const void* lock_cb) {
    (void)prefix; (void)mem_cb; (void)log_cb; (void)thread_cb; (void)lock_cb;
    return 0;
}
__attribute__((visibility("default"))) void avc_cleanup(void) {}
__attribute__((visibility("default")))
int avc_context_to_sid(const char* ctx, void** sid) {
    (void)ctx;
    if (sid) *sid = g_fake_sid;
    return 0;
}
__attribute__((visibility("default")))
int avc_context_to_sid_raw(const char* ctx, void** sid) {
    return avc_context_to_sid(ctx, sid);
}
__attribute__((visibility("default")))
int avc_sid_to_context(void* sid, char** ctx) {
    (void)sid;
    return getcon(ctx);
}
__attribute__((visibility("default")))
int avc_has_perm(void* ssid, void* tsid, uint16_t tclass, uint32_t requested, void* aeref, void* auditdata) {
    (void)ssid; (void)tsid; (void)tclass; (void)requested; (void)aeref; (void)auditdata;
    return 0;
}
__attribute__((visibility("default")))
int avc_has_perm_noaudit(void* ssid, void* tsid, uint16_t tclass, uint32_t requested, void* aeref, void* avd) {
    (void)ssid; (void)tsid; (void)tclass; (void)requested; (void)aeref;
    if (avd) memset(avd, 0xff, 16);
    return 0;
}
__attribute__((visibility("default")))
int security_compute_av(const char* scon, const char* tcon, uint16_t tclass, uint32_t requested, void* avd) {
    (void)scon; (void)tcon; (void)tclass; (void)requested;
    if (avd) memset(avd, 0xff, 16);
    return 0;
}
__attribute__((visibility("default")))
int security_compute_av_raw(const char* scon, const char* tcon, uint16_t tclass, uint32_t requested, void* avd) {
    return security_compute_av(scon, tcon, tclass, requested, avd);
}
__attribute__((visibility("default")))
int security_compute_av_flags(const char* scon, const char* tcon, uint16_t tclass, uint32_t requested, void* avd) {
    return security_compute_av(scon, tcon, tclass, requested, avd);
}
__attribute__((visibility("default")))
int security_compute_av_flags_raw(const char* scon, const char* tcon, uint16_t tclass, uint32_t requested, void* avd) {
    return security_compute_av(scon, tcon, tclass, requested, avd);
}

__attribute__((visibility("default")))
int sched_setscheduler(pid_t pid, int policy, const struct sched_param* param) {
    ensure_syms();
    if (!real_sched_setscheduler_fn) resolve_extra_fs_syms();
    int rc = real_sched_setscheduler_fn
           ? real_sched_setscheduler_fn(pid, policy, param)
           : (int)syscall(SYS_sched_setscheduler, pid, policy, param);
    if (rc != 0 && (errno == EPERM || errno == EACCES)) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int sched_setparam(pid_t pid, const struct sched_param* param) {
    ensure_syms();
    if (!real_sched_setparam_fn) resolve_extra_fs_syms();
    int rc = real_sched_setparam_fn
           ? real_sched_setparam_fn(pid, param)
           : (int)syscall(SYS_sched_setparam, pid, param);
    if (rc != 0 && (errno == EPERM || errno == EACCES)) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param* param) {
    ensure_syms();
    if (!real_pthread_setschedparam_fn) resolve_extra_fs_syms();
    if (!real_pthread_setschedparam_fn) return 0;
    int rc = real_pthread_setschedparam_fn(thread, policy, param);
    if (rc == EPERM || rc == EACCES) return 0;
    return rc;
}

__attribute__((visibility("default")))
int setpriority(int which, id_t who, int prio) {
    ensure_syms();
    if (!real_setpriority_fn) resolve_extra_fs_syms();
    int rc = real_setpriority_fn
           ? real_setpriority_fn(which, who, prio)
           : (int)syscall(SYS_setpriority, which, who, prio);
    if (rc != 0 && (errno == EPERM || errno == EACCES)) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int prctl(int option, ...) {
    ensure_syms();
    if (!real_prctl_fn) resolve_extra_fs_syms();
    va_list ap;
    va_start(ap, option);
    unsigned long a2 = va_arg(ap, unsigned long);
    unsigned long a3 = va_arg(ap, unsigned long);
    unsigned long a4 = va_arg(ap, unsigned long);
    unsigned long a5 = va_arg(ap, unsigned long);
    va_end(ap);
    int rc = real_prctl_fn
           ? real_prctl_fn(option, a2, a3, a4, a5)
           : (int)syscall(SYS_prctl, option, a2, a3, a4, a5);
#ifdef PR_SET_TIMERSLACK
    if (rc != 0 && option == PR_SET_TIMERSLACK && (errno == EPERM || errno == EACCES)) {
        errno = 0;
        return 0;
    }
#endif
    if (in_guest_container_mode()) {
        if (option == PR_SET_KEEPCAPS) {
            if (rc == 0 || errno == EPERM || errno == EACCES) {
                g_virtual_keepcaps = (int)(a2 != 0);
                errno = 0;
                return 0;
            }
        } else if (option == PR_GET_KEEPCAPS) {
            if (rc < 0 && (errno == EPERM || errno == EACCES)) {
                errno = 0;
                return g_virtual_keepcaps;
            }
        } else if (rc != 0 && (errno == EPERM || errno == EACCES || errno == EINVAL)) {
            if (option == PR_CAPBSET_DROP || option == PR_SET_DUMPABLE ||
#ifdef PR_SET_SECUREBITS
                option == PR_SET_SECUREBITS ||
#endif
#ifdef PR_SET_NO_NEW_PRIVS
                option == PR_SET_NO_NEW_PRIVS ||
#endif
#ifdef PR_CAP_AMBIENT
                option == PR_CAP_AMBIENT ||
#endif
                option == 47 || option == 38 || option == 28 || option == 24) {
                errno = 0;
                return 0;
            }
        }
    }
    return rc;
}

__attribute__((visibility("default")))
int capset(void* hdrp, void* datap) {
    ensure_syms();
    int rc = (int)syscall(SYS_capset, hdrp, datap);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int setgroups(size_t size, const gid_t* list) {
    ensure_syms();
    if (!real_setgroups_fn) resolve_extra_fs_syms();
    int rc = real_setgroups_fn ? real_setgroups_fn(size, list) : (int)syscall(SYS_setgroups, size, list);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int setresuid(uid_t ruid, uid_t euid, uid_t suid) {
    ensure_syms();
    if (!real_setresuid_fn) resolve_extra_fs_syms();
    int rc = real_setresuid_fn ? real_setresuid_fn(ruid, euid, suid) : (int)syscall(SYS_setresuid, ruid, euid, suid);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int setresgid(gid_t rgid, gid_t egid, gid_t sgid) {
    ensure_syms();
    if (!real_setresgid_fn) resolve_extra_fs_syms();
    int rc = real_setresgid_fn ? real_setresgid_fn(rgid, egid, sgid) : (int)syscall(SYS_setresgid, rgid, egid, sgid);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int setuid(uid_t uid) {
    ensure_syms();
    if (!real_setuid_fn) resolve_extra_fs_syms();
    int rc = real_setuid_fn ? real_setuid_fn(uid) : (int)syscall(SYS_setuid, uid);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int setgid(gid_t gid) {
    ensure_syms();
    if (!real_setgid_fn) resolve_extra_fs_syms();
    int rc = real_setgid_fn ? real_setgid_fn(gid) : (int)syscall(SYS_setgid, gid);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int setreuid(uid_t ruid, uid_t euid) {
    ensure_syms();
    if (!real_setreuid_fn) resolve_extra_fs_syms();
    int rc = real_setreuid_fn ? real_setreuid_fn(ruid, euid) : (int)syscall(SYS_setreuid, ruid, euid);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int setregid(gid_t rgid, gid_t egid) {
    ensure_syms();
    if (!real_setregid_fn) resolve_extra_fs_syms();
    int rc = real_setregid_fn ? real_setregid_fn(rgid, egid) : (int)syscall(SYS_setregid, rgid, egid);
    if (rc != 0 && (errno == EPERM || errno == EACCES) && in_guest_container_mode()) {
        errno = 0;
        return 0;
    }
    return rc;
}

/* Emulate container-internal mount namespace specialization for Zygote when seccomp/kernel denies CLONE_NEWNS */
__attribute__((visibility("default")))
int unshare(int flags) {
    ensure_syms();
    if (!real_unshare_fn) resolve_extra_fs_syms();
    int rc = real_unshare_fn ? real_unshare_fn(flags) : (int)syscall(SYS_unshare, flags);
    if (rc != 0 && (errno == EPERM || errno == EACCES || errno == ENOSYS) && in_guest_container_mode()) {
        int allowed_mask = CLONE_NEWNS | CLONE_FS | CLONE_FILES | CLONE_SIGHAND |
                           CLONE_VM | CLONE_THREAD | CLONE_NEWNET | CLONE_NEWIPC |
                           CLONE_NEWUTS | CLONE_NEWUSER;
        if ((flags & ~allowed_mask) == 0) {
            errno = 0;
            return 0;
        }
    }
    return rc;
}

__attribute__((visibility("default")))
int mount(const char* source, const char* target, const char* filesystemtype,
          unsigned long mountflags, const void* data) {
    ensure_syms();
    if (!real_mount_fn) resolve_extra_fs_syms();
    int rc = real_mount_fn
           ? real_mount_fn(source, target, filesystemtype, mountflags, data)
           : (int)syscall(SYS_mount, source, target, filesystemtype, mountflags, data);
    if (rc != 0 && (errno == EPERM || errno == EACCES) &&
        in_guest_container_mode() && is_guest_storage_mount_path(target)) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int umount2(const char* target, int flags) {
    ensure_syms();
    if (!real_umount2_fn) resolve_extra_fs_syms();
    int rc = real_umount2_fn ? real_umount2_fn(target, flags) : (int)syscall(SYS_umount2, target, flags);
    if (rc != 0 && (errno == EPERM || errno == EACCES || errno == EINVAL || errno == ENOENT) &&
        in_guest_container_mode() && is_guest_storage_mount_path(target)) {
        errno = 0;
        return 0;
    }
    return rc;
}

__attribute__((visibility("default")))
int umount(const char* target) {
    ensure_syms();
    if (!real_umount_fn) resolve_extra_fs_syms();
    int rc = real_umount_fn ? real_umount_fn(target) : (int)syscall(SYS_umount2, target, 0);
    if (rc != 0 && (errno == EPERM || errno == EACCES || errno == EINVAL || errno == ENOENT) &&
        in_guest_container_mode() && is_guest_storage_mount_path(target)) {
        errno = 0;
        return 0;
    }
    return rc;
}

static void resolve_parent_dir_for_symlink(int dirfd, const char* linkpath, char* out_dir, size_t out_sz) {
    char full_parent[4096];
    full_parent[0] = '\0';

    if (linkpath && linkpath[0] == '/') {
        snprintf(full_parent, sizeof(full_parent), "%s", linkpath);
    } else {
        char base[4096];
        base[0] = '\0';
        if (dirfd != AT_FDCWD) {
            char fdlink[64];
            snprintf(fdlink, sizeof(fdlink), "/proc/self/fd/%d", dirfd);
            ssize_t n = readlink(fdlink, base, sizeof(base) - 1);
            if (n > 0) base[n] = '\0';
        }
        if (base[0] == '\0') {
            if (!getcwd(base, sizeof(base))) strcpy(base, "/");
        }
        snprintf(full_parent, sizeof(full_parent), "%s/%s", base, linkpath ? linkpath : "");
    }

    char* last_slash = strrchr(full_parent, '/');
    if (!last_slash) {
        snprintf(out_dir, out_sz, "/");
    } else if (last_slash == full_parent) {
        snprintf(out_dir, out_sz, "/");
    } else {
        *last_slash = '\0';
        snprintf(out_dir, out_sz, "%s", full_parent);
    }
}

__attribute__((visibility("default")))
int symlink(const char* target, const char* linkpath) {
    ensure_syms();
    if (!real_symlink_fn) resolve_extra_fs_syms();
    char parent_dir[4096];
    resolve_parent_dir_for_symlink(AT_FDCWD, linkpath, parent_dir, sizeof(parent_dir));
    if (!hypervm_is_safe_guest_symlink(target, parent_dir) ||
        (linkpath && (strstr(linkpath, "/HyperVM") != NULL || strstr(linkpath, "com.hypervm") != NULL))) {
        errno = EPERM;
        return -1;
    }
    return real_symlink_fn
         ? real_symlink_fn(target, linkpath)
         : (int)syscall(SYS_symlinkat, target, AT_FDCWD, linkpath);
}

__attribute__((visibility("default")))
int symlinkat(const char* target, int newdirfd, const char* linkpath) {
    ensure_syms();
    if (!real_symlinkat_fn) resolve_extra_fs_syms();
    char parent_dir[4096];
    resolve_parent_dir_for_symlink(newdirfd, linkpath, parent_dir, sizeof(parent_dir));
    if (!hypervm_is_safe_guest_symlink(target, parent_dir) ||
        (linkpath && (strstr(linkpath, "/HyperVM") != NULL || strstr(linkpath, "com.hypervm") != NULL))) {
        errno = EPERM;
        return -1;
    }
    return real_symlinkat_fn
         ? real_symlinkat_fn(target, newdirfd, linkpath)
         : (int)syscall(SYS_symlinkat, target, newdirfd, linkpath);
}

__attribute__((visibility("default")))
int access(const char* pathname, int mode) {
    ensure_syms();
    if (!real_access_fn) resolve_extra_fs_syms();
    if (domain_from_path(pathname) >= 0) return 0;
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    return real_access_fn ? real_access_fn(pathname, mode) : (int)syscall(SYS_faccessat, AT_FDCWD, pathname, mode, 0);
}

__attribute__((visibility("default")))
int faccessat(int dirfd, const char* pathname, int mode, int flags) {
    ensure_syms();
    if (!real_faccessat_fn) resolve_extra_fs_syms();
    if ((dirfd == AT_FDCWD || (pathname && pathname[0] == '/'))) {
        if (domain_from_path(pathname) >= 0) return 0;
        if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    }
    return real_faccessat_fn ? real_faccessat_fn(dirfd, pathname, mode, flags) : (int)syscall(SYS_faccessat, dirfd, pathname, mode, flags);
}

static void fill_virtual_binder_stat64(int dom, struct stat64* st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->st_mode = S_IFCHR | 0666;
    st->st_nlink = 1;
    st->st_rdev = ((dev_t)(10u << 8) | (dev_t)(59u + (unsigned)dom));
    st->st_blksize = 4096;
}

static const char* path_from_domain(uint32_t dom) {
    if (dom == HYPERVM_DOMAIN_HWBINDER) return "/dev/hwbinder";
    if (dom == HYPERVM_DOMAIN_VNDBINDER) return "/dev/vndbinder";
    return "/dev/binder";
}

static bool parse_proc_fd_path(const char* pathname, int* out_fd) {
    if (!pathname || strncmp(pathname, "/proc/", 6) != 0) return false;
    const char* p = pathname + 6;
    if (strncmp(p, "self/fd/", 8) == 0) {
        p += 8;
    } else {
        char pidbuf[32];
        snprintf(pidbuf, sizeof(pidbuf), "%d/fd/", (int)getpid());
        size_t plen = strlen(pidbuf);
        if (strncmp(p, pidbuf, plen) != 0) return false;
        p += plen;
    }
    if (*p < '0' || *p > '9') return false;
    char* endptr = NULL;
    long v = strtol(p, &endptr, 10);
    if (!endptr || *endptr != '\0' || v < 0 || v >= MAX_TRACKED_FDS) return false;
    *out_fd = (int)v;
    return true;
}

__attribute__((visibility("default")))
int stat(const char* pathname, struct stat* statbuf) {
    ensure_syms();
    if (!real_stat_fn) resolve_extra_fs_syms();
    int dom = domain_from_path(pathname);
    if (dom >= 0) { fill_virtual_binder_stat(dom, statbuf); return 0; }
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    return real_stat_fn ? real_stat_fn(pathname, statbuf) : (int)syscall(SYS_newfstatat, AT_FDCWD, pathname, statbuf, 0);
}

__attribute__((visibility("default")))
int lstat(const char* pathname, struct stat* statbuf) {
    ensure_syms();
    if (!real_lstat_fn) resolve_extra_fs_syms();
    int dom = domain_from_path(pathname);
    if (dom >= 0) { fill_virtual_binder_stat(dom, statbuf); return 0; }
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    return real_lstat_fn ? real_lstat_fn(pathname, statbuf) : (int)syscall(SYS_newfstatat, AT_FDCWD, pathname, statbuf, AT_SYMLINK_NOFOLLOW);
}

__attribute__((visibility("default")))
int fstat(int fd, struct stat* statbuf) {
    ensure_syms();
    struct BinderFdState* st = get_binder_state(fd);
    if (st) {
        fill_virtual_binder_stat((int)st->domain, statbuf);
        return 0;
    }
    if (real_fstat) return real_fstat(fd, statbuf);
    return (int)syscall(SYS_fstat, fd, statbuf);
}

__attribute__((visibility("default")))
int fstatat(int dirfd, const char* pathname, struct stat* statbuf, int flags) {
    ensure_syms();
    if (!real_fstatat_fn) resolve_extra_fs_syms();
#ifdef AT_EMPTY_PATH
    if ((flags & AT_EMPTY_PATH) && (!pathname || pathname[0] == '\0')) {
        struct BinderFdState* st = get_binder_state(dirfd);
        if (st) {
            fill_virtual_binder_stat((int)st->domain, statbuf);
            return 0;
        }
    }
#endif
    if (dirfd == AT_FDCWD || (pathname && pathname[0] == '/')) {
        int dom = domain_from_path(pathname);
        if (dom >= 0) { fill_virtual_binder_stat(dom, statbuf); return 0; }
        if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    }
    return real_fstatat_fn ? real_fstatat_fn(dirfd, pathname, statbuf, flags) : (int)syscall(SYS_newfstatat, dirfd, pathname, statbuf, flags);
}

#ifndef stat64
__attribute__((visibility("default")))
int stat64(const char* pathname, struct stat64* statbuf) {
    ensure_syms();
    if (!real_stat64_fn) resolve_extra_fs_syms();
    int dom = domain_from_path(pathname);
    if (dom >= 0) { fill_virtual_binder_stat64(dom, statbuf); return 0; }
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    return real_stat64_fn ? real_stat64_fn(pathname, statbuf) : (int)syscall(SYS_newfstatat, AT_FDCWD, pathname, statbuf, 0);
}
#endif

#ifndef lstat64
__attribute__((visibility("default")))
int lstat64(const char* pathname, struct stat64* statbuf) {
    ensure_syms();
    if (!real_lstat64_fn) resolve_extra_fs_syms();
    int dom = domain_from_path(pathname);
    if (dom >= 0) { fill_virtual_binder_stat64(dom, statbuf); return 0; }
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    return real_lstat64_fn ? real_lstat64_fn(pathname, statbuf) : (int)syscall(SYS_newfstatat, AT_FDCWD, pathname, statbuf, AT_SYMLINK_NOFOLLOW);
}
#endif

#ifndef fstat64
__attribute__((visibility("default")))
int fstat64(int fd, struct stat64* statbuf) {
    ensure_syms();
    struct BinderFdState* st = get_binder_state(fd);
    if (st) {
        fill_virtual_binder_stat64((int)st->domain, statbuf);
        return 0;
    }
    if (real_fstat64) return real_fstat64(fd, statbuf);
    return (int)syscall(SYS_fstat, fd, statbuf);
}
#endif

#ifndef fstatat64
__attribute__((visibility("default")))
int fstatat64(int dirfd, const char* pathname, struct stat64* statbuf, int flags) {
    ensure_syms();
    if (!real_fstatat64_fn) resolve_extra_fs_syms();
#ifdef AT_EMPTY_PATH
    if ((flags & AT_EMPTY_PATH) && (!pathname || pathname[0] == '\0')) {
        struct BinderFdState* st = get_binder_state(dirfd);
        if (st) {
            fill_virtual_binder_stat64((int)st->domain, statbuf);
            return 0;
        }
    }
#endif
    if (dirfd == AT_FDCWD || (pathname && pathname[0] == '/')) {
        int dom = domain_from_path(pathname);
        if (dom >= 0) { fill_virtual_binder_stat64(dom, statbuf); return 0; }
        if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    }
    return real_fstatat64_fn ? real_fstatat64_fn(dirfd, pathname, statbuf, flags) : (int)syscall(SYS_newfstatat, dirfd, pathname, statbuf, flags);
}
#endif

__attribute__((visibility("default")))
ssize_t readlink(const char* pathname, char* buf, size_t bufsiz) {
    ensure_syms();
    int target_fd = -1;
    if (parse_proc_fd_path(pathname, &target_fd)) {
        struct BinderFdState* st = get_binder_state(target_fd);
        if (st && buf && bufsiz > 0) {
            const char* bpath = path_from_domain(st->domain);
            size_t len = strlen(bpath);
            size_t copy_len = (len < bufsiz) ? len : bufsiz;
            memcpy(buf, bpath, copy_len);
            return (ssize_t)copy_len;
        }
    }
    if (real_readlink) return real_readlink(pathname, buf, bufsiz);
    return (ssize_t)syscall(SYS_readlinkat, AT_FDCWD, pathname, buf, bufsiz);
}

__attribute__((visibility("default")))
ssize_t readlinkat(int dirfd, const char* pathname, char* buf, size_t bufsiz) {
    ensure_syms();
    if (dirfd == AT_FDCWD || (pathname && pathname[0] == '/')) {
        int target_fd = -1;
        if (parse_proc_fd_path(pathname, &target_fd)) {
            struct BinderFdState* st = get_binder_state(target_fd);
            if (st && buf && bufsiz > 0) {
                const char* bpath = path_from_domain(st->domain);
                size_t len = strlen(bpath);
                size_t copy_len = (len < bufsiz) ? len : bufsiz;
                memcpy(buf, bpath, copy_len);
                return (ssize_t)copy_len;
            }
        }
    }
    if (real_readlinkat) return real_readlinkat(dirfd, pathname, buf, bufsiz);
    return (ssize_t)syscall(SYS_readlinkat, dirfd, pathname, buf, bufsiz);
}

__attribute__((visibility("default")))
int dup(int oldfd) {
    ensure_syms();
    int newfd = real_dup ? real_dup(oldfd) : (int)syscall(SYS_dup, oldfd);
    if (newfd >= 0) clone_binder_fd_mapping(oldfd, newfd);
    return newfd;
}

__attribute__((visibility("default")))
int dup2(int oldfd, int newfd) {
    ensure_syms();
    int rc;
    if (real_dup2) {
        rc = real_dup2(oldfd, newfd);
    } else if (oldfd == newfd) {
        int fl = real_fcntl ? real_fcntl(oldfd, F_GETFD, 0) : (int)syscall(SYS_fcntl, oldfd, F_GETFD, 0);
        rc = (fl >= 0) ? newfd : -1;
    } else {
        rc = (int)syscall(SYS_dup3, oldfd, newfd, 0);
    }
    if (rc >= 0 && oldfd != newfd) clone_binder_fd_mapping(oldfd, rc);
    return rc;
}

__attribute__((visibility("default")))
int dup3(int oldfd, int newfd, int flags) {
    ensure_syms();
    int rc = real_dup3 ? real_dup3(oldfd, newfd, flags) : (int)syscall(SYS_dup3, oldfd, newfd, flags);
    if (rc >= 0 && oldfd != newfd) clone_binder_fd_mapping(oldfd, rc);
    return rc;
}

__attribute__((visibility("default")))
int fcntl(int fd, int cmd, ...) {
    ensure_syms();
    va_list ap;
    va_start(ap, cmd);
    unsigned long arg = va_arg(ap, unsigned long);
    va_end(ap);

    int rc = real_fcntl ? real_fcntl(fd, cmd, arg) : (int)syscall(SYS_fcntl, fd, cmd, arg);
    if (rc >= 0 && (cmd == F_DUPFD
#ifdef F_DUPFD_CLOEXEC
        || cmd == F_DUPFD_CLOEXEC
#endif
    )) {
        clone_binder_fd_mapping(fd, rc);
    }
    return rc;
}

static bool prepare_stub_exec(
    const char* pathname,
    char* const argv[],
    const char** out_prog,
    char*** out_heap_argv
) {
    *out_prog = pathname;
    *out_heap_argv = NULL;
    if (!pathname || !in_guest_container_mode()) return false;

    const char* slash = strrchr(pathname, '/');
    const char* base = slash ? (slash + 1) : pathname;
    bool is_net_stub = (strcmp(base, "iptables") == 0 ||
                        strcmp(base, "ip6tables") == 0 ||
                        strcmp(base, "iptables-restore") == 0 ||
                        strcmp(base, "ip6tables-restore") == 0 ||
                        strcmp(base, "tc") == 0);
    bool is_noop_stub = (strcmp(base, "patchoat") == 0);
    if (!is_net_stub && !is_noop_stub) return false;
    if (access("/system/bin/hypervm_binderd", X_OK) != 0) return false;

    if (is_noop_stub) {
        char** vec = (char**)calloc(3, sizeof(char*));
        if (!vec) return false;
        vec[0] = (char*)"hypervm_binderd";
        vec[1] = (char*)"--noop-ok";
        vec[2] = NULL;
        *out_prog = "/system/bin/hypervm_binderd";
        *out_heap_argv = vec;
        return true;
    }

    size_t orig_argc = 0;
    if (argv) {
        while (argv[orig_argc] != NULL) orig_argc++;
    }
    size_t tail = (orig_argc > 1) ? (orig_argc - 1) : 0;
    char** vec = (char**)calloc(4 + tail, sizeof(char*));
    if (!vec) return false;
    vec[0] = (char*)"hypervm_binderd";
    vec[1] = (char*)"--net-stub";
    vec[2] = (char*)base;
    for (size_t i = 0; i < tail; ++i) {
        vec[3 + i] = argv[1 + i];
    }
    vec[3 + tail] = NULL;
    *out_prog = "/system/bin/hypervm_binderd";
    *out_heap_argv = vec;
    return true;
}

__attribute__((visibility("default")))
int execve(const char* pathname, char* const argv[], char* const envp[]) {
    ensure_syms();
    const char* prog = pathname;
    char** heap_argv = NULL;
    char* const* use_argv = argv;
    if (prepare_stub_exec(pathname, argv, &prog, &heap_argv) && heap_argv) {
        use_argv = heap_argv;
    }
    int rc = real_execve ? real_execve(prog, use_argv, envp)
                         : (int)syscall(SYS_execve, prog, use_argv, envp);
    int saved = errno;
    free(heap_argv);
    errno = saved;
    return rc;
}

__attribute__((visibility("default")))
int execv(const char* pathname, char* const argv[]) {
    ensure_syms();
    const char* prog = pathname;
    char** heap_argv = NULL;
    char* const* use_argv = argv;
    if (prepare_stub_exec(pathname, argv, &prog, &heap_argv) && heap_argv) {
        use_argv = heap_argv;
    }
    int rc = real_execv ? real_execv(prog, use_argv) : execve(prog, use_argv, environ);
    int saved = errno;
    free(heap_argv);
    errno = saved;
    return rc;
}

__attribute__((visibility("default")))
int execvp(const char* file, char* const argv[]) {
    ensure_syms();
    const char* prog = file;
    char** heap_argv = NULL;
    char* const* use_argv = argv;
    if (prepare_stub_exec(file, argv, &prog, &heap_argv) && heap_argv) {
        use_argv = heap_argv;
    }
    int rc = real_execvp ? real_execvp(prog, use_argv) : execv(prog, use_argv);
    int saved = errno;
    free(heap_argv);
    errno = saved;
    return rc;
}

__attribute__((visibility("default")))
int execvpe(const char* file, char* const argv[], char* const envp[]) {
    ensure_syms();
    const char* prog = file;
    char** heap_argv = NULL;
    char* const* use_argv = argv;
    if (prepare_stub_exec(file, argv, &prog, &heap_argv) && heap_argv) {
        use_argv = heap_argv;
    }
    int rc = real_execvpe ? real_execvpe(prog, use_argv, envp) : execve(prog, use_argv, envp);
    int saved = errno;
    free(heap_argv);
    errno = saved;
    return rc;
}

static int send_msg(
    int sock,
    const struct HyperBinderMsgHdr* hdr,
    const void* payload,
    size_t payload_len,
    const int* fds,
    uint32_t num_fds
) {
    struct iovec iov[2];
    int iovcnt = 1;
    iov[0].iov_base = (void*)hdr;
    iov[0].iov_len = sizeof(*hdr);
    if (payload && payload_len > 0) {
        iov[1].iov_base = (void*)payload;
        iov[1].iov_len = payload_len;
        iovcnt = 2;
    }

    uint8_t cbuf[CMSG_SPACE(sizeof(int) * HYPERVM_MAX_PASS_FDS)];
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = iov;
    msg.msg_iovlen = (size_t)iovcnt;
    if (fds && num_fds > 0) {
        uint32_t send_fds = num_fds > HYPERVM_MAX_PASS_FDS ? HYPERVM_MAX_PASS_FDS : num_fds;
        memset(cbuf, 0, sizeof(cbuf));
        msg.msg_control = cbuf;
        msg.msg_controllen = CMSG_SPACE(sizeof(int) * send_fds);
        struct cmsghdr* cm = CMSG_FIRSTHDR(&msg);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int) * send_fds);
        memcpy(CMSG_DATA(cm), fds, sizeof(int) * send_fds);
    }

    ssize_t total = (ssize_t)(sizeof(*hdr) + payload_len);
    ssize_t n = sendmsg(sock, &msg, MSG_NOSIGNAL);
    if (n < 0) return -1;
    if (n == total) return 0;

    size_t sent = (size_t)n;
    size_t hsz = sizeof(*hdr);
    while (sent < (size_t)total) {
        const uint8_t* ptr = (sent < hsz) ? ((const uint8_t*)hdr + sent) : ((const uint8_t*)payload + (sent - hsz));
        size_t rem = (sent < hsz) ? (hsz - sent) : (payload_len - (sent - hsz));
        ssize_t w = send(sock, ptr, rem, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            return -1;
        }
        sent += (size_t)w;
    }
    return 0;
}

static int recv_msg_all(int sock, void* buf, size_t len, int* out_fds, uint32_t* out_num_fds) {
    uint8_t* p = (uint8_t*)buf;
    size_t got = 0;
    if (out_num_fds) *out_num_fds = 0;

    while (got < len) {
        struct iovec iov = { .iov_base = p + got, .iov_len = len - got };
        uint8_t cbuf[CMSG_SPACE(sizeof(int) * HYPERVM_MAX_PASS_FDS)];
        struct msghdr msg;
        memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        if (out_fds && out_num_fds) {
            msg.msg_control = cbuf;
            msg.msg_controllen = sizeof(cbuf);
        }
        ssize_t n = recvmsg(sock, &msg, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return (got == 0) ? 0 : -1;
        if (msg.msg_controllen > 0 && out_fds && out_num_fds) {
            struct cmsghdr* cm;
            for (cm = CMSG_FIRSTHDR(&msg); cm != NULL; cm = CMSG_NXTHDR(&msg, cm)) {
                if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) {
                    size_t count = (cm->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                    const int* incoming = (const int*)CMSG_DATA(cm);
                    for (size_t i = 0; i < count; ++i) {
                        if (*out_num_fds < HYPERVM_MAX_PASS_FDS) {
                            out_fds[(*out_num_fds)++] = incoming[i];
                        } else if (incoming[i] >= 0) {
                            real_close(incoming[i]);
                        }
                    }
                }
            }
        }
        got += (size_t)n;
    }
    return 1;
}

static int connect_broker(uint32_t domain, uint32_t role, bool cloexec) {
    int type = SOCK_STREAM | (cloexec ? SOCK_CLOEXEC : 0);
    int s = socket(AF_UNIX, type, 0);
    if (s < 0) return -1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", HyperBinderSocketPath(domain));

    if (connect(s, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        real_close(s);
        return -1;
    }

    struct HyperBinderMsgHdr hello;
    memset(&hello, 0, sizeof(hello));
    hello.magic = HYPERVM_BINDER_MAGIC;
    hello.type = HBND_MSG_HELLO;
    hello.domain = domain;
    hello.role = role;
    hello.client_pid = (uint32_t)getpid();
    hello.thread_tid = current_tid();
    if (send_msg(s, &hello, NULL, 0, NULL, 0) != 0) {
        real_close(s);
        return -1;
    }
    return s;
}

static int get_thread_sock(uint32_t domain) {
    uint32_t pid = (uint32_t)getpid();
    if (tls_sock_pid != pid) {
        for (int i = 0; i < HYPERVM_DOMAIN_COUNT; ++i) {
            tls_thread_socks[i] = -1;
            tls_reply_wait_depth[i] = 0;
            tls_is_pooled_looper[i] = false;
        }
        tls_sock_pid = pid;
        tls_incoming_depth = 0;
    }
    if (tls_thread_socks[domain] < 0) {
        tls_thread_socks[domain] = connect_broker(domain, HBND_ROLE_THREAD_SOCK, true);
    }
    return tls_thread_socks[domain];
}

static int open_binder_domain(int domain, int flags) {
    int fd = connect_broker((uint32_t)domain, HBND_ROLE_MAIN_FD, (flags & O_CLOEXEC) != 0);
    if (fd < 0) return -1;
    if (fd >= MAX_TRACKED_FDS) {
        real_close(fd);
        errno = EMFILE;
        return -1;
    }
    struct BinderFdState* st = (struct BinderFdState*)calloc(1, sizeof(struct BinderFdState));
    if (!st) {
        real_close(fd);
        errno = ENOMEM;
        return -1;
    }
    pthread_mutex_init(&st->lock, NULL);
    pthread_mutex_init(&st->read_lock, NULL);
    st->active = true;
    st->refcount = 1;
    st->domain = (uint32_t)domain;
    st->owner_pid = (uint32_t)getpid();

    uint8_t* stale_arena = NULL;
    size_t stale_len = 0;
    struct BinderFdState* stale_st = NULL;
    pthread_mutex_lock(&g_fds_table_lock);
    stale_st = release_binder_fd_locked(fd, &stale_arena, &stale_len);
    g_binder_fds[fd] = st;
    pthread_mutex_unlock(&g_fds_table_lock);
    if (stale_st || stale_arena) {
        destroy_binder_state(stale_st, stale_arena, stale_len);
    }
    return fd;
}

__attribute__((visibility("default")))
int open(const char* pathname, int flags, ...) {
    ensure_syms();
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, unsigned int);
        va_end(ap);
    }
    int dom = domain_from_path(pathname);
    if (dom >= 0) return open_binder_domain(dom, flags);
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    if (is_timerslack_path(pathname) && ((flags & O_ACCMODE) != O_RDONLY)) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    int rc = (flags & O_CREAT) ? real_open(pathname, flags, mode) : real_open(pathname, flags);
    if (rc < 0 && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        ((flags & O_ACCMODE) != O_RDONLY) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    return rc;
}

__attribute__((visibility("default")))
int open64(const char* pathname, int flags, ...) {
    ensure_syms();
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, unsigned int);
        va_end(ap);
    }
    int dom = domain_from_path(pathname);
    if (dom >= 0) return open_binder_domain(dom, flags);
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    if (is_timerslack_path(pathname) && ((flags & O_ACCMODE) != O_RDONLY)) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    fn_open_t fn = real_open64 ? real_open64 : real_open;
    int rc = (flags & O_CREAT) ? fn(pathname, flags, mode) : fn(pathname, flags);
    if (rc < 0 && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        ((flags & O_ACCMODE) != O_RDONLY) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    return rc;
}

__attribute__((visibility("default")))
int openat(int dirfd, const char* pathname, int flags, ...) {
    ensure_syms();
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, unsigned int);
        va_end(ap);
    }
    if (dirfd == AT_FDCWD || (pathname && pathname[0] == '/')) {
        int dom = domain_from_path(pathname);
        if (dom >= 0) return open_binder_domain(dom, flags);
        if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
        if (is_timerslack_path(pathname) && ((flags & O_ACCMODE) != O_RDONLY)) {
            return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
        }
    }
    int rc = (flags & O_CREAT) ? real_openat(dirfd, pathname, flags, mode) : real_openat(dirfd, pathname, flags);
    if (rc < 0 && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        ((flags & O_ACCMODE) != O_RDONLY) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    return rc;
}

__attribute__((visibility("default")))
int openat64(int dirfd, const char* pathname, int flags, ...) {
    ensure_syms();
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, unsigned int);
        va_end(ap);
    }
    if (dirfd == AT_FDCWD || (pathname && pathname[0] == '/')) {
        int dom = domain_from_path(pathname);
        if (dom >= 0) return open_binder_domain(dom, flags);
        if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
        if (is_timerslack_path(pathname) && ((flags & O_ACCMODE) != O_RDONLY)) {
            return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
        }
    }
    fn_openat_t fn = real_openat64 ? real_openat64 : real_openat;
    int rc = (flags & O_CREAT) ? fn(dirfd, pathname, flags, mode) : fn(dirfd, pathname, flags);
    if (rc < 0 && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        ((flags & O_ACCMODE) != O_RDONLY) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    return rc;
}

__attribute__((visibility("default")))
int __open_2(const char* pathname, int flags) {
    ensure_syms();
    int dom = domain_from_path(pathname);
    if (dom >= 0) return open_binder_domain(dom, flags);
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
    if (is_timerslack_path(pathname) && ((flags & O_ACCMODE) != O_RDONLY)) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    int rc = real_open_2 ? real_open_2(pathname, flags) : real_open(pathname, flags);
    if (rc < 0 && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        ((flags & O_ACCMODE) != O_RDONLY) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    return rc;
}

__attribute__((visibility("default")))
int __openat_2(int dirfd, const char* pathname, int flags) {
    ensure_syms();
    if (dirfd == AT_FDCWD || (pathname && pathname[0] == '/')) {
        int dom = domain_from_path(pathname);
        if (dom >= 0) return open_binder_domain(dom, flags);
        if (is_selinuxfs_path(pathname)) { errno = ENOENT; return -1; }
        if (is_timerslack_path(pathname) && ((flags & O_ACCMODE) != O_RDONLY)) {
            return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
        }
    }
    int rc = real_openat_2 ? real_openat_2(dirfd, pathname, flags) : real_openat(dirfd, pathname, flags);
    if (rc < 0 && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        ((flags & O_ACCMODE) != O_RDONLY) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return real_open("/dev/null", O_WRONLY | (flags & O_CLOEXEC));
    }
    return rc;
}

__attribute__((visibility("default")))
FILE* fopen(const char* pathname, const char* mode) {
    ensure_syms();
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return NULL; }
    if (is_timerslack_path(pathname) && mode && (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+'))) {
        return real_fopen ? real_fopen("/dev/null", mode) : NULL;
    }
    FILE* fp = real_fopen ? real_fopen(pathname, mode) : NULL;
    if (!fp && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        mode && (strchr(mode, 'w') || strchr(mode, 'a')) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return real_fopen ? real_fopen("/dev/null", mode) : NULL;
    }
    return fp;
}

__attribute__((visibility("default")))
FILE* fopen64(const char* pathname, const char* mode) {
    ensure_syms();
    if (is_selinuxfs_path(pathname)) { errno = ENOENT; return NULL; }
    fn_fopen_t fn = real_fopen64 ? real_fopen64 : real_fopen;
    if (is_timerslack_path(pathname) && mode && (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+'))) {
        return fn ? fn("/dev/null", mode) : NULL;
    }
    FILE* fp = fn ? fn(pathname, mode) : NULL;
    if (!fp && (errno == EPERM || errno == EACCES || errno == ENOENT || errno == EROFS) &&
        mode && (strchr(mode, 'w') || strchr(mode, 'a')) &&
        (is_sched_control_path(pathname) || is_container_writable_sysctl_fallback(pathname))) {
        return fn ? fn("/dev/null", mode) : NULL;
    }
    return fp;
}

__attribute__((visibility("default")))
int close(int fd) {
    ensure_syms();
    if (fd >= 0 && fd < MAX_TRACKED_FDS && g_binder_fds[fd] != NULL) {
        uint8_t* arena_to_unmap = NULL;
        size_t arena_len_to_unmap = 0;
        struct BinderFdState* destroy_st = NULL;

        pthread_mutex_lock(&g_fds_table_lock);
        destroy_st = release_binder_fd_locked(fd, &arena_to_unmap, &arena_len_to_unmap);
        pthread_mutex_unlock(&g_fds_table_lock);

        if (destroy_st || arena_to_unmap) {
            destroy_binder_state(destroy_st, arena_to_unmap, arena_len_to_unmap);
        }
    }
    return real_close(fd);
}

static void* binder_mmap_impl(void* addr, size_t len, int prot, int flags, int fd, off64_t offset) {
    struct BinderFdState* st = get_binder_state(fd);
    if (st) {
        size_t alloc_len = (len < 2u * 1024u * 1024u) ? (2u * 1024u * 1024u) : len;
        void* mem = real_mmap(NULL, alloc_len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem != MAP_FAILED) {
            pthread_mutex_lock(&st->lock);
            st->arena_base = (uint8_t*)mem;
            st->arena_size = alloc_len;
            st->arena_cursor = 0;
            memset(st->blocks, 0, sizeof(st->blocks));
            pthread_mutex_unlock(&st->lock);
        }
        return mem;
    }
    if (real_mmap64) return real_mmap64(addr, len, prot, flags, fd, offset);
    return real_mmap(addr, len, prot, flags, fd, (off_t)offset);
}

__attribute__((visibility("default")))
void* mmap(void* addr, size_t len, int prot, int flags, int fd, off_t offset) {
    ensure_syms();
    return binder_mmap_impl(addr, len, prot, flags, fd, (off64_t)offset);
}

__attribute__((visibility("default")))
void* mmap64(void* addr, size_t len, int prot, int flags, int fd, off64_t offset) {
    ensure_syms();
    return binder_mmap_impl(addr, len, prot, flags, fd, offset);
}

static bool arena_range_conflicts(const struct BinderFdState* st, uintptr_t start, size_t len) {
    uintptr_t end = start + len;
    for (int i = 0; i < ARENA_SLOTS; ++i) {
        if (!st->blocks[i].used) continue;
        uintptr_t bs = st->blocks[i].ptr;
        uintptr_t be = bs + st->blocks[i].len;
        if (start < be && end > bs) return true;
    }
    return false;
}

static uint8_t* arena_alloc(struct BinderFdState* st, size_t sz) {
    if (!st || sz == 0) return NULL;
    size_t aligned = (sz + 15u) & ~((size_t)15u);
    pthread_mutex_lock(&st->lock);
    if (!st->arena_base) {
        size_t alloc_len = 2u * 1024u * 1024u;
        void* mem = real_mmap(NULL, alloc_len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem == MAP_FAILED) {
            pthread_mutex_unlock(&st->lock);
            return NULL;
        }
        st->arena_base = (uint8_t*)mem;
        st->arena_size = alloc_len;
        st->arena_cursor = 0;
        memset(st->blocks, 0, sizeof(st->blocks));
    }

    int free_slot = -1;
    for (int i = 0; i < ARENA_SLOTS; ++i) {
        if (!st->blocks[i].used) {
            free_slot = i;
            break;
        }
    }
    if (free_slot < 0 || aligned > st->arena_size) {
        pthread_mutex_unlock(&st->lock);
        return NULL;
    }

    uintptr_t base = (uintptr_t)st->arena_base;
    size_t candidate = st->arena_cursor;
    if (candidate + aligned > st->arena_size) candidate = 0;

    uint8_t* out = NULL;
    for (int pass = 0; pass < 2 && !out; ++pass) {
        size_t limit = (pass == 0) ? st->arena_size : st->arena_cursor;
        size_t off = candidate;
        while (off + aligned <= st->arena_size && off < limit) {
            uintptr_t s = base + off;
            uintptr_t e = s + aligned;
            bool hit = false;
            uintptr_t next_off = off;
            for (int i = 0; i < ARENA_SLOTS; ++i) {
                if (!st->blocks[i].used) continue;
                uintptr_t bs = st->blocks[i].ptr;
                uintptr_t be = bs + st->blocks[i].len;
                if (s < be && e > bs) {
                    hit = true;
                    size_t blk_end_off = (size_t)(be - base);
                    blk_end_off = (blk_end_off + 15u) & ~((size_t)15u);
                    if (blk_end_off > next_off) next_off = blk_end_off;
                }
            }
            if (!hit) {
                if (!arena_range_conflicts(st, s, aligned)) {
                    st->blocks[free_slot].used = true;
                    st->blocks[free_slot].ptr = s;
                    st->blocks[free_slot].len = aligned;
                    st->arena_cursor = off + aligned;
                    out = (uint8_t*)s;
                    break;
                }
            }
            off = (next_off > off) ? next_off : (off + 16u);
        }
        candidate = 0;
    }

    pthread_mutex_unlock(&st->lock);
    return out;
}

static void arena_free(struct BinderFdState* st, uintptr_t ptr) {
    if (!st || ptr == 0) return;
    pthread_mutex_lock(&st->lock);
    for (int i = 0; i < ARENA_SLOTS; ++i) {
        if (st->blocks[i].used && st->blocks[i].ptr == ptr) {
            st->blocks[i].used = false;
            st->blocks[i].ptr = 0;
            st->blocks[i].len = 0;
            break;
        }
    }
    pthread_mutex_unlock(&st->lock);
}

static int pack_and_send_tx(
    int send_sock,
    uint32_t domain,
    uint32_t msg_type,
    uint64_t tx_id,
    const struct binder_transaction_data* tx,
    binder_size_t sg_buffers_size
) {
    (void)sg_buffers_size;
    const uint8_t* data_ptr = (const uint8_t*)(uintptr_t)tx->data.ptr.buffer;
    const binder_size_t* offsets_ptr = (const binder_size_t*)(uintptr_t)tx->data.ptr.offsets;

    uint32_t data_len = (uint32_t)tx->data_size;
    uint32_t offsets_len = (uint32_t)tx->offsets_size;
    size_t obj_count = offsets_len / sizeof(binder_size_t);

    /* Calculate extra scatter-gather size (BINDER_TYPE_PTR) */
    size_t sg_total = 0;
    if (offsets_ptr && data_ptr) {
        for (size_t i = 0; i < obj_count; ++i) {
            binder_size_t off = offsets_ptr[i];
            if (off + sizeof(struct binder_object_header) > data_len) continue;
            const struct binder_object_header* oh = (const struct binder_object_header*)(data_ptr + off);
            if (oh->type == BINDER_TYPE_PTR && off + sizeof(struct binder_buffer_object) <= data_len) {
                const struct binder_buffer_object* bbo = (const struct binder_buffer_object*)(data_ptr + off);
                sg_total += ((size_t)bbo->length + 7u) & ~((size_t)7u);
            }
        }
    }

    size_t total_payload = (size_t)data_len + (size_t)offsets_len + sg_total;
    uint8_t* buf = total_payload > 0 ? (uint8_t*)malloc(total_payload) : NULL;
    if (total_payload > 0 && !buf) return -1;

    if (data_len > 0 && data_ptr) memcpy(buf, data_ptr, data_len);
    if (offsets_len > 0 && offsets_ptr) memcpy(buf + data_len, offsets_ptr, offsets_len);

    int fds[HYPERVM_MAX_PASS_FDS];
    uint32_t num_fds = 0;
    size_t sg_off = 0;

    if (obj_count > 0 && buf) {
        binder_size_t* out_offsets = (binder_size_t*)(buf + data_len);
        uint8_t* sg_base = buf + data_len + offsets_len;

        for (size_t i = 0; i < obj_count; ++i) {
            binder_size_t off = out_offsets[i];
            if (off + sizeof(struct binder_object_header) > data_len) continue;
            struct binder_object_header* oh = (struct binder_object_header*)(buf + off);

            if (oh->type == BINDER_TYPE_FD && off + sizeof(struct binder_fd_object) <= data_len) {
                struct binder_fd_object* fdo = (struct binder_fd_object*)(buf + off);
                if (num_fds < HYPERVM_MAX_PASS_FDS) {
                    fds[num_fds] = (int)fdo->fd;
                    fdo->pad_binder = (binder_uintptr_t)num_fds;
                    num_fds++;
                }
            } else if (oh->type == BINDER_TYPE_PTR && off + sizeof(struct binder_buffer_object) <= data_len) {
                struct binder_buffer_object* bbo = (struct binder_buffer_object*)(buf + off);
                const void* src_buf = (const void*)(uintptr_t)bbo->buffer;
                size_t blen = (size_t)bbo->length;
                if (src_buf && blen > 0 && sg_off + blen <= sg_total) {
                    memcpy(sg_base + sg_off, src_buf, blen);
                }
                bbo->buffer = (binder_uintptr_t)sg_off;
                sg_off += (blen + 7u) & ~((size_t)7u);
            } else if (oh->type == BINDER_TYPE_FDA && off + sizeof(struct binder_fd_array_object) <= data_len) {
                struct binder_fd_array_object* fda = (struct binder_fd_array_object*)(buf + off);
                if (fda->parent < obj_count) {
                    binder_size_t poff = out_offsets[fda->parent];
                    if (poff + sizeof(struct binder_buffer_object) <= data_len) {
                        struct binder_buffer_object* pbbo = (struct binder_buffer_object*)(buf + poff);
                        const uint8_t* pmem = sg_base + (size_t)pbbo->buffer;
                        const int* fd_arr = (const int*)(pmem + (size_t)fda->parent_offset);
                        fda->pad = num_fds;
                        for (binder_size_t f = 0; f < fda->num_fds && num_fds < HYPERVM_MAX_PASS_FDS; ++f) {
                            fds[num_fds++] = fd_arr[f];
                        }
                    }
                }
            }
        }
    }

    struct HyperBinderMsgHdr hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = HYPERVM_BINDER_MAGIC;
    hdr.type = msg_type;
    hdr.domain = domain;
    hdr.client_pid = (uint32_t)getpid();
    hdr.thread_tid = current_tid();
    hdr.tx_id = tx_id;
    hdr.target_handle = tx->target.handle;
    hdr.code = tx->code;
    hdr.flags = tx->flags;
    hdr.data_size = data_len;
    hdr.offsets_size = offsets_len;
    hdr.sg_size = (uint32_t)sg_total;
    hdr.num_fds = num_fds;

    int rc = send_msg(send_sock, &hdr, buf, total_payload, fds, num_fds);
    free(buf);
    return rc;
}

static bool append_br_u32(struct binder_write_read* bwr, uint32_t cmd) {
    if (bwr->read_consumed + sizeof(uint32_t) > bwr->read_size) return false;
    uint8_t* dst = (uint8_t*)(uintptr_t)bwr->read_buffer + bwr->read_consumed;
    memcpy(dst, &cmd, sizeof(cmd));
    bwr->read_consumed += sizeof(cmd);
    return true;
}

static bool append_br_tx(
    struct BinderFdState* st,
    struct binder_write_read* bwr,
    const struct HyperBinderMsgHdr* hdr,
    const uint8_t* payload,
    const int* recv_fds,
    uint32_t recv_num_fds,
    bool is_reply
) {
    uint32_t br_cmd = is_reply ? (uint32_t)BR_REPLY : (uint32_t)BR_TRANSACTION;
    size_t need = sizeof(uint32_t) + sizeof(struct binder_transaction_data);
    if (bwr->read_consumed + need > bwr->read_size) return false;

    size_t alloc_sz = (size_t)hdr->data_size + (size_t)hdr->offsets_size + (size_t)hdr->sg_size + 16u;
    uint8_t* arena = arena_alloc(st, alloc_sz);
    if (!arena) return false;

    uint8_t* dst_data = arena;
    uint8_t* dst_offsets = arena + hdr->data_size;
    uint8_t* dst_sg = dst_offsets + hdr->offsets_size;

    if (hdr->data_size > 0 && payload) memcpy(dst_data, payload, hdr->data_size);
    if (hdr->offsets_size > 0 && payload) memcpy(dst_offsets, payload + hdr->data_size, hdr->offsets_size);
    if (hdr->sg_size > 0 && payload) memcpy(dst_sg, payload + hdr->data_size + hdr->offsets_size, hdr->sg_size);

    /* Fix up FDs and scatter-gather pointers inside receiver's arena */
    size_t obj_count = hdr->offsets_size / sizeof(binder_size_t);
    binder_size_t* offs = (binder_size_t*)dst_offsets;
    for (size_t i = 0; i < obj_count; ++i) {
        binder_size_t off = offs[i];
        if (off + sizeof(struct binder_object_header) > hdr->data_size) continue;
        struct binder_object_header* oh = (struct binder_object_header*)(dst_data + off);

        if (oh->type == BINDER_TYPE_FD && off + sizeof(struct binder_fd_object) <= hdr->data_size) {
            struct binder_fd_object* fdo = (struct binder_fd_object*)(dst_data + off);
            uint32_t fidx = (uint32_t)fdo->pad_binder;
            if (fidx < recv_num_fds) {
                fdo->fd = (uint32_t)recv_fds[fidx];
            }
        } else if (oh->type == BINDER_TYPE_PTR && off + sizeof(struct binder_buffer_object) <= hdr->data_size) {
            struct binder_buffer_object* bbo = (struct binder_buffer_object*)(dst_data + off);
            uint8_t* child_addr = dst_sg + (size_t)bbo->buffer;
            bbo->buffer = (binder_uintptr_t)(uintptr_t)child_addr;
            if ((bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) && bbo->parent < i) {
                binder_size_t poff = offs[bbo->parent];
                if (poff + sizeof(struct binder_buffer_object) <= hdr->data_size) {
                    struct binder_buffer_object* pbbo = (struct binder_buffer_object*)(dst_data + poff);
                    uint8_t* parent_addr = (uint8_t*)(uintptr_t)pbbo->buffer;
                    if (parent_addr && bbo->parent_offset + sizeof(binder_uintptr_t) <= pbbo->length) {
                        *(binder_uintptr_t*)(parent_addr + (size_t)bbo->parent_offset) = bbo->buffer;
                    }
                }
            }
        } else if (oh->type == BINDER_TYPE_FDA && off + sizeof(struct binder_fd_array_object) <= hdr->data_size) {
            struct binder_fd_array_object* fda = (struct binder_fd_array_object*)(dst_data + off);
            if (fda->parent < i) {
                binder_size_t poff = offs[fda->parent];
                if (poff + sizeof(struct binder_buffer_object) <= hdr->data_size) {
                    struct binder_buffer_object* pbbo = (struct binder_buffer_object*)(dst_data + poff);
                    uint8_t* parent_addr = (uint8_t*)(uintptr_t)pbbo->buffer;
                    int* fd_dst = (int*)(parent_addr + (size_t)fda->parent_offset);
                    uint32_t start_idx = fda->pad;
                    for (binder_size_t f = 0; f < fda->num_fds; ++f) {
                        if (start_idx + f < recv_num_fds) {
                            fd_dst[f] = recv_fds[start_idx + f];
                        }
                    }
                }
            }
        }
    }

    if (!is_reply && tls_incoming_depth < 32) {
        tls_active_incoming_tx[tls_incoming_depth++] = hdr->tx_id;
    }

    struct binder_transaction_data out_tx;
    memset(&out_tx, 0, sizeof(out_tx));
    out_tx.target.ptr = (binder_uintptr_t)hdr->target_ptr;
    out_tx.cookie = (binder_uintptr_t)hdr->cookie;
    out_tx.code = hdr->code;
    out_tx.flags = hdr->flags;
    out_tx.sender_pid = (pid_t)hdr->sender_pid;
    out_tx.sender_euid = (uid_t)hdr->sender_uid;
    out_tx.data_size = hdr->data_size;
    out_tx.offsets_size = hdr->offsets_size;
    out_tx.data.ptr.buffer = (binder_uintptr_t)(uintptr_t)dst_data;
    out_tx.data.ptr.offsets = (binder_uintptr_t)(uintptr_t)dst_offsets;

    uint8_t* rdst = (uint8_t*)(uintptr_t)bwr->read_buffer + bwr->read_consumed;
    memcpy(rdst, &br_cmd, sizeof(br_cmd));
    memcpy(rdst + sizeof(br_cmd), &out_tx, sizeof(out_tx));
    bwr->read_consumed += need;
    return true;
}

static bool enqueue_pending_msg(
    const struct HyperBinderMsgHdr* hdr,
    uint8_t* payload,
    const int* rfds,
    uint32_t rnum
) {
    for (int i = 0; i < MAX_PENDING_BROKER_MSGS; ++i) {
        if (!tls_pending_msgs[i].used) {
            tls_pending_msgs[i].used = true;
            tls_pending_msgs[i].hdr = *hdr;
            tls_pending_msgs[i].payload = payload;
            tls_pending_msgs[i].num_fds = rnum > HYPERVM_MAX_PASS_FDS ? HYPERVM_MAX_PASS_FDS : rnum;
            if (tls_pending_msgs[i].num_fds > 0 && rfds) {
                memcpy(tls_pending_msgs[i].fds, rfds, sizeof(int) * tls_pending_msgs[i].num_fds);
            }
            return true;
        }
    }
    return false;
}

static int apply_broker_msg_to_bwr(
    struct BinderFdState* st,
    struct binder_write_read* bwr,
    const struct HyperBinderMsgHdr* hdr,
    uint8_t* payload,
    const int* rfds,
    uint32_t rnum,
    bool allow_defer
) {
    switch (hdr->type) {
        case HBND_MSG_TX_COMPLETE:
            if (!append_br_u32(bwr, (uint32_t)BR_TRANSACTION_COMPLETE)) {
                if (allow_defer && enqueue_pending_msg(hdr, payload, rfds, rnum)) return 1;
                if (allow_defer) free(payload);
                return -1;
            }
            free(payload);
            return 0;
        case HBND_MSG_DEAD_REPLY:
            if (!append_br_u32(bwr, (uint32_t)BR_DEAD_REPLY)) {
                if (allow_defer && enqueue_pending_msg(hdr, payload, rfds, rnum)) return 1;
                if (allow_defer) free(payload);
                return -1;
            }
            free(payload);
            return 0;
        case HBND_MSG_DELIVER_TX:
            if (!append_br_tx(st, bwr, hdr, payload, rfds, rnum, false)) {
                if (allow_defer && enqueue_pending_msg(hdr, payload, rfds, rnum)) return 1;
                if (allow_defer) free(payload);
                return -1;
            }
            free(payload);
            return 0;
        case HBND_MSG_DELIVER_REPLY:
            if (!append_br_tx(st, bwr, hdr, payload, rfds, rnum, true)) {
                if (allow_defer && enqueue_pending_msg(hdr, payload, rfds, rnum)) return 1;
                if (allow_defer) free(payload);
                return -1;
            }
            free(payload);
            return 0;
        case HBND_MSG_DELIVER_REF: {
            uint32_t cmd = (hdr->ref_op == HBND_REF_INCREFS) ? (uint32_t)BR_INCREFS : (uint32_t)BR_ACQUIRE;
            if (bwr->read_consumed + sizeof(uint32_t) + sizeof(struct binder_ptr_cookie) <= bwr->read_size) {
                struct binder_ptr_cookie pc = { .ptr = hdr->target_ptr, .cookie = hdr->cookie };
                uint8_t* dst = (uint8_t*)(uintptr_t)bwr->read_buffer + bwr->read_consumed;
                memcpy(dst, &cmd, sizeof(cmd));
                memcpy(dst + sizeof(cmd), &pc, sizeof(pc));
                bwr->read_consumed += sizeof(cmd) + sizeof(pc);
                free(payload);
                return 0;
            }
            if (allow_defer && enqueue_pending_msg(hdr, payload, rfds, rnum)) return 1;
            if (allow_defer) free(payload);
            return -1;
        }
        case HBND_MSG_DEAD_BINDER: {
            uint32_t cmd = (uint32_t)BR_DEAD_BINDER;
            if (bwr->read_consumed + sizeof(uint32_t) + sizeof(binder_uintptr_t) <= bwr->read_size) {
                binder_uintptr_t ck = hdr->cookie;
                uint8_t* dst = (uint8_t*)(uintptr_t)bwr->read_buffer + bwr->read_consumed;
                memcpy(dst, &cmd, sizeof(cmd));
                memcpy(dst + sizeof(cmd), &ck, sizeof(ck));
                bwr->read_consumed += sizeof(cmd) + sizeof(ck);
                free(payload);
                return 0;
            }
            if (allow_defer && enqueue_pending_msg(hdr, payload, rfds, rnum)) return 1;
            if (allow_defer) free(payload);
            return -1;
        }
        default:
            free(payload);
            return 0;
    }
}

static bool drain_pending_msgs(struct BinderFdState* st, struct binder_write_read* bwr, bool* out_delivered_reply) {
    bool drained_any = false;
    if (out_delivered_reply) *out_delivered_reply = false;
    for (int i = 0; i < MAX_PENDING_BROKER_MSGS; ++i) {
        if (!tls_pending_msgs[i].used) continue;
        if (tls_pending_msgs[i].hdr.domain != st->domain) continue;
        uint32_t mtype = tls_pending_msgs[i].hdr.type;
        int ar = apply_broker_msg_to_bwr(
            st,
            bwr,
            &tls_pending_msgs[i].hdr,
            tls_pending_msgs[i].payload,
            tls_pending_msgs[i].fds,
            tls_pending_msgs[i].num_fds,
            false
        );
        if (ar == 0) {
            tls_pending_msgs[i].used = false;
            tls_pending_msgs[i].payload = NULL;
            tls_pending_msgs[i].num_fds = 0;
            drained_any = true;
            if (mtype == HBND_MSG_DELIVER_REPLY || mtype == HBND_MSG_DEAD_REPLY) {
                if (out_delivered_reply) *out_delivered_reply = true;
                if (tls_reply_wait_depth[st->domain] > 0) {
                    tls_reply_wait_depth[st->domain]--;
                }
            }
        } else {
            break;
        }
    }
    return drained_any;
}

static void close_fd_array(const int* fds, uint32_t count) {
    if (!fds) return;
    for (uint32_t i = 0; i < count; ++i) {
        if (fds[i] >= 0) real_close(fds[i]);
    }
}

static int read_one_broker_msg_ex(
    struct BinderFdState* st,
    int sock,
    struct binder_write_read* bwr,
    uint32_t* out_type
) {
    struct HyperBinderMsgHdr hdr;
    int ctrl_fds[HYPERVM_MAX_PASS_FDS];
    uint32_t ctrl_num_fds = 0;
    int rc = recv_msg_all(sock, &hdr, sizeof(hdr), ctrl_fds, &ctrl_num_fds);
    if (rc <= 0 || hdr.magic != HYPERVM_BINDER_MAGIC) {
        close_fd_array(ctrl_fds, ctrl_num_fds);
        return -1;
    }
    if (out_type) *out_type = hdr.type;

    size_t plen = (size_t)hdr.data_size + (size_t)hdr.offsets_size + (size_t)hdr.sg_size;
    uint8_t* payload = NULL;
    int p_fds[HYPERVM_MAX_PASS_FDS];
    uint32_t p_num_fds = 0;
    if (plen > 0) {
        payload = (uint8_t*)malloc(plen);
        if (!payload) {
            close_fd_array(ctrl_fds, ctrl_num_fds);
            return -1;
        }
        if (recv_msg_all(sock, payload, plen, p_fds, &p_num_fds) <= 0) {
            free(payload);
            close_fd_array(ctrl_fds, ctrl_num_fds);
            close_fd_array(p_fds, p_num_fds);
            return -1;
        }
    }

    int merged_fds[HYPERVM_MAX_PASS_FDS];
    uint32_t rnum = 0;
    for (uint32_t i = 0; i < ctrl_num_fds; ++i) {
        if (rnum < HYPERVM_MAX_PASS_FDS) merged_fds[rnum++] = ctrl_fds[i];
        else if (ctrl_fds[i] >= 0) real_close(ctrl_fds[i]);
    }
    for (uint32_t i = 0; i < p_num_fds; ++i) {
        if (rnum < HYPERVM_MAX_PASS_FDS) merged_fds[rnum++] = p_fds[i];
        else if (p_fds[i] >= 0) real_close(p_fds[i]);
    }

    int ar = apply_broker_msg_to_bwr(st, bwr, &hdr, payload, merged_fds, rnum, true);
    if (ar < 0) {
        close_fd_array(merged_fds, rnum);
        return -1;
    }
    return 0;
}

static int read_one_broker_msg(
    struct BinderFdState* st,
    int sock,
    struct binder_write_read* bwr
) {
    return read_one_broker_msg_ex(st, sock, bwr, NULL);
}

static int handle_binder_write_read(int fd, struct BinderFdState* st, struct binder_write_read* bwr) {
    if (!bwr) {
        errno = EINVAL;
        return -1;
    }

    bool sent_looper_cmd = false;
    bool sent_tx_or_reply = false;
    int tsock = get_thread_sock(st->domain);

    if (bwr->write_size > 0 && bwr->write_buffer != 0) {
        const uint8_t* wbuf = (const uint8_t*)(uintptr_t)bwr->write_buffer;
        while (bwr->write_consumed < bwr->write_size) {
            if (bwr->write_consumed + sizeof(uint32_t) > bwr->write_size) break;
            uint32_t cmd = 0;
            memcpy(&cmd, wbuf + bwr->write_consumed, sizeof(cmd));
            bwr->write_consumed += sizeof(cmd);

            if (cmd == (uint32_t)BC_ENTER_LOOPER || cmd == (uint32_t)BC_REGISTER_LOOPER) {
                int looper_sock = (cmd == (uint32_t)BC_REGISTER_LOOPER && tsock >= 0) ? tsock : fd;
                if (cmd == (uint32_t)BC_REGISTER_LOOPER && tsock >= 0) {
                    tls_is_pooled_looper[st->domain] = true;
                }
                struct HyperBinderMsgHdr eh;
                memset(&eh, 0, sizeof(eh));
                eh.magic = HYPERVM_BINDER_MAGIC;
                eh.type = HBND_MSG_ENTER_LOOPER;
                eh.domain = st->domain;
                eh.client_pid = (uint32_t)getpid();
                eh.thread_tid = current_tid();
                send_msg(looper_sock, &eh, NULL, 0, NULL, 0);
                sent_looper_cmd = true;
            } else if (cmd == (uint32_t)BC_EXIT_LOOPER) {
                sent_looper_cmd = true;
            } else if (cmd == (uint32_t)BC_FREE_BUFFER || cmd == (uint32_t)BC_DEAD_BINDER_DONE) {
                if (bwr->write_consumed + sizeof(binder_uintptr_t) <= bwr->write_size) {
                    if (cmd == (uint32_t)BC_FREE_BUFFER) {
                        binder_uintptr_t free_ptr = 0;
                        memcpy(&free_ptr, wbuf + bwr->write_consumed, sizeof(free_ptr));
                        arena_free(st, (uintptr_t)free_ptr);
                    }
                    bwr->write_consumed += sizeof(binder_uintptr_t);
                }
            } else if (cmd == (uint32_t)BC_INCREFS || cmd == (uint32_t)BC_ACQUIRE ||
                       cmd == (uint32_t)BC_RELEASE || cmd == (uint32_t)BC_DECREFS ||
                       cmd == (uint32_t)BC_ACQUIRE_RESULT) {
                if (bwr->write_consumed + sizeof(uint32_t) <= bwr->write_size) {
                    bwr->write_consumed += sizeof(uint32_t);
                }
            } else if (cmd == (uint32_t)BC_INCREFS_DONE || cmd == (uint32_t)BC_ACQUIRE_DONE) {
                if (bwr->write_consumed + sizeof(struct binder_ptr_cookie) <= bwr->write_size) {
                    bwr->write_consumed += sizeof(struct binder_ptr_cookie);
                }
            } else if (cmd == (uint32_t)BC_ATTEMPT_ACQUIRE) {
                if (bwr->write_consumed + sizeof(struct binder_pri_desc) <= bwr->write_size) {
                    bwr->write_consumed += sizeof(struct binder_pri_desc);
                }
            } else if (cmd == (uint32_t)BC_REQUEST_DEATH_NOTIFICATION || cmd == (uint32_t)BC_CLEAR_DEATH_NOTIFICATION) {
                if (bwr->write_consumed + sizeof(struct binder_handle_cookie) <= bwr->write_size) {
                    struct binder_handle_cookie hc;
                    memcpy(&hc, wbuf + bwr->write_consumed, sizeof(hc));
                    bwr->write_consumed += sizeof(hc);
                    if (tsock >= 0) {
                        struct HyperBinderMsgHdr dh;
                        memset(&dh, 0, sizeof(dh));
                        dh.magic = HYPERVM_BINDER_MAGIC;
                        dh.type = (cmd == (uint32_t)BC_REQUEST_DEATH_NOTIFICATION)
                                ? HBND_MSG_DEATH_REG
                                : HBND_MSG_DEATH_UNREG;
                        dh.domain = st->domain;
                        dh.client_pid = (uint32_t)getpid();
                        dh.target_handle = hc.handle;
                        dh.cookie = hc.cookie;
                        send_msg(tsock, &dh, NULL, 0, NULL, 0);
                    }
                }
            } else if (cmd == (uint32_t)BC_TRANSACTION || cmd == (uint32_t)BC_TRANSACTION_SG ||
                       cmd == (uint32_t)BC_REPLY || cmd == (uint32_t)BC_REPLY_SG) {
                sent_tx_or_reply = true;
                bool is_sg = (cmd == (uint32_t)BC_TRANSACTION_SG || cmd == (uint32_t)BC_REPLY_SG);
                bool is_reply = (cmd == (uint32_t)BC_REPLY || cmd == (uint32_t)BC_REPLY_SG);
                size_t st_sz = is_sg ? sizeof(struct binder_transaction_data_sg) : sizeof(struct binder_transaction_data);
                if (bwr->write_consumed + st_sz > bwr->write_size) break;

                struct binder_transaction_data_sg tx_sg;
                memset(&tx_sg, 0, sizeof(tx_sg));
                memcpy(&tx_sg, wbuf + bwr->write_consumed, st_sz);
                bwr->write_consumed += st_sz;

                if (tsock < 0) {
                    append_br_u32(bwr, (uint32_t)BR_DEAD_REPLY);
                    continue;
                }

                uint64_t tx_id = 0;
                if (is_reply) {
                    if (tls_incoming_depth > 0) tx_id = tls_active_incoming_tx[--tls_incoming_depth];
                } else {
                    tx_id = tls_local_seq++;
                }

                if (pack_and_send_tx(
                        tsock,
                        st->domain,
                        is_reply ? HBND_MSG_REPLY : HBND_MSG_TX,
                        tx_id,
                        &tx_sg.transaction_data,
                        tx_sg.buffers_size
                    ) != 0) {
                    append_br_u32(bwr, (uint32_t)BR_DEAD_REPLY);
                    continue;
                }

                uint32_t ack_type = 0;
                bool ack_ok = false;
                for (int tries = 0; tries < 256; ++tries) {
                    if (read_one_broker_msg_ex(st, tsock, bwr, &ack_type) != 0) {
                        append_br_u32(bwr, (uint32_t)BR_DEAD_REPLY);
                        ack_ok = false;
                        break;
                    }
                    if (ack_type == HBND_MSG_TX_COMPLETE) {
                        ack_ok = true;
                        break;
                    }
                    if (ack_type == HBND_MSG_DEAD_REPLY) {
                        ack_ok = false;
                        break;
                    }
                }
                if (ack_ok && !is_reply && !(tx_sg.transaction_data.flags & TF_ONE_WAY)) {
                    tls_reply_wait_depth[st->domain]++;
                }
            } else {
                break;
            }
        }
    }

    if (bwr->read_size > bwr->read_consumed && bwr->read_buffer != 0) {
        append_br_u32(bwr, (uint32_t)BR_NOOP);
        bool delivered_reply = false;
        bool got_pending = drain_pending_msgs(st, bwr, &delivered_reply);
        if (!delivered_reply && tls_reply_wait_depth[st->domain] > 0 && tsock >= 0) {
            for (int tries = 0; tries < 256; ++tries) {
                uint32_t reply_type = 0;
                if (read_one_broker_msg_ex(st, tsock, bwr, &reply_type) != 0) {
                    append_br_u32(bwr, (uint32_t)BR_DEAD_REPLY);
                    if (tls_reply_wait_depth[st->domain] > 0) tls_reply_wait_depth[st->domain]--;
                    break;
                }
                if (reply_type == HBND_MSG_DELIVER_REPLY || reply_type == HBND_MSG_DEAD_REPLY) {
                    if (tls_reply_wait_depth[st->domain] > 0) tls_reply_wait_depth[st->domain]--;
                    break;
                }
                if (reply_type == HBND_MSG_DELIVER_TX) {
                    /* Yield back to IPCThreadState::waitForResponse so nested TX executes; keep wait depth > 0 */
                    break;
                }
            }
        } else if (!got_pending && !sent_looper_cmd && !sent_tx_or_reply) {
            if (tls_is_pooled_looper[st->domain] && tsock >= 0) {
                read_one_broker_msg(st, tsock, bwr);
            } else {
                pthread_mutex_lock(&st->read_lock);
                read_one_broker_msg(st, fd, bwr);
                pthread_mutex_unlock(&st->read_lock);
            }
        }
    }

    return 0;
}

__attribute__((visibility("default")))
int ioctl(int fd, int request, ...) {
    ensure_syms();
    va_list ap;
    va_start(ap, request);
    unsigned long arg = va_arg(ap, unsigned long);
    va_end(ap);

    struct BinderFdState* st = get_binder_state(fd);
    if (st) {
        uint32_t req = (uint32_t)request;

        if (req == (uint32_t)BINDER_VERSION) {
            struct binder_version* ver = (struct binder_version*)(uintptr_t)arg;
            if (ver) ver->protocol_version = BINDER_CURRENT_PROTOCOL_VERSION;
            return 0;
        }
        if (req == (uint32_t)BINDER_SET_MAX_THREADS) {
            return 0;
        }
        if (req == (uint32_t)BINDER_THREAD_EXIT) {
            if (tls_thread_socks[st->domain] >= 0) {
                real_close(tls_thread_socks[st->domain]);
                tls_thread_socks[st->domain] = -1;
            }
            return 0;
        }
        if (req == (uint32_t)BINDER_SET_CONTEXT_MGR || req == (uint32_t)BINDER_SET_CONTEXT_MGR_EXT) {
            struct HyperBinderMsgHdr hdr;
            memset(&hdr, 0, sizeof(hdr));
            hdr.magic = HYPERVM_BINDER_MAGIC;
            hdr.type = HBND_MSG_SET_CONTEXT_MGR;
            hdr.domain = st->domain;
            hdr.client_pid = (uint32_t)getpid();
            hdr.thread_tid = current_tid();
            if (send_msg(fd, &hdr, NULL, 0, NULL, 0) != 0) {
                errno = EIO;
                return -1;
            }
            struct HyperBinderMsgHdr resp;
            if (recv_msg_all(fd, &resp, sizeof(resp), NULL, NULL) <= 0) {
                errno = EIO;
                return -1;
            }
            if (resp.status < 0) {
                errno = -resp.status;
                return -1;
            }
            return 0;
        }
        if (req == (uint32_t)BINDER_WRITE_READ) {
            return handle_binder_write_read(fd, st, (struct binder_write_read*)(uintptr_t)arg);
        }
        return 0;
    }

    return real_ioctl(fd, request, arg);
}
