#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Swapchain;
}

namespace ZenithVK::Graphics {
    class Msaa {
    public:
        Msaa(Device* device, Swapchain* swapchain);
        ~Msaa();

        VkImageView GetColorImageViewMsaa() {
            return m_colorImageViewMsaa;
        }

        VkSampleCountFlagBits GetSamplesCount() {
            return m_maxSamples;
        }

    private:
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapChain;

        // max samples per pixel
        VkSampleCountFlagBits m_maxSamples;
        void createColorImageMsaa();

        VkImage m_colorImageMsaa;
        VkDeviceMemory m_colorImageMsaaMemory;
        VkImageView m_colorImageViewMsaa;

        // functions
        PFN_vkGetPhysicalDeviceProperties m_getPhysicalDeviceProperties = nullptr;
        PFN_vkCreateImageView m_createImageView = nullptr;
        PFN_vkDestroyImageView m_destroyImageView = nullptr;
        PFN_vkDestroyImage m_destroyImage = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
    };
}
