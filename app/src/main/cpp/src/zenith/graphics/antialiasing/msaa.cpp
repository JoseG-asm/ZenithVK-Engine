#include "msaa.h"

#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Msaa::Msaa(Device *device, Swapchain* swapchain) : m_vulkanDevice(device), m_vulkanSwapChain(swapchain) {
    m_getPhysicalDeviceProperties = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties");
    m_createImageView = Driver::GetDriver().GetProcAddr<PFN_vkCreateImageView>("vkCreateImageView");
    m_destroyImageView = Driver::GetDriver().GetProcAddr<PFN_vkDestroyImageView>("vkDestroyImageView");
    m_destroyImage = Driver::GetDriver().GetProcAddr<PFN_vkDestroyImage>("vkDestroyImage");
    m_freeMemory = Driver::GetDriver().GetProcAddr<PFN_vkFreeMemory>("vkFreeMemory");

    createColorImageMsaa();
}

ZenithVK::Graphics::Msaa::~Msaa() {
    m_destroyImageView(m_vulkanDevice->GetDevice(), m_colorImageViewMsaa, nullptr);
    m_destroyImage(m_vulkanDevice->GetDevice(), m_colorImageMsaa, nullptr);
    m_freeMemory(m_vulkanDevice->GetDevice(), m_colorImageMsaaMemory, nullptr);
}

void ZenithVK::Graphics::Msaa::createColorImageMsaa() {
    // get max samples
    auto getMaxSamples = [this] (VkPhysicalDevice physicalDevice) {
        VkPhysicalDeviceProperties properties;
        m_getPhysicalDeviceProperties(physicalDevice, &properties);

        VkSampleCountFlags counts =
                properties.limits.framebufferColorSampleCounts &
                properties.limits.framebufferDepthSampleCounts;

        if (counts & VK_SAMPLE_COUNT_64_BIT) return VK_SAMPLE_COUNT_64_BIT;
        if (counts & VK_SAMPLE_COUNT_32_BIT) return VK_SAMPLE_COUNT_32_BIT;
        if (counts & VK_SAMPLE_COUNT_16_BIT) return VK_SAMPLE_COUNT_16_BIT;
        if (counts & VK_SAMPLE_COUNT_8_BIT) return VK_SAMPLE_COUNT_8_BIT;
        if (counts & VK_SAMPLE_COUNT_4_BIT) return VK_SAMPLE_COUNT_4_BIT;
        if (counts & VK_SAMPLE_COUNT_2_BIT) return VK_SAMPLE_COUNT_2_BIT;

        return VK_SAMPLE_COUNT_1_BIT;
    };

    m_maxSamples = getMaxSamples(m_vulkanDevice->GetPhysicalDevice());

    auto swapDetails = m_vulkanSwapChain->GetSwapchainDetails();
    auto swapChainExtent = swapDetails.extent;
    m_vulkanSwapChain->createImage(swapChainExtent.width, swapChainExtent.height, swapDetails.format.format, m_maxSamples, VK_IMAGE_TILING_OPTIMAL,  VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_colorImageMsaa, m_colorImageMsaaMemory);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = m_colorImageMsaa;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = m_vulkanSwapChain->GetSwapchainDetails().format.format;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;

    Util::CHECK_VK_RESULT(m_createImageView(m_vulkanDevice->GetDevice(), &viewInfo, nullptr, &m_colorImageViewMsaa), "color sampled image view", [] () {});

}
