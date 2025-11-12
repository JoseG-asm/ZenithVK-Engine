#include "buffer.h"

#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/pipelines/shader.h"
#include "graphics/util.h"

PFN_vkCreateBuffer g_createBuffer = nullptr;
PFN_vkDestroyBuffer g_destroyBuffer = nullptr;
PFN_vkGetPhysicalDeviceMemoryProperties getPhysicalDeviceMemoryProperties = nullptr;
PFN_vkGetBufferMemoryRequirements g_getBufferMemoryRequirements = nullptr;
PFN_vkAllocateMemory _allocateMemory = nullptr;
PFN_vkBindBufferMemory g_bindBufferMemory = nullptr;
PFN_vkMapMemory g_mapMemory = nullptr;
PFN_vkUnmapMemory g_unmapMemory = nullptr;
PFN_vkFreeMemory _freeMemory = nullptr;

ZenithVK::Graphics::Buffer::Buffer(ZenithVK::Graphics::Device *device) : m_vulkanDevice(device) {
    g_createBuffer = Driver::GetDriver().GetProcAddr<PFN_vkCreateBuffer>("vkCreateBuffer");
    g_destroyBuffer = Driver::GetDriver().GetProcAddr<PFN_vkDestroyBuffer>("vkDestroyBuffer");
    getPhysicalDeviceMemoryProperties = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceMemoryProperties>("vkGetPhysicalDeviceMemoryProperties");
    g_getBufferMemoryRequirements = Driver::GetDriver().GetProcAddr<PFN_vkGetBufferMemoryRequirements>("vkGetBufferMemoryRequirements");
    _allocateMemory = Driver::GetDriver().GetProcAddr<PFN_vkAllocateMemory>("vkAllocateMemory");
    g_bindBufferMemory = Driver::GetDriver().GetProcAddr<PFN_vkBindBufferMemory>("vkBindBufferMemory");
    g_mapMemory = Driver::GetDriver().GetProcAddr<PFN_vkMapMemory>("vkMapMemory");
    g_unmapMemory = Driver::GetDriver().GetProcAddr<PFN_vkUnmapMemory>("vkUnmapMemory");
    _freeMemory =  Driver::GetDriver().GetProcAddr<PFN_vkFreeMemory>("vkFreeMemory");
}

ZenithVK::Graphics::Buffer::~Buffer() {
    _freeMemory(m_vulkanDevice->GetDevice(), m_vulkanMemory, nullptr);
    g_destroyBuffer(m_vulkanDevice->GetDevice(), m_vulkanBuffer, nullptr);
}

void ZenithVK::Graphics::Buffer::allocateBuffer(size_t size, VkBufferUsageFlagBits usage, VkMemoryPropertyFlagBits property, bool host_visible) {
    const auto findMemoryType = [&] (u32 typeFilter, VkMemoryPropertyFlags properties) -> u32 {
        VkPhysicalDeviceMemoryProperties memProperties;
        getPhysicalDeviceMemoryProperties(m_vulkanDevice->GetPhysicalDevice(), &memProperties);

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

    Util::CHECK_VK_RESULT(g_createBuffer(m_vulkanDevice->GetDevice(), &bufferInfo, nullptr, &m_vulkanBuffer), "buffer", [] () {});

    VkMemoryRequirements memRequirements;
    g_getBufferMemoryRequirements(m_vulkanDevice->GetDevice(), m_vulkanBuffer, &memRequirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memRequirements.size;
    allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, property);

    Util::CHECK_VK_RESULT(_allocateMemory(m_vulkanDevice->GetDevice(), &allocInfo, nullptr, &m_vulkanMemory), "allocate memory", [] () {});

    g_bindBufferMemory(m_vulkanDevice->GetDevice(), m_vulkanBuffer, m_vulkanMemory, 0);


    if (host_visible) {
        g_mapMemory(m_vulkanDevice->GetDevice(), m_vulkanMemory, 0, bufferInfo.size, 0, &m_vulkanMemoryMappedPtr);
    }

}


