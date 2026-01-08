#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
}

namespace ZenithVK::Graphics {
    class Sampler2D {
    public:
        Sampler2D(Device* device);
        ~Sampler2D();

        VkSampler GetSampler() {
            return m_vulkanSampler;
        }

    private:
        void createTextureSampler();
        Device* m_vulkanDevice;
        VkSampler m_vulkanSampler;

        // functions
        PFN_vkCreateSampler m_createSampler  = nullptr;
        PFN_vkDestroySampler m_destroySampler = nullptr;
        PFN_vkGetPhysicalDeviceProperties m_getPhysicalDeviceProperties = nullptr;
    };
}


