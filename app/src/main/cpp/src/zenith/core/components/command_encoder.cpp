#include "command_encoder.h"

#include "mesh_manager.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/pipelines/shader.h"
#include "graphics/textures/texture.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/buffers/buffer.h"
#include "graphics/util.h"

ZenithVK::Graphics::Util::Log c_logger(ANDROID_LOG_ERROR, "ZenithVK Renderer");

ZenithVK::Graphics::CommandEncoder::CommandEncoder(MeshManager* mesh,
                                                   TextureLoader* textureLoader,
                                                   Pipeline *pipeline,
                                                   DescriptorSet *descriptorSet,
                                                   CommandBuffer *commandBuffers,
                                                   Swapchain *swapchain,
                                                   Device *device)
        : m_vulkanDevice(device),
          m_vulkanSwapchain(swapchain),
          m_commandBuffers(commandBuffers),
          m_objectPipeline(pipeline),
          m_objectMesh(mesh),
          m_objectDescriptorSets(descriptorSet),
          m_objectTexture(textureLoader) {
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

    // draw commands in a secondary command buffer
    m_objectDrawCommands.resize(m_vulkanSwapchain->GetSwapchainDetails().imageCount);
    m_secondaryCommandBuffers.resize(m_vulkanSwapchain->GetSwapchainDetails().imageCount);

    VkCommandBufferAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
    alloc.commandPool = m_commandBuffers->GetAllocator();
    alloc.commandBufferCount = m_secondaryCommandBuffers.size();

    m_allocateCommandBuffers(m_vulkanDevice->GetDevice(), &alloc, m_secondaryCommandBuffers.data());

    for (int i = 0; i < m_secondaryCommandBuffers.size(); ++i) {
        m_objectDrawCommands[i] = std::make_unique<SecondaryCommandBuffer>();
        m_objectDrawCommands[i]->commandBuffer = m_secondaryCommandBuffers[i];
        m_objectDrawCommands[i]->recorded = false;
        m_objectDrawCommands[i]->dirty = false;
    }
}

ZenithVK::Graphics::CommandEncoder::~CommandEncoder() {
    for (int i = 0; i < m_objectDrawCommands.size(); i++)
        m_freeCommandBuffers(m_vulkanDevice->GetDevice(), m_commandBuffers->GetAllocator(), 1,
                             &m_objectDrawCommands[i]->commandBuffer);
}

void ZenithVK::Graphics::CommandEncoder::recordCommands(u32 imageIndex) {
    if (m_objectDrawCommands[imageIndex]->dirty) {
        m_resetCommandBuffer(m_objectDrawCommands[imageIndex]->commandBuffer, 0);
        m_objectDrawCommands[imageIndex]->recorded = false;
    }

    if (m_objectDrawCommands[imageIndex]->recorded) {
        return;
    }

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

    m_beginCommandBuffer(m_objectDrawCommands[imageIndex]->commandBuffer, &beginInfo);

    m_objectPipeline->bind(m_objectDrawCommands[imageIndex]->commandBuffer);

    std::vector<VkDescriptorSet> sets;
    sets.reserve(3);

    sets.push_back(m_objectDescriptorSets->GetCameraDescriptorSet(imageIndex));
    sets.push_back(m_objectTexture->GetTextureDescriptorSet());
    sets.push_back(m_objectDescriptorSets->GetTransformDescriptorSet(imageIndex));

    m_cmdBindDescriptorSets(
            m_objectDrawCommands[imageIndex]->commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            m_objectPipeline->GetPipelineLayout(),
            0, sets.size(), sets.data(),
            0, nullptr
    );

    VkBuffer vertexBuffers[] = {m_objectMesh->GetVertexBuffer()->GetDeviceBuffer()->GetBuffer()};
    VkDeviceSize offsets[] = {0};
    m_cmdBindVertexBuffers(m_objectDrawCommands[imageIndex]->commandBuffer, 0, 1, vertexBuffers,
                               offsets);
    m_cmdDraw(m_objectDrawCommands[imageIndex]->commandBuffer, (u32) m_objectMesh->GetVertexData().size(), 1,0, 0);

    m_endCommandBuffer(m_objectDrawCommands[imageIndex]->commandBuffer);
    // recorded state
    m_objectDrawCommands[imageIndex]->recorded = true;
}

VkCommandBuffer ZenithVK::Graphics::CommandEncoder::GetSecundaryCommandBuffer(u32 index) {
    return m_objectDrawCommands[index]->commandBuffer;
}
