/**
 * @author Jose Gabriel
 */

#pragma once
#include "core/engine.h"

/**
 * this little api handles connection between a SurfaceView of android and VkSurfaceKHR object vulkan which is necessary to all render operations
 */

/**
 * forward declarations
 */
namespace ZenithVK::Graphics {
    class Instance;
}

namespace ZenithVK::Android {
    class Surface {
    public:
        Surface(VkInstance instance, ANativeWindow* window);
        ~Surface();

        Surface(const Surface&) = delete;
        Surface& operator=(const Surface&) = delete;
        Surface(Surface&&) = delete;
        Surface& operator=(Surface&&) = delete;

        VkSurfaceKHR& GetSurface() {
            return m_androidSurface;
        }
    private:
        void createAndroidSurface(ANativeWindow* window);

        VkInstance m_vulkanInstance;
        VkSurfaceKHR m_androidSurface = VK_NULL_HANDLE;
        PFN_vkDestroySurfaceKHR m_destroySurface = nullptr;
    };
}
