// What a scene with stars is drawn with: its gas, its planets and black holes, and the sky behind them, see shaders/space.glsl.
// The light of the Milky Way and the grain of a star's surface are worked out once and kept as images.
#pragma once
#include "gpu/device.h"
#include "shared/render_types.h"

namespace theia {

// Where the spots of a star are. A phone's GPU reads that much faster than what a shader itself holds in store.
void markStars(gpu::FrameUniforms& u);

class Space {
public:
    // `frame`: the set that the renderer has for a frame. `smooth` averages between dots. `small`: the picture before it is
    // brought to the size of the display.
    struct Formats { VkFormat glow, pair, depth, cores, small, output; };
    Space(vk::Device& device, VkDescriptorSetLayout frame, VkSampler smooth, const Formats& formats);
    ~Space();
    // What of the picture is drawn before the last pass. Needs an idle device.
    struct Targets {
        const vk::Image *gas, *depth, *home, *bloom, *near, *own, *where, *wide[3], *spark, *sparkDepth;
    };
    void bind(const Targets& targets);
    // Works out the images, unless they are there.
    void make();

    // Each inside of a pass. The gas goes into `gas`, `depth` and `home`, six `corners` for each particle, as many as `args` says, see
    // GAS_ARGS: first what needs every dot. How far away that is gets kept in `own`. Then, in larger dots, where it is, and all other gas,
    // which is laid over it at last. What of it is seen as single sparks goes into `spark` and `sparkDepth`.
    // `near` takes all that is in front of the sky, one behind the other. The shine is what of that is bright enough to spread. `u` is
    // what the set `frame` holds.
    void drawFine(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& corners, const vk::Buffer& args) const;
    void keepDepth(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& args) const;
    void drawWhere(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& args) const;
    void drawWide(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Image& gas, const vk::Image& where, const vk::Buffer& corners, const vk::Buffer& args) const;
    void layWide(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& args) const;
    void drawSparks(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& corners, const vk::Buffer& args) const;
    void drawNear(VkCommandBuffer cmd, VkDescriptorSet frame, const gpu::FrameUniforms& u, const vk::Image& near) const;
    void drawShine(VkCommandBuffer cmd, VkDescriptorSet frame) const;
    void draw(VkCommandBuffer cmd, VkDescriptorSet frame, const gpu::FrameUniforms& u, uint32_t width, uint32_t height, bool small) const;

private:
    struct Step;
    struct Pass;
    void begin(VkCommandBuffer cmd, VkDescriptorSet frame) const;
    enum class Kind { Fine, Wide, Spark };
    static constexpr uint32_t kKinds = 3;
    void drawParticles(VkCommandBuffer cmd, VkPipeline pipeline, const Pass& pass, Kind kind, const vk::Buffer& corners, const vk::Buffer& args) const;
    enum class If { Wide, Rims };  // there is wide gas, or a whole star is made of that
    void drawAll(VkCommandBuffer cmd, VkPipeline pipeline, uint32_t before, If there, const vk::Buffer& args) const;  // every dot
    void draw(VkCommandBuffer cmd, VkPipeline pipeline, const Step& step, uint32_t corners, uint32_t things = 1, uint32_t first = 0) const;

    vk::Device& device_;
    VkSampler smooth_, leveled_, around_;  // the last begins again where a block ends
    VkDescriptorSetLayout imagesLayout_, makeLayout_;
    VkPipelineLayout drawPL_, makePL_;
    VkPipeline cores_, fine_, spark_, keep_, where_, wideCores_, wide_, layAtop_, layBehind_, eachAtop_, eachBehind_, gas_, air_, globe_, hole_, holes_, shine_, makeSky_, makeGrain_;
    VkPipeline small_[3], picture_[3];  // the last step without a black hole, with one, with several
    vk::Image sky_, grain_;
    VkDescriptorPool pool_;
    VkDescriptorSet images_;
};

}  // namespace theia
