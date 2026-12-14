#include "graphics/devices/instance.h"
#include "graphics/driver.h"
#include "graphics/util.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace {
    constexpr const char* VALIDATION_LAYER = "VK_LAYER_KHRONOS_validation";
    constexpr std::array REQUIRED_INSTANCE_EXTENSIONS{
            VK_KHR_ANDROID_SURFACE_EXTENSION_NAME,
            VK_KHR_SURFACE_EXTENSION_NAME
    };

    template<typename Property, typename Enumerate>
    std::vector<Property> enumerateProperties(const char* operation, Enumerate enumerate) {
        std::vector<Property> properties;
        const VkResult result = ZenithVK::Graphics::Util::enumerate(properties, enumerate);
        ZenithVK::Graphics::Util::logVkResult(result, operation);
        return properties;
    }

    bool hasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name) {
        return std::ranges::any_of(extensions, [name](const VkExtensionProperties& extension) {
            return std::strcmp(extension.extensionName, name) == 0;
        });
    }
}

ZenithVK::Graphics::Instance::Instance(bool requestValidation) {
    createInstance(requestValidation);
}

ZenithVK::Graphics::Instance::~Instance() {
    if (m_debugMessenger != VK_NULL_HANDLE) {
        m_destroyDebugUtilsMessengerEXT(m_vulkanInstance, m_debugMessenger, nullptr);
    }

    auto func = (PFN_vkDestroyInstance) Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(
            m_vulkanInstance, "vkDestroyInstance");
    if (func != nullptr) {
        func(m_vulkanInstance, nullptr);
    }

}

VkBool32 ZenithVK::Graphics::Instance::DebugCallback::debugCallback(
        VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
        VkDebugUtilsMessageTypeFlagsEXT messageType,
        const VkDebugUtilsMessengerCallbackDataEXT *pCallbackData,
        void *pUserData) {

    android_LogPriority priority = ANDROID_LOG_INFO;
    if (messageSeverity == VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        priority = ANDROID_LOG_ERROR;
    } else if (messageSeverity == VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        priority = ANDROID_LOG_WARN;
    }

    const char* type = "GENERAL";
    if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT) {
        type = "PERFORMANCE";
    } else if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT) {
        type = "VALIDATION";
    }

    __android_log_print(priority,
                        Util::VULKAN_LOG_TAG,
                        "[%s] %s (%d): %s",
                        type,
                        pCallbackData->pMessageIdName ? pCallbackData->pMessageIdName : "no message ID",
                        pCallbackData->messageIdNumber,
                        pCallbackData->pMessage ? pCallbackData->pMessage : "no message");

    return VK_FALSE;
}

bool ZenithVK::Graphics::Instance::checkValidationLayerSupport() {
    const auto enumerateLayers = Driver::GetDriver().m_globalFunctions.g_enumerateInstanceLayerProperties;
    if (!enumerateLayers) {
        return false;
    }

    const auto layers = enumerateProperties<VkLayerProperties>("vkEnumerateInstanceLayerProperties",
                                                                enumerateLayers);
    return std::ranges::any_of(layers, [](const VkLayerProperties& layer) {
        return std::strcmp(layer.layerName, VALIDATION_LAYER) == 0;
    });
}

void ZenithVK::Graphics::Instance::createInstance(bool requestValidation) {
    m_validationRequested = requestValidation;
    auto& driver = Driver::GetDriver();
    /* get max version supported by device */
    if (const auto enumerateVersion = driver.m_globalFunctions.g_enumerateInstanceVersion) {
        Util::CHECK_VK_RESULT(enumerateVersion(&m_apiVersion), "vkEnumerateInstanceVersion");
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "ZenithVK Engine";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "ZenithVK Engine";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = m_apiVersion;

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;

    std::vector<const char*> extensions(REQUIRED_INSTANCE_EXTENSIONS.begin(), REQUIRED_INSTANCE_EXTENSIONS.end());
    const auto enumerateExtensions = driver.GetInstanceFunction<PFN_vkEnumerateInstanceExtensionProperties>(
            VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
    std::vector<VkExtensionProperties> globalExtensions;
    Util::CHECK_VK_RESULT(Util::enumerate(globalExtensions, [&](u32* count, VkExtensionProperties* data) {
        return enumerateExtensions(nullptr, count, data);
    }), "vkEnumerateInstanceExtensionProperties");
    for (const auto* name : extensions) {
        if (!hasExtension(globalExtensions, name)) throw std::runtime_error(std::string("Missing WSI extension: ") + name);
    }
    if (hasExtension(globalExtensions, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)) {
        m_surfaceMaintenanceKHR = hasExtension(globalExtensions, VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
        m_surfaceMaintenanceEXT = hasExtension(globalExtensions, VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
        if (m_surfaceMaintenanceKHR || m_surfaceMaintenanceEXT) {
            extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
            if (m_surfaceMaintenanceKHR) extensions.push_back(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
            if (m_surfaceMaintenanceEXT) extensions.push_back(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
            m_properties2Extension = hasExtension(globalExtensions, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
            if (m_properties2Extension) extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
        }
    }
    const u32 baseExtensionCount = static_cast<u32>(extensions.size());
    const bool layerAvailable = checkValidationLayerSupport();
    m_validationLayerAvailable = layerAvailable;
    bool validationLayerEnabled = requestValidation && layerAvailable;
    // Definitive diagnostics: the build flag, the request and what the loader actually advertises. A
    // requested layer that is not packaged shows up here instead of silently degrading.
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Vulkan validation: buildFlag=%d requested=%d layerAvailable=%d",
                        ZENITHVK_ENABLE_VULKAN_VALIDATION ? 1 : 0, requestValidation ? 1 : 0,
                        layerAvailable ? 1 : 0);
    bool debugUtilsEnabled = false;
    const char* synchronizationExtension = nullptr;
    VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
    const VkBool32 enableSynchronizationValidation = VK_TRUE;
    const VkLayerSettingEXT synchronizationSetting{
            VALIDATION_LAYER, "validate_sync", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1,
            &enableSynchronizationValidation
    };
    VkLayerSettingsCreateInfoEXT layerSettings{};
    const VkValidationFeatureEnableEXT synchronizationFeature =
            VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    VkValidationFeaturesEXT validationFeatures{};

    if (validationLayerEnabled) {
        createInfo.enabledLayerCount = 1;
        createInfo.ppEnabledLayerNames = &VALIDATION_LAYER;

        {
            const auto layerExtensions = enumerateProperties<VkExtensionProperties>(
                    "vkEnumerateInstanceExtensionProperties (validation layer)",
                    [enumerateExtensions](uint32_t* count, VkExtensionProperties* properties) {
                        return enumerateExtensions(VALIDATION_LAYER, count, properties);
                    });

            debugUtilsEnabled = hasExtension(globalExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) ||
                                hasExtension(layerExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            if (debugUtilsEnabled) {
                extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
                debugCreateInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
                debugCreateInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
                                                  VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                                  VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
                debugCreateInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                              VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                              VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
                debugCreateInfo.pfnUserCallback = DebugCallback::debugCallback;
                createInfo.pNext = &debugCreateInfo;
            }

            if (hasExtension(layerExtensions, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME)) {
                synchronizationExtension = VK_EXT_LAYER_SETTINGS_EXTENSION_NAME;
                layerSettings.sType = VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT;
                layerSettings.pNext = createInfo.pNext;
                layerSettings.settingCount = 1;
                layerSettings.pSettings = &synchronizationSetting;
                createInfo.pNext = &layerSettings;
            } else if (hasExtension(layerExtensions, VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME)) {
                synchronizationExtension = VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME;
                validationFeatures.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
                validationFeatures.pNext = createInfo.pNext;
                validationFeatures.enabledValidationFeatureCount = 1;
                validationFeatures.pEnabledValidationFeatures = &synchronizationFeature;
                createInfo.pNext = &validationFeatures;
            }
            if (synchronizationExtension) {
                extensions.push_back(synchronizationExtension);
            }
        }
    }

    createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();
    const auto create = driver.m_globalFunctions.g_createInstance;
    VkResult result = create(&createInfo, nullptr, &m_vulkanInstance);
    if (validationLayerEnabled && (result == VK_ERROR_LAYER_NOT_PRESENT || result == VK_ERROR_EXTENSION_NOT_PRESENT)) {
        // Optional diagnostics must not prevent instance creation if a layer or extension became unavailable.
        Util::logVkResult(result, "vkCreateInstance (with validation); retrying without validation");
        validationLayerEnabled = false;
        debugUtilsEnabled = false;
        synchronizationExtension = nullptr;
        createInfo.pNext = nullptr;
        createInfo.enabledLayerCount = 0;
        createInfo.ppEnabledLayerNames = nullptr;
        createInfo.enabledExtensionCount = baseExtensionCount;
        result = create(&createInfo, nullptr, &m_vulkanInstance);
    }
    if (result == VK_ERROR_EXTENSION_NOT_PRESENT && baseExtensionCount > REQUIRED_INSTANCE_EXTENSIONS.size()) {
        // The optional WSI extensions are unusable. Drop their state together with the
        // validation pNext chain and debug-utils extension so the retry is self-consistent.
        m_surfaceMaintenanceKHR = m_surfaceMaintenanceEXT = m_properties2Extension = false;
        debugUtilsEnabled = false;
        synchronizationExtension = nullptr;
        createInfo.pNext = nullptr;
        createInfo.enabledExtensionCount = REQUIRED_INSTANCE_EXTENSIONS.size();
        createInfo.ppEnabledExtensionNames = REQUIRED_INSTANCE_EXTENSIONS.data();
        result = create(&createInfo, nullptr, &m_vulkanInstance);
    }
    Util::CHECK_VK_RESULT(result, "vkCreateInstance", []() {});

    if (debugUtilsEnabled) {
        setupDebugMessenger(debugCreateInfo);
    }
    m_validationLayerEnabled = validationLayerEnabled;
    m_synchronizationValidationEnabled = validationLayerEnabled && synchronizationExtension != nullptr;
    if (requestValidation) {
        const int priority = synchronizationExtension && m_debugMessenger != VK_NULL_HANDLE
                             ? ANDROID_LOG_INFO : ANDROID_LOG_WARN;
        __android_log_print(priority, Util::VULKAN_LOG_TAG,
                            "Vulkan debug validation requested: layer=%s, sync settings=%s, debug messenger=%s",
                            validationLayerEnabled ? VALIDATION_LAYER : "unavailable",
                            synchronizationExtension ? synchronizationExtension : "not configured",
                            m_debugMessenger != VK_NULL_HANDLE ? "active" : "unavailable");
    }
}

void ZenithVK::Graphics::Instance::setupDebugMessenger(const VkDebugUtilsMessengerCreateInfoEXT& createInfo) noexcept {
    const auto getProcAddr = Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr;
    if (!getProcAddr) {
        return;
    }

    const auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            getProcAddr(m_vulkanInstance, "vkCreateDebugUtilsMessengerEXT"));
    const auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            getProcAddr(m_vulkanInstance, "vkDestroyDebugUtilsMessengerEXT"));
    if (!create || !destroy) {
        return;
    }

    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    const VkResult result = create(m_vulkanInstance, &createInfo, nullptr, &messenger);
    if (result != VK_SUCCESS) {
        Util::logVkResult(result, "vkCreateDebugUtilsMessengerEXT");
        return;
    }

    m_debugMessenger = messenger;
    m_destroyDebugUtilsMessengerEXT = destroy;
}
