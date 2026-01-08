#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Instance {
    public:
        explicit Instance(bool enableVulkanValidationLayers);
        ~Instance();

        VkInstance GetInstance() const {
            return m_vulkanInstance;
        }

        struct DebugCallback {
            /* debug messenger callback if validation layers will be used */
            static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
                    VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
                    VkDebugUtilsMessageTypeFlagsEXT messageType,
                    const VkDebugUtilsMessengerCallbackDataEXT *pCallbackData,
                    void *pUserData);
        };

    private:
        void createInstance();
        void setupDebugMessenger();
        bool checkValidationLayerSupport();

        /* instance handle */
        VkInstance m_vulkanInstance{VK_NULL_HANDLE};

        /* debug messenger handle if u will use validation layers */
        VkDebugUtilsMessengerEXT m_debugMessenger{VK_NULL_HANDLE};

        /* layers in which can be used */
        const std::vector<const char *> m_validationLayers = {
                "VK_LAYER_KHRONOS_validation"
        };

        std::vector<const char*> m_instanceExtensions = {
                "VK_KHR_android_surface",
                "VK_KHR_surface"
        };

        /* if u wanna use the validation vulkan layers */
        bool m_enableVulkanValidationLayers{false};

        // functions
        PFN_vkDestroyDebugUtilsMessengerEXT m_destroyDebugUtilsMessengerEXT = nullptr;
        PFN_vkCreateDebugUtilsMessengerEXT m_createDebugUtilsMessengerEXT = nullptr;
    };
}