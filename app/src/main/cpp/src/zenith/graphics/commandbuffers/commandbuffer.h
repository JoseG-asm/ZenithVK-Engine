#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class CommandPool;
    class Swapchain;
    class Pipeline;
    class Device;
    struct Vertex;
    class DescriptorSet;
    class VertexBuffer;
}
namespace ZenithVK::Graphics {
    class CommandBuffer {
    public:
        explicit CommandBuffer(Device* device);
        ~CommandBuffer();

        void createCommandBuffers(Swapchain* swapchain);

        VkCommandBuffer& GetCommandBuffer(u32 index) {
            return m_commandBuffers[index];
        }

        void begin(Swapchain* swapchain, Pipeline* pipeline, DescriptorSet* descriptorSets, std::vector<Vertex> vertices, VertexBuffer* buffer);

        void end(Swapchain* swapchain);

        VkCommandBuffer beginSingleTimeCommands();
        void endSingleTimeCommands(VkCommandBuffer commandBuffer);

    private:
        Device* m_vulkanDevice;

        std::unique_ptr<CommandPool> m_commandBufferAllocator;
        std::vector<VkCommandBuffer> m_commandBuffers;

        VkFence m_controlOperations;
    };
}
