#include "command_encoder.h"

#include "camera.h"
#include "mesh_manager.h"
#include "transform.h"
#include "graphics/buffers/buffer.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/devices/device.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/pipelines/shader.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/textures/texture.h"
#include "graphics/util.h"

#include <array>

ZenithVK::Graphics::CommandEncoder::CommandEncoder(Pipeline* pipeline, CommandBuffer* commands,
                                                   Swapchain* swapchain, Device* device)
        : m_vulkanDevice(device), m_vulkanSwapchain(swapchain), m_commandBuffers(commands), m_objectPipeline(pipeline) {
    m_cmdBindVertexBuffers = device->GetDeviceFunction<PFN_vkCmdBindVertexBuffers>("vkCmdBindVertexBuffers");
    m_cmdBindDescriptorSets = device->GetDeviceFunction<PFN_vkCmdBindDescriptorSets>("vkCmdBindDescriptorSets");
    m_cmdDraw = device->GetDeviceFunction<PFN_vkCmdDraw>("vkCmdDraw");
    m_allocateCommandBuffers = device->GetDeviceFunction<PFN_vkAllocateCommandBuffers>("vkAllocateCommandBuffers");
    m_freeCommandBuffers = device->GetDeviceFunction<PFN_vkFreeCommandBuffers>("vkFreeCommandBuffers");
    m_resetCommandBuffer = device->GetDeviceFunction<PFN_vkResetCommandBuffer>("vkResetCommandBuffer");
    m_beginCommandBuffer = device->GetDeviceFunction<PFN_vkBeginCommandBuffer>("vkBeginCommandBuffer");
    m_endCommandBuffer = device->GetDeviceFunction<PFN_vkEndCommandBuffer>("vkEndCommandBuffer");

    const u32 count = swapchain->GetSwapchainDetails().imageCount;
    m_objectDrawCommands.resize(count);
    m_secondaryCommandBuffers.resize(count);
    VkCommandBufferAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
    alloc.commandPool = commands->GetAllocator();
    alloc.commandBufferCount = count;
    Util::CHECK_VK_RESULT(m_allocateCommandBuffers(device->GetDevice(), &alloc, m_secondaryCommandBuffers.data()),
                          "vkAllocateCommandBuffers (secondary)");
    for (u32 i = 0; i < count; ++i) m_objectDrawCommands[i].commandBuffer = m_secondaryCommandBuffers[i];
}

ZenithVK::Graphics::CommandEncoder::~CommandEncoder() {
    m_freeCommandBuffers(m_vulkanDevice->GetDevice(), m_commandBuffers->GetAllocator(),
                         static_cast<u32>(m_secondaryCommandBuffers.size()), m_secondaryCommandBuffers.data());
}

void ZenithVK::Graphics::CommandEncoder::invalidate() noexcept {
    for (auto& entry : m_objectDrawCommands) entry.dirty = entry.recorded;
    m_commandBuffers->invalidatePrimaries();
}

VkCommandBuffer ZenithVK::Graphics::CommandEncoder::prepareDraw(u32 imageIndex, const DrawResources& draw) {
    draw.camera.GetUboCameraBuffer()->updateCameraBuffer(imageIndex, {1.0f, 2.0f, 2.0f});
    draw.transform.GetUboTransformBuffer()->updateTransformBuffer(imageIndex, draw.transform.getModelMatrix());
    recordCommands(imageIndex, draw);
    return m_secondaryCommandBuffers[imageIndex];
}

void ZenithVK::Graphics::CommandEncoder::recordCommands(u32 imageIndex, const DrawResources& draw) {
    auto& entry = m_objectDrawCommands[imageIndex];
    const VkCommandBuffer commands = entry.commandBuffer;
    if (entry.dirty) {
        Util::CHECK_VK_RESULT(m_resetCommandBuffer(commands, 0), "vkResetCommandBuffer (secondary)");
        entry.dirty = false;
        entry.recorded = false;
    }
    if (entry.recorded) return;

    VkCommandBufferInheritanceInfo inheritInfo{};
    inheritInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
    inheritInfo.renderPass = m_vulkanSwapchain->GetRenderPass();
    inheritInfo.subpass = 0;
    inheritInfo.framebuffer = m_vulkanSwapchain->GetFrameBuffer(imageIndex);
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
    beginInfo.pInheritanceInfo = &inheritInfo;
    Util::CHECK_VK_RESULT(m_beginCommandBuffer(commands, &beginInfo), "vkBeginCommandBuffer (secondary)");

    m_objectPipeline->bind(commands);
    const std::array sets{draw.camera.GetDescriptorSet(imageIndex), draw.texture.GetTextureDescriptorSet(),
                          draw.transform.GetDescriptorSet(imageIndex)};
    m_cmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_objectPipeline->GetPipelineLayout(),
                            0, sets.size(), sets.data(), 0, nullptr);
    const VkBuffer buffer = draw.mesh.GetVertexBuffer()->GetDeviceBuffer()->GetBuffer();
    constexpr VkDeviceSize OFFSET = 0;
    m_cmdBindVertexBuffers(commands, 0, 1, &buffer, &OFFSET);
    m_cmdDraw(commands, static_cast<u32>(draw.mesh.GetVertexData().size()), 1, 0, 0);
    Util::CHECK_VK_RESULT(m_endCommandBuffer(commands), "vkEndCommandBuffer (secondary)");
    entry.recorded = true;
}

VkCommandBuffer ZenithVK::Graphics::CommandEncoder::GetSecundaryCommandBuffer(u32 index) {
    return m_secondaryCommandBuffers[index];
}
