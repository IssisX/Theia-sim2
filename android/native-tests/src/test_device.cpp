// What the GPU driver has translated is kept for the next start of the app.
#include <filesystem>
#include <fstream>
#include <iterator>

#include "core/checksum.h"
#include "gpu.h"

using namespace theia;
namespace fs = std::filesystem;

TEST("device/translated pipelines are there at the next start, and a bad file does no harm") {
    const fs::path folder = fs::temp_directory_path() / "theia-device-test", file = folder / "pipelines";
    fs::remove_all(folder);
    fs::create_directories(folder);
    // One start of the app. True when it found the pipelines of the start before.
    auto start = [&] {
        vk::Device device;
        CHECK(device.init({}, false, true, file.string()));
        const RadixSortPipelines sort(device);
        CHECK(!fs::exists(file));  // should it fail now, the next start would not try them again
        CHECK(device.keepPipelines());
        CHECK(!device.keepPipelines());  // nothing new
        CHECK(device.validationErrors() == 0);
        return device.hadPipelines();
    };
    CHECK(!start());
    CHECK(start());

    std::ifstream in(file, std::ios::binary);
    const std::vector<char> good{std::istreambuf_iterator<char>(in), {}};
    constexpr size_t kHead = 24, kUuid = kHead + 16;  // ours, and where Vulkan's names the driver
    CHECK(good.size() >= kUuid + VK_UUID_SIZE);
    auto replaced = [&](std::vector<char> bytes) {
        std::ofstream(file, std::ios::binary).write(bytes.data(), std::streamsize(bytes.size()));
        const bool used = start();
        CHECK(start());  // whole again
        return used;
    };
    CHECK(replaced(good));
    CHECK(!replaced({}));
    CHECK(!replaced({good.begin(), good.end() - 1}));
    std::vector<char> bad = good;
    bad[kUuid] ^= 1;
    CHECK(!replaced(bad));  // damaged
    const uint64_t sum = checksum(bad.data() + kHead, bad.size() - kHead);
    std::memcpy(bad.data() + 16, &sum, sizeof sum);
    CHECK(!replaced(bad));  // whole, but made by another driver
    CHECK(std::distance(fs::directory_iterator(folder), {}) == 1);  // no drafts left

    fs::remove_all(folder);  // nowhere to keep them, and that is fine
    vk::Device device;
    CHECK(device.init({}, false, true, file.string()) && !device.hadPipelines() && !device.keepPipelines());
}
