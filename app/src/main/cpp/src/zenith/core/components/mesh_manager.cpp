#include "mesh_manager.h"

#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/devices/device.h"
#include "graphics/buffers/buffer.h"
#include "graphics/pipelines/shader.h"

ZenithVK::Graphics::MeshManager::MeshManager(Device* device, CommandBuffer* commandBuffers, const std::vector<Vertex> &vertices) : m_vulkanDevice(device), m_commandBuffers(commandBuffers), m_vertexData(vertices) {
    loadBruteVerticesData();
}

ZenithVK::Graphics::MeshManager::~MeshManager() {
    m_vertexBuffer.reset();
}

void ZenithVK::Graphics::MeshManager::loadBruteVerticesData() {
    m_vertexBuffer = std::make_unique<VertexBuffer>(m_vulkanDevice, m_vertexData);
    m_vertexBuffer->allocateBuffer();
    m_vertexBuffer->copyStagingToDeviceBuffer(m_commandBuffers);
}
