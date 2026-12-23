// HDR renderer: depth-sorted SPH splats, bloom, analytic shells, overlays and text.
#pragma once
#include <memory>
#include <span>

#include "gpu/device.h"
#include "gpu/radix_sort.h"
#include "gpu/sim.h"
#include "shared/render_types.h"

namespace theia {

constexpr uint32_t kFrameSlots = 2;

struct RenderTargetInfo {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    uint32_t width = 0, height = 0;
    VkImageLayout finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
};

struct FontAtlas {
    int width = 0, height = 0;
    const unsigned char* pixels = nullptr;
};

class Renderer {
public:
    enum class Source { Live, Replay };

    Renderer(vk::Device& device, const RadixSortPipelines& sort, VkFormat outputFormat, const FontAtlas& font);
    ~Renderer();

    // All three need an idle device.
    void bindSim(const GpuSim& sim);  // after every change of the particle count
    void setMaterials(std::span<const uint32_t> materialById);  // before the first replay of a run
    void resize(uint32_t outputWidth, uint32_t outputHeight, float scale);

    // Per-slot CPU-visible inputs, safe to write once the slot's fence has signaled.
    struct SlotInputs {
        gpu::FrameUniforms* uniforms;
        gpu::LineSegment* lines;
        gpu::Glyph* glyphs;
        uint8_t* clumpOf;       // clump slot per particle id
        uint32_t *snapA, *snapB;
    };
    static constexpr uint32_t kMaxLines = 12288, kMaxGlyphs = 2048;
    SlotInputs inputs(uint32_t slot);

    struct Counts {
        uint32_t lines = 0, glyphs = 0;
        bool particles = true;
    };
    void recordPrepare(VkCommandBuffer cmd, uint32_t slot, Source source);
    void recordDraw(VkCommandBuffer cmd, uint32_t slot, const RenderTargetInfo& target, const Counts& counts);

    uint32_t sceneWidth() const { return scene_.width; }
    uint32_t sceneHeight() const { return scene_.height; }

private:
    static constexpr int kBloomLevels = 6;
    void releaseTargets();
    void releaseParticles();
    void beginPass(VkCommandBuffer cmd, std::span<const VkImageView> colors, uint32_t w, uint32_t h, bool clear);

    vk::Device& device_;
    const RadixSortPipelines& sortPipelines_;
    VkFormat outputFormat_;
    uint32_t particles_ = 0;

    VkDescriptorSetLayout publishLayout_, liveLayout_, replayLayout_, frameLayout_, imageLayout_, storageLayout_, bloomLayout_;
    VkPipelineLayout publishLivePL_, publishReplayPL_, drawPL_, bloomPL_;
    VkPipeline publishLive_, publishReplay_, splat_, bloomDown_, bloomUp_, composite_, grid_, torus_, line_, text_;
    VkSampler sampler_;
    vk::Image atlas_;

    struct Slot {
        vk::Buffer uniforms, lines, glyphs, clumps, snapA, snapB;
        VkDescriptorSet publish = VK_NULL_HANDLE, live = VK_NULL_HANDLE, replay = VK_NULL_HANDLE,
                        frame = VK_NULL_HANDLE, lineSet = VK_NULL_HANDLE, glyphSet = VK_NULL_HANDLE;
    } slots_[kFrameSlots];
    VkDescriptorPool particlePool_ = VK_NULL_HANDLE, targetPool_ = VK_NULL_HANDLE;
    vk::Buffer ramps_, particlesOut_, indices_, materials_;
    std::unique_ptr<RadixSort> depthSort_;

    vk::Image scene_, depth_, normal_, bloom_[kBloomLevels];
    VkDescriptorSet compositeSet_ = VK_NULL_HANDLE, overlaySet_ = VK_NULL_HANDLE;
    VkDescriptorSet bloomSet_[kBloomLevels + 1]{};  // 0 samples the scene, k samples bloom level k - 1
};

}  // namespace theia
