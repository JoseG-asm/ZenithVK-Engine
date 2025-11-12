#include "depthbuffer.h"

#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/util.h"
#include "graphics/driver.h"

PFN_vkGetPhysicalDeviceFormatProperties getPhysicalDeviceFormatProperties = nullptr;
PFN_vkCreateImageView createImageView = nullptr;
PFN_vkDestroyImageView g_destroyImageView = nullptr;
PFN_vkDestroyImage g_destroyImage = nullptr;
PFN_vkFreeMemory freeMemory = nullptr;

ZenithVK::Graphics::DepthBuffer::DepthBuffer(ZenithVK::Graphics::Device *device, Swapchain* swapchain)
        : m_vulkanDevice(device), m_vulkanSwapChain(swapchain)
{
    getPhysicalDeviceFormatProperties = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceFormatProperties>("vkGetPhysicalDeviceFormatProperties");
    createImageView = Driver::GetDriver().GetProcAddr<PFN_vkCreateImageView>("vkCreateImageView");

    g_destroyImageView = Driver::GetDriver().GetProcAddr<PFN_vkDestroyImageView>("vkDestroyImageView");
    g_destroyImage = Driver::GetDriver().GetProcAddr<PFN_vkDestroyImage>("vkDestroyImage");
    freeMemory = Driver::GetDriver().GetProcAddr<PFN_vkFreeMemory>("vkFreeMemory");

    createDepthResources();
}

ZenithVK::Graphics::DepthBuffer::~DepthBuffer() {
    g_destroyImageView(m_vulkanDevice->GetDevice(), m_depthImageView, nullptr);
    g_destroyImage(m_vulkanDevice->GetDevice(), m_depthImage, nullptr);
    freeMemory(m_vulkanDevice->GetDevice(), m_depthImageMemory, nullptr);
}


void ZenithVK::Graphics::DepthBuffer::createDepthResources() {
    // find z buffer format first
     auto findSupportedFormat = [&] (const std::vector<VkFormat>& candidates, VkImageTiling tiling, VkFormatFeatureFlags features) -> VkFormat {
        for (VkFormat format : candidates) {
            VkFormatProperties props;
            getPhysicalDeviceFormatProperties(m_vulkanDevice->GetPhysicalDevice(), format, &props);

            if (tiling == VK_IMAGE_TILING_LINEAR && (props.linearTilingFeatures & features) == features) {
                return format;
            } else if (tiling == VK_IMAGE_TILING_OPTIMAL && (props.optimalTilingFeatures & features) == features) {
                return format;
            }
        }

        throw std::runtime_error("failed to find supported format!");
    };

    auto hasStencilComponent = [] (VkFormat format) {
        return format == VK_FORMAT_D32_SFLOAT_S8_UINT || format == VK_FORMAT_D24_UNORM_S8_UINT;
    };

    m_depthFormat = findSupportedFormat(
            {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT},
            VK_IMAGE_TILING_OPTIMAL,
            VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT
    );

    auto swapDetails = m_vulkanSwapChain->GetSwapchainDetails();
    auto swapChainExtent = swapDetails.extent;
    m_vulkanSwapChain->createImage(swapChainExtent.width, swapChainExtent.height, m_depthFormat, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_depthImage, m_depthImageMemory);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = m_depthImage;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = m_depthFormat;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;

    Util::CHECK_VK_RESULT(createImageView(m_vulkanDevice->GetDevice(), &viewInfo, nullptr, &m_depthImageView), "depth image view", [] () {});

    m_vulkanSwapChain->transitionImageLayout(m_depthImage, m_depthFormat, VK_IMAGE_LAYOUT_UNDEFINED,
                          VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

}

