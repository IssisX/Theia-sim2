// How a scene of galaxies is drawn: every star is a point as sharp as the display can show it, and dust hides some of them, see
// shaders/galaxy_star.vert.
#pragma once
#include "gpu/device.h"

namespace theia {

class Galaxies {
public:
    // The sets that the renderer has for its particles, for what the solver has left of them, for recorded moments and for a frame.
    Galaxies(vk::Device& device, VkDescriptorSetLayout particles, VkDescriptorSetLayout live, VkDescriptorSetLayout replay, VkDescriptorSetLayout frame,
             VkSampler smooth, VkFormat output);
    ~Galaxies();
    // Its pictures, for a display of that size. `glow` is the one with the blurred light in the end. Needs an idle device.
    void resize(uint32_t width, uint32_t height, const vk::Image& glow);
    void release();
    bool ready() const { return light_.handle; }
    uint32_t dustHeight() const { return dust_[0].height; }

    // Finds out which stars are to be seen, and notes in `counts` how many, see GALAXY_ARGS.
    void list(VkCommandBuffer cmd, VkDescriptorSet particles, VkDescriptorSet source, bool live, const vk::Buffer& counts, uint32_t many) const;
    // `gas`: so many of the particles are that.
    void drawDust(VkCommandBuffer cmd, VkDescriptorSet frame, uint32_t gas) const;
    void drawStars(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& counts, bool night) const;
    // Inside of a pass each: the first level of the glow, and the picture in the end. night: as seen from Earth.
    void drawGlow(VkCommandBuffer cmd, VkDescriptorSet frame) const;
    void draw(VkCommandBuffer cmd, VkDescriptorSet frame, bool night) const;

private:
    void begin(VkCommandBuffer cmd, std::span<const vk::Image> into) const;
    void end(VkCommandBuffer cmd, std::span<const vk::Image> into) const;
    void whole(VkCommandBuffer cmd, VkPipeline pipeline, VkDescriptorSet frame) const;  // every dot

    vk::Device& device_;
    VkSampler smooth_;
    VkDescriptorSetLayout imagesLayout_;
    VkPipelineLayout livePL_, replayPL_, drawPL_;
    VkPipeline live_, replay_, list_, dustDraw_, far_, star_, glow_, picture_, night_;
    vk::Image dust_[2], light_;
    VkDescriptorPool pool_;
    VkDescriptorSet images_;
};

}  // namespace theia
