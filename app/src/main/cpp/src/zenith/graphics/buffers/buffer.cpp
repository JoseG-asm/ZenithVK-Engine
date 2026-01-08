#include "buffer.h"

#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/pipelines/shader.h"
#include "graphics/util.h"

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
}

ZenithVK::Graphics::Buffer::~Buffer() {
    m_freeMemory(m_vulkanDevice->GetDevice(), m_vulkanMemory, nullptr);
    m_destroyBuffer(m_vulkanDevice->GetDevice(), m_vulkanBuffer, nullptr);
}

void ZenithVK::Graphics::Buffer::allocateBuffer(size_t size, VkBufferUsageFlagBits usage, VkMemoryPropertyFlagBits property, bool host_visible) {
    const auto findMemoryType = [&] (u32 typeFilter, VkMemoryPropertyFlags properties) -> u32 {
        VkPhysicalDeviceMemoryProperties memProperties;
        m_getPhysicalDeviceMemoryProperties(m_vulkanDevice->GetPhysicalDevice(), &memProperties);

        for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
            if ((typeFilter & (1 << i)) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties) {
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

    Util::CHECK_VK_RESULT(m_createBuffer(m_vulkanDevice->GetDevice(), &bufferInfo, nullptr, &m_vulkanBuffer), "buffer", [] () {});

    VkMemoryRequirements memRequirements;
    m_getBufferMemoryRequirements(m_vulkanDevice->GetDevice(), m_vulkanBuffer, &memRequirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memRequirements.size;
    allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, property);

    Util::CHECK_VK_RESULT(m_allocateMemory(m_vulkanDevice->GetDevice(), &allocInfo, nullptr, &m_vulkanMemory), "allocate memory", [] () {});

    m_bindBufferMemory(m_vulkanDevice->GetDevice(), m_vulkanBuffer, m_vulkanMemory, 0);


    if (host_visible) {
        m_mapMemory(m_vulkanDevice->GetDevice(), m_vulkanMemory, 0, bufferInfo.size, 0, &m_vulkanMemoryMappedPtr);
    }

}


