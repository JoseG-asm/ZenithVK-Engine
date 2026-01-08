#pragma once

#include "core/engine.h"

// forward declarition
namespace ZenithVK::Graphics {
    class Instance;
}

namespace ZenithVK::Android {
    class Surface {
    public:
        Surface(VkInstance instance, ANativeWindow* window);
        ~Surface();

        VkSurfaceKHR& GetSurface() {
            return m_androidSurface;
        }
    private:
        void createAndroidSurface();

        VkSurfaceKHR m_androidSurface{};
        ANativeWindow* m_androidNativeWindow;

        /* context */
        VkInstance m_vulkanInstance;
    };
}