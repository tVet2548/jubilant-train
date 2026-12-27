#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES/gl.h>
#include <GLES/glext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <GLES3/gl3.h>

#include "hypervm_shm.h"

#include <algorithm>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * HyperVM Virtual Software EGL 1.4 / OpenGL ES 1.1 & 2.0/3.0 Driver (libGLES_hypervm.so).
 * Ensures SurfaceFlinger, RenderEngine, HWUI/SkiaGL, and Zygote always find a compliant
 * OpenGL ES implementation on any Android 9/11/12L GSI without host GPU driver dependencies.
 * Links only libc/libdl/libm (no libc++_shared/liblog runtime dependency).
 */

#ifndef EGL_CONTEXT_MAJOR_VERSION_KHR
#define EGL_CONTEXT_MAJOR_VERSION_KHR 0x3098
#endif
#ifndef EGL_CONTEXT_MINOR_VERSION_KHR
#define EGL_CONTEXT_MINOR_VERSION_KHR 0x30FB
#endif
#ifndef EGL_CONTEXT_PRIORITY_LEVEL_IMG
#define EGL_CONTEXT_PRIORITY_LEVEL_IMG 0x3100
#endif
#ifndef EGL_CONTEXT_PRIORITY_HIGH_IMG
#define EGL_CONTEXT_PRIORITY_HIGH_IMG 0x3101
#endif
#ifndef EGL_CONTEXT_PRIORITY_MEDIUM_IMG
#define EGL_CONTEXT_PRIORITY_MEDIUM_IMG 0x3102
#endif
#ifndef EGL_CONTEXT_PRIORITY_LOW_IMG
#define EGL_CONTEXT_PRIORITY_LOW_IMG 0x3103
#endif
#ifndef EGL_FRONT_BUFFER_AUTO_REFRESH_ANDROID
#define EGL_FRONT_BUFFER_AUTO_REFRESH_ANDROID 0x314C
#endif
#ifndef EGL_MATCH_NATIVE_PIXMAP
#define EGL_MATCH_NATIVE_PIXMAP 0x3041
#endif
#ifndef EGL_LUMINANCE_SIZE
#define EGL_LUMINANCE_SIZE 0x303D
#endif
#ifndef EGL_BIND_TO_TEXTURE_RGB
#define EGL_BIND_TO_TEXTURE_RGB 0x3039
#endif
#ifndef EGL_BIND_TO_TEXTURE_RGBA
#define EGL_BIND_TO_TEXTURE_RGBA 0x303A
#endif

namespace {

constexpr uint32_t kNativeWindowMagic = 0x5f776e64; /* '_wnd' */
constexpr uint32_t kDefaultWidth = 720;
constexpr uint32_t kDefaultHeight = 1440;

struct NativeBase {
    int magic;
    int version;
    void* reserved[4];
    void (*incRef)(NativeBase* base);
    void (*decRef)(NativeBase* base);
};

struct NativeBuffer {
    NativeBase common;
    int width;
    int height;
    int stride;
    int format;
    int usage_deprecated;
    uintptr_t layer_count;
    void* reserved;
    const void* handle;
};

struct NativeWindow {
    NativeBase common;
    const uint32_t flags;
    const int minSwapInterval;
    const int maxSwapInterval;
    const float xdpi;
    const float ydpi;
    intptr_t oem[4];
    int (*setSwapInterval)(NativeWindow* window, int interval);
    int (*dequeueBuffer_DEPRECATED)(NativeWindow* window, NativeBuffer** buffer);
    int (*lockBuffer_DEPRECATED)(NativeWindow* window, NativeBuffer* buffer);
    int (*queueBuffer_DEPRECATED)(NativeWindow* window, NativeBuffer* buffer);
    int (*query)(const NativeWindow* window, int what, int* value);
    int (*perform)(NativeWindow* window, int operation, ...);
    int (*cancelBuffer_DEPRECATED)(NativeWindow* window, NativeBuffer* buffer);
    int (*dequeueBuffer)(NativeWindow* window, NativeBuffer** buffer, int* fenceFd);
    int (*queueBuffer)(NativeWindow* window, NativeBuffer* buffer, int fenceFd);
    int (*cancelBuffer)(NativeWindow* window, NativeBuffer* buffer, int fenceFd);
};

// Android's platform nativebase/window ABI (not exposed by the NDK).
#if defined(__LP64__)
static_assert(sizeof(NativeBase) == 56);
static_assert(offsetof(NativeBuffer, handle) == 96);
static_assert(offsetof(NativeWindow, query) == 144);
static_assert(offsetof(NativeWindow, dequeueBuffer) == 168);
static_assert(offsetof(NativeWindow, queueBuffer) == 176);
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

static inline bool IsValidGrallocHandle(const HyperVmGrallocHandle* gh) {
    return gh != nullptr &&
           (gh->version == static_cast<int>(kNativeHandleVersion) ||
            gh->version == static_cast<int>(sizeof(HyperVmGrallocHandle))) &&
           gh->numFds == 1 && gh->numInts >= 8 &&
           gh->magic == kGrallocHandleMagic &&
           gh->fd >= 0 &&
           gh->size_bytes > 0 &&
           gh->size_bytes <= (64ull * 1024ull * 1024ull);
}

struct VirtualEglConfig {
    EGLint config_id;
    EGLint red_size;
    EGLint green_size;
    EGLint blue_size;
    EGLint alpha_size;
    EGLint depth_size;
    EGLint stencil_size;
    EGLint renderable_type;
    EGLint surface_type;
    EGLint native_visual_id;
};

const VirtualEglConfig kConfigs[] = {
    {1, 8, 8, 8, 8, 0, 0, EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT_KHR,
     EGL_WINDOW_BIT | EGL_PBUFFER_BIT | EGL_PIXMAP_BIT, 1},
    {2, 8, 8, 8, 8, 24, 8, EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT_KHR,
     EGL_WINDOW_BIT | EGL_PBUFFER_BIT | EGL_PIXMAP_BIT, 1},
    {3, 8, 8, 8, 0, 24, 8, EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT_KHR,
     EGL_WINDOW_BIT | EGL_PBUFFER_BIT | EGL_PIXMAP_BIT, 2},
    {4, 5, 6, 5, 0, 16, 0, EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT_KHR,
     EGL_WINDOW_BIT | EGL_PBUFFER_BIT | EGL_PIXMAP_BIT, 4},
};

struct VirtualEglSurface {
    uint32_t magic;
    EGLint width;
    EGLint height;
    EGLint config_id;
    NativeWindow* win;
    uint32_t* pixels;
};

struct MappedBufferSlot {
    GLenum target;
    void* ptr;
    size_t cap;
    GLsizeiptr buf_size;
};

struct GlObjectState {
    int bound_program;
    int bound_framebuffer;
    int bound_renderbuffer;
    int bound_array_buffer;
    int bound_element_buffer;
    int bound_texture_2d;
    int bound_vao;
    GLfloat clear_r, clear_g, clear_b, clear_a;
    GLint vp_x, vp_y;
    GLsizei vp_w, vp_h;
    GLint scissor_x, scissor_y;
    GLsizei scissor_w, scissor_h;
    GLint pack_alignment;
    GLint unpack_alignment;
    GLboolean color_mask[4];
    GLboolean depth_mask;
    GLenum last_error;
    MappedBufferSlot map_slots[4];
};

static inline void InitGlObjectState(GlObjectState* st) {
    memset(st, 0, sizeof(*st));
    st->clear_a = 1.0f;
    st->vp_w = static_cast<GLsizei>(kDefaultWidth);
    st->vp_h = static_cast<GLsizei>(kDefaultHeight);
    st->scissor_w = static_cast<GLsizei>(kDefaultWidth);
    st->scissor_h = static_cast<GLsizei>(kDefaultHeight);
    st->pack_alignment = 4;
    st->unpack_alignment = 4;
    st->color_mask[0] = GL_TRUE;
    st->color_mask[1] = GL_TRUE;
    st->color_mask[2] = GL_TRUE;
    st->color_mask[3] = GL_TRUE;
    st->depth_mask = GL_TRUE;
    st->last_error = GL_NO_ERROR;
}

static inline void FreeGlObjectState(GlObjectState* st) {
    for (size_t i = 0; i < sizeof(st->map_slots) / sizeof(st->map_slots[0]); ++i) {
        free(st->map_slots[i].ptr);
        st->map_slots[i].ptr = nullptr;
        st->map_slots[i].cap = 0;
    }
}

struct VirtualEglContext {
    uint32_t magic;
    EGLint client_version;
    EGLint minor_version;
    EGLint priority_level;
    EGLint config_id;
    GlObjectState state;
};

constexpr uint32_t kSurfaceMagic = 0x48565346; /* 'HVSF' */
constexpr uint32_t kContextMagic = 0x48564358; /* 'HVCX' */

pthread_mutex_t g_egl_mutex = PTHREAD_MUTEX_INITIALIZER;
bool g_initialized = false;
uint32_t g_next_gl_id = 100;
__thread EGLint tls_egl_error = EGL_SUCCESS;
__thread EGLenum tls_egl_api = EGL_OPENGL_ES_API;
__thread VirtualEglContext* tls_current_ctx = nullptr;
__thread VirtualEglSurface* tls_draw_surf = nullptr;
__thread VirtualEglSurface* tls_read_surf = nullptr;
__thread bool tls_fallback_inited = false;
__thread GlObjectState tls_fallback_gl_state;

inline GlObjectState& CurrentGlState() {
    if (tls_current_ctx && tls_current_ctx->magic == kContextMagic) {
        return tls_current_ctx->state;
    }
    if (!tls_fallback_inited) {
        InitGlObjectState(&tls_fallback_gl_state);
        tls_fallback_inited = true;
    }
    return tls_fallback_gl_state;
}

inline MappedBufferSlot* FindOrAllocMapSlot(GlObjectState& st, GLenum target) {
    MappedBufferSlot* empty_slot = nullptr;
    for (size_t i = 0; i < sizeof(st.map_slots) / sizeof(st.map_slots[0]); ++i) {
        if (st.map_slots[i].target == target) {
            return &st.map_slots[i];
        }
        if (st.map_slots[i].target == 0 && !empty_slot) {
            empty_slot = &st.map_slots[i];
        }
    }
    MappedBufferSlot* slot = empty_slot ? empty_slot : &st.map_slots[0];
    if (slot->target != target) {
        free(slot->ptr);
        slot->ptr = nullptr;
        slot->cap = 0;
        slot->buf_size = 0;
        slot->target = target;
    }
    return slot;
}

inline bool IsValidNativeWindow(const NativeWindow* win) {
    if (!win) return false;
    return win->common.magic == static_cast<int>(kNativeWindowMagic);
}

inline uint32_t PackClearRgba(float r, float g, float b, float a) {
    auto clamp8 = [](float v) -> uint32_t {
        if (v <= 0.0f) return 0u;
        if (v >= 1.0f) return 255u;
        return static_cast<uint32_t>(v * 255.0f + 0.5f);
    };
    return (clamp8(a) << 24) | (clamp8(b) << 16) | (clamp8(g) << 8) | clamp8(r);
}

} // namespace

extern "C" {

#define HV_EXPORT __attribute__((visibility("default")))

/* ============================================================================
 * EGL 1.4 / 1.5 & Extension Functions
 * ============================================================================ */

HV_EXPORT EGLint eglGetError(void) {
    EGLint err = tls_egl_error;
    tls_egl_error = EGL_SUCCESS;
    return err;
}

HV_EXPORT EGLDisplay eglGetDisplay(EGLNativeDisplayType display_id) {
    (void)display_id;
    tls_egl_error = EGL_SUCCESS;
    return reinterpret_cast<EGLDisplay>(0x1);
}

HV_EXPORT EGLDisplay eglGetPlatformDisplay(EGLenum platform, void* native_display, const EGLAttrib* attrib_list) {
    (void)platform;
    (void)native_display;
    (void)attrib_list;
    tls_egl_error = EGL_SUCCESS;
    return reinterpret_cast<EGLDisplay>(0x1);
}

HV_EXPORT EGLDisplay eglGetPlatformDisplayEXT(EGLenum platform, void* native_display, const EGLint* attrib_list) {
    (void)platform;
    (void)native_display;
    (void)attrib_list;
    tls_egl_error = EGL_SUCCESS;
    return reinterpret_cast<EGLDisplay>(0x1);
}

static inline bool IsValidDisplay(EGLDisplay dpy) {
    return dpy == reinterpret_cast<EGLDisplay>(0x1);
}

static inline bool IsDisplayInitialized(EGLDisplay dpy) {
    if (!IsValidDisplay(dpy)) return false;
    pthread_mutex_lock(&g_egl_mutex);
    bool inited = g_initialized;
    pthread_mutex_unlock(&g_egl_mutex);
    return inited;
}

HV_EXPORT EGLBoolean eglInitialize(EGLDisplay dpy, EGLint* major, EGLint* minor) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    pthread_mutex_lock(&g_egl_mutex);
    g_initialized = true;
    pthread_mutex_unlock(&g_egl_mutex);
    if (major) *major = 1;
    if (minor) *minor = 4;
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglTerminate(EGLDisplay dpy) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    pthread_mutex_lock(&g_egl_mutex);
    g_initialized = false;
    pthread_mutex_unlock(&g_egl_mutex);
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT const char* eglQueryString(EGLDisplay dpy, EGLint name) {
    tls_egl_error = EGL_SUCCESS;
    if (!dpy && name == EGL_EXTENSIONS) {
        return "EGL_EXT_client_extensions EGL_EXT_platform_base EGL_KHR_platform_android";
    }
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return nullptr;
    }
    switch (name) {
        case EGL_CLIENT_APIS:
            return "OpenGL_ES";
        case EGL_VENDOR:
            return "HyperVM Virtual Graphics";
        case EGL_VERSION:
            return "1.4 HyperVM";
        case EGL_EXTENSIONS:
            return "EGL_KHR_image EGL_KHR_image_base EGL_KHR_gl_texture_2D_image "
                   "EGL_KHR_gl_renderbuffer_image EGL_KHR_fence_sync EGL_KHR_wait_sync "
                   "EGL_KHR_no_config_context EGL_KHR_surfaceless_context "
                   "EGL_IMG_context_priority "
                   "EGL_ANDROID_image_native_buffer EGL_ANDROID_recordable "
                   "EGL_ANDROID_native_fence_sync EGL_ANDROID_get_native_client_buffer "
                   "EGL_ANDROID_front_buffer_auto_refresh "
                   "EGL_EXT_surface_SMPTE2086_metadata EGL_EXT_surface_CTA861_3_metadata "
                   "EGL_KHR_create_context EGL_KHR_swap_buffers_with_damage";
        default:
            tls_egl_error = EGL_BAD_PARAMETER;
            return nullptr;
    }
}

HV_EXPORT EGLBoolean eglGetConfigs(EGLDisplay dpy, EGLConfig* configs, EGLint config_size, EGLint* num_config) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    if (!IsDisplayInitialized(dpy)) {
        tls_egl_error = EGL_NOT_INITIALIZED;
        return EGL_FALSE;
    }
    if (!num_config) {
        tls_egl_error = EGL_BAD_PARAMETER;
        return EGL_FALSE;
    }
    const EGLint count = static_cast<EGLint>(sizeof(kConfigs) / sizeof(kConfigs[0]));
    if (!configs) {
        *num_config = count;
        tls_egl_error = EGL_SUCCESS;
        return EGL_TRUE;
    }
    EGLint copied = (config_size < count) ? config_size : count;
    for (EGLint i = 0; i < copied; ++i) {
        configs[i] = reinterpret_cast<EGLConfig>(static_cast<uintptr_t>(kConfigs[i].config_id));
    }
    *num_config = copied;
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

static bool ConfigMatchesAttribs(const VirtualEglConfig& cfg, const EGLint* attrib_list) {
    if (!attrib_list) return true;
    for (int i = 0; attrib_list[i] != EGL_NONE; i += 2) {
        const EGLint attr = attrib_list[i];
        const EGLint val = attrib_list[i + 1];
        if (val == EGL_DONT_CARE) continue;
        switch (attr) {
            case EGL_CONFIG_ID:
                if (cfg.config_id != val) return false;
                break;
            case EGL_RED_SIZE:
                if (cfg.red_size < val) return false;
                break;
            case EGL_GREEN_SIZE:
                if (cfg.green_size < val) return false;
                break;
            case EGL_BLUE_SIZE:
                if (cfg.blue_size < val) return false;
                break;
            case EGL_ALPHA_SIZE:
                if (cfg.alpha_size < val) return false;
                break;
            case EGL_DEPTH_SIZE:
                if (cfg.depth_size < val) return false;
                break;
            case EGL_STENCIL_SIZE:
                if (cfg.stencil_size < val) return false;
                break;
            case EGL_LUMINANCE_SIZE:
                if (val > 0) return false;
                break;
            case EGL_BUFFER_SIZE:
                if ((cfg.red_size + cfg.green_size + cfg.blue_size + cfg.alpha_size) < val) return false;
                break;
            case EGL_SURFACE_TYPE:
                if ((cfg.surface_type & val) != val) return false;
                break;
            case EGL_RENDERABLE_TYPE:
                if ((cfg.renderable_type & val) != val) return false;
                break;
            case EGL_COLOR_BUFFER_TYPE:
                if (val != EGL_RGB_BUFFER) return false;
                break;
            case EGL_LEVEL:
                if (val != 0) return false;
                break;
            case EGL_BIND_TO_TEXTURE_RGB:
            case EGL_BIND_TO_TEXTURE_RGBA:
                break;
            case EGL_MATCH_NATIVE_PIXMAP:
                break;
            default:
                break;
        }
    }
    return true;
}

HV_EXPORT EGLBoolean eglChooseConfig(
    EGLDisplay dpy, const EGLint* attrib_list, EGLConfig* configs, EGLint config_size, EGLint* num_config
) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    if (!IsDisplayInitialized(dpy)) {
        tls_egl_error = EGL_NOT_INITIALIZED;
        return EGL_FALSE;
    }
    if (!num_config) {
        tls_egl_error = EGL_BAD_PARAMETER;
        return EGL_FALSE;
    }
    EGLint matched = 0;
    const EGLint total = static_cast<EGLint>(sizeof(kConfigs) / sizeof(kConfigs[0]));
    for (EGLint i = 0; i < total; ++i) {
        if (!ConfigMatchesAttribs(kConfigs[i], attrib_list)) continue;
        if (configs) {
            if (matched < config_size) {
                configs[matched] = reinterpret_cast<EGLConfig>(static_cast<uintptr_t>(kConfigs[i].config_id));
                matched++;
            }
        } else {
            matched++;
        }
    }
    if (matched == 0) {
        return eglGetConfigs(dpy, configs, config_size, num_config);
    }
    *num_config = matched;
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attribute, EGLint* value) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    if (!value) {
        tls_egl_error = EGL_BAD_PARAMETER;
        return EGL_FALSE;
    }
    EGLint cid = static_cast<EGLint>(reinterpret_cast<uintptr_t>(config));
    const VirtualEglConfig* cfg = &kConfigs[0];
    for (const auto& c : kConfigs) {
        if (c.config_id == cid) {
            cfg = &c;
            break;
        }
    }
    switch (attribute) {
        case EGL_CONFIG_ID: *value = cfg->config_id; break;
        case EGL_BUFFER_SIZE: *value = cfg->red_size + cfg->green_size + cfg->blue_size + cfg->alpha_size; break;
        case EGL_RED_SIZE: *value = cfg->red_size; break;
        case EGL_GREEN_SIZE: *value = cfg->green_size; break;
        case EGL_BLUE_SIZE: *value = cfg->blue_size; break;
        case EGL_ALPHA_SIZE: *value = cfg->alpha_size; break;
        case EGL_DEPTH_SIZE: *value = cfg->depth_size; break;
        case EGL_STENCIL_SIZE: *value = cfg->stencil_size; break;
        case EGL_LUMINANCE_SIZE: *value = 0; break;
        case EGL_LEVEL: *value = 0; break;
        case EGL_SURFACE_TYPE: *value = cfg->surface_type; break;
        case EGL_RENDERABLE_TYPE: *value = cfg->renderable_type; break;
        case EGL_NATIVE_VISUAL_ID: *value = cfg->native_visual_id; break;
        case EGL_NATIVE_VISUAL_TYPE: *value = 0; break;
        case EGL_NATIVE_RENDERABLE: *value = EGL_TRUE; break;
        case EGL_CONFIG_CAVEAT: *value = EGL_NONE; break;
        case EGL_COLOR_BUFFER_TYPE: *value = EGL_RGB_BUFFER; break;
        case EGL_TRANSPARENT_TYPE: *value = EGL_NONE; break;
        case EGL_MAX_PBUFFER_WIDTH: *value = 4096; break;
        case EGL_MAX_PBUFFER_HEIGHT: *value = 4096; break;
        case EGL_MAX_PBUFFER_PIXELS: *value = 4096 * 4096; break;
        case EGL_MIN_SWAP_INTERVAL: *value = 0; break;
        case EGL_MAX_SWAP_INTERVAL: *value = 1; break;
        case EGL_SAMPLES: *value = 0; break;
        case EGL_SAMPLE_BUFFERS: *value = 0; break;
        case EGL_BIND_TO_TEXTURE_RGB: *value = EGL_TRUE; break;
        case EGL_BIND_TO_TEXTURE_RGBA: *value = EGL_TRUE; break;
        case EGL_RECORDABLE_ANDROID: *value = EGL_TRUE; break;
        default: *value = 0; break;
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

static VirtualEglSurface* AllocateSurface(EGLConfig config, EGLint w, EGLint h, NativeWindow* win) {
    auto* surf = static_cast<VirtualEglSurface*>(calloc(1, sizeof(VirtualEglSurface)));
    if (!surf) return nullptr;
    surf->magic = kSurfaceMagic;
    surf->width = (w > 0 && w <= 4096) ? w : static_cast<EGLint>(kDefaultWidth);
    surf->height = (h > 0 && h <= 4096) ? h : static_cast<EGLint>(kDefaultHeight);
    surf->config_id = static_cast<EGLint>(reinterpret_cast<uintptr_t>(config));
    surf->win = win;
    surf->pixels = static_cast<uint32_t*>(calloc(
        static_cast<size_t>(surf->width) * static_cast<size_t>(surf->height), sizeof(uint32_t)
    ));
    return surf;
}

HV_EXPORT EGLSurface eglCreateWindowSurface(
    EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win, const EGLint* attrib_list
) {
    (void)attrib_list;
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_NO_SURFACE;
    }
    if (!IsDisplayInitialized(dpy)) {
        tls_egl_error = EGL_NOT_INITIALIZED;
        return EGL_NO_SURFACE;
    }
    auto* nw = reinterpret_cast<NativeWindow*>(win);
    if (!IsValidNativeWindow(nw) || !nw->query || !nw->dequeueBuffer ||
        !nw->queueBuffer || !nw->cancelBuffer) {
        tls_egl_error = EGL_BAD_NATIVE_WINDOW;
        return EGL_NO_SURFACE;
    }
    EGLint w = static_cast<EGLint>(kDefaultWidth);
    EGLint h = static_cast<EGLint>(kDefaultHeight);
    {
        int qw = 0, qh = 0;
        if (nw->query(nw, 0 /* NATIVE_WINDOW_WIDTH */, &qw) == 0 && qw > 0) w = qw;
        if (nw->query(nw, 1 /* NATIVE_WINDOW_HEIGHT */, &qh) == 0 && qh > 0) h = qh;
    }
    VirtualEglSurface* surf = AllocateSurface(config, w, h, nw);
    if (!surf) {
        tls_egl_error = EGL_BAD_ALLOC;
        return EGL_NO_SURFACE;
    }
    tls_egl_error = EGL_SUCCESS;
    return reinterpret_cast<EGLSurface>(surf);
}

HV_EXPORT EGLSurface eglCreatePlatformWindowSurface(
    EGLDisplay dpy, EGLConfig config, void* native_window, const EGLAttrib* attrib_list
) {
    (void)attrib_list;
    return eglCreateWindowSurface(dpy, config, reinterpret_cast<EGLNativeWindowType>(native_window), nullptr);
}

HV_EXPORT EGLSurface eglCreatePlatformWindowSurfaceEXT(
    EGLDisplay dpy, EGLConfig config, void* native_window, const EGLint* attrib_list
) {
    return eglCreateWindowSurface(dpy, config, reinterpret_cast<EGLNativeWindowType>(native_window), attrib_list);
}

HV_EXPORT EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config, const EGLint* attrib_list) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_NO_SURFACE;
    }
    if (!IsDisplayInitialized(dpy)) {
        tls_egl_error = EGL_NOT_INITIALIZED;
        return EGL_NO_SURFACE;
    }
    EGLint w = 1, h = 1;
    if (attrib_list) {
        for (int i = 0; attrib_list[i] != EGL_NONE; i += 2) {
            if (attrib_list[i] == EGL_WIDTH) w = attrib_list[i + 1];
            else if (attrib_list[i] == EGL_HEIGHT) h = attrib_list[i + 1];
        }
    }
    VirtualEglSurface* surf = AllocateSurface(config, w, h, nullptr);
    if (!surf) {
        tls_egl_error = EGL_BAD_ALLOC;
        return EGL_NO_SURFACE;
    }
    tls_egl_error = EGL_SUCCESS;
    return reinterpret_cast<EGLSurface>(surf);
}

HV_EXPORT EGLSurface eglCreatePixmapSurface(
    EGLDisplay dpy, EGLConfig config, EGLNativePixmapType pixmap, const EGLint* attrib_list
) {
    (void)pixmap;
    return eglCreatePbufferSurface(dpy, config, attrib_list);
}

HV_EXPORT EGLSurface eglCreatePbufferFromClientBuffer(
    EGLDisplay dpy, EGLenum buftype, EGLClientBuffer buffer, EGLConfig config, const EGLint* attrib_list
) {
    (void)buftype;
    (void)buffer;
    return eglCreatePbufferSurface(dpy, config, attrib_list);
}

HV_EXPORT EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface) {
    (void)dpy;
    auto* s = reinterpret_cast<VirtualEglSurface*>(surface);
    if (s && s->magic == kSurfaceMagic) {
        if (tls_draw_surf == s) tls_draw_surf = nullptr;
        if (tls_read_surf == s) tls_read_surf = nullptr;
        s->magic = 0;
        free(s->pixels);
        free(s);
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglQuerySurface(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint* value) {
    (void)dpy;
    if (!value) return EGL_FALSE;
    auto* s = reinterpret_cast<VirtualEglSurface*>(surface);
    EGLint w = static_cast<EGLint>(kDefaultWidth);
    EGLint h = static_cast<EGLint>(kDefaultHeight);
    EGLint cid = 1;
    if (s && s->magic == kSurfaceMagic) {
        w = s->width;
        h = s->height;
        cid = s->config_id;
    }
    switch (attribute) {
        case EGL_WIDTH: *value = w; break;
        case EGL_HEIGHT: *value = h; break;
        case EGL_CONFIG_ID: *value = cid; break;
        case EGL_LARGEST_PBUFFER: *value = EGL_FALSE; break;
        case EGL_TEXTURE_FORMAT: *value = EGL_NO_TEXTURE; break;
        case EGL_TEXTURE_TARGET: *value = EGL_NO_TEXTURE; break;
        case EGL_MIPMAP_TEXTURE: *value = EGL_FALSE; break;
        case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; break;
        case EGL_SWAP_BEHAVIOR: *value = EGL_BUFFER_DESTROYED; break;
        case EGL_FRONT_BUFFER_AUTO_REFRESH_ANDROID: *value = EGL_FALSE; break;
        default: *value = 0; break;
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglBindAPI(EGLenum api) {
    tls_egl_api = api;
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLenum eglQueryAPI(void) {
    return tls_egl_api;
}

HV_EXPORT EGLBoolean eglWaitClient(void) { return EGL_TRUE; }
HV_EXPORT EGLBoolean eglWaitGL(void) { return EGL_TRUE; }
HV_EXPORT EGLBoolean eglWaitNative(EGLint engine) { (void)engine; return EGL_TRUE; }
HV_EXPORT EGLBoolean eglReleaseThread(void) {
    tls_current_ctx = nullptr;
    tls_draw_surf = nullptr;
    tls_read_surf = nullptr;
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglSurfaceAttrib(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint value) {
    (void)dpy; (void)surface; (void)attribute; (void)value;
    return EGL_TRUE;
}
HV_EXPORT EGLBoolean eglBindTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) {
    (void)dpy; (void)surface; (void)buffer;
    return EGL_TRUE;
}
HV_EXPORT EGLBoolean eglReleaseTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) {
    (void)dpy; (void)surface; (void)buffer;
    return EGL_TRUE;
}
HV_EXPORT EGLBoolean eglSwapInterval(EGLDisplay dpy, EGLint interval) {
    (void)dpy; (void)interval;
    return EGL_TRUE;
}

HV_EXPORT EGLContext eglCreateContext(
    EGLDisplay dpy, EGLConfig config, EGLContext share_context, const EGLint* attrib_list
) {
    (void)share_context;
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_NO_CONTEXT;
    }
    if (!IsDisplayInitialized(dpy)) {
        tls_egl_error = EGL_NOT_INITIALIZED;
        return EGL_NO_CONTEXT;
    }
    EGLint ver = 2;
    EGLint minor_ver = 0;
    EGLint prio = EGL_CONTEXT_PRIORITY_MEDIUM_IMG;
    if (attrib_list) {
        for (int i = 0; attrib_list[i] != EGL_NONE; i += 2) {
            if (attrib_list[i] == EGL_CONTEXT_CLIENT_VERSION ||
                attrib_list[i] == EGL_CONTEXT_MAJOR_VERSION_KHR) {
                ver = attrib_list[i + 1];
            } else if (attrib_list[i] == EGL_CONTEXT_MINOR_VERSION_KHR) {
                minor_ver = attrib_list[i + 1];
            } else if (attrib_list[i] == EGL_CONTEXT_PRIORITY_LEVEL_IMG) {
                prio = attrib_list[i + 1];
            }
        }
    }
    auto* ctx = static_cast<VirtualEglContext*>(calloc(1, sizeof(VirtualEglContext)));
    if (!ctx) {
        tls_egl_error = EGL_BAD_ALLOC;
        return EGL_NO_CONTEXT;
    }
    ctx->magic = kContextMagic;
    ctx->client_version = ver;
    ctx->minor_version = minor_ver;
    ctx->priority_level = prio;
    ctx->config_id = config ? static_cast<EGLint>(reinterpret_cast<uintptr_t>(config)) : 1;
    InitGlObjectState(&ctx->state);
    tls_egl_error = EGL_SUCCESS;
    return reinterpret_cast<EGLContext>(ctx);
}

HV_EXPORT EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx) {
    (void)dpy;
    auto* c = reinterpret_cast<VirtualEglContext*>(ctx);
    if (c && c->magic == kContextMagic) {
        c->magic = 0;
        if (tls_current_ctx == c) tls_current_ctx = nullptr;
        FreeGlObjectState(&c->state);
        free(c);
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    auto* ds = reinterpret_cast<VirtualEglSurface*>(draw);
    auto* rs = reinterpret_cast<VirtualEglSurface*>(read);
    auto* c = reinterpret_cast<VirtualEglContext*>(ctx);
    tls_draw_surf = (ds && ds->magic == kSurfaceMagic) ? ds : nullptr;
    tls_read_surf = (rs && rs->magic == kSurfaceMagic) ? rs : nullptr;
    tls_current_ctx = (c && c->magic == kContextMagic) ? c : nullptr;
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLContext eglGetCurrentContext(void) { return reinterpret_cast<EGLContext>(tls_current_ctx); }
HV_EXPORT EGLSurface eglGetCurrentSurface(EGLint readdraw) {
    return (readdraw == EGL_READ)
        ? reinterpret_cast<EGLSurface>(tls_read_surf)
        : reinterpret_cast<EGLSurface>(tls_draw_surf);
}
HV_EXPORT EGLDisplay eglGetCurrentDisplay(void) {
    return tls_current_ctx ? reinterpret_cast<EGLDisplay>(0x1) : EGL_NO_DISPLAY;
}

HV_EXPORT EGLBoolean eglQueryContext(EGLDisplay dpy, EGLContext ctx, EGLint attribute, EGLint* value) {
    (void)dpy;
    if (!value) return EGL_FALSE;
    auto* c = reinterpret_cast<VirtualEglContext*>(ctx);
    switch (attribute) {
        case EGL_CONFIG_ID: *value = (c && c->magic == kContextMagic) ? c->config_id : 1; break;
        case EGL_CONTEXT_CLIENT_TYPE: *value = EGL_OPENGL_ES_API; break;
        case EGL_CONTEXT_CLIENT_VERSION: *value = (c && c->magic == kContextMagic) ? c->client_version : 2; break;
        case EGL_CONTEXT_MINOR_VERSION_KHR: *value = (c && c->magic == kContextMagic) ? c->minor_version : 0; break;
        case EGL_CONTEXT_PRIORITY_LEVEL_IMG: *value = (c && c->magic == kContextMagic) ? c->priority_level : EGL_CONTEXT_PRIORITY_MEDIUM_IMG; break;
        case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; break;
        default: *value = 0; break;
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    if (!IsValidDisplay(dpy)) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    auto* s = reinterpret_cast<VirtualEglSurface*>(surface);
    if (!s || s->magic != kSurfaceMagic) {
        tls_egl_error = EGL_BAD_SURFACE;
        return EGL_FALSE;
    }
    if (s->win) {
        NativeWindow* nw = s->win;
        NativeBuffer* buf = nullptr;
        int fence = -1;
        if (nw->dequeueBuffer(nw, &buf, &fence) != 0 || !buf) {
            if (fence >= 0) close(fence);
            tls_egl_error = EGL_BAD_NATIVE_WINDOW;
            return EGL_FALSE;
        }

        bool ready = true;
        if (fence >= 0) {
            pollfd pfd{fence, POLLIN, 0};
            int rc;
            do { rc = poll(&pfd, 1, 1000); } while (rc < 0 && errno == EINTR);
            ready = rc > 0 && (pfd.revents & POLLIN) != 0;
        }

        bool copied = false;
        const auto* gh = static_cast<const HyperVmGrallocHandle*>(buf->handle);
        if (ready && IsValidGrallocHandle(gh) && (gh->format == 1 || gh->format == 2) &&
            hypervm::HasRgbaLayout(gh->width, gh->height, gh->stride, gh->size_bytes)) {
            struct stat st {};
            if (fstat(gh->fd, &st) == 0 &&
                (!S_ISREG(st.st_mode) || (st.st_size >= 0 &&
                 static_cast<uint64_t>(st.st_size) >= gh->size_bytes))) {
                void* map = mmap(nullptr, gh->size_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, gh->fd, 0);
                if (map != MAP_FAILED) {
                    auto* dst = static_cast<uint32_t*>(map);
                    const uint32_t cw = std::min(static_cast<uint32_t>(s->width), gh->width);
                    const uint32_t ch = std::min(static_cast<uint32_t>(s->height), gh->height);
                    for (uint32_t y = 0; y < ch; ++y) {
                        memcpy(dst + static_cast<size_t>(y) * gh->stride,
                               s->pixels + static_cast<size_t>(y) * s->width, cw * sizeof(uint32_t));
                    }
                    munmap(map, gh->size_bytes);
                    copied = true;
                }
            }
        }
        if (!copied) {
            nw->cancelBuffer(nw, buf, fence);
            tls_egl_error = EGL_BAD_SURFACE;
            return EGL_FALSE;
        }
        if (fence >= 0) close(fence);
        if (nw->queueBuffer(nw, buf, -1) != 0) {
            tls_egl_error = EGL_BAD_NATIVE_WINDOW;
            return EGL_FALSE;
        }
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglSwapBuffersWithDamageKHR(
    EGLDisplay dpy, EGLSurface surface, const EGLint* rects, EGLint n_rects
) {
    (void)rects; (void)n_rects;
    return eglSwapBuffers(dpy, surface);
}

HV_EXPORT EGLBoolean eglCopyBuffers(EGLDisplay dpy, EGLSurface surface, EGLNativePixmapType target) {
    (void)dpy; (void)surface; (void)target;
    return EGL_TRUE;
}

HV_EXPORT EGLImageKHR eglCreateImageKHR(
    EGLDisplay dpy, EGLContext ctx, EGLenum target, EGLClientBuffer buffer, const EGLint* attrib_list
) {
    (void)dpy; (void)ctx; (void)target; (void)buffer; (void)attrib_list;
    return reinterpret_cast<EGLImageKHR>(0x1001);
}

HV_EXPORT EGLBoolean eglDestroyImageKHR(EGLDisplay dpy, EGLImageKHR image) {
    (void)dpy; (void)image;
    return EGL_TRUE;
}

HV_EXPORT EGLSyncKHR eglCreateSyncKHR(EGLDisplay dpy, EGLenum type, const EGLint* attrib_list) {
    (void)dpy; (void)type; (void)attrib_list;
    return reinterpret_cast<EGLSyncKHR>(0x2001);
}

HV_EXPORT EGLBoolean eglDestroySyncKHR(EGLDisplay dpy, EGLSyncKHR sync) {
    (void)dpy; (void)sync;
    return EGL_TRUE;
}

HV_EXPORT EGLint eglClientWaitSyncKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint flags, EGLTimeKHR timeout) {
    (void)dpy; (void)sync; (void)flags; (void)timeout;
    return EGL_CONDITION_SATISFIED_KHR;
}

HV_EXPORT EGLint eglWaitSyncKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint flags) {
    (void)dpy; (void)sync; (void)flags;
    return EGL_TRUE;
}

HV_EXPORT EGLint eglDupNativeFenceFDANDROID(EGLDisplay dpy, EGLSyncKHR sync) {
    (void)dpy; (void)sync;
    return -1;
}

HV_EXPORT EGLBoolean eglSetDamageRegionKHR(EGLDisplay dpy, EGLSurface surface, EGLint* rects, EGLint n_rects) {
    (void)dpy; (void)surface; (void)rects; (void)n_rects;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglGetSyncAttribKHR(EGLDisplay dpy, EGLSyncKHR sync, EGLint attribute, EGLint* value) {
    (void)dpy; (void)sync;
    if (!value) return EGL_FALSE;
    switch (attribute) {
        case EGL_SYNC_TYPE_KHR: *value = EGL_SYNC_FENCE_KHR; break;
        case EGL_SYNC_STATUS_KHR: *value = EGL_SIGNALED_KHR; break;
        case EGL_SYNC_CONDITION_KHR: *value = EGL_SYNC_PRIOR_COMMANDS_COMPLETE_KHR; break;
        default: *value = 0; break;
    }
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglPresentationTimeANDROID(EGLDisplay dpy, EGLSurface surface, EGLnsecsANDROID time) {
    (void)dpy; (void)surface; (void)time;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglGetNextFrameIdANDROID(EGLDisplay dpy, EGLSurface surface, EGLuint64KHR* frameId) {
    (void)dpy; (void)surface;
    if (frameId) *frameId = 1;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglGetCompositorTimingSupportedANDROID(EGLDisplay dpy, EGLSurface surface, EGLint name) {
    (void)dpy; (void)surface; (void)name;
    return EGL_FALSE;
}

HV_EXPORT EGLBoolean eglGetCompositorTimingANDROID(
    EGLDisplay dpy, EGLSurface surface, EGLint numTimestamps, const EGLint* names, EGLnsecsANDROID* values
) {
    (void)dpy; (void)surface; (void)names;
    if (values && numTimestamps > 0) memset(values, 0, static_cast<size_t>(numTimestamps) * sizeof(EGLnsecsANDROID));
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglGetFrameTimestampsSupportedANDROID(EGLDisplay dpy, EGLSurface surface, EGLint timestamp) {
    (void)dpy; (void)surface; (void)timestamp;
    return EGL_FALSE;
}

HV_EXPORT EGLBoolean eglGetFrameTimestampsANDROID(
    EGLDisplay dpy, EGLSurface surface, EGLuint64KHR frameId, EGLint numTimestamps,
    const EGLint* timestamps, EGLnsecsANDROID* values
) {
    (void)dpy; (void)surface; (void)frameId; (void)timestamps;
    if (values && numTimestamps > 0) memset(values, 0, static_cast<size_t>(numTimestamps) * sizeof(EGLnsecsANDROID));
    return EGL_TRUE;
}

HV_EXPORT EGLClientBuffer eglGetNativeClientBufferANDROID(const void* buffer) {
    return const_cast<EGLClientBuffer>(buffer);
}

HV_EXPORT EGLBoolean eglSwapBuffersWithDamageEXT(
    EGLDisplay dpy, EGLSurface surface, const EGLint* rects, EGLint n_rects
) {
    (void)rects; (void)n_rects;
    return eglSwapBuffers(dpy, surface);
}

HV_EXPORT EGLImage eglCreateImage(
    EGLDisplay dpy, EGLContext ctx, EGLenum target, EGLClientBuffer buffer, const EGLAttrib* attrib_list
) {
    (void)dpy; (void)ctx; (void)target; (void)buffer; (void)attrib_list;
    return reinterpret_cast<EGLImage>(0x1001);
}

HV_EXPORT EGLBoolean eglDestroyImage(EGLDisplay dpy, EGLImage image) {
    (void)dpy; (void)image;
    return EGL_TRUE;
}

HV_EXPORT EGLSync eglCreateSync(EGLDisplay dpy, EGLenum type, const EGLAttrib* attrib_list) {
    (void)dpy; (void)type; (void)attrib_list;
    return reinterpret_cast<EGLSync>(0x2001);
}

HV_EXPORT EGLBoolean eglDestroySync(EGLDisplay dpy, EGLSync sync) {
    (void)dpy; (void)sync;
    return EGL_TRUE;
}

HV_EXPORT EGLint eglClientWaitSync(EGLDisplay dpy, EGLSync sync, EGLint flags, EGLTime timeout) {
    (void)dpy; (void)sync; (void)flags; (void)timeout;
    return EGL_CONDITION_SATISFIED;
}

HV_EXPORT EGLBoolean eglWaitSync(EGLDisplay dpy, EGLSync sync, EGLint flags) {
    (void)dpy; (void)sync; (void)flags;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglGetSyncAttrib(EGLDisplay dpy, EGLSync sync, EGLint attribute, EGLAttrib* value) {
    (void)dpy; (void)sync;
    if (!value) return EGL_FALSE;
    switch (attribute) {
        case EGL_SYNC_TYPE: *value = EGL_SYNC_FENCE; break;
        case EGL_SYNC_STATUS: *value = EGL_SIGNALED; break;
        case EGL_SYNC_CONDITION: *value = EGL_SYNC_PRIOR_COMMANDS_COMPLETE; break;
        default: *value = 0; break;
    }
    return EGL_TRUE;
}

HV_EXPORT EGLSurface eglCreatePlatformPixmapSurface(
    EGLDisplay dpy, EGLConfig config, void* native_pixmap, const EGLAttrib* attrib_list
) {
    (void)native_pixmap; (void)attrib_list;
    return eglCreatePbufferSurface(dpy, config, nullptr);
}

HV_EXPORT EGLSurface eglCreatePlatformPixmapSurfaceEXT(
    EGLDisplay dpy, EGLConfig config, void* native_pixmap, const EGLint* attrib_list
) {
    (void)native_pixmap;
    return eglCreatePbufferSurface(dpy, config, attrib_list);
}

HV_EXPORT void eglSetBlobCacheFuncsANDROID(EGLDisplay dpy, void* set_fn, void* get_fn) {
    (void)dpy; (void)set_fn; (void)get_fn;
}

HV_EXPORT EGLuint64KHR eglGetSystemTimeFrequencyNV(void) {
    return 1000000000ull;
}

HV_EXPORT EGLuint64KHR eglGetSystemTimeNV(void) {
    return 0;
}

HV_EXPORT EGLBoolean eglLockSurfaceKHR(EGLDisplay dpy, EGLSurface surface, const EGLint* attrib_list) {
    (void)dpy; (void)surface; (void)attrib_list;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglUnlockSurfaceKHR(EGLDisplay dpy, EGLSurface surface) {
    (void)dpy; (void)surface;
    return EGL_TRUE;
}

/* Declared forward so static dispatch table inside eglGetProcAddress resolves every symbol directly */
static __eglMustCastToProperFunctionPointerType LookupStaticProc(const char* procname);

static void* g_self_driver_handle = nullptr;

static void InitSelfDriverHandle(void) {
    Dl_info info {};
    if (dladdr(reinterpret_cast<const void*>(&eglGetProcAddress), &info) != 0 && info.dli_fname) {
        g_self_driver_handle = dlopen(info.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
    }
    if (!g_self_driver_handle) {
        g_self_driver_handle = dlopen("libGLES_hypervm.so", RTLD_NOLOAD | RTLD_LAZY);
    }
}

static void* ResolveSelfDriverHandle() {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, InitSelfDriverHandle);
    return g_self_driver_handle;
}

HV_EXPORT __eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* procname) {
    if (!procname) return nullptr;
    __eglMustCastToProperFunctionPointerType static_fn = LookupStaticProc(procname);
    if (static_fn) return static_fn;

    void* self_handle = ResolveSelfDriverHandle();
    if (self_handle) {
        void* sym = dlsym(self_handle, procname);
        if (sym) return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(sym);
    }
    void* rtld_sym = dlsym(RTLD_DEFAULT, procname);
    return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(rtld_sym);
}

/* ============================================================================
 * OpenGL ES 1.1 / 2.0 / 3.0 Core & Extension Entrypoints
 * ============================================================================ */

HV_EXPORT GLenum glGetError(void) { return GL_NO_ERROR; }

HV_EXPORT const GLubyte* glGetString(GLenum name) {
    switch (name) {
        case GL_VENDOR: return reinterpret_cast<const GLubyte*>("HyperVM");
        case GL_RENDERER: return reinterpret_cast<const GLubyte*>("HyperVM Virtual GLES (Software)");
        case GL_VERSION: return reinterpret_cast<const GLubyte*>("OpenGL ES 2.0 HyperVM");
        case GL_SHADING_LANGUAGE_VERSION: return reinterpret_cast<const GLubyte*>("OpenGL ES GLSL ES 1.00");
        case GL_EXTENSIONS: return reinterpret_cast<const GLubyte*>(
            "GL_OES_EGL_image GL_OES_EGL_image_external GL_OES_depth24 GL_OES_packed_depth_stencil "
            "GL_OES_rgb8_rgba8 GL_OES_standard_derivatives GL_EXT_texture_format_BGRA8888 "
            "GL_EXT_discard_framebuffer GL_OES_vertex_array_object");
        default: return reinterpret_cast<const GLubyte*>("");
    }
}

HV_EXPORT const GLubyte* glGetStringi(GLenum name, GLuint index) {
    if (name == GL_EXTENSIONS) {
        static const char* kExtList[] = {
            "GL_OES_EGL_image",
            "GL_OES_EGL_image_external",
            "GL_OES_depth24",
            "GL_OES_packed_depth_stencil",
            "GL_OES_rgb8_rgba8",
            "GL_OES_standard_derivatives",
            "GL_EXT_texture_format_BGRA8888",
            "GL_EXT_discard_framebuffer",
            "GL_OES_vertex_array_object",
        };
        if (index < (sizeof(kExtList) / sizeof(kExtList[0]))) {
            return reinterpret_cast<const GLubyte*>(kExtList[index]);
        }
    }
    return reinterpret_cast<const GLubyte*>("");
}

HV_EXPORT void glGetIntegerv(GLenum pname, GLint* data) {
    if (!data) return;
    switch (pname) {
        case GL_MAX_TEXTURE_SIZE: *data = 4096; break;
        case GL_MAX_CUBE_MAP_TEXTURE_SIZE: *data = 4096; break;
        case GL_MAX_3D_TEXTURE_SIZE: *data = 256; break;
        case GL_MAX_ARRAY_TEXTURE_LAYERS: *data = 256; break;
        case GL_MAX_RENDERBUFFER_SIZE: *data = 4096; break;
        case GL_MAX_VIEWPORT_DIMS: data[0] = 4096; data[1] = 4096; break;
        case GL_MAX_ELEMENTS_VERTICES: *data = 65536; break;
        case GL_MAX_ELEMENTS_INDICES: *data = 65536; break;
        case GL_MAX_VERTEX_ATTRIBS: *data = 16; break;
        case GL_MAX_VERTEX_UNIFORM_VECTORS: *data = 256; break;
        case GL_MAX_FRAGMENT_UNIFORM_VECTORS: *data = 256; break;
        case GL_MAX_VERTEX_UNIFORM_COMPONENTS: *data = 1024; break;
        case GL_MAX_FRAGMENT_UNIFORM_COMPONENTS: *data = 1024; break;
        case GL_MAX_VARYING_VECTORS: *data = 16; break;
        case GL_MAX_VARYING_COMPONENTS: *data = 64; break;
        case GL_MAX_TEXTURE_IMAGE_UNITS: *data = 16; break;
        case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS: *data = 16; break;
        case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: *data = 32; break;
        case GL_MAX_COLOR_ATTACHMENTS: *data = 4; break;
        case GL_MAX_DRAW_BUFFERS: *data = 4; break;
        case GL_MAX_SAMPLES: *data = 4; break;
        case GL_SUBPIXEL_BITS: *data = 4; break;
        case GL_NUM_EXTENSIONS: *data = 9; break;
        case GL_IMPLEMENTATION_COLOR_READ_TYPE: *data = GL_UNSIGNED_BYTE; break;
        case GL_IMPLEMENTATION_COLOR_READ_FORMAT: *data = GL_RGBA; break;
        case GL_RED_BITS:
        case GL_GREEN_BITS:
        case GL_BLUE_BITS:
        case GL_ALPHA_BITS: *data = 8; break;
        case GL_DEPTH_BITS: *data = 24; break;
        case GL_STENCIL_BITS: *data = 8; break;
        case GL_MAJOR_VERSION: *data = 2; break;
        case GL_MINOR_VERSION: *data = 0; break;
        case GL_VIEWPORT: {
            const GlObjectState& st = CurrentGlState();
            data[0] = st.vp_x; data[1] = st.vp_y;
            data[2] = st.vp_w; data[3] = st.vp_h;
            break;
        }
        case GL_SCISSOR_BOX: {
            const GlObjectState& st = CurrentGlState();
            data[0] = st.scissor_x; data[1] = st.scissor_y;
            data[2] = st.scissor_w; data[3] = st.scissor_h;
            break;
        }
        case GL_PACK_ALIGNMENT: *data = CurrentGlState().pack_alignment; break;
        case GL_UNPACK_ALIGNMENT: *data = CurrentGlState().unpack_alignment; break;
        case GL_CURRENT_PROGRAM: *data = CurrentGlState().bound_program; break;
        case GL_FRAMEBUFFER_BINDING: *data = CurrentGlState().bound_framebuffer; break;
        case GL_RENDERBUFFER_BINDING: *data = CurrentGlState().bound_renderbuffer; break;
        case GL_ARRAY_BUFFER_BINDING: *data = CurrentGlState().bound_array_buffer; break;
        case GL_ELEMENT_ARRAY_BUFFER_BINDING: *data = CurrentGlState().bound_element_buffer; break;
        case GL_TEXTURE_BINDING_2D: *data = CurrentGlState().bound_texture_2d; break;
        case GL_VERTEX_ARRAY_BINDING: *data = CurrentGlState().bound_vao; break;
        default: *data = 0; break;
    }
}

HV_EXPORT void glGetFloatv(GLenum pname, GLfloat* data) {
    if (!data) return;
    if (pname == GL_ALIASED_LINE_WIDTH_RANGE || pname == GL_ALIASED_POINT_SIZE_RANGE) {
        data[0] = 1.0f; data[1] = 64.0f;
    } else if (pname == GL_COLOR_CLEAR_VALUE) {
        const GlObjectState& st = CurrentGlState();
        data[0] = st.clear_r; data[1] = st.clear_g;
        data[2] = st.clear_b; data[3] = st.clear_a;
    } else {
        GLint iv[4] = {0, 0, 0, 0};
        glGetIntegerv(pname, iv);
        data[0] = static_cast<GLfloat>(iv[0]);
    }
}

HV_EXPORT void glGetBooleanv(GLenum pname, GLboolean* data) {
    if (!data) return;
    if (pname == GL_SHADER_COMPILER) {
        *data = GL_TRUE;
    } else if (pname == GL_COLOR_WRITEMASK) {
        const GlObjectState& st = CurrentGlState();
        data[0] = st.color_mask[0];
        data[1] = st.color_mask[1];
        data[2] = st.color_mask[2];
        data[3] = st.color_mask[3];
    } else if (pname == GL_DEPTH_WRITEMASK) {
        *data = CurrentGlState().depth_mask;
    } else {
        *data = GL_FALSE;
    }
}

HV_EXPORT GLboolean glIsEnabled(GLenum cap) { (void)cap; return GL_FALSE; }
HV_EXPORT void glEnable(GLenum cap) { (void)cap; }
HV_EXPORT void glDisable(GLenum cap) { (void)cap; }
HV_EXPORT void glFinish(void) {}
HV_EXPORT void glFlush(void) {}
HV_EXPORT void glHint(GLenum target, GLenum mode) { (void)target; (void)mode; }
HV_EXPORT void glPixelStorei(GLenum pname, GLint param) {
    GlObjectState& st = CurrentGlState();
    if (pname == GL_PACK_ALIGNMENT && (param == 1 || param == 2 || param == 4 || param == 8)) {
        st.pack_alignment = param;
    } else if (pname == GL_UNPACK_ALIGNMENT && (param == 1 || param == 2 || param == 4 || param == 8)) {
        st.unpack_alignment = param;
    }
}

HV_EXPORT void glViewport(GLint x, GLint y, GLsizei width, GLsizei height) {
    GlObjectState& st = CurrentGlState();
    st.vp_x = x; st.vp_y = y; st.vp_w = width; st.vp_h = height;
}
HV_EXPORT void glScissor(GLint x, GLint y, GLsizei width, GLsizei height) {
    GlObjectState& st = CurrentGlState();
    st.scissor_x = x; st.scissor_y = y; st.scissor_w = width; st.scissor_h = height;
}
HV_EXPORT void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    GlObjectState& st = CurrentGlState();
    st.clear_r = r; st.clear_g = g; st.clear_b = b; st.clear_a = a;
}
HV_EXPORT void glClearDepthf(GLfloat d) { (void)d; }
HV_EXPORT void glClearStencil(GLint s) { (void)s; }
HV_EXPORT void glClear(GLbitfield mask) {
    const GlObjectState& st = CurrentGlState();
    if ((mask & GL_COLOR_BUFFER_BIT) && tls_draw_surf && tls_draw_surf->magic == kSurfaceMagic && tls_draw_surf->pixels) {
        const uint32_t rgba = PackClearRgba(st.clear_r, st.clear_g, st.clear_b, st.clear_a);
        const size_t n = static_cast<size_t>(tls_draw_surf->width) * static_cast<size_t>(tls_draw_surf->height);
        for (size_t i = 0; i < n; ++i) tls_draw_surf->pixels[i] = rgba;
    }
}

HV_EXPORT void glBlendFunc(GLenum sfactor, GLenum dfactor) { (void)sfactor; (void)dfactor; }
HV_EXPORT void glBlendFuncSeparate(GLenum sr, GLenum dr, GLenum sa, GLenum da) { (void)sr; (void)dr; (void)sa; (void)da; }
HV_EXPORT void glBlendEquation(GLenum mode) { (void)mode; }
HV_EXPORT void glBlendEquationSeparate(GLenum mrgb, GLenum ma) { (void)mrgb; (void)ma; }
HV_EXPORT void glBlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { (void)r; (void)g; (void)b; (void)a; }
HV_EXPORT void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
    GlObjectState& st = CurrentGlState();
    st.color_mask[0] = r; st.color_mask[1] = g; st.color_mask[2] = b; st.color_mask[3] = a;
}
HV_EXPORT void glDepthMask(GLboolean flag) { CurrentGlState().depth_mask = flag; }
HV_EXPORT void glDepthFunc(GLenum func) { (void)func; }
HV_EXPORT void glDepthRangef(GLfloat n, GLfloat f) { (void)n; (void)f; }
HV_EXPORT void glCullFace(GLenum mode) { (void)mode; }
HV_EXPORT void glFrontFace(GLenum mode) { (void)mode; }
HV_EXPORT void glLineWidth(GLfloat width) { (void)width; }
HV_EXPORT void glPolygonOffset(GLfloat factor, GLfloat units) { (void)factor; (void)units; }
HV_EXPORT void glStencilFunc(GLenum func, GLint ref, GLuint mask) { (void)func; (void)ref; (void)mask; }
HV_EXPORT void glStencilFuncSeparate(GLenum face, GLenum func, GLint ref, GLuint mask) { (void)face; (void)func; (void)ref; (void)mask; }
HV_EXPORT void glStencilMask(GLuint mask) { (void)mask; }
HV_EXPORT void glStencilMaskSeparate(GLenum face, GLuint mask) { (void)face; (void)mask; }
HV_EXPORT void glStencilOp(GLenum fail, GLenum zfail, GLenum zpass) { (void)fail; (void)zfail; (void)zpass; }
HV_EXPORT void glStencilOpSeparate(GLenum face, GLenum sfail, GLenum dpfail, GLenum dppass) { (void)face; (void)sfail; (void)dpfail; (void)dppass; }

/* Shaders & Programs */
HV_EXPORT GLuint glCreateShader(GLenum type) { (void)type; return __sync_add_and_fetch(&g_next_gl_id, 1); }
HV_EXPORT void glDeleteShader(GLuint shader) { (void)shader; }
HV_EXPORT GLboolean glIsShader(GLuint shader) { return shader > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glShaderSource(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length) {
    (void)shader; (void)count; (void)string; (void)length;
}
HV_EXPORT void glCompileShader(GLuint shader) { (void)shader; }
HV_EXPORT void glGetShaderiv(GLuint shader, GLenum pname, GLint* params) {
    (void)shader;
    if (!params) return;
    if (pname == GL_COMPILE_STATUS || pname == GL_DELETE_STATUS) *params = GL_TRUE;
    else *params = 0;
}
HV_EXPORT void glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* infoLog) {
    (void)shader;
    if (length) *length = 0;
    if (infoLog && bufSize > 0) infoLog[0] = '\0';
}
HV_EXPORT void glGetShaderSource(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* source) {
    (void)shader;
    if (length) *length = 0;
    if (source && bufSize > 0) source[0] = '\0';
}
HV_EXPORT void glGetPointerv(GLenum pname, void** params) {
    (void)pname;
    if (params) *params = nullptr;
}
HV_EXPORT GLuint glCreateProgram(void) { return __sync_add_and_fetch(&g_next_gl_id, 1); }
HV_EXPORT void glDeleteProgram(GLuint program) { (void)program; }
HV_EXPORT GLboolean glIsProgram(GLuint program) { return program > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glAttachShader(GLuint program, GLuint shader) { (void)program; (void)shader; }
HV_EXPORT void glDetachShader(GLuint program, GLuint shader) { (void)program; (void)shader; }
HV_EXPORT void glLinkProgram(GLuint program) { (void)program; }
HV_EXPORT void glValidateProgram(GLuint program) { (void)program; }
HV_EXPORT void glUseProgram(GLuint program) { CurrentGlState().bound_program = static_cast<int>(program); }
HV_EXPORT void glGetProgramiv(GLuint program, GLenum pname, GLint* params) {
    (void)program;
    if (!params) return;
    if (pname == GL_LINK_STATUS || pname == GL_VALIDATE_STATUS) *params = GL_TRUE;
    else *params = 0;
}
HV_EXPORT void glGetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei* length, GLchar* infoLog) {
    (void)program;
    if (length) *length = 0;
    if (infoLog && bufSize > 0) infoLog[0] = '\0';
}
HV_EXPORT void glBindAttribLocation(GLuint program, GLuint index, const GLchar* name) { (void)program; (void)index; (void)name; }
HV_EXPORT GLint glGetAttribLocation(GLuint program, const GLchar* name) { (void)program; (void)name; return 0; }
HV_EXPORT GLint glGetUniformLocation(GLuint program, const GLchar* name) { (void)program; (void)name; return 0; }
HV_EXPORT void glGetActiveAttrib(GLuint program, GLuint index, GLsizei bufSize, GLsizei* length, GLint* size, GLenum* type, GLchar* name) {
    (void)program; (void)index;
    if (length) *length = 0;
    if (size) *size = 1;
    if (type) *type = GL_FLOAT_VEC4;
    if (name && bufSize > 0) name[0] = '\0';
}
HV_EXPORT void glGetActiveUniform(GLuint program, GLuint index, GLsizei bufSize, GLsizei* length, GLint* size, GLenum* type, GLchar* name) {
    (void)program; (void)index;
    if (length) *length = 0;
    if (size) *size = 1;
    if (type) *type = GL_FLOAT_MAT4;
    if (name && bufSize > 0) name[0] = '\0';
}

/* Uniforms & Vertex Attributes */
HV_EXPORT void glUniform1i(GLint loc, GLint v0) { (void)loc; (void)v0; }
HV_EXPORT void glUniform2i(GLint loc, GLint v0, GLint v1) { (void)loc; (void)v0; (void)v1; }
HV_EXPORT void glUniform3i(GLint loc, GLint v0, GLint v1, GLint v2) { (void)loc; (void)v0; (void)v1; (void)v2; }
HV_EXPORT void glUniform4i(GLint loc, GLint v0, GLint v1, GLint v2, GLint v3) { (void)loc; (void)v0; (void)v1; (void)v2; (void)v3; }
HV_EXPORT void glUniform1f(GLint loc, GLfloat v0) { (void)loc; (void)v0; }
HV_EXPORT void glUniform2f(GLint loc, GLfloat v0, GLfloat v1) { (void)loc; (void)v0; (void)v1; }
HV_EXPORT void glUniform3f(GLint loc, GLfloat v0, GLfloat v1, GLfloat v2) { (void)loc; (void)v0; (void)v1; (void)v2; }
HV_EXPORT void glUniform4f(GLint loc, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) { (void)loc; (void)v0; (void)v1; (void)v2; (void)v3; }
HV_EXPORT void glUniform1fv(GLint loc, GLsizei count, const GLfloat* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniform2fv(GLint loc, GLsizei count, const GLfloat* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniform3fv(GLint loc, GLsizei count, const GLfloat* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniform4fv(GLint loc, GLsizei count, const GLfloat* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniform1iv(GLint loc, GLsizei count, const GLint* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniform2iv(GLint loc, GLsizei count, const GLint* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniform3iv(GLint loc, GLsizei count, const GLint* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniform4iv(GLint loc, GLsizei count, const GLint* val) { (void)loc; (void)count; (void)val; }
HV_EXPORT void glUniformMatrix2fv(GLint loc, GLsizei count, GLboolean transpose, const GLfloat* val) { (void)loc; (void)count; (void)transpose; (void)val; }
HV_EXPORT void glUniformMatrix3fv(GLint loc, GLsizei count, GLboolean transpose, const GLfloat* val) { (void)loc; (void)count; (void)transpose; (void)val; }
HV_EXPORT void glUniformMatrix4fv(GLint loc, GLsizei count, GLboolean transpose, const GLfloat* val) { (void)loc; (void)count; (void)transpose; (void)val; }

HV_EXPORT void glEnableVertexAttribArray(GLuint index) { (void)index; }
HV_EXPORT void glDisableVertexAttribArray(GLuint index) { (void)index; }
HV_EXPORT void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* ptr) {
    (void)index; (void)size; (void)type; (void)normalized; (void)stride; (void)ptr;
}
HV_EXPORT void glVertexAttrib4f(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) { (void)index; (void)x; (void)y; (void)z; (void)w; }

/* Buffers, Textures, Framebuffers, Renderbuffers */
static void GenSequentialIds(GLsizei n, GLuint* ids) {
    if (!ids || n <= 0) return;
    for (GLsizei i = 0; i < n; ++i) {
        ids[i] = __sync_add_and_fetch(&g_next_gl_id, 1);
    }
}

HV_EXPORT void glGenBuffers(GLsizei n, GLuint* buffers) { GenSequentialIds(n, buffers); }
HV_EXPORT void glDeleteBuffers(GLsizei n, const GLuint* buffers) { (void)n; (void)buffers; }
HV_EXPORT void glBindBuffer(GLenum target, GLuint buffer) {
    GlObjectState& st = CurrentGlState();
    if (target == GL_ARRAY_BUFFER) st.bound_array_buffer = static_cast<int>(buffer);
    else st.bound_element_buffer = static_cast<int>(buffer);
}
HV_EXPORT void glBufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage) {
    (void)data; (void)usage;
    GlObjectState& st = CurrentGlState();
    MappedBufferSlot* slot = FindOrAllocMapSlot(st, target);
    if (slot) slot->buf_size = size;
}
HV_EXPORT void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data) { (void)target; (void)offset; (void)size; (void)data; }

HV_EXPORT void glGenTextures(GLsizei n, GLuint* textures) { GenSequentialIds(n, textures); }
HV_EXPORT void glDeleteTextures(GLsizei n, const GLuint* textures) { (void)n; (void)textures; }
HV_EXPORT void glActiveTexture(GLenum texture) { (void)texture; }
HV_EXPORT void glBindTexture(GLenum target, GLuint texture) {
    (void)target;
    CurrentGlState().bound_texture_2d = static_cast<int>(texture);
}
HV_EXPORT void glTexParameteri(GLenum target, GLenum pname, GLint param) { (void)target; (void)pname; (void)param; }
HV_EXPORT void glTexParameterf(GLenum target, GLenum pname, GLfloat param) { (void)target; (void)pname; (void)param; }
HV_EXPORT void glTexParameteriv(GLenum target, GLenum pname, const GLint* params) { (void)target; (void)pname; (void)params; }
HV_EXPORT void glTexParameterfv(GLenum target, GLenum pname, const GLfloat* params) { (void)target; (void)pname; (void)params; }
HV_EXPORT void glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
                              GLint border, GLenum format, GLenum type, const void* pixels) {
    (void)target; (void)level; (void)internalformat; (void)width; (void)height;
    (void)border; (void)format; (void)type; (void)pixels;
}
HV_EXPORT void glTexSubImage2D(GLenum target, GLint level, GLint xoff, GLint yoff, GLsizei width, GLsizei height,
                                 GLenum format, GLenum type, const void* pixels) {
    (void)target; (void)level; (void)xoff; (void)yoff; (void)width; (void)height;
    (void)format; (void)type; (void)pixels;
}
HV_EXPORT void glCopyTexImage2D(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei w, GLsizei h, GLint border) {
    (void)target; (void)level; (void)internalformat; (void)x; (void)y; (void)w; (void)h; (void)border;
}
HV_EXPORT void glCopyTexSubImage2D(GLenum target, GLint level, GLint xoff, GLint yoff, GLint x, GLint y, GLsizei w, GLsizei h) {
    (void)target; (void)level; (void)xoff; (void)yoff; (void)x; (void)y; (void)w; (void)h;
}
HV_EXPORT void glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei w, GLsizei h, GLint border, GLsizei imageSize, const void* data) {
    (void)target; (void)level; (void)internalformat; (void)w; (void)h; (void)border; (void)imageSize; (void)data;
}
HV_EXPORT void glGenerateMipmap(GLenum target) { (void)target; }
HV_EXPORT void glEGLImageTargetTexture2DOES(GLenum target, GLeglImageOES image) { (void)target; (void)image; }
HV_EXPORT void glEGLImageTargetRenderbufferStorageOES(GLenum target, GLeglImageOES image) { (void)target; (void)image; }

HV_EXPORT void glGenFramebuffers(GLsizei n, GLuint* framebuffers) { GenSequentialIds(n, framebuffers); }
HV_EXPORT void glDeleteFramebuffers(GLsizei n, const GLuint* framebuffers) { (void)n; (void)framebuffers; }
HV_EXPORT void glBindFramebuffer(GLenum target, GLuint framebuffer) {
    (void)target;
    CurrentGlState().bound_framebuffer = static_cast<int>(framebuffer);
}
HV_EXPORT void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) {
    (void)target; (void)attachment; (void)textarget; (void)texture; (void)level;
}
HV_EXPORT void glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer) {
    (void)target; (void)attachment; (void)renderbuffertarget; (void)renderbuffer;
}
HV_EXPORT GLenum glCheckFramebufferStatus(GLenum target) { (void)target; return GL_FRAMEBUFFER_COMPLETE; }

HV_EXPORT void glGenRenderbuffers(GLsizei n, GLuint* renderbuffers) { GenSequentialIds(n, renderbuffers); }
HV_EXPORT void glDeleteRenderbuffers(GLsizei n, const GLuint* renderbuffers) { (void)n; (void)renderbuffers; }
HV_EXPORT void glBindRenderbuffer(GLenum target, GLuint renderbuffer) {
    (void)target;
    CurrentGlState().bound_renderbuffer = static_cast<int>(renderbuffer);
}
HV_EXPORT void glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height) {
    (void)target; (void)internalformat; (void)width; (void)height;
}

HV_EXPORT void glDrawArrays(GLenum mode, GLint first, GLsizei count) { (void)mode; (void)first; (void)count; }
HV_EXPORT void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices) { (void)mode; (void)count; (void)type; (void)indices; }
HV_EXPORT void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels) {
    (void)x; (void)y; (void)format; (void)type;
    if (pixels && width > 0 && height > 0) {
        memset(pixels, 0, static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    }
}

/* GLES 1.1 Fixed-Function Compatibility */
HV_EXPORT void glMatrixMode(GLenum mode) { (void)mode; }
HV_EXPORT void glLoadIdentity(void) {}
HV_EXPORT void glLoadMatrixf(const GLfloat* m) { (void)m; }
HV_EXPORT void glMultMatrixf(const GLfloat* m) { (void)m; }
HV_EXPORT void glPushMatrix(void) {}
HV_EXPORT void glPopMatrix(void) {}
HV_EXPORT void glOrthof(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) { (void)l; (void)r; (void)b; (void)t; (void)n; (void)f; }
HV_EXPORT void glFrustumf(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) { (void)l; (void)r; (void)b; (void)t; (void)n; (void)f; }
HV_EXPORT void glScalef(GLfloat x, GLfloat y, GLfloat z) { (void)x; (void)y; (void)z; }
HV_EXPORT void glTranslatef(GLfloat x, GLfloat y, GLfloat z) { (void)x; (void)y; (void)z; }
HV_EXPORT void glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z) { (void)angle; (void)x; (void)y; (void)z; }
HV_EXPORT void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { (void)r; (void)g; (void)b; (void)a; }
HV_EXPORT void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) { (void)r; (void)g; (void)b; (void)a; }
HV_EXPORT void glEnableClientState(GLenum array) { (void)array; }
HV_EXPORT void glDisableClientState(GLenum array) { (void)array; }
HV_EXPORT void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void* ptr) { (void)size; (void)type; (void)stride; (void)ptr; }
HV_EXPORT void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void* ptr) { (void)size; (void)type; (void)stride; (void)ptr; }
HV_EXPORT void glColorPointer(GLint size, GLenum type, GLsizei stride, const void* ptr) { (void)size; (void)type; (void)stride; (void)ptr; }
HV_EXPORT void glNormalPointer(GLenum type, GLsizei stride, const void* ptr) { (void)type; (void)stride; (void)ptr; }
HV_EXPORT void glClientActiveTexture(GLenum texture) { (void)texture; }
HV_EXPORT void glTexEnvf(GLenum target, GLenum pname, GLfloat param) { (void)target; (void)pname; (void)param; }
HV_EXPORT void glTexEnvi(GLenum target, GLenum pname, GLint param) { (void)target; (void)pname; (void)param; }
HV_EXPORT void glAlphaFunc(GLenum func, GLfloat ref) { (void)func; (void)ref; }
HV_EXPORT void glShadeModel(GLenum mode) { (void)mode; }

/* Minimal GLES 3.0 stubs for Android 11/12L RenderEngine/HWUI */
HV_EXPORT void glGenVertexArrays(GLsizei n, GLuint* arrays) { GenSequentialIds(n, arrays); }
HV_EXPORT void glDeleteVertexArrays(GLsizei n, const GLuint* arrays) { (void)n; (void)arrays; }
HV_EXPORT void glBindVertexArray(GLuint array) { CurrentGlState().bound_vao = static_cast<int>(array); }
HV_EXPORT void glDrawBuffers(GLsizei n, const GLenum* bufs) { (void)n; (void)bufs; }
HV_EXPORT void glReadBuffer(GLenum src) { (void)src; }
HV_EXPORT void glBlitFramebuffer(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter) {
    (void)sx0; (void)sy0; (void)sx1; (void)sy1; (void)dx0; (void)dy0; (void)dx1; (void)dy1; (void)mask; (void)filter;
}
static void* AllocMapBufferForTarget(GLenum target, GLsizeiptr length) {
    GlObjectState& st = CurrentGlState();
    MappedBufferSlot* slot = FindOrAllocMapSlot(st, target);
    if (!slot) return nullptr;
    size_t want = 4096u;
    if (length > 0) {
        want = static_cast<size_t>(length);
    } else if (slot->buf_size > 0) {
        want = static_cast<size_t>(slot->buf_size);
    }
    if (want > (64ull * 1024ull * 1024ull)) want = 64ull * 1024ull * 1024ull;
    if (!slot->ptr || slot->cap < want) {
        void* np = realloc(slot->ptr, want);
        if (!np) return nullptr;
        if (want > slot->cap) {
            memset(static_cast<uint8_t*>(np) + slot->cap, 0, want - slot->cap);
        }
        slot->ptr = np;
        slot->cap = want;
    }
    return slot->ptr;
}
HV_EXPORT void* glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    (void)offset; (void)access;
    return AllocMapBufferForTarget(target, length > 0 ? length : 4096);
}
HV_EXPORT GLboolean glUnmapBuffer(GLenum target) {
    GlObjectState& st = CurrentGlState();
    MappedBufferSlot* slot = FindOrAllocMapSlot(st, target);
    if (slot && slot->ptr) {
        free(slot->ptr);
        slot->ptr = nullptr;
        slot->cap = 0;
    }
    return GL_TRUE;
}

/* Missing OpenGL ES 2.0/3.0 symbols required by Android 9 SurfaceFlinger RenderEngine & SkiaGL */
HV_EXPORT void glGetShaderPrecisionFormat(GLenum shadertype, GLenum precisiontype, GLint* range, GLint* precision) {
    (void)shadertype; (void)precisiontype;
    if (range) { range[0] = 127; range[1] = 127; }
    if (precision) *precision = 23;
}
HV_EXPORT void glReleaseShaderCompiler(void) {}
HV_EXPORT void glShaderBinary(GLsizei count, const GLuint* shaders, GLenum binaryformat, const void* binary, GLsizei length) {
    (void)count; (void)shaders; (void)binaryformat; (void)binary; (void)length;
}
HV_EXPORT void glGetAttachedShaders(GLuint program, GLsizei maxCount, GLsizei* count, GLuint* shaders) {
    (void)program; (void)maxCount; (void)shaders;
    if (count) *count = 0;
}
HV_EXPORT void glGetBufferParameteriv(GLenum target, GLenum pname, GLint* params) {
    (void)target; (void)pname;
    if (params) *params = 0;
}
HV_EXPORT void glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint* params) {
    (void)target; (void)attachment; (void)pname;
    if (params) *params = 0;
}
HV_EXPORT void glGetRenderbufferParameteriv(GLenum target, GLenum pname, GLint* params) {
    (void)target; (void)pname;
    if (params) *params = 0;
}
HV_EXPORT void glGetTexParameterfv(GLenum target, GLenum pname, GLfloat* params) {
    (void)target; (void)pname;
    if (params) *params = 0.0f;
}
HV_EXPORT void glGetTexParameteriv(GLenum target, GLenum pname, GLint* params) {
    (void)target; (void)pname;
    if (params) *params = 0;
}
HV_EXPORT void glGetUniformfv(GLuint program, GLint location, GLfloat* params) {
    (void)program; (void)location;
    if (params) *params = 0.0f;
}
HV_EXPORT void glGetUniformiv(GLuint program, GLint location, GLint* params) {
    (void)program; (void)location;
    if (params) *params = 0;
}
HV_EXPORT void glGetVertexAttribfv(GLuint index, GLenum pname, GLfloat* params) {
    (void)index; (void)pname;
    if (params) *params = 0.0f;
}
HV_EXPORT void glGetVertexAttribiv(GLuint index, GLenum pname, GLint* params) {
    (void)index; (void)pname;
    if (params) *params = 0;
}
HV_EXPORT void glGetVertexAttribPointerv(GLuint index, GLenum pname, void** pointer) {
    (void)index; (void)pname;
    if (pointer) *pointer = nullptr;
}
HV_EXPORT GLboolean glIsBuffer(GLuint buffer) { return buffer > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT GLboolean glIsFramebuffer(GLuint framebuffer) { return framebuffer > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT GLboolean glIsRenderbuffer(GLuint renderbuffer) { return renderbuffer > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT GLboolean glIsTexture(GLuint texture) { return texture > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glSampleCoverage(GLfloat value, GLboolean invert) { (void)value; (void)invert; }
HV_EXPORT void glVertexAttrib1f(GLuint index, GLfloat x) { (void)index; (void)x; }
HV_EXPORT void glVertexAttrib2f(GLuint index, GLfloat x, GLfloat y) { (void)index; (void)x; (void)y; }
HV_EXPORT void glVertexAttrib3f(GLuint index, GLfloat x, GLfloat y, GLfloat z) { (void)index; (void)x; (void)y; (void)z; }
HV_EXPORT void glVertexAttrib1fv(GLuint index, const GLfloat* v) { (void)index; (void)v; }
HV_EXPORT void glVertexAttrib2fv(GLuint index, const GLfloat* v) { (void)index; (void)v; }
HV_EXPORT void glVertexAttrib3fv(GLuint index, const GLfloat* v) { (void)index; (void)v; }
HV_EXPORT void glVertexAttrib4fv(GLuint index, const GLfloat* v) { (void)index; (void)v; }
HV_EXPORT void glRenderbufferStorageMultisample(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height) {
    (void)target; (void)samples; (void)internalformat; (void)width; (void)height;
}
HV_EXPORT void glInvalidateFramebuffer(GLenum target, GLsizei numAttachments, const GLenum* attachments) {
    (void)target; (void)numAttachments; (void)attachments;
}
HV_EXPORT void glDiscardFramebufferEXT(GLenum target, GLsizei numAttachments, const GLenum* attachments) {
    (void)target; (void)numAttachments; (void)attachments;
}
HV_EXPORT void glGetInteger64v(GLenum pname, GLint64* data) {
    GLint iv[4] = {0, 0, 0, 0};
    glGetIntegerv(pname, iv);
    if (data) *data = static_cast<GLint64>(iv[0]);
}
HV_EXPORT GLsync glFenceSync(GLenum condition, GLbitfield flags) {
    (void)condition; (void)flags;
    return reinterpret_cast<GLsync>(0x3001);
}
HV_EXPORT void glDeleteSync(GLsync sync) { (void)sync; }
HV_EXPORT GLenum glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) {
    (void)sync; (void)flags; (void)timeout;
    return GL_ALREADY_SIGNALED;
}
HV_EXPORT void glWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) { (void)sync; (void)flags; (void)timeout; }
HV_EXPORT GLboolean glIsSync(GLsync sync) { return sync ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glGetSynciv(GLsync sync, GLenum pname, GLsizei bufSize, GLsizei* length, GLint* values) {
    (void)sync; (void)pname; (void)bufSize;
    if (length) *length = 1;
    if (values) *values = GL_SIGNALED;
}
HV_EXPORT void glGenSamplers(GLsizei count, GLuint* samplers) { GenSequentialIds(count, samplers); }
HV_EXPORT void glDeleteSamplers(GLsizei count, const GLuint* samplers) { (void)count; (void)samplers; }
HV_EXPORT void glBindSampler(GLuint unit, GLuint sampler) { (void)unit; (void)sampler; }
HV_EXPORT void glSamplerParameteri(GLuint sampler, GLenum pname, GLint param) { (void)sampler; (void)pname; (void)param; }
HV_EXPORT void glSamplerParameterf(GLuint sampler, GLenum pname, GLfloat param) { (void)sampler; (void)pname; (void)param; }
HV_EXPORT void glGenQueries(GLsizei n, GLuint* ids) { GenSequentialIds(n, ids); }
HV_EXPORT void glDeleteQueries(GLsizei n, const GLuint* ids) { (void)n; (void)ids; }
HV_EXPORT void glBeginQuery(GLenum target, GLuint id) { (void)target; (void)id; }
HV_EXPORT void glEndQuery(GLenum target) { (void)target; }
HV_EXPORT void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint* params) { (void)id; (void)pname; if (params) *params = 0; }
HV_EXPORT GLboolean glIsQuery(GLuint id) { return id > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glGetQueryiv(GLenum target, GLenum pname, GLint* params) { (void)target; (void)pname; if (params) *params = 0; }
HV_EXPORT GLboolean glIsSampler(GLuint sampler) { return sampler > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glSamplerParameteriv(GLuint sampler, GLenum pname, const GLint* param) { (void)sampler; (void)pname; (void)param; }
HV_EXPORT void glSamplerParameterfv(GLuint sampler, GLenum pname, const GLfloat* param) { (void)sampler; (void)pname; (void)param; }
HV_EXPORT void glGetSamplerParameteriv(GLuint sampler, GLenum pname, GLint* params) { (void)sampler; (void)pname; if (params) *params = 0; }
HV_EXPORT void glGetSamplerParameterfv(GLuint sampler, GLenum pname, GLfloat* params) { (void)sampler; (void)pname; if (params) *params = 0.0f; }

/* Additional GLES 3.0 & OES/EXT/KHR/IMG/APPLE entrypoints */
HV_EXPORT void glDrawRangeElements(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type, const void* indices) {
    (void)mode; (void)start; (void)end; (void)count; (void)type; (void)indices;
}
HV_EXPORT void glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instancecount) {
    (void)mode; (void)first; (void)count; (void)instancecount;
}
HV_EXPORT void glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void* indices, GLsizei instancecount) {
    (void)mode; (void)count; (void)type; (void)indices; (void)instancecount;
}
HV_EXPORT void glTexImage3D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth,
                              GLint border, GLenum format, GLenum type, const void* pixels) {
    (void)target; (void)level; (void)internalformat; (void)width; (void)height; (void)depth;
    (void)border; (void)format; (void)type; (void)pixels;
}
HV_EXPORT void glTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset,
                                 GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const void* pixels) {
    (void)target; (void)level; (void)xoffset; (void)yoffset; (void)zoffset;
    (void)width; (void)height; (void)depth; (void)format; (void)type; (void)pixels;
}
HV_EXPORT void glCopyTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset,
                                     GLint x, GLint y, GLsizei width, GLsizei height) {
    (void)target; (void)level; (void)xoffset; (void)yoffset; (void)zoffset; (void)x; (void)y; (void)width; (void)height;
}
HV_EXPORT void glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                                           GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void* data) {
    (void)target; (void)level; (void)xoffset; (void)yoffset; (void)width; (void)height; (void)format; (void)imageSize; (void)data;
}
HV_EXPORT void glCompressedTexImage3D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height,
                                        GLsizei depth, GLint border, GLsizei imageSize, const void* data) {
    (void)target; (void)level; (void)internalformat; (void)width; (void)height; (void)depth;
    (void)border; (void)imageSize; (void)data;
}
HV_EXPORT void glCompressedTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset,
                                           GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLsizei imageSize, const void* data) {
    (void)target; (void)level; (void)xoffset; (void)yoffset; (void)zoffset; (void)width; (void)height;
    (void)depth; (void)format; (void)imageSize; (void)data;
}
HV_EXPORT void glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) {
    (void)target; (void)levels; (void)internalformat; (void)width; (void)height;
}
HV_EXPORT void glTexStorage3D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth) {
    (void)target; (void)levels; (void)internalformat; (void)width; (void)height; (void)depth;
}
HV_EXPORT void glTexStorage2DEXT(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) {
    (void)target; (void)levels; (void)internalformat; (void)width; (void)height;
}
HV_EXPORT void glTexStorage3DEXT(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth) {
    (void)target; (void)levels; (void)internalformat; (void)width; (void)height; (void)depth;
}
HV_EXPORT void glFramebufferTextureLayer(GLenum target, GLenum attachment, GLuint texture, GLint level, GLint layer) {
    (void)target; (void)attachment; (void)texture; (void)level; (void)layer;
}
HV_EXPORT void glInvalidateSubFramebuffer(GLenum target, GLsizei numAttachments, const GLenum* attachments,
                                          GLint x, GLint y, GLsizei width, GLsizei height) {
    (void)target; (void)numAttachments; (void)attachments; (void)x; (void)y; (void)width; (void)height;
}
HV_EXPORT void glFlushMappedBufferRange(GLenum target, GLintptr offset, GLsizeiptr length) {
    (void)target; (void)offset; (void)length;
}
HV_EXPORT void glCopyBufferSubData(GLenum readTarget, GLenum writeTarget, GLintptr readOffset, GLintptr writeOffset, GLsizeiptr size) {
    (void)readTarget; (void)writeTarget; (void)readOffset; (void)writeOffset; (void)size;
}
HV_EXPORT void glGetBufferPointerv(GLenum target, GLenum pname, void** params) {
    (void)pname;
    if (!params) return;
    GlObjectState& st = CurrentGlState();
    MappedBufferSlot* slot = FindOrAllocMapSlot(st, target);
    *params = slot ? slot->ptr : nullptr;
}
HV_EXPORT void* glMapBufferOES(GLenum target, GLenum access) {
    (void)access;
    return AllocMapBufferForTarget(target, 65536);
}
HV_EXPORT GLboolean glUnmapBufferOES(GLenum target) { return glUnmapBuffer(target); }
HV_EXPORT void glGetBufferPointervOES(GLenum target, GLenum pname, void** params) {
    glGetBufferPointerv(target, pname, params);
}
HV_EXPORT GLboolean glIsVertexArray(GLuint array) { return array > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glGenVertexArraysOES(GLsizei n, GLuint* arrays) { GenSequentialIds(n, arrays); }
HV_EXPORT void glDeleteVertexArraysOES(GLsizei n, const GLuint* arrays) { (void)n; (void)arrays; }
HV_EXPORT void glBindVertexArrayOES(GLuint array) { CurrentGlState().bound_vao = static_cast<int>(array); }
HV_EXPORT GLboolean glIsVertexArrayOES(GLuint array) { return array > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glVertexAttribDivisor(GLuint index, GLuint divisor) { (void)index; (void)divisor; }
HV_EXPORT void glVertexAttribIPointer(GLuint index, GLint size, GLenum type, GLsizei stride, const void* pointer) {
    (void)index; (void)size; (void)type; (void)stride; (void)pointer;
}
HV_EXPORT void glVertexAttribI4i(GLuint index, GLint x, GLint y, GLint z, GLint w) { (void)index; (void)x; (void)y; (void)z; (void)w; }
HV_EXPORT void glVertexAttribI4ui(GLuint index, GLuint x, GLuint y, GLuint z, GLuint w) { (void)index; (void)x; (void)y; (void)z; (void)w; }
HV_EXPORT void glVertexAttribI4iv(GLuint index, const GLint* v) { (void)index; (void)v; }
HV_EXPORT void glVertexAttribI4uiv(GLuint index, const GLuint* v) { (void)index; (void)v; }
HV_EXPORT void glGetVertexAttribIiv(GLuint index, GLenum pname, GLint* params) { (void)index; (void)pname; if (params) *params = 0; }
HV_EXPORT void glGetVertexAttribIuiv(GLuint index, GLenum pname, GLuint* params) { (void)index; (void)pname; if (params) *params = 0; }
HV_EXPORT void glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size) {
    (void)target; (void)index; (void)buffer; (void)offset; (void)size;
}
HV_EXPORT void glBindBufferBase(GLenum target, GLuint index, GLuint buffer) { (void)target; (void)index; (void)buffer; }
HV_EXPORT void glGetUniformIndices(GLuint program, GLsizei uniformCount, const GLchar* const* uniformNames, GLuint* uniformIndices) {
    (void)program; (void)uniformNames;
    if (uniformIndices && uniformCount > 0) memset(uniformIndices, 0, static_cast<size_t>(uniformCount) * sizeof(GLuint));
}
HV_EXPORT void glGetActiveUniformsiv(GLuint program, GLsizei uniformCount, const GLuint* uniformIndices, GLenum pname, GLint* params) {
    (void)program; (void)uniformIndices; (void)pname;
    if (params && uniformCount > 0) memset(params, 0, static_cast<size_t>(uniformCount) * sizeof(GLint));
}
HV_EXPORT GLuint glGetUniformBlockIndex(GLuint program, const GLchar* uniformBlockName) { (void)program; (void)uniformBlockName; return 0; }
HV_EXPORT void glGetActiveUniformBlockiv(GLuint program, GLuint uniformBlockIndex, GLenum pname, GLint* params) {
    (void)program; (void)uniformBlockIndex; (void)pname; if (params) *params = 0;
}
HV_EXPORT void glGetActiveUniformBlockName(GLuint program, GLuint uniformBlockIndex, GLsizei bufSize, GLsizei* length, GLchar* uniformBlockName) {
    (void)program; (void)uniformBlockIndex;
    if (length) *length = 0;
    if (uniformBlockName && bufSize > 0) uniformBlockName[0] = '\0';
}
HV_EXPORT void glUniformBlockBinding(GLuint program, GLuint uniformBlockIndex, GLuint uniformBlockBinding) {
    (void)program; (void)uniformBlockIndex; (void)uniformBlockBinding;
}
HV_EXPORT void glUniform1ui(GLint location, GLuint v0) { (void)location; (void)v0; }
HV_EXPORT void glUniform2ui(GLint location, GLuint v0, GLuint v1) { (void)location; (void)v0; (void)v1; }
HV_EXPORT void glUniform3ui(GLint location, GLuint v0, GLuint v1, GLuint v2) { (void)location; (void)v0; (void)v1; (void)v2; }
HV_EXPORT void glUniform4ui(GLint location, GLuint v0, GLuint v1, GLuint v2, GLuint v3) { (void)location; (void)v0; (void)v1; (void)v2; (void)v3; }
HV_EXPORT void glUniform1uiv(GLint location, GLsizei count, const GLuint* value) { (void)location; (void)count; (void)value; }
HV_EXPORT void glUniform2uiv(GLint location, GLsizei count, const GLuint* value) { (void)location; (void)count; (void)value; }
HV_EXPORT void glUniform3uiv(GLint location, GLsizei count, const GLuint* value) { (void)location; (void)count; (void)value; }
HV_EXPORT void glUniform4uiv(GLint location, GLsizei count, const GLuint* value) { (void)location; (void)count; (void)value; }
HV_EXPORT void glGetUniformuiv(GLuint program, GLint location, GLuint* params) { (void)program; (void)location; if (params) *params = 0; }
HV_EXPORT void glUniformMatrix2x3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    (void)location; (void)count; (void)transpose; (void)value;
}
HV_EXPORT void glUniformMatrix3x2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    (void)location; (void)count; (void)transpose; (void)value;
}
HV_EXPORT void glUniformMatrix2x4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    (void)location; (void)count; (void)transpose; (void)value;
}
HV_EXPORT void glUniformMatrix4x2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    (void)location; (void)count; (void)transpose; (void)value;
}
HV_EXPORT void glUniformMatrix3x4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    (void)location; (void)count; (void)transpose; (void)value;
}
HV_EXPORT void glUniformMatrix4x3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    (void)location; (void)count; (void)transpose; (void)value;
}
HV_EXPORT void glClearBufferiv(GLenum buffer, GLint drawbuffer, const GLint* value) { (void)buffer; (void)drawbuffer; (void)value; }
HV_EXPORT void glClearBufferuiv(GLenum buffer, GLint drawbuffer, const GLuint* value) { (void)buffer; (void)drawbuffer; (void)value; }
HV_EXPORT void glClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat* value) { (void)buffer; (void)drawbuffer; (void)value; }
HV_EXPORT void glClearBufferfi(GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil) {
    (void)buffer; (void)drawbuffer; (void)depth; (void)stencil;
}
HV_EXPORT void glGetIntegeri_v(GLenum target, GLuint index, GLint* data) { (void)target; (void)index; if (data) *data = 0; }
HV_EXPORT void glGetInteger64i_v(GLenum target, GLuint index, GLint64* data) { (void)target; (void)index; if (data) *data = 0; }
HV_EXPORT void glGetBufferParameteri64v(GLenum target, GLenum pname, GLint64* params) { (void)target; (void)pname; if (params) *params = 0; }
HV_EXPORT void glGetInternalformativ(GLenum target, GLenum internalformat, GLenum pname, GLsizei bufSize, GLint* params) {
    (void)target; (void)internalformat; (void)pname;
    if (params && bufSize > 0) *params = 0;
}
HV_EXPORT GLint glGetFragDataLocation(GLuint program, const GLchar* name) { (void)program; (void)name; return 0; }
HV_EXPORT void glGetProgramBinary(GLuint program, GLsizei bufSize, GLsizei* length, GLenum* binaryFormat, void* binary) {
    (void)program; (void)bufSize; (void)binary;
    if (length) *length = 0;
    if (binaryFormat) *binaryFormat = 0;
}
HV_EXPORT void glProgramBinary(GLuint program, GLenum binaryFormat, const void* binary, GLsizei length) {
    (void)program; (void)binaryFormat; (void)binary; (void)length;
}
HV_EXPORT void glProgramParameteri(GLuint program, GLenum pname, GLint value) { (void)program; (void)pname; (void)value; }
HV_EXPORT void glGetProgramBinaryOES(GLuint program, GLsizei bufSize, GLsizei* length, GLenum* binaryFormat, void* binary) {
    glGetProgramBinary(program, bufSize, length, binaryFormat, binary);
}
HV_EXPORT void glProgramBinaryOES(GLuint program, GLenum binaryFormat, const void* binary, GLint length) {
    (void)program; (void)binaryFormat; (void)binary; (void)length;
}
HV_EXPORT void glGenTransformFeedbacks(GLsizei n, GLuint* ids) { GenSequentialIds(n, ids); }
HV_EXPORT void glDeleteTransformFeedbacks(GLsizei n, const GLuint* ids) { (void)n; (void)ids; }
HV_EXPORT void glBindTransformFeedback(GLenum target, GLuint id) { (void)target; (void)id; }
HV_EXPORT GLboolean glIsTransformFeedback(GLuint id) { return id > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glBeginTransformFeedback(GLenum primitiveMode) { (void)primitiveMode; }
HV_EXPORT void glEndTransformFeedback(void) {}
HV_EXPORT void glPauseTransformFeedback(void) {}
HV_EXPORT void glResumeTransformFeedback(void) {}
HV_EXPORT void glTransformFeedbackVaryings(GLuint program, GLsizei count, const GLchar* const* varyings, GLenum bufferMode) {
    (void)program; (void)count; (void)varyings; (void)bufferMode;
}
HV_EXPORT void glGetTransformFeedbackVarying(GLuint program, GLuint index, GLsizei bufSize, GLsizei* length, GLsizei* size, GLenum* type, GLchar* name) {
    (void)program; (void)index;
    if (length) *length = 0;
    if (size) *size = 1;
    if (type) *type = GL_FLOAT;
    if (name && bufSize > 0) name[0] = '\0';
}
HV_EXPORT void glDebugMessageControlKHR(GLenum source, GLenum type, GLenum severity, GLsizei count, const GLuint* ids, GLboolean enabled) {
    (void)source; (void)type; (void)severity; (void)count; (void)ids; (void)enabled;
}
HV_EXPORT void glDebugMessageInsertKHR(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* buf) {
    (void)source; (void)type; (void)id; (void)severity; (void)length; (void)buf;
}
HV_EXPORT void glDebugMessageCallbackKHR(void* callback, const void* userParam) { (void)callback; (void)userParam; }
HV_EXPORT GLuint glGetDebugMessageLogKHR(GLuint count, GLsizei bufSize, GLenum* sources, GLenum* types, GLuint* ids,
                                         GLenum* severities, GLsizei* lengths, GLchar* messageLog) {
    (void)count; (void)bufSize; (void)sources; (void)types; (void)ids; (void)severities; (void)lengths; (void)messageLog;
    return 0;
}
HV_EXPORT void glPushDebugGroupKHR(GLenum source, GLuint id, GLsizei length, const GLchar* message) {
    (void)source; (void)id; (void)length; (void)message;
}
HV_EXPORT void glPopDebugGroupKHR(void) {}
HV_EXPORT void glObjectLabelKHR(GLenum identifier, GLuint name, GLsizei length, const GLchar* label) {
    (void)identifier; (void)name; (void)length; (void)label;
}
HV_EXPORT void glGetObjectLabelKHR(GLenum identifier, GLuint name, GLsizei bufSize, GLsizei* length, GLchar* label) {
    (void)identifier; (void)name;
    if (length) *length = 0;
    if (label && bufSize > 0) label[0] = '\0';
}
HV_EXPORT void glInsertEventMarkerEXT(GLsizei length, const GLchar* marker) { (void)length; (void)marker; }
HV_EXPORT void glPushGroupMarkerEXT(GLsizei length, const GLchar* marker) { (void)length; (void)marker; }
HV_EXPORT void glPopGroupMarkerEXT(void) {}
HV_EXPORT void glMultiDrawArraysEXT(GLenum mode, const GLint* first, const GLsizei* count, GLsizei primcount) {
    (void)mode; (void)first; (void)count; (void)primcount;
}
HV_EXPORT void glMultiDrawElementsEXT(GLenum mode, const GLsizei* count, GLenum type, const void* const* indices, GLsizei primcount) {
    (void)mode; (void)count; (void)type; (void)indices; (void)primcount;
}
HV_EXPORT void glRenderbufferStorageMultisampleEXT(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height) {
    (void)target; (void)samples; (void)internalformat; (void)width; (void)height;
}
HV_EXPORT void glFramebufferTexture2DMultisampleEXT(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level, GLsizei samples) {
    (void)target; (void)attachment; (void)textarget; (void)texture; (void)level; (void)samples;
}
HV_EXPORT void glRenderbufferStorageMultisampleIMG(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height) {
    (void)target; (void)samples; (void)internalformat; (void)width; (void)height;
}
HV_EXPORT void glFramebufferTexture2DMultisampleIMG(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level, GLsizei samples) {
    (void)target; (void)attachment; (void)textarget; (void)texture; (void)level; (void)samples;
}
HV_EXPORT void glReadnPixelsEXT(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, GLsizei bufSize, void* data) {
    (void)bufSize;
    glReadPixels(x, y, width, height, format, type, data);
}
HV_EXPORT GLenum glGetGraphicsResetStatusEXT(void) { return GL_NO_ERROR; }
HV_EXPORT GLsync glFenceSyncAPPLE(GLenum condition, GLbitfield flags) { return glFenceSync(condition, flags); }
HV_EXPORT void glDeleteSyncAPPLE(GLsync sync) { glDeleteSync(sync); }
HV_EXPORT GLenum glClientWaitSyncAPPLE(GLsync sync, GLbitfield flags, GLuint64 timeout) { return glClientWaitSync(sync, flags, timeout); }
HV_EXPORT void glWaitSyncAPPLE(GLsync sync, GLbitfield flags, GLuint64 timeout) { glWaitSync(sync, flags, timeout); }
HV_EXPORT GLboolean glIsSyncAPPLE(GLsync sync) { return glIsSync(sync); }
HV_EXPORT void glGetSyncivAPPLE(GLsync sync, GLenum pname, GLsizei bufSize, GLsizei* length, GLint* values) {
    glGetSynciv(sync, pname, bufSize, length, values);
}

/* Complete static dispatch table eliminating RTLD_NOLOAD / namespace lookup failures */
struct ProcEntry {
    const char* name;
    void* fn;
};

#define HV_PROC(sym) { #sym, reinterpret_cast<void*>(&sym) }

static __eglMustCastToProperFunctionPointerType LookupStaticProc(const char* procname) {
    static const ProcEntry kProcTable[] = {
        /* EGL 1.4 / 1.5 & extensions */
        HV_PROC(eglGetError),
        HV_PROC(eglGetDisplay),
        HV_PROC(eglGetPlatformDisplay),
        HV_PROC(eglGetPlatformDisplayEXT),
        HV_PROC(eglInitialize),
        HV_PROC(eglTerminate),
        HV_PROC(eglQueryString),
        HV_PROC(eglGetConfigs),
        HV_PROC(eglChooseConfig),
        HV_PROC(eglGetConfigAttrib),
        HV_PROC(eglCreateWindowSurface),
        HV_PROC(eglCreatePlatformWindowSurface),
        HV_PROC(eglCreatePlatformWindowSurfaceEXT),
        HV_PROC(eglCreatePbufferSurface),
        HV_PROC(eglCreatePixmapSurface),
        HV_PROC(eglCreatePlatformPixmapSurface),
        HV_PROC(eglCreatePlatformPixmapSurfaceEXT),
        HV_PROC(eglCreatePbufferFromClientBuffer),
        HV_PROC(eglDestroySurface),
        HV_PROC(eglQuerySurface),
        HV_PROC(eglBindAPI),
        HV_PROC(eglQueryAPI),
        HV_PROC(eglWaitClient),
        HV_PROC(eglWaitGL),
        HV_PROC(eglWaitNative),
        HV_PROC(eglReleaseThread),
        HV_PROC(eglSurfaceAttrib),
        HV_PROC(eglBindTexImage),
        HV_PROC(eglReleaseTexImage),
        HV_PROC(eglSwapInterval),
        HV_PROC(eglCreateContext),
        HV_PROC(eglDestroyContext),
        HV_PROC(eglMakeCurrent),
        HV_PROC(eglGetCurrentContext),
        HV_PROC(eglGetCurrentSurface),
        HV_PROC(eglGetCurrentDisplay),
        HV_PROC(eglQueryContext),
        HV_PROC(eglSwapBuffers),
        HV_PROC(eglSwapBuffersWithDamageKHR),
        HV_PROC(eglSwapBuffersWithDamageEXT),
        HV_PROC(eglCopyBuffers),
        HV_PROC(eglGetProcAddress),
        HV_PROC(eglCreateImage),
        HV_PROC(eglDestroyImage),
        HV_PROC(eglCreateImageKHR),
        HV_PROC(eglDestroyImageKHR),
        HV_PROC(eglCreateSync),
        HV_PROC(eglDestroySync),
        HV_PROC(eglClientWaitSync),
        HV_PROC(eglWaitSync),
        HV_PROC(eglGetSyncAttrib),
        HV_PROC(eglCreateSyncKHR),
        HV_PROC(eglDestroySyncKHR),
        HV_PROC(eglClientWaitSyncKHR),
        HV_PROC(eglWaitSyncKHR),
        HV_PROC(eglGetSyncAttribKHR),
        HV_PROC(eglDupNativeFenceFDANDROID),
        HV_PROC(eglPresentationTimeANDROID),
        HV_PROC(eglGetNextFrameIdANDROID),
        HV_PROC(eglGetCompositorTimingSupportedANDROID),
        HV_PROC(eglGetCompositorTimingANDROID),
        HV_PROC(eglGetFrameTimestampsSupportedANDROID),
        HV_PROC(eglGetFrameTimestampsANDROID),
        HV_PROC(eglGetNativeClientBufferANDROID),
        HV_PROC(eglSetDamageRegionKHR),
        HV_PROC(eglSetBlobCacheFuncsANDROID),
        HV_PROC(eglGetSystemTimeFrequencyNV),
        HV_PROC(eglGetSystemTimeNV),
        HV_PROC(eglLockSurfaceKHR),
        HV_PROC(eglUnlockSurfaceKHR),
        /* GLES 1.1 / 2.0 / 3.0 & OES / EXT / KHR / IMG / APPLE */
        HV_PROC(glGetError),
        HV_PROC(glGetString),
        HV_PROC(glGetStringi),
        HV_PROC(glGetIntegerv),
        HV_PROC(glGetInteger64v),
        HV_PROC(glGetIntegeri_v),
        HV_PROC(glGetInteger64i_v),
        HV_PROC(glGetFloatv),
        HV_PROC(glGetBooleanv),
        HV_PROC(glIsEnabled),
        HV_PROC(glEnable),
        HV_PROC(glDisable),
        HV_PROC(glFinish),
        HV_PROC(glFlush),
        HV_PROC(glHint),
        HV_PROC(glPixelStorei),
        HV_PROC(glViewport),
        HV_PROC(glScissor),
        HV_PROC(glClearColor),
        HV_PROC(glClearDepthf),
        HV_PROC(glClearStencil),
        HV_PROC(glClear),
        HV_PROC(glClearBufferiv),
        HV_PROC(glClearBufferuiv),
        HV_PROC(glClearBufferfv),
        HV_PROC(glClearBufferfi),
        HV_PROC(glBlendFunc),
        HV_PROC(glBlendFuncSeparate),
        HV_PROC(glBlendEquation),
        HV_PROC(glBlendEquationSeparate),
        HV_PROC(glBlendColor),
        HV_PROC(glColorMask),
        HV_PROC(glDepthMask),
        HV_PROC(glDepthFunc),
        HV_PROC(glDepthRangef),
        HV_PROC(glCullFace),
        HV_PROC(glFrontFace),
        HV_PROC(glLineWidth),
        HV_PROC(glPolygonOffset),
        HV_PROC(glSampleCoverage),
        HV_PROC(glStencilFunc),
        HV_PROC(glStencilFuncSeparate),
        HV_PROC(glStencilMask),
        HV_PROC(glStencilMaskSeparate),
        HV_PROC(glStencilOp),
        HV_PROC(glStencilOpSeparate),
        HV_PROC(glCreateShader),
        HV_PROC(glDeleteShader),
        HV_PROC(glIsShader),
        HV_PROC(glShaderSource),
        HV_PROC(glCompileShader),
        HV_PROC(glReleaseShaderCompiler),
        HV_PROC(glShaderBinary),
        HV_PROC(glGetShaderiv),
        HV_PROC(glGetShaderInfoLog),
        HV_PROC(glGetShaderSource),
        HV_PROC(glGetPointerv),
        HV_PROC(glGetShaderPrecisionFormat),
        HV_PROC(glGetAttachedShaders),
        HV_PROC(glCreateProgram),
        HV_PROC(glDeleteProgram),
        HV_PROC(glIsProgram),
        HV_PROC(glAttachShader),
        HV_PROC(glDetachShader),
        HV_PROC(glLinkProgram),
        HV_PROC(glValidateProgram),
        HV_PROC(glUseProgram),
        HV_PROC(glGetProgramiv),
        HV_PROC(glGetProgramInfoLog),
        HV_PROC(glGetProgramBinary),
        HV_PROC(glProgramBinary),
        HV_PROC(glProgramParameteri),
        HV_PROC(glGetProgramBinaryOES),
        HV_PROC(glProgramBinaryOES),
        HV_PROC(glBindAttribLocation),
        HV_PROC(glGetAttribLocation),
        HV_PROC(glGetUniformLocation),
        HV_PROC(glGetFragDataLocation),
        HV_PROC(glGetActiveAttrib),
        HV_PROC(glGetActiveUniform),
        HV_PROC(glGetUniformfv),
        HV_PROC(glGetUniformiv),
        HV_PROC(glGetUniformuiv),
        HV_PROC(glGetUniformIndices),
        HV_PROC(glGetActiveUniformsiv),
        HV_PROC(glGetUniformBlockIndex),
        HV_PROC(glGetActiveUniformBlockiv),
        HV_PROC(glGetActiveUniformBlockName),
        HV_PROC(glUniformBlockBinding),
        HV_PROC(glUniform1i),
        HV_PROC(glUniform2i),
        HV_PROC(glUniform3i),
        HV_PROC(glUniform4i),
        HV_PROC(glUniform1ui),
        HV_PROC(glUniform2ui),
        HV_PROC(glUniform3ui),
        HV_PROC(glUniform4ui),
        HV_PROC(glUniform1f),
        HV_PROC(glUniform2f),
        HV_PROC(glUniform3f),
        HV_PROC(glUniform4f),
        HV_PROC(glUniform1fv),
        HV_PROC(glUniform2fv),
        HV_PROC(glUniform3fv),
        HV_PROC(glUniform4fv),
        HV_PROC(glUniform1iv),
        HV_PROC(glUniform2iv),
        HV_PROC(glUniform3iv),
        HV_PROC(glUniform4iv),
        HV_PROC(glUniform1uiv),
        HV_PROC(glUniform2uiv),
        HV_PROC(glUniform3uiv),
        HV_PROC(glUniform4uiv),
        HV_PROC(glUniformMatrix2fv),
        HV_PROC(glUniformMatrix3fv),
        HV_PROC(glUniformMatrix4fv),
        HV_PROC(glUniformMatrix2x3fv),
        HV_PROC(glUniformMatrix3x2fv),
        HV_PROC(glUniformMatrix2x4fv),
        HV_PROC(glUniformMatrix4x2fv),
        HV_PROC(glUniformMatrix3x4fv),
        HV_PROC(glUniformMatrix4x3fv),
        HV_PROC(glEnableVertexAttribArray),
        HV_PROC(glDisableVertexAttribArray),
        HV_PROC(glVertexAttribPointer),
        HV_PROC(glVertexAttribIPointer),
        HV_PROC(glVertexAttribDivisor),
        HV_PROC(glVertexAttrib1f),
        HV_PROC(glVertexAttrib2f),
        HV_PROC(glVertexAttrib3f),
        HV_PROC(glVertexAttrib4f),
        HV_PROC(glVertexAttrib1fv),
        HV_PROC(glVertexAttrib2fv),
        HV_PROC(glVertexAttrib3fv),
        HV_PROC(glVertexAttrib4fv),
        HV_PROC(glVertexAttribI4i),
        HV_PROC(glVertexAttribI4ui),
        HV_PROC(glVertexAttribI4iv),
        HV_PROC(glVertexAttribI4uiv),
        HV_PROC(glGetVertexAttribfv),
        HV_PROC(glGetVertexAttribiv),
        HV_PROC(glGetVertexAttribIiv),
        HV_PROC(glGetVertexAttribIuiv),
        HV_PROC(glGetVertexAttribPointerv),
        HV_PROC(glGenBuffers),
        HV_PROC(glDeleteBuffers),
        HV_PROC(glIsBuffer),
        HV_PROC(glBindBuffer),
        HV_PROC(glBindBufferRange),
        HV_PROC(glBindBufferBase),
        HV_PROC(glBufferData),
        HV_PROC(glBufferSubData),
        HV_PROC(glCopyBufferSubData),
        HV_PROC(glGetBufferParameteriv),
        HV_PROC(glGetBufferParameteri64v),
        HV_PROC(glGetBufferPointerv),
        HV_PROC(glMapBufferRange),
        HV_PROC(glFlushMappedBufferRange),
        HV_PROC(glUnmapBuffer),
        HV_PROC(glMapBufferOES),
        HV_PROC(glUnmapBufferOES),
        HV_PROC(glGetBufferPointervOES),
        HV_PROC(glGenTextures),
        HV_PROC(glDeleteTextures),
        HV_PROC(glIsTexture),
        HV_PROC(glActiveTexture),
        HV_PROC(glBindTexture),
        HV_PROC(glTexParameteri),
        HV_PROC(glTexParameterf),
        HV_PROC(glTexParameteriv),
        HV_PROC(glTexParameterfv),
        HV_PROC(glGetTexParameterfv),
        HV_PROC(glGetTexParameteriv),
        HV_PROC(glTexImage2D),
        HV_PROC(glTexSubImage2D),
        HV_PROC(glCopyTexImage2D),
        HV_PROC(glCopyTexSubImage2D),
        HV_PROC(glCompressedTexImage2D),
        HV_PROC(glCompressedTexSubImage2D),
        HV_PROC(glTexImage3D),
        HV_PROC(glTexSubImage3D),
        HV_PROC(glCopyTexSubImage3D),
        HV_PROC(glCompressedTexImage3D),
        HV_PROC(glCompressedTexSubImage3D),
        HV_PROC(glTexStorage2D),
        HV_PROC(glTexStorage3D),
        HV_PROC(glTexStorage2DEXT),
        HV_PROC(glTexStorage3DEXT),
        HV_PROC(glGenerateMipmap),
        HV_PROC(glEGLImageTargetTexture2DOES),
        HV_PROC(glEGLImageTargetRenderbufferStorageOES),
        HV_PROC(glGenFramebuffers),
        HV_PROC(glDeleteFramebuffers),
        HV_PROC(glIsFramebuffer),
        HV_PROC(glBindFramebuffer),
        HV_PROC(glFramebufferTexture2D),
        HV_PROC(glFramebufferTextureLayer),
        HV_PROC(glFramebufferRenderbuffer),
        HV_PROC(glCheckFramebufferStatus),
        HV_PROC(glGetFramebufferAttachmentParameteriv),
        HV_PROC(glBlitFramebuffer),
        HV_PROC(glInvalidateFramebuffer),
        HV_PROC(glInvalidateSubFramebuffer),
        HV_PROC(glDiscardFramebufferEXT),
        HV_PROC(glGenRenderbuffers),
        HV_PROC(glDeleteRenderbuffers),
        HV_PROC(glIsRenderbuffer),
        HV_PROC(glBindRenderbuffer),
        HV_PROC(glRenderbufferStorage),
        HV_PROC(glRenderbufferStorageMultisample),
        HV_PROC(glRenderbufferStorageMultisampleEXT),
        HV_PROC(glFramebufferTexture2DMultisampleEXT),
        HV_PROC(glRenderbufferStorageMultisampleIMG),
        HV_PROC(glFramebufferTexture2DMultisampleIMG),
        HV_PROC(glGetRenderbufferParameteriv),
        HV_PROC(glGetInternalformativ),
        HV_PROC(glDrawArrays),
        HV_PROC(glDrawElements),
        HV_PROC(glDrawRangeElements),
        HV_PROC(glDrawArraysInstanced),
        HV_PROC(glDrawElementsInstanced),
        HV_PROC(glMultiDrawArraysEXT),
        HV_PROC(glMultiDrawElementsEXT),
        HV_PROC(glReadPixels),
        HV_PROC(glReadnPixelsEXT),
        HV_PROC(glGetGraphicsResetStatusEXT),
        HV_PROC(glGenVertexArrays),
        HV_PROC(glDeleteVertexArrays),
        HV_PROC(glBindVertexArray),
        HV_PROC(glIsVertexArray),
        HV_PROC(glGenVertexArraysOES),
        HV_PROC(glDeleteVertexArraysOES),
        HV_PROC(glBindVertexArrayOES),
        HV_PROC(glIsVertexArrayOES),
        HV_PROC(glDrawBuffers),
        HV_PROC(glReadBuffer),
        HV_PROC(glFenceSync),
        HV_PROC(glDeleteSync),
        HV_PROC(glClientWaitSync),
        HV_PROC(glWaitSync),
        HV_PROC(glIsSync),
        HV_PROC(glGetSynciv),
        HV_PROC(glFenceSyncAPPLE),
        HV_PROC(glDeleteSyncAPPLE),
        HV_PROC(glClientWaitSyncAPPLE),
        HV_PROC(glWaitSyncAPPLE),
        HV_PROC(glIsSyncAPPLE),
        HV_PROC(glGetSyncivAPPLE),
        HV_PROC(glGenSamplers),
        HV_PROC(glDeleteSamplers),
        HV_PROC(glIsSampler),
        HV_PROC(glBindSampler),
        HV_PROC(glSamplerParameteri),
        HV_PROC(glSamplerParameterf),
        HV_PROC(glSamplerParameteriv),
        HV_PROC(glSamplerParameterfv),
        HV_PROC(glGetSamplerParameteriv),
        HV_PROC(glGetSamplerParameterfv),
        HV_PROC(glGenQueries),
        HV_PROC(glDeleteQueries),
        HV_PROC(glIsQuery),
        HV_PROC(glBeginQuery),
        HV_PROC(glEndQuery),
        HV_PROC(glGetQueryiv),
        HV_PROC(glGetQueryObjectuiv),
        HV_PROC(glGenTransformFeedbacks),
        HV_PROC(glDeleteTransformFeedbacks),
        HV_PROC(glBindTransformFeedback),
        HV_PROC(glIsTransformFeedback),
        HV_PROC(glBeginTransformFeedback),
        HV_PROC(glEndTransformFeedback),
        HV_PROC(glPauseTransformFeedback),
        HV_PROC(glResumeTransformFeedback),
        HV_PROC(glTransformFeedbackVaryings),
        HV_PROC(glGetTransformFeedbackVarying),
        HV_PROC(glDebugMessageControlKHR),
        HV_PROC(glDebugMessageInsertKHR),
        HV_PROC(glDebugMessageCallbackKHR),
        HV_PROC(glGetDebugMessageLogKHR),
        HV_PROC(glPushDebugGroupKHR),
        HV_PROC(glPopDebugGroupKHR),
        HV_PROC(glObjectLabelKHR),
        HV_PROC(glGetObjectLabelKHR),
        HV_PROC(glInsertEventMarkerEXT),
        HV_PROC(glPushGroupMarkerEXT),
        HV_PROC(glPopGroupMarkerEXT),
        HV_PROC(glMatrixMode),
        HV_PROC(glLoadIdentity),
        HV_PROC(glLoadMatrixf),
        HV_PROC(glMultMatrixf),
        HV_PROC(glPushMatrix),
        HV_PROC(glPopMatrix),
        HV_PROC(glOrthof),
        HV_PROC(glFrustumf),
        HV_PROC(glScalef),
        HV_PROC(glTranslatef),
        HV_PROC(glRotatef),
        HV_PROC(glColor4f),
        HV_PROC(glColor4ub),
        HV_PROC(glEnableClientState),
        HV_PROC(glDisableClientState),
        HV_PROC(glVertexPointer),
        HV_PROC(glTexCoordPointer),
        HV_PROC(glColorPointer),
        HV_PROC(glNormalPointer),
        HV_PROC(glClientActiveTexture),
        HV_PROC(glTexEnvf),
        HV_PROC(glTexEnvi),
        HV_PROC(glAlphaFunc),
        HV_PROC(glShadeModel),
    };
    const size_t n = sizeof(kProcTable) / sizeof(kProcTable[0]);
    for (size_t i = 0; i < n; ++i) {
        if (strcmp(procname, kProcTable[i].name) == 0) {
            return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(kProcTable[i].fn);
        }
    }
    return nullptr;
}

#undef HV_PROC

} // extern "C"
