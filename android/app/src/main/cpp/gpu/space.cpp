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

}  // namespace

Space::Space(vk::Device& device, VkDescriptorSetLayout frame, VkSampler smooth, VkFormat glow, VkFormat depth, VkFormat output)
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
    for (VkPipeline p : {gas_, shine_, picture_, makeSky_, makeGrain_}) vkDestroyPipeline(d, p, nullptr);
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
