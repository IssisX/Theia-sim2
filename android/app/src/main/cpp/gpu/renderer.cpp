#include "gpu/renderer.h"

#include <cstring>

#include "core/palette.h"

namespace theia {
namespace {

constexpr VkFormat kHdr = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kDepth = VK_FORMAT_R16_SFLOAT;
constexpr uint32_t kTorusVertices = 160 * 14 * 6;
constexpr auto STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
constexpr auto UNIFORM = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
constexpr auto IMAGE = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkPipelineStageFlags2 FRAGMENT = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
constexpr VkPipelineStageFlags2 COLOR_OUT = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

void toAttachment(VkCommandBuffer cmd, const vk::Image& im, bool keep) {
    vk::transition(cmd, im.handle, keep ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, FRAGMENT, VK_ACCESS_2_SHADER_READ_BIT, COLOR_OUT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
}
void toSampled(VkCommandBuffer cmd, const vk::Image& im) {
    vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   COLOR_OUT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, FRAGMENT, VK_ACCESS_2_SHADER_READ_BIT);
}

}  // namespace

Renderer::Renderer(vk::Device& device, const RadixSortPipelines& sort, VkFormat outputFormat, const FontAtlas& font)
    : device_(device), sortPipelines_(sort), outputFormat_(outputFormat) {
    auto layout = [&](std::initializer_list<VkDescriptorType> types, VkShaderStageFlags stages) {
        std::vector<VkDescriptorSetLayoutBinding> b;
        for (VkDescriptorType t : types) b.push_back({uint32_t(b.size()), t, 1, stages, nullptr});
        return device.createSetLayout(b);
    };
    constexpr VkShaderStageFlags CS = VK_SHADER_STAGE_COMPUTE_BIT, FS = VK_SHADER_STAGE_FRAGMENT_BIT,
                                 VS = VK_SHADER_STAGE_VERTEX_BIT;
    publishLayout_ = layout({UNIFORM, STORAGE, STORAGE, STORAGE}, CS);
    liveLayout_ = layout({STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE, STORAGE}, CS);
    replayLayout_ = layout({UNIFORM, STORAGE, STORAGE, STORAGE, STORAGE}, CS);
    frameLayout_ = layout({UNIFORM, STORAGE, STORAGE, STORAGE}, VS | FS);
    imageLayout_ = layout({IMAGE, IMAGE, IMAGE, IMAGE}, FS);
    storageLayout_ = layout({STORAGE}, VS);
    bloomLayout_ = layout({IMAGE}, FS);
    const VkDescriptorSetLayout live[] = {publishLayout_, liveLayout_}, replay[] = {publishLayout_, replayLayout_};
    const VkDescriptorSetLayout draw[] = {frameLayout_, imageLayout_, storageLayout_};
    publishLivePL_ = device.createPipelineLayout(live, 0, CS);
    publishReplayPL_ = device.createPipelineLayout(replay, 0, CS);
    drawPL_ = device.createPipelineLayout(draw, 0, VS | FS);
    bloomPL_ = device.createPipelineLayout({&bloomLayout_, 1}, 16, FS);

    publishLive_ = device.createCompute("publish_live.comp", publishLivePL_);
    publishReplay_ = device.createCompute("publish_replay.comp", publishReplayPL_);
    using Blend = vk::Device::GraphicsDesc::Blend;
    splat_ = device.createGraphics({"splat.vert", "splat.frag", drawPL_, {kHdr, kDepth, kHdr}, Blend::Premultiplied});
    bloomDown_ = device.createGraphics({"fullscreen.vert", "bloom_down.frag", bloomPL_, {kHdr}, Blend::None});
    bloomUp_ = device.createGraphics({"fullscreen.vert", "bloom_up.frag", bloomPL_, {kHdr}, Blend::Additive});
    composite_ = device.createGraphics({"fullscreen.vert", "composite.frag", drawPL_, {outputFormat}, Blend::None});
    grid_ = device.createGraphics({"grid.vert", "grid.frag", drawPL_, {outputFormat}, Blend::Premultiplied});
    torus_ = device.createGraphics({"torus.vert", "torus.frag", drawPL_, {outputFormat}, Blend::Premultiplied});
    line_ = device.createGraphics({"line.vert", "line.frag", drawPL_, {outputFormat}, Blend::Premultiplied});
    text_ = device.createGraphics({"text.vert", "text.frag", drawPL_, {outputFormat}, Blend::Premultiplied});

    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(device.handle(), &si, nullptr, &sampler_);

    ramps_ = device.createBuffer(sizeof(Palette::ramps), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
    std::memcpy(ramps_.map, palette().ramps.data(), sizeof(Palette::ramps));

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
    });
    device.destroy(staging);

    for (Slot& s : slots_) {
        s.uniforms = device.createBuffer(sizeof(gpu::FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, vk::Memory::Upload);
        s.lines = device.createBuffer(sizeof(gpu::LineSegment) * kMaxLines, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
        s.glyphs = device.createBuffer(sizeof(gpu::Glyph) * kMaxGlyphs, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
    }
}

Renderer::~Renderer() {
    releaseTargets();
    releaseParticles();
    const VkDevice d = device_.handle();
    for (Slot& s : slots_)
        for (vk::Buffer* b : {&s.uniforms, &s.lines, &s.glyphs}) device_.destroy(*b);
    device_.destroy(ramps_);
    device_.destroy(atlas_);
    vkDestroySampler(d, sampler_, nullptr);
    for (VkPipeline p : {publishLive_, publishReplay_, splat_, bloomDown_, bloomUp_, composite_, grid_, torus_, line_, text_})
        vkDestroyPipeline(d, p, nullptr);
    for (VkPipelineLayout l : {publishLivePL_, publishReplayPL_, drawPL_, bloomPL_}) vkDestroyPipelineLayout(d, l, nullptr);
    for (VkDescriptorSetLayout l : {publishLayout_, liveLayout_, replayLayout_, frameLayout_, imageLayout_, storageLayout_, bloomLayout_})
        vkDestroyDescriptorSetLayout(d, l, nullptr);
}

void Renderer::releaseParticles() {
    depthSort_.reset();
    if (particlePool_) vkDestroyDescriptorPool(device_.handle(), particlePool_, nullptr);
    particlePool_ = VK_NULL_HANDLE;
    for (vk::Buffer* b : {&particlesOut_, &indices_, &materials_}) device_.destroy(*b);
    for (Slot& s : slots_)
        for (vk::Buffer* b : {&s.clumps, &s.snapA, &s.snapB}) device_.destroy(*b);
}

void Renderer::setMaterials(std::span<const uint32_t> materialById) {
    auto* mats = materials_.as<uint8_t>();
    for (uint32_t i = 0; i < particles_; ++i) mats[i] = uint8_t(materialById[i]);
}

void Renderer::bindSim(const GpuSim& sim) {
    const uint32_t n = sim.particles();
    if (n != particles_) {
        releaseParticles();
        particles_ = n;
        constexpr VkBufferUsageFlags kStorage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        particlesOut_ = device_.createBuffer(VkDeviceSize(n) * sizeof(gpu::RenderParticle), kStorage, vk::Memory::Device);
        materials_ = device_.createBuffer(n + 4, kStorage, vk::Memory::Upload);
        indices_ = device_.createBuffer(VkDeviceSize(n) * 24, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, vk::Memory::Upload);
        auto* idx = indices_.as<uint32_t>();
        for (uint32_t q = 0; q < n; ++q)
            for (uint32_t k : {0u, 1u, 2u, 2u, 1u, 3u}) *idx++ = q * 4 + k;
        depthSort_ = std::make_unique<RadixSort>(device_, sortPipelines_, n, 18);
        for (Slot& s : slots_) {
            s.clumps = device_.createBuffer(n + 4, kStorage, vk::Memory::Upload);
            s.snapA = device_.createBuffer(VkDeviceSize(n) * SNAPSHOT_WORDS * 4, kStorage, vk::Memory::Upload);
            s.snapB = device_.createBuffer(VkDeviceSize(n) * SNAPSHOT_WORDS * 4, kStorage, vk::Memory::Upload);
        }
    }
    if (particlePool_) vkDestroyDescriptorPool(device_.handle(), particlePool_, nullptr);
    particlePool_ = device_.createPool(6 * kFrameSlots, 24 * kFrameSlots, 4 * kFrameSlots, 0);
    const GpuSim::View v = sim.view();
    for (Slot& s : slots_) {
        s.publish = device_.allocateSet(particlePool_, publishLayout_);
        const vk::Binding p[] = {{0, UNIFORM, &s.uniforms}, {1, STORAGE, &particlesOut_},
                                 {2, STORAGE, &depthSort_->inputKeys()}, {3, STORAGE, &depthSort_->inputValues()}};
        device_.write(s.publish, p);
        s.live = device_.allocateSet(particlePool_, liveLayout_);
        const vk::Binding l[] = {{0, STORAGE, v.pos}, {1, STORAGE, v.posPrev}, {2, STORAGE, v.vel}, {3, STORAGE, v.pred},
                                 {4, STORAGE, v.thermo}, {5, STORAGE, v.aux}, {6, STORAGE, v.surf}, {7, STORAGE, v.meta},
                                 {8, STORAGE, &s.clumps}};
        device_.write(s.live, l);
        s.replay = device_.allocateSet(particlePool_, replayLayout_);
        const vk::Binding r[] = {{0, UNIFORM, v.config}, {1, STORAGE, &s.snapA}, {2, STORAGE, &s.snapB},
                                 {3, STORAGE, &materials_}, {4, STORAGE, v.cold}};
        device_.write(s.replay, r);
        s.frame = device_.allocateSet(particlePool_, frameLayout_);
        const vk::Binding f[] = {{0, UNIFORM, &s.uniforms}, {1, STORAGE, &particlesOut_},
                                 {2, STORAGE, &depthSort_->outputValues()}, {3, STORAGE, &ramps_}};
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
    for (vk::Image& b : bloom_) device_.destroy(b);
}

void Renderer::resize(uint32_t outW, uint32_t outH, float scale) {
    const uint32_t w = std::max(16u, uint32_t(float(outW) * scale)), h = std::max(16u, uint32_t(float(outH) * scale));
    if (w == scene_.width && h == scene_.height) return;
    releaseTargets();
    constexpr VkImageUsageFlags kUse = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    scene_ = device_.createImage(w, h, kHdr, kUse);
    depth_ = device_.createImage(w, h, kDepth, kUse);
    normal_ = device_.createImage(w, h, kHdr, kUse);
    for (int i = 0; i < kBloomLevels; ++i) bloom_[i] = device_.createImage(w >> (i + 1), h >> (i + 1), kHdr, kUse);

    targetPool_ = device_.createPool(kBloomLevels + 3, 0, 0, kBloomLevels + 9);
    auto bindImages = [&](const vk::Image& third) {
        const VkDescriptorSet set = device_.allocateSet(targetPool_, imageLayout_);
        vk::Binding b[4] = {{0, IMAGE}, {1, IMAGE}, {2, IMAGE}, {3, IMAGE}};
        const vk::Image* images[4] = {&scene_, &depth_, &third, &normal_};
        for (int i = 0; i < 4; ++i) {
            b[i].image = images[i];
            b[i].sampler = sampler_;
        }
        device_.write(set, b);
        return set;
    };
    compositeSet_ = bindImages(bloom_[0]);
    overlaySet_ = bindImages(atlas_);
    for (int i = 0; i <= kBloomLevels; ++i) {
        bloomSet_[i] = device_.allocateSet(targetPool_, bloomLayout_);
        vk::Binding b{0, IMAGE};
        b.image = i == 0 ? &scene_ : &bloom_[i - 1];
        b.sampler = sampler_;
        device_.write(bloomSet_[i], {&b, 1});
    }
}

Renderer::SlotInputs Renderer::inputs(uint32_t slot) {
    Slot& s = slots_[slot];
    return {s.uniforms.as<gpu::FrameUniforms>(), s.lines.as<gpu::LineSegment>(), s.glyphs.as<gpu::Glyph>(),
            s.clumps.as<uint8_t>(), s.snapA.as<uint32_t>(), s.snapB.as<uint32_t>()};
}

void Renderer::recordPrepare(VkCommandBuffer cmd, uint32_t slot, Source source) {
    const Slot& s = slots_[slot];
    const bool live = source == Source::Live;
    const VkPipelineLayout layout = live ? publishLivePL_ : publishReplayPL_;
    const VkDescriptorSet sets[] = {s.publish, live ? s.live : s.replay};
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_TRANSFER_BIT |
                         VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, live ? publishLive_ : publishReplay_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 2, sets, 0, nullptr);
    vkCmdDispatch(cmd, (particles_ + 63) / 64, 1, 1);
    vk::computeBarrier(cmd);
    depthSort_->record(cmd, particles_);
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
}

void Renderer::beginPass(VkCommandBuffer cmd, std::span<const VkImageView> colors, uint32_t w, uint32_t h, bool clear) {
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
    vkCmdBeginRendering(cmd, &ri);
    const VkViewport vp{0, 0, float(w), float(h), 0, 1};
    const VkRect2D sc{{0, 0}, {w, h}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
}

void Renderer::recordDraw(VkCommandBuffer cmd, uint32_t slot, const RenderTargetInfo& target, const Counts& counts) {
    const Slot& s = slots_[slot];
    constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS;

    // 1. Emission-absorption volume.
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

    // 2. Bloom mip chain, down then up.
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
    for (int i = 0; i < kBloomLevels; ++i)
        bloomPass(bloomDown_, i, i == 0 ? scene_ : bloom_[i - 1], bloom_[i], false, 1.1f, i == 0 ? 1.0f : 0.0f);
    for (int i = kBloomLevels - 1; i > 0; --i) bloomPass(bloomUp_, i + 1, bloom_[i], bloom_[i - 1], true, 0.85f, 0.0f);

    // 3. Tone mapping and display-resolution overlays in one pass.
    vk::transition(cmd, target.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, COLOR_OUT, 0,
                   COLOR_OUT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    beginPass(cmd, {&target.view, 1}, target.width, target.height, true);
    VkDescriptorSet sets[] = {s.frame, compositeSet_, s.lineSet};
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 3, sets, 0, nullptr);
    vkCmdBindPipeline(cmd, GFX, composite_);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    sets[1] = overlaySet_;
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 3, sets, 0, nullptr);
    const auto* u = s.uniforms.as<gpu::FrameUniforms>();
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
}

}  // namespace theia
