#include "renderable.h"

#include "transform.h"
#include "camera.h"
#include "mesh_manager.h"
#include "command_encoder.h"
#include "graphics/devices/device.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/buffers/buffer.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/pipelines/shader.h"
#include "graphics/textures/texture.h"
#include "graphics/textures/sampler2d.h"
#include "graphics/util.h"
#include "graphics/driver.h"

#include <utility>

// brute vertices data for now
std::vector<ZenithVK::Graphics::Vertex> vertices = {
        {{-0.5f, -0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
        {{0.5f,  -0.5f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f,  0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{0.5f,  0.5f,  0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
};

// The quad is two explicit triangles in counter-clockwise order. The pipeline assembles triangle
// lists, so the index sequence defines the surface; a four-vertex draw would submit one triangle.
std::vector<u32> quadIndices = {0, 1, 2, 2, 1, 3};

ZenithVK::Graphics::Renderable::Renderable(Pipeline *pipeline, DescriptorSet *sets,
                                           Swapchain *swapchain, Device *device,
                                           CommandBuffer *commandBuffer,
                                           const std::string &texturePath,
                                           const RendererConfig& config,
                                           BufferArena& meshArena) : m_vulkanDevice(device),
                                           m_config(config.requested) {
    // Recording moved to the scene, which batches every draw into one buffer per image.
    (void) pipeline;
    (void) commandBuffer;
    m_textureSampler = std::make_unique<Sampler2D>(device, m_config);
    m_objectTexture = std::make_unique<TextureLoader>(device, sets, m_textureSampler.get(), swapchain, texturePath);
    m_objectTransform = std::make_unique<Transform>();
    m_mesh = std::make_unique<MeshManager>(meshArena, swapchain->GetUploader(), vertices, quadIndices);
    m_objectCamera = std::make_unique<Camera>();
}


ZenithVK::Graphics::Renderable::~Renderable() = default;

void ZenithVK::Graphics::Renderable::setInvalidationCallback(std::function<void()> callback) {
    m_invalidateRecordings = std::move(callback);
}

void ZenithVK::Graphics::Renderable::SetTransform(std::unique_ptr<Transform> &&transform) {
    if (!transform) throw std::invalid_argument("A renderable requires a transform");
    // This ownership-changing API can be called outside Scene's slot tracking.
    if (!m_vulkanDevice->waitForSubmittedWork()) {
        throw std::runtime_error("Cannot replace a transform while GPU completion is unconfirmed");
    }
    if (m_invalidateRecordings) m_invalidateRecordings();
    m_objectTransform = std::move(transform);
}
