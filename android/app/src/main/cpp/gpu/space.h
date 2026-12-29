// What a scene with stars is drawn with: its gas, its black holes and the sky behind them, see shaders/space.glsl. The light
// of the Milky Way and the grain of a star's surface are worked out once and kept as images.
#pragma once
#include "gpu/device.h"
#include "shared/render_types.h"

namespace theia {

// Where spots and arcs of gas are on a star. A phone's GPU reads that much faster than what a shader itself holds in store.
void markStars(gpu::FrameUniforms& u);

class Space {
public:
    // `frame`: the set that the renderer has for a frame. `smooth` averages between dots. `small`: the picture before it is
    // brought to the size of the display.
    Space(vk::Device& device, VkDescriptorSetLayout frame, VkSampler smooth, VkFormat glow, VkFormat depth, VkFormat small, VkFormat output);
    ~Space();
    // What of the picture is drawn before the last pass. Needs an idle device.
    struct Targets {
        const vk::Image *gas, *depth, *home, *bloom, *front;
    };
    void bind(const Targets& targets);
    // Works out the images, unless they are there.
    void make();

    // Each inside of a pass. The gas goes into `gas`, `depth` and `home`, with six corners for each of `particles`. The shine
    // is what of the picture is bright enough to spread.
    void drawGas(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& corners, uint32_t particles) const;
    void drawShine(VkCommandBuffer cmd, VkDescriptorSet frame) const { cover(cmd, frame, shine_); }
    void draw(VkCommandBuffer cmd, VkDescriptorSet frame, bool small) const { cover(cmd, frame, small ? small_ : picture_); }

private:
    void cover(VkCommandBuffer cmd, VkDescriptorSet frame, VkPipeline pipeline) const;

    vk::Device& device_;
    VkSampler smooth_, leveled_, around_;  // the last begins again where a block ends
    VkDescriptorSetLayout imagesLayout_, makeLayout_;
    VkPipelineLayout drawPL_, makePL_;
    VkPipeline gas_, shine_, small_, picture_, makeSky_, makeGrain_;
    vk::Image sky_, grain_;
    VkDescriptorPool pool_;
    VkDescriptorSet images_;
};

}  // namespace theia
