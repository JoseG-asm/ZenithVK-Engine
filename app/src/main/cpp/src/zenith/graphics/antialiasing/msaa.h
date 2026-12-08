#pragma once

#include "core/engine.h"
#include "graphics/renderer_config.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Swapchain;
}

namespace ZenithVK::Graphics {
    class Msaa {
    public:
        Msaa(Device* device, Swapchain* swapchain, const RendererConfig::Requested& requested);
        ~Msaa();
        Msaa(const Msaa&) = delete;
        Msaa& operator=(const Msaa&) = delete;
        Msaa(Msaa&&) = delete;
        Msaa& operator=(Msaa&&) = delete;

        VkImageView GetColorImageViewMsaa() const {
            return m_colorImageViewMsaa;
        }

        VkSampleCountFlagBits GetSamplesCount() const {
            return m_maxSamples;
        }

        VkFormat GetDepthFormat() const { return m_depthFormat; }

    private:
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapChain;

        // requested renderer preferences for the coverage-sample negotiation
        RendererConfig::Requested m_config;

        // max samples per pixel
        VkSampleCountFlagBits m_maxSamples = VK_SAMPLE_COUNT_1_BIT;
        VkFormat m_depthFormat = VK_FORMAT_UNDEFINED;
        void createColorImageMsaa();

        VkImage m_colorImageMsaa = VK_NULL_HANDLE;
        VkDeviceMemory m_colorImageMsaaMemory = VK_NULL_HANDLE;
        VkImageView m_colorImageViewMsaa = VK_NULL_HANDLE;

        // functions
        PFN_vkDestroyImageView m_destroyImageView = nullptr;
        PFN_vkDestroyImage m_destroyImage = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
    };
}
