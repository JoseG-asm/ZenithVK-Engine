#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Instance {
    public:
        explicit Instance(bool requestValidation);
        ~Instance();
        Instance(const Instance&) = delete;
        Instance& operator=(const Instance&) = delete;
        Instance(Instance&&) = delete;
        Instance& operator=(Instance&&) = delete;

        VkInstance GetInstance() const {
            return m_vulkanInstance;
        }
        bool HasSurfaceMaintenanceKHR() const { return m_surfaceMaintenanceKHR; }
        bool HasSurfaceMaintenanceEXT() const { return m_surfaceMaintenanceEXT; }
        bool HasProperties2Extension() const { return m_properties2Extension; }
        u32 GetApiVersion() const { return m_apiVersion; }

        // Diagnostics state for telemetry: requested is the build configuration, available is what the
        // loader advertises, enabled is what vkCreateInstance accepted after any fallback.
        bool IsValidationRequested() const noexcept { return m_validationRequested; }
        bool IsValidationLayerAvailable() const noexcept { return m_validationLayerAvailable; }
        bool IsValidationLayerEnabled() const noexcept { return m_validationLayerEnabled; }
        bool IsDebugMessengerActive() const noexcept { return m_debugMessenger != VK_NULL_HANDLE; }
        bool IsSynchronizationValidationEnabled() const noexcept { return m_synchronizationValidationEnabled; }

        struct DebugCallback {
            /* debug messenger callback if validation layers will be used */
            static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
                    VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
                    VkDebugUtilsMessageTypeFlagsEXT messageType,
                    const VkDebugUtilsMessengerCallbackDataEXT *pCallbackData,
                    void *pUserData);
        };

    private:
        void createInstance(bool requestValidation);
        void setupDebugMessenger(const VkDebugUtilsMessengerCreateInfoEXT& createInfo) noexcept;
        bool checkValidationLayerSupport();

        /* instance handle */
        VkInstance m_vulkanInstance{VK_NULL_HANDLE};
        u32 m_apiVersion = VK_API_VERSION_1_0;
        bool m_surfaceMaintenanceKHR = false;
        bool m_surfaceMaintenanceEXT = false;
        bool m_properties2Extension = false;
        bool m_validationRequested = false;
        bool m_validationLayerAvailable = false;
        bool m_validationLayerEnabled = false;
        bool m_synchronizationValidationEnabled = false;

        /* debug messenger handle if u will use validation layers */
        VkDebugUtilsMessengerEXT m_debugMessenger{VK_NULL_HANDLE};

        PFN_vkDestroyDebugUtilsMessengerEXT m_destroyDebugUtilsMessengerEXT = nullptr;
    };
}
