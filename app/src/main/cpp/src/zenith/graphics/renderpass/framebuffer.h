#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Swapchain;
    class Renderpass;
    class Device;
    class DepthBuffer;
}

namespace ZenithVK::Graphics {
    class Framebuffer {
    public:
        Framebuffer(Swapchain* chain, Device* device, DepthBuffer* depthBuffer);
        ~Framebuffer();
        Framebuffer(const Framebuffer&) = delete;
        Framebuffer& operator=(const Framebuffer&) = delete;
        Framebuffer(Framebuffer&&) = delete;
        Framebuffer& operator=(Framebuffer&&) = delete;

        const std::vector<VkFramebuffer>& GetFramebuffers() const {
            return m_swapChainFramebuffers;
        }

    private:
        void createFramebuffers();
        void destroyFramebuffers() noexcept;
        Swapchain* m_vulkanSwapChain;
        Device* m_vulkanDevice;
        DepthBuffer* m_vulkanDepthBuffer;

        std::vector<VkFramebuffer> m_swapChainFramebuffers;

        // functions
        PFN_vkCreateFramebuffer m_createFramebuffer = nullptr;
        PFN_vkDestroyFramebuffer m_destroyFramebuffer = nullptr;
    };
}
