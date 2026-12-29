#include "gpu/space.h"

#include <chrono>

#include "core/log.h"
#include "shared/render_types.h"

namespace theia {
namespace {

constexpr auto STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
constexpr auto IMAGE = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkShaderStageFlags CS = VK_SHADER_STAGE_COMPUTE_BIT, FS = VK_SHADER_STAGE_FRAGMENT_BIT, VS = VK_SHADER_STAGE_VERTEX_BIT;
constexpr uint32_t kImages = 7;  // the five targets, the sky, the grain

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

void markStars(gpu::FrameUniforms& u) {
    std::copy(std::begin(kSpots), std::end(kSpots), u.spot);
    std::copy(std::begin(kArcs), std::end(kArcs), u.arc);
    std::copy(std::begin(kArcWays), std::end(kArcWays), u.arcWay);
}

Space::Space(vk::Device& device, VkDescriptorSetLayout frame, VkSampler smooth, VkFormat glow, VkFormat depth, VkFormat small, VkFormat output)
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
    drawPL_ = device.createPipelineLayout(sets, 0, VS | FS);
    makePL_ = device.createPipelineLayout({&makeLayout_, 1}, sizeof(Make), CS);
    using Blend = vk::Device::GraphicsDesc::Blend;
    gas_ = device.createGraphics({"gas.vert", "gas.frag", drawPL_, {glow, depth, glow}, Blend::Premultiplied});
    shine_ = device.createGraphics({"fullscreen.vert", "space_shine.frag", drawPL_, {glow}, Blend::None});
    small_ = device.createGraphics({"fullscreen.vert", "space.frag", drawPL_, {small}, Blend::None});
    picture_ = device.createGraphics({"fullscreen.vert", "space.frag", drawPL_, {output}, Blend::None});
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
    for (VkPipeline p : {gas_, shine_, small_, picture_, makeSky_, makeGrain_}) vkDestroyPipeline(d, p, nullptr);
    for (VkPipelineLayout l : {drawPL_, makePL_}) vkDestroyPipelineLayout(d, l, nullptr);
    for (VkDescriptorSetLayout l : {imagesLayout_, makeLayout_}) vkDestroyDescriptorSetLayout(d, l, nullptr);
    for (VkSampler s : {leveled_, around_}) vkDestroySampler(d, s, nullptr);
}

void Space::bind(const Targets& t) {
    const vk::Image* images[] = {t.gas, t.depth, t.home, t.bloom, t.front};
    vk::Binding b[std::size(images)];
    for (uint32_t i = 0; i < std::size(images); ++i) {
        b[i] = {i, IMAGE};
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

void Space::drawGas(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& corners, uint32_t particles) const {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gas_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, drawPL_, 0, 1, &frame, 0, nullptr);
    vkCmdBindIndexBuffer(cmd, corners.handle, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, particles * 6, 1, 0, 0, 0);
}

void Space::cover(VkCommandBuffer cmd, VkDescriptorSet frame, VkPipeline pipeline) const {
    const VkDescriptorSet sets[] = {frame, images_};
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, drawPL_, 0, 2, sets, 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

}  // namespace theia
