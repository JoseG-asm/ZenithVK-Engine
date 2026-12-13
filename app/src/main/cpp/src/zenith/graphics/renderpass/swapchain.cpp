#include "swapchain.h"

#include "android/surface_android.h"
#include "graphics/antialiasing/msaa.h"
#include "graphics/buffers/depthbuffer.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/renderpass/framebuffer.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/uploads/uploader.h"
#include "graphics/util.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <utility>

namespace {
    void configureOrientation(ZenithVK::Graphics::SwapchainDetails& details,
                              const VkSurfaceCapabilitiesKHR& caps, VkExtent2D windowExtent) {
        auto transform = caps.currentTransform;
        if (!(caps.supportedTransforms & transform)) {
            if (!caps.supportedTransforms) throw std::runtime_error("Surface has no supported transform");
            transform = static_cast<VkSurfaceTransformFlagBitsKHR>(1u << std::countr_zero(caps.supportedTransforms));
        }
        details.preTransform = transform;
        details.displayExtent = caps.currentExtent.width == std::numeric_limits<u32>::max()
                                ? windowExtent : caps.currentExtent;
        if (!details.displayExtent.width || !details.displayExtent.height ||
            !caps.maxImageExtent.width || !caps.maxImageExtent.height) {
            throw std::runtime_error("Surface has no drawable extent");
        }

        int degrees = 0;
        switch (transform) {
            case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR:
            case VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_90_BIT_KHR: degrees = 90; break;
            case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR:
            case VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_180_BIT_KHR: degrees = 180; break;
            case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR:
            case VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_270_BIT_KHR: degrees = 270; break;
            default: break; // Identity, horizontal mirror, or native inheritance.
        }
        details.extent = details.displayExtent;
        if (degrees == 90 || degrees == 270) std::swap(details.extent.width, details.extent.height);
        details.extent.width = std::clamp(details.extent.width, caps.minImageExtent.width, caps.maxImageExtent.width);
        details.extent.height = std::clamp(details.extent.height, caps.minImageExtent.height, caps.maxImageExtent.height);
        details.clipTransform = glm::rotate(glm::mat4(1.0f), glm::radians(static_cast<float>(degrees)),
                                            glm::vec3(0.0f, 0.0f, 1.0f));
        constexpr VkSurfaceTransformFlagsKHR MIRRORED = VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_BIT_KHR |
                VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_90_BIT_KHR |
                VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_180_BIT_KHR |
                VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_270_BIT_KHR;
        if (transform & MIRRORED) details.clipTransform[0] *= -1.0f;
    }
}

ZenithVK::Graphics::Swapchain::Swapchain(VkExtent2D windowExtent, Device* device, Android::Surface* surface,
                                         CommandBuffer* buffer, const RendererConfig& config,
                                         VkSwapchainKHR oldSwapchain)
        : m_vulkanDevice(device), m_vulkanAndroidSurface(surface), m_config(config),
          m_vulkanCommandBuffers(buffer) {
    m_queuePresentKHR = device->GetDeviceFunction<PFN_vkQueuePresentKHR>("vkQueuePresentKHR");
    m_acquireNextImageKHR = device->GetDeviceFunction<PFN_vkAcquireNextImageKHR>("vkAcquireNextImageKHR");
    m_createSwapchainKHR = device->GetDeviceFunction<PFN_vkCreateSwapchainKHR>("vkCreateSwapchainKHR");
    m_destroySwapchainKHR = device->GetDeviceFunction<PFN_vkDestroySwapchainKHR>("vkDestroySwapchainKHR");
    m_getSwapchainImagesKHR = device->GetDeviceFunction<PFN_vkGetSwapchainImagesKHR>("vkGetSwapchainImagesKHR");
    m_allocateMemory = device->GetDeviceFunction<PFN_vkAllocateMemory>("vkAllocateMemory");
    m_freeMemory = device->GetDeviceFunction<PFN_vkFreeMemory>("vkFreeMemory");
    m_createImage = device->GetDeviceFunction<PFN_vkCreateImage>("vkCreateImage");
    m_destroyImage = device->GetDeviceFunction<PFN_vkDestroyImage>("vkDestroyImage");
    m_getImageMemoryRequirements = device->GetDeviceFunction<PFN_vkGetImageMemoryRequirements>("vkGetImageMemoryRequirements");
    m_bindImageMemory = device->GetDeviceFunction<PFN_vkBindImageMemory>("vkBindImageMemory");
    m_createImageView = device->GetDeviceFunction<PFN_vkCreateImageView>("vkCreateImageView");
    m_destroyImageView = device->GetDeviceFunction<PFN_vkDestroyImageView>("vkDestroyImageView");
    const auto& driver = Driver::GetDriver();
    const VkInstance instance = device->GetInstance();
    m_getPhysicalDeviceMemoryProperties = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceMemoryProperties>(instance, "vkGetPhysicalDeviceMemoryProperties");
    m_getPhysicalDeviceSurfaceCapabilitiesKHR = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(instance, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    m_getPhysicalDeviceSurfaceFormatsKHR = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(instance, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    m_getPhysicalDeviceSurfacePresentModesKHR = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(instance, "vkGetPhysicalDeviceSurfacePresentModesKHR");
    if (device->HasPresentWait()) {
        // A missing entry point must degrade to "no pacing" instead of failing swapchain creation.
        try {
            m_waitForPresentKHR = device->GetDeviceFunction<PFN_vkWaitForPresentKHR>("vkWaitForPresentKHR");
        } catch (...) {
            m_waitForPresentKHR = nullptr;
        }
    }
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Present wait: %s",
                        m_waitForPresentKHR ? "enabled" : "disabled");

    try {
        m_uploader = std::make_unique<Uploader>(device, buffer);
        createSwapchain(windowExtent, oldSwapchain);
        m_swapChainImageViews.reserve(m_swapChainImages.size());
        for (VkImage image : m_swapChainImages) {
            m_swapChainImageViews.push_back(createImageView(image, m_swapchain_details.format.format, VK_IMAGE_ASPECT_COLOR_BIT));
        }
        m_msaaAttachment = std::make_unique<Msaa>(device, this, m_config.requested);
        m_depthBuffer = std::make_unique<DepthBuffer>(device, m_msaaAttachment.get(), this);
        m_targetRenderpassFactory = std::make_unique<Renderpass>(device, this, m_depthBuffer.get());
        m_vulkanRenderPass = m_targetRenderpassFactory->GetRenderpass();
        m_frameBufferFactory = std::make_unique<Framebuffer>(this, device, m_depthBuffer.get());
    } catch (...) {
        releaseResources();
        throw;
    }
}

ZenithVK::Graphics::Swapchain::~Swapchain() {
    releaseResources();
}

void ZenithVK::Graphics::Swapchain::releaseResources() noexcept {
    m_frameBufferFactory.reset();
    m_targetRenderpassFactory.reset();
    m_depthBuffer.reset();
    m_msaaAttachment.reset();
    const VkDevice device = m_vulkanDevice->GetDevice();
    for (VkImageView view : m_swapChainImageViews) m_destroyImageView(device, view, nullptr);
    m_swapChainImageViews.clear();
    m_destroySwapchainKHR(device, std::exchange(m_vulkanSwapChain, VK_NULL_HANDLE), nullptr);
}

VkFramebuffer ZenithVK::Graphics::Swapchain::GetFrameBuffer(u32 imageIndex) const {
    return m_frameBufferFactory->GetFramebuffers()[imageIndex];
}

ZenithVK::Graphics::SwapchainDetails ZenithVK::Graphics::Swapchain::selectDetails(VkExtent2D windowExtent) const {
    const VkPhysicalDevice gpu = m_vulkanDevice->GetPhysicalDevice();
    const VkSurfaceKHR surface = m_vulkanAndroidSurface->GetSurface();
    VkSurfaceCapabilitiesKHR caps{};
    Util::CHECK_VK_RESULT(m_getPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    std::vector<VkSurfaceFormatKHR> formats;
    std::vector<VkPresentModeKHR> modes;
    Util::CHECK_VK_RESULT(Util::enumerate(formats, [&](u32* count, VkSurfaceFormatKHR* data) {
        return m_getPhysicalDeviceSurfaceFormatsKHR(gpu, surface, count, data);
    }), "vkGetPhysicalDeviceSurfaceFormatsKHR");
    Util::CHECK_VK_RESULT(Util::enumerate(modes, [&](u32* count, VkPresentModeKHR* data) {
        return m_getPhysicalDeviceSurfacePresentModesKHR(gpu, surface, count, data);
    }), "vkGetPhysicalDeviceSurfacePresentModesKHR");
    if (formats.empty() || modes.empty() || !(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
        throw std::runtime_error("Surface does not support a presentable color attachment");
    }

    SwapchainDetails details{};
    details.windowExtent = windowExtent;
    configureOrientation(details, caps, windowExtent);
    const auto preferred = std::ranges::find_if(formats, [](const VkSurfaceFormatKHR& format) {
        return format.format == VK_FORMAT_B8G8R8A8_SRGB && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    });
    details.format = preferred != formats.end() ? *preferred : formats.front();
    if (details.format.format == VK_FORMAT_UNDEFINED) details.format.format = VK_FORMAT_B8G8R8A8_SRGB;
    // The requested present mode is a preference. FIFO is required by the specification, so it is the safe
    // fallback when the surface lacks MAILBOX, IMMEDIATE or FIFO_RELAXED.
    const VkPresentModeKHR requestedMode = RendererConfig::toVulkan(m_config.requested.presentMode);
    details.present_mode = std::ranges::contains(modes, requestedMode) ? requestedMode : VK_PRESENT_MODE_FIFO_KHR;
    if (!std::ranges::contains(modes, details.present_mode)) throw std::runtime_error("Surface does not support FIFO");
    // The derived request keeps the swapchain inside the surface's own limits. MAILBOX can replace
    // a queued presentation, so the requested depth is the lever that keeps the render loop from
    // stalling on the presentation engine; the other modes keep the previous minimum-plus-one strategy. A
    // device that reports a different range simply receives a different, legal count.
    const u32 maxImageCount = caps.maxImageCount ? caps.maxImageCount : std::numeric_limits<u32>::max();
    details.requestedImageCount = caps.minImageCount;
    if (details.present_mode == VK_PRESENT_MODE_MAILBOX_KHR) {
        details.requestedImageCount = std::max(details.requestedImageCount, 6u);
    } else if (caps.minImageCount < maxImageCount) {
        ++details.requestedImageCount;
    }
    details.requestedImageCount = std::min(details.requestedImageCount, maxImageCount);
    // A positive request overrides the derived policy; the surface limits still win.
    if (m_config.requested.swapchainImages > 0) {
        details.requestedImageCount = std::clamp(m_config.requested.swapchainImages, caps.minImageCount, maxImageCount);
    }
    if (!caps.supportedCompositeAlpha) throw std::runtime_error("Surface has no composite alpha mode");
    details.compositeAlpha = static_cast<VkCompositeAlphaFlagBitsKHR>(1u << std::countr_zero(caps.supportedCompositeAlpha));
    return details;
}

bool ZenithVK::Graphics::Swapchain::needsRecreation(VkExtent2D windowExtent) const {
    const auto next = selectDetails(windowExtent);
    const auto& old = m_swapchain_details;
    return next.format.format != old.format.format || next.format.colorSpace != old.format.colorSpace ||
           next.present_mode != old.present_mode || next.preTransform != old.preTransform ||
           next.extent.width != old.extent.width || next.extent.height != old.extent.height ||
           next.displayExtent.width != old.displayExtent.width || next.displayExtent.height != old.displayExtent.height ||
           next.requestedImageCount != old.requestedImageCount || next.compositeAlpha != old.compositeAlpha;
}

void ZenithVK::Graphics::Swapchain::createSwapchain(VkExtent2D windowExtent, VkSwapchainKHR oldSwapchain) {
    m_swapchain_details = selectDetails(windowExtent);
    auto& details = m_swapchain_details;
    const auto [graphics, present] = m_vulkanDevice->GetQueueIndex();
    const std::array families{graphics, present};
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = m_vulkanAndroidSurface->GetSurface();
    info.oldSwapchain = oldSwapchain;
    info.minImageCount = details.requestedImageCount;
    info.imageFormat = details.format.format;
    info.imageColorSpace = details.format.colorSpace;
    info.imageExtent = details.extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (graphics != present) {
        info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        info.queueFamilyIndexCount = families.size();
        info.pQueueFamilyIndices = families.data();
    }
    info.preTransform = details.preTransform;
    info.compositeAlpha = details.compositeAlpha;
    info.presentMode = details.present_mode;
    info.clipped = VK_TRUE;

    VkSwapchainKHR chain = VK_NULL_HANDLE;
    const VkDevice device = m_vulkanDevice->GetDevice();
    Util::CHECK_VK_RESULT(m_createSwapchainKHR(device, &info, nullptr, &chain), "vkCreateSwapchainKHR");
    m_vulkanSwapChain = chain;
    Util::CHECK_VK_RESULT(Util::enumerate(m_swapChainImages, [&](u32* count, VkImage* data) {
        return m_getSwapchainImagesKHR(device, chain, count, data);
    }), "vkGetSwapchainImagesKHR");
    if (m_swapChainImages.empty()) throw std::runtime_error("Swapchain returned no images");
    details.imageCount = static_cast<u32>(m_swapChainImages.size());
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "WSI window=%ux%u display=%ux%u image=%ux%u preTransform=%#x images=%u requested=%u "
                        "format=%d presentMode=%d requestedPresent=%d",
                        windowExtent.width, windowExtent.height, details.displayExtent.width, details.displayExtent.height,
                        details.extent.width, details.extent.height, details.preTransform, details.imageCount,
                        details.requestedImageCount, details.format.format, details.present_mode,
                        static_cast<int>(m_config.requested.presentMode));
}

VkImageView ZenithVK::Graphics::Swapchain::createImageView(VkImage image, VkFormat format, VkImageAspectFlags aspect) {
    VkImageViewCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.image = image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = format;
    info.subresourceRange = {aspect, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    Util::CHECK_VK_RESULT(m_createImageView(m_vulkanDevice->GetDevice(), &info, nullptr, &view), "vkCreateImageView");
    return view;
}

void ZenithVK::Graphics::Swapchain::createImage(u32 width, u32 height, VkFormat format, VkSampleCountFlagBits samples,
        VkImageTiling tiling, VkImageUsageFlags usage, VkMemoryPropertyFlags properties,
        VkImage& image, VkDeviceMemory& imageMemory) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.extent = {width, height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.format = format;
    info.tiling = tiling;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    info.usage = usage;
    info.samples = samples;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    const VkDevice device = m_vulkanDevice->GetDevice();
    VkImage created = VK_NULL_HANDLE;
    Util::CHECK_VK_RESULT(m_createImage(device, &info, nullptr, &created), "vkCreateImage");
    VkDeviceMemory memory = VK_NULL_HANDLE;
    try {
        VkMemoryRequirements requirements{};
        m_getImageMemoryRequirements(device, created, &requirements);
        VkPhysicalDeviceMemoryProperties types{};
        m_getPhysicalDeviceMemoryProperties(m_vulkanDevice->GetPhysicalDevice(), &types);
        const auto findType = [&](VkMemoryPropertyFlags required) -> u32 {
            for (u32 i = 0; i < types.memoryTypeCount; ++i) {
                if ((requirements.memoryTypeBits & (1u << i)) &&
                    (types.memoryTypes[i].propertyFlags & required) == required) {
                    return i;
                }
            }
            return types.memoryTypeCount;
        };
        u32 type = findType(properties);
        if (type == types.memoryTypeCount && (properties & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT)) {
            // Not every driver exposes lazily allocated memory. Falling back to the regular device
            // local type keeps the image usable; only the tile-memory optimization is lost.
            type = findType(properties & ~VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT);
        }
        if (type == types.memoryTypeCount) throw std::runtime_error("No compatible image memory type");
        VkMemoryAllocateInfo alloc{};
        alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        alloc.allocationSize = requirements.size;
        alloc.memoryTypeIndex = type;
        VkDeviceMemory allocated = VK_NULL_HANDLE;
        Util::CHECK_VK_RESULT(m_allocateMemory(device, &alloc, nullptr, &allocated), "vkAllocateMemory (image)");
        memory = allocated;
        Util::CHECK_VK_RESULT(m_bindImageMemory(device, created, memory, 0), "vkBindImageMemory");
    } catch (...) {
        m_destroyImage(device, created, nullptr);
        m_freeMemory(device, memory, nullptr);
        throw;
    }
    image = created;
    imageMemory = memory;
}

VkImageView ZenithVK::Graphics::Swapchain::createAttachment(VkFormat format, VkSampleCountFlagBits samples,
        VkImageUsageFlags usage, VkImageAspectFlags aspect, VkImage& image, VkDeviceMemory& memory) {
    const auto extent = m_swapchain_details.extent;
    VkImage created = VK_NULL_HANDLE;
    VkDeviceMemory allocated = VK_NULL_HANDLE;
    // A transient attachment is only accessed as a framebuffer attachment inside the render pass, so
    // a lazily allocated memory type lets the driver keep it in tile memory instead of backing it in
    // system memory. createImage falls back to the device-local type when the driver exposes none.
    VkMemoryPropertyFlags properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    if (usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) {
        properties |= VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT;
    }
    createImage(extent.width, extent.height, format, samples, VK_IMAGE_TILING_OPTIMAL, usage,
                properties, created, allocated);
    try {
        const auto view = createImageView(created, format, aspect);
        image = created;
        memory = allocated;
        return view;
    } catch (...) {
        m_destroyImage(m_vulkanDevice->GetDevice(), created, nullptr);
        m_freeMemory(m_vulkanDevice->GetDevice(), allocated, nullptr);
        throw;
    }
}

VkResult ZenithVK::Graphics::Swapchain::acquireNextImage(VkSemaphore imageAvailable, u64 timeoutNs, u32& imageIndex) {
    return m_acquireNextImageKHR(m_vulkanDevice->GetDevice(), m_vulkanSwapChain, timeoutNs, imageAvailable,
                                 VK_NULL_HANDLE, &imageIndex);
}

VkResult ZenithVK::Graphics::Swapchain::queuePresent(VkSemaphore renderFinished, u32 imageIndex, VkFence retirementFence,
                                                     u64* presentId) {
    VkSwapchainPresentFenceInfoKHR fences{};
    fences.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR;
    fences.swapchainCount = 1;
    fences.pFences = &retirementFence;
    // Present ids are chained only when present wait was negotiated. They feed optional pacing and
    // presentation measurements; the WSI binary semaphores remain the only ordering mechanism.
    VkPresentIdKHR ids{};
    const u64 id = (m_waitForPresentKHR != nullptr && presentId != nullptr) ? ++m_presentId : 0;
    ids.sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR;
    ids.swapchainCount = 1;
    ids.pPresentIds = &id;
    VkPresentInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    if (id != 0) {
        ids.pNext = retirementFence != VK_NULL_HANDLE ? &fences : nullptr;
        info.pNext = &ids;
    } else if (retirementFence != VK_NULL_HANDLE) {
        info.pNext = &fences;
    }
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &renderFinished;
    info.swapchainCount = 1;
    info.pSwapchains = &m_vulkanSwapChain;
    info.pImageIndices = &imageIndex;
    const VkResult result = m_queuePresentKHR(std::get<1>(m_vulkanDevice->GetQueues()), &info);
    if (id != 0) *presentId = id;
    return result;
}

VkResult ZenithVK::Graphics::Swapchain::waitForPresent(u64 presentId, u64 timeoutNs) const {
    if (m_waitForPresentKHR == nullptr) return VK_ERROR_EXTENSION_NOT_PRESENT;
    return m_waitForPresentKHR(m_vulkanDevice->GetDevice(), m_vulkanSwapChain, presentId, timeoutNs);
}
