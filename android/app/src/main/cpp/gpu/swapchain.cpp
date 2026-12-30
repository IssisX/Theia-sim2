#include "gpu/swapchain.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "core/log.h"

namespace theia::vk {

Swapchain::Swapchain(Device& device, VkSurfaceKHR surface) : device_(device), surface_(surface) {
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(device.physical(), surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(device.physical(), surface, &n, formats.data());
    if (n) format_ = formats[0];
    for (VkFormat wish : {VK_FORMAT_B8G8R8A8_UNORM, kWindowFormat})  // the last match wins
        for (const VkSurfaceFormatKHR& f : formats)
            if (f.format == wish && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) format_ = f;
    const VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (VkSemaphore& s : acquired_) vkCreateSemaphore(device.handle(), &si, nullptr, &s);
    if (!device.canTimePictures()) return;
    pastTimes_ = reinterpret_cast<PFN_vkGetPastPresentationTimingGOOGLE>(
        vkGetDeviceProcAddr(device.handle(), "vkGetPastPresentationTimingGOOGLE"));
    refreshTime_ = reinterpret_cast<PFN_vkGetRefreshCycleDurationGOOGLE>(
        vkGetDeviceProcAddr(device.handle(), "vkGetRefreshCycleDurationGOOGLE"));
}

Swapchain::~Swapchain() {
    release();
    if (swapchain_) vkDestroySwapchainKHR(device_.handle(), swapchain_, nullptr);
    for (VkSemaphore s : acquired_) vkDestroySemaphore(device_.handle(), s, nullptr);
    vkDestroySurfaceKHR(device_.instance(), surface_, nullptr);
}

void Swapchain::release() {
    for (VkImageView v : views_) vkDestroyImageView(device_.handle(), v, nullptr);
    for (VkSemaphore s : rendered_) vkDestroySemaphore(device_.handle(), s, nullptr);
    views_.clear();
    rendered_.clear();
    images_.clear();
}

bool Swapchain::configure(uint32_t width, uint32_t height) {
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device_.physical(), surface_, &caps) != VK_SUCCESS) return false;
    if (!width || !height) return false;
    // Not caps.currentExtent: on Android that is the size before the last rotation or fold until a
    // frame of the new size has been queued, and the picture would stay stretched.
    const VkExtent2D e{std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width),
                       std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height)};

    release();
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = surface_;
    // One on display, one in the making, and three that wait: pictures take their time until the display shows them, and the
    // GPU would stand still if there was no image left for the next one.
    ci.minImageCount = std::max(caps.minImageCount, 5u);
    if (caps.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
    ci.imageFormat = format_.format;
    ci.imageColorSpace = format_.colorSpace;
    ci.imageExtent = e;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    // Upright rendering; the display controller applies any panel rotation.
    ci.preTransform = caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                          ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    ci.compositeAlpha = caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = swapchain_;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    const VkResult r = vkCreateSwapchainKHR(device_.handle(), &ci, nullptr, &created);
    if (swapchain_) vkDestroySwapchainKHR(device_.handle(), swapchain_, nullptr);
    swapchain_ = created;
    if (r != VK_SUCCESS) {
        THEIA_LOGE("vkCreateSwapchainKHR failed: %d", int(r));
        swapchain_ = VK_NULL_HANDLE;
        return false;
    }
    extent_ = e;

    uint32_t n = 0;
    vkGetSwapchainImagesKHR(device_.handle(), swapchain_, &n, nullptr);
    images_.resize(n);
    vkGetSwapchainImagesKHR(device_.handle(), swapchain_, &n, images_.data());
    views_.resize(n);
    rendered_.resize(n);
    for (uint32_t i = 0; i < n; ++i) {
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = images_[i];
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = format_.format;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCreateImageView(device_.handle(), &vi, nullptr, &views_[i]);
        const VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCreateSemaphore(device_.handle(), &si, nullptr, &rendered_[i]);
    }
    return true;
}

std::optional<Swapchain::Frame> Swapchain::acquire(uint32_t slot) {
    if (!swapchain_) return std::nullopt;
    Frame f;
    f.acquired = acquired_[slot];
    // Not for ever: should Android hold on to all images of a window that is out of sight, the app's main thread would
    // hang as well, because it waits for this one when the window goes.
    const uint64_t longest = 1'000'000'000;  // ns
    const VkResult r = vkAcquireNextImageKHR(device_.handle(), swapchain_, longest, f.acquired, VK_NULL_HANDLE, &f.index);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return std::nullopt;
    f.image = images_[f.index];
    f.view = views_[f.index];
    f.rendered = rendered_[f.index];
    return f;
}

bool Swapchain::present(const Frame& f, int64_t showAt) {
    const VkPresentTimeGOOGLE time{0, uint64_t(showAt)};
    const VkPresentTimesInfoGOOGLE times{VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE, nullptr, 1, &time};
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    if (showAt > 0 && device_.canTimePictures()) pi.pNext = &times;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &f.rendered;
    pi.swapchainCount = 1;
    pi.pSwapchains = &swapchain_;
    pi.pImageIndices = &f.index;
    // SUBOPTIMAL only reports the panel rotation that the display controller is handling.
    const VkResult r = vkQueuePresentKHR(device_.queue(), &pi);
    if (pi.pNext && pastTimes_) countBeat();
    return r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
}

// Android learns when a picture was really shown a few pictures later, and remembers it for the latest ten.
void Swapchain::countBeat() {
    std::array<VkPastPresentationTimingGOOGLE, 16> past;
    uint32_t n = 0;
    if (pastTimes_(device_.handle(), swapchain_, &n, nullptr) != VK_SUCCESS || !n) return;
    n = std::min(n, uint32_t(past.size()));
    if (pastTimes_(device_.handle(), swapchain_, &n, past.data()) < 0) return;
    for (uint32_t i = 0; i < n; ++i) {
        const int64_t delay = int64_t(past[i].actualPresentTime - past[i].desiredPresentTime);
        ++beat_.pictures;
        beat_.off += std::abs(delay - delay_) > 4'000'000;  // half a refresh of the fastest panel
        delay_ = delay;
    }
}

double Swapchain::refreshHz() const {
    VkRefreshCycleDurationGOOGLE cycle{};
    if (!refreshTime_ || refreshTime_(device_.handle(), swapchain_, &cycle) != VK_SUCCESS || !cycle.refreshDuration) return 0;
    return 1e9 / double(cycle.refreshDuration);
}

}  // namespace theia::vk
