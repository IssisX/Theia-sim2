// What a crash leaves of each planet as a sea of lava with rafts of crust, see shaders/sea.glsl.
#pragma once
#include "gpu/device.h"

namespace theia {

class Sea {
public:
    // The sets that the renderer has for its particles, for a frame, for the maps of the crust and for the core.
    Sea(vk::Device& device, VkDescriptorSetLayout particles, VkDescriptorSetLayout frame, VkDescriptorSetLayout maps,
        VkDescriptorSetLayout core, VkFormat picture, VkFormat depth);
    ~Sea();
    // After the particles are listed and the net over what is left of the old crust lies. `counts`: how many, see SEA_ARGS.
    // `bodies`: how many planets there are.
    void lay(VkCommandBuffer cmd, VkDescriptorSet particles, const vk::Buffer& counts, uint32_t bodies) const;
    // Inside of a pass. `glowing`: into a picture with light for the liquid skin as well.
    void draw(VkCommandBuffer cmd, VkDescriptorSet frame, VkDescriptorSet maps, VkDescriptorSet core, uint32_t bodies, bool glowing) const;

private:
    vk::Device& device_;
    VkDescriptorSetLayout workLayout_, seenLayout_;
    VkPipelineLayout workPL_, drawPL_;
    VkPipeline middle_, high_, sum_, knotted_, listed_, cover_, draw_, drawGlowing_;
    vk::Buffer sums_, rafts_, knots_, near_, corners_;
    VkDescriptorPool pool_;
    VkDescriptorSet work_, seen_;
};

}  // namespace theia
