#pragma once
#include <cstdio>

#ifdef __ANDROID__
#include <android/log.h>
#define THEIA_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "theia", __VA_ARGS__)
#define THEIA_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "theia", __VA_ARGS__)
#else
#define THEIA_LOGI(...) (std::fprintf(stderr, "[theia] " __VA_ARGS__), std::fputc('\n', stderr))
#define THEIA_LOGE(...) (std::fprintf(stderr, "[theia:error] " __VA_ARGS__), std::fputc('\n', stderr))
#endif
