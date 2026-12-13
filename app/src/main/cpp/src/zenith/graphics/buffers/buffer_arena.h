#pragma once

#include "core/engine.h"

#include <memory>
#include <vector>

namespace ZenithVK::Graphics {
    class Buffer;
    class Device;
}

namespace ZenithVK::Graphics {
    /**
     * Chunked device/host buffer arena with first-fit suballocation and a free list per chunk.
     *
     * Meshes used to allocate one VkBuffer plus one dedicated VkDeviceMemory each, which turns
     * maxMemoryAllocationCount into a hard limit and fragments the heap with thousands of small
     * allocations. The arena keeps a small number of large buffers and hands out aligned ranges; a
     * freed range is returned to its chunk and merged with adjacent free ranges.
     *
     * The arena never rebinds a buffer: an allocation's chunk handle and offset stay valid until it is
     * freed or the arena is destroyed. Callers must ensure the GPU no longer reads an allocation before
     * calling free(), because the arena does not track submissions.
     */
    class BufferArena {
    public:
        struct Allocation {
            VkBuffer buffer = VK_NULL_HANDLE;
            VkDeviceSize offset = 0;
            VkDeviceSize size = 0;

            [[nodiscard]] bool IsValid() const noexcept { return buffer != VK_NULL_HANDLE && size > 0; }
        };

        BufferArena(Device* device, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties,
                    bool hostVisible, VkDeviceSize chunkSize);
        ~BufferArena();

        BufferArena(const BufferArena&) = delete;
        BufferArena& operator=(const BufferArena&) = delete;
        BufferArena(BufferArena&&) = delete;
        BufferArena& operator=(BufferArena&&) = delete;

        Allocation allocate(VkDeviceSize size, VkDeviceSize alignment);
        void free(const Allocation& allocation) noexcept;

        [[nodiscard]] u64 GetChunkCount() const noexcept { return m_chunks.size(); }
        [[nodiscard]] u64 GetAllocatedBytes() const noexcept { return m_allocatedBytes; }
        [[nodiscard]] u64 GetCapacityBytes() const noexcept { return m_capacityBytes; }

    private:
        struct Range {
            VkDeviceSize offset = 0;
            VkDeviceSize size = 0;
        };

        struct Chunk {
            std::unique_ptr<Buffer> buffer;
            VkDeviceSize capacity = 0;
            std::vector<Range> freeRanges;
            u32 index = 0;
        };

        void addChunk(VkDeviceSize minimumSize);
        static VkDeviceSize alignUp(VkDeviceSize value, VkDeviceSize alignment) noexcept;

        Device* m_vulkanDevice;
        VkBufferUsageFlags m_usage;
        VkMemoryPropertyFlags m_properties;
        bool m_hostVisible;
        VkDeviceSize m_chunkSize;
        std::vector<Chunk> m_chunks;
        u64 m_allocatedBytes = 0;
        u64 m_capacityBytes = 0;
    };
}
