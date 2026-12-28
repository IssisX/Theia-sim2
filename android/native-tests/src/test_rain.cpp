// Rock that falls back: which shocks are landings, and what a ray meets of a fireball. Both as the app's shaders do it.
#include <cmath>

#include "gpu.h"
#include "shared/render_types.h"

using namespace theia;

namespace {

constexpr uint32_t kRainSpv[] = {
#include "test_rain.comp.inc"
};

struct Case {
    Vec4f eye, front, rock;
};

std::vector<Vec4f> ask(const std::vector<Case>& cases, const Vec4f& rain) {
    vk::Device& device = test::gpu().device;
    constexpr auto CS = VK_SHADER_STAGE_COMPUTE_BIT;
    constexpr auto UNIFORM = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    const VkDescriptorSetLayoutBinding layoutOf[] = {{0, UNIFORM, 1, CS, nullptr}, {1, STORAGE, 1, CS, nullptr}, {2, STORAGE, 1, CS, nullptr}};
    const VkDescriptorSetLayout setLayout = device.createSetLayout(layoutOf);
    const VkPipelineLayout layout = device.createPipelineLayout({&setLayout, 1}, 0, CS);
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = sizeof kRainSpv;
    mi.pCode = kRainSpv;
    VkShaderModule module;
    vkCreateShaderModule(device.handle(), &mi, nullptr, &module);
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = CS;
    ci.stage.module = module;
    ci.stage.pName = "main";
    ci.layout = layout;
    VkPipeline pipeline;
    vkCreateComputePipelines(device.handle(), VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline);
    vkDestroyShaderModule(device.handle(), module, nullptr);

    const size_t n = cases.size();
    vk::Buffer frame = device.createBuffer(sizeof(gpu::FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, vk::Memory::Upload);
    vk::Buffer in = device.createBuffer(n * sizeof(Case), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
    vk::Buffer out = device.createBuffer(n * sizeof(Vec4f), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Readback);
    auto& u = *frame.as<gpu::FrameUniforms>() = {};
    u.planet = {0, 0, 0, 1};
    u.rain = {rain.x, rain.y, rain.z, rain.w};
    std::memcpy(in.map, cases.data(), n * sizeof(Case));
    const VkDescriptorPool pool = device.createPool(1, 2, 1, 0);
    const VkDescriptorSet set = device.allocateSet(pool, setLayout);
    const vk::Binding bound[] = {{0, UNIFORM, &frame}, {1, STORAGE, &in}, {2, STORAGE, &out}};
    device.write(set, bound);
    device.immediate([&](VkCommandBuffer cmd) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
        vkCmdDispatch(cmd, uint32_t(n), 1, 1);
    });
    device.invalidate(out);
    std::vector<Vec4f> result(out.as<Vec4f>(), out.as<Vec4f>() + n);
    for (vk::Buffer* b : {&frame, &in, &out}) device.destroy(*b);
    vkDestroyPipeline(device.handle(), pipeline, nullptr);
    vkDestroyDescriptorPool(device.handle(), pool, nullptr);
    vkDestroyPipelineLayout(device.handle(), layout, nullptr);
    vkDestroyDescriptorSetLayout(device.handle(), setLayout, nullptr);
    return result;
}

}  // namespace

TEST("rain/a fireball shows in front of the eye and around it, never one that lies behind") {
    // The eye looks along +z. Each ball has a radius of 0.02.
    const std::vector<Vec4f> r = ask({{{0, 0, -0.1f, 0.02f}}, {{0, 0, 0.1f, 0.02f}}, {{0, 0, 0.01f, 0.02f}}, {{0.03f, 0, -0.1f, 0.02f}}}, {});
    CHECK(std::abs(r[0].x - 0.02f) < 1e-4 && std::abs(r[0].y - 0.1f) < 1e-4);   // ahead
    CHECK(r[1].x == 0);                                                          // behind
    CHECK(std::abs(r[2].x - 0.02f) < 1e-4 && std::abs(r[2].y + 0.01f) < 1e-4);  // around the eye
    CHECK(r[3].x == 0);                                                          // beside the ray
    CHECK_VALIDATION();
}

TEST("rain/only a shock that the recording noted, at the surface and long after a blast, is a landing") {
    const auto landing = [](Vec4f rain, float age, float energy, float noted, float r, float density, float surface) {
        return ask({{{}, {age, energy, noted, r}, {density, surface, 0, 0}}}, rain)[0].z == 1;
    };
    const Vec4f one = {1, 2, 0, 0}, two = {1, 0.4f, 0, 5};  // how long ago the last blast was, and the one before it
    CHECK(landing(one, 0.1f, 0.1f, 1, 1.02f, 0.5f, 0.3f));
    CHECK(landing(one, 0.1f, 0.1f, 1, 1.3f, 0.01f, 0));      // a loose drop
    CHECK(!landing(one, 0.1f, 0.1f, 0, 1.02f, 0.5f, 0.3f));  // from a file that knows heat but no shocks
    CHECK(!landing(one, 0.1f, 0.001f, 1, 1.02f, 0.5f, 0.3f));
    CHECK(!landing(one, 0.1f, 0.1f, 1, 0.5f, 0.5f, 0));      // deep in the rock
    CHECK(!landing(one, 0.1f, 0.1f, 1, 3, 0.01f, 0));        // far out
    CHECK(!landing(one, 1.8f, 0.1f, 1, 1.02f, 0.5f, 0.3f));  // the blast's own shock
    CHECK(!landing(one, 2.1f, 0.1f, 1, 1.02f, 0.5f, 0.3f));  // from before the first blast
    CHECK(!landing(two, 0.1f, 0.1f, 1, 1.02f, 0.5f, 0.3f));  // from the second one
    CHECK(landing(two, 0.6f, 0.1f, 1, 1.02f, 0.5f, 0.3f));   // noted before it came
    CHECK(!landing({}, 0.1f, 0.1f, 1, 1.02f, 0.5f, 0.3f));   // switched off
}
