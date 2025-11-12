#pragma once

#include "core/engine.h"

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
    };
}

