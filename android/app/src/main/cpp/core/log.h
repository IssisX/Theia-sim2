// The app's notes about itself: in Android's log or on stderr, and in a file of their own once there is one.
#pragma once
#include <string>

namespace theia {

// From now on every line also goes to `file`, with date and time. Once it holds more than `most` bytes it becomes FILE.old
// and a new one begins, so there is always between one and two times as much to read.
void keepLog(const std::string& file, long most = 128 * 1024);

__attribute__((format(printf, 2, 3))) void writeLog(bool error, const char* format, ...);

}  // namespace theia

#define THEIA_LOGI(...) ::theia::writeLog(false, __VA_ARGS__)
#define THEIA_LOGE(...) ::theia::writeLog(true, __VA_ARGS__)
