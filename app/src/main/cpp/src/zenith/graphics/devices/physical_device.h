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

        bool isComplete() const {
            return graphicsFamily.has_value() && presentationFamily.has_value();
        }
    };

    class PhysicalDevice {
    public:
        PhysicalDevice(VkSurfaceKHR surface, const Instance& instance);

        VkPhysicalDevice GetPhysicalDevice() {
            return m_physicalDevice;
        }

        const QueueFamily& GetQueueIndex() const {
            return m_physicalDeviceQueues;
        }

        const std::vector<const char*>& GetPhysicalDeviceExtensions() const {
            return m_physicalDeviceExtensions;
        }

        const VkPhysicalDeviceFeatures& GetPhysicalDeviceFeatures() const {
            return m_physicalDeviceFeatures;
        }

        const VkPhysicalDeviceProperties& GetProperties() const { return m_properties; }
        u32 GetTimestampValidBits() const { return m_timestampValidBits; }
        const char* GetPresentFenceExtension() const { return m_presentFenceExtension; }
        bool HasTimelineSemaphores() const { return m_timelineSemaphores; }
        bool HasPresentWait() const { return m_presentWait; }
        bool HasMemoryBudget() const { return m_memoryBudget; }
        bool HasSynchronization2() const { return m_synchronization2; }

    private:
        bool selectCandidate(VkPhysicalDevice device, const Instance& instance);


        /* contexts */
        VkSurfaceKHR m_androidSurface;
        VkInstance m_vulkanInstance;

        VkPhysicalDevice m_physicalDevice{};
        QueueFamily m_physicalDeviceQueues;

        std::vector<const char*> m_physicalDeviceExtensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkPhysicalDeviceFeatures m_physicalDeviceFeatures{};
        VkPhysicalDeviceProperties m_properties{};
        u32 m_timestampValidBits = 0;
        const char* m_presentFenceExtension = nullptr;
        // Optional features negotiated from the candidate's advertised extensions. Each flag is only
        // set when the feature was queried as supported; consumers must provide a fallback otherwise.
        bool m_timelineSemaphores = false;
        bool m_presentWait = false;
        bool m_memoryBudget = false;
        bool m_synchronization2 = false;

        // functions
        PFN_vkEnumeratePhysicalDevices m_enumeratePhysicalDevices = nullptr;
        PFN_vkGetPhysicalDeviceProperties m_getPhysicalDeviceProperties = nullptr;
        PFN_vkGetPhysicalDeviceFeatures m_getPhysicalDeviceFeatures = nullptr;
        PFN_vkGetPhysicalDeviceQueueFamilyProperties m_getPhysicalDeviceQueueFamilyProperties = nullptr;
        PFN_vkGetPhysicalDeviceSurfaceSupportKHR m_getPhysicalDeviceSurfaceSupportKHR = nullptr;
        PFN_vkGetPhysicalDeviceSurfaceFormatsKHR m_getSurfaceFormats = nullptr;
        PFN_vkGetPhysicalDeviceSurfacePresentModesKHR m_getPresentModes = nullptr;
        PFN_vkEnumerateDeviceExtensionProperties m_enumerateDeviceExtensionProperties = nullptr;

    };

}

