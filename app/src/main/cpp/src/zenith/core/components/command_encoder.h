#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Swapchain;
    class Device;
    class CommandBuffer;
    struct SecondaryCommandBuffer;
    class Pipeline;
}

namespace ZenithVK::Graphics {
    class CommandEncoder {
    public:
        CommandEncoder(Pipeline* pipeline, CommandBuffer* commandBuffers, Swapchain* swapchain, Device* device);
        ~CommandEncoder();
        CommandEncoder(const CommandEncoder&) = delete;
        CommandEncoder& operator=(const CommandEncoder&) = delete;
        CommandEncoder(CommandEncoder&&) = delete;
        CommandEncoder& operator=(CommandEncoder&&) = delete;

        // Begins the recording of every draw that targets one swapchain image. A cached
        // recording is reused until invalidate() marks it dirty again. The camera set is bound once;
        // every draw selects its transform slot through the dynamic offset of the transform set.
        void beginDraws(u32 imageIndex, VkDescriptorSet cameraSet, VkDescriptorSet transformSet,
                        u32 transformStride, VkBuffer instanceBuffer);
        // Appends one indexed or non-indexed draw to the image's recording. No-op while cached.
        void appendDraw(u32 imageIndex, VkDescriptorSet textureSet, VkBuffer vertexBuffer,
                        VkDeviceSize vertexOffset, VkBuffer indexBuffer, VkDeviceSize indexOffset,
                        VkIndexType indexType, u32 indexCount, u32 vertexCount, u32 transformSlot,
                        u32 instanceCount = 1, u32 firstInstance = 0);
        // Ends the image's recording (if this frame recorded it) and returns it to the caller.
        VkCommandBuffer endDraws(u32 imageIndex);
        // Drops every cached recording; the next frame re-records one buffer per image.
        /// True while a new secondary is being recorded for the image; false when the cache is reused.
        [[nodiscard]] bool IsRecording(u32 imageIndex) const noexcept {
            return imageIndex < m_recording.size() && m_recording[imageIndex];
        }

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
        // Sets bound by beginDraws for the current recording of each image.
        std::vector<VkDescriptorSet> m_cameraSets;
        std::vector<VkDescriptorSet> m_transformSets;
        std::vector<u32> m_transformStrides;
        // Image transform arena bound as the instance vertex buffer (binding 1).
        std::vector<VkBuffer> m_instanceBuffers;
        // One-shot diagnostics: the first recordings log the offset and the draw command the driver
        // actually receives, which is the only proof that a transform slot reaches the shader.
        u32 m_diagnosticDraws = 0;

        // command components
        Pipeline* m_objectPipeline;

        // functions
        PFN_vkCmdBindDescriptorSets m_cmdBindDescriptorSets = nullptr;
        PFN_vkCmdBindVertexBuffers m_cmdBindVertexBuffers = nullptr;
        PFN_vkCmdBindIndexBuffer m_cmdBindIndexBuffer = nullptr;
        PFN_vkResetCommandBuffer m_resetCommandBuffer = nullptr;
        PFN_vkCmdDraw m_cmdDraw = nullptr;
        PFN_vkCmdDrawIndexed m_cmdDrawIndexed = nullptr;
        PFN_vkFreeCommandBuffers m_freeCommandBuffers = nullptr;
        PFN_vkEndCommandBuffer m_endCommandBuffer = nullptr;
        PFN_vkBeginCommandBuffer m_beginCommandBuffer = nullptr;
        PFN_vkAllocateCommandBuffers m_allocateCommandBuffers = nullptr;

    };
}
