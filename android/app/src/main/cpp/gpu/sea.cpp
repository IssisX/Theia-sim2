#include "gpu/sea.h"

#include "shared/render_types.h"

namespace theia {
namespace {

constexpr auto STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
constexpr VkPipelineStageFlags2 CS = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, COPY = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                SEEN = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
constexpr uint32_t kCells = 6 * SEA_CELLS * SEA_CELLS, kRegions = 6 * SEA_REGIONS * SEA_REGIONS, kCorners = 36 * SEA_CELLS * SEA_CELLS;  // of a body

}  // namespace

Sea::Sea(vk::Device& device, VkDescriptorSetLayout particles, VkDescriptorSetLayout frame, VkDescriptorSetLayout maps,
         VkDescriptorSetLayout core, VkFormat picture, VkFormat depth)
    : device_(device) {
    VkDescriptorSetLayoutBinding work[4], seen[4];
    for (uint32_t i = 0; i < 4; ++i) {
        work[i] = {i, STORAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        seen[i] = {i, STORAGE, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    }
    workLayout_ = device.createSetLayout(work);
    seenLayout_ = device.createSetLayout(seen);
    const VkDescriptorSetLayout works[] = {particles, workLayout_}, draws[] = {frame, maps, core, seenLayout_};
    workPL_ = device.createPipelineLayout(works, 4, VK_SHADER_STAGE_COMPUTE_BIT);
    drawPL_ = device.createPipelineLayout(draws, 0, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
    middle_ = device.createCompute("sea_middle.comp", workPL_);
    high_ = device.createCompute("sea_high.comp", workPL_);
    sum_ = device.createCompute("sea_sum.comp", workPL_);
    knotted_ = device.createCompute("sea_knots.comp", workPL_);
    listed_ = device.createCompute("sea_rafts.comp", workPL_);
    cover_ = device.createCompute("sea_cover.comp", workPL_);
    vk::Device::GraphicsDesc draw{"sea.vert", "sea.frag", drawPL_, {picture}, vk::Device::GraphicsDesc::Blend::None};
    draw.depthFormat = depth;
    draw_ = device.createGraphics(draw);
    draw.colorFormats.push_back(picture);
    drawGlowing_ = device.createGraphics(draw);

    constexpr VkBufferUsageFlags KEPT = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    sums_ = device.createBuffer(4ull * SEA_WORDS * kCells * SEA_BODIES, KEPT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Device);
    rafts_ = device.createBuffer(16 * (SEA_BODIES + 1) + sizeof(gpu::SeaRaft) * SEA_RAFTS, KEPT, vk::Memory::Device);
    knots_ = device.createBuffer(sizeof(gpu::SeaKnot) * SEA_KNOTS * SEA_BODIES, KEPT, vk::Memory::Device);
    near_ = device.createBuffer(4ull * SEA_NEAR * kRegions * SEA_BODIES, KEPT, vk::Memory::Device);
    corners_ = device.createBuffer(4ull * kCorners, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, vk::Memory::Upload);
    uint32_t* c = corners_.as<uint32_t>();
    constexpr uint32_t kRow = SEA_CELLS + 1;
    for (uint32_t side = 0; side < 6; ++side)
        for (uint32_t y = 0; y < SEA_CELLS; ++y)
            for (uint32_t x = 0; x < SEA_CELLS; ++x) {
                const uint32_t o = (side * kRow + y) * kRow + x;
                for (uint32_t k : {o, o + 1, o + kRow, o + 1, o + kRow + 1, o + kRow}) *c++ = k;
            }

    pool_ = device.createPool(2, 8, 0, 0);
    const vk::Binding b[] = {{0, STORAGE, &sums_}, {1, STORAGE, &rafts_}, {2, STORAGE, &knots_}, {3, STORAGE, &near_}};
    for (auto [set, layout] : {std::pair{&work_, workLayout_}, std::pair{&seen_, seenLayout_}}) {
        *set = device.allocateSet(pool_, layout);
        device.write(*set, b);
    }
}

Sea::~Sea() {
    const VkDevice d = device_.handle();
    vkDestroyDescriptorPool(d, pool_, nullptr);
    for (vk::Buffer* b : {&sums_, &rafts_, &knots_, &near_, &corners_}) device_.destroy(*b);
    for (VkPipeline p : {middle_, high_, sum_, knotted_, listed_, cover_, draw_, drawGlowing_}) vkDestroyPipeline(d, p, nullptr);
    for (VkPipelineLayout l : {workPL_, drawPL_}) vkDestroyPipelineLayout(d, l, nullptr);
    for (VkDescriptorSetLayout l : {workLayout_, seenLayout_}) vkDestroyDescriptorSetLayout(d, l, nullptr);
}

void Sea::lay(VkCommandBuffer cmd, VkDescriptorSet particles, const vk::Buffer& counts, uint32_t bodies) const {
    // The picture before may still be looking at the last one.
    vk::barrier(cmd, CS | SEEN, VK_ACCESS_2_SHADER_WRITE_BIT, COPY | CS, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    vkCmdFillBuffer(cmd, sums_.handle, 0, 4ull * SEA_WORDS * kCells * bodies, 0);
    vk::barrier(cmd, CS | COPY, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, CS | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    const VkDescriptorSet sets[] = {particles, work_};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, workPL_, 0, 2, sets, 0, nullptr);
    const auto bind = [&](VkPipeline p, uint32_t push = 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
        vkCmdPushConstants(cmd, workPL_, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &push);
    };
    const auto listed = [&] { vkCmdDispatchIndirect(cmd, counts.handle, 4 * SEA_ARGS); };
    bind(middle_);
    vkCmdDispatch(cmd, bodies, 1, 1);
    vk::computeBarrier(cmd);
    bind(middle_, 1);
    vkCmdDispatch(cmd, 1, 1, 1);
    vk::computeBarrier(cmd);
    bind(high_);
    listed();
    vk::computeBarrier(cmd);
    bind(high_, 1);
    vkCmdDispatch(cmd, (kCells * bodies + 63) / 64, 1, 1);
    vk::computeBarrier(cmd);
    bind(sum_);
    listed();
    vk::computeBarrier(cmd);
    bind(knotted_);
    vkCmdDispatch(cmd, (SEA_KNOTS * bodies + 63) / 64, 1, 1);
    vk::computeBarrier(cmd);
    bind(listed_);
    vkCmdDispatch(cmd, (kRegions * bodies + 63) / 64, 1, 1);
    bind(cover_);
    listed();
    vk::computeBarrier(cmd);
}

void Sea::draw(VkCommandBuffer cmd, VkDescriptorSet frame, VkDescriptorSet maps, VkDescriptorSet core, uint32_t bodies, bool glowing) const {
    const VkDescriptorSet sets[] = {frame, maps, core, seen_};
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, glowing ? drawGlowing_ : draw_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, drawPL_, 0, 4, sets, 0, nullptr);
    vkCmdBindIndexBuffer(cmd, corners_.handle, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, kCorners, bodies, 0, 0, 0);
}

}  // namespace theia
