#pragma once

#include <cstdint>

// Linux smoke test uses the no-window path of the Android graphics bridge.
struct ANativeWindow;
struct ANativeWindow_Buffer {
    int32_t width, height, stride, format;
    void* bits;
};
constexpr int WINDOW_FORMAT_RGBA_8888 = 1;
inline void ANativeWindow_acquire(ANativeWindow*) {}
inline void ANativeWindow_release(ANativeWindow*) {}
inline int ANativeWindow_setBuffersGeometry(ANativeWindow*, int32_t, int32_t, int32_t) { return -1; }
inline int ANativeWindow_lock(ANativeWindow*, ANativeWindow_Buffer*, void*) { return -1; }
inline int ANativeWindow_unlockAndPost(ANativeWindow*) { return -1; }
