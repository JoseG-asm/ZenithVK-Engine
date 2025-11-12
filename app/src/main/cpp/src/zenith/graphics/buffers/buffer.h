#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Device;

    struct Vertex;
}

namespace ZenithVK::Graphics {
    class Buffer {
    public:
        Buffer(Device* device);
        ~Buffer();

        void allocateBuffer(size_t size, VkBufferUsageFlagBits usage, VkMemoryPropertyFlagBits property, bool host_visible);

        VkBuffer GetBuffer() {
            return m_vulkanBuffer;
        }

        void* GetMappedPtr() {
            return m_vulkanMemoryMappedPtr;
        }

    private:
        Device* m_vulkanDevice;

        // buffer alloc things
        VkBuffer m_vulkanBuffer;
        VkDeviceMemory m_vulkanMemory;

        void* m_vulkanMemoryMappedPtr{nullptr};
    };

}

