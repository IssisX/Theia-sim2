#include "gpu/space.h"

#include <chrono>

#include "core/log.h"
#include "shared/render_types.h"

namespace theia {
namespace {

constexpr auto STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
constexpr auto IMAGE = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkShaderStageFlags CS = VK_SHADER_STAGE_COMPUTE_BIT, FS = VK_SHADER_STAGE_FRAGMENT_BIT, VS = VK_SHADER_STAGE_VERTEX_BIT;
constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS;
constexpr uint32_t kImages = 12;  // five of the targets, the sky, the grain, the other targets

struct Make { uint32_t seed, theia, side, size, from, to, level; };  // see box.glsl

// Spots, mostly in pairs, on either side of the equator: the way to the middle, and how wide, in radii of the star.
constexpr gpu::Vec4f kSpots[STAR_SPOTS] = {
    {-0.9118f, -0.3319f, 0.2419f, 0.070f}, {-0.8325f, -0.5202f, 0.1908f, 0.042f}, {-0.8595f, -0.4192f, 0.2924f, 0.020f},
    {-0.3253f, -0.8937f, -0.3090f, 0.085f}, {-0.1177f, -0.9587f, -0.2588f, 0.048f},
    {-0.2100f, -0.9097f, -0.3584f, 0.024f}, {0.4636f, -0.8030f, 0.3746f, 0.050f}, {0.5950f, -0.7348f, 0.3256f, 0.034f},
    {0.9192f, 0.3345f, 0.2079f, 0.080f}, {0.8283f, 0.5379f, 0.1564f, 0.055f}, {0.2532f, 0.9448f, -0.2079f, 0.058f},
    {0.1029f, 0.9794f, -0.1736f, 0.030f}, {-0.6040f, 0.7198f, 0.3420f, 0.066f}, {-0.7637f, 0.5755f, 0.2924f, 0.042f}};
// Fields that reach from one spot to the next hold arcs of glowing gas above them. The way to the middle of each, how far
// apart its feet are, and which way one lies from the other. The last ones are large, dull and nowhere near a spot.
constexpr gpu::Vec4f kArcs[STAR_ARCS] = {
    {-0.8770f, -0.4284f, 0.2176f, 0.19f}, {-0.2229f, -0.9320f, -0.2857f, 0.20f}, {0.5309f, -0.7712f, 0.3512f, 0.15f},
    {0.8795f, 0.4391f, 0.1834f, 0.21f}, {0.1786f, 0.9651f, -0.1914f, 0.16f}, {-0.6881f, 0.6517f, 0.3192f, 0.20f},
    {0.5928f, 0.5718f, 0.5672f, 0.40f}, {-0.5365f, 0.2293f, 0.8121f, 0.34f}, {-0.7219f, -0.6084f, -0.3297f, 0.46f},
    {0.3946f, 0.2300f, -0.8896f, 0.42f}, {-0.9690f, 0.2466f, -0.0146f, 0.44f}};
constexpr gpu::Vec4f kArcWays[STAR_ARCS] = {
    {0.3766f, -0.8941f, -0.2426f, 0}, {0.9298f, -0.2913f, 0.2248f, 0}, {0.8428f, 0.4371f, -0.3141f, 0},
    {-0.3972f, 0.8897f, -0.2252f, 0}, {-0.9513f, 0.2191f, 0.2171f, 0}, {-0.7230f, -0.6534f, -0.2246f, 0},
    {-0.4730f, -0.3228f, 0.8198f, 0}, {-0.8427f, -0.0940f, -0.5302f, 0}, {0.6893f, -0.5905f, -0.4197f, 0},
    {0.8782f, -0.3791f, 0.2915f, 0}, {-0.1551f, -0.6536f, -0.7408f, 0}};

}  // namespace

struct Space::Step {  // see space.glsl
    float texel[2], from, to, after, until;
    uint32_t which;
};
struct Space::Pass {  // see gas.vert
    float place[4];
    uint32_t before;
};

void markStars(gpu::FrameUniforms& u) {
    std::copy(std::begin(kSpots), std::end(kSpots), u.spot);
    std::copy(std::begin(kArcs), std::end(kArcs), u.arc);
    std::copy(std::begin(kArcWays), std::end(kArcWays), u.arcWay);
}

Space::Space(vk::Device& device, VkDescriptorSetLayout frame, VkSampler smooth, const Formats& f)
    : device_(device), smooth_(smooth) {
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.maxLod = VK_LOD_CLAMP_NONE;
    vkCreateSampler(device.handle(), &si, nullptr, &around_);
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(device.handle(), &si, nullptr, &leveled_);

    VkDescriptorSetLayoutBinding seen[kImages];
    for (uint32_t i = 0; i < kImages; ++i) seen[i] = {i, IMAGE, 1, FS, nullptr};
    imagesLayout_ = device.createSetLayout(seen);
    const VkDescriptorSetLayoutBinding made{0, STORAGE, 1, CS, nullptr};
    makeLayout_ = device.createSetLayout({&made, 1});
    const VkDescriptorSetLayout sets[] = {frame, imagesLayout_};
    drawPL_ = device.createPipelineLayout(sets, sizeof(Step), VS | FS);
    makePL_ = device.createPipelineLayout({&makeLayout_, 1}, sizeof(Make), CS);
    using Blend = vk::Device::GraphicsDesc::Blend;
    const std::vector<VkFormat> gas{f.glow, f.glow, f.glow}, large{f.glow, f.pair, f.glow};
    const auto particles = [&](const char* vertex, const char* fragment, const std::vector<VkFormat>& into, bool cores) {
        vk::Device::GraphicsDesc d{vertex, fragment, drawPL_, into, cores ? Blend::Nothing : Blend::Premultiplied};
        d.depthFormat = f.cores;
        d.depthWritten = cores;
        return device.createGraphics(d);
    };
    cores_ = particles("gas_core.vert", "nothing.frag", gas, true);
    fine_ = particles("gas.vert", "gas.frag", gas, false);
    wideCores_ = particles("gas_core.vert", "nothing.frag", large, true);
    wide_ = particles("gas.vert", "gas_wide.frag", large, false);
    keep_ = device.createGraphics({"fullscreen.vert", "gas_keep.frag", drawPL_, {f.glow}, Blend::None});
    where_ = device.createGraphics({"fullscreen.vert", "gas_where.frag", drawPL_, {f.glow}, Blend::None});
    layAtop_ = device.createGraphics({"fullscreen.vert", "gas_lay.frag", drawPL_, gas, Blend::Atop});
    layBehind_ = device.createGraphics({"fullscreen.vert", "gas_lay.frag", drawPL_, gas, Blend::Behind});
    eachAtop_ = device.createGraphics({"fullscreen.vert", "gas_lay_each.frag", drawPL_, gas, Blend::Atop});
    eachBehind_ = device.createGraphics({"fullscreen.vert", "gas_lay_each.frag", drawPL_, gas, Blend::Behind});
    const auto near = [&](const char* vertex, const char* fragment) { return device.createGraphics({vertex, fragment, drawPL_, {f.glow}, Blend::Behind}); };
    gas_ = near("fullscreen.vert", "space_gas.frag");
    air_ = near("space_air.vert", "space_air.frag");
    arc_ = near("space_arc.vert", "space_arc.frag");
    globe_ = near("space_globe.vert", "space_globe.frag");
    hole_ = near("space_hole.vert", "space_hole.frag");
    holes_ = near("space_hole.vert", "space_holes.frag");
    shine_ = device.createGraphics({"fullscreen.vert", "space_shine.frag", drawPL_, {f.glow}, Blend::None});
    constexpr const char* kLast[] = {"space.frag", "space_bent.frag", "space_tangled.frag"};
    for (size_t k = 0; k < std::size(kLast); ++k) {
        small_[k] = device.createGraphics({"fullscreen.vert", kLast[k], drawPL_, {f.small}, Blend::None});
        picture_[k] = device.createGraphics({"fullscreen.vert", kLast[k], drawPL_, {f.output}, Blend::None});
    }
    makeSky_ = device.createCompute("space_sky.comp", makePL_);
    makeGrain_ = device.createCompute("space_grain.comp", makePL_);
    pool_ = device.createPool(1, 0, 0, kImages);
    images_ = device.allocateSet(pool_, imagesLayout_);
}

Space::~Space() {
    const VkDevice d = device_.handle();
    vkDestroyDescriptorPool(d, pool_, nullptr);
    device_.destroy(sky_);
    device_.destroy(grain_);
    for (VkPipeline p : {cores_, fine_, keep_, where_, wideCores_, wide_, layAtop_, layBehind_, eachAtop_, eachBehind_, gas_, air_, arc_, globe_, hole_, holes_, shine_, makeSky_, makeGrain_}) vkDestroyPipeline(d, p, nullptr);
    for (VkPipeline p : small_) vkDestroyPipeline(d, p, nullptr);
    for (VkPipeline p : picture_) vkDestroyPipeline(d, p, nullptr);
    for (VkPipelineLayout l : {drawPL_, makePL_}) vkDestroyPipelineLayout(d, l, nullptr);
    for (VkDescriptorSetLayout l : {imagesLayout_, makeLayout_}) vkDestroyDescriptorSetLayout(d, l, nullptr);
    for (VkSampler s : {leveled_, around_}) vkDestroySampler(d, s, nullptr);
}

void Space::bind(const Targets& t) {
    const vk::Image* images[] = {t.gas, t.depth, t.home, t.bloom, t.near, t.where, t.wide[0], t.wide[1], t.wide[2], t.own};
    vk::Binding b[std::size(images)];
    for (uint32_t i = 0; i < std::size(images); ++i) {
        b[i] = {i < 5 ? i : i + 2, IMAGE};
        b[i].image = images[i];
        b[i].sampler = smooth_;
    }
    device_.write(images_, b);
}

void Space::make() {
    if (sky_.handle) return;
    const auto began = std::chrono::steady_clock::now();
    constexpr VkPipelineStageFlags2 WORK = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, COPY = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                    LOOK = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    sky_ = device_.createBox(SPACE_SKY, VK_FORMAT_E5B9G9R9_UFLOAT_PACK32);
    grain_ = device_.createBlock(SPACE_GRAIN, SPACE_GRAIN, SPACE_GRAIN, VK_FORMAT_R8G8B8A8_UNORM, SPACE_GRAIN_LEVELS);
    uint32_t side = 0, block = 0;  // dots of one side of the sky with all its levels, and of the grain
    for (uint32_t k = 0; k < sky_.levels; ++k) side += (SPACE_SKY >> k) * (SPACE_SKY >> k);
    for (uint32_t k = 0; k < SPACE_GRAIN_LEVELS; ++k) block += (SPACE_GRAIN >> k) * (SPACE_GRAIN >> k) * (SPACE_GRAIN >> k);
    vk::Buffer dots = device_.createBuffer(4ull * std::max(6 * side, block),
                                           VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Device);
    const VkDescriptorPool pool = device_.createPool(1, 1, 0, 0);
    const VkDescriptorSet set = device_.allocateSet(pool, makeLayout_);
    const vk::Binding made{0, STORAGE, &dots};
    device_.write(set, {&made, 1});
    const auto run = [&](VkCommandBuffer cmd, VkPipeline pipeline, const Make& push, uint32_t count) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, makePL_, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(cmd, makePL_, CS, 0, sizeof push, &push);
        vkCmdDispatch(cmd, (count + 63) / 64, 1, 1);
        vk::computeBarrier(cmd);
    };
    // Each level is the average of the one before it. One side at a time, so that other apps get their turn.
    for (uint32_t k = 0; k < 6; ++k)
        device_.immediate([&](VkCommandBuffer cmd) {
            Make push{0, 0, k, SPACE_SKY, 0, k * side, 0};
            for (; push.level < sky_.levels; ++push.level) {
                run(cmd, makeSky_, push, push.size * push.size);
                push.from = push.to;
                push.to += push.size * push.size;
                push.size /= 2;
            }
        });
    device_.immediate([&](VkCommandBuffer cmd) {
        vk::barrier(cmd, WORK, VK_ACCESS_2_SHADER_WRITE_BIT, COPY, VK_ACCESS_2_TRANSFER_READ_BIT);
        device_.fillBox(cmd, sky_, dots, LOOK);
    });
    device_.immediate([&](VkCommandBuffer cmd) {
        Make push{0, 0, 0, SPACE_GRAIN, 0, 0, 0};
        for (; push.level < SPACE_GRAIN_LEVELS; ++push.level) {
            const uint32_t count = push.size * push.size * push.size;
            run(cmd, makeGrain_, push, count);
            push.from = push.to;
            push.to += count;
            push.size /= 2;
        }
        vk::barrier(cmd, WORK, VK_ACCESS_2_SHADER_WRITE_BIT, COPY, VK_ACCESS_2_TRANSFER_READ_BIT);
        device_.fillBlock(cmd, grain_, dots, LOOK);
    });
    vkDestroyDescriptorPool(device_.handle(), pool, nullptr);
    device_.destroy(dots);
    vk::Binding b[] = {{5, IMAGE}, {6, IMAGE}};
    b[0].image = &sky_;
    b[0].sampler = leveled_;
    b[1].image = &grain_;
    b[1].sampler = around_;
    device_.write(images_, b);
    THEIA_LOGI("Sky and grain of stars made in %.0f ms", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
}

void Space::drawParticles(VkCommandBuffer cmd, VkPipeline pipeline, const Pass& pass, Kind kind, const vk::Buffer& corners, const vk::Buffer& args) const {
    vkCmdBindPipeline(cmd, GFX, pipeline);
    vkCmdPushConstants(cmd, drawPL_, VS | FS, 0, sizeof pass, &pass);
    vkCmdBindIndexBuffer(cmd, corners.handle, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexedIndirect(cmd, args.handle, 4 * GAS_ARGS + uint32_t(kind) * sizeof(VkDrawIndexedIndirectCommand), 1, sizeof(VkDrawIndexedIndirectCommand));
}

void Space::drawAll(VkCommandBuffer cmd, VkPipeline pipeline, uint32_t before, If there, const vk::Buffer& args) const {
    const Pass pass{{}, before};
    vkCmdBindPipeline(cmd, GFX, pipeline);
    vkCmdPushConstants(cmd, drawPL_, VS | FS, 0, sizeof pass, &pass);
    vkCmdDrawIndirect(cmd, args.handle, 4 * GAS_ARGS + 2 * sizeof(VkDrawIndexedIndirectCommand) + uint32_t(there) * sizeof(VkDrawIndirectCommand), 1, sizeof(VkDrawIndirectCommand));
}

void Space::drawFine(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& corners, const vk::Buffer& args) const {
    begin(cmd, frame);
    for (const VkPipeline p : {cores_, fine_}) drawParticles(cmd, p, {{1, 1, 0, 0}, 0}, Kind::Fine, corners, args);
}

void Space::keepDepth(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& args) const {
    begin(cmd, frame);
    drawAll(cmd, keep_, 0, If::Wide, args);
}

void Space::drawWhere(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& args) const {
    begin(cmd, frame);
    drawAll(cmd, where_, 0, If::Wide, args);
}

void Space::drawWide(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Image& gas, const vk::Image& where, const vk::Buffer& corners, const vk::Buffer& args) const {
    begin(cmd, frame);
    // The picture of the gas begins one of the larger dots after this one.
    const float x = float(gas.width) / float(WIDE_DOTS * where.width), y = float(gas.height) / float(WIDE_DOTS * where.height);
    for (uint32_t before = 0; before < WIDE_PARTS; ++before) {
        const VkViewport part{float(before * where.width), 0, float(where.width), float(where.height), 0, 1};
        const VkRect2D inside{{int32_t(before * where.width), 0}, {where.width, where.height}};
        vkCmdSetViewport(cmd, 0, 1, &part);
        vkCmdSetScissor(cmd, 0, 1, &inside);
        const Pass pass{{x, y, x + 2.0f / float(where.width) - 1, y + 2.0f / float(where.height) - 1}, before};
        if (!before) drawParticles(cmd, wideCores_, pass, Kind::Wide, corners, args);  // in the other parts some are seen only in part
        drawParticles(cmd, wide_, pass, Kind::Wide, corners, args);
    }
}

void Space::layWide(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& args) const {
    begin(cmd, frame);
    drawAll(cmd, layAtop_, 1, If::Wide, args);
    drawAll(cmd, eachAtop_, 1, If::Wide, args);
    drawAll(cmd, layBehind_, 0, If::Wide, args);
    drawAll(cmd, eachBehind_, 0, If::Rims, args);  // what is behind all else needs that only there
}

void Space::begin(VkCommandBuffer cmd, VkDescriptorSet frame) const {
    const VkDescriptorSet sets[] = {frame, images_};
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 2, sets, 0, nullptr);
}

void Space::draw(VkCommandBuffer cmd, VkPipeline pipeline, const Step& step, uint32_t corners, uint32_t things, uint32_t first) const {
    vkCmdBindPipeline(cmd, GFX, pipeline);
    vkCmdPushConstants(cmd, drawPL_, VS | FS, 0, sizeof step, &step);
    vkCmdDraw(cmd, corners, things, 0, first);
}

void Space::drawNear(VkCommandBuffer cmd, VkDescriptorSet frame, const gpu::FrameUniforms& u, const vk::Image& near) const {
    const auto depth = [&](const gpu::Vec4f& p) {
        return (p.x - u.camPos.x) * u.camForward.x + (p.y - u.camPos.y) * u.camForward.y + (p.z - u.camPos.z) * u.camForward.z;
    };
    const uint32_t stars = u.mode.x == VIEW_THERMAL ? uint32_t(u.space.z) : 0, planets = uint32_t(u.gas.w);
    const bool several = u.hole[1].w > 0;
    begin(cmd, frame);
    // From one black hole to the next. How far away stars are only the GPU knows, so it leaves out those of other steps.
    Step step{{1.0f / float(near.width), 1.0f / float(near.height)}, -1e9f, 0, 0, 0, 0};
    for (uint32_t k = 0, planet = 0;; ++k) {
        const bool hole = k < MAX_HOLES && u.hole[k].w > 0;
        step.to = hole ? depth(u.hole[k]) : 1e9f;
        uint32_t end = planet;
        while (end < planets && depth(u.globe[end]) <= step.to) ++end;
        // First what lies before the gas there, where there is some, then the gas and all the rest.
        for (const uint32_t before : {1u, 0u}) {
            step.which = before;
            if (!before) draw(cmd, gas_, step, 3);
            step.after = step.from;
            for (uint32_t p = planet;; ++p) {
                step.until = p < end ? depth(u.globe[p]) : step.to;
                if (stars) {
                    draw(cmd, air_, step, 6, stars);
                    draw(cmd, arc_, step, 6, stars * STAR_ARCS);
                }
                if (p == end) break;
                draw(cmd, globe_, step, 6, 1, p);
                step.after = step.until;
            }
        }
        if (!hole) return;
        step.which = k;
        draw(cmd, several ? holes_ : hole_, step, 6);
        step.from = step.to;
        planet = end;
    }
}

void Space::drawShine(VkCommandBuffer cmd, VkDescriptorSet frame) const {
    begin(cmd, frame);
    draw(cmd, shine_, {}, 3);
}

void Space::draw(VkCommandBuffer cmd, VkDescriptorSet frame, const gpu::FrameUniforms& u, uint32_t width, uint32_t height, bool small) const {
    begin(cmd, frame);
    const size_t holes = u.hole[1].w > 0 ? 2 : u.hole[0].w > 0 ? 1 : 0;
    draw(cmd, (small ? small_ : picture_)[holes], {{1.0f / float(width), 1.0f / float(height)}, 0, 0, 0, 0, 0}, 3);
}

}  // namespace theia
