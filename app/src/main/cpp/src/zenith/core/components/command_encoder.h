#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Swapchain;
    class Device;
    class CommandBuffer;
    struct SecondaryCommandBuffer;
    class Pipeline;
    class VertexBuffer;
    class DescriptorSet;
    class TextureLoader;
    class MeshManager;
}

namespace ZenithVK::Graphics {
    class CommandEncoder {
    public:
        CommandEncoder(MeshManager* mesh,  TextureLoader* textureLoader, Pipeline* pipeline, DescriptorSet* descriptorSet, CommandBuffer* commandBuffers, Swapchain* swapchain, Device* device);
        ~CommandEncoder();

        // record command buffers for all frames of swapchain
        void recordCommands(u32 imageIndex);

        VkCommandBuffer GetSecundaryCommandBuffer(u32 index);

    private:
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        CommandBuffer* m_commandBuffers;


        // brute data to render in parallel command buffers
        std::vector<std::unique_ptr<SecondaryCommandBuffer>> m_objectDrawCommands;
        std::vector<VkCommandBuffer> m_secondaryCommandBuffers;

        // command components
        Pipeline* m_objectPipeline;
        DescriptorSet* m_objectDescriptorSets;
        TextureLoader* m_objectTexture;
        MeshManager* m_objectMesh;

        // functions
        PFN_vkCmdBindDescriptorSets m_cmdBindDescriptorSets = nullptr;
        PFN_vkCmdBindVertexBuffers m_cmdBindVertexBuffers = nullptr;
        PFN_vkResetCommandBuffer m_resetCommandBuffer = nullptr;
        PFN_vkCmdDraw m_cmdDraw = nullptr;
        PFN_vkFreeCommandBuffers m_freeCommandBuffers = nullptr;
        PFN_vkEndCommandBuffer m_endCommandBuffer = nullptr;
        PFN_vkBeginCommandBuffer m_beginCommandBuffer = nullptr;
        PFN_vkAllocateCommandBuffers m_allocateCommandBuffers = nullptr;
        PFN_vkWaitForFences m_waitForFences = nullptr;
        PFN_vkResetFences m_resetFences = nullptr;

    };
}