// FNV-1a: tells a file that got damaged or cut off from a whole one.
#pragma once
#include <cstddef>
#include <cstdint>

namespace theia {

inline uint64_t checksum(const char* data, size_t bytes) {
    uint64_t h = 0xcbf29ce484222325u;
    for (size_t i = 0; i < bytes; ++i) h = (h ^ uint8_t(data[i])) * 0x100000001b3u;
    return h;
}

}  // namespace theia
