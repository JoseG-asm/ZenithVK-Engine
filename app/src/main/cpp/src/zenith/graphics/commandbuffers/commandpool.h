#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
}

namespace ZenithVK::Graphics {
    class CommandPool {
    public:
        CommandPool(Device* device);
        ~CommandPool();

        VkCommandPool GetCommandPool() {
            return m_vulkanCommandPool;
        }

    private:
        void createCommandPool();

        VkCommandPool m_vulkanCommandPool;
        Device* m_vulkanDevice;

        // functions
        PFN_vkDestroyCommandPool m_destroyCommandPool = nullptr;
        PFN_vkCreateCommandPool m_createCommandPool = nullptr;

    };
}

