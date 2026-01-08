#include "android/surface_android.h"
#include "graphics/devices/instance.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Android::Surface::Surface(VkInstance instance, ANativeWindow *window) : m_vulkanInstance(
        instance), m_androidNativeWindow(window) {
    createAndroidSurface();
}

ZenithVK::Android::Surface::~Surface() {
    auto func = (PFN_vkDestroySurfaceKHR) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(
            m_vulkanInstance, "vkDestroySurfaceKHR");

    if (func != nullptr) {
        func(m_vulkanInstance, m_androidSurface, nullptr);
    }

    ANativeWindow_release(m_androidNativeWindow);
}

void ZenithVK::Android::Surface::createAndroidSurface() {
    VkAndroidSurfaceCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    createInfo.window = m_androidNativeWindow; // ANativeWindow*

    auto func = (PFN_vkCreateAndroidSurfaceKHR) Graphics::Driver::GetDriver().m_globalFunctions.g_getInstanceProcAddr(
            m_vulkanInstance, "vkCreateAndroidSurfaceKHR");

    if (func != nullptr) {
        Graphics::Util::CHECK_VK_RESULT(
                func(m_vulkanInstance,
                     &createInfo,
                     nullptr,
                     &m_androidSurface),
                "android surface",
                [this]() {
                    ANativeWindow_release(m_androidNativeWindow);
                });
    }

}
