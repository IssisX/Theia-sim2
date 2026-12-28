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

TEST("device/a cube map gives back what was put in, and the check sees it when most of a map stays empty") {
    vk::Device& device = test::gpu().device;
    constexpr auto CS = VK_SHADER_STAGE_COMPUTE_BIT;
    constexpr uint32_t kSize = 64, kLevels = 7, kSide = (4 * kSize * kSize - 1) / 3;  // dots of a side with all its levels
    constexpr uint32_t kFound = 2 + MAP_LEVELS + 8;
    std::vector<VkDescriptorSetLayoutBinding> layoutOf;
    for (uint32_t i = 1; i < 6; ++i) layoutOf.push_back({i, i < 4 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, CS, nullptr});
    const VkDescriptorSetLayout setLayout = device.createSetLayout(layoutOf);
    const VkPipelineLayout layout = device.createPipelineLayout({&setLayout, 1}, 28, CS);
    const VkPipeline check = device.createCompute("world_check.comp", layout);
    const VkDescriptorPool pool = device.createPool(1, 3, 0, 2);
    const VkDescriptorSet set = device.allocateSet(pool, setLayout);
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.maxLod = VK_LOD_CLAMP_NONE;
    VkSampler sampler;
    CHECK(vkCreateSampler(device.handle(), &si, nullptr, &sampler) == VK_SUCCESS);

    constexpr VkBufferUsageFlags kUse = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    vk::Buffer whole = device.createBuffer(24 * kSide, kUse, vk::Memory::Upload), holed = device.createBuffer(24 * kSide, kUse, vk::Memory::Upload);
    vk::Buffer found = device.createBuffer(4 * kFound, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Readback);
    uint32_t dots = 0;
    for (uint32_t side = 0, i = 0; side < 6; ++side)
        for (uint32_t k = 0; k < kLevels; ++k) {
            const uint32_t size = kSize >> k;
            for (uint32_t y = 0; y < size; ++y)
                for (uint32_t x = 0; x < size; ++x, ++i) {
                    const uint32_t dot = (x * 0x9E3779B1u ^ y * 0x85EBCA77u ^ side * 0xC2B2AE3Du ^ k * 0x27D4EB2Fu) | 0x40404040u;
                    whole.as<uint32_t>()[i] = dot;
                    holed.as<uint32_t>()[i] = x * 8 >= size * 7 ? dot : 0;
                }
            if (size >= 16) dots += size * size / 16;
        }

    // What the check says about a pair of maps that were filled from there.
    auto ask = [&](const vk::Buffer& paint, const vk::Buffer& slopes) {
        vk::Image maps[2];
        for (vk::Image& m : maps) m = device.createBox(kSize, VK_FORMAT_R8G8B8A8_UNORM);
        CHECK(maps[0].levels == kLevels);
        vk::Binding b[] = {{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &whole}, {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &whole}, {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &found},
                           {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}, {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}};
        for (int i = 0; i < 2; ++i) {
            b[3 + i].image = &maps[i];
            b[3 + i].sampler = sampler;
        }
        device.write(set, b);
        device.immediate([&](VkCommandBuffer cmd) {
            vkCmdFillBuffer(cmd, found.handle, 0, VK_WHOLE_SIZE, 0);
            device.fillBox(cmd, maps[0], paint, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
            device.fillBox(cmd, maps[1], slopes, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
            vk::barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, check);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
            for (uint32_t side = 0; side < 6; ++side)
                for (uint32_t k = 0, at = side * kSide; kSize >> k >= 16; ++k) {
                    const uint32_t size = kSize >> k, push[7] = {0, 0, side, size, 0, at, k};
                    vkCmdPushConstants(cmd, layout, CS, 0, sizeof push, push);
                    vkCmdDispatch(cmd, (size + 31) / 32, (size + 31) / 32, 1);
                    at += size * size;
                }
            vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
        });
        device.invalidate(found);
        for (vk::Image& m : maps) device.destroy(m);
        return std::vector<uint32_t>(found.as<uint32_t>(), found.as<uint32_t>() + kFound);
    };
    const std::vector<uint32_t> good = ask(whole, whole);
    CHECK(good[0] == dots && std::accumulate(good.begin() + 1, good.end(), 0u) == 0);
    for (const auto& bad : {ask(holed, whole), ask(whole, holed)}) {
        CHECK(bad[0] == dots && bad[1] == 0);  // what was put in is there, it does not come out
        for (uint32_t k = 0; k < 3; ++k) CHECK(bad[2 + k] == (kSize * kSize / 16 * 6 >> 2 * k) * 7 / 8);
        for (uint32_t c = 0; c < 8; ++c) CHECK(bad[2 + MAP_LEVELS + c] == (c < 7 ? dots / 8 : 0));
    }

    for (vk::Buffer* b : {&whole, &holed, &found}) device.destroy(*b);
    vkDestroySampler(device.handle(), sampler, nullptr);
    vkDestroyDescriptorPool(device.handle(), pool, nullptr);
    vkDestroyPipeline(device.handle(), check, nullptr);
    vkDestroyPipelineLayout(device.handle(), layout, nullptr);
    vkDestroyDescriptorSetLayout(device.handle(), setLayout, nullptr);
    CHECK(device.validationErrors() == 0);
}
