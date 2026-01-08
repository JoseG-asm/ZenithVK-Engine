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
    class DescriptorSet;
    class Renderable;
    class Scene;
}

namespace ZenithVK::Graphics {
    class Renderer {
    public:
        Renderer(ANativeWindow* window);
        ~Renderer();

        void renderer();

    private:
        /* vulkan renderer components */
        std::unique_ptr<Instance> m_vulkanInstance;
        std::unique_ptr<Android::Surface> m_vulkanSurfaceInstance;
        std::unique_ptr<PhysicalDevice> m_vulkanPhysicalDeviceInstance;
        std::unique_ptr<Device> m_vulkanDeviceInstance;
        std::unique_ptr<Swapchain> m_vulkanSwapchainInstance;
        std::unique_ptr<Pipeline> m_vulkanPipelineInstance;
        std::unique_ptr<CommandBuffer> m_vulkanCommandBufferInstance;
        std::unique_ptr<DescriptorSet> m_descriptorSetsInstance;
        std::unique_ptr<Scene> m_scene;

        /* render thread */
        std::thread m_renderThread;
        std::atomic<bool> m_running;

        /* functions helpers */
        PFN_vkDeviceWaitIdle m_deviceWaitIdle = nullptr;

        /* current frame info */
        float m_fps;
        float m_totalFrameTime;
    };
}

