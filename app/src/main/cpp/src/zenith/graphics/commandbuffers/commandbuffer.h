#pragma once

#include "core/engine.h"

// forward declarations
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

        // command buffer record to every frames
        void begin(Swapchain* swapchain, Pipeline* pipeline, DescriptorSet* descriptorSets, std::vector<Vertex> vertices, VertexBuffer* buffer);
        void end(Swapchain* swapchain);

        // single command shot
        VkCommandBuffer beginSingleTimeCommands();
        void endSingleTimeCommands(VkCommandBuffer commandBuffer);

    private:
        Device* m_vulkanDevice;

        std::unique_ptr<CommandPool> m_commandBufferAllocator;
        std::vector<VkCommandBuffer> m_commandBuffers;

        // controls single operations sended to gpu
        VkFence m_controlOperations;

        // functions
        PFN_vkAllocateCommandBuffers m_allocateCommandBuffers = nullptr;
        PFN_vkQueueSubmit m_queueSubmit = nullptr;
        PFN_vkWaitForFences m_waitForFences = nullptr;
        PFN_vkResetFences m_resetFences = nullptr;
        PFN_vkBeginCommandBuffer m_beginCommandBuffer = nullptr;
        PFN_vkEndCommandBuffer m_endCommandBuffer = nullptr;
        PFN_vkCmdEndRenderPass m_cmdEndRenderPass = nullptr;
        PFN_vkFreeCommandBuffers m_freeCommandBuffers = nullptr;
        PFN_vkCreateFence m_createFence = nullptr;
        PFN_vkCmdBindVertexBuffers m_cmdBindVertexBuffers = nullptr;
        PFN_vkDestroyFence m_destroyFence = nullptr;
        PFN_vkCmdBindDescriptorSets m_cmdBindDescriptorSets = nullptr;

    };
}
