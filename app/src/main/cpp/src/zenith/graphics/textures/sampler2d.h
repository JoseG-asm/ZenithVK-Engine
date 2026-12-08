#pragma once

#include "core/engine.h"
#include "graphics/renderer_config.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
}

namespace ZenithVK::Graphics {
    class Sampler2D {
    public:
        Sampler2D(Device* device, const RendererConfig::Requested& requested);
        ~Sampler2D();

        VkSampler GetSampler() {
            return m_vulkanSampler;
        }

        [[nodiscard]] bool IsAnisotropicFilteringEnabled() const noexcept { return m_anisotropicFiltering; }
        [[nodiscard]] float GetMaxAnisotropy() const noexcept { return m_maxAnisotropy; }

    private:
        void createTextureSampler();
        Device* m_vulkanDevice;
        VkSampler m_vulkanSampler;

        // requested renderer preferences and the negotiated filtering values
        RendererConfig::Requested m_config;
        bool m_anisotropicFiltering = false;
        float m_maxAnisotropy = 1.0f;

        // functions
        PFN_vkCreateSampler m_createSampler  = nullptr;
        PFN_vkDestroySampler m_destroySampler = nullptr;
    };
}


