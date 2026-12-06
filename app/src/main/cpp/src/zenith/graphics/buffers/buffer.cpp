#include "buffer.h"

#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/util.h"

#include <utility>

ZenithVK::Graphics::Buffer::Buffer(ZenithVK::Graphics::Device *device) : m_vulkanDevice(device) {
    m_createBuffer = Driver::GetDriver().GetProcAddr<PFN_vkCreateBuffer>("vkCreateBuffer");
    m_destroyBuffer = Driver::GetDriver().GetProcAddr<PFN_vkDestroyBuffer>("vkDestroyBuffer");
    m_getPhysicalDeviceMemoryProperties = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceMemoryProperties>("vkGetPhysicalDeviceMemoryProperties");
    m_getBufferMemoryRequirements = Driver::GetDriver().GetProcAddr<PFN_vkGetBufferMemoryRequirements>("vkGetBufferMemoryRequirements");
    m_allocateMemory = Driver::GetDriver().GetProcAddr<PFN_vkAllocateMemory>("vkAllocateMemory");
    m_bindBufferMemory = Driver::GetDriver().GetProcAddr<PFN_vkBindBufferMemory>("vkBindBufferMemory");
    m_mapMemory = Driver::GetDriver().GetProcAddr<PFN_vkMapMemory>("vkMapMemory");
    m_unmapMemory = Driver::GetDriver().GetProcAddr<PFN_vkUnmapMemory>("vkUnmapMemory");
    m_freeMemory =  Driver::GetDriver().GetProcAddr<PFN_vkFreeMemory>("vkFreeMemory");

    if (!m_createBuffer || !m_destroyBuffer || !m_getPhysicalDeviceMemoryProperties ||
        !m_getBufferMemoryRequirements || !m_allocateMemory || !m_bindBufferMemory ||
        !m_mapMemory || !m_unmapMemory || !m_freeMemory) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Resolve Vulkan buffer functions", []() {});
    }
}

ZenithVK::Graphics::Buffer::~Buffer() {
    releaseAllocation();
}

void ZenithVK::Graphics::Buffer::releaseAllocation() noexcept {
    const VkDevice device = m_vulkanDevice->GetDevice();
    if (m_vulkanMemoryMappedPtr) {
        m_unmapMemory(device, m_vulkanMemory);
        m_vulkanMemoryMappedPtr = nullptr;
    }
    m_destroyBuffer(device, std::exchange(m_vulkanBuffer, VK_NULL_HANDLE), nullptr);
    m_freeMemory(device, std::exchange(m_vulkanMemory, VK_NULL_HANDLE), nullptr);
}

void ZenithVK::Graphics::Buffer::allocateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                                VkMemoryPropertyFlags properties, bool hostVisible) {
    if (m_vulkanBuffer != VK_NULL_HANDLE || size == 0) {
        throw std::logic_error("buffer allocation requires a nonzero size and an empty buffer");
    }
    if (hostVisible) {
        properties |= VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    }

    const auto findMemoryType = [&](u32 typeFilter) -> u32 {
        VkPhysicalDeviceMemoryProperties memProperties{};
        m_getPhysicalDeviceMemoryProperties(m_vulkanDevice->GetPhysicalDevice(), &memProperties);

        for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
            if ((typeFilter & (1u << i)) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties) {
                return i;
            }
        }

        throw std::runtime_error("failed to find suitable memory type!");
    };

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    const VkDevice device = m_vulkanDevice->GetDevice();
    VkBuffer buffer = VK_NULL_HANDLE;
    const VkResult createResult = m_createBuffer(device, &bufferInfo, nullptr, &buffer);
    if (createResult != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(createResult, "vkCreateBuffer", []() {});
    }
    m_vulkanBuffer = buffer;

    try {
        VkMemoryRequirements memRequirements{};
        m_getBufferMemoryRequirements(device, m_vulkanBuffer, &memRequirements);

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = memRequirements.size;
        allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits);

        VkDeviceMemory memory = VK_NULL_HANDLE;
        const VkResult allocateResult = m_allocateMemory(device, &allocInfo, nullptr, &memory);
        if (allocateResult != VK_SUCCESS) {
            Util::CHECK_VK_RESULT(allocateResult, "vkAllocateMemory (buffer)", []() {});
        }
        m_vulkanMemory = memory;

        Util::CHECK_VK_RESULT(m_bindBufferMemory(device, m_vulkanBuffer, m_vulkanMemory, 0),
                              "vkBindBufferMemory", []() {});
        if (hostVisible) {
            void* mapped = nullptr;
            const VkResult mapResult = m_mapMemory(device, m_vulkanMemory, 0, size, 0, &mapped);
            if (mapResult != VK_SUCCESS) {
                Util::CHECK_VK_RESULT(mapResult, "vkMapMemory (buffer)", []() {});
            }
            m_vulkanMemoryMappedPtr = mapped;
        }
    } catch (...) {
        releaseAllocation();
        throw;
    }
}


