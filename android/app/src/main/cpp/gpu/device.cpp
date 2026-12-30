#include "gpu/device.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "core/checksum.h"
#include "core/log.h"

namespace theia::vk {
namespace {

// Held while the driver translates programs or handles what it has kept of them. Qualcomm's compiler crashes when two
// threads are in it, and for a moment there can be two simulators: one that closes and one that opens.
std::mutex compiler;

// For what fails past initialization only when memory is exhausted, which is not recoverable here.
void check(VkResult r, const char* what) {
    if (r == VK_SUCCESS) return;
    THEIA_LOGE("%s failed: VkResult %d", what, int(r));
    std::abort();
}

bool hasLayer(const char* name) {
    uint32_t n = 0;
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> layers(n);
    vkEnumerateInstanceLayerProperties(&n, layers.data());
    return std::any_of(layers.begin(), layers.end(), [&](const auto& l) { return !std::strcmp(l.layerName, name); });
}

bool hasExtension(VkPhysicalDevice gpu, const char* name) {
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(gpu, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> all(n);
    vkEnumerateDeviceExtensionProperties(gpu, nullptr, &n, all.data());
    return std::any_of(all.begin(), all.end(), [&](const auto& e) { return !std::strcmp(e.extensionName, name); });
}

// The file with translated pipelines: this, then the driver's data.
struct PipelineFile {
    char magic[8];
    uint64_t bytes, checksum;
};
constexpr char kPipelineMagic[8] = {'T', 'H', 'E', 'I', 'A', 'P', 'I', 'P'};
constexpr uint64_t kMostPipelineBytes = uint64_t(64) << 20;

}  // namespace

VKAPI_ATTR VkBool32 VKAPI_CALL Device::onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                 VkDebugUtilsMessageTypeFlagsEXT,
                                                 const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        THEIA_LOGE("validation: %s", data->pMessage);
        if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++static_cast<Device*>(user)->validationErrors_;
    }
    return VK_FALSE;
}

bool Device::init(const std::vector<const char*>& instanceExtensions, bool presentable, bool validation,
                  const std::string& pipelineFile) {
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    vkEnumerateInstanceVersion(&loaderVersion);
    if (loaderVersion < VK_API_VERSION_1_3) {
        error_ = "This device's Vulkan loader is older than 1.3.";
        return false;
    }
    validation = validation && hasLayer("VK_LAYER_KHRONOS_validation");

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Theia";
    app.apiVersion = VK_API_VERSION_1_3;
    std::vector<const char*> extensions = instanceExtensions;
    const char* layer = "VK_LAYER_KHRONOS_validation";
    VkDebugUtilsMessengerCreateInfoEXT debug{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
    debug.pfnUserCallback = onMessage;
    debug.pUserData = this;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (validation) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        ici.enabledLayerCount = 1;
        ici.ppEnabledLayerNames = &layer;
        ici.pNext = &debug;
    }
    ici.enabledExtensionCount = uint32_t(extensions.size());
    ici.ppEnabledExtensionNames = extensions.data();
    if (vkCreateInstance(&ici, nullptr, &instance_) != VK_SUCCESS) {
        error_ = "Could not create a Vulkan 1.3 instance.";
        return false;
    }
    if (validation) {
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
        if (create) create(instance_, &debug, nullptr, &messenger_);
    }

    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    int bestScore = -1;
    for (VkPhysicalDevice d : devices) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(d, &p);
        if (p.apiVersion < VK_API_VERSION_1_3) continue;
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> families(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, families.data());
        for (uint32_t f = 0; f < qn; ++f) {
            const VkQueueFlags need = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
            if ((families[f].queueFlags & need) != need) continue;
            const int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
            if (score > bestScore) {
                bestScore = score;
                physical_ = d;
                family_ = f;
                timestampBits_ = families[f].timestampValidBits;
                props_ = p;
            }
            break;
        }
    }
    if (!physical_) {
        error_ = "No GPU with Vulkan 1.3 graphics and compute was found.";
        return false;
    }
    if (props_.limits.maxPerStageDescriptorStorageBuffers < kStageBuffers || props_.limits.maxComputeWorkGroupInvocations < 256) {
        error_ = "This GPU's compute limits are too small for the solver.";
        return false;
    }
    vkGetPhysicalDeviceMemoryProperties(physical_, &memProps_);

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = family_;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.synchronization2 = VK_TRUE;
    f13.dynamicRendering = VK_TRUE;
    VkPhysicalDeviceFeatures can{}, use{};
    vkGetPhysicalDeviceFeatures(physical_, &can);
    use.samplerAnisotropy = can.samplerAnisotropy;
    use.largePoints = can.largePoints;
    pointMost_ = can.largePoints ? props_.limits.pointSizeRange[1] : 1.0f;
    anisotropy_ = can.samplerAnisotropy ? props_.limits.maxSamplerAnisotropy : 1.0f;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &f13;
    dci.pEnabledFeatures = &use;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    // Whatever else draws goes first: another app while a run goes on behind it, and this app's own controls, which
    // Android draws apart from this device. Without it they wait until the physics on the GPU is through.
    VkDeviceQueueGlobalPriorityCreateInfoKHR last{VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO_KHR};
    last.globalPriority = VK_QUEUE_GLOBAL_PRIORITY_LOW_KHR;
    std::vector<const char*> wanted;
    if (presentable) wanted.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    timesPictures_ = presentable && hasExtension(physical_, VK_GOOGLE_DISPLAY_TIMING_EXTENSION_NAME);
    if (timesPictures_) wanted.push_back(VK_GOOGLE_DISPLAY_TIMING_EXTENSION_NAME);
    bool givesWay = false;
    for (const char* name : {VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME, VK_EXT_GLOBAL_PRIORITY_EXTENSION_NAME}) {
        if (givesWay || !hasExtension(physical_, name)) continue;
        wanted.push_back(name);
        givesWay = true;
    }
    auto open = [&] {
        qci.pNext = givesWay ? &last : nullptr;
        dci.enabledExtensionCount = uint32_t(wanted.size());
        dci.ppEnabledExtensionNames = wanted.data();
        return vkCreateDevice(physical_, &dci, nullptr, &device_) == VK_SUCCESS;
    };
    bool opened = open();
    if (!opened && givesWay) {
        givesWay = false;
        wanted.pop_back();
        opened = open();
    }
    if (!opened) {
        error_ = "Could not create the Vulkan device.";
        return false;
    }
    vkGetDeviceQueue(device_, family_, 0, &queue_);

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool.queueFamilyIndex = family_;
    check(vkCreateCommandPool(device_, &pool, nullptr, &immediatePool_), "vkCreateCommandPool");
    pipelineFile_ = pipelineFile;
    if (std::FILE* crashed = std::fopen((pipelineFile + ".crashed").c_str(), "r")) {
        for (char shader[64]; std::fscanf(crashed, "%63s", shader) == 1;) ++crashes_[shader];
        std::fclose(crashed);
    }
    const std::vector<char> stored = takePipelines();
    hadPipelines_ = !stored.empty();
    VkPipelineCacheCreateInfo cache{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    cache.initialDataSize = stored.size();
    cache.pInitialData = stored.data();
    {
        std::lock_guard one(compiler);
        vkCreatePipelineCache(device_, &cache, nullptr, &pipelineCache_);
    }
    THEIA_LOGI("GPU: %s, driver %s, Vulkan %u.%u.%u, %s, %zu bytes of pipelines from an earlier start",
               props_.deviceName, driverVersion().c_str(), VK_API_VERSION_MAJOR(props_.apiVersion),
               VK_API_VERSION_MINOR(props_.apiVersion), VK_API_VERSION_PATCH(props_.apiVersion),
               givesWay ? "gives way to others" : "same rank as others", stored.size());
    return true;
}

Device::~Device() {
    if (device_) {
        vkDeviceWaitIdle(device_);
        std::lock_guard one(compiler);
        vkDestroyPipelineCache(device_, pipelineCache_, nullptr);
        vkDestroyCommandPool(device_, immediatePool_, nullptr);
        vkDestroyDevice(device_, nullptr);
    }
    if (messenger_) {
        auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy) destroy(instance_, messenger_, nullptr);
    }
    if (instance_) vkDestroyInstance(instance_, nullptr);
}

// Drivers must cope with data of another GPU or driver, but not with damaged data. Neither gets that far.
std::vector<char> Device::takePipelines() const {
    std::FILE* file = pipelineFile_.empty() ? nullptr : std::fopen(pipelineFile_.c_str(), "rb");
    if (!file) return {};
    std::vector<char> data;
    PipelineFile head{};
    if (std::fread(&head, sizeof head, 1, file) == 1 && !std::memcmp(head.magic, kPipelineMagic, sizeof kPipelineMagic) &&
        head.bytes <= kMostPipelineBytes) {
        data.resize(size_t(head.bytes));
        data.resize(std::fread(data.data(), 1, data.size(), file));
    }
    std::fclose(file);
    std::remove(pipelineFile_.c_str());
    VkPipelineCacheHeaderVersionOne made{};
    if (data.size() < sizeof made || data.size() != head.bytes || checksum(data.data(), data.size()) != head.checksum) return {};
    std::memcpy(&made, data.data(), sizeof made);
    const bool ours = made.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE && made.vendorID == props_.vendorID &&
                      made.deviceID == props_.deviceID &&
                      !std::memcmp(made.pipelineCacheUUID, props_.pipelineCacheUUID, VK_UUID_SIZE);
    return ours ? data : std::vector<char>{};
}

bool Device::keepPipelines() {
    std::lock_guard one(compiler);
    size_t bytes = 0;
    if (pipelineFile_.empty() || vkGetPipelineCacheData(device_, pipelineCache_, &bytes, nullptr) != VK_SUCCESS ||
        bytes == pipelineBytes_ || bytes > kMostPipelineBytes)
        return false;
    std::vector<char> data(bytes);
    if (vkGetPipelineCacheData(device_, pipelineCache_, &bytes, data.data()) != VK_SUCCESS) return false;
    PipelineFile head{{}, bytes, checksum(data.data(), bytes)};
    std::memcpy(head.magic, kPipelineMagic, sizeof kPipelineMagic);
    // Under another name until it is whole: the app can end at any time.
    const std::string draft = pipelineFile_ + ".new";
    std::FILE* file = std::fopen(draft.c_str(), "wb");
    if (!file) return false;
    bool ok = std::fwrite(&head, sizeof head, 1, file) == 1 && std::fwrite(data.data(), 1, bytes, file) == bytes;
    ok &= std::fclose(file) == 0;
    ok = ok && std::rename(draft.c_str(), pipelineFile_.c_str()) == 0;
    if (ok) pipelineBytes_ = bytes;
    else std::remove(draft.c_str());
    return ok;
}

int Device::findMemory(uint32_t bits, VkMemoryPropertyFlags flags) const {
    for (uint32_t i = 0; i < memProps_.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (memProps_.memoryTypes[i].propertyFlags & flags) == flags) return int(i);
    return -1;
}

Buffer Device::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, Memory memory) {
    Buffer b;
    b.size = std::max<VkDeviceSize>((size + 15) & ~VkDeviceSize(15), 16);
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = b.size;
    bci.usage = usage;
    check(vkCreateBuffer(device_, &bci, nullptr, &b.handle), "vkCreateBuffer");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, b.handle, &req);

    constexpr VkMemoryPropertyFlags kVisible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    constexpr VkMemoryPropertyFlags kCoherent = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    constexpr VkMemoryPropertyFlags kCached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    constexpr VkMemoryPropertyFlags kLocal = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    std::vector<VkMemoryPropertyFlags> wish;
    if (memory == Memory::Device) wish = {kLocal, 0};
    if (memory == Memory::Upload) wish = {kVisible | kCoherent | kLocal, kVisible | kCoherent};
    if (memory == Memory::Readback) wish = {kVisible | kCached | kCoherent, kVisible | kCached, kVisible | kCoherent};
    int type = -1;
    for (VkMemoryPropertyFlags w : wish)
        if ((type = findMemory(req.memoryTypeBits, w)) >= 0) break;

    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = uint32_t(std::max(type, 0));
    check(vkAllocateMemory(device_, &mai, nullptr, &b.memory), "vkAllocateMemory");
    check(vkBindBufferMemory(device_, b.handle, b.memory, 0), "vkBindBufferMemory");
    if (memory != Memory::Device) {
        check(vkMapMemory(device_, b.memory, 0, VK_WHOLE_SIZE, 0, &b.map), "vkMapMemory");
        b.coherent = memProps_.memoryTypes[mai.memoryTypeIndex].propertyFlags & kCoherent;
        std::memset(b.map, 0, size_t(b.size));
    }
    return b;
}

void Device::destroy(Buffer& b) {
    if (b.handle) vkDestroyBuffer(device_, b.handle, nullptr);
    if (b.memory) vkFreeMemory(device_, b.memory, nullptr);
    b = {};
}

void Device::invalidate(const Buffer& b) const {
    if (b.coherent || !b.map) return;
    VkMappedMemoryRange r{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
    r.memory = b.memory;
    r.size = VK_WHOLE_SIZE;
    vkInvalidateMappedMemoryRanges(device_, 1, &r);
}

bool Device::supports(VkFormat format, VkFormatFeatureFlags features) const {
    VkFormatProperties p;
    vkGetPhysicalDeviceFormatProperties(physical_, format, &p);
    return (p.optimalTilingFeatures & features) == features;
}

void Device::allocate(Image& im, const VkImageCreateInfo& ici) {
    check(vkCreateImage(device_, &ici, nullptr, &im.handle), "vkCreateImage");
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device_, im.handle, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = uint32_t(std::max(findMemory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT), 0));
    check(vkAllocateMemory(device_, &mai, nullptr, &im.memory), "vkAllocateMemory(image)");
    check(vkBindImageMemory(device_, im.handle, im.memory, 0), "vkBindImageMemory");
}

VkImageView Device::viewOf(const Image& im, VkImageViewType type, const VkImageSubresourceRange& range) {
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = im.handle;
    vci.viewType = type;
    vci.format = im.format;
    vci.subresourceRange = range;
    VkImageView view;
    check(vkCreateImageView(device_, &vci, nullptr, &view), "vkCreateImageView");
    return view;
}

Image Device::createImage(uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage) {
    Image im;
    im.format = format;
    im.width = std::max(w, 1u);
    im.height = std::max(h, 1u);
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = format;
    ici.extent = {im.width, im.height, 1};
    ici.mipLevels = ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    allocate(im, ici);
    const bool depth = usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    im.view = viewOf(im, VK_IMAGE_VIEW_TYPE_2D, {VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1});
    return im;
}

Image Device::createBox(uint32_t size, VkFormat format) {
    Image im;
    im.format = format;
    im.width = im.height = size;
    im.levels = uint32_t(std::bit_width(size));
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = format;
    ici.extent = {size, size, 1};
    ici.mipLevels = im.levels;
    ici.arrayLayers = 6;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    allocate(im, ici);
    im.view = viewOf(im, VK_IMAGE_VIEW_TYPE_CUBE, {VK_IMAGE_ASPECT_COLOR_BIT, 0, im.levels, 0, 6});
    return im;
}

void Device::fillBox(VkCommandBuffer cmd, const Image& box, const Buffer& from, VkPipelineStageFlags2 readers) {
    std::vector<VkBufferImageCopy> parts;
    VkDeviceSize at = 0;
    for (uint32_t side = 0; side < 6; ++side)
        for (uint32_t k = 0; k < box.levels; ++k) {
            const uint32_t size = box.width >> k;
            VkBufferImageCopy& c = parts.emplace_back();
            c.bufferOffset = at;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, k, side, 1};
            c.imageExtent = {size, size, 1};
            at += VkDeviceSize(4) * size * size;
        }
    transition(cmd, box.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
               VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    vkCmdCopyBufferToImage(cmd, from.handle, box.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(parts.size()), parts.data());
    transition(cmd, box.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, readers, VK_ACCESS_2_SHADER_READ_BIT);
}

Image Device::createBlock(uint32_t w, uint32_t h, uint32_t d, VkFormat format, uint32_t levels) {
    Image im;
    im.format = format;
    im.width = w;
    im.height = h;
    im.depth = d;
    im.levels = levels;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_3D;
    ici.format = im.format;
    ici.extent = {w, h, d};
    ici.mipLevels = levels;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    allocate(im, ici);
    im.view = viewOf(im, VK_IMAGE_VIEW_TYPE_3D, {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1});
    return im;
}

void Device::fillBlock(VkCommandBuffer cmd, const Image& block, const Buffer& from, VkPipelineStageFlags2 readers) {
    std::vector<VkBufferImageCopy> parts(block.levels);
    VkDeviceSize at = 0;
    for (uint32_t k = 0; k < block.levels; ++k) {
        parts[k].bufferOffset = at;
        parts[k].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, k, 0, 1};
        parts[k].imageExtent = {block.width >> k, block.height >> k, block.depth >> k};
        at += VkDeviceSize(block.format == VK_FORMAT_R8G8B8A8_UNORM ? 4 : 8) * (block.width >> k) * (block.height >> k) * (block.depth >> k);
    }
    transition(cmd, block.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, readers, VK_ACCESS_2_SHADER_READ_BIT,
               VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    vkCmdCopyBufferToImage(cmd, from.handle, block.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(parts.size()), parts.data());
    transition(cmd, block.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, readers, VK_ACCESS_2_SHADER_READ_BIT);
}

void Device::destroy(Image& i) {
    if (i.view) vkDestroyImageView(device_, i.view, nullptr);
    if (i.handle) vkDestroyImage(device_, i.handle, nullptr);
    if (i.memory) vkFreeMemory(device_, i.memory, nullptr);
    i = {};
}

VkDescriptorSetLayout Device::createSetLayout(std::span<const VkDescriptorSetLayoutBinding> bindings) {
    VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    ci.bindingCount = uint32_t(bindings.size());
    ci.pBindings = bindings.data();
    VkDescriptorSetLayout l;
    check(vkCreateDescriptorSetLayout(device_, &ci, nullptr, &l), "vkCreateDescriptorSetLayout");
    images_[l] = uint32_t(std::count_if(bindings.begin(), bindings.end(), [](const VkDescriptorSetLayoutBinding& b) {
        return b.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }));
    return l;
}

VkDescriptorPool Device::createPool(uint32_t sets, uint32_t storage, uint32_t uniform, uint32_t sampled) {
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, std::max(storage, 1u)},
                                          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, std::max(uniform, 1u)},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, std::max(sampled, 1u)}};
    VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    ci.maxSets = sets;
    ci.poolSizeCount = uint32_t(std::size(sizes));
    ci.pPoolSizes = sizes;
    VkDescriptorPool p;
    check(vkCreateDescriptorPool(device_, &ci, nullptr, &p), "vkCreateDescriptorPool");
    return p;
}

VkDescriptorSet Device::allocateSet(VkDescriptorPool pool, VkDescriptorSetLayout layout) {
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &layout;
    VkDescriptorSet s;
    check(vkAllocateDescriptorSets(device_, &ai, &s), "vkAllocateDescriptorSets");
    return s;
}

void Device::write(VkDescriptorSet set, std::span<const Binding> bindings) {
    std::vector<VkWriteDescriptorSet> writes(bindings.size());
    std::vector<VkDescriptorBufferInfo> buffers(bindings.size());
    std::vector<VkDescriptorImageInfo> images(bindings.size());
    for (size_t i = 0; i < bindings.size(); ++i) {
        const Binding& b = bindings[i];
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[i].dstSet = set;
        writes[i].dstBinding = b.slot;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = b.type;
        if (b.buffer) {
            buffers[i] = {b.buffer->handle, b.offset, b.range};
            writes[i].pBufferInfo = &buffers[i];
        } else {
            images[i] = {b.sampler, b.image->view, b.layout};
            writes[i].pImageInfo = &images[i];
        }
    }
    vkUpdateDescriptorSets(device_, uint32_t(writes.size()), writes.data(), 0, nullptr);
}

VkPipelineLayout Device::createPipelineLayout(std::span<const VkDescriptorSetLayout> sets, uint32_t pushBytes,
                                              VkShaderStageFlags stages) {
    uint32_t images = 0;
    for (VkDescriptorSetLayout s : sets) images += images_[s];
    check(images <= kStageImages ? VK_SUCCESS : VK_ERROR_FEATURE_NOT_PRESENT, "Looking at so many pictures at once");
    VkPushConstantRange push{stages, 0, pushBytes};
    VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    ci.setLayoutCount = uint32_t(sets.size());
    ci.pSetLayouts = sets.data();
    ci.pushConstantRangeCount = pushBytes ? 1 : 0;
    ci.pPushConstantRanges = &push;
    VkPipelineLayout l;
    check(vkCreatePipelineLayout(device_, &ci, nullptr, &l), "vkCreatePipelineLayout");
    return l;
}

VkShaderModule Device::createModule(std::string_view name, bool literal) {
    const std::span<const uint32_t> code = embeddedShader(name, literal);
    if (code.empty()) {
        THEIA_LOGE("missing shader %.*s", int(name.size()), name.data());
        std::abort();
    }
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = code.size_bytes();
    ci.pCode = code.data();
    VkShaderModule m;
    check(vkCreateShaderModule(device_, &ci, nullptr, &m), "vkCreateShaderModule");
    return m;
}

// The way Qualcomm, ARM and Mesa pack it.
std::string Device::driverVersion() const {
    const uint32_t v = props_.driverVersion;
    return std::to_string(v >> 22) + "." + std::to_string(v >> 12 & 0x3FF) + "." + std::to_string(v & 0xFFF);
}

// A driver may refuse a program that is in order, or crash on it. Then the next way of asking is tried, after a crash at
// the next start: the program before optimization, and without the driver's own optimizer.
VkPipeline Device::translated(std::string_view shader, const Translate& translate) {
    constexpr int kWays = 3;
    const std::string name(shader), at = pipelineFile_ + ".at";
    const int crashes = crashes_[name];
    std::FILE* note = pipelineFile_.empty() ? nullptr : std::fopen(at.c_str(), "w");
    if (note) {
        std::fputs(name.c_str(), note);
        std::fclose(note);
    }
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = VK_ERROR_UNKNOWN;
    for (int way = crashes; way < kWays && !p; ++way) {
        if (way) THEIA_LOGE("The driver %s %s. Way %d of %d.", way == crashes ? "crashed on" : "refuses", name.c_str(), way + 1, kWays);
        r = translate(way > 0, way == kWays - 1 ? VK_PIPELINE_CREATE_DISABLE_OPTIMIZATION_BIT : 0, &p);
        if (r != VK_SUCCESS) p = VK_NULL_HANDLE;
    }
    if (note) std::remove(at.c_str());
    if (p) return p;
    error_ = std::string("The graphics driver ") + (crashes < kWays ? "refuses" : "crashes on") + " a part of the app: " + name +
             (crashes < kWays ? ", error " + std::to_string(int(r)) : std::string{}) + ", " + props_.deviceName + ", driver " +
             driverVersion() + ".";
    throw Refused{};
}

VkPipeline Device::createCompute(std::string_view shader, VkPipelineLayout layout) {
    std::lock_guard one(compiler);
    return translated(shader, [&](bool literal, VkPipelineCreateFlags flags, VkPipeline* out) {
        const VkShaderModule module = createModule(shader, literal);
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.flags = flags;
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = module;
        ci.stage.pName = "main";
        ci.layout = layout;
        const VkResult r = vkCreateComputePipelines(device_, pipelineCache_, 1, &ci, nullptr, out);
        vkDestroyShaderModule(device_, module, nullptr);
        return r;
    });
}

VkPipeline Device::createGraphics(const GraphicsDesc& d) {
    std::lock_guard one(compiler);
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[0].pName = stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = d.topology;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.cullMode = d.frontOnly ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    if (d.depthFormat != VK_FORMAT_UNDEFINED) {
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = d.depthWritten;
        ds.depthCompareOp = d.depthWritten ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_GREATER_OR_EQUAL;
    }
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = d.blend == GraphicsDesc::Blend::Nothing ? 0 : 0xF;
    if (d.blend != GraphicsDesc::Blend::None && d.blend != GraphicsDesc::Blend::Nothing) {
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = blend.srcAlphaBlendFactor =
            d.blend == GraphicsDesc::Blend::Behind ? VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA : VK_BLEND_FACTOR_ONE;
        blend.dstColorBlendFactor = blend.dstAlphaBlendFactor =
            d.blend == GraphicsDesc::Blend::Premultiplied ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
        if (d.blend == GraphicsDesc::Blend::Atop) {
            blend.srcColorBlendFactor = VK_BLEND_FACTOR_DST_ALPHA;
            blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        }
        blend.colorBlendOp = blend.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    // Every attachment of a multi-target pass uses the same blend state.
    std::vector<VkPipelineColorBlendAttachmentState> blends(d.colorFormats.size(), blend);
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = uint32_t(blends.size());
    cb.pAttachments = blends.data();
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds2{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds2.dynamicStateCount = 2;
    ds2.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = uint32_t(d.colorFormats.size());
    rendering.pColorAttachmentFormats = d.colorFormats.data();
    rendering.depthAttachmentFormat = d.depthFormat;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.pNext = &rendering;
    ci.stageCount = 2;
    ci.pStages = stages;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &ds2;
    ci.layout = d.layout;
    return translated(d.fragment, [&](bool literal, VkPipelineCreateFlags flags, VkPipeline* out) {
        ci.flags = flags;
        stages[0].module = createModule(d.vertex, literal);
        stages[1].module = createModule(d.fragment, literal);
        const VkResult r = vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &ci, nullptr, out);
        for (const VkPipelineShaderStageCreateInfo& s : stages) vkDestroyShaderModule(device_, s.module, nullptr);
        return r;
    });
}

VkCommandBuffer Device::beginImmediate() {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = immediatePool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd;
    check(vkAllocateCommandBuffers(device_, &ai, &cmd), "vkAllocateCommandBuffers");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(cmd, &bi), "vkBeginCommandBuffer");
    return cmd;
}

void Device::endImmediate(VkCommandBuffer cmd) {
    barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
            VK_ACCESS_2_HOST_READ_BIT);
    check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    if (done(vkQueueSubmit(queue_, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit")) done(vkQueueWaitIdle(queue_), "vkQueueWaitIdle");
    vkFreeCommandBuffers(device_, immediatePool_, 1, &cmd);
}

bool Device::done(VkResult result, const char* what) {
    if (result == VK_SUCCESS) return true;
    if (!lost_) THEIA_LOGE("%s failed: %d. The GPU has given up", what, int(result));
    lost_ = true;
    return false;
}

void barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
             VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = srcStage;
    mb.srcAccessMask = srcAccess;
    mb.dstStageMask = dstStage;
    mb.dstAccessMask = dstAccess;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cmd, &di);
}

void computeBarrier(VkCommandBuffer cmd) {
    barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
}

void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage,
                VkAccessFlags2 dstAccess, VkImageAspectFlags aspect) {
    VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    ib.srcStageMask = srcStage;
    ib.srcAccessMask = srcAccess;
    ib.dstStageMask = dstStage;
    ib.dstAccessMask = dstAccess;
    ib.oldLayout = from;
    ib.newLayout = to;
    ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    ib.image = image;
    ib.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = 1;
    di.pImageMemoryBarriers = &ib;
    vkCmdPipelineBarrier2(cmd, &di);
}

}  // namespace theia::vk
