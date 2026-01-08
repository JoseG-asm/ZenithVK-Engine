#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Swapchain;
    class DepthBuffer;
}

namespace ZenithVK::Graphics {
    class Renderpass {
    public:
        Renderpass(Device* device, Swapchain* swapchain, DepthBuffer* depthBuffer);
        ~Renderpass();

        VkRenderPass GetRenderpass() {
            return m_vulkanRenderpass;
        }

    private:
        void createRenderPass();

        Device* m_vulkanDevice;
        Swapchain* m_targetSwapchain;
        DepthBuffer* m_vulkanDepthBuffer;

        VkRenderPass m_vulkanRenderpass;

        // functions
        PFN_vkCreateRenderPass m_createRenderPass = nullptr;
        PFN_vkDestroyRenderPass m_destroyRenderPass = nullptr;
    };
}

