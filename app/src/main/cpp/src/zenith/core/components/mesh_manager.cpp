#include "mesh_manager.h"

#include "graphics/buffers/buffer_arena.h"
#include "graphics/pipelines/shader.h"
#include "graphics/uploads/uploader.h"

#include <algorithm>
#include <limits>

namespace {
    constexpr u64 VERTEX_ALIGNMENT = 16;
    constexpr u64 INDEX_ALIGNMENT = 4;
}

ZenithVK::Graphics::MeshManager::MeshManager(BufferArena& arena, Uploader& uploader,
                                             const std::vector<Vertex>& vertices,
                                             const std::vector<u32>& indices)
        : m_arena(&arena), m_vertexData(vertices) {
    if (m_vertexData.empty() || m_vertexData.size() > std::numeric_limits<u32>::max()) {
        throw std::invalid_argument("Mesh needs a nonzero vertex count representable by vkCmdDraw");
    }
    const VkDeviceSize vertexBytes = static_cast<VkDeviceSize>(sizeof(Vertex)) * m_vertexData.size();
    m_vertexAllocation = arena.allocate(vertexBytes, VERTEX_ALIGNMENT);
    if (!m_vertexAllocation.IsValid()) throw std::runtime_error("Vertex arena allocation failed");

    try {
        if (!indices.empty()) {
            if (indices.size() > std::numeric_limits<u32>::max()) {
                throw std::invalid_argument("Mesh index count exceeds 32-bit indices");
            }
            // 16-bit indices halve the index bandwidth whenever the mesh fits; larger meshes keep u32.
            const u32 maxIndex = *std::ranges::max_element(indices);
            m_indexType = (maxIndex <= std::numeric_limits<uint16_t>::max() &&
                           m_vertexData.size() <= (1u << 16))
                          ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
            const VkDeviceSize indexStride = m_indexType == VK_INDEX_TYPE_UINT16 ? sizeof(uint16_t) : sizeof(u32);
            const VkDeviceSize indexBytes = indexStride * indices.size();
            m_indexCount = static_cast<u32>(indices.size());
            m_indexAllocation = arena.allocate(indexBytes, INDEX_ALIGNMENT);
            if (!m_indexAllocation.IsValid()) throw std::runtime_error("Index arena allocation failed");

            if (m_indexType == VK_INDEX_TYPE_UINT16) {
                std::vector<uint16_t> narrowed(indices.begin(), indices.end());
                uploader.stageBuffer(m_indexAllocation.buffer, m_indexAllocation.offset, narrowed.data(), indexBytes);
            } else {
                uploader.stageBuffer(m_indexAllocation.buffer, m_indexAllocation.offset, indices.data(), indexBytes);
            }
        }
        uploader.stageBuffer(m_vertexAllocation.buffer, m_vertexAllocation.offset,
                             m_vertexData.data(), vertexBytes);
    } catch (...) {
        // The arena slices are handed back immediately; no GPU work references them yet.
        if (m_indexAllocation.IsValid()) arena.free(m_indexAllocation);
        arena.free(m_vertexAllocation);
        throw;
    }
}

ZenithVK::Graphics::MeshManager::~MeshManager() {
    // The owner waits for submitted work before destroying meshes, so the slices are safe to release.
    if (m_arena == nullptr) return;
    if (m_indexAllocation.IsValid()) m_arena->free(m_indexAllocation);
    m_arena->free(m_vertexAllocation);
}
