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
                                           const std::string &texturePath) : m_vulkanDevice(device) {
    m_textureSampler = std::make_unique<Sampler2D>(device);
    m_objectTexture = std::make_unique<TextureLoader>(device, sets, m_textureSampler.get(), swapchain, texturePath);
    m_objectTransform = std::make_unique<Transform>(device, swapchain, sets);
    m_mesh = std::make_unique<MeshManager>(device, commandBuffer, vertices);
    m_objectCamera = std::make_unique<Camera>(device, swapchain, sets);
    m_commandEncoder = std::make_unique<CommandEncoder>(pipeline, commandBuffer, swapchain, device);
}


ZenithVK::Graphics::Renderable::~Renderable() = default;

ZenithVK::Graphics::DrawResources ZenithVK::Graphics::Renderable::drawResources() const {
    return {*m_objectCamera, *m_objectTexture, *m_objectTransform, *m_mesh};
}

VkCommandBuffer ZenithVK::Graphics::Renderable::prepareDraw(u32 imageIndex) {
    return m_commandEncoder->prepareDraw(imageIndex, drawResources());
}

ZenithVK::Graphics::UniformBuffer* ZenithVK::Graphics::Renderable::GetCameraBuffer() {
    return m_objectCamera->GetUboCameraBuffer();
}

ZenithVK::Graphics::UniformBuffer* ZenithVK::Graphics::Renderable::GetTransformBuffer() {
    return m_objectTransform->GetUboTransformBuffer();
}

void ZenithVK::Graphics::Renderable::recordCommands(u32 imageIndex) {
    m_commandEncoder->recordCommands(imageIndex, drawResources());
}

void ZenithVK::Graphics::Renderable::update(u32 imageIndex) {
    m_commandEncoder->invalidate();
}

void ZenithVK::Graphics::Renderable::SetTransform(std::unique_ptr<Transform> &&transform) {
    if (!transform) throw std::invalid_argument("A renderable requires a transform");
    // This ownership-changing API can be called outside Scene's slot tracking.
    if (!m_vulkanDevice->waitForSubmittedWork()) {
        throw std::runtime_error("Cannot replace a transform while GPU completion is unconfirmed");
    }
    m_commandEncoder->invalidate();
    m_objectTransform = std::move(transform);
}

VkCommandBuffer ZenithVK::Graphics::Renderable::GetSecondaryCommandBuffer(u32 imageIndex) {
    return m_commandEncoder->GetSecundaryCommandBuffer(imageIndex);
}
