#include "gpu/renderer.h"

#include <bit>
#include <chrono>
#include <cstring>
#include <iterator>
#include <numeric>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/palette.h"

namespace theia {
namespace {

constexpr VkFormat kHdr = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kDepth = VK_FORMAT_R16_SFLOAT;
constexpr VkFormat kCores = VK_FORMAT_D16_UNORM;
constexpr VkFormat kPair = VK_FORMAT_R16G16_SFLOAT;
constexpr VkFormat kBallDepth = VK_FORMAT_D32_SFLOAT;
constexpr VkFormat kShadow = VK_FORMAT_D16_UNORM;
constexpr VkFormat kWho = VK_FORMAT_R32_UINT;
constexpr uint32_t kLampCells = LAMP_CELLS * LAMP_CELLS * LAMP_CELLS;
constexpr VkFormat kLdr = VK_FORMAT_R8G8B8A8_UNORM;
constexpr float kSoftScale = 0.5f;  // the glow is blurry by nature and gains nothing from more pixels
constexpr uint32_t kImages = 14;  // that a pass which reads the picture can see
constexpr uint32_t kLists = 9;  // of balls to draw, see publish_common.glsl. The last four: rock and iron that the net does
                                // not show, pieces of crust and then what is loose
static_assert(VAPOR_ARGS * 4 == kLists * sizeof(VkDrawIndexedIndirectCommand) && VAPOR_LIST == kLists + 1 && SEA_LIST == VAPOR_LIST + 2 && SEA_ARGS == VAPOR_ARGS + 4 && GAS_ARGS == SEA_ARGS + 4);
constexpr uint32_t kTorusVertices = 160 * 14 * 6;
constexpr auto STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
constexpr auto UNIFORM = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
constexpr auto IMAGE = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkPipelineStageFlags2 FRAGMENT = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
constexpr VkPipelineStageFlags2 COLOR_OUT = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
constexpr VkPipelineStageFlags2 DEPTH_TESTS =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr VkImageAspectFlags DEPTH = VK_IMAGE_ASPECT_DEPTH_BIT;

struct Bake { uint32_t seed, theia, side, size, from, to, level; };  // see box.glsl
struct Found { uint32_t looked, empty, byLevel[MAP_LEVELS], byColumn[8]; };  // see world_check.comp
std::string listed(std::span<const uint32_t> numbers) {
    std::string s;
    for (uint32_t n : numbers) s += (s.empty() ? "" : " ") + std::to_string(n);
    return s;
}

// Shocks and falling rock have a picture of their own, see particle.glsl.
bool frontsDrawn(const gpu::FrameUniforms& u) { return u.shock.y > 0 || u.rain.x > 0; }

void toAttachment(VkCommandBuffer cmd, const vk::Image& im, bool keep) {
    vk::transition(cmd, im.handle, keep ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, FRAGMENT, VK_ACCESS_2_SHADER_READ_BIT, COLOR_OUT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
}
void toSampled(VkCommandBuffer cmd, const vk::Image& im) {
    vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   COLOR_OUT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, FRAGMENT, VK_ACCESS_2_SHADER_READ_BIT);
}
void toDepthAttachment(VkCommandBuffer cmd, const vk::Image& im) {
    vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, FRAGMENT,
                   VK_ACCESS_2_SHADER_READ_BIT, DEPTH_TESTS,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, DEPTH);
}
// One that nothing looks at after its pass.
void toOwnDepth(VkCommandBuffer cmd, const vk::Image& im) {
    vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, DEPTH_TESTS,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, DEPTH_TESTS,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, DEPTH);
}
// One that a second pass goes on with.
void betweenDepthPasses(VkCommandBuffer cmd, const vk::Image& im) {
    constexpr VkAccessFlags2 kBoth = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                   DEPTH_TESTS, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, DEPTH_TESTS, kBoth, DEPTH);
}
void toSampledDepth(VkCommandBuffer cmd, const vk::Image& im) {
    vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   DEPTH_TESTS, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, FRAGMENT, VK_ACCESS_2_SHADER_READ_BIT, DEPTH);
}

}  // namespace

Renderer::Renderer(vk::Device& device, const RadixSortPipelines& sort, VkFormat outputFormat, const FontAtlas& font)
    : device_(device), sortPipelines_(sort) {
    auto layout = [&](std::initializer_list<VkDescriptorType> types, VkShaderStageFlags stages) {
        std::vector<VkDescriptorSetLayoutBinding> b;
        for (VkDescriptorType t : types) b.push_back({uint32_t(b.size()), t, 1, stages, nullptr});
        return device.createSetLayout(b);
    };
    constexpr VkShaderStageFlags CS = VK_SHADER_STAGE_COMPUTE_BIT, FS = VK_SHADER_STAGE_FRAGMENT_BIT,
                                 VS = VK_SHADER_STAGE_VERTEX_BIT;
    publishLayout_ = layout({UNIFORM, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE}, CS);
    liveLayout_ = layout({STORAGE, STORAGE}, CS);
    replayLayout_ = layout({UNIFORM, STORAGE, STORAGE, STORAGE, STORAGE}, CS);
    frameLayout_ = layout({UNIFORM, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, IMAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE}, VS | FS);
    imageLayout_ = layout({IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE, IMAGE}, FS);
    const VkDescriptorSetLayoutBinding depths[] = {{5, IMAGE, 1, FS, nullptr}, {7, IMAGE, 1, FS, nullptr}};  // as in balls.glsl
    depthLayout_ = device.createSetLayout(depths);
    storageLayout_ = layout({STORAGE}, VS);
    bloomLayout_ = layout({IMAGE}, FS);
    worldLayout_ = layout({IMAGE, IMAGE, IMAGE, IMAGE}, FS);
    coreLayout_ = layout({IMAGE, IMAGE, IMAGE}, FS);
    bakeLayout_ = layout({STORAGE, STORAGE, STORAGE, STORAGE, IMAGE, IMAGE}, CS);
    const VkDescriptorSetLayout live[] = {publishLayout_, liveLayout_}, replay[] = {publishLayout_, replayLayout_};
    const VkDescriptorSetLayout draw[] = {frameLayout_, imageLayout_, storageLayout_}, tiles[] = {frameLayout_, worldLayout_, coreLayout_};
    publishLivePL_ = device.createPipelineLayout(live, 0, CS);
    publishReplayPL_ = device.createPipelineLayout(replay, 0, CS);
    drawPL_ = device.createPipelineLayout(draw, 0, VS | FS);
    bloomPL_ = device.createPipelineLayout({&bloomLayout_, 1}, 16, FS);
    tilePL_ = device.createPipelineLayout(tiles, 0, VS | FS);
    bakePL_ = device.createPipelineLayout({&bakeLayout_, 1}, sizeof(Bake), CS);

    publishLive_ = device.createCompute("publish_live.comp", publishLivePL_);
    publishReplay_ = device.createCompute("publish_replay.comp", publishReplayPL_);
    publishReplayRock_ = device.createCompute("publish_replay_rock.comp", publishReplayPL_);
    publishLiveGas_ = device.createCompute("publish_live_gas.comp", publishLivePL_);
    publishReplayGas_ = device.createCompute("publish_replay_gas.comp", publishReplayPL_);
    lamps_ = device.createCompute("lamps.comp", publishLivePL_);
    worldFit_ = device.createCompute("world_fit.comp", publishLivePL_);
    starFit_ = device.createCompute("star_fit.comp", publishLivePL_);
    gasOrder_ = device.createCompute("gas_order.comp", publishLivePL_);
    sparkCount_ = device.createCompute("spark_count.comp", publishLivePL_);
    worldNet_ = device.createCompute("world_net.comp", publishLivePL_);
    worldPieces_ = device.createCompute("world_pieces.comp", publishLivePL_);
    worldBake_ = device.createCompute("world_bake.comp", bakePL_);
    worldRelief_ = device.createCompute("world_relief.comp", bakePL_);
    worldCoarsen_ = device.createCompute("world_coarsen.comp", bakePL_);
    worldCheck_ = device.createCompute("world_check.comp", bakePL_);
    using Blend = vk::Device::GraphicsDesc::Blend;
    vk::Device::GraphicsDesc shadow{"shadow.vert", "shadow.frag", drawPL_, {}, Blend::None};
    shadow.depthFormat = kShadow;
    shadow_ = device.createGraphics(shadow);
    constexpr VkFormatFeatureFlags kDrawn = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    ballFormat_ = device.supports(VK_FORMAT_B10G11R11_UFLOAT_PACK32, kDrawn) ? VK_FORMAT_B10G11R11_UFLOAT_PACK32 : kHdr;
    vk::Device::GraphicsDesc ball{"ball.vert", "ball.frag", drawPL_, {ballFormat_}, Blend::None};
    ball.depthFormat = kBallDepth;
    ball_ = device.createGraphics(ball);
    vk::Device::GraphicsDesc tile{"tile.vert", "tile.frag", tilePL_, {ballFormat_}, Blend::None};
    tile.depthFormat = kBallDepth;
    tile_ = device.createGraphics(tile);
    vk::Device::GraphicsDesc shard{"shard.vert", "shard.frag", tilePL_, {ballFormat_}, Blend::None};
    shard.depthFormat = kBallDepth;
    shard_ = device.createGraphics(shard);
    vk::Device::GraphicsDesc find{"shard_find.vert", "shard_find.frag", tilePL_, {kWho}, Blend::None}, found{"shard.vert", "shard_found.frag", tilePL_, {ballFormat_}, Blend::None};
    find.depthFormat = found.depthFormat = kBallDepth;
    found.depthWritten = false;
    shardFind_ = device.createGraphics(find);
    shardFound_ = device.createGraphics(found);
    vk::Device::GraphicsDesc net{"net.vert", "net.frag", tilePL_, {ballFormat_}, Blend::None};
    net.depthFormat = kBallDepth;
    net.frontOnly = true;
    net_ = device.createGraphics(net);
    vk::Device::GraphicsDesc land{"land.vert", "land.frag", tilePL_, {ballFormat_}, Blend::None};
    land.depthFormat = kBallDepth;
    land_ = device.createGraphics(land);
    ball.colorFormats.push_back(ballFormat_);
    tile.colorFormats.push_back(ballFormat_);
    net.colorFormats.push_back(ballFormat_);
    land.colorFormats.push_back(ballFormat_);
    shard.colorFormats.push_back(ballFormat_);
    found.colorFormats.push_back(ballFormat_);
    ballGlowing_ = device.createGraphics(ball);
    tileGlowing_ = device.createGraphics(tile);
    netGlowing_ = device.createGraphics(net);
    landGlowing_ = device.createGraphics(land);
    shardGlowing_ = device.createGraphics(shard);
    shardFoundGlowing_ = device.createGraphics(found);
    skinAcross_ = device.createGraphics({"fullscreen.vert", "skin_across.frag", drawPL_, {kHdr, ballFormat_}, Blend::None});
    skinDown_ = device.createGraphics({"fullscreen.vert", "skin_down.frag", drawPL_, {kHdr, ballFormat_}, Blend::None});
    splat_ = device.createGraphics({"splat.vert", "splat.frag", drawPL_, {kHdr, kDepth, kHdr}, Blend::Premultiplied});
    shock_ = device.createGraphics({"shock.vert", "shock.frag", drawPL_, {kHdr}, Blend::Additive});
    rain_ = device.createGraphics({"rain.vert", "rain.frag", drawPL_, {kHdr}, Blend::Additive});
    blast_ = device.createGraphics({"fullscreen.vert", "blast.frag", drawPL_, {kHdr}, Blend::Additive});
    bloomSource_ = device.createGraphics({"fullscreen.vert", "bloom_source.frag", drawPL_, {kHdr}, Blend::None});
    bloomDown_ = device.createGraphics({"fullscreen.vert", "bloom_down.frag", bloomPL_, {kHdr}, Blend::None});
    bloomUp_ = device.createGraphics({"fullscreen.vert", "bloom_up.frag", bloomPL_, {kHdr}, Blend::Additive});
    composite_ = device.createGraphics({"fullscreen.vert", "composite.frag", drawPL_, {outputFormat}, Blend::None});
    compositeBalls_ = device.createGraphics({"fullscreen.vert", "composite.frag", drawPL_, {kLdr}, Blend::None});
    smooth_ = device.createGraphics({"fullscreen.vert", "smooth.frag", bloomPL_, {outputFormat}, Blend::None});
    grow_ = device.createGraphics({"fullscreen.vert", "space_grow.frag", bloomPL_, {outputFormat}, Blend::None});
    grid_ = device.createGraphics({"grid.vert", "grid.frag", drawPL_, {outputFormat}, Blend::Premultiplied});
    torus_ = device.createGraphics({"torus.vert", "torus.frag", drawPL_, {outputFormat}, Blend::Premultiplied});
    line_ = device.createGraphics({"line.vert", "line.frag", drawPL_, {outputFormat}, Blend::Premultiplied});
    text_ = device.createGraphics({"text.vert", "text.frag", drawPL_, {outputFormat}, Blend::Premultiplied});

    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(device.handle(), &si, nullptr, &sampler_);
    VkSamplerCreateInfo box = si;
    box.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    box.maxLod = VK_LOD_CLAMP_NONE;
    box.anisotropyEnable = device.anisotropy() > 1;
    box.maxAnisotropy = std::min(device.anisotropy(), 4.0f);
    vkCreateSampler(device.handle(), &box, nullptr, &boxSampler_);
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    vkCreateSampler(device.handle(), &si, nullptr, &nearest_);

    ramps_ = device.createBuffer(sizeof(Palette::ramps), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
    std::memcpy(ramps_.map, palette().ramps.data(), sizeof(Palette::ramps));
    vapor_ = std::make_unique<Vapor>(device, publishLayout_, frameLayout_, depthLayout_, ramps_, sampler_, kHdr);
    space_ = std::make_unique<Space>(device, frameLayout_, sampler_, Space::Formats{kHdr, kPair, kDepth, kCores, kLdr, outputFormat});
    sea_ = std::make_unique<Sea>(device, publishLayout_, frameLayout_, worldLayout_, coreLayout_, ballFormat_, kBallDepth);
    drawArgs_ = device.createBuffer(4 * (GAS_ARGS + GAS_ARGS_WORDS),
                                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                        VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                    vk::Memory::Device);

    lampGrid_ = device.createBuffer(4 * (LAMP_HEAD + MAX_LAMPS * LAMP_WORDS + kLampCells * LAMP_CELL_WORDS),
                                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Device);
    for (Slot& s : slots_) {
        // One for every slot, or a new frame would have to wait until the one before it is drawn.
        s.fits = device.createBuffer(16 * std::max(FITS * FIT_VECS, MAX_STARS * STAR_VECS + 1), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Device);
        s.net = device.createBuffer(NET_KNOTS * sizeof(gpu::NetKnot), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Device);
        s.knots = device.createBuffer(NET_KNOTS * NET_WORDS * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
        s.corners = device.createBuffer(NET_CORNERS * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, vk::Memory::Upload);
    }
    shadowMap_ = device.createImage(SHADOW_SIZE, SHADOW_SIZE, kShadow,
                                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    atlas_ = device.createImage(uint32_t(font.width), uint32_t(font.height), VK_FORMAT_R8_UNORM,
                                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    vk::Buffer staging = device.createBuffer(VkDeviceSize(font.width) * uint32_t(font.height),
                                             VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Upload);
    std::memcpy(staging.map, font.pixels, size_t(font.width) * size_t(font.height));
    device.immediate([&](VkCommandBuffer cmd) {
        vk::transition(cmd, atlas_.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {atlas_.width, atlas_.height, 1};
        vkCmdCopyBufferToImage(cmd, staging.handle, atlas_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        vk::transition(cmd, atlas_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, FRAGMENT,
                       VK_ACCESS_2_SHADER_READ_BIT);
        vk::transition(cmd, shadowMap_.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_PIPELINE_STAGE_2_NONE, 0, FRAGMENT, VK_ACCESS_2_SHADER_READ_BIT, DEPTH);
    });
    device.destroy(staging);

    for (Slot& s : slots_) {
        s.uniforms = device.createBuffer(sizeof(gpu::FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, vk::Memory::Upload);
        s.lines = device.createBuffer(sizeof(gpu::LineSegment) * kMaxLines, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
        s.glyphs = device.createBuffer(sizeof(gpu::Glyph) * kMaxGlyphs, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
        s.ground = device.createBuffer(4 * (SKY_OFFSET + SKY_WORDS), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Readback);
    }
}

Renderer::~Renderer() {
    releaseTargets();
    releaseParticles();
    vapor_.reset();
    space_.reset();
    sea_.reset();
    const VkDevice d = device_.handle();
    for (Slot& s : slots_)
        for (vk::Buffer* b : {&s.uniforms, &s.lines, &s.glyphs, &s.ground}) device_.destroy(*b);
    device_.destroy(ramps_);
    device_.destroy(drawArgs_);
    device_.destroy(lampGrid_);
    for (Slot& s : slots_)
        for (vk::Buffer* b : {&s.fits, &s.net, &s.knots, &s.corners}) device_.destroy(*b);
    for (vk::Image& b : worlds_) device_.destroy(b);
    if (worldPool_) vkDestroyDescriptorPool(d, worldPool_, nullptr);
    vkDestroySampler(d, boxSampler_, nullptr);
    device_.destroy(atlas_);
    device_.destroy(shadowMap_);
    vkDestroySampler(d, sampler_, nullptr);
    vkDestroySampler(d, nearest_, nullptr);
    for (VkPipeline p : {publishLive_, publishReplay_, publishReplayRock_, publishLiveGas_, publishReplayGas_, lamps_, worldFit_, starFit_, gasOrder_, sparkCount_, worldNet_, worldPieces_, worldBake_, worldRelief_, worldCoarsen_, worldCheck_, shadow_, ball_, ballGlowing_, tile_, tileGlowing_, shard_, shardGlowing_, shardFind_, shardFound_, shardFoundGlowing_, net_, netGlowing_, land_, landGlowing_, shock_, rain_, blast_, skinAcross_, skinDown_, splat_, bloomSource_, bloomDown_, bloomUp_, composite_,
                         compositeBalls_, smooth_, grow_, grid_, torus_, line_, text_})
        vkDestroyPipeline(d, p, nullptr);
    for (VkPipelineLayout l : {publishLivePL_, publishReplayPL_, drawPL_, bloomPL_, tilePL_, bakePL_}) vkDestroyPipelineLayout(d, l, nullptr);
    for (VkDescriptorSetLayout l : {publishLayout_, liveLayout_, replayLayout_, frameLayout_, imageLayout_, depthLayout_, storageLayout_, bloomLayout_, worldLayout_, coreLayout_, bakeLayout_})
        vkDestroyDescriptorSetLayout(d, l, nullptr);
}

void Renderer::releaseParticles() {
    depthSort_.reset();
    if (particlePool_) vkDestroyDescriptorPool(device_.handle(), particlePool_, nullptr);
    particlePool_ = VK_NULL_HANDLE;
    for (vk::Buffer* b : {&particlesOut_, &indices_, &materials_, &visible_}) device_.destroy(*b);
    for (Slot& s : slots_)
        for (vk::Buffer* b : {&s.clumps, &s.crust, &s.homes, &s.snapA, &s.snapB}) device_.destroy(*b);
}

void Renderer::setMaterials(std::span<const uint32_t> materialById, bool measuredRock) {
    measuredRock_ = measuredRock;
    auto* mats = materials_.as<uint8_t>();
    for (uint32_t i = 0; i < particles_; ++i) mats[i] = uint8_t(materialById[i]);
}

void Renderer::bindSim(const GpuSim& sim) {
    const uint32_t n = sim.particles();
    if (n != particles_) {
        releaseParticles();
        particles_ = n;
        constexpr VkBufferUsageFlags kStorage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        particlesOut_ = device_.createBuffer(VkDeviceSize(n) * sizeof(gpu::RenderParticle), kStorage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Device);
        visible_ = device_.createBuffer(VkDeviceSize(n) * 4 * std::max(SEA_LIST + 2, 2 * SPLAT_WORDS), kStorage, vk::Memory::Device);
        materials_ = device_.createBuffer(n + 4, kStorage, vk::Memory::Upload);
        // Star gas has two entries for each particle, see gas_order.comp.
        indices_ = device_.createBuffer(VkDeviceSize(n) * 48, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, vk::Memory::Upload);
        auto* idx = indices_.as<uint32_t>();
        for (uint32_t q = 0; q < 2 * n; ++q)
            for (uint32_t k : {0u, 1u, 2u, 2u, 1u, 3u}) *idx++ = q * 4 + k;
        depthSort_ = std::make_unique<RadixSort>(device_, sortPipelines_, 2 * n, 18);
        for (Slot& s : slots_) {
            s.clumps = device_.createBuffer(n + 4, kStorage, vk::Memory::Upload);
            s.crust = device_.createBuffer(n + 4, kStorage, vk::Memory::Upload);
            s.homes = device_.createBuffer(VkDeviceSize(n) * 8, kStorage, vk::Memory::Upload);
            s.snapA = device_.createBuffer(VkDeviceSize(n) * SNAPSHOT_WORDS * 4, kStorage, vk::Memory::Upload);
            s.snapB = device_.createBuffer(VkDeviceSize(n) * SNAPSHOT_WORDS * 4, kStorage, vk::Memory::Upload);
        }
    }
    if (particlePool_) vkDestroyDescriptorPool(device_.handle(), particlePool_, nullptr);
    particlePool_ = device_.createPool(6 * kFrameSlots, 35 * kFrameSlots, 4 * kFrameSlots, kFrameSlots);
    const GpuSim::View v = sim.view();
    for (Slot& s : slots_) {
        s.publish = device_.allocateSet(particlePool_, publishLayout_);
        const vk::Binding p[] = {{0, UNIFORM, &s.uniforms}, {1, STORAGE, &particlesOut_},
                                 {2, STORAGE, &depthSort_->inputKeys()}, {3, STORAGE, &depthSort_->inputValues()},
                                 {4, STORAGE, &visible_}, {5, STORAGE, &drawArgs_}, {6, STORAGE, &s.ground},
                                 {7, STORAGE, &lampGrid_}, {8, STORAGE, &ramps_}, {9, STORAGE, &s.crust},
                                 {10, STORAGE, &s.homes}, {11, STORAGE, &s.fits}, {12, STORAGE, &s.knots},
                                 {13, STORAGE, &s.corners}, {14, STORAGE, &s.net}};
        device_.write(s.publish, p);
        s.live = device_.allocateSet(particlePool_, liveLayout_);
        const vk::Binding l[] = {{0, STORAGE, v.path}, {1, STORAGE, &s.clumps}};
        device_.write(s.live, l);
        s.replay = device_.allocateSet(particlePool_, replayLayout_);
        const vk::Binding r[] = {{0, UNIFORM, v.config}, {1, STORAGE, &s.snapA}, {2, STORAGE, &s.snapB},
                                 {3, STORAGE, &materials_}, {4, STORAGE, v.cold}};
        device_.write(s.replay, r);
        s.frame = device_.allocateSet(particlePool_, frameLayout_);
        vk::Binding f[] = {{0, UNIFORM, &s.uniforms}, {1, STORAGE, &particlesOut_},
                           {2, STORAGE, &depthSort_->outputValues()}, {3, STORAGE, &ramps_},
                           {4, STORAGE, &visible_}, {5, STORAGE, &lampGrid_}, {6, IMAGE},
                           {7, STORAGE, &s.homes}, {8, STORAGE, &s.fits}, {9, STORAGE, &s.knots},
                           {10, STORAGE, &s.net}, {11, STORAGE, &s.corners}};
        f[6].image = &shadowMap_;
        f[6].sampler = nearest_;
        device_.write(s.frame, f);
        s.lineSet = device_.allocateSet(particlePool_, storageLayout_);
        const vk::Binding lb[] = {{0, STORAGE, &s.lines}};
        device_.write(s.lineSet, lb);
        s.glyphSet = device_.allocateSet(particlePool_, storageLayout_);
        const vk::Binding gb[] = {{0, STORAGE, &s.glyphs}};
        device_.write(s.glyphSet, gb);
    }
}

void Renderer::releaseTargets() {
    if (targetPool_) vkDestroyDescriptorPool(device_.handle(), targetPool_, nullptr);
    targetPool_ = VK_NULL_HANDLE;
    device_.destroy(scene_);
    device_.destroy(depth_);
    device_.destroy(normal_);
    device_.destroy(front_);
    device_.destroy(cloud_);
    device_.destroy(near_);
    device_.destroy(gasWhere_);
    for (vk::Image& b : gasWide_) device_.destroy(b);
    device_.destroy(gasCores_);
    device_.destroy(wideCores_);
    device_.destroy(gasOwn_);
    device_.destroy(spark_);
    device_.destroy(sparkDepth_);
    for (vk::Image& b : bloom_) device_.destroy(b);
    for (vk::Image& b : ballColor_) device_.destroy(b);
    for (vk::Image& b : ballDepth_) device_.destroy(b);
    for (auto* group : {skinShape_, skinGlow_})
        for (int i = 0; i < 3; ++i) device_.destroy(group[i]);
    for (vk::Image& b : ballGlow_) device_.destroy(b);
    device_.destroy(who_);
    device_.destroy(ldr_);
}

void Renderer::resize(uint32_t outW, uint32_t outH, float scale, float glowScale, bool liquid, bool worlds, bool space) {
    auto sized = [](uint32_t full, float s) { return std::max(16u, uint32_t(float(full) * s)); };
    const uint32_t bw = sized(outW, scale), bh = sized(outH, scale);
    // A planet can fill the picture, and one side of the box then covers most of it.
    wantedWorld_ = std::clamp(std::bit_ceil(std::max(outW, outH) / 2), 64u, 1024u);
    const float soft = std::min(glowScale, kSoftScale);
    const uint32_t w = sized(outW, soft), h = sized(outH, soft);
    if (bw == width_ && bh == height_ && w == scene_.width && h == scene_.height && liquid == liquid_ && worlds == tiled_ &&
        space == bool(near_.handle)) return;
    releaseTargets();
    tiled_ = worlds;
    width_ = bw;
    height_ = bh;
    constexpr VkImageUsageFlags kUse = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    scene_ = device_.createImage(w, h, kHdr, kUse);
    depth_ = device_.createImage(w, h, space ? kHdr : kDepth, kUse);  // what is laid behind the gas of stars needs its opacity here too
    normal_ = device_.createImage(w, h, kHdr, kUse);
    front_ = device_.createImage((w + 1) / 2, (h + 1) / 2, kHdr, kUse);
    cloud_ = device_.createImage((w + 1) / 2, (h + 1) / 2, kHdr, kUse);
    for (int i = 0; i < kBloomLevels; ++i) bloom_[i] = device_.createImage(w >> (i + 1), h >> (i + 1), kHdr, kUse);

    for (int i = 0; i < 2; ++i) {
        ballColor_[i] = device_.createImage(bw, bh, ballFormat_, kUse);
        ballDepth_[i] = device_.createImage(bw, bh, kBallDepth,
                                            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    }
    ldr_ = device_.createImage(bw, bh, kLdr, kUse);
    if (worlds) who_ = device_.createImage(bw, bh, kWho, kUse);
    if (space) {
        // One dot more on each side: between dots a curve goes through the neighbors.
        const uint32_t gw = (w + WIDE_DOTS - 1) / WIDE_DOTS + 2, gh = (h + WIDE_DOTS - 1) / WIDE_DOTS + 2;
        near_ = device_.createImage(bw, bh, kHdr, kUse);
        gasWhere_ = device_.createImage(gw, gh, kHdr, kUse);
        for (int i = 0; i < 3; ++i) gasWide_[i] = device_.createImage(WIDE_PARTS * gw, gh, i == 1 ? kPair : kHdr, kUse);
        gasCores_ = device_.createImage(w, h, kCores, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        wideCores_ = device_.createImage(WIDE_PARTS * gw, gh, kCores, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        gasOwn_ = device_.createImage(w, h, kHdr, kUse);
        spark_ = device_.createImage(bw, bh, kHdr, kUse);
        sparkDepth_ = device_.createImage(bw, bh, kDepth, kUse);
    }
    liquid_ = liquid;
    if (liquid) {
        for (vk::Image& im : ballGlow_) im = device_.createImage(bw, bh, ballFormat_, kUse);
        for (vk::Image& im : skinShape_) im = device_.createImage(w, h, kHdr, kUse);
        for (vk::Image& im : skinGlow_) im = device_.createImage(w, h, ballFormat_, kUse);
    }
    // Skipped passes leave their images untouched, yet every image stays bound.
    device_.immediate([&](VkCommandBuffer cmd) {
        auto ready = [&](const vk::Image& im, VkImageAspectFlags aspect) {
            vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                           VK_PIPELINE_STAGE_2_NONE, 0, FRAGMENT, VK_ACCESS_2_SHADER_READ_BIT, aspect);
        };
        for (const vk::Image* im : {&scene_, &depth_, &normal_, &front_, &cloud_, &ballColor_[0], &ballColor_[1], &ldr_})
            ready(*im, VK_IMAGE_ASPECT_COLOR_BIT);
        for (const vk::Image& im : bloom_) ready(im, VK_IMAGE_ASPECT_COLOR_BIT);
        for (const vk::Image& im : ballDepth_) ready(im, DEPTH);
        if (worlds) ready(who_, VK_IMAGE_ASPECT_COLOR_BIT);
        if (space)
            for (const vk::Image* im : {&near_, &gasOwn_, &gasWhere_, &gasWide_[0], &gasWide_[1], &gasWide_[2], &spark_, &sparkDepth_}) ready(*im, VK_IMAGE_ASPECT_COLOR_BIT);
        if (!liquid) return;
        for (const vk::Image& im : ballGlow_) ready(im, VK_IMAGE_ASPECT_COLOR_BIT);
        for (const vk::Image& im : skinShape_) ready(im, VK_IMAGE_ASPECT_COLOR_BIT);
        for (const vk::Image& im : skinGlow_) ready(im, VK_IMAGE_ASPECT_COLOR_BIT);
    });

    targetPool_ = device_.createPool(kBloomLevels + 10, 0, 0, kBloomLevels + 10 + 5 * kImages);
    auto bindImages = [&](const vk::Image& third) {
        const VkDescriptorSet set = device_.allocateSet(targetPool_, imageLayout_);
        // Without a skin nothing looks at its four, but something has to be there. Among stars the first two are their sparks.
        const vk::Image *none = &scene_, *shape = liquid ? skinShape_ : nullptr, *glow = liquid ? skinGlow_ : nullptr;
        const vk::Image* images[kImages] = {&scene_, &depth_, &third, &normal_,
                                            &ballColor_[0], &ballDepth_[0], &ballColor_[1], &ballDepth_[1],
                                            shape ? &shape[0] : space ? &spark_ : none, glow ? &glow[0] : space ? &sparkDepth_ : none,
                                            shape ? &shape[1] : none, glow ? &glow[1] : none, &front_, &cloud_};
        vk::Binding b[kImages];
        for (uint32_t i = 0; i < kImages; ++i) {
            b[i] = {i, IMAGE};
            b[i].image = images[i];
            b[i].sampler = i < 4 || i >= 8 ? sampler_ : nearest_;  // averaging over ball edges would invent depths
        }
        device_.write(set, b);
        return set;
    };
    compositeSet_ = bindImages(bloom_[0]);
    overlaySet_ = bindImages(atlas_);
    depthSet_ = device_.allocateSet(targetPool_, depthLayout_);
    vk::Binding depths[] = {{5, IMAGE}, {7, IMAGE}};
    for (int i = 0; i < 2; ++i) {
        depths[i].image = &ballDepth_[i];
        depths[i].sampler = nearest_;
    }
    device_.write(depthSet_, depths);
    // What the skin's two passes read: the balls of either layer, then the pair in between.
    for (int i = 0; liquid && i < 3; ++i) {
        skinSet_[i] = device_.allocateSet(targetPool_, imageLayout_);
        vk::Binding b[3] = {{0, IMAGE}, {1, IMAGE}, {2, IMAGE}};
        b[0].image = i < 2 ? &ballDepth_[i] : &skinShape_[2];
        b[1].image = i < 2 ? &ballGlow_[i] : &skinGlow_[2];
        b[2].image = &ballDepth_[i == 0 ? 1 : 0];
        for (vk::Binding& k : b) k.sampler = nearest_;
        device_.write(skinSet_[i], b);
    }
    for (int i = 0; worlds && i < 2; ++i) {
        coreSet_[i] = device_.allocateSet(targetPool_, coreLayout_);
        vk::Binding b[3] = {{0, IMAGE}, {1, IMAGE}, {2, IMAGE}};
        b[0].image = i ? &ballColor_[1] : &scene_;
        b[1].image = i ? &ballDepth_[1] : &scene_;
        b[2].image = &who_;
        for (vk::Binding& k : b) k.sampler = nearest_;
        device_.write(coreSet_[i], b);
    }
    auto bindSource = [&](const vk::Image& im) {
        const VkDescriptorSet set = device_.allocateSet(targetPool_, bloomLayout_);
        vk::Binding b{0, IMAGE};
        b.image = &im;
        b.sampler = sampler_;
        device_.write(set, {&b, 1});
        return set;
    };
    for (int i = 0; i <= kBloomLevels; ++i) bloomSet_[i] = bindSource(i == 0 ? scene_ : bloom_[i - 1]);
    ldrSet_ = bindSource(ldr_);
    const auto orElse = [&](const vk::Image& im) { return space ? &im : &scene_; };
    space_->bind({&scene_, &depth_, &normal_, &bloom_[0], orElse(near_), orElse(gasOwn_), orElse(gasWhere_), {orElse(gasWide_[0]), orElse(gasWide_[1]), orElse(gasWide_[2])}, orElse(spark_), orElse(sparkDepth_)});
}

Renderer::SlotInputs Renderer::inputs(uint32_t slot) {
    Slot& s = slots_[slot];
    return {s.uniforms.as<gpu::FrameUniforms>(), s.lines.as<gpu::LineSegment>(), s.glyphs.as<gpu::Glyph>(),
            s.clumps.as<uint8_t>(), s.crust.as<uint8_t>(), s.homes.as<uint32_t>(), s.knots.as<uint32_t>(), s.corners.as<uint32_t>(), s.snapA.as<uint32_t>(), s.snapB.as<uint32_t>(), &s.ground};
}

void Renderer::recordPrepare(VkCommandBuffer cmd, uint32_t slot, Source source) {
    const Slot& s = slots_[slot];
    const bool live = source == Source::Live;
    const VkPipelineLayout layout = live ? publishLivePL_ : publishReplayPL_;
    const VkDescriptorSet sets[] = {s.publish, live ? s.live : s.replay};
    const auto* u = s.uniforms.as<gpu::FrameUniforms>();
    const gpu::Vec4f quality = u->quality;
    const bool listing = quality.y < 1 || frontsDrawn(*u), probing = u->ground.w > 0, lit = u->lamps.x > 0, clouds = u->vapor.x > 0, sea = u->sea.x > 0;
    const bool space = u->mode.y & LOOK_SPACE;
    constexpr VkPipelineStageFlags2 kInUse = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_TRANSFER_BIT |
                                             VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
    constexpr VkAccessFlags2 kWrites = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    if (listing || probing || clouds || sea || space) vk::barrier(cmd, kInUse, kWrites, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    if (listing) {  // empty draw lists
        VkDrawIndexedIndirectCommand none[kLists];
        for (uint32_t k = 0; k < kLists; ++k) none[k] = {0, 1, 0, int32_t(particles_ * 4 * k), 0};
        vkCmdUpdateBuffer(cmd, drawArgs_.handle, 0, sizeof none, none);
    }
    if (clouds) {
        const uint32_t none[4] = {0, 1, 1, 0};
        vkCmdUpdateBuffer(cmd, drawArgs_.handle, 4 * VAPOR_ARGS, sizeof none, none);
    }
    if (sea) {
        const uint32_t none[4] = {0, 1, 1, 0};
        vkCmdUpdateBuffer(cmd, drawArgs_.handle, 4 * SEA_ARGS, sizeof none, none);
    }
    if (space) {
        const uint32_t none[GAS_ARGS_WORDS] = {0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0};
        vkCmdUpdateBuffer(cmd, drawArgs_.handle, 4 * GAS_ARGS, sizeof none, none);
    }
    if (probing) vkCmdFillBuffer(cmd, s.ground.handle, 0, VK_WHOLE_SIZE, 0);
    if (lit) vkCmdFillBuffer(cmd, lampGrid_.handle, 0, VK_WHOLE_SIZE, 0);
    vk::barrier(cmd, kInUse, kWrites, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    if (space) space_->make();
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, live ? (space ? publishLiveGas_ : publishLive_) : space ? publishReplayGas_ :
                                                           measuredRock_ ? publishReplayRock_ : publishReplay_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 2, sets, 0, nullptr);
    vkCmdDispatch(cmd, (particles_ + 63) / 64, 1, 1);
    if (u->mode.y & (LOOK_WORLDS | LOOK_SPACE)) {
        vk::computeBarrier(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, space ? starFit_ : worldFit_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, publishLivePL_, 0, 1, &s.publish, 0, nullptr);
        vkCmdDispatch(cmd, space ? uint32_t(u->space.z) : 2 * u->worlds.x, 1, 1);
    }
    if (space) {
        vk::computeBarrier(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, gasOrder_);
        vkCmdDispatch(cmd, (2 * particles_ + 63) / 64, 1, 1);
        vk::computeBarrier(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, sparkCount_);
        vkCmdDispatch(cmd, 1, 1, 1);
    }
    if (probing)
        vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
                    VK_ACCESS_2_HOST_READ_BIT);
    if (lit) {
        vk::computeBarrier(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lamps_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, publishLivePL_, 0, 1, &s.publish, 0, nullptr);
        vkCmdDispatch(cmd, (kLampCells + 63) / 64, 1, 1);
    }
    if (u->mode.y & LOOK_WORLDS && quality.y < 1) {  // at full softness nothing solid is drawn, and nothing is listed
        vk::computeBarrier(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, worldNet_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, publishLivePL_, 0, 1, &s.publish, 0, nullptr);
        uint32_t most = 0;
        for (const auto& part : u->net) most = std::max(most, part.y);
        vkCmdDispatch(cmd, (most + 63) / 64, 2 * u->worlds.x, 1);
        if (sea) {
            sea_->lay(cmd, s.publish, drawArgs_, u->worlds.x);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, publishLivePL_, 0, 1, &s.publish, 0, nullptr);
        }
        vk::computeBarrier(cmd);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, worldPieces_);
        vkCmdDispatch(cmd, (particles_ + 63) / 64, 2, 1);
    }
    if (quality.y > 0) {  // only the glow is blended and needs an order
        vk::computeBarrier(cmd);
        depthSort_->record(cmd, space ? 2 * particles_ : particles_);
    }
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | FRAGMENT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
}

void Renderer::makeWorlds(uint32_t seed) {
    if (worldSize_ != wantedWorld_) {
        worldSize_ = wantedWorld_;
        for (int i = 0; i < 4; ++i) {
            device_.destroy(worlds_[i]);
            worlds_[i] = device_.createBox(i < 2 ? worldSize_ : std::max(worldSize_ / 2, 64u), VK_FORMAT_R8G8B8A8_UNORM);
        }
        if (worldPool_) vkDestroyDescriptorPool(device_.handle(), worldPool_, nullptr);
        worldPool_ = device_.createPool(1, 0, 0, 4);
        worldSet_ = device_.allocateSet(worldPool_, worldLayout_);
        vk::Binding b[4];
        for (uint32_t i = 0; i < 4; ++i) {
            b[i] = {i, IMAGE};
            b[i].image = &worlds_[i];
            b[i].sampler = boxSampler_;
        }
        device_.write(worldSet_, b);
    }
    worldSeed_ = seed;
    surfaces_ = {};
    // Worked out in plain buffers and then copied like any other texture.
    constexpr VkPipelineStageFlags2 CS = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, COPY = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    constexpr VkBufferUsageFlags KEPT = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    for (uint32_t who = 0; who < 2; ++who) {
        const auto began = std::chrono::steady_clock::now();
        const vk::Image *paint = &worlds_[2 * who], *slopes = paint + 1;
        const uint32_t size = paint->width, levels = paint->levels;
        std::vector<uint32_t> start(levels + 1);  // of each level, within a side
        for (uint32_t k = 0; k < levels; ++k) start[k + 1] = start[k] + (size >> k) * (size >> k);
        vk::Buffer rough = device_.createBuffer(16ull * (size + 2) * (size + 2), KEPT, vk::Memory::Device);
        vk::Buffer maps[2];
        for (vk::Buffer& b : maps) b = device_.createBuffer(24ull * start[levels], KEPT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Device);
        vk::Buffer found = device_.createBuffer(sizeof(Found), KEPT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Readback);
        const VkDescriptorPool pool = device_.createPool(1, 4, 0, 2);
        const VkDescriptorSet set = device_.allocateSet(pool, bakeLayout_);
        vk::Binding b[6] = {{0, STORAGE, &rough}, {1, STORAGE, &maps[0]}, {2, STORAGE, &maps[1]}, {3, STORAGE, &found}, {4, IMAGE}, {5, IMAGE}};
        b[4].image = paint;
        b[5].image = slopes;
        b[4].sampler = b[5].sampler = boxSampler_;
        device_.write(set, b);
        const auto run = [&](VkCommandBuffer cmd, VkPipeline pipeline, const Bake& push, uint32_t across) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, bakePL_, 0, 1, &set, 0, nullptr);
            vkCmdPushConstants(cmd, bakePL_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
            vkCmdDispatch(cmd, (across * across + 63) / 64, 1, 1);
        };
        // One side at a time, so that other apps get their turn.
        for (uint32_t side = 0; side < 6; ++side)
            device_.immediate([&](VkCommandBuffer cmd) {
                Bake push{seed + 77 * who, who, side, size, 0, side * start[levels], 0};
                run(cmd, worldBake_, push, size + 2);
                vk::computeBarrier(cmd);
                run(cmd, worldRelief_, push, size);
                for (uint32_t k = 1; k < levels; ++k) {
                    vk::computeBarrier(cmd);
                    push.size = size >> k;
                    push.from = push.to;
                    push.to = side * start[levels] + start[k];
                    run(cmd, worldCoarsen_, push, push.size);
                }
                vk::computeBarrier(cmd);
            });
        uint32_t places = 0;
        device_.immediate([&](VkCommandBuffer cmd) {
            vkCmdFillBuffer(cmd, found.handle, 0, VK_WHOLE_SIZE, 0);
            vk::barrier(cmd, CS, VK_ACCESS_2_SHADER_WRITE_BIT, COPY, VK_ACCESS_2_TRANSFER_READ_BIT);
            device_.fillBox(cmd, *paint, maps[0], CS | FRAGMENT);
            device_.fillBox(cmd, *slopes, maps[1], CS | FRAGMENT);
            vk::barrier(cmd, COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT, CS, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
            for (uint32_t side = 0; side < 6; ++side)
                for (uint32_t k = 0; k < levels && size >> k >= 16; ++k) {
                    const uint32_t across = (size >> k) / 4;
                    run(cmd, worldCheck_, {seed, who, side, size >> k, 0, side * start[levels] + start[k], k}, across);
                    places += across * across;
                }
            vk::barrier(cmd, CS, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
        });
        if (!device_.lost()) {
            device_.invalidate(found);
            const Found& f = *found.as<Found>();
            const uint32_t wrong = std::accumulate(std::begin(f.byLevel), std::end(f.byLevel), 0u);
            surfaces_.places += places;
            surfaces_.looked += f.looked;
            surfaces_.wrong += wrong;
            surfaces_.empty += f.empty;
            THEIA_LOGI("Surface of %s: %u dots wide, made in %.0f ms, looked at %u of %u places, %u wrong, %u empty", who ? "Theia" : "Earth", size,
                       std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(), f.looked, places, wrong, f.empty);
            if (wrong) THEIA_LOGE("Wrong by level: %s. By column: %s", listed(f.byLevel).c_str(), listed(f.byColumn).c_str());
        }
        vkDestroyDescriptorPool(device_.handle(), pool, nullptr);
        for (vk::Buffer* buffer : {&rough, &maps[0], &maps[1], &found}) device_.destroy(*buffer);
    }
}

void Renderer::beginPass(VkCommandBuffer cmd, std::span<const VkImageView> colors, uint32_t w, uint32_t h, bool clear,
                         VkImageView depth, bool keepDepth, bool clearDepth) {
    VkRenderingAttachmentInfo att[3]{};
    for (size_t i = 0; i < colors.size(); ++i) {
        att[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att[i].imageView = colors[i];
        att[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att[i].loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        att[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = uint32_t(colors.size());
    ri.pColorAttachments = att;
    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};  // clears to 0, infinitely far
    da.imageView = depth;
    da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    da.loadOp = clearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    da.storeOp = keepDepth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    if (depth) ri.pDepthAttachment = &da;
    vkCmdBeginRendering(cmd, &ri);
    const VkViewport vp{0, 0, float(w), float(h), 0, 1};
    const VkRect2D sc{{0, 0}, {w, h}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
}

// The scene from the sun, only depths.
void Renderer::drawShadows(VkCommandBuffer cmd, const Slot& s) {
    constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS;
    toDepthAttachment(cmd, shadowMap_);
    beginPass(cmd, {}, SHADOW_SIZE, SHADOW_SIZE, true, shadowMap_.view);
    vkCmdBindPipeline(cmd, GFX, shadow_);
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 1, &s.frame, 0, nullptr);
    vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
    constexpr uint32_t kStride = sizeof(VkDrawIndexedIndirectCommand);
    vkCmdDrawIndexedIndirect(cmd, drawArgs_.handle, 2 * VkDeviceSize(kStride), 1, kStride);
    vkCmdEndRendering(cmd);
    toSampledDepth(cmd, shadowMap_);
}

void Renderer::drawBalls(VkCommandBuffer cmd, const Slot& s, int layer, bool particles) {
    constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS;
    const vk::Image &color = ballColor_[layer], &depth = ballDepth_[layer], &glow = ballGlow_[layer];
    const VkImageView views[] = {color.view, glow.view};
    constexpr uint32_t kStride = sizeof(VkDrawIndexedIndirectCommand);
    const auto draw = [&](VkPipeline pipeline, int list) {
        vkCmdBindPipeline(cmd, GFX, pipeline);
        vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexedIndirect(cmd, drawArgs_.handle, VkDeviceSize(list) * kStride, 1, kStride);
    };
    toDepthAttachment(cmd, depth);
    // Loose rock lies many layers deep, and light on it is what takes time. So first only who is in front, then the light.
    const bool first = particles && tiled_ && s.uniforms.as<gpu::FrameUniforms>()->worlds.y != 0;
    if (first) {
        toAttachment(cmd, who_, false);
        beginPass(cmd, {&who_.view, 1}, width_, height_, true, depth.view);
        const VkDescriptorSet sets[] = {s.frame, worldSet_};
        vkCmdBindDescriptorSets(cmd, GFX, tilePL_, 0, 2, sets, 0, nullptr);
        draw(shardFind_, 7 + layer);
        vkCmdEndRendering(cmd);
        toSampled(cmd, who_);
        betweenDepthPasses(cmd, depth);
    }
    toAttachment(cmd, color, false);
    if (liquid_) toAttachment(cmd, glow, false);
    beginPass(cmd, {views, liquid_ ? 2u : 1u}, width_, height_, true, depth.view, true, !first);
    if (particles) {
        const bool through = layer == 0 && s.uniforms.as<gpu::FrameUniforms>()->quality.w > 0;
        const VkDescriptorSet sets[] = {s.frame, worldSet_, coreSet_[through ? 1 : 0]};
        vkCmdBindDescriptorSets(cmd, GFX, tiled_ ? tilePL_ : drawPL_, 0, tiled_ ? 3 : 1, sets, 0, nullptr);
        if (tiled_) {
            const auto* u = s.uniforms.as<gpu::FrameUniforms>();
            if (first) draw(liquid_ ? shardFoundGlowing_ : shardFound_, 7 + layer);
            vkCmdBindPipeline(cmd, GFX, liquid_ ? netGlowing_ : net_);
            vkCmdBindIndexBuffer(cmd, s.corners.handle, 0, VK_INDEX_TYPE_UINT32);
            for (uint32_t part = 0; part < 2 * u->worlds.x; ++part) {
                const bool iron = part & 1;
                if (iron != (layer == 1) && (!iron || u->quality.w > 0)) continue;  // without a layer of its own iron goes with the rock
                const gpu::UVec4& net = u->net[part];
                vkCmdDrawIndexed(cmd, 36 * net.w * net.w, 1, net.z, int32_t(net.x), part);
            }
            if (u->groundLook.y > 0 && layer == 0) {  // an eye among the mountains sees both skins of its land, see land.vert
                vkCmdBindPipeline(cmd, GFX, liquid_ ? landGlowing_ : land_);
                vkCmdDrawIndexed(cmd, 36 * u->net[0].w * u->net[0].w, 2, u->net[0].z, int32_t(u->net[0].x), 0);
            }
            if (layer == 0 && u->sea.x > 0) {
                sea_->draw(cmd, s.frame, worldSet_, coreSet_[through ? 1 : 0], u->worlds.x, liquid_);
                vkCmdBindDescriptorSets(cmd, GFX, tilePL_, 0, 3, sets, 0, nullptr);
            }
        }
        if (tiled_) {
            draw(liquid_ ? tileGlowing_ : tile_, 5 + layer);
            if (!first) draw(liquid_ ? shardGlowing_ : shard_, 7 + layer);
        } else {
            draw(liquid_ ? ballGlowing_ : ball_, layer);
        }
    }
    vkCmdEndRendering(cmd);
    toSampled(cmd, color);
    if (liquid_) toSampled(cmd, glow);
    toSampledDepth(cmd, depth);
}

// Closes one layer of balls into a surface, see skin.glsl.
void Renderer::drawSkin(VkCommandBuffer cmd, const Slot& s, int layer) {
    constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS;
    auto pass = [&](VkPipeline pipeline, int from, int to) {
        const VkImageView views[] = {skinShape_[to].view, skinGlow_[to].view};
        toAttachment(cmd, skinShape_[to], false);
        toAttachment(cmd, skinGlow_[to], false);
        beginPass(cmd, views, skinShape_[to].width, skinShape_[to].height, true);
        const VkDescriptorSet sets[] = {s.frame, skinSet_[from]};
        vkCmdBindPipeline(cmd, GFX, pipeline);
        vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 2, sets, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        toSampled(cmd, skinShape_[to]);
        toSampled(cmd, skinGlow_[to]);
    };
    pass(skinAcross_, layer, 2);
    pass(skinDown_, 2, layer);
}

// What shines in a shock and rock that falls back, over the depth of the balls or of the glow.
void Renderer::drawFront(VkCommandBuffer cmd, const Slot& s, bool particles) {
    constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS;
    toAttachment(cmd, front_, false);
    beginPass(cmd, {&front_.view, 1}, front_.width, front_.height, true);
    const VkDescriptorSet sets[] = {s.frame, overlaySet_};
    const auto* u = s.uniforms.as<gpu::FrameUniforms>();
    const auto& shells = u->shellColor;
    const bool rain = u->rain.x > 0;
    const bool blasts = std::any_of(std::begin(shells), std::end(shells), [](const Vec4f& c) { return c.w < 0; });
    if (particles) {
        vkCmdBindPipeline(cmd, GFX, shock_);
        vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 2, sets, 0, nullptr);
        vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
        constexpr uint32_t kStride = sizeof(VkDrawIndexedIndirectCommand);
        vkCmdDrawIndexedIndirect(cmd, drawArgs_.handle, 3 * VkDeviceSize(kStride), 1, kStride);
        if (rain) {
            vkCmdBindPipeline(cmd, GFX, rain_);
            vkCmdDrawIndexedIndirect(cmd, drawArgs_.handle, 4 * VkDeviceSize(kStride), 1, kStride);
        }
    }
    if (blasts) {
        vkCmdBindPipeline(cmd, GFX, blast_);
        vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 2, sets, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    vkCmdEndRendering(cmd);
    toSampled(cmd, front_);
}

// Hot and thin matter in front of the balls and between them.
void Renderer::drawVapor(VkCommandBuffer cmd, const Slot& s, bool particles) {
    toAttachment(cmd, cloud_, false);
    beginPass(cmd, {&cloud_.view, 1}, cloud_.width, cloud_.height, true);
    if (particles) vapor_->draw(cmd, s.frame, depthSet_);
    vkCmdEndRendering(cmd);
    toSampled(cmd, cloud_);
}

const char* Renderer::partName(Part part) {
    static constexpr const char* kNames[kParts] = {"lists", "vapor cells", "core", "planets", "skin", "glow", "stars and holes",
                                                    "vapor", "shocks", "bloom", "colors", "overlays"};
    return kNames[size_t(part)];
}

void Renderer::drawGas(VkCommandBuffer cmd, const Slot& s) {
    const VkImageView gas[] = {scene_.view, depth_.view, normal_.view}, wide[] = {gasWide_[0].view, gasWide_[1].view, gasWide_[2].view};
    const auto into = [&](std::initializer_list<const vk::Image*> images, std::span<const VkImageView> views, bool clear, const vk::Image* cores, auto&& draw) {
        for (const vk::Image* im : images) toAttachment(cmd, *im, !clear);
        if (cores) toOwnDepth(cmd, *cores);
        const vk::Image& one = **images.begin();
        beginPass(cmd, views, one.width, one.height, clear, cores ? cores->view : VK_NULL_HANDLE, false);
        draw();
        vkCmdEndRendering(cmd);
        for (const vk::Image* im : images) toSampled(cmd, *im);
    };
    into({&scene_, &depth_, &normal_}, gas, true, &gasCores_, [&] { space_->drawFine(cmd, s.frame, indices_, drawArgs_); });
    into({&gasOwn_}, {&gasOwn_.view, 1}, true, nullptr, [&] { space_->keepDepth(cmd, s.frame, drawArgs_); });
    into({&gasWhere_}, {&gasWhere_.view, 1}, true, nullptr, [&] { space_->drawWhere(cmd, s.frame, drawArgs_); });
    into({&gasWide_[0], &gasWide_[1], &gasWide_[2]}, wide, true, &wideCores_, [&] { space_->drawWide(cmd, s.frame, scene_, gasWhere_, indices_, drawArgs_); });
    into({&scene_, &depth_, &normal_}, gas, false, nullptr, [&] { space_->layWide(cmd, s.frame, drawArgs_); });
    const VkImageView sparks[] = {spark_.view, sparkDepth_.view};
    into({&spark_, &sparkDepth_}, sparks, true, nullptr, [&] { space_->drawSparks(cmd, s.frame, indices_, drawArgs_); });
}

void Renderer::recordDraw(VkCommandBuffer cmd, uint32_t slot, const RenderTargetInfo& target, const Counts& counts, VkQueryPool stamps,
                          uint32_t first) {
    const auto done = [&](Part part) {
        vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, stamps, first + uint32_t(part));
    };
    done(Part::Lists);
    const Slot& s = slots_[slot];
    constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS;

    const auto* u = s.uniforms.as<gpu::FrameUniforms>();
    const bool balls = u->quality.y < 1, volume = u->quality.y > 0, front = frontsDrawn(*u), bloom = u->quality.z > 0 || front;
    const bool clouds = u->vapor.x > 0 && counts.particles, space = u->mode.y & LOOK_SPACE;
    if (clouds) vapor_->gather(cmd, s.publish, drawArgs_);
    done(Part::Cells);

    // 1. Opaque balls: the iron core if it shines through the rock, then the rock with all other iron.
    const bool core = balls && u->quality.w > 0;
    if (balls && u->groundLook.y > 0 && counts.particles && (!tiled_ || liquid_)) drawShadows(cmd, s);
    if (core) drawBalls(cmd, s, 1, counts.particles);
    done(Part::Core);
    if (balls) drawBalls(cmd, s, 0, counts.particles);
    done(Part::Planets);
    if (balls && liquid_) drawSkin(cmd, s, 0);
    if (core && liquid_) drawSkin(cmd, s, 1);
    done(Part::Skin);

    // 2. Emission-absorption volume.
    if (volume && space && counts.particles) {
        drawGas(cmd, s);
    } else if (volume) {
        toAttachment(cmd, scene_, false);
        toAttachment(cmd, depth_, false);
        toAttachment(cmd, normal_, false);
        const VkImageView sceneViews[] = {scene_.view, depth_.view, normal_.view};
        beginPass(cmd, sceneViews, scene_.width, scene_.height, true);
        if (counts.particles) {
            vkCmdBindPipeline(cmd, GFX, splat_);
            vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 1, &s.frame, 0, nullptr);
            vkCmdBindIndexBuffer(cmd, indices_.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, particles_ * 6, 1, 0, 0, 0);
        }
        vkCmdEndRendering(cmd);
        toSampled(cmd, scene_);
        toSampled(cmd, depth_);
        toSampled(cmd, normal_);
    }

    done(Part::Glow);
    if (space) {
        toAttachment(cmd, near_, false);
        beginPass(cmd, {&near_.view, 1}, width_, height_, true);
        space_->drawNear(cmd, s.frame, *u, near_);
        vkCmdEndRendering(cmd);
        toSampled(cmd, near_);
    }
    done(Part::Space);

    // 3. Vapor and shock fronts.
    if (u->vapor.x > 0) drawVapor(cmd, s, clouds);
    done(Part::Vapor);
    if (front) drawFront(cmd, s, counts.particles);
    done(Part::Shocks);

    // 4. Bloom mip chain, down then up.
    auto bloomPass = [&](VkPipeline pipeline, int set, const vk::Image& src, const vk::Image& dst, bool keep, float a, float b) {
        toAttachment(cmd, dst, keep);
        beginPass(cmd, {&dst.view, 1}, dst.width, dst.height, !keep);
        vkCmdBindPipeline(cmd, GFX, pipeline);
        vkCmdBindDescriptorSets(cmd, GFX, bloomPL_, 0, 1, &bloomSet_[set], 0, nullptr);
        const float push[4] = {1.0f / float(src.width), 1.0f / float(src.height), a, b};
        vkCmdPushConstants(cmd, bloomPL_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        toSampled(cmd, dst);
    };
    if (bloom) {
        const bool summed = balls || front || space;  // more shines than the glow alone
        if (summed) {
            toAttachment(cmd, bloom_[0], false);
            beginPass(cmd, {&bloom_[0].view, 1}, bloom_[0].width, bloom_[0].height, true);
            const VkDescriptorSet sets[] = {s.frame, overlaySet_};
            if (space) {
                space_->drawShine(cmd, s.frame);
            } else {
                vkCmdBindPipeline(cmd, GFX, bloomSource_);
                vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 2, sets, 0, nullptr);
                vkCmdDraw(cmd, 3, 1, 0, 0);
            }
            vkCmdEndRendering(cmd);
            toSampled(cmd, bloom_[0]);
        }
        for (int i = summed ? 1 : 0; i < kBloomLevels; ++i)
            bloomPass(bloomDown_, i, i == 0 ? scene_ : bloom_[i - 1], bloom_[i], false, 1.1f, i == 0 ? 1.0f : 0.0f);
        for (int i = kBloomLevels - 1; i > 0; --i) bloomPass(bloomUp_, i + 1, bloom_[i], bloom_[i - 1], true, 0.85f, 0.0f);
    }
    done(Part::Bloom);

    // 5. Tone mapping, for the balls into a picture whose edges can be smoothed. That of stars goes straight to the display
    // unless it is smaller.
    const bool small = space && width_ < target.width;
    VkDescriptorSet sets[] = {s.frame, compositeSet_, s.lineSet};
    auto composite = [&](VkPipeline pipeline) {
        vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 3, sets, 0, nullptr);
        vkCmdBindPipeline(cmd, GFX, pipeline);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    };
    if (balls || small) {
        toAttachment(cmd, ldr_, false);
        beginPass(cmd, {&ldr_.view, 1}, width_, height_, true);
        if (small) space_->draw(cmd, s.frame, *u, width_, height_, true);
        else composite(compositeBalls_);
        vkCmdEndRendering(cmd);
        toSampled(cmd, ldr_);
    }
    done(Part::Colors);

    // 6. The picture and display-resolution overlays in one pass.
    vk::transition(cmd, target.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, COLOR_OUT, 0,
                   COLOR_OUT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    beginPass(cmd, {&target.view, 1}, target.width, target.height, true);
    if (balls || small) {
        const float push[4] = {1.0f / float(width_), 1.0f / float(height_), 0, 0};
        vkCmdBindPipeline(cmd, GFX, small ? grow_ : smooth_);
        vkCmdBindDescriptorSets(cmd, GFX, bloomPL_, 0, 1, &ldrSet_, 0, nullptr);
        vkCmdPushConstants(cmd, bloomPL_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    } else if (space) {
        space_->draw(cmd, s.frame, *u, width_, height_, false);
    } else {
        composite(composite_);
    }
    sets[1] = overlaySet_;
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 3, sets, 0, nullptr);
    if (u->mode.y & OVERLAY_GRID) {
        vkCmdBindPipeline(cmd, GFX, grid_);
        vkCmdDraw(cmd, 6, 1, 0, 0);
    }
    if ((u->mode.y & OVERLAY_ROCHE) && u->roche.x > 0) {
        vkCmdBindPipeline(cmd, GFX, torus_);
        vkCmdDraw(cmd, kTorusVertices, 1, 0, 0);
    }
    if (counts.lines) {
        vkCmdBindPipeline(cmd, GFX, line_);
        vkCmdDraw(cmd, counts.lines * 6, 1, 0, 0);
    }
    if (counts.glyphs) {
        vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 2, 1, &s.glyphSet, 0, nullptr);
        vkCmdBindPipeline(cmd, GFX, text_);
        vkCmdDraw(cmd, counts.glyphs * 6, 1, 0, 0);
    }
    vkCmdEndRendering(cmd);
    const bool present = target.finalLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vk::transition(cmd, target.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, target.finalLayout, COLOR_OUT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   present ? VK_PIPELINE_STAGE_2_NONE : VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                   present ? 0 : VK_ACCESS_2_TRANSFER_READ_BIT);
    done(Part::Overlays);
}

}  // namespace theia
