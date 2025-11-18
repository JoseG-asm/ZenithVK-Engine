#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Renderable;
    class Device;
    class Pipeline;
    class DescriptorSet;
    class Swapchain;
    class CommandBuffer;
}

namespace ZenithVK::Graphics {
    class Scene {
    public:
        Scene(Pipeline* pipeline, DescriptorSet* sets, Swapchain* swapchain, Device* device, CommandBuffer* commandBuffer);
        ~Scene();

        void computeDeltaDeviation();

        void drawScene();

        void addObject(std::pair<std::string, std::unique_ptr<Renderable>> renderable);

        void update(float deltaTime);

        float GetDeltaDeviation() {
            return m_deltaTime.count();
        }

        Renderable* GetComponent(const std::string& tag) {
            auto it = m_renderablesMap.find(tag);
            return it->second.get();
        }

    private:
        // contexts
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        CommandBuffer* m_commandBuffers;
        Pipeline* m_staticObjectsPipeline;
        DescriptorSet* m_objectDescriptorSets;

        // objects
        std::unordered_map<std::string, std::unique_ptr<Renderable>> m_renderablesMap;
        std::vector<VkCommandBuffer> m_secondaryBuffersPerFrame;

        // misc
        /* calc delta time */
        std::chrono::high_resolution_clock::time_point m_lastTime;
        std::chrono::high_resolution_clock::time_point m_actualTime;
        std::chrono::duration<float> m_deltaTime;

        // swapchain current image index
        u32 m_swapChainImageIndex = 0;
    };
}
