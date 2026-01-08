#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class PhysicalDevice;
    class CommandBuffer;
}

namespace ZenithVK::Graphics {
    class Device {
    public:
        Device(PhysicalDevice* physicalDevice, VkInstance instance);
        ~Device();

        VkDevice GetDevice() {
            return m_vulkanDevice;
        }

        VkPhysicalDevice GetPhysicalDevice() {
            return m_physicalDeviceBase;
        }

        std::tuple<VkQueue, VkQueue> GetQueues() {
            return m_deviceQueues;
        }

        std::tuple<u32, u32> GetQueueIndex() {
            return std::make_tuple(queueGraphicsIndex.value(), queuePresentationIndex.value());
        }

    private:
        void createLogicalDevice();

        /* context */
        PhysicalDevice* m_physicalDevice;

        VkPhysicalDevice m_physicalDeviceBase;
        VkInstance m_vulkanInstance;

        VkDevice m_vulkanDevice{};

        /* graphics/presentation/transfer queues */
        std::tuple<VkQueue, VkQueue> m_deviceQueues;

        std::optional<u32> queueGraphicsIndex;
        std::optional<u32> queuePresentationIndex;

        // functions
        PFN_vkCreateDevice m_createDevice = nullptr;
        PFN_vkDestroyDevice m_destroyDevice = nullptr;
        PFN_vkGetDeviceQueue m_getDeviceQueue = nullptr;
    };
}