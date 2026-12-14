#include "device.h"

#include "physical_device.h"
#include "instance.h"
#include "graphics/driver.h"
#include "graphics/util.h"

#include <chrono>
#include <cstring>
#include <thread>


ZenithVK::Graphics::Device::Device(PhysicalDevice *physicalDevice, VkInstance instance)
        : m_physicalDevice(physicalDevice), m_vulkanInstance(instance) {
    const auto& driver = Driver::GetDriver();
    m_createDevice = driver.GetInstanceFunction<PFN_vkCreateDevice>(instance, "vkCreateDevice");
    m_destroyDevice = driver.GetInstanceFunction<PFN_vkDestroyDevice>(instance, "vkDestroyDevice");
    m_getDeviceQueue = driver.GetInstanceFunction<PFN_vkGetDeviceQueue>(instance, "vkGetDeviceQueue");
    m_getDeviceProcAddr = driver.GetInstanceFunction<PFN_vkGetDeviceProcAddr>(instance, "vkGetDeviceProcAddr");
    m_deviceWaitIdle = driver.GetInstanceFunction<PFN_vkDeviceWaitIdle>(instance, "vkDeviceWaitIdle");
    m_timelineSemaphores = physicalDevice->HasTimelineSemaphores();
    m_presentWait = physicalDevice->HasPresentWait();
    m_memoryBudget = physicalDevice->HasMemoryBudget();
    m_synchronization2 = physicalDevice->HasSynchronization2();
    if (m_memoryBudget) {
        // vkGetPhysicalDeviceMemoryProperties2 is core in 1.1; older instances may only expose the KHR alias.
        try {
            m_getPhysicalDeviceMemoryProperties2 = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceMemoryProperties2>(
                    instance, "vkGetPhysicalDeviceMemoryProperties2");
        } catch (const std::exception&) {
            try {
                m_getPhysicalDeviceMemoryProperties2 = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceMemoryProperties2>(
                        instance, "vkGetPhysicalDeviceMemoryProperties2KHR");
            } catch (const std::exception&) {
                m_getPhysicalDeviceMemoryProperties2 = nullptr;
                m_memoryBudget = false;
            }
        }
    }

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

bool ZenithVK::Graphics::Device::TryGetMemoryBudget(MemoryBudget& budget) const noexcept {
    budget = {};
    if (!m_memoryBudget || !m_getPhysicalDeviceMemoryProperties2) return false;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 memory{};
    memory.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    memory.pNext = &properties;
    m_getPhysicalDeviceMemoryProperties2(m_physicalDeviceBase, &memory);
    budget.heapCount = memory.memoryProperties.memoryHeapCount;
    for (u32 i = 0; i < budget.heapCount && i < VK_MAX_MEMORY_HEAPS; ++i) {
        budget.heapUsage[i] = properties.heapUsage[i];
        budget.heapBudget[i] = properties.heapBudget[i];
        budget.heapFlags[i] = memory.memoryProperties.memoryHeaps[i].flags;
    }
    return true;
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
    VkPhysicalDeviceTimelineSemaphoreFeatures timeline{};
    timeline.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;
    timeline.timelineSemaphore = VK_TRUE;
    VkPhysicalDeviceSynchronization2Features synchronization2{};
    synchronization2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES;
    synchronization2.synchronization2 = VK_TRUE;
    if (m_timelineSemaphores) maintenance.pNext = &timeline;
    if (m_synchronization2) {
        if (m_timelineSemaphores) timeline.pNext = &synchronization2;
        else maintenance.pNext = &synchronization2;
    }
    const char* fenceExtension = m_physicalDevice->GetPresentFenceExtension();
    if (fenceExtension) createInfo.pNext = &maintenance;
    else if (m_timelineSemaphores) createInfo.pNext = &timeline;
    else if (m_synchronization2) createInfo.pNext = &synchronization2;
    VkResult result = m_createDevice(m_physicalDeviceBase, &createInfo, nullptr, &m_vulkanDevice);
    if (result == VK_ERROR_FEATURE_NOT_PRESENT || result == VK_ERROR_EXTENSION_NOT_PRESENT) {
        // Retry without the optional feature chain. Extensions stay enabled unless they are the
        // maintenance extension that introduced the optional present fences.
        Util::logVkResult(result, "vkCreateDevice (retry without optional features)");
        std::vector<const char*> fallback;
        fallback.reserve(extensions.size());
        for (const char* name : extensions) {
            if (fenceExtension != nullptr && std::strcmp(name, fenceExtension) == 0) continue;
            fallback.push_back(name);
        }
        createInfo.enabledExtensionCount = static_cast<u32>(fallback.size());
        createInfo.ppEnabledExtensionNames = fallback.data();
        createInfo.pNext = nullptr;
        fenceExtension = nullptr;
        m_timelineSemaphores = false;
        m_synchronization2 = false;
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Device retry without optional features: timelineSemaphores and synchronization2 disabled");
        result = m_createDevice(m_physicalDeviceBase, &createInfo, nullptr, &m_vulkanDevice);
    }
    Util::CHECK_VK_RESULT(result, "vkCreateDevice");
    m_presentFencesEnabled = fenceExtension != nullptr;
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Present fences: %s",
                        fenceExtension ? fenceExtension : "unavailable");
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Optional features: timelineSemaphores=%u presentWait=%u memoryBudget=%u synchronization2=%u",
                        m_timelineSemaphores ? 1u : 0u, m_presentWait ? 1u : 0u, m_memoryBudget ? 1u : 0u,
                        m_synchronization2 ? 1u : 0u);

    // graphics
    m_getDeviceQueue(m_vulkanDevice, m_physicalDevice->GetQueueIndex().graphicsFamily.value(), 0,
                   &std::get<0>(m_deviceQueues));
    // presentation
    m_getDeviceQueue(m_vulkanDevice, m_physicalDevice->GetQueueIndex().presentationFamily.value(), 0,
                   &std::get<1>(m_deviceQueues));

}
