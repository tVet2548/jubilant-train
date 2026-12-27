#pragma once

enum { ANDROID_LOG_INFO, ANDROID_LOG_ERROR, ANDROID_LOG_WARN, ANDROID_LOG_DEBUG };
inline int __android_log_print(int, const char*, const char*, ...) { return 0; }
