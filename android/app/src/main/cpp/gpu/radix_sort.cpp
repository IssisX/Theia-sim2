#include "gpu/radix_sort.h"

#include "shared/gpu_types.h"

namespace theia {

RadixSortPipelines::RadixSortPipelines(vk::Device& device) : device_(device) {
    std::vector<VkDescriptorSetLayoutBinding> b;
    for (uint32_t i = 0; i < 6; ++i)
        b.push_back({i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    setLayout_ = device.createSetLayout(b);
    layout_ = device.createPipelineLayout({&setLayout_, 1}, 12, VK_SHADER_STAGE_COMPUTE_BIT);
    count_ = device.createCompute("sort_count.comp", layout_);
    reduce_ = device.createCompute("sort_reduce.comp", layout_);
    top_ = device.createCompute("sort_top.comp", layout_);
    down_ = device.createCompute("sort_down.comp", layout_);
    scatter_ = device.createCompute("sort_scatter.comp", layout_);
}

RadixSortPipelines::~RadixSortPipelines() {
    for (VkPipeline p : {count_, reduce_, top_, down_, scatter_}) vkDestroyPipeline(device_.handle(), p, nullptr);
    vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), setLayout_, nullptr);
}

RadixSort::RadixSort(vk::Device& device, const RadixSortPipelines& pipelines, uint32_t capacity, uint32_t bits)
    : device_(device), pipe_(pipelines) {
    passes_ = (bits + RADIX_BITS - 1) / RADIX_BITS;
    if (passes_ % 2 == 0) ++passes_;
    const uint32_t blocks = (capacity + SORT_BLOCK - 1) / SORT_BLOCK;
    constexpr VkBufferUsageFlags kStorage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    for (int i = 0; i < 2; ++i) {
        keys_[i] = device.createBuffer(VkDeviceSize(capacity) * 4, kStorage, vk::Memory::Device);
        values_[i] = device.createBuffer(VkDeviceSize(capacity) * 4, kStorage, vk::Memory::Device);
    }
    counts_ = device.createBuffer(VkDeviceSize(blocks) * RADIX_BINS * 4, kStorage, vk::Memory::Device);
    tops_ = device.createBuffer(VkDeviceSize(blocks * RADIX_BINS / 256 + 1) * 4, kStorage, vk::Memory::Device);
    pool_ = device.createPool(2, 12, 0, 0);
    for (int i = 0; i < 2; ++i) {
        sets_[i] = device.allocateSet(pool_, pipelines.setLayout_);
        constexpr auto S = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        const vk::Binding b[] = {{0, S, &keys_[i]}, {1, S, &values_[i]}, {2, S, &keys_[1 - i]},
                                 {3, S, &values_[1 - i]}, {4, S, &counts_}, {5, S, &tops_}};
        device.write(sets_[i], b);
    }
}

RadixSort::~RadixSort() {
    vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    for (int i = 0; i < 2; ++i) {
        device_.destroy(keys_[i]);
        device_.destroy(values_[i]);
    }
    device_.destroy(counts_);
    device_.destroy(tops_);
}

void RadixSort::record(VkCommandBuffer cmd, uint32_t n) const {
    const uint32_t blocks = (n + SORT_BLOCK - 1) / SORT_BLOCK;
    const uint32_t scanGroups = (blocks * RADIX_BINS + 256 * 32 - 1) / (256 * 32);
    for (uint32_t p = 0; p < passes_; ++p) {
        const uint32_t push[3] = {n, p * RADIX_BITS, blocks};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe_.layout_, 0, 1, &sets_[p & 1], 0, nullptr);
        vkCmdPushConstants(cmd, pipe_.layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, push);
        const struct { VkPipeline pipeline; uint32_t groups; } stages[] = {{pipe_.count_, blocks},
                                                                           {pipe_.reduce_, scanGroups},
                                                                           {pipe_.top_, 1},
                                                                           {pipe_.down_, scanGroups},
                                                                           {pipe_.scatter_, blocks}};
        for (const auto& s : stages) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s.pipeline);
            vkCmdDispatch(cmd, s.groups, 1, 1);
            vk::computeBarrier(cmd);
        }
    }
}

}  // namespace theia
