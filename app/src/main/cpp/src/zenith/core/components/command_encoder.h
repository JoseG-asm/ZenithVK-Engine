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

        // Begins the recording of every draw that targets one swapchain image. A cached
        // recording is reused until invalidate() marks it dirty again.
        void beginDraws(u32 imageIndex);
        // Appends one draw to the image's recording. No-op while the recording is cached.
        void appendDraw(u32 imageIndex, const DrawResources& draw);
        // Ends the image's recording (if this frame recorded it) and returns it to the caller.
        VkCommandBuffer endDraws(u32 imageIndex);
        // Drops every cached recording; the next frame re-records one buffer per image.
        void invalidate() noexcept;

    private:
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        CommandBuffer* m_commandBuffers;


        // brute data to render in parallel command buffers
        std::vector<SecondaryCommandBuffer> m_objectDrawCommands;
        std::vector<VkCommandBuffer> m_secondaryCommandBuffers;
        // True between beginDraws and endDraws for one image; recording is never interleaved.
        std::vector<bool> m_recording;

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