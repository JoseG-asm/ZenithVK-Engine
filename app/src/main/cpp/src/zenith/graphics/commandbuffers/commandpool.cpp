#include "commandpool.h"
#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::CommandPool::CommandPool(ZenithVK::Graphics::Device *device) : m_vulkanDevice(device) {
    m_destroyCommandPool = Driver::GetDriver().GetProcAddr<PFN_vkDestroyCommandPool>("vkDestroyCommandPool");
    m_createCommandPool = Driver::GetDriver().GetProcAddr<PFN_vkCreateCommandPool>("vkCreateCommandPool");

    createCommandPool();
}

ZenithVK::Graphics::CommandPool::~CommandPool() {

    m_destroyCommandPool(m_vulkanDevice->GetDevice(), m_vulkanCommandPool, nullptr);
}

void ZenithVK::Graphics::CommandPool::createCommandPool() {

    VkCommandPoolCreateInfo poolInfo = {};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.queueFamilyIndex = std::get<0>(m_vulkanDevice->GetQueueIndex());
    poolInfo.flags =
            VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;

    Util::CHECK_VK_RESULT(m_createCommandPool(m_vulkanDevice->GetDevice(), &poolInfo, nullptr, &m_vulkanCommandPool), "commandpool", [] () {});
}
