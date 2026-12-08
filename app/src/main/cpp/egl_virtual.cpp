#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES/gl.h>
#include <GLES/glext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <GLES3/gl3.h>

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/*
 * HyperVM Virtual Software EGL 1.4 / OpenGL ES 1.1 & 2.0/3.0 Driver (libGLES_hypervm.so).
 * Ensures SurfaceFlinger, RenderEngine, HWUI/SkiaGL, and Zygote always find a compliant
 * OpenGL ES implementation on any Android 9/11/12L GSI without host GPU driver dependencies.
 * Links only libc/libdl/libm (no libc++_shared/liblog runtime dependency).
 */

namespace {

constexpr uint32_t kNativeWindowMagic = 0x5f77696e; /* '_win' */
constexpr uint32_t kDefaultWidth = 720;
constexpr uint32_t kDefaultHeight = 1440;

struct NativeBase {
    int magic;
    int version;
    int reserved[4];
    void (*incRef)(NativeBase* base);
    void (*decRef)(NativeBase* base);
};

struct NativeBuffer {
    NativeBase common;
    int width;
    int height;
    int stride;
    int format;
    int usage;
    const void* handle;
    void* reserved[2];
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

struct HyperVmGrallocHandle {
    int version;
    int numFds;
    int numInts;
    int fd;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t format;
    uint64_t size_bytes;
    void* mapped_ptr;
};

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

struct VirtualEglContext {
    uint32_t magic;
    EGLint client_version;
    EGLint config_id;
};

constexpr uint32_t kSurfaceMagic = 0x48565346; /* 'HVSF' */
constexpr uint32_t kContextMagic = 0x48564358; /* 'HVCX' */

struct GlObjectState {
    uint32_t next_id;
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
    GLenum last_error;
};

pthread_mutex_t g_egl_mutex = PTHREAD_MUTEX_INITIALIZER;
bool g_initialized = false;
__thread EGLint tls_egl_error = EGL_SUCCESS;
__thread EGLenum tls_egl_api = EGL_OPENGL_ES_API;
__thread VirtualEglContext* tls_current_ctx = nullptr;
__thread VirtualEglSurface* tls_draw_surf = nullptr;
__thread VirtualEglSurface* tls_read_surf = nullptr;

GlObjectState g_gl_state = {
    100, 0, 0, 0, 0, 0, 0, 0,
    0.0f, 0.0f, 0.0f, 1.0f,
    0, 0, static_cast<GLsizei>(kDefaultWidth), static_cast<GLsizei>(kDefaultHeight),
    GL_NO_ERROR
};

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

HV_EXPORT EGLBoolean eglInitialize(EGLDisplay dpy, EGLint* major, EGLint* minor) {
    if (!dpy) {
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
    if (!dpy) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_FALSE;
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT const char* eglQueryString(EGLDisplay dpy, EGLint name) {
    (void)dpy;
    tls_egl_error = EGL_SUCCESS;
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
                   "EGL_ANDROID_image_native_buffer EGL_ANDROID_recordable "
                   "EGL_ANDROID_native_fence_sync EGL_KHR_surfaceless_context "
                   "EGL_KHR_create_context EGL_KHR_swap_buffers_with_damage";
        default:
            tls_egl_error = EGL_BAD_PARAMETER;
            return nullptr;
    }
}

HV_EXPORT EGLBoolean eglGetConfigs(EGLDisplay dpy, EGLConfig* configs, EGLint config_size, EGLint* num_config) {
    if (!dpy || !num_config) {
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

HV_EXPORT EGLBoolean eglChooseConfig(
    EGLDisplay dpy, const EGLint* attrib_list, EGLConfig* configs, EGLint config_size, EGLint* num_config
) {
    (void)attrib_list;
    return eglGetConfigs(dpy, configs, config_size, num_config);
}

HV_EXPORT EGLBoolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attribute, EGLint* value) {
    if (!dpy || !value) {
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
    if (!dpy) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_NO_SURFACE;
    }
    auto* nw = reinterpret_cast<NativeWindow*>(win);
    EGLint w = static_cast<EGLint>(kDefaultWidth);
    EGLint h = static_cast<EGLint>(kDefaultHeight);
    if (IsValidNativeWindow(nw) && nw->query) {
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
    if (!dpy) {
        tls_egl_error = EGL_BAD_DISPLAY;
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
    if (!dpy) {
        tls_egl_error = EGL_BAD_DISPLAY;
        return EGL_NO_CONTEXT;
    }
    EGLint ver = 2;
    if (attrib_list) {
        for (int i = 0; attrib_list[i] != EGL_NONE; i += 2) {
            if (attrib_list[i] == EGL_CONTEXT_CLIENT_VERSION) {
                ver = attrib_list[i + 1];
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
    ctx->config_id = static_cast<EGLint>(reinterpret_cast<uintptr_t>(config));
    tls_egl_error = EGL_SUCCESS;
    return reinterpret_cast<EGLContext>(ctx);
}

HV_EXPORT EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx) {
    (void)dpy;
    auto* c = reinterpret_cast<VirtualEglContext*>(ctx);
    if (c && c->magic == kContextMagic) {
        c->magic = 0;
        if (tls_current_ctx == c) tls_current_ctx = nullptr;
        free(c);
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx) {
    (void)dpy;
    tls_draw_surf = reinterpret_cast<VirtualEglSurface*>(draw);
    tls_read_surf = reinterpret_cast<VirtualEglSurface*>(read);
    tls_current_ctx = reinterpret_cast<VirtualEglContext*>(ctx);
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
        case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; break;
        default: *value = 0; break;
    }
    tls_egl_error = EGL_SUCCESS;
    return EGL_TRUE;
}

HV_EXPORT EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    (void)dpy;
    auto* s = reinterpret_cast<VirtualEglSurface*>(surface);
    if (s && s->magic == kSurfaceMagic && IsValidNativeWindow(s->win)) {
        NativeWindow* nw = s->win;
        if (nw->dequeueBuffer && nw->queueBuffer) {
            NativeBuffer* buf = nullptr;
            int fence = -1;
            if (nw->dequeueBuffer(nw, &buf, &fence) == 0 && buf) {
                if (fence >= 0) close(fence);
                if (buf->handle && s->pixels) {
                    const auto* gh = reinterpret_cast<const HyperVmGrallocHandle*>(buf->handle);
                    if (gh->version == static_cast<int>(sizeof(HyperVmGrallocHandle)) &&
                        gh->numFds == 1 && gh->fd >= 0 && gh->size_bytes > 0 &&
                        gh->size_bytes <= (64ull * 1024ull * 1024ull)) {
                        void* map = mmap(nullptr, gh->size_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, gh->fd, 0);
                        if (map != MAP_FAILED) {
                            uint32_t* dst = static_cast<uint32_t*>(map);
                            const uint32_t cw = (static_cast<uint32_t>(s->width) < gh->width)
                                ? static_cast<uint32_t>(s->width) : gh->width;
                            const uint32_t ch = (static_cast<uint32_t>(s->height) < gh->height)
                                ? static_cast<uint32_t>(s->height) : gh->height;
                            for (uint32_t y = 0; y < ch; ++y) {
                                memcpy(dst + static_cast<size_t>(y) * gh->stride,
                                       s->pixels + static_cast<size_t>(y) * static_cast<size_t>(s->width),
                                       cw * sizeof(uint32_t));
                            }
                            munmap(map, gh->size_bytes);
                        }
                    }
                }
                nw->queueBuffer(nw, buf, -1);
            }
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

static void* g_self_driver_handle = nullptr;

static void InitSelfDriverHandle(void) {
    Dl_info info {};
    if (dladdr(reinterpret_cast<const void*>(&eglGetProcAddress), &info) != 0 && info.dli_fname) {
        g_self_driver_handle = dlopen(info.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
    }
    if (!g_self_driver_handle) {
        g_self_driver_handle = dlopen("libGLES_hypervm.so", RTLD_NOLOAD | RTLD_LAZY);
    }
    if (!g_self_driver_handle) {
        g_self_driver_handle = dlopen("libEGL_hypervm.so", RTLD_NOLOAD | RTLD_LAZY);
    }
}

static void* ResolveSelfDriverHandle() {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, InitSelfDriverHandle);
    return g_self_driver_handle;
}

HV_EXPORT __eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* procname) {
    if (!procname) return nullptr;
    if (strcmp(procname, "eglCreateImageKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglCreateImageKHR);
    if (strcmp(procname, "eglDestroyImageKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglDestroyImageKHR);
    if (strcmp(procname, "eglCreateSyncKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglCreateSyncKHR);
    if (strcmp(procname, "eglDestroySyncKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglDestroySyncKHR);
    if (strcmp(procname, "eglClientWaitSyncKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglClientWaitSyncKHR);
    if (strcmp(procname, "eglWaitSyncKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglWaitSyncKHR);
    if (strcmp(procname, "eglGetSyncAttribKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetSyncAttribKHR);
    if (strcmp(procname, "eglDupNativeFenceFDANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglDupNativeFenceFDANDROID);
    if (strcmp(procname, "eglPresentationTimeANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglPresentationTimeANDROID);
    if (strcmp(procname, "eglGetNextFrameIdANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetNextFrameIdANDROID);
    if (strcmp(procname, "eglGetCompositorTimingSupportedANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetCompositorTimingSupportedANDROID);
    if (strcmp(procname, "eglGetCompositorTimingANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetCompositorTimingANDROID);
    if (strcmp(procname, "eglGetFrameTimestampsSupportedANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetFrameTimestampsSupportedANDROID);
    if (strcmp(procname, "eglGetFrameTimestampsANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetFrameTimestampsANDROID);
    if (strcmp(procname, "eglGetNativeClientBufferANDROID") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetNativeClientBufferANDROID);
    if (strcmp(procname, "eglSwapBuffersWithDamageKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglSwapBuffersWithDamageKHR);
    if (strcmp(procname, "eglSetDamageRegionKHR") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglSetDamageRegionKHR);
    if (strcmp(procname, "eglGetPlatformDisplay") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetPlatformDisplay);
    if (strcmp(procname, "eglGetPlatformDisplayEXT") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglGetPlatformDisplayEXT);
    if (strcmp(procname, "eglCreatePlatformWindowSurface") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglCreatePlatformWindowSurface);
    if (strcmp(procname, "eglCreatePlatformWindowSurfaceEXT") == 0)
        return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(eglCreatePlatformWindowSurfaceEXT);

    void* self_handle = ResolveSelfDriverHandle();
    if (self_handle) {
        void* sym = dlsym(self_handle, procname);
        if (sym) return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(sym);
    }
    void* rtld_sym = dlsym(RTLD_DEFAULT, procname);
    return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(rtld_sym);
}

/* ============================================================================
 * OpenGL ES 1.1 / 2.0 / 3.0 Core Entrypoints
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
            "GL_OES_rgb8_rgba8 GL_OES_standard_derivatives GL_EXT_texture_format_BGRA8888");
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
        case GL_MAX_RENDERBUFFER_SIZE: *data = 4096; break;
        case GL_MAX_VIEWPORT_DIMS: data[0] = 4096; data[1] = 4096; break;
        case GL_MAX_VERTEX_ATTRIBS: *data = 16; break;
        case GL_MAX_VERTEX_UNIFORM_VECTORS: *data = 256; break;
        case GL_MAX_FRAGMENT_UNIFORM_VECTORS: *data = 256; break;
        case GL_MAX_VARYING_VECTORS: *data = 16; break;
        case GL_MAX_TEXTURE_IMAGE_UNITS: *data = 16; break;
        case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS: *data = 16; break;
        case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: *data = 32; break;
        case GL_NUM_EXTENSIONS: *data = 7; break;
        case GL_RED_BITS:
        case GL_GREEN_BITS:
        case GL_BLUE_BITS:
        case GL_ALPHA_BITS: *data = 8; break;
        case GL_DEPTH_BITS: *data = 24; break;
        case GL_STENCIL_BITS: *data = 8; break;
        case GL_MAJOR_VERSION: *data = 2; break;
        case GL_MINOR_VERSION: *data = 0; break;
        case GL_VIEWPORT:
            data[0] = g_gl_state.vp_x; data[1] = g_gl_state.vp_y;
            data[2] = g_gl_state.vp_w; data[3] = g_gl_state.vp_h;
            break;
        default: *data = 0; break;
    }
}

HV_EXPORT void glGetFloatv(GLenum pname, GLfloat* data) {
    if (!data) return;
    if (pname == GL_ALIASED_LINE_WIDTH_RANGE || pname == GL_ALIASED_POINT_SIZE_RANGE) {
        data[0] = 1.0f; data[1] = 64.0f;
    } else {
        GLint iv[4] = {0, 0, 0, 0};
        glGetIntegerv(pname, iv);
        data[0] = static_cast<GLfloat>(iv[0]);
    }
}

HV_EXPORT void glGetBooleanv(GLenum pname, GLboolean* data) {
    if (!data) return;
    if (pname == GL_SHADER_COMPILER) *data = GL_TRUE;
    else *data = GL_FALSE;
}

HV_EXPORT GLboolean glIsEnabled(GLenum cap) { (void)cap; return GL_FALSE; }
HV_EXPORT void glEnable(GLenum cap) { (void)cap; }
HV_EXPORT void glDisable(GLenum cap) { (void)cap; }
HV_EXPORT void glFinish(void) {}
HV_EXPORT void glFlush(void) {}
HV_EXPORT void glHint(GLenum target, GLenum mode) { (void)target; (void)mode; }
HV_EXPORT void glPixelStorei(GLenum pname, GLint param) { (void)pname; (void)param; }

HV_EXPORT void glViewport(GLint x, GLint y, GLsizei width, GLsizei height) {
    g_gl_state.vp_x = x; g_gl_state.vp_y = y; g_gl_state.vp_w = width; g_gl_state.vp_h = height;
}
HV_EXPORT void glScissor(GLint x, GLint y, GLsizei width, GLsizei height) { (void)x; (void)y; (void)width; (void)height; }
HV_EXPORT void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    g_gl_state.clear_r = r; g_gl_state.clear_g = g; g_gl_state.clear_b = b; g_gl_state.clear_a = a;
}
HV_EXPORT void glClearDepthf(GLfloat d) { (void)d; }
HV_EXPORT void glClearStencil(GLint s) { (void)s; }
HV_EXPORT void glClear(GLbitfield mask) {
    if ((mask & GL_COLOR_BUFFER_BIT) && tls_draw_surf && tls_draw_surf->magic == kSurfaceMagic && tls_draw_surf->pixels) {
        const uint32_t rgba = PackClearRgba(g_gl_state.clear_r, g_gl_state.clear_g, g_gl_state.clear_b, g_gl_state.clear_a);
        const size_t n = static_cast<size_t>(tls_draw_surf->width) * static_cast<size_t>(tls_draw_surf->height);
        for (size_t i = 0; i < n; ++i) tls_draw_surf->pixels[i] = rgba;
    }
}

HV_EXPORT void glBlendFunc(GLenum sfactor, GLenum dfactor) { (void)sfactor; (void)dfactor; }
HV_EXPORT void glBlendFuncSeparate(GLenum sr, GLenum dr, GLenum sa, GLenum da) { (void)sr; (void)dr; (void)sa; (void)da; }
HV_EXPORT void glBlendEquation(GLenum mode) { (void)mode; }
HV_EXPORT void glBlendEquationSeparate(GLenum mrgb, GLenum ma) { (void)mrgb; (void)ma; }
HV_EXPORT void glBlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { (void)r; (void)g; (void)b; (void)a; }
HV_EXPORT void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { (void)r; (void)g; (void)b; (void)a; }
HV_EXPORT void glDepthMask(GLboolean flag) { (void)flag; }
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
HV_EXPORT GLuint glCreateShader(GLenum type) { (void)type; return __sync_add_and_fetch(&g_gl_state.next_id, 1); }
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
HV_EXPORT GLuint glCreateProgram(void) { return __sync_add_and_fetch(&g_gl_state.next_id, 1); }
HV_EXPORT void glDeleteProgram(GLuint program) { (void)program; }
HV_EXPORT GLboolean glIsProgram(GLuint program) { return program > 0 ? GL_TRUE : GL_FALSE; }
HV_EXPORT void glAttachShader(GLuint program, GLuint shader) { (void)program; (void)shader; }
HV_EXPORT void glDetachShader(GLuint program, GLuint shader) { (void)program; (void)shader; }
HV_EXPORT void glLinkProgram(GLuint program) { (void)program; }
HV_EXPORT void glValidateProgram(GLuint program) { (void)program; }
HV_EXPORT void glUseProgram(GLuint program) { g_gl_state.bound_program = static_cast<int>(program); }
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
        ids[i] = __sync_add_and_fetch(&g_gl_state.next_id, 1);
    }
}

HV_EXPORT void glGenBuffers(GLsizei n, GLuint* buffers) { GenSequentialIds(n, buffers); }
HV_EXPORT void glDeleteBuffers(GLsizei n, const GLuint* buffers) { (void)n; (void)buffers; }
HV_EXPORT void glBindBuffer(GLenum target, GLuint buffer) {
    if (target == GL_ARRAY_BUFFER) g_gl_state.bound_array_buffer = static_cast<int>(buffer);
    else g_gl_state.bound_element_buffer = static_cast<int>(buffer);
}
HV_EXPORT void glBufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage) { (void)target; (void)size; (void)data; (void)usage; }
HV_EXPORT void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data) { (void)target; (void)offset; (void)size; (void)data; }

HV_EXPORT void glGenTextures(GLsizei n, GLuint* textures) { GenSequentialIds(n, textures); }
HV_EXPORT void glDeleteTextures(GLsizei n, const GLuint* textures) { (void)n; (void)textures; }
HV_EXPORT void glActiveTexture(GLenum texture) { (void)texture; }
HV_EXPORT void glBindTexture(GLenum target, GLuint texture) {
    (void)target;
    g_gl_state.bound_texture_2d = static_cast<int>(texture);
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
    g_gl_state.bound_framebuffer = static_cast<int>(framebuffer);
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
    g_gl_state.bound_renderbuffer = static_cast<int>(renderbuffer);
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
HV_EXPORT void glBindVertexArray(GLuint array) { g_gl_state.bound_vao = static_cast<int>(array); }
HV_EXPORT void glDrawBuffers(GLsizei n, const GLenum* bufs) { (void)n; (void)bufs; }
HV_EXPORT void glReadBuffer(GLenum src) { (void)src; }
HV_EXPORT void glBlitFramebuffer(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter) {
    (void)sx0; (void)sy0; (void)sx1; (void)sy1; (void)dx0; (void)dy0; (void)dx1; (void)dy1; (void)mask; (void)filter;
}
HV_EXPORT void* glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    (void)target; (void)offset; (void)length; (void)access;
    return nullptr;
}
HV_EXPORT GLboolean glUnmapBuffer(GLenum target) { (void)target; return GL_TRUE; }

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

} // extern "C"
