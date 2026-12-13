#include "buffer_arena.h"

#include "buffer.h"
#include "../devices/device.h"
#include "../util.h"

#include <algorithm>

namespace {
    constexpr u64 MIN_CHUNK_SIZE = 1ull * 1024 * 1024;
}

VkDeviceSize ZenithVK::Graphics::BufferArena::alignUp(VkDeviceSize value, VkDeviceSize alignment) noexcept {
    if (alignment <= 1) return value;
    return (value + alignment - 1) / alignment * alignment;
}

ZenithVK::Graphics::BufferArena::BufferArena(Device* device, VkBufferUsageFlags usage,
                                             VkMemoryPropertyFlags properties, bool hostVisible,
                                             VkDeviceSize chunkSize)
        : m_vulkanDevice(device), m_usage(usage), m_properties(properties), m_hostVisible(hostVisible),
          m_chunkSize(std::max<VkDeviceSize>(chunkSize, MIN_CHUNK_SIZE)) {
}

ZenithVK::Graphics::BufferArena::~BufferArena() {
    // Buffer destructors release the chunk allocations. Owners destroy GPU consumers first.
    m_chunks.clear();
}

void ZenithVK::Graphics::BufferArena::addChunk(VkDeviceSize minimumSize) {
    const VkDeviceSize capacity = std::max(m_chunkSize, alignUp(minimumSize, 256));
    Chunk chunk;
    chunk.buffer = std::make_unique<Buffer>(m_vulkanDevice);
    chunk.buffer->allocateBuffer(capacity, m_usage, m_properties, m_hostVisible);
    chunk.capacity = capacity;
    chunk.index = static_cast<u32>(m_chunks.size());
    chunk.freeRanges.push_back({0, capacity});
    m_capacityBytes += capacity;
    m_chunks.push_back(std::move(chunk));
}

ZenithVK::Graphics::BufferArena::Allocation ZenithVK::Graphics::BufferArena::allocate(
        VkDeviceSize size, VkDeviceSize alignment) {
    if (size == 0) return {};
    const VkDeviceSize alignedSize = alignUp(size, 4);
    for (Chunk& chunk : m_chunks) {
        for (size_t i = 0; i < chunk.freeRanges.size(); ++i) {
            Range& range = chunk.freeRanges[i];
            const VkDeviceSize offset = alignUp(range.offset, alignment);
            const VkDeviceSize padding = offset - range.offset;
            if (range.size < padding + alignedSize) continue;

            const VkDeviceSize tailOffset = offset + alignedSize;
            const VkDeviceSize tailSize = range.offset + range.size - tailOffset;
            if (padding > 0 && tailSize > 0) {
                range.size = padding;
                chunk.freeRanges.insert(chunk.freeRanges.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                                        {tailOffset, tailSize});
            } else if (tailSize > 0) {
                range = {tailOffset, tailSize};
            } else if (padding > 0) {
                range.size = padding;
            } else {
                chunk.freeRanges.erase(chunk.freeRanges.begin() + static_cast<std::ptrdiff_t>(i));
            }
            m_allocatedBytes += alignedSize;
            return {chunk.buffer->GetBuffer(), offset, alignedSize};
        }
    }

    addChunk(alignedSize);
    return allocate(size, alignment);
}

void ZenithVK::Graphics::BufferArena::free(const Allocation& allocation) noexcept {
    if (!allocation.IsValid()) return;
    const auto chunk = std::ranges::find_if(m_chunks, [&](const Chunk& candidate) {
        return candidate.buffer->GetBuffer() == allocation.buffer;
    });
    if (chunk == m_chunks.end()) return;
    m_allocatedBytes -= std::min<u64>(m_allocatedBytes, allocation.size);

    auto& ranges = chunk->freeRanges;
    ranges.push_back({allocation.offset, allocation.size});
    std::ranges::sort(ranges, {}, &Range::offset);
    // Coalesce adjacent ranges so a churn pattern cannot shred the free list into unusable holes.
    for (size_t i = 1; i < ranges.size();) {
        if (ranges[i - 1].offset + ranges[i - 1].size == ranges[i].offset) {
            ranges[i - 1].size += ranges[i].size;
            ranges.erase(ranges.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}
