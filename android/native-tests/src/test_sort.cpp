// GPU radix sort against std::stable_sort.
#include <algorithm>
#include <numeric>

#include "gpu.h"

using namespace theia;

namespace {

constexpr uint32_t kCopySpv[] = {
#include "test_copy.comp.inc"
};

struct Copier {
    vk::Device& dev = test::gpu().device;
    VkDescriptorSetLayout setLayout;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;

    Copier() {
        const VkDescriptorSetLayoutBinding b[] = {
            {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
        setLayout = dev.createSetLayout(b);
        layout = dev.createPipelineLayout({&setLayout, 1}, 4, VK_SHADER_STAGE_COMPUTE_BIT);
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = sizeof kCopySpv;
        mi.pCode = kCopySpv;
        VkShaderModule module;
        vkCreateShaderModule(dev.handle(), &mi, nullptr, &module);
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = module;
        ci.stage.pName = "main";
        ci.layout = layout;
        vkCreateComputePipelines(dev.handle(), VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline);
        vkDestroyShaderModule(dev.handle(), module, nullptr);
        pool = dev.createPool(1, 2, 0, 0);
    }
    ~Copier() {
        vkDestroyDescriptorPool(dev.handle(), pool, nullptr);
        vkDestroyPipeline(dev.handle(), pipeline, nullptr);
        vkDestroyPipelineLayout(dev.handle(), layout, nullptr);
        vkDestroyDescriptorSetLayout(dev.handle(), setLayout, nullptr);
    }
    void copy(const vk::Buffer& src, const vk::Buffer& dst, uint32_t words) {
        vkResetDescriptorPool(dev.handle(), pool, 0);
        const VkDescriptorSet set = dev.allocateSet(pool, setLayout);
        constexpr auto S = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        const vk::Binding b[] = {{0, S, &src}, {1, S, &dst}};
        dev.write(set, b);
        dev.immediate([&](VkCommandBuffer cmd) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
            vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &words);
            vkCmdDispatch(cmd, (words + 63) / 64, 1, 1);
        });
    }
};

void runSort(Copier& copier, const RadixSort& sort, const std::vector<uint32_t>& keys, const char* what) {
    vk::Device& dev = test::gpu().device;
    const uint32_t n = uint32_t(keys.size());
    vk::Buffer a = dev.createBuffer(n * 4ull, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
    vk::Buffer b = dev.createBuffer(n * 4ull, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
    std::memcpy(a.map, keys.data(), n * 4ull);
    std::iota(b.as<uint32_t>(), b.as<uint32_t>() + n, 0u);
    copier.copy(a, sort.inputKeys(), n);
    copier.copy(b, sort.inputValues(), n);
    dev.immediate([&](VkCommandBuffer cmd) { sort.record(cmd, n); });
    copier.copy(sort.outputKeys(), a, n);
    copier.copy(sort.outputValues(), b, n);

    std::vector<uint32_t> order(n);
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [&](uint32_t x, uint32_t y) { return keys[x] < keys[y]; });
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < n; ++i)
        wrong += b.as<uint32_t>()[i] != order[i] || a.as<uint32_t>()[i] != keys[order[i]];
    if (wrong) std::printf("    %s n=%u: %u misplaced\n", what, n, wrong);
    CHECK(wrong == 0);
    dev.destroy(a);
    dev.destroy(b);
}

std::vector<uint32_t> randomKeys(uint32_t n, uint32_t mask, uint64_t seed) {
    Prng rng(seed);
    std::vector<uint32_t> k(n);
    for (uint32_t& v : k) v = uint32_t(rng.next()) & mask;
    return k;
}

}  // namespace

TEST("sort/matches std::stable_sort") {
    Copier copier;
    for (uint32_t bits : {18u, 30u})
        for (uint32_t n : {1u, 63u, 64u, 65u, 1000u, 16384u, 100000u}) {
            RadixSort sort(test::gpu().device, *test::gpu().sort, n, bits);
            const uint32_t mask = (1u << bits) - 1u;
            runSort(copier, sort, randomKeys(n, mask, n + bits), "random");
            // Many equal keys, spread over every digit: stability decides the order.
            runSort(copier, sort, randomKeys(n, mask & 0x01041041u & mask, n), "few distinct");
            runSort(copier, sort, std::vector<uint32_t>(n, mask), "all equal");
        }
    CHECK_VALIDATION();
}

TEST("sort/fewer keys than capacity") {
    Copier copier;
    RadixSort sort(test::gpu().device, *test::gpu().sort, 100000, 30);
    for (uint32_t n : {65u, 40000u, 257u}) runSort(copier, sort, randomKeys(n, 0x3FFFFFFFu, n), "partial");
    CHECK_VALIDATION();
}
