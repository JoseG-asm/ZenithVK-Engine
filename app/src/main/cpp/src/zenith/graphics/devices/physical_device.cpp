#include "physical_device.h"
#include "instance.h"
#include "graphics/driver.h"
#include "android/surface_android.h"

ZenithVK::Graphics::PhysicalDevice::PhysicalDevice(VkSurfaceKHR sfc, VkInstance instance, std::vector<const char*> &extensions, VkPhysicalDeviceFeatures *features)
        : m_androidSurface(sfc), m_vulkanInstance(instance), m_physicalDeviceExtensions(extensions), m_physicalDeviceFeatures(*features) {
    m_enumeratePhysicalDevices = (PFN_vkEnumeratePhysicalDevices) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkEnumeratePhysicalDevices");
    m_getPhysicalDeviceProperties = (PFN_vkGetPhysicalDeviceProperties) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkGetPhysicalDeviceProperties");
    m_getPhysicalDeviceFeatures = (PFN_vkGetPhysicalDeviceFeatures) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkGetPhysicalDeviceFeatures");
    m_getPhysicalDeviceQueueFamilyProperties = (PFN_vkGetPhysicalDeviceQueueFamilyProperties) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkGetPhysicalDeviceQueueFamilyProperties");
    m_getPhysicalDeviceSurfaceSupportKHR = (PFN_vkGetPhysicalDeviceSurfaceSupportKHR) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkGetPhysicalDeviceSurfaceSupportKHR");
    m_enumerateDeviceExtensionProperties = (PFN_vkEnumerateDeviceExtensionProperties) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(m_vulkanInstance, "vkEnumerateDeviceExtensionProperties");

    pickPhysicalDevice(m_physicalDevice, &m_physicalDeviceQueues);
}

void ZenithVK::Graphics::PhysicalDevice::pickPhysicalDevice(VkPhysicalDevice &pdev,
                                                            ZenithVK::Graphics::QueueFamily *queues) {


    u32 physicalDevicesCount{0};

    m_enumeratePhysicalDevices(m_vulkanInstance, &physicalDevicesCount, nullptr);

    std::vector<VkPhysicalDevice> avaibleDevices(physicalDevicesCount);

    m_enumeratePhysicalDevices(m_vulkanInstance, &physicalDevicesCount,
         avaibleDevices.data());

    QueueFamily avaibleQueues{};
    for (u32 i = 0; i < physicalDevicesCount; ++i) {
        if (isSuitableDevice(avaibleDevices[i], &avaibleQueues)) {
            pdev = avaibleDevices[i];
            *queues = avaibleQueues;
        }
    }

}

bool ZenithVK::Graphics::PhysicalDevice::isSuitableDevice(VkPhysicalDevice &pdev,
                                                          ZenithVK::Graphics::QueueFamily *queues) {

    VkPhysicalDeviceProperties deviceProperties;
    VkPhysicalDeviceFeatures deviceFeatures;

    m_getPhysicalDeviceProperties(pdev, &deviceProperties);
    m_getPhysicalDeviceFeatures(pdev, &deviceFeatures);

    /* get family u will wanna use */
    u32 queueFamilyCount{0};
    m_getPhysicalDeviceQueueFamilyProperties(pdev, &queueFamilyCount, nullptr);

    std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);

    m_getPhysicalDeviceQueueFamilyProperties(pdev, &queueFamilyCount, queueFamilies.data());

    for (u32 i = 0; i < queueFamilyCount; ++i) {
        auto &queueFamily = queueFamilies[i];

        if (queueFamily.queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            // get graphics queue and that queue also have transfer support operations
            queues->graphicsFamily = i;
        }

        // verify presentation support
        VkBool32 presentSupport = VK_FALSE;
        m_getPhysicalDeviceSurfaceSupportKHR(pdev, i, m_androidSurface, &presentSupport);

        if (presentSupport) {
            queues->presentationFamily = i;
        }

        if (queues->presentationFamily && presentSupport) {
            std::cout << "graphics family support presentation on surface" << std::endl;
        }
    }



    u32 extensionsCount = 0;
    m_enumerateDeviceExtensionProperties(pdev, nullptr, &extensionsCount, nullptr);

    std::vector<VkExtensionProperties> extensions(extensionsCount);
    m_enumerateDeviceExtensionProperties(pdev, nullptr, &extensionsCount, extensions.data());


    for (const auto &required_ext: m_physicalDeviceExtensions) {
        auto it_found = std::find_if(extensions.begin(), extensions.end(),
                                     [&](const VkExtensionProperties &ext) {
                                         return strcmp(ext.extensionName, required_ext) == 0;
                                     });

        if (it_found == extensions.end())
            throw std::runtime_error(std::string("Missing required extension: ") + required_ext);

        std::cout << "Device supports required extension: " << required_ext << std::endl;
    }

    // we wanna use the discretes gpu on the system
    if (!queues->isComplete())
        throw std::runtime_error("Failed to find graphics and presentations family!!");

    return queues->isComplete();

}


