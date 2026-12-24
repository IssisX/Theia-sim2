#include "core/log.h"

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace theia {
namespace {
std::mutex mutex;
std::string kept;  // under mutex, like the next one
long keptMost = 0;
}  // namespace

void keepLog(const std::string& file, long most) {
    std::lock_guard lock(mutex);
    kept = file;
    keptMost = most;
}

void writeLog(bool error, const char* format, ...) {
    char text[1024];
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof text, format, values);
    va_end(values);
#ifdef __ANDROID__
    __android_log_write(error ? ANDROID_LOG_ERROR : ANDROID_LOG_INFO, "theia", text);
#else
    std::fprintf(stderr, "[theia%s] %s\n", error ? ":error" : "", text);
#endif
    std::lock_guard lock(mutex);
    std::FILE* file = kept.empty() ? nullptr : std::fopen(kept.c_str(), "a");
    if (!file) return;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char when[24];
    std::strftime(when, sizeof when, "%m-%d %H:%M:%S", &local);
    std::fprintf(file, "%s%s %s\n", when, error ? " !" : "", text);
    const bool full = std::ftell(file) > keptMost;
    std::fclose(file);
    if (full) std::rename(kept.c_str(), (kept + ".old").c_str());
}

}  // namespace theia
