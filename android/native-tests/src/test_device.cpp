// What the GPU driver has translated is kept for the next start of the app. And single programs.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numeric>
#include <vector>

#include "core/checksum.h"
#include "gpu.h"
#include "shared/render_types.h"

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

TEST("device/with more light than lamps the brightest places get them, in the same order every time") {
    vk::Device& device = test::gpu().device;
    constexpr uint32_t kCells = LAMP_CELLS * LAMP_CELLS * LAMP_CELLS, kGrid = LAMP_HEAD + MAX_LAMPS * LAMP_WORDS;
    constexpr uint32_t kWords = kGrid + kCells * LAMP_CELL_WORDS;
    constexpr auto CS = VK_SHADER_STAGE_COMPUTE_BIT;
    const VkDescriptorSetLayoutBinding layoutOf[] = {{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, CS, nullptr},
                                                     {7, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, CS, nullptr}};
    const VkDescriptorSetLayout setLayout = device.createSetLayout(layoutOf);
    const VkPipelineLayout layout = device.createPipelineLayout({&setLayout, 1}, 0, CS);
    const VkPipeline lamps = device.createCompute("lamps.comp", layout);
    const VkDescriptorPool pool = device.createPool(1, 1, 1, 0);
    const VkDescriptorSet set = device.allocateSet(pool, setLayout);
    vk::Buffer frame = device.createBuffer(sizeof(gpu::FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, vk::Memory::Upload);
    vk::Buffer grid = device.createBuffer(kWords * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Readback);
    *frame.as<gpu::FrameUniforms>() = {};
    frame.as<gpu::FrameUniforms>()->lamps = {1, float(MAX_LAMPS), 0, 0};
    const vk::Binding bound[] = {{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &frame}, {7, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &grid}};
    device.write(set, bound);

    // How bright each cell is: 500 of them shine, many alike, the brightest is the very last.
    std::vector<int32_t> light(kCells, 0);
    for (uint32_t i = 0; i < 500; ++i) light[i * 3 + 7] = 200'000 + int32_t(i * 7919 % 100) * 10'000;
    light[kCells - 1] = 5'000'000;
    std::vector<uint32_t> order(kCells);
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return light[a] > light[b]; });

    auto run = [&](uint32_t expected) {
        int32_t* w = grid.as<int32_t>();
        std::fill(w, w + kWords, 0);
        for (uint32_t c = 0; c < kCells; ++c) {
            w[kGrid + c * LAMP_CELL_WORDS] = light[c];  // all of it red
            w[kGrid + c * LAMP_CELL_WORDS + 6] = light[c];
        }
        device.immediate([&](VkCommandBuffer cmd) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lamps);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
            vkCmdDispatch(cmd, (kCells + 63) / 64, 1, 1);
        });
        device.invalidate(grid);
        CHECK(uint32_t(w[0]) == expected);
        bool right = true;
        for (uint32_t k = 0; k < expected; ++k) {
            const uint32_t c = order[k];
            const float* lamp = reinterpret_cast<const float*>(w + LAMP_HEAD + k * LAMP_WORDS);
            right &= std::abs(lamp[4] - float(light[c]) / LAMP_UNIT) < 1e-5f;
            right &= std::abs(lamp[0] - (float(c % LAMP_CELLS) + 0.5f - 0.5f * LAMP_CELLS) * LAMP_CELL) < 1e-5f;
            right &= std::abs(lamp[2] - (float(c / (LAMP_CELLS * LAMP_CELLS)) + 0.5f - 0.5f * LAMP_CELLS) * LAMP_CELL) < 1e-5f;
        }
        CHECK(right);
    };
    for (int again = 0; again < 5; ++again) run(MAX_LAMPS);
    for (uint32_t k = 40; k < kCells; ++k) light[order[k]] = 0;  // fewer than there are lamps
    run(40);

    device.destroy(frame);
    device.destroy(grid);
    vkDestroyDescriptorPool(device.handle(), pool, nullptr);
    vkDestroyPipeline(device.handle(), lamps, nullptr);
    vkDestroyPipelineLayout(device.handle(), layout, nullptr);
    vkDestroyDescriptorSetLayout(device.handle(), setLayout, nullptr);
    CHECK(device.validationErrors() == 0);
}
