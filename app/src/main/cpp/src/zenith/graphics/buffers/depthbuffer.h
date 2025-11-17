#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Swapchain;
    class CommandBuffer;
}

namespace ZenithVK::Graphics {
    class DepthBuffer {
    public:
        DepthBuffer(Device* device, Swapchain* swapchain);
        ~DepthBuffer();

        VkFormat GetDepthBufferFormat() {
            return m_depthFormat;
        }

        VkImageView GetDepthBufferImageView() {
            return m_depthImageView;
        }

    private:
        void createDepthResources();

        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapChain;


        VkFormat m_depthFormat;
        VkImage m_depthImage;
        VkDeviceMemory m_depthImageMemory;
        VkImageView m_depthImageView;

        // functions
        PFN_vkGetPhysicalDeviceFormatProperties m_getPhysicalDeviceFormatProperties = nullptr;
        PFN_vkCreateImageView m_createImageView = nullptr;
        PFN_vkDestroyImageView m_destroyImageView = nullptr;
        PFN_vkDestroyImage m_destroyImage = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
    };
}
