// Stable GPU radix sort (6 bits per pass), shared by the solver and the depth sorter.
#pragma once
#include "gpu/device.h"

namespace theia {

class RadixSortPipelines {
public:
    explicit RadixSortPipelines(vk::Device& device);
    ~RadixSortPipelines();

private:
    friend class RadixSort;
    vk::Device& device_;
    VkDescriptorSetLayout setLayout_;
    VkPipelineLayout layout_;
    VkPipeline count_, reduce_, top_, down_, scatter_;
};

class RadixSort {
public:
    // `bits` is the number of low key bits to sort; the pass count is forced odd so that the
    // result always lands in outputKeys() / outputValues().
    RadixSort(vk::Device& device, const RadixSortPipelines& pipelines, uint32_t capacity, uint32_t bits);
    ~RadixSort();

    // Inputs must have been written to inputKeys() / inputValues() with a compute barrier after.
    void record(VkCommandBuffer cmd, uint32_t n) const;

    const vk::Buffer& inputKeys() const { return keys_[0]; }
    const vk::Buffer& inputValues() const { return values_[0]; }
    const vk::Buffer& outputKeys() const { return keys_[1]; }
    const vk::Buffer& outputValues() const { return values_[1]; }

private:
    vk::Device& device_;
    const RadixSortPipelines& pipe_;
    uint32_t passes_;
    vk::Buffer keys_[2], values_[2], counts_, tops_;
    VkDescriptorPool pool_;
    VkDescriptorSet sets_[2];  // A -> B and B -> A
};

}  // namespace theia
