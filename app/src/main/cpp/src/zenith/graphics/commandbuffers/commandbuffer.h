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
    class Renderable;
}

namespace ZenithVK::Graphics {
    struct PrimaryCommandBuffer {
        VkCommandBuffer commandBuffer{nullptr};
        bool recorded = false;
        bool dirty = false;
    };

    struct SecondaryCommandBuffer {
        VkCommandBuffer commandBuffer{nullptr};
        bool recorded = false;
        bool dirty = false;
    };

    class CommandBuffer {
    public:
        explicit CommandBuffer(Device* device);
        ~CommandBuffer();

        void createCommandBuffers(Swapchain* swapchain);

        VkCommandBuffer& GetCommandBuffer(u32 index) {
            return m_commandBuffers[index];
        }

        VkCommandPool GetAllocator() {
            return m_buffersAllocator;
        }

        // command buffer record to every frames
        void begin(u32 imageIndex, const std::vector<VkCommandBuffer>& secondaryCommands, Swapchain* swapchain);
        void end(u32 imageIndex);
        void collectGpuTime(u32 imageIndex);
        void invalidatePrimaries() noexcept;

        /// Result of the last timestamp readback. `available` is false when the build disables GPU
        /// timing, the query pool could not be created, or the most recent readback did not succeed.
        struct GpuTimingSample {
            double milliseconds = 0.0;
            bool available = false;
        };

        [[nodiscard]] GpuTimingSample GetLastGpuTiming() const noexcept;
        [[nodiscard]] bool HasGpuTiming() const noexcept;
        /// True when the telemetry build option is on; HasGpuTiming() additionally requires a valid
        /// query pool, so Unsupported and Disabled remain distinguishable.
        [[nodiscard]] static constexpr bool IsGpuTimingCompiled() noexcept {
#if ZENITHVK_GPU_TIMING
            return true;
#else
            return false;
#endif
        }

        // single command shot
        VkCommandBuffer beginSingleTimeCommands();
        /// `submitMs` and `waitMs` optionally receive the host cost of the queue submission and of the fence wait, which the benchmark build uses to separate the synchronous upload phases.
        void endSingleTimeCommands(VkCommandBuffer commandBuffer, double* submitMs = nullptr, double* waitMs = nullptr);
        /// Releases a one-shot command buffer whose submission already completed.
        void freeSingleTimeCommands(VkCommandBuffer commandBuffer) noexcept;

        /// `timelineWait` orders uploaded bytes before any read in this submission; both are ignored when
        /// the handle is null, which is the steady state after the first frames.
        [[nodiscard]] VkResult submit(const VkCommandBuffer& commandBuffer, const VkSemaphore& waitSemaphore,
                                      const VkSemaphore& signalSemaphore, VkFence inFlightFence,
                                      VkSemaphore timelineWait = VK_NULL_HANDLE, u64 timelineValue = 0);
        [[nodiscard]] VkResult enqueueAcquireWait(VkSemaphore imageAvailable, VkFence completionFence);

    private:
        Device* m_vulkanDevice;

        std::unique_ptr<CommandPool> m_commandBufferAllocator;

        // allocator instance from m_commandBufferAllocator
        VkCommandPool m_buffersAllocator;

        std::vector<VkCommandBuffer> m_commandBuffers;
        std::vector<PrimaryCommandBuffer> m_commandBuffersManager{};

        // controls single operations sent to gpu
        VkFence m_controlOperations = VK_NULL_HANDLE;

#if ZENITHVK_GPU_TIMING
        VkQueryPool m_timestampPool = VK_NULL_HANDLE;
        PFN_vkCmdResetQueryPool m_cmdResetQueryPool = nullptr;
        PFN_vkCmdWriteTimestamp m_cmdWriteTimestamp = nullptr;
        PFN_vkGetQueryPoolResults m_getQueryPoolResults = nullptr;
        PFN_vkDestroyQueryPool m_destroyQueryPool = nullptr;
        double m_gpuTimeSumMs = 0.0;
        double m_gpuTimeMaxMs = 0.0;
        u32 m_gpuSampleCount = 0;
        bool m_gpuFirstSampleLogged = false;
        bool m_gpuReadbackFailureLogged = false;
        // Published to telemetry only after a successful readback of this image's timestamp pair.
        double m_lastGpuTimeMs = 0.0;
        bool m_lastGpuTimeValid = false;
#endif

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
        PFN_vkResetCommandPool m_resetCommandPool = nullptr;
        PFN_vkCmdPushConstants m_cmdPushConstants = nullptr;
        PFN_vkCmdBeginRenderPass m_cmdBeginRenderPass = nullptr;
        PFN_vkCmdDraw m_cmdDraw = nullptr;
        PFN_vkCmdExecuteCommands m_cmdExecuteCommands = nullptr;
        PFN_vkResetCommandBuffer m_resetCommandBuffer = nullptr;
    };
}
