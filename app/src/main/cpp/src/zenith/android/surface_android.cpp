#include "android/surface_android.h"
#include "graphics/devices/instance.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Android::Surface::Surface(VkInstance instance, ANativeWindow* window)
        : m_vulkanInstance(instance) {
    createAndroidSurface(window);
}

ZenithVK::Android::Surface::~Surface() {
    m_destroySurface(m_vulkanInstance, m_androidSurface, nullptr);
}

void ZenithVK::Android::Surface::createAndroidSurface(ANativeWindow* window) {
    const auto getProcAddr = Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr;
    if (!getProcAddr || !window) {
        Graphics::Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Initialize Android Vulkan surface", []() {});
    }

    const auto createSurface = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(
            getProcAddr(m_vulkanInstance, "vkCreateAndroidSurfaceKHR"));
    m_destroySurface = reinterpret_cast<PFN_vkDestroySurfaceKHR>(
            getProcAddr(m_vulkanInstance, "vkDestroySurfaceKHR"));
    if (!createSurface || !m_destroySurface) {
        Graphics::Util::CHECK_VK_RESULT(VK_ERROR_EXTENSION_NOT_PRESENT, "Resolve Android Vulkan surface functions", []() {});
    }

    VkAndroidSurfaceCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    createInfo.window = window;
    const VkResult result = createSurface(m_vulkanInstance, &createInfo, nullptr, &m_androidSurface);
    if (result != VK_SUCCESS) {
        Graphics::Util::CHECK_VK_RESULT(result, "vkCreateAndroidSurfaceKHR", []() {});
    }
}
