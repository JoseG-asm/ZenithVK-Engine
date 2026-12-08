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
     * Batches resource uploads into one host-visible staging arena and one submission per flush.
     *
     * A scene that loads many textures and meshes used to allocate a dedicated staging buffer, record a
     * one-shot command buffer and wait on its fence once per resource. That cost grows with the asset
     * count and serializes the host against the GPU during loading. The uploader instead copies every
     * payload into a single growing staging buffer, records all transitions and copies into one
     * submission, and blocks only when the batch is flushed.
     *
     * Uploads are deferred: a staged texture keeps the TRANSFER_DST layout until flush() runs. Callers
     * must flush before the resource is sampled or read, and before the resource is destroyed.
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

        /// Copies buffer bytes into the staging arena and queues the copy plus the vertex-read barrier.
        void stageBuffer(VkBuffer destination, const void* data, VkDeviceSize size);

        /// Records every pending copy into one submission and waits for it. No-op without pending work.
        void flush();

        [[nodiscard]] bool hasPendingWork() const noexcept {
            return !m_pendingCopies.empty();
        }

    private:
        struct PendingCopy {
            VkBuffer source = VK_NULL_HANDLE;
            VkDeviceSize sourceOffset = 0;
            VkDeviceSize size = 0;
            VkBuffer destinationBuffer = VK_NULL_HANDLE;
            VkImage destinationImage = VK_NULL_HANDLE;
            u32 width = 0;
            u32 height = 0;
            bool texture = false;
        };

        /// Reserves `size` bytes, copies `data` into them and returns the staging offset.
        VkDeviceSize append(const void* data, VkDeviceSize size);
        void grow(VkDeviceSize required);

        Device* m_vulkanDevice;
        CommandBuffer* m_vulkanCommandBuffers;

        std::unique_ptr<Buffer> m_stagingBuffer;
        VkDeviceSize m_stagingCapacity = 0;
        VkDeviceSize m_stagingOffset = 0;

        std::vector<PendingCopy> m_pendingCopies;

        // functions
        PFN_vkCmdPipelineBarrier m_cmdPipelineBarrier = nullptr;
        PFN_vkCmdCopyBuffer m_cmdCopyBuffer = nullptr;
        PFN_vkCmdCopyBufferToImage m_cmdCopyBufferToImage = nullptr;
    };
}
