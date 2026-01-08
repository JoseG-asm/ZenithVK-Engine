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
                                           const std::string &texturePath) : m_vulkanDevice(device),
                                                                             m_vulkanSwapchain(
                                                                                     swapchain),
                                                                             m_commandBuffers(
                                                                                     commandBuffer),
                                                                             m_staticObjectsPipeline(
                                                                                     pipeline),
                                                                             m_objectDescriptorSets(
                                                                                     sets) {
    // functions
    m_cmdBindVertexBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindVertexBuffers>(
            "vkCmdBindVertexBuffers");
    m_cmdBindDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindDescriptorSets>(
            "vkCmdBindDescriptorSets");
    m_cmdDraw = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdDraw>("vkCmdDraw");
    m_allocateCommandBuffers = Driver::GetDriver().GetProcAddr<PFN_vkAllocateCommandBuffers>(
            "vkAllocateCommandBuffers");
    m_beginCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkBeginCommandBuffer>(
            "vkBeginCommandBuffer");
    m_resetCommandBuffer = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkResetCommandBuffer>(
            "vkResetCommandBuffer");
    m_freeCommandBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkFreeCommandBuffers>(
            "vkFreeCommandBuffers");
    m_endCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkEndCommandBuffer>(
            "vkEndCommandBuffer");
    m_waitForFences = Driver::GetDriver().GetProcAddr<PFN_vkWaitForFences>("vkWaitForFences");
    m_resetFences = Driver::GetDriver().GetProcAddr<PFN_vkResetFences>("vkResetFences");

    // create texture
    m_textureSampler = std::make_unique<Sampler2D>(device);
    m_objectTexture = std::make_unique<TextureLoader>(m_vulkanDevice, sets, m_textureSampler.get(),
                                                      m_vulkanSwapchain, texturePath);

    // tranform matrix
    m_objectTransform = std::make_unique<Transform>(m_vulkanDevice, m_vulkanSwapchain, m_objectDescriptorSets);
    m_transformUboBuffer = m_objectTransform->GetUboTransformBuffer();

    // mesh
    m_mesh = std::make_unique<MeshManager>(m_vulkanDevice, m_commandBuffers, vertices);

    // ubo global mvp descriptor set for camera and texture sampler
    m_objectCamera = std::make_unique<Camera>(m_vulkanDevice, m_vulkanSwapchain, m_objectDescriptorSets);
    m_cameraUboBuffer = m_objectCamera->GetUboCameraBuffer();

    m_commandEncoder = std::make_unique<CommandEncoder>(m_mesh.get(), m_objectTexture.get(), m_staticObjectsPipeline, m_objectDescriptorSets, m_commandBuffers, m_vulkanSwapchain, m_vulkanDevice);
}


ZenithVK::Graphics::Renderable::~Renderable() {
    m_objectCamera.reset();
    m_objectTransform.reset();
    m_objectTexture.reset();
    m_commandEncoder.reset();
    m_mesh.reset();
}


void ZenithVK::Graphics::Renderable::recordCommands(u32 imageIndex) {
    m_commandEncoder->recordCommands(imageIndex);
}

void ZenithVK::Graphics::Renderable::update(u32 imageIndex) {
    //  m_objectDrawCommands[imageIndex]->dirty = true;
}

void ZenithVK::Graphics::Renderable::SetTransform(std::unique_ptr<Transform> &&transform) {
    m_objectTransform = std::move(transform);
}

VkCommandBuffer ZenithVK::Graphics::Renderable::GetSecondaryCommandBuffer(u32 imageIndex) {
    return m_commandEncoder->GetSecundaryCommandBuffer(imageIndex);
}
