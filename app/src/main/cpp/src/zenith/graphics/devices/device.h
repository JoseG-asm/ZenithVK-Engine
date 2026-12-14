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

        Device(const Device&) = delete;
        Device& operator=(const Device&) = delete;
        Device(Device&&) = delete;
        Device& operator=(Device&&) = delete;

        const VkPhysicalDeviceFeatures& GetEnabledFeatures() const;
        const VkPhysicalDeviceProperties& GetProperties() const;
        u32 GetTimestampValidBits() const;
        // Returns false when completion could not be confirmed and the caller must not destroy GPU objects.
        [[nodiscard]] bool waitForSubmittedWork() const noexcept;
        bool HasPresentFences() const { return m_presentFencesEnabled; }
        bool HasTimelineSemaphores() const { return m_timelineSemaphores; }
        bool HasPresentWait() const { return m_presentWait; }
        bool HasMemoryBudget() const { return m_memoryBudget; }
        bool HasSynchronization2() const { return m_synchronization2; }
        VkInstance GetInstance() const { return m_vulkanInstance; }

        struct MemoryBudget {
            VkDeviceSize heapUsage[VK_MAX_MEMORY_HEAPS]{};
            VkDeviceSize heapBudget[VK_MAX_MEMORY_HEAPS]{};
            VkMemoryHeapFlags heapFlags[VK_MAX_MEMORY_HEAPS]{};
            u32 heapCount = 0;
        };

        /// Queries VK_EXT_memory_budget. Returns false when the extension is unavailable or the query fails.
        [[nodiscard]] bool TryGetMemoryBudget(MemoryBudget& budget) const noexcept;

        template<class T>
        T GetDeviceFunction(const char* name) const {
            auto function = reinterpret_cast<T>(m_getDeviceProcAddr(m_vulkanDevice, name));
            if (!function) throw std::runtime_error(std::string("Missing Vulkan device function: ") + name);
            return function;
        }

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
        bool m_presentFencesEnabled = false;
        bool m_timelineSemaphores = false;
        bool m_presentWait = false;
        bool m_memoryBudget = false;
        bool m_synchronization2 = false;

        /* graphics/presentation/transfer queues */
        std::tuple<VkQueue, VkQueue> m_deviceQueues;

        std::optional<u32> queueGraphicsIndex;
        std::optional<u32> queuePresentationIndex;

        // functions
        PFN_vkCreateDevice m_createDevice = nullptr;
        PFN_vkDestroyDevice m_destroyDevice = nullptr;
        PFN_vkGetDeviceQueue m_getDeviceQueue = nullptr;
        PFN_vkGetDeviceProcAddr m_getDeviceProcAddr = nullptr;
        PFN_vkDeviceWaitIdle m_deviceWaitIdle = nullptr;
        PFN_vkGetPhysicalDeviceMemoryProperties2 m_getPhysicalDeviceMemoryProperties2 = nullptr;
    };
}