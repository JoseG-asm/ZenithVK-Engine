#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Swapchain;
    class CommandBuffer;
    class Msaa;
}

namespace ZenithVK::Graphics {
    class DepthBuffer {
    public:
        DepthBuffer(Device* device, Msaa* aliasingAttachment, Swapchain* swapchain);
        ~DepthBuffer();
        DepthBuffer(const DepthBuffer&) = delete;
        DepthBuffer& operator=(const DepthBuffer&) = delete;
        DepthBuffer(DepthBuffer&&) = delete;
        DepthBuffer& operator=(DepthBuffer&&) = delete;

        VkFormat GetDepthBufferFormat() {
            return m_depthFormat;
        }

        VkImageView GetDepthBufferImageView() {
            return m_depthImageView;
        }

    private:
        Device* m_vulkanDevice;


        VkFormat m_depthFormat;
        VkImage m_depthImage = VK_NULL_HANDLE;
        VkDeviceMemory m_depthImageMemory = VK_NULL_HANDLE;
        VkImageView m_depthImageView = VK_NULL_HANDLE;

        // functions
        PFN_vkDestroyImageView m_destroyImageView = nullptr;
        PFN_vkDestroyImage m_destroyImage = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
    };
}
