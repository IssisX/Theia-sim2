// Thin Vulkan 1.3 layer: device selection, memory, pipelines and barriers. No third-party wrapper.
#pragma once
#include <vulkan/vulkan.h>

#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace theia::vk {

// Storage buffers that a shader stage may see. Some phone GPUs offer no more, and only they would notice.
constexpr uint32_t kStageBuffers = 24;
// Pictures likewise. This many every GPU has to offer.
constexpr uint32_t kStageImages = 16;

enum class Memory {
    Device,    // GPU only
    Upload,    // CPU writes, GPU reads
    Readback,  // GPU writes, CPU reads (cached)
};

struct Buffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* map = nullptr;
    bool coherent = true;
    template <class T> T* as() const { return static_cast<T*>(map); }
};

struct Image {
    VkImage handle = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0, height = 0, depth = 1;
    uint32_t levels = 1;
};

struct Binding {
    uint32_t slot;
    VkDescriptorType type;
    const Buffer* buffer = nullptr;
    VkDeviceSize offset = 0;
    VkDeviceSize range = VK_WHOLE_SIZE;
    const Image* image = nullptr;
    VkSampler sampler = VK_NULL_HANDLE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
};

// Thrown when the driver refuses one of the app's GPU programs. Device::error() says which.
struct Refused {};

class Device {
public:
    ~Device();
    // Fills error() and returns false when the device cannot run the app. With a file, the pipelines that the
    // driver has translated for this GPU stay there, and the next start does not wait for them again. While the driver
    // is at work, the name of the program is in FILE.at. A crash ends the app, so it is up to the next start to add
    // that name to FILE.crashed: the engine then asks for it in another way.
    bool init(const std::vector<const char*>& instanceExtensions, bool presentable, bool validation,
              const std::string& pipelineFile = {});
    // Call when all pipelines exist. Until then there is no file: should a driver ever fail on what it wrote
    // itself, the next start does without.
    bool keepPipelines();
    bool hadPipelines() const { return hadPipelines_; }  // of an earlier start
    const std::string& error() const { return error_; }

    VkInstance instance() const { return instance_; }
    VkPhysicalDevice physical() const { return physical_; }
    VkDevice handle() const { return device_; }
    VkQueue queue() const { return queue_; }
    uint32_t queueFamily() const { return family_; }
    const VkPhysicalDeviceProperties& properties() const { return props_; }
    double timestampPeriodNs() const { return props_.limits.timestampPeriod; }
    float anisotropy() const { return anisotropy_; }  // the most that samplers can do, 1 = none
    float pointMost() const { return pointMost_; }  // dots that a point can be wide
    bool canTimePictures() const { return timesPictures_; }  // whether a window takes the time a picture is meant for
    bool hasTimestamps() const { return timestampBits_ > 0; }
    uint64_t timestampMask() const { return timestampBits_ >= 64 ? ~0ull : (1ull << timestampBits_) - 1; }
    int validationErrors() const { return validationErrors_; }

    Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, Memory memory);
    void destroy(Buffer& b);
    void invalidate(const Buffer& b) const;  // make GPU writes visible to the CPU
    bool supports(VkFormat format, VkFormatFeatureFlags features) const;  // for optimally tiled images
    Image createImage(uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage);
    // A cube map with all coarser levels, four bytes a dot. To be filled from a buffer that holds one side after the other,
    // each with its levels from fine to coarse. Shaders of `readers` can sample it then.
    Image createBox(uint32_t size, VkFormat format);
    void fillBox(VkCommandBuffer cmd, const Image& box, const Buffer& from, VkPipelineStageFlags2 readers);
    // A block of dots, to be filled from a buffer again and again. `readers` have looked at the
    // last filling and will look at this one.
    Image createBlock(uint32_t w, uint32_t h, uint32_t d, VkFormat format, uint32_t levels = 1);
    void fillBlock(VkCommandBuffer cmd, const Image& block, const Buffer& from, VkPipelineStageFlags2 readers);
    void destroy(Image& i);

    VkDescriptorSetLayout createSetLayout(std::span<const VkDescriptorSetLayoutBinding> bindings);
    VkDescriptorPool createPool(uint32_t sets, uint32_t storage, uint32_t uniform, uint32_t sampled);
    VkDescriptorSet allocateSet(VkDescriptorPool pool, VkDescriptorSetLayout layout);
    void write(VkDescriptorSet set, std::span<const Binding> bindings);
    VkPipelineLayout createPipelineLayout(std::span<const VkDescriptorSetLayout> sets, uint32_t pushBytes,
                                          VkShaderStageFlags stages);
    VkPipeline createCompute(std::string_view shader, VkPipelineLayout layout);

    struct GraphicsDesc {
        std::string_view vertex, fragment;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        std::vector<VkFormat> colorFormats;
        // Behind: what is there already hides it. Atop: it hides what is there, and is seen only as far as there is something.
        // Nothing: it leaves only its depth.
        enum class Blend { None, Premultiplied, Additive, Behind, Atop, Nothing } blend = Blend::None;
        VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkFormat depthFormat = VK_FORMAT_UNDEFINED;  // set = tested, nearer is greater
        bool depthWritten = true;
        bool frontOnly = false;                      // leaves out what turns its back on the eye
    };
    VkPipeline createGraphics(const GraphicsDesc& desc);

    // Records and submits a one-off command buffer, then waits for it.
    template <class F> void immediate(F&& record) {
        VkCommandBuffer cmd = beginImmediate();
        record(cmd);
        endImmediate(cmd);
    }
    void waitIdle() { done(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle"); }
    // For the result of everything that gives the GPU work or waits for it. False when the GPU has given up, as after a
    // crash of its own.
    bool done(VkResult result, const char* what);
    // The GPU has given up. What it was working on is lost and nothing gets done from here on, but nothing hangs either,
    // and what the app itself holds is as good as before.
    bool lost() const { return lost_; }

private:
    std::string driverVersion() const;
    using Translate = std::function<VkResult(bool literal, VkPipelineCreateFlags flags, VkPipeline* out)>;
    VkPipeline translated(std::string_view shader, const Translate& translate);
    std::vector<char> takePipelines() const;
    VkCommandBuffer beginImmediate();
    void endImmediate(VkCommandBuffer cmd);
    int findMemory(uint32_t bits, VkMemoryPropertyFlags flags) const;
    void allocate(Image& im, const VkImageCreateInfo& ici);
    VkImageView viewOf(const Image& im, VkImageViewType type, const VkImageSubresourceRange& range);
    VkShaderModule createModule(std::string_view name, bool literal);
    static VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                    VkDebugUtilsMessageTypeFlagsEXT types,
                                                    const VkDebugUtilsMessengerCallbackDataEXT* data, void* user);

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t family_ = 0;
    uint32_t timestampBits_ = 0;
    bool timesPictures_ = false;
    float anisotropy_ = 1, pointMost_ = 1;
    VkPhysicalDeviceProperties props_{};
    VkPhysicalDeviceMemoryProperties memProps_{};
    VkCommandPool immediatePool_ = VK_NULL_HANDLE;
    VkPipelineCache pipelineCache_ = VK_NULL_HANDLE;
    std::string pipelineFile_;
    size_t pipelineBytes_ = 0;  // that are in the file
    bool hadPipelines_ = false;
    std::map<std::string, int> crashes_;  // of the driver, by the program it was translating
    std::map<VkDescriptorSetLayout, uint32_t> images_;  // that a set brings along
    std::string error_;
    bool lost_ = false;
    int validationErrors_ = 0;
};

// Global memory barrier. A handful of coarse barriers beats dozens of per-buffer ones here:
// every solver pass consumes what the previous one produced.
void barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
             VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess);
void computeBarrier(VkCommandBuffer cmd);
void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage,
                VkAccessFlags2 dstAccess, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT);

// SPIR-V compiled at build time and linked into the library: optimized, or word for word as in the source.
std::span<const uint32_t> embeddedShader(std::string_view name, bool literal);

}  // namespace theia::vk
