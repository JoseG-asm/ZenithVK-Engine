#include "graphics/devices/instance.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Instance::Instance(bool enableVulkanValidationLayers)
        : m_enableVulkanValidationLayers(enableVulkanValidationLayers) {
    createInstance();

    // retrieve debug ext functions
    m_destroyDebugUtilsMessengerEXT = (PFN_vkDestroyDebugUtilsMessengerEXT) Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(
            m_vulkanInstance, "vkDestroyDebugUtilsMessengerEXT");
    m_createDebugUtilsMessengerEXT = (PFN_vkCreateDebugUtilsMessengerEXT) Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(
            m_vulkanInstance, "vkCreateDebugUtilsMessengerEXT");

    setupDebugMessenger();
}

ZenithVK::Graphics::Instance::~Instance() {
    if (m_enableVulkanValidationLayers) {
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

    const char *typeString = "UNKNOWN_TYPE";
    const char *severityString = "UNKNOWN_SEVERITY";
    android_LogPriority priority = ANDROID_LOG_UNKNOWN;

    if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT) {
        severityString = "VERBOSE";
        priority = ANDROID_LOG_DEBUG;
    } else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT) {
        severityString = "INFO";
        priority = ANDROID_LOG_INFO;
    } else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        severityString = "WARNING";
        priority = ANDROID_LOG_WARN;
    } else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        severityString = "ERROR";
        priority = ANDROID_LOG_ERROR;
    }

    if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT) {
        typeString = "GENERAL";
    }
    if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT) {
        typeString = "VALIDATION";
    }
    if (messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT) {
        typeString = "PERFORMANCE";
    }

    __android_log_print(priority,
                        "ZenithVK",
                        "[%s][%s] ID: %s (%i) \nMessage: %s\nObject: %p\n",
                        typeString,
                        severityString,
                        pCallbackData->pMessageIdName,
                        pCallbackData->messageIdNumber,
                        pCallbackData->pMessage,
                        pCallbackData->pObjects
    );

    return VK_FALSE;
}

const auto populateDebugMessengerCreateInfo = [](
        VkDebugUtilsMessengerCreateInfoEXT &createInfo) -> void {
    createInfo = {};
    createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    createInfo.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;

    createInfo.messageType =
            VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;

    createInfo.pfnUserCallback = ZenithVK::Graphics::Instance::DebugCallback::debugCallback;
};

bool ZenithVK::Graphics::Instance::checkValidationLayerSupport() {
    uint32_t layerCount;
    Driver::GetDriver().m_globalFunctions.g_enumerateInstanceLayerProperties(&layerCount, nullptr);

    std::vector<VkLayerProperties> availableLayers(layerCount);
    Driver::GetDriver().m_globalFunctions.g_enumerateInstanceLayerProperties(&layerCount,
                                                                             availableLayers.data());

    auto it_layer = std::find_if(availableLayers.begin(), availableLayers.end(),
                                 [&](VkLayerProperties layer) {
                                     return strcmp(m_validationLayers[0], layer.layerName) == 0;
                                 });

    return (it_layer != availableLayers.end());
}

void ZenithVK::Graphics::Instance::createInstance() {
    if (m_enableVulkanValidationLayers && !checkValidationLayerSupport()) {
        throw std::runtime_error("validation layers requested, but not available!");
    }

    /* get max version supported by device */
    u32 apiVersion = 0;
    Driver::GetDriver().m_globalFunctions.g_enumerateInstanceVersion(&apiVersion);

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "ZenithVK Engine";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "ZenithVK Engine";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = apiVersion;

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;

    if (m_enableVulkanValidationLayers) {
        m_instanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    createInfo.enabledExtensionCount = static_cast<u32>(m_instanceExtensions.size());
    createInfo.ppEnabledExtensionNames = m_instanceExtensions.data();


    VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
    if (m_enableVulkanValidationLayers && checkValidationLayerSupport()) {
        populateDebugMessengerCreateInfo(debugCreateInfo);
        createInfo.enabledLayerCount = static_cast<uint32_t>(m_validationLayers.size());
        createInfo.ppEnabledLayerNames = m_validationLayers.data();
        createInfo.pNext = (VkDebugUtilsMessengerCreateInfoEXT *) &debugCreateInfo;

    } else {
        // validation layers not supported
        createInfo.enabledLayerCount = 0;
    }

    VkResult ret = Driver::GetDriver().m_globalFunctions.g_createInstance(&createInfo, nullptr,
                                                                          &m_vulkanInstance);
    Util::CHECK_VK_RESULT(ret, "instance", []() {});

}

void ZenithVK::Graphics::Instance::setupDebugMessenger() {
    if (!m_enableVulkanValidationLayers) return;

    VkDebugUtilsMessengerCreateInfoEXT createInfo{};
    populateDebugMessengerCreateInfo(createInfo);

    Util::CHECK_VK_RESULT(m_createDebugUtilsMessengerEXT(m_vulkanInstance, &createInfo, nullptr,&m_debugMessenger),"debug messenger", []() {});
}