#pragma once

#include "core/engine.h"

#include <memory>
#include <vector>

// forward declarations
namespace ZenithVK::Graphics {
    class Buffer;
    class CommandBuffer;
    class Device;
}

namespace ZenithVK::Graphics {
    /**
     * Batches resource uploads into per-flush staging arenas and submits them asynchronously when the
     * device supports timeline semaphores.
     *
     * A scene that loads many textures and meshes used to allocate a dedicated staging buffer, record a
     * one-shot command buffer and wait on its fence once per resource. That cost grows with the asset
     * count and serializes the host against the GPU during loading. The uploader instead copies every
     * payload into a staging arena, records all transitions and copies into one submission, and reuses
     * the host only when an arena has to be recycled.
     *
     * Each flush owns its staging buffer: the buffer is retired only after the timeline value that the
     * submission signals has been reached, so the next batch never overwrites bytes the GPU may still
     * read. Without timeline semaphores the uploader falls back to the synchronous one-shot submission
     * that waits for the transfer queue.
     *
     * Uploads are deferred: a staged texture keeps the TRANSFER_DST layout until flush() runs. Callers
     * must flush before the resource is sampled or read, and waitForCompletion() before destroying a
     * resource that a submitted batch still references.
     *
     * Single-threaded: every method must be called from the thread that records and submits frames.
     */
    class Uploader {
    public:
        Uploader(Device* device, CommandBuffer* commandBuffers);
        ~Uploader();

        Uploader(const Uploader&) = delete;
        Uploader& operator=(const Uploader&) = delete;
        Uploader(Uploader&&) = delete;
        Uploader& operator=(Uploader&&) = delete;

        /// Copies texel data into the staging arena and queues the layout transitions plus copy.
        void stageTexture(VkImage image, const void* pixels, VkDeviceSize size, u32 width, u32 height);

        /// Copies buffer bytes into the staging arena and queues the copy plus the vertex/index-read barrier.
        void stageBuffer(VkBuffer destination, VkDeviceSize destinationOffset, const void* data, VkDeviceSize size);

        /// Records every pending copy into one submission. No-op without pending work.
        void flush();

        /// Releases every submitted batch whose timeline value was reached. Never blocks.
        void retire();

        /// Blocks until every submitted batch completed; used by teardown and resource destruction.
        void waitForCompletion();

        [[nodiscard]] bool hasPendingWork() const noexcept {
            return !m_pendingCopies.empty();
        }

        [[nodiscard]] bool hasOutstandingBatches() const noexcept {
            return !m_batches.empty();
        }

        /// Host cost of the last synchronous flush, split between the queue submission and the fence wait.
        struct FlushTiming {
            double submitMs = 0.0;
            double waitMs = 0.0;
        };

        [[nodiscard]] FlushTiming GetLastFlushTiming() const noexcept {
            return {m_lastSubmitMs, m_lastWaitMs};
        }

        [[nodiscard]] bool IsAsynchronous() const noexcept {
            return m_timelineSemaphore != VK_NULL_HANDLE;
        }

        /// Semaphore and value the next frame submission must wait on for staged data to be readable.
        /// Null when no batch is outstanding, so a steady-state frame pays nothing for the upload path.
        [[nodiscard]] VkSemaphore GetWaitSemaphore() const noexcept {
            return m_batches.empty() ? VK_NULL_HANDLE : m_timelineSemaphore;
        }

        [[nodiscard]] u64 GetWaitValue() const noexcept {
            return m_batches.empty() ? 0 : m_batches.back().value;
        }

        /// Batch and byte counters, reported by the diagnostics without extra queries.
        struct Statistics {
            u32 submittedBatches = 0;
            u32 outstandingBatches = 0;
            u64 stagedBytes = 0;
        };

        [[nodiscard]] Statistics GetStatistics() const noexcept;

    private:
        struct PendingCopy {
            VkBuffer source = VK_NULL_HANDLE;
            VkDeviceSize sourceOffset = 0;
            VkDeviceSize size = 0;
            VkBuffer destinationBuffer = VK_NULL_HANDLE;
            VkDeviceSize destinationOffset = 0;
            VkImage destinationImage = VK_NULL_HANDLE;
            u32 width = 0;
            u32 height = 0;
            bool texture = false;
        };

        /// A submitted transfer owns the staging buffer and its one-shot command buffer until its
        /// timeline value completes.
        struct Batch {
            std::unique_ptr<Buffer> staging;
            VkCommandBuffer commands = VK_NULL_HANDLE;
            u64 value = 0;
        };

        /// Reserves `size` bytes, copies `data` into them and returns the staging offset.
        VkDeviceSize append(const void* data, VkDeviceSize size);
        void grow(VkDeviceSize required);
        void releaseStaging();
        void barrier(VkCommandBuffer commands, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage,
                     VkBufferMemoryBarrier* bufferBarrier = nullptr, VkImageMemoryBarrier* imageBarrier = nullptr);

        Device* m_vulkanDevice;
        CommandBuffer* m_vulkanCommandBuffers;

        std::unique_ptr<Buffer> m_stagingBuffer;
        VkDeviceSize m_stagingCapacity = 0;
        VkDeviceSize m_stagingOffset = 0;
        double m_lastSubmitMs = 0.0;
        double m_lastWaitMs = 0.0;
        u64 m_stagedBytes = 0;
        u32 m_submittedBatches = 0;

        std::vector<PendingCopy> m_pendingCopies;
        std::vector<Batch> m_batches;

        VkSemaphore m_timelineSemaphore = VK_NULL_HANDLE;
        u64 m_timelineValue = 0;

        // functions
        PFN_vkCmdPipelineBarrier m_cmdPipelineBarrier = nullptr;
        PFN_vkCmdPipelineBarrier2 m_cmdPipelineBarrier2 = nullptr;
        PFN_vkCmdCopyBuffer m_cmdCopyBuffer = nullptr;
        PFN_vkCmdCopyBufferToImage m_cmdCopyBufferToImage = nullptr;
        PFN_vkCreateSemaphore m_createSemaphore = nullptr;
        PFN_vkDestroySemaphore m_destroySemaphore = nullptr;
        PFN_vkGetSemaphoreCounterValue m_getSemaphoreCounterValue = nullptr;
        PFN_vkWaitSemaphores m_waitSemaphores = nullptr;
    };
}
