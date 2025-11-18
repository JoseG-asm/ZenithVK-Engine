#include "renderable.h"

#include "transform.h"
#include "graphics/devices/device.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/buffers/buffer.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/pipelines/shader.h"
#include "graphics/textures/texture.h"
#include "graphics/util.h"
#include "graphics/driver.h"

// brute vertices data for now
std::vector<ZenithVK::Graphics::Vertex> vertices = {
        {{-0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
        {{0.5f,  -0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{0.5f,  0.5f,  0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
};

ZenithVK::Graphics::Renderable::Renderable(Pipeline* pipeline, DescriptorSet* sets, Swapchain* swapchain, Device *device, CommandBuffer *commandBuffer, const std::string &texturePath) : m_vulkanDevice(device), m_vulkanSwapchain(swapchain), m_commandBuffers(commandBuffer), m_staticObjectsPipeline(pipeline), m_objectDescriptorSets(sets) {
    // functions
    m_cmdBindVertexBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindVertexBuffers>("vkCmdBindVertexBuffers");
    m_cmdBindDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindDescriptorSets>("vkCmdBindDescriptorSets");
    m_cmdDraw = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdDraw>("vkCmdDraw");
    m_allocateCommandBuffers = Driver::GetDriver().GetProcAddr<PFN_vkAllocateCommandBuffers>("vkAllocateCommandBuffers");
    m_beginCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkBeginCommandBuffer>("vkBeginCommandBuffer");
    m_resetCommandBuffer = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkResetCommandBuffer>("vkResetCommandBuffer");
    m_freeCommandBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkFreeCommandBuffers>("vkFreeCommandBuffers");
    m_endCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkEndCommandBuffer>("vkEndCommandBuffer");
    m_cmdPushConstants = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdPushConstants>("vkCmdPushConstants");


    // create texture
    m_objectTexture = std::make_unique<TextureLoader>(m_vulkanDevice, m_vulkanSwapchain);
    m_objectTexture->load(texturePath);

    // tranform matrix
    m_objectTransform = std::make_unique<Transform>();

    // vertex buffer for vertices or mesh manager
    m_vertexBuffer = std::make_unique<VertexBuffer>(m_vulkanDevice, vertices);

    // allocate vertex buffer for vertices
    m_vertexBuffer->allocateBuffer();

    // copy data to final buffer!! where the gpu will access the vertices of buffer device local access
    m_vertexBuffer->copyStagingToDeviceBuffer(m_commandBuffers);

    // ubo global mvp descriptor set for camera and texture sampler
    m_globalCameraUbo = std::make_unique<Graphics::UniformBuffer>(m_vulkanDevice, m_vulkanSwapchain);
    m_globalCameraUbo->allocateBuffer();

    // create texture and camera sets with based global layout
    m_objectDescriptorSets->createDescriptorSets(m_globalCameraUbo.get(), m_objectTexture.get());

    // draw commands in a secondary command buffer

    VkCommandBuffer tmpCmd;
    VkCommandBufferAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
    alloc.commandPool = m_commandBuffers->GetAllocator();
    alloc.commandBufferCount = 1;

    m_allocateCommandBuffers(m_vulkanDevice->GetDevice(), &alloc, &tmpCmd);

    m_objectDrawCommands = std::make_unique<SecondaryCommandBuffer>();

    m_objectDrawCommands->commandBuffer = tmpCmd;
    m_objectDrawCommands->recorded = false;
    m_objectDrawCommands->dirty = false;

    // push data
    m_pushData = std::make_unique<PushTransformData>();
}


ZenithVK::Graphics::Renderable::~Renderable() {
    m_objectTexture.reset();
    m_vertexBuffer.reset();
    m_globalCameraUbo.reset();

    // free commands
    // wait all operations on cmd buffers
    m_freeCommandBuffers(m_vulkanDevice->GetDevice(), m_commandBuffers->GetAllocator(),1,&m_objectDrawCommands->commandBuffer);

}


void ZenithVK::Graphics::Renderable::recordCommands(u32 imageIndex) {
    // verify if command buffer already recorded

    // always record the secondary
    m_resetCommandBuffer(m_objectDrawCommands->commandBuffer, 0);
  //  m_objectDrawCommands->recorded = false;

   // if(m_objectDrawCommands->dirty) {

  //  }

   // if(m_objectDrawCommands->recorded) {
    //    return;
   // }

    VkCommandBufferInheritanceInfo inheritInfo{};
    inheritInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
    inheritInfo.renderPass = m_vulkanSwapchain->GetRenderPass();
    inheritInfo.subpass = 0;
    inheritInfo.framebuffer = m_vulkanSwapchain->GetFrameBuffer(imageIndex);
    inheritInfo.occlusionQueryEnable = VK_FALSE;
    inheritInfo.queryFlags = 0;
    inheritInfo.pipelineStatistics = 0;

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
    beginInfo.pInheritanceInfo = &inheritInfo;

    m_beginCommandBuffer(m_objectDrawCommands->commandBuffer, &beginInfo);

    m_staticObjectsPipeline->bind(m_objectDrawCommands->commandBuffer);

    m_pushData->model = m_objectTransform->getModelMatrix();
    m_cmdPushConstants(m_objectDrawCommands->commandBuffer,
                       m_staticObjectsPipeline->GetPipelineLayout(),
                       VK_SHADER_STAGE_VERTEX_BIT,
                       0,
                       sizeof(PushTransformData),
                       m_pushData.get());

    auto frameSet = m_objectDescriptorSets->GetDescriptorSet(imageIndex);
    m_cmdBindDescriptorSets(m_objectDrawCommands->commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_staticObjectsPipeline->GetPipelineLayout(), 0, 1, &frameSet, 0, nullptr);

    VkBuffer vertexBuffers[] = { m_vertexBuffer->GetDeviceBuffer()->GetBuffer()};
    VkDeviceSize offsets[] = { 0 };
    m_cmdBindVertexBuffers(m_objectDrawCommands->commandBuffer, 0, 1, vertexBuffers, offsets);
    m_cmdDraw(m_objectDrawCommands->commandBuffer, (u32)vertices.size(), 1, 0, 0);

    m_endCommandBuffer(m_objectDrawCommands->commandBuffer);
    // recorded state
    m_objectDrawCommands->recorded = true;
}

void ZenithVK::Graphics::Renderable::update(float deltaTime, u32 imageIndex) {
    m_globalCameraUbo->update(deltaTime, imageIndex, {1.0f, 1.0f, 2.0f});
}

void ZenithVK::Graphics::Renderable::rotate(glm::vec3 rotation) {
    m_objectTransform->rotate(rotation);

    m_objectDrawCommands->dirty = true;
}

void ZenithVK::Graphics::Renderable::setTransform(std::unique_ptr<Transform> transform) {
    m_objectTransform = std::move(transform);
}
