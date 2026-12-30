// HDR renderer: opaque lit balls, or depth-sorted SPH splats, or a blend of both, then bloom,
// analytic shells, overlays and text. Passes that add nothing at the chosen softness are skipped.
// The balls can be drawn as pieces of the planets that they are part of, see shaders/world.glsl.
#pragma once
#include <memory>
#include <span>

#include "gpu/device.h"
#include "gpu/galaxies.h"
#include "gpu/radix_sort.h"
#include "gpu/sim.h"
#include "gpu/sea.h"
#include "gpu/space.h"
#include "gpu/vapor.h"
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
    // Before the first replay of a run. `measuredRock` as in SimSettings.
    void setMaterials(std::span<const uint32_t> materialById, bool measuredRock);
    void resize(uint32_t outputWidth, uint32_t outputHeight, float scale, float glowScale, bool liquid, bool worlds, bool space, bool galaxies);
    // The surfaces of Earth and Theia, for a pair of planets each. Whether they are not there yet, and makes them.
    bool wantsWorlds(uint32_t seed) const { return worldSeed_ != seed || worldSize_ != wantedWorld_; }
    void makeWorlds(uint32_t seed);
    // What the GPU gave back when it was asked for the surfaces it had just made. Without them no planet can be drawn whole.
    struct Surfaces {
        uint32_t places = 0, looked = 0, wrong = 0, empty = 0;  // how many there are to look at, and what came of it
        bool good() const { return looked == places && wrong <= looked / 200 && empty <= looked / 20; }
    };
    const Surfaces& surfaces() const { return surfaces_; }

    // Per-slot CPU-visible inputs, safe to write once the slot's fence has signaled.
    struct SlotInputs {
        gpu::FrameUniforms* uniforms;
        gpu::LineSegment* lines;
        gpu::Glyph* glyphs;
        uint8_t* clumpOf;       // clump slot per particle id
        uint8_t* crust;         // see core/crust.h, also per particle id
        uint32_t* homes;        // see core/scenario.h, two words for each
        uint32_t *knots, *corners;  // see core/net.h
        uint32_t *snapA, *snapB;
        const vk::Buffer* ground;  // see render_types.h, filled by the GPU while the eye stands on Earth
    };
    static constexpr uint32_t kMaxLines = 12288, kMaxGlyphs = 2048;
    SlotInputs inputs(uint32_t slot);

    struct Counts {
        uint32_t lines = 0, glyphs = 0;
        bool particles = true;
    };
    void recordPrepare(VkCommandBuffer cmd, uint32_t slot, Source source);
    // What a picture is made of, in the order in which the GPU makes it.
    enum class Part { Lists, Cells, Core, Planets, Skin, Glow, Space, Vapor, Shocks, Bloom, Colors, Overlays, Count };
    static constexpr uint32_t kParts = uint32_t(Part::Count);
    static const char* partName(Part part);
    // Leaves the time at the end of every part in `stamps`, from `first` on, also of those that add nothing.
    void recordDraw(VkCommandBuffer cmd, uint32_t slot, const RenderTargetInfo& target, const Counts& counts, VkQueryPool stamps, uint32_t first);

    uint32_t sceneWidth() const { return width_; }
    uint32_t sceneHeight() const { return height_; }
    const vk::Image& soft() const { return scene_; }  // the picture of all that is blurry
    const vk::Buffer& particles() const { return particlesOut_; }  // as recordPrepare() has left them, for tests
    uint32_t dustHeight() const { return galaxies_->dustHeight(); }  // of the picture of what is between the stars of galaxies

private:
    struct Slot;
    static constexpr int kBloomLevels = 6;
    void releaseTargets();
    void releaseParticles();
    void beginPass(VkCommandBuffer cmd, std::span<const VkImageView> colors, uint32_t w, uint32_t h, bool clear,
                   VkImageView depth = VK_NULL_HANDLE, bool keepDepth = true, bool clearDepth = true);
    void drawShadows(VkCommandBuffer cmd, const Slot& s);
    void drawBalls(VkCommandBuffer cmd, const Slot& s, int layer, bool particles);
    void drawSkin(VkCommandBuffer cmd, const Slot& s, int layer);
    void drawFront(VkCommandBuffer cmd, const Slot& s, bool particles);
    void drawVapor(VkCommandBuffer cmd, const Slot& s, bool particles);
    void drawGas(VkCommandBuffer cmd, const Slot& s);

    vk::Device& device_;
    const RadixSortPipelines& sortPipelines_;
    uint32_t particles_ = 0;
    bool measuredRock_ = false;

    VkDescriptorSetLayout publishLayout_, liveLayout_, replayLayout_, frameLayout_, imageLayout_, depthLayout_, storageLayout_, bloomLayout_, worldLayout_, coreLayout_, bakeLayout_;
    VkPipelineLayout publishLivePL_, publishReplayPL_, drawPL_, bloomPL_, tilePL_, bakePL_;
    VkPipeline publishLive_, publishReplay_, publishReplayRock_, publishLiveGas_, publishReplayGas_, lamps_, worldFit_, starFit_, gasOrder_, worldNet_, worldPieces_, worldBake_, worldRelief_, worldCoarsen_, worldCheck_, shadow_, ball_, ballGlowing_, tile_, tileGlowing_, shard_, shardGlowing_, shardFind_, shardFound_, shardFoundGlowing_, net_, netGlowing_, land_, landGlowing_, shock_, rain_, blast_, skinAcross_, skinDown_, splat_, bloomSource_, bloomDown_, bloomUp_, composite_, compositeBalls_, smooth_, grow_, grid_, torus_, line_, text_;
    VkSampler sampler_, nearest_, boxSampler_;
    VkFormat ballFormat_;
    vk::Image atlas_, shadowMap_;

    struct Slot {
        vk::Buffer uniforms, lines, glyphs, ground, clumps, crust, homes, knots, corners, fits, net, snapA, snapB;
        VkDescriptorSet publish = VK_NULL_HANDLE, live = VK_NULL_HANDLE, replay = VK_NULL_HANDLE,
                        frame = VK_NULL_HANDLE, lineSet = VK_NULL_HANDLE, glyphSet = VK_NULL_HANDLE;
    } slots_[kFrameSlots];
    VkDescriptorPool particlePool_ = VK_NULL_HANDLE, targetPool_ = VK_NULL_HANDLE;
    vk::Buffer ramps_, particlesOut_, indices_, materials_, visible_, drawArgs_, lampGrid_;
    std::unique_ptr<RadixSort> depthSort_;
    std::unique_ptr<Vapor> vapor_;
    std::unique_ptr<Space> space_;
    std::unique_ptr<Sea> sea_;
    std::unique_ptr<Galaxies> galaxies_;

    vk::Image worlds_[4];  // paint and slopes of Earth, then of Theia
    uint32_t worldSeed_ = 0, worldSize_ = 0, wantedWorld_ = 0;  // size 0: none yet
    Surfaces surfaces_;
    VkDescriptorPool worldPool_ = VK_NULL_HANDLE;
    VkDescriptorSet worldSet_ = VK_NULL_HANDLE;

    uint32_t width_ = 0, height_ = 0;  // of the ball layers
    vk::Image who_;  // which rock is in front, one more than its particle
    vk::Image ballColor_[2], ballDepth_[2], ldr_;  // rock and iron, then both tone-mapped
    // The liquid skin, only while it is chosen: glow of the balls, then the shape and glow of each layer's
    // surface at most at half the display size, and one pair in between.
    bool liquid_ = false, tiled_ = false;
    VkDescriptorSet coreSet_[2]{};  // what a piece of a planet looks through to: nothing, or the iron layer
    vk::Image ballGlow_[2], skinShape_[3], skinGlow_[3];
    vk::Image scene_, depth_, normal_, bloom_[kBloomLevels];  // the soft volume, at most half the display size
    vk::Image front_;  // light of shock fronts, half of that
    vk::Image cloud_;  // light of the vapor and how much of the rest it lets through, as large
    // Of a scene with stars, as large as the ball layers: all that is in front of the sky. Then in dots WIDE_DOTS times as large as the
    // glow: where that is, and what of it is wide, its light, depth and home, see gas_wide.frag. For each size what hides the rest. And
    // how far away the gas is that needs every dot, see gas_keep.frag.
    vk::Image near_, gasWhere_, gasWide_[3], gasCores_, wideCores_, gasOwn_;
    VkDescriptorSet compositeSet_ = VK_NULL_HANDLE, overlaySet_ = VK_NULL_HANDLE, depthSet_ = VK_NULL_HANDLE, ldrSet_ = VK_NULL_HANDLE, skinSet_[3]{};
    VkDescriptorSet bloomSet_[kBloomLevels + 1]{};  // 0 samples the scene, k samples bloom level k - 1
};

}  // namespace theia
