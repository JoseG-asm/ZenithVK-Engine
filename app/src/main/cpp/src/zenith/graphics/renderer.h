#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Android {
    class Surface;
}

namespace ZenithVK::Graphics {
    class Instance;
    class PhysicalDevice;
    class Device;
    class Swapchain;
    class Pipeline;
    class CommandBuffer;
    class VertexBuffer;
    class UniformBuffer;
    class DescriptorSet;
    class TextureLoader;
}

namespace ZenithVK::Graphics {
    class Renderer {
    public:
        Renderer(ANativeWindow* window);
        ~Renderer();


        void renderer();
        void update(float deltaTime);
        void setCameraPosition(glm::vec3& newPosition);


    private:
        /* vulkan renderer components */
        std::unique_ptr<ZenithVK::Graphics::Instance> m_vulkanInstance;
        std::unique_ptr<ZenithVK::Android::Surface> m_vulkanSurfaceInstance;
        std::unique_ptr<ZenithVK::Graphics::PhysicalDevice> m_vulkanPhysicalDeviceInstance;
        std::unique_ptr<ZenithVK::Graphics::Device> m_vulkanDeviceInstance;
        std::unique_ptr<ZenithVK::Graphics::Swapchain> m_vulkanSwapchainInstance;
        std::unique_ptr<ZenithVK::Graphics::Pipeline> m_vulkanPipelineInstance;
        std::unique_ptr<ZenithVK::Graphics::CommandBuffer> m_vulkanCommandBufferInstance;
        std::unique_ptr<ZenithVK::Graphics::VertexBuffer> m_vertexBufferInstance;
        std::unique_ptr<ZenithVK::Graphics::UniformBuffer> m_uniformBufferInstance;
        std::unique_ptr<ZenithVK::Graphics::DescriptorSet> m_descriptorSetsInstance;
        std::unique_ptr<ZenithVK::Graphics::TextureLoader> m_textureLoaderInstance;

        /* entity's */
        glm::vec3 m_cameraPosition = glm::vec3(2.0f, 2.0f, 2.0f);

        /* render thread */
        std::thread m_renderThread;
        std::atomic<bool> m_running;

        /* calc delta time */
        std::chrono::high_resolution_clock::time_point m_lastTime;

        /* functions helpers */
        PFN_vkDeviceWaitIdle m_deviceWaitIdle = nullptr;

        /* current frame info */
        float m_fps;
        float m_totalFrameTime;

        // swapchain current image index
        u32 m_swapChainImageIndex = 0;
    };
}

