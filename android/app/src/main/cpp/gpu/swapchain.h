// Presentation to an Android window (or any other VkSurfaceKHR).
#pragma once
#include <optional>
#include <utility>
#include <vector>

#include "gpu/device.h"

namespace theia::vk {

constexpr VkFormat kWindowFormat = VK_FORMAT_R8G8B8A8_UNORM;  // preferred, and on offer for every Android window

class Swapchain {
public:
    // Takes ownership of the surface.
    Swapchain(Device& device, VkSurfaceKHR surface);
    ~Swapchain();

    // The surface's preferred 8-bit UNORM format; fixed for the lifetime of the surface.
    VkFormat format() const { return format_.format; }
    uint32_t width() const { return extent_.width; }
    uint32_t height() const { return extent_.height; }
    uint32_t images() const { return uint32_t(images_.size()); }

    // (Re)creates images. The device must be idle. False while the surface has no area.
    bool configure(uint32_t width, uint32_t height);
    bool ready() const { return swapchain_ != VK_NULL_HANDLE; }

    struct Frame {
        uint32_t index = 0;
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE, rendered = VK_NULL_HANDLE;
    };
    // Empty when the swapchain no longer matches the surface or when no image comes; configure() again then.
    std::optional<Frame> acquire(uint32_t slot);
    bool present(const Frame& frame, int64_t showAt);  // not before that time, in nanoseconds; 0 = any

    // Of the pictures with a time that Android has spoken of since the last call: how many came earlier or later after
    // that than the one before, which is what looks uneven.
    struct Beat {
        uint32_t pictures = 0, off = 0;
    };
    Beat takeBeat() { return std::exchange(beat_, {}); }
    double refreshHz() const;  // of the display at the moment; 0 = unknown

private:
    void release();
    void countBeat();

    Device& device_;
    VkSurfaceKHR surface_;
    VkSurfaceFormatKHR format_{};
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkExtent2D extent_{};
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    std::vector<VkSemaphore> rendered_;   // one per image: the presentation engine holds it until re-acquire
    VkSemaphore acquired_[2]{};           // one per frame slot
    PFN_vkGetPastPresentationTimingGOOGLE pastTimes_ = nullptr;
    PFN_vkGetRefreshCycleDurationGOOGLE refreshTime_ = nullptr;
    Beat beat_;
    int64_t delay_ = 0;  // of the latest picture, in nanoseconds
};

}  // namespace theia::vk
