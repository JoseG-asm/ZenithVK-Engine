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

        std::vector<Vertex>& GetVertexData() {
            return m_vertexData;
        }

    private:
        // contexts
        Device* m_vulkanDevice;
        CommandBuffer* m_commandBuffers;

        void loadBruteVerticesData();
        // vertex/index buffers
        std::unique_ptr<VertexBuffer> m_vertexBuffer;
        std::vector<Vertex> m_vertexData;
    };
}
