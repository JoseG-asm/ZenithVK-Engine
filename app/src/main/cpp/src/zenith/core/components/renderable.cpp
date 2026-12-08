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

ZenithVK::Graphics::Renderable::Renderable(Pipeline *pipeline, DescriptorSet *sets,
                                           Swapchain *swapchain, Device *device,
                                           CommandBuffer *commandBuffer,
                                           const std::string &texturePath,
                                           const RendererConfig& config) : m_vulkanDevice(device),
                                           m_config(config.requested) {
    // Recording moved to the scene, which batches every draw into one buffer per image.
    (void) pipeline;
    (void) commandBuffer;
    m_textureSampler = std::make_unique<Sampler2D>(device, m_config);
    m_objectTexture = std::make_unique<TextureLoader>(device, sets, m_textureSampler.get(), swapchain, texturePath);
    m_objectTransform = std::make_unique<Transform>(device, swapchain, sets);
    m_mesh = std::make_unique<MeshManager>(device, swapchain->GetUploader(), vertices);
    m_objectCamera = std::make_unique<Camera>(device, swapchain, sets);
}


ZenithVK::Graphics::Renderable::~Renderable() = default;

ZenithVK::Graphics::DrawResources ZenithVK::Graphics::Renderable::drawResources() const {
    return {*m_objectCamera, *m_objectTexture, *m_objectTransform, *m_mesh};
}

void ZenithVK::Graphics::Renderable::updateUniforms(u32 imageIndex) {
    m_objectCamera->GetUboCameraBuffer()->updateCameraBuffer(imageIndex, {1.0f, 2.0f, 2.0f});
    m_objectTransform->GetUboTransformBuffer()->updateTransformBuffer(imageIndex, m_objectTransform->getModelMatrix());
}

ZenithVK::Graphics::UniformBuffer* ZenithVK::Graphics::Renderable::GetCameraBuffer() {
    return m_objectCamera->GetUboCameraBuffer();
}

ZenithVK::Graphics::UniformBuffer* ZenithVK::Graphics::Renderable::GetTransformBuffer() {
    return m_objectTransform->GetUboTransformBuffer();
}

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
