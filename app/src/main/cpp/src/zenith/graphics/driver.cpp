#include "driver.h"

ZenithVK::Graphics::Driver::Driver() {
    m_libraryHandle.reset(dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL));
    if (!m_libraryHandle) throw std::runtime_error("Unable to load Android libvulkan.so");

    m_globalFunctions.g_getInstanceProcAddr = GetProcAddr<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
    m_globalFunctions.g_createInstance = GetInstanceFunction<PFN_vkCreateInstance>(VK_NULL_HANDLE, "vkCreateInstance");
    m_globalFunctions.g_enumerateInstanceLayerProperties = GetInstanceFunction<PFN_vkEnumerateInstanceLayerProperties>(
            VK_NULL_HANDLE, "vkEnumerateInstanceLayerProperties");
    // Absent on a Vulkan 1.0 loader.
    m_globalFunctions.g_enumerateInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            m_globalFunctions.g_getInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
}
