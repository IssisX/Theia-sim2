// Hot and thin matter as a cloud: from the particles to a block of cells that vapor.frag looks through, see shaders/vapor.glsl.
#pragma once
#include "gpu/device.h"

namespace theia {

class Vapor {
public:
    // The sets that the renderer has for its particles, for a frame, and for the pictures that a pass can read. `ramps`:
    // colors of heat. `smooth` averages between dots.
    Vapor(vk::Device& device, VkDescriptorSetLayout particles, VkDescriptorSetLayout frame, VkDescriptorSetLayout pictures,
          const vk::Buffer& ramps, VkSampler smooth, VkFormat picture);
    ~Vapor();
    // After the particles are listed. `counts` holds how many there are, see VAPOR_ARGS.
    void gather(VkCommandBuffer cmd, VkDescriptorSet particles, const vk::Buffer& counts) const;
    // Inside of a pass.
    void draw(VkCommandBuffer cmd, VkDescriptorSet frame, VkDescriptorSet pictures) const;

private:
    vk::Device& device_;
    VkDescriptorSetLayout cellsLayout_, blockLayout_;
    VkPipelineLayout workPL_, drawPL_;
    VkPipeline gather_, join_, flow_, light_, draw_;
    vk::Buffer sums_, cloud_, lit_, moves_;
    vk::Image block_, moving_, swirls_;
    VkSampler around_;  // begins again where a block ends
    VkDescriptorPool pool_;
    VkDescriptorSet cells_, look_;
};

}  // namespace theia
