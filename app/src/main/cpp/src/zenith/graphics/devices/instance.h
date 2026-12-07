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

        /* debug messenger handle if u will use validation layers */
        VkDebugUtilsMessengerEXT m_debugMessenger{VK_NULL_HANDLE};

        PFN_vkDestroyDebugUtilsMessengerEXT m_destroyDebugUtilsMessengerEXT = nullptr;
    };
}
