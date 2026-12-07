#include "mesh_manager.h"

#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/devices/device.h"
#include "graphics/buffers/buffer.h"
#include "graphics/pipelines/shader.h"

#include <limits>

ZenithVK::Graphics::MeshManager::MeshManager(Device* device, CommandBuffer* commandBuffers,
                                            const std::vector<Vertex>& vertices) : m_vertexData(vertices) {
    if (m_vertexData.empty() || m_vertexData.size() > std::numeric_limits<u32>::max()) {
        throw std::invalid_argument("Mesh needs a nonzero vertex count representable by vkCmdDraw");
    }
    m_vertexBuffer = std::make_unique<VertexBuffer>(device, m_vertexData);
    m_vertexBuffer->allocateBuffer();
    m_vertexBuffer->copyStagingToDeviceBuffer(commandBuffers);
}

ZenithVK::Graphics::MeshManager::~MeshManager() = default;
