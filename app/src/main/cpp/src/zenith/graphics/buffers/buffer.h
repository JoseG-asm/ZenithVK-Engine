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

        Buffer(const Buffer&) = delete;
        Buffer& operator=(const Buffer&) = delete;
        Buffer(Buffer&&) = delete;
        Buffer& operator=(Buffer&&) = delete;

        void allocateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, bool hostVisible);

        VkBuffer GetBuffer() {
            return m_vulkanBuffer;
        }

        void* GetMappedPtr() {
            return m_vulkanMemoryMappedPtr;
        }

    private:
        void releaseAllocation() noexcept;

        Device* m_vulkanDevice;

        // buffer alloc things
        VkBuffer m_vulkanBuffer = VK_NULL_HANDLE;
        VkDeviceMemory m_vulkanMemory = VK_NULL_HANDLE;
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

