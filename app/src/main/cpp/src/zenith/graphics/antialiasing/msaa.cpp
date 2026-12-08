#include "msaa.h"

#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/util.h"

#include <array>
#include <bit>

ZenithVK::Graphics::Msaa::Msaa(Device* device, Swapchain* swapchain, const RendererConfig::Requested& requested)
        : m_vulkanDevice(device), m_vulkanSwapChain(swapchain), m_config(requested) {
    m_destroyImageView = device->GetDeviceFunction<PFN_vkDestroyImageView>("vkDestroyImageView");
    m_destroyImage = device->GetDeviceFunction<PFN_vkDestroyImage>("vkDestroyImage");
    m_freeMemory = device->GetDeviceFunction<PFN_vkFreeMemory>("vkFreeMemory");
    createColorImageMsaa();
}

ZenithVK::Graphics::Msaa::~Msaa() {
    m_destroyImageView(m_vulkanDevice->GetDevice(), m_colorImageViewMsaa, nullptr);
    m_destroyImage(m_vulkanDevice->GetDevice(), m_colorImageMsaa, nullptr);
    m_freeMemory(m_vulkanDevice->GetDevice(), m_colorImageMsaaMemory, nullptr);
}

void ZenithVK::Graphics::Msaa::createColorImageMsaa() {
    const auto& details = m_vulkanSwapChain->GetSwapchainDetails();
    const auto getProperties = Driver::GetDriver().GetInstanceFunction<PFN_vkGetPhysicalDeviceImageFormatProperties>(
            m_vulkanDevice->GetInstance(), "vkGetPhysicalDeviceImageFormatProperties");
    const auto supportedSamples = [&](VkFormat format, VkImageUsageFlags usage) -> VkSampleCountFlags {
        VkImageFormatProperties props{};
        const VkResult result = getProperties(m_vulkanDevice->GetPhysicalDevice(), format, VK_IMAGE_TYPE_2D,
                                              VK_IMAGE_TILING_OPTIMAL, usage, 0, &props);
        if (result == VK_ERROR_FORMAT_NOT_SUPPORTED) return 0;
        Util::CHECK_VK_RESULT(result, "vkGetPhysicalDeviceImageFormatProperties (attachment)");
        if (details.extent.width > props.maxExtent.width || details.extent.height > props.maxExtent.height) return 0;
        return props.sampleCounts;
    };
    const auto& limits = m_vulkanDevice->GetProperties().limits;
    constexpr VkImageUsageFlags COLOR_USAGE = VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    // At 1x color is the WSI image itself; no transient color image is needed.
    const auto colorCounts = supportedSamples(details.format.format, COLOR_USAGE) | VK_SAMPLE_COUNT_1_BIT;
    const auto allowed = limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts &
                         colorCounts & RendererConfig::sampleMask(m_config);
    constexpr std::array DEPTH_FORMATS{VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT,
                                      VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D16_UNORM};
    for (const VkFormat format : DEPTH_FORMATS) {
        const auto counts = allowed & supportedSamples(format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        const auto best = static_cast<VkSampleCountFlagBits>(std::bit_floor(counts));
        if (counts && (m_depthFormat == VK_FORMAT_UNDEFINED || best > m_maxSamples)) {
            m_maxSamples = best;
            m_depthFormat = format;
        }
    }
    if (m_depthFormat == VK_FORMAT_UNDEFINED) throw std::runtime_error("No compatible depth attachment for this extent");
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "MSAA requestedLimit=%u negotiatedSamples=%u depthFormat=%d",
                        m_config.maxSamples, static_cast<u32>(m_maxSamples), static_cast<int>(m_depthFormat));
    if (m_maxSamples == VK_SAMPLE_COUNT_1_BIT) return;
    m_colorImageViewMsaa = m_vulkanSwapChain->createAttachment(details.format.format, m_maxSamples, COLOR_USAGE,
            VK_IMAGE_ASPECT_COLOR_BIT, m_colorImageMsaa, m_colorImageMsaaMemory);
}
