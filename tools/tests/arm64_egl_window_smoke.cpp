#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace {

template <typename T, size_t N>
void Put(std::array<uint8_t, N>& object, size_t offset, T value) {
    assert(offset + sizeof(value) <= object.size());
    std::memcpy(object.data() + offset, &value, sizeof(value));
}

// Independently specified Android 9 ARM64 offsets from nativebase.h and system/window.h.
alignas(8) std::array<uint8_t, 192> window{};
alignas(8) std::array<uint8_t, 168> buffer{};
alignas(8) std::array<uint8_t, 56> handle{};
int dequeue_count, queue_count, cancel_count;

int Query(const void* ptr, int what, int* out) {
    assert(ptr == window.data() && (what == 0 || what == 1));
    *out = what == 0 ? 2 : 1;
    return 0;
}

int Dequeue(void* ptr, void** out, int* fence) {
    assert(ptr == window.data());
    ++dequeue_count;
    *out = buffer.data();
    *fence = -1;
    return 0;
}

int Queue(void* ptr, void* target, int fence) {
    assert(ptr == window.data() && target == buffer.data() && fence == -1);
    ++queue_count;
    return 0;
}

int Cancel(void* ptr, void* target, int fence) {
    assert(ptr == window.data() && target == buffer.data() && fence == -1);
    ++cancel_count;
    return 0;
}

} // namespace

void TestEglWindow() {
    FILE* pixels = std::tmpfile();
    assert(pixels);
    const int fd = fileno(pixels);
    assert(ftruncate(fd, 8) == 0);

    Put(window, 0, uint32_t{0x5f776e64});
    Put(window, 144, &Query);
    Put(window, 168, &Dequeue);
    Put(window, 176, &Queue);
    Put(window, 184, &Cancel);
    Put(buffer, 96, handle.data());
    Put(handle, 0, 12);
    Put(handle, 4, 1);
    Put(handle, 8, 10);
    Put(handle, 12, fd);
    Put(handle, 16, uint32_t{0x48564748});
    Put(handle, 20, uint32_t{2});
    Put(handle, 24, uint32_t{1});
    Put(handle, 28, uint32_t{2});
    Put(handle, 32, uint32_t{1});
    Put(handle, 40, uint64_t{8});

    auto dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(dpy, nullptr, nullptr) == EGL_TRUE);
    EGLConfig config;
    EGLint count = 0;
    assert(eglGetConfigs(dpy, &config, 1, &count) == EGL_TRUE && count > 0);
    auto surface = eglCreateWindowSurface(dpy, config,
        reinterpret_cast<EGLNativeWindowType>(window.data()), nullptr);
    assert(surface != EGL_NO_SURFACE);
    EGLint width = 0, height = 0;
    assert(eglQuerySurface(dpy, surface, EGL_WIDTH, &width) == EGL_TRUE && width == 2);
    assert(eglQuerySurface(dpy, surface, EGL_HEIGHT, &height) == EGL_TRUE && height == 1);
    const EGLint attrs[]{EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    auto context = eglCreateContext(dpy, config, EGL_NO_CONTEXT, attrs);
    assert(context != EGL_NO_CONTEXT);
    assert(eglMakeCurrent(dpy, surface, surface, context) == EGL_TRUE);
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    assert(eglSwapBuffers(dpy, surface) == EGL_TRUE);
    assert(dequeue_count == 1 && queue_count == 1 && cancel_count == 0);
    std::array<uint8_t, 8> actual{};
    const std::array<uint8_t, 8> expected{255, 0, 255, 255, 255, 0, 255, 255};
    assert(pread(fd, actual.data(), actual.size(), 0) == static_cast<ssize_t>(actual.size()));
    assert(actual == expected);

    assert(ftruncate(fd, 4) == 0);
    assert(eglSwapBuffers(dpy, surface) == EGL_FALSE);
    assert(dequeue_count == 2 && queue_count == 1 && cancel_count == 1);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, context);
    eglDestroySurface(dpy, surface);
    eglTerminate(dpy);
    std::fclose(pixels);
}
