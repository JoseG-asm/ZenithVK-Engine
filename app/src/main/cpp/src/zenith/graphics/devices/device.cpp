#include "device.h"

#include "physical_device.h"
#include "instance.h"
#include "graphics/driver.h"
#include "graphics/util.h"


ZenithVK::Graphics::Device::Device(PhysicalDevice *physicalDevice, VkInstance instance)
        : m_physicalDevice(physicalDevice), m_vulkanInstance(instance) {
    m_createDevice = (PFN_vkCreateDevice) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkCreateDevice");
    m_destroyDevice = (PFN_vkDestroyDevice) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkDestroyDevice");
    m_getDeviceQueue = Driver::GetDriver().GetProcAddr<PFN_vkGetDeviceQueue>("vkGetDeviceQueue");

    createLogicalDevice();
}

ZenithVK::Graphics::Device::~Device() {
    m_destroyDevice(m_vulkanDevice, nullptr);
}

void ZenithVK::Graphics::Device::createLogicalDevice() {
    // define pdev used here
    m_physicalDeviceBase = m_physicalDevice->GetPhysicalDevice();

    queueGraphicsIndex = m_physicalDevice->GetQueueIndex().graphicsFamily.value();
    queuePresentationIndex = m_physicalDevice->GetQueueIndex().presentationFamily.value();

    /* graphics family and presentation index */
    std::set queuesIdx = {
            m_physicalDevice->GetQueueIndex().graphicsFamily.value(),
            m_physicalDevice->GetQueueIndex().presentationFamily.value()
    };

    std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;

    float queuePriority = 1.0f;
    for (auto &queueIdx: queuesIdx) {
        VkDeviceQueueCreateInfo queueCreateInfo{};
        queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queueCreateInfo.queueFamilyIndex = queueIdx;
        queueCreateInfo.queueCount = 1;
        queueCreateInfo.pQueuePriorities = &queuePriority;
        queueCreateInfos.push_back(queueCreateInfo);
    }

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.pQueueCreateInfos = queueCreateInfos.data();
    createInfo.queueCreateInfoCount = static_cast<u32>(queueCreateInfos.size());

    createInfo.pEnabledFeatures = &m_physicalDevice->GetPhysicalDeviceFeatures();
    createInfo.enabledLayerCount = 0;

    auto extensions = m_physicalDevice->GetPhysicalDeviceExtensions();
    createInfo.enabledExtensionCount = static_cast<u32>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();

    Util::CHECK_VK_RESULT(m_createDevice(m_physicalDevice->GetPhysicalDevice(), &createInfo, nullptr,
                                       &m_vulkanDevice), "vkCreateDevice", []() {

    });

    // graphics
    m_getDeviceQueue(m_vulkanDevice, m_physicalDevice->GetQueueIndex().graphicsFamily.value(), 0,
                   &std::get<0>(m_deviceQueues));
    // presentation
    m_getDeviceQueue(m_vulkanDevice, m_physicalDevice->GetQueueIndex().presentationFamily.value(), 0,
                   &std::get<1>(m_deviceQueues));

}

