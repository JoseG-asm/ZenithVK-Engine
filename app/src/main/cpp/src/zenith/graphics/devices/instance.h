#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Instance {
    public:
        explicit Instance(bool requestValidation);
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
        void createInstance(bool requestValidation);
        void setupDebugMessenger(const VkDebugUtilsMessengerCreateInfoEXT& createInfo) noexcept;
        bool checkValidationLayerSupport();

        /* instance handle */
        VkInstance m_vulkanInstance{VK_NULL_HANDLE};

        /* debug messenger handle if u will use validation layers */
        VkDebugUtilsMessengerEXT m_debugMessenger{VK_NULL_HANDLE};

        PFN_vkDestroyDebugUtilsMessengerEXT m_destroyDebugUtilsMessengerEXT = nullptr;
    };
}
