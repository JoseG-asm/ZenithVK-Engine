#pragma once

#include "core/engine.h"


// forward declarations
namespace ZenithVK::Android {
    class Surface;
}

namespace ZenithVK::Graphics {
    class Instance;
}

namespace ZenithVK::Graphics {
    struct QueueFamily {
        std::optional<u32> graphicsFamily;
        std::optional<u32> presentationFamily;

        bool isComplete() {
            return graphicsFamily.has_value() && presentationFamily.has_value();
        }
    };

    class PhysicalDevice {
    public:
        explicit PhysicalDevice(VkSurfaceKHR sfc, VkInstance instance,
                                std::vector<const char*> &extensions,
                                VkPhysicalDeviceFeatures *features);

        VkPhysicalDevice GetPhysicalDevice() {
            return m_physicalDevice;
        }

        QueueFamily &GetQueueIndex() {
            return m_physicalDeviceQueues;
        }

        std::vector<const char*> GetPhysicalDeviceExtensions() {
            return m_physicalDeviceExtensions;
        }

        VkPhysicalDeviceFeatures& GetPhysicalDeviceFeatures() {
            return m_physicalDeviceFeatures;
        }

    private:
        void pickPhysicalDevice(VkPhysicalDevice &pdev, QueueFamily *queues);

        bool isSuitableDevice(VkPhysicalDevice &pdev, QueueFamily *queues);


        /* contexts */
        VkSurfaceKHR m_androidSurface;
        VkInstance m_vulkanInstance;

        VkPhysicalDevice m_physicalDevice{};
        QueueFamily m_physicalDeviceQueues;

        std::vector<const char*> m_physicalDeviceExtensions;
        VkPhysicalDeviceFeatures m_physicalDeviceFeatures;

        // functions
        PFN_vkEnumeratePhysicalDevices m_enumeratePhysicalDevices = nullptr;
        PFN_vkGetPhysicalDeviceProperties m_getPhysicalDeviceProperties = nullptr;
        PFN_vkGetPhysicalDeviceFeatures m_getPhysicalDeviceFeatures = nullptr;
        PFN_vkGetPhysicalDeviceQueueFamilyProperties m_getPhysicalDeviceQueueFamilyProperties = nullptr;
        PFN_vkGetPhysicalDeviceSurfaceSupportKHR m_getPhysicalDeviceSurfaceSupportKHR = nullptr;
        PFN_vkEnumerateDeviceExtensionProperties m_enumerateDeviceExtensionProperties = nullptr;

    };

}

