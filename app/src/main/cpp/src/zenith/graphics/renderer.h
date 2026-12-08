#pragma once

#include "core/engine.h"
#include "graphics/renderer_config.h"

#include <atomic>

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
        Renderer(ANativeWindow* window, const std::string& assetDirectory,
                 const RendererConfig& config = RendererConfig{});
        ~Renderer();

        void renderer();

    private:
        void initialize();
        bool createSwapchainResources();
        bool recreateSwapchain();
        bool swapchainNeedsRecreation();
        [[nodiscard]] VkExtent2D windowExtent() const;
        void runFrames();
        void releaseResources() noexcept;
        ANativeWindow* m_window;
        std::string m_assetDirectory;
        // Renderer preferences received at construction and forwarded to every negotiating subsystem.
        RendererConfig m_config;
        // Values the device granted for the current swapchain generation, refreshed on every recreation.
        RendererConfig::Negotiated m_negotiated;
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

    };
}

