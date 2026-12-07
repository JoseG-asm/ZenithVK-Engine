#pragma once

#include "core/engine.h"

// forward declaration
namespace ZenithVK::Graphics {
    class VertexBuffer;
    struct Vertex;
    class Device;
    class CommandBuffer;
}

namespace ZenithVK::Graphics {
    class MeshManager {
    public:
        MeshManager(Device* device, CommandBuffer* commandBuffers, const std::vector<Vertex>& vertices);
        ~MeshManager();

        VertexBuffer* GetVertexBuffer() {
            return m_vertexBuffer.get();
        }

        const std::vector<Vertex>& GetVertexData() const {
            return m_vertexData;
        }

    private:
        // vertex/index buffers
        std::vector<Vertex> m_vertexData;
        std::unique_ptr<VertexBuffer> m_vertexBuffer;
    };
}
