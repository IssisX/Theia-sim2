#include "gpu/galaxies.h"

#include "shared/render_types.h"

namespace theia {
namespace {

constexpr VkFormat kLight = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr auto IMAGE = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkShaderStageFlags CS = VK_SHADER_STAGE_COMPUTE_BIT, SEEN = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr VkPipelineStageFlags2 LOOKED = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                OUT = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, WORK = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                                COPY = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
constexpr auto GFX = VK_PIPELINE_BIND_POINT_GRAPHICS, COMPUTE = VK_PIPELINE_BIND_POINT_COMPUTE;
constexpr uint32_t kImages = 4;  // the dust of the first galaxy and of the other one, the light, the glow

}  // namespace

Galaxies::Galaxies(vk::Device& device, VkDescriptorSetLayout particles, VkDescriptorSetLayout live, VkDescriptorSetLayout replay,
                   VkDescriptorSetLayout frame, VkSampler smooth, VkFormat output)
    : device_(device), smooth_(smooth) {
    VkDescriptorSetLayoutBinding seen[kImages];
    for (uint32_t i = 0; i < kImages; ++i) seen[i] = {i, IMAGE, 1, SEEN, nullptr};
    imagesLayout_ = device.createSetLayout(seen);
    const VkDescriptorSetLayout lives[] = {particles, live}, replays[] = {particles, replay}, draws[] = {frame, imagesLayout_};
    livePL_ = device.createPipelineLayout(lives, 0, CS);
    replayPL_ = device.createPipelineLayout(replays, 0, CS);
    drawPL_ = device.createPipelineLayout(draws, 0, SEEN);
    live_ = device.createCompute("galaxy_live.comp", livePL_);
    replay_ = device.createCompute("galaxy_replay.comp", replayPL_);
    list_ = device.createCompute("galaxy_stars.comp", livePL_);
    using Blend = vk::Device::GraphicsDesc::Blend;
    constexpr auto POINTS = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    dustDraw_ = device.createGraphics({"galaxy_dust.vert", "galaxy_dust.frag", drawPL_, {kLight, kLight}, Blend::Additive, POINTS});
    far_ = device.createGraphics({"galaxy_far.vert", "galaxy_far.frag", drawPL_, {kLight}, Blend::Additive, POINTS});
    star_ = device.createGraphics({"galaxy_star.vert", "galaxy_star.frag", drawPL_, {kLight}, Blend::Additive, POINTS});
    glow_ = device.createGraphics({"fullscreen.vert", "galaxy_glow.frag", drawPL_, {kLight}, Blend::None});
    picture_ = device.createGraphics({"fullscreen.vert", "galaxy.frag", drawPL_, {output}, Blend::None});
    night_ = device.createGraphics({"fullscreen.vert", "galaxy_night.frag", drawPL_, {output}, Blend::None});
    pool_ = device.createPool(1, 0, 0, kImages);
    images_ = device.allocateSet(pool_, imagesLayout_);
}

Galaxies::~Galaxies() {
    release();
    const VkDevice d = device_.handle();
    vkDestroyDescriptorPool(d, pool_, nullptr);
    for (VkPipeline p : {live_, replay_, list_, dustDraw_, far_, star_, glow_, picture_, night_}) vkDestroyPipeline(d, p, nullptr);
    for (VkPipelineLayout l : {livePL_, replayPL_, drawPL_}) vkDestroyPipelineLayout(d, l, nullptr);
    vkDestroyDescriptorSetLayout(d, imagesLayout_, nullptr);
}

void Galaxies::release() {
    for (vk::Image* im : {&dust_[0], &dust_[1], &light_}) device_.destroy(*im);
}

void Galaxies::resize(uint32_t width, uint32_t height, const vk::Image& glow) {
    if (light_.width != width || light_.height != height) {
        release();
        constexpr VkImageUsageFlags kUse = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        const uint32_t w = (width + GALAXY_DUST_DOTS - 1) / GALAXY_DUST_DOTS, h = (height + GALAXY_DUST_DOTS - 1) / GALAXY_DUST_DOTS;
        for (vk::Image& im : dust_) im = device_.createImage(w, h, kLight, kUse);
        light_ = device_.createImage(width, height, kLight, kUse);
        device_.immediate([&](VkCommandBuffer cmd) {
            for (const vk::Image* im : {&dust_[0], &dust_[1], &light_})
                vk::transition(cmd, im->handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0, LOOKED,
                               VK_ACCESS_2_SHADER_READ_BIT);
        });
    }
    vk::Binding b[kImages];
    const vk::Image* images[kImages] = {&dust_[0], &dust_[1], &light_, &glow};
    for (uint32_t i = 0; i < kImages; ++i) {
        b[i] = {i, IMAGE};
        b[i].image = images[i];
        b[i].sampler = smooth_;
    }
    device_.write(images_, b);
}

void Galaxies::list(VkCommandBuffer cmd, VkDescriptorSet particles, VkDescriptorSet source, bool live, const vk::Buffer& counts, uint32_t many) const {
    // The picture before may still be drawn from what this writes anew.
    vk::barrier(cmd, WORK | COPY | LOOKED | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, COPY,
                VK_ACCESS_2_TRANSFER_WRITE_BIT);
    const uint32_t none[GALAXY_ARGS_WORDS] = {0, 1, 0, 0, 0};
    vkCmdUpdateBuffer(cmd, counts.handle, 4 * GALAXY_ARGS, sizeof none, none);
    vk::barrier(cmd, WORK | COPY | LOOKED, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, WORK, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    const VkPipelineLayout layout = live ? livePL_ : replayPL_;
    const VkDescriptorSet sets[] = {particles, source};
    vkCmdBindPipeline(cmd, COMPUTE, live ? live_ : replay_);
    vkCmdBindDescriptorSets(cmd, COMPUTE, layout, 0, 2, sets, 0, nullptr);
    vkCmdDispatch(cmd, (many + 63) / 64, 1, 1);
    vk::computeBarrier(cmd);
    vkCmdBindPipeline(cmd, COMPUTE, list_);
    vkCmdBindDescriptorSets(cmd, COMPUTE, livePL_, 0, 1, sets, 0, nullptr);
    vkCmdDispatch(cmd, (many + 63) / 64, 1, 1);
    vk::barrier(cmd, WORK, VK_ACCESS_2_SHADER_WRITE_BIT, LOOKED | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
}

void Galaxies::begin(VkCommandBuffer cmd, std::span<const vk::Image> into) const {
    VkRenderingAttachmentInfo att[2]{};
    for (size_t i = 0; i < into.size(); ++i) {
        vk::transition(cmd, into[i].handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, LOOKED, VK_ACCESS_2_SHADER_READ_BIT, OUT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        att[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att[i].imageView = into[i].view;
        att[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {into[0].width, into[0].height}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = uint32_t(into.size());
    ri.pColorAttachments = att;
    vkCmdBeginRendering(cmd, &ri);
    const VkViewport view{0, 0, float(into[0].width), float(into[0].height), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &view);
    vkCmdSetScissor(cmd, 0, 1, &ri.renderArea);
}

void Galaxies::end(VkCommandBuffer cmd, std::span<const vk::Image> into) const {
    vkCmdEndRendering(cmd);
    for (const vk::Image& im : into)
        vk::transition(cmd, im.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, OUT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                       LOOKED, VK_ACCESS_2_SHADER_READ_BIT);
}

void Galaxies::drawDust(VkCommandBuffer cmd, VkDescriptorSet frame, uint32_t gas) const {
    begin(cmd, dust_);
    // The set names both pictures of it as well, but this looks at neither.
    vkCmdBindPipeline(cmd, GFX, dustDraw_);
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 1, &frame, 0, nullptr);
    vkCmdDraw(cmd, gas * GALAXY_CLOUDS, 1, 0, 0);
    end(cmd, dust_);
}

void Galaxies::drawStars(VkCommandBuffer cmd, VkDescriptorSet frame, const vk::Buffer& counts, bool night) const {
    begin(cmd, {&light_, 1});
    const VkDescriptorSet sets[] = {frame, images_};
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 2, sets, 0, nullptr);
    vkCmdBindPipeline(cmd, GFX, far_);
    vkCmdDraw(cmd, GALAXY_FAR + (night ? GALAXY_NEIGHBORS : 0), 1, 0, 0);
    vkCmdBindPipeline(cmd, GFX, star_);
    vkCmdDrawIndirect(cmd, counts.handle, 4 * GALAXY_ARGS, 1, sizeof(VkDrawIndirectCommand));
    end(cmd, {&light_, 1});
}

void Galaxies::whole(VkCommandBuffer cmd, VkPipeline pipeline, VkDescriptorSet frame) const {
    const VkDescriptorSet sets[] = {frame, images_};
    vkCmdBindDescriptorSets(cmd, GFX, drawPL_, 0, 2, sets, 0, nullptr);
    vkCmdBindPipeline(cmd, GFX, pipeline);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}
void Galaxies::drawGlow(VkCommandBuffer cmd, VkDescriptorSet frame) const { whole(cmd, glow_, frame); }
void Galaxies::draw(VkCommandBuffer cmd, VkDescriptorSet frame, bool night) const { whole(cmd, night ? night_ : picture_, frame); }

}  // namespace theia
