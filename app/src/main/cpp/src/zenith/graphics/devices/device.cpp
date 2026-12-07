#include "device.h"

#include "physical_device.h"
#include "instance.h"
#include "graphics/driver.h"
#include "graphics/util.h"

#include <chrono>
#include <thread>


ZenithVK::Graphics::Device::Device(PhysicalDevice *physicalDevice, VkInstance instance)
        : m_physicalDevice(physicalDevice), m_vulkanInstance(instance) {
    const auto& driver = Driver::GetDriver();
    m_createDevice = driver.GetInstanceFunction<PFN_vkCreateDevice>(instance, "vkCreateDevice");
    m_destroyDevice = driver.GetInstanceFunction<PFN_vkDestroyDevice>(instance, "vkDestroyDevice");
    m_getDeviceQueue = driver.GetInstanceFunction<PFN_vkGetDeviceQueue>(instance, "vkGetDeviceQueue");
    m_getDeviceProcAddr = driver.GetInstanceFunction<PFN_vkGetDeviceProcAddr>(instance, "vkGetDeviceProcAddr");
    m_deviceWaitIdle = driver.GetInstanceFunction<PFN_vkDeviceWaitIdle>(instance, "vkDeviceWaitIdle");

    createLogicalDevice();
}

ZenithVK::Graphics::Device::~Device() {
    m_destroyDevice(m_vulkanDevice, nullptr);
}

const VkPhysicalDeviceFeatures& ZenithVK::Graphics::Device::GetEnabledFeatures() const {
    return m_physicalDevice->GetPhysicalDeviceFeatures();
}

const VkPhysicalDeviceProperties& ZenithVK::Graphics::Device::GetProperties() const {
    return m_physicalDevice->GetProperties();
}

u32 ZenithVK::Graphics::Device::GetTimestampValidBits() const {
    return m_physicalDevice->GetTimestampValidBits();
}

bool ZenithVK::Graphics::Device::waitForSubmittedWork() const noexcept {
    constexpr auto RETRY_INTERVAL = std::chrono::milliseconds(50);
    constexpr auto GIVE_UP_AFTER = std::chrono::seconds(2);
    const auto deadline = std::chrono::steady_clock::now() + GIVE_UP_AFTER;
    for (;;) {
        const VkResult result = m_deviceWaitIdle(m_vulkanDevice);
        if (result == VK_SUCCESS) return true;
        if (result == VK_ERROR_DEVICE_LOST) {
            // Device loss terminates all work; destroying the lost device's objects is safe.
            Util::logVkResult(result, "vkDeviceWaitIdle (device lost)");
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            Util::logVkResult(result, "vkDeviceWaitIdle (completion unconfirmed; keeping resources alive)");
            return false;
        }
        // A host allocation failure is not proof of completion. Keep retrying for a bounded period.
        std::this_thread::sleep_for(RETRY_INTERVAL);
    }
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

    const auto& extensions = m_physicalDevice->GetPhysicalDeviceExtensions();
    createInfo.enabledExtensionCount = static_cast<u32>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();

    VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR maintenance{};
    maintenance.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR;
    maintenance.swapchainMaintenance1 = VK_TRUE;
    const char* fenceExtension = m_physicalDevice->GetPresentFenceExtension();
    if (fenceExtension) createInfo.pNext = &maintenance;
    VkResult result = m_createDevice(m_physicalDeviceBase, &createInfo, nullptr, &m_vulkanDevice);
    if (fenceExtension && (result == VK_ERROR_FEATURE_NOT_PRESENT || result == VK_ERROR_EXTENSION_NOT_PRESENT)) {
        Util::logVkResult(result, "vkCreateDevice (retry without optional present fences)");
        const char* swapchain = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        createInfo.enabledExtensionCount = 1;
        createInfo.ppEnabledExtensionNames = &swapchain;
        createInfo.pNext = nullptr;
        fenceExtension = nullptr;
        result = m_createDevice(m_physicalDeviceBase, &createInfo, nullptr, &m_vulkanDevice);
    }
    Util::CHECK_VK_RESULT(result, "vkCreateDevice");
    m_presentFencesEnabled = fenceExtension != nullptr;
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Present fences: %s", fenceExtension ? fenceExtension : "unavailable");

    // graphics
    m_getDeviceQueue(m_vulkanDevice, m_physicalDevice->GetQueueIndex().graphicsFamily.value(), 0,
                   &std::get<0>(m_deviceQueues));
    // presentation
    m_getDeviceQueue(m_vulkanDevice, m_physicalDevice->GetQueueIndex().presentationFamily.value(), 0,
                   &std::get<1>(m_deviceQueues));

}

