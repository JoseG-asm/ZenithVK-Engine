#include "physical_device.h"
#include "instance.h"

#include "graphics/driver.h"
#include "graphics/util.h"

#include <algorithm>
#include <cstring>

ZenithVK::Graphics::PhysicalDevice::PhysicalDevice(VkSurfaceKHR surface, const Instance& owner)
        : m_androidSurface(surface), m_vulkanInstance(owner.GetInstance()) {
    const VkInstance instance = m_vulkanInstance;
    const auto& driver = Driver::GetDriver();
    m_enumeratePhysicalDevices = driver.GetInstanceFunction<PFN_vkEnumeratePhysicalDevices>(instance, "vkEnumeratePhysicalDevices");
    m_getPhysicalDeviceProperties = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceProperties>(instance, "vkGetPhysicalDeviceProperties");
    m_getPhysicalDeviceFeatures = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceFeatures>(instance, "vkGetPhysicalDeviceFeatures");
    m_getPhysicalDeviceQueueFamilyProperties = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    m_getPhysicalDeviceSurfaceSupportKHR = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(instance, "vkGetPhysicalDeviceSurfaceSupportKHR");
    m_getSurfaceFormats = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(instance, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    m_getPresentModes = driver.GetInstanceFunction<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(instance, "vkGetPhysicalDeviceSurfacePresentModesKHR");
    m_enumerateDeviceExtensionProperties = driver.GetInstanceFunction<PFN_vkEnumerateDeviceExtensionProperties>(instance, "vkEnumerateDeviceExtensionProperties");

    std::vector<VkPhysicalDevice> devices;
    Util::CHECK_VK_RESULT(Util::enumerate(devices, [&](u32* count, VkPhysicalDevice* output) {
        return m_enumeratePhysicalDevices(instance, count, output);
    }), "vkEnumeratePhysicalDevices");
    for (VkPhysicalDevice candidate : devices) {
        if (selectCandidate(candidate, owner)) return;
    }
    throw std::runtime_error("No Vulkan device supports graphics and swapchain presentation to this surface");
}

bool ZenithVK::Graphics::PhysicalDevice::selectCandidate(VkPhysicalDevice device, const Instance& instance) {
    std::vector<VkExtensionProperties> extensions;
    Util::CHECK_VK_RESULT(Util::enumerate(extensions, [&](u32* count, VkExtensionProperties* output) {
        return m_enumerateDeviceExtensionProperties(device, nullptr, count, output);
    }), "vkEnumerateDeviceExtensionProperties");
    const auto hasExtension = [&](const char* name) {
        return std::ranges::any_of(extensions, [name](const auto& ext) { return std::strcmp(ext.extensionName, name) == 0; });
    };
    if (!hasExtension(VK_KHR_SWAPCHAIN_EXTENSION_NAME)) return false;

    u32 familyCount = 0;
    m_getPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    m_getPhysicalDeviceQueueFamilyProperties(device, &familyCount, families.data());
    QueueFamily queues{};
    for (u32 i = 0; i < familyCount; ++i) {
        if (!families[i].queueCount) continue;
        VkBool32 present = VK_FALSE;
        Util::CHECK_VK_RESULT(m_getPhysicalDeviceSurfaceSupportKHR(device, i, m_androidSurface, &present),
                              "vkGetPhysicalDeviceSurfaceSupportKHR");
        const bool graphics = families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT;
        if (graphics && present) {
            queues = {i, i};
            break;
        }
        if (graphics && !queues.graphicsFamily) queues.graphicsFamily = i;
        if (present && !queues.presentationFamily) queues.presentationFamily = i;
    }
    if (!queues.isComplete()) return false;

    u32 formats = 0;
    u32 modes = 0;
    Util::CHECK_VK_RESULT(m_getSurfaceFormats(device, m_androidSurface, &formats, nullptr),
                          "vkGetPhysicalDeviceSurfaceFormatsKHR (candidate)");
    Util::CHECK_VK_RESULT(m_getPresentModes(device, m_androidSurface, &modes, nullptr),
                          "vkGetPhysicalDeviceSurfacePresentModesKHR (candidate)");
    if (!formats || !modes) return false;

    VkPhysicalDeviceFeatures supported{};
    m_getPhysicalDeviceFeatures(device, &supported);
    m_physicalDeviceFeatures.sampleRateShading = supported.sampleRateShading;
    m_physicalDeviceFeatures.samplerAnisotropy = supported.samplerAnisotropy;
    m_getPhysicalDeviceProperties(device, &m_properties);
    const bool core11 = std::min(instance.GetApiVersion(), m_properties.apiVersion) >= VK_API_VERSION_1_1;
    const bool core12 = std::min(instance.GetApiVersion(), m_properties.apiVersion) >= VK_API_VERSION_1_2;
    const bool core13 = std::min(instance.GetApiVersion(), m_properties.apiVersion) >= VK_API_VERSION_1_3;
    const bool features2Available = core11 || instance.HasProperties2Extension();
    const auto getFeatures2 = features2Available
            ? Driver::GetDriver().GetInstanceFunction<PFN_vkGetPhysicalDeviceFeatures2>(
                    m_vulkanInstance, core11 ? "vkGetPhysicalDeviceFeatures2" : "vkGetPhysicalDeviceFeatures2KHR")
            : nullptr;

    const char* extension = nullptr;
    if (instance.HasSurfaceMaintenanceKHR() && hasExtension(VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) {
        extension = VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME;
    } else if (instance.HasSurfaceMaintenanceEXT() && hasExtension(VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) {
        extension = VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME;
    }
    if (extension && getFeatures2) {
        VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR maintenance{};
        maintenance.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR;
        VkPhysicalDeviceFeatures2 features{};
        features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        features.pNext = &maintenance;
        getFeatures2(device, &features);
        if (maintenance.swapchainMaintenance1) {
            m_presentFenceExtension = extension;
            m_physicalDeviceExtensions.push_back(extension);
        }
    }
    const auto logFeature = [](const char* name, const char* reason) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Optional feature %s: %s", name, reason);
    };
    // Timeline semaphores let the upload path retire batches from their GPU completion value
    // instead of stalling the host. Vulkan 1.2 promoted the feature to core, so the extension is only
    // required (and enabled) below that version. The binary semaphores used by WSI stay binary.
    if (!getFeatures2) {
        logFeature("timelineSemaphores", "vkGetPhysicalDeviceFeatures2 is unavailable");
    } else if (!core12 && !hasExtension(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME)) {
        logFeature("timelineSemaphores", "core 1.2 unavailable and VK_KHR_timeline_semaphore not advertised");
    } else {
        VkPhysicalDeviceTimelineSemaphoreFeatures timeline{};
        timeline.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;
        VkPhysicalDeviceFeatures2 features{};
        features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        features.pNext = &timeline;
        getFeatures2(device, &features);
        if (timeline.timelineSemaphore) {
            m_timelineSemaphores = true;
            if (!core12) m_physicalDeviceExtensions.push_back(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
            logFeature("timelineSemaphores", core12 ? "enabled through Vulkan 1.2 core" : "enabled through VK_KHR_timeline_semaphore");
        } else {
            logFeature("timelineSemaphores", "the device reports timelineSemaphore = false");
        }
    }
    // synchronization2 is used only where a barrier is already being written (upload batches and the
    // frame submission path). Legacy vkCmdPipelineBarrier remains the fallback, and Vulkan 1.3
    // exposes the feature without the extension.
    if (!getFeatures2) {
        logFeature("synchronization2", "vkGetPhysicalDeviceFeatures2 is unavailable");
    } else if (!core13 && !hasExtension(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME)) {
        logFeature("synchronization2", "core 1.3 unavailable and VK_KHR_synchronization2 not advertised");
    } else {
        VkPhysicalDeviceSynchronization2Features synchronization2{};
        synchronization2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES;
        VkPhysicalDeviceFeatures2 features{};
        features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        features.pNext = &synchronization2;
        getFeatures2(device, &features);
        if (synchronization2.synchronization2) {
            m_synchronization2 = true;
            if (!core13) m_physicalDeviceExtensions.push_back(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME);
            logFeature("synchronization2", core13 ? "enabled through Vulkan 1.3 core" : "enabled through VK_KHR_synchronization2");
        } else {
            logFeature("synchronization2", "the device reports synchronization2 = false");
        }
    }
    // present_wait is defined in terms of present_id: negotiate them together and use them only
    // for optional pacing and presentation measurements.
    if (!hasExtension(VK_KHR_PRESENT_ID_EXTENSION_NAME)) {
        logFeature("presentWait", "VK_KHR_present_id is not advertised");
    } else if (!hasExtension(VK_KHR_PRESENT_WAIT_EXTENSION_NAME)) {
        logFeature("presentWait", "VK_KHR_present_id is advertised but VK_KHR_present_wait is not");
    } else {
        m_presentWait = true;
        m_physicalDeviceExtensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        m_physicalDeviceExtensions.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
        logFeature("presentWait", "enabled through VK_KHR_present_id + VK_KHR_present_wait");
    }
    if (!hasExtension(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) {
        logFeature("memoryBudget", "VK_EXT_memory_budget is not advertised");
    } else {
        m_memoryBudget = true;
        m_physicalDeviceExtensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
        logFeature("memoryBudget", "enabled through VK_EXT_memory_budget");
    }
    m_timestampValidBits = families[*queues.graphicsFamily].timestampValidBits;
    m_physicalDeviceQueues = queues;
    m_physicalDevice = device;
    return true;
}
