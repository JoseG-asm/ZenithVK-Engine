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
    class Camera;
    struct Transform;
}

namespace ZenithVK::Graphics {
    struct DrawResources {
        Camera& camera;
        TextureLoader& texture;
        Transform& transform;
        MeshManager& mesh;
    };

    class CommandEncoder {
    public:
        CommandEncoder(Pipeline* pipeline, CommandBuffer* commandBuffers, Swapchain* swapchain, Device* device);
        ~CommandEncoder();
        CommandEncoder(const CommandEncoder&) = delete;
        CommandEncoder& operator=(const CommandEncoder&) = delete;
        CommandEncoder(CommandEncoder&&) = delete;
        CommandEncoder& operator=(CommandEncoder&&) = delete;

        // record command buffers for all frames of swapchain
        void recordCommands(u32 imageIndex, const DrawResources& draw);
        VkCommandBuffer prepareDraw(u32 imageIndex, const DrawResources& draw);
        void invalidate() noexcept;

        VkCommandBuffer GetSecundaryCommandBuffer(u32 index);

    private:
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        CommandBuffer* m_commandBuffers;


        // brute data to render in parallel command buffers
        std::vector<SecondaryCommandBuffer> m_objectDrawCommands;
        std::vector<VkCommandBuffer> m_secondaryCommandBuffers;

        // command components
        Pipeline* m_objectPipeline;

        // functions
        PFN_vkCmdBindDescriptorSets m_cmdBindDescriptorSets = nullptr;
        PFN_vkCmdBindVertexBuffers m_cmdBindVertexBuffers = nullptr;
        PFN_vkResetCommandBuffer m_resetCommandBuffer = nullptr;
        PFN_vkCmdDraw m_cmdDraw = nullptr;
        PFN_vkFreeCommandBuffers m_freeCommandBuffers = nullptr;
        PFN_vkEndCommandBuffer m_endCommandBuffer = nullptr;
        PFN_vkBeginCommandBuffer m_beginCommandBuffer = nullptr;
        PFN_vkAllocateCommandBuffers m_allocateCommandBuffers = nullptr;

    };
}