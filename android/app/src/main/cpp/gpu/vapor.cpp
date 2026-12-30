#include "gpu/vapor.h"

#include <climits>

#include "shared/render_types.h"

namespace theia {
namespace {

constexpr uint32_t kCells = VAPOR_SIDE * VAPOR_SIDE * VAPOR_HIGH, kAll = kCells * VAPOR_BOXES;
constexpr auto STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
constexpr auto IMAGE = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkPipelineStageFlags2 CS = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, COPY = VK_PIPELINE_STAGE_2_TRANSFER_BIT;

}  // namespace

Vapor::Vapor(vk::Device& device, VkDescriptorSetLayout particles, VkDescriptorSetLayout frame, VkDescriptorSetLayout depths,
             const vk::Buffer& ramps, VkSampler smooth, VkFormat picture)
    : device_(device) {
    VkDescriptorSetLayoutBinding cells[4];
    constexpr VkShaderStageFlags FS = VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding seen[] = {{0, IMAGE, 1, FS, nullptr}, {1, STORAGE, 1, FS, nullptr}, {2, IMAGE, 1, FS, nullptr},
                                                 {3, IMAGE, 1, FS, nullptr}, {4, STORAGE, 1, FS, nullptr}};
    for (uint32_t i = 0; i < 4; ++i) cells[i] = {i, STORAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    cellsLayout_ = device.createSetLayout(cells);
    blockLayout_ = device.createSetLayout(seen);
    const VkDescriptorSetLayout work[] = {particles, cellsLayout_}, draw[] = {frame, depths, blockLayout_};
    workPL_ = device.createPipelineLayout(work, 4, VK_SHADER_STAGE_COMPUTE_BIT);
    drawPL_ = device.createPipelineLayout(draw, 0, VK_SHADER_STAGE_FRAGMENT_BIT);
    gather_ = device.createCompute("vapor_gather.comp", workPL_);
    join_ = device.createCompute("vapor_join.comp", workPL_);
    flow_ = device.createCompute("vapor_flow.comp", workPL_);
    light_ = device.createCompute("vapor_light.comp", workPL_);
    draw_ = device.createGraphics({"fullscreen.vert", "vapor.frag", drawPL_, {picture}, vk::Device::GraphicsDesc::Blend::None});

    constexpr VkBufferUsageFlags KEPT = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    sums_ = device.createBuffer(4ull * (VAPOR_HEAD + kAll), KEPT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Device);
    cloud_ = device.createBuffer(4ull * kAll, KEPT, vk::Memory::Device);
    lit_ = device.createBuffer(8ull * kAll, KEPT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Device);
    moves_ = device.createBuffer(2 * 8ull * VAPOR_FLOW_CELLS, KEPT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Device);
    block_ = device.createBlock(VAPOR_SIDE, VAPOR_SIDE, VAPOR_HIGH * VAPOR_BOXES, VK_FORMAT_R16G16B16A16_SFLOAT);
    moving_ = device.createBlock(VAPOR_SIDE / VAPOR_FLOW, VAPOR_SIDE / VAPOR_FLOW, 2 * VAPOR_HIGH / VAPOR_FLOW * VAPOR_BOXES, VK_FORMAT_R16G16B16A16_SFLOAT);  // above it the paint
    swirls_ = device.createBlock(VAPOR_NOISE, VAPOR_NOISE, VAPOR_NOISE, VK_FORMAT_R8G8B8A8_UNORM, VAPOR_NOISE_LEVELS);
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.maxLod = VK_LOD_CLAMP_NONE;
    vkCreateSampler(device.handle(), &si, nullptr, &around_);
    pool_ = device.createPool(2, 6, 0, 3);
    cells_ = device.allocateSet(pool_, cellsLayout_);
    const vk::Binding b[] = {{0, STORAGE, &sums_}, {1, STORAGE, &cloud_}, {2, STORAGE, &lit_}, {3, STORAGE, &moves_}};
    device.write(cells_, b);
    look_ = device.allocateSet(pool_, blockLayout_);
    vk::Binding s[] = {{0, IMAGE}, {1, STORAGE, &sums_}, {2, IMAGE}, {3, IMAGE}, {4, STORAGE, &ramps}};
    s[0].image = &block_;
    s[0].sampler = smooth;
    s[2].image = &swirls_;
    s[2].sampler = around_;
    s[3].image = &moving_;
    s[3].sampler = smooth;
    device.write(look_, s);

    const VkPipeline noise = device.createCompute("vapor_noise.comp", workPL_);
    device.immediate([&](VkCommandBuffer cmd) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, noise);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, workPL_, 1, 1, &cells_, 0, nullptr);
        for (uint32_t k = 0; k < VAPOR_NOISE_LEVELS; ++k) {
            if (k) vk::computeBarrier(cmd);
            vkCmdPushConstants(cmd, workPL_, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &k);
            const uint32_t n = VAPOR_NOISE >> k;
            vkCmdDispatch(cmd, (n * n * n + 63) / 64, 1, 1);
        }
        vk::barrier(cmd, CS, VK_ACCESS_2_SHADER_WRITE_BIT, COPY, VK_ACCESS_2_TRANSFER_READ_BIT);
        device.fillBlock(cmd, swirls_, lit_, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    });
    vkDestroyPipeline(device.handle(), noise, nullptr);
}

Vapor::~Vapor() {
    const VkDevice d = device_.handle();
    vkDestroyDescriptorPool(d, pool_, nullptr);
    vkDestroySampler(d, around_, nullptr);
    device_.destroy(block_);
    device_.destroy(moving_);
    device_.destroy(swirls_);
    for (vk::Buffer* b : {&sums_, &cloud_, &lit_, &moves_}) device_.destroy(*b);
    for (VkPipeline p : {gather_, join_, flow_, light_, draw_}) vkDestroyPipeline(d, p, nullptr);
    for (VkPipelineLayout l : {workPL_, drawPL_}) vkDestroyPipelineLayout(d, l, nullptr);
    for (VkDescriptorSetLayout l : {cellsLayout_, blockLayout_}) vkDestroyDescriptorSetLayout(d, l, nullptr);
}

void Vapor::gather(VkCommandBuffer cmd, VkDescriptorSet particles, const vk::Buffer& counts) const {
    vk::barrier(cmd, CS | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    const int32_t nowhere[] = {INT_MAX, INT_MAX, INT_MAX, INT_MIN, INT_MIN, INT_MIN};
    vkCmdUpdateBuffer(cmd, sums_.handle, 0, sizeof nowhere, nowhere);
    vkCmdFillBuffer(cmd, sums_.handle, sizeof nowhere, VK_WHOLE_SIZE, 0);
    vk::barrier(cmd, CS | COPY, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, CS | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    const VkDescriptorSet sets[] = {particles, cells_};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, workPL_, 0, 2, sets, 0, nullptr);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, gather_);
    vkCmdDispatchIndirect(cmd, counts.handle, 4 * VAPOR_ARGS);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, join_);
    for (uint32_t box = VAPOR_BOXES; box-- > 0;) {  // the widest one first
        vk::computeBarrier(cmd);
        vkCmdPushConstants(cmd, workPL_, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &box);
        vkCmdDispatch(cmd, (kCells + 63) / 64, 1, 1);
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, flow_);
    vkCmdDispatch(cmd, (VAPOR_FLOW_CELLS + 63) / 64, 1, 1);
    vk::computeBarrier(cmd);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, light_);
    vkCmdDispatch(cmd, (kAll + 63) / 64, 1, 1);
    vk::barrier(cmd, CS, VK_ACCESS_2_SHADER_WRITE_BIT, COPY | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT);
    device_.fillBlock(cmd, block_, lit_, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    device_.fillBlock(cmd, moving_, moves_, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
}

void Vapor::draw(VkCommandBuffer cmd, VkDescriptorSet frame, VkDescriptorSet depths) const {
    const VkDescriptorSet sets[] = {frame, depths, look_};
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, draw_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, drawPL_, 0, 3, sets, 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

}  // namespace theia
