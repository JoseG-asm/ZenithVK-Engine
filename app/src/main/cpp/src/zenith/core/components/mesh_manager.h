#pragma once

#include "core/engine.h"
#include "graphics/buffers/buffer_arena.h"

#include <limits>

// forward declaration
namespace ZenithVK::Graphics {
    struct Vertex;
    class Uploader;
}

namespace ZenithVK::Graphics {
    /**
     * Owns one mesh's slices of the shared vertex and index arenas.
     *
     * Vertices and indices are suballocated from device-local arenas instead of one dedicated
     * VkBuffer/VkDeviceMemory pair per mesh, so mesh count is limited by memory rather than by
     * maxMemoryAllocationCount. A mesh without index data keeps the non-indexed draw path; 16-bit
     * indices are used when the mesh fits, otherwise 32-bit indices.
     */
    class MeshManager {
    public:
        MeshManager(BufferArena& arena, Uploader& uploader, const std::vector<Vertex>& vertices,
                    const std::vector<u32>& indices = {});
        ~MeshManager();

        MeshManager(const MeshManager&) = delete;
        MeshManager& operator=(const MeshManager&) = delete;
        MeshManager(MeshManager&&) = delete;
        MeshManager& operator=(MeshManager&&) = delete;

        [[nodiscard]] const std::vector<Vertex>& GetVertexData() const {
            return m_vertexData;
        }

        [[nodiscard]] VkBuffer GetVertexBuffer() const { return m_vertexAllocation.buffer; }
        [[nodiscard]] VkDeviceSize GetVertexOffset() const { return m_vertexAllocation.offset; }
        [[nodiscard]] VkBuffer GetIndexBuffer() const { return m_indexAllocation.buffer; }
        [[nodiscard]] VkDeviceSize GetIndexOffset() const { return m_indexAllocation.offset; }
        [[nodiscard]] VkIndexType GetIndexType() const { return m_indexType; }
        [[nodiscard]] u32 GetIndexCount() const noexcept { return m_indexCount; }

    private:
        BufferArena* m_arena;

        // vertex/index buffers
        std::vector<Vertex> m_vertexData;
        BufferArena::Allocation m_vertexAllocation;
        BufferArena::Allocation m_indexAllocation;
        VkIndexType m_indexType = VK_INDEX_TYPE_UINT32;
        u32 m_indexCount = 0;
    };
}
