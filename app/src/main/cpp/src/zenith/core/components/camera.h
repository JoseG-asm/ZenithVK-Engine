#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class UniformBuffer;
    class DescriptorSet;
    class Device;
    class Swapchain;
}

namespace ZenithVK::Graphics {
    class Camera {
    public:
        Camera(Device* device, Swapchain* swapchain, DescriptorSet* descriptorSets);
        ~Camera();

        // mvp transforms each vertex
        struct alignas(16) UniformBufferObject {
            glm::mat4 view;
            glm::mat4 proj;
        };

        UniformBuffer* GetUboCameraBuffer() {
            return m_cameraUboBuffer.get();
        }

    private:
        DescriptorSet* m_globalDescriptorSets;
        Swapchain* m_vulkanSwapChain;
        Device* m_vulkanDevice;

        std::unique_ptr<UniformBuffer> m_cameraUboBuffer;
    };
}