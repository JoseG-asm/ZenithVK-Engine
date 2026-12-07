#include "depthbuffer.h"

#include "graphics/antialiasing/msaa.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"

ZenithVK::Graphics::DepthBuffer::DepthBuffer(Device* device, Msaa* msaa, Swapchain* swapchain)
        : m_vulkanDevice(device), m_depthFormat(msaa->GetDepthFormat()) {
    m_destroyImageView = device->GetDeviceFunction<PFN_vkDestroyImageView>("vkDestroyImageView");
    m_destroyImage = device->GetDeviceFunction<PFN_vkDestroyImage>("vkDestroyImage");
    m_freeMemory = device->GetDeviceFunction<PFN_vkFreeMemory>("vkFreeMemory");
    m_depthImageView = swapchain->createAttachment(m_depthFormat, msaa->GetSamplesCount(),
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, m_depthImage, m_depthImageMemory);
}

ZenithVK::Graphics::DepthBuffer::~DepthBuffer() {
    m_destroyImageView(m_vulkanDevice->GetDevice(), m_depthImageView, nullptr);
    m_destroyImage(m_vulkanDevice->GetDevice(), m_depthImage, nullptr);
    m_freeMemory(m_vulkanDevice->GetDevice(), m_depthImageMemory, nullptr);
}
