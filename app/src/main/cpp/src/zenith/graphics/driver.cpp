#include "driver.h"

ZenithVK::Graphics::Driver::Driver() {
    open(VULKAN_PATH.c_str());

    m_globalFunctions.g_createInstance = GetProcAddr<PFN_vkCreateInstance>("vkCreateInstance");
    m_globalFunctions.g_enumerateInstanceVersion = GetProcAddr<PFN_vkEnumerateInstanceVersion>(
            "vkEnumerateInstanceVersion");
    m_globalFunctions.g_getInstanceProcAddr = GetProcAddr<PFN_vkGetInstanceProcAddr>(
            "vkGetInstanceProcAddr");
    m_globalFunctions.g_enumerateInstanceLayerProperties = GetProcAddr<PFN_vkEnumerateInstanceLayerProperties>(
            "vkEnumerateInstanceLayerProperties");
}

ZenithVK::Graphics::Driver::~Driver() {
    close(m_libraryHandle);
}
