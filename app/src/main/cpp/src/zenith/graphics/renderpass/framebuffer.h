#pragma once

#include "core/engine.h"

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

        std::vector<VkFramebuffer>& GetFramebuffers() {
            return m_swapChainFramebuffers;
        }

        void createFramebuffers();

    private:

        Swapchain* m_vulkanSwapChain;
        Device* m_vulkanDevice;
        DepthBuffer* m_vulkanDepthBuffer;


        std::vector<VkFramebuffer> m_swapChainFramebuffers;
    };
}
