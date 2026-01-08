#pragma once

#include "core/engine.h"

// forward declarations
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

        // functions
        PFN_vkCreateBuffer m_createBuffer = nullptr;
        PFN_vkDestroyBuffer m_destroyBuffer = nullptr;
        PFN_vkGetPhysicalDeviceMemoryProperties m_getPhysicalDeviceMemoryProperties = nullptr;
        PFN_vkGetBufferMemoryRequirements m_getBufferMemoryRequirements = nullptr;
        PFN_vkAllocateMemory m_allocateMemory = nullptr;
        PFN_vkBindBufferMemory m_bindBufferMemory = nullptr;
        PFN_vkMapMemory m_mapMemory = nullptr;
        PFN_vkUnmapMemory m_unmapMemory = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
    };

}

