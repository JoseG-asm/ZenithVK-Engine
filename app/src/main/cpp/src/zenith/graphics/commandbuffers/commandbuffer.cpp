#include "commandbuffer.h"
#include "commandpool.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/pipelines/shader.h"
#include "graphics/descriptors/descriptorset.h"
#include "core/components/transform.h"
#include "core/components/renderable.h"
#include "graphics/buffers/buffer.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::CommandBuffer::CommandBuffer(ZenithVK::Graphics::Device *device)
        : m_vulkanDevice(device)  {
    m_allocateCommandBuffers = Driver::GetDriver().GetProcAddr<PFN_vkAllocateCommandBuffers>("vkAllocateCommandBuffers");
    m_queueSubmit = Driver::GetDriver().GetProcAddr<PFN_vkQueueSubmit>("vkQueueSubmit");
    m_waitForFences = Driver::GetDriver().GetProcAddr<PFN_vkWaitForFences>("vkWaitForFences");
    m_resetFences = Driver::GetDriver().GetProcAddr<PFN_vkResetFences>("vkResetFences");
    m_beginCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkBeginCommandBuffer>("vkBeginCommandBuffer");
    m_endCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkEndCommandBuffer>("vkEndCommandBuffer");
    m_cmdEndRenderPass = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdEndRenderPass>("vkCmdEndRenderPass");
    m_freeCommandBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkFreeCommandBuffers>("vkFreeCommandBuffers");
    m_createFence = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateFence>("vkCreateFence");
    m_cmdBindVertexBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindVertexBuffers>("vkCmdBindVertexBuffers");
    m_destroyFence = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyFence>("vkDestroyFence");
    m_cmdBindDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindDescriptorSets>("vkCmdBindDescriptorSets");
    m_resetCommandPool = Driver::GetDriver().GetProcAddr<PFN_vkResetCommandPool>("vkResetCommandPool");
    m_cmdPushConstants = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdPushConstants>("vkCmdPushConstants");
    m_cmdBeginRenderPass = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBeginRenderPass>("vkCmdBeginRenderPass");
    m_cmdDraw = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdDraw>("vkCmdDraw");
    m_cmdExecuteCommands = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdExecuteCommands>("vkCmdExecuteCommands");
    m_resetCommandBuffer = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkResetCommandBuffer>("vkResetCommandBuffer");

    m_commandBufferAllocator = std::make_unique<CommandPool>(m_vulkanDevice);
    m_buffersAllocator = m_commandBufferAllocator->GetCommandPool();

    // create fence control
    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    m_createFence(device->GetDevice(), &fenceInfo, nullptr, &m_controlOperations);
}

ZenithVK::Graphics::CommandBuffer::~CommandBuffer() {
    m_destroyFence(m_vulkanDevice->GetDevice(), m_controlOperations, nullptr);

    // wait all operations on cmd buffers
    for (auto &cmd_buffer: m_commandBuffers) {
        m_freeCommandBuffers(m_vulkanDevice->GetDevice(), m_commandBufferAllocator->GetCommandPool(),
                           1,
                           &cmd_buffer);

    }

    m_commandBufferAllocator.reset();
}

void ZenithVK::Graphics::CommandBuffer::createCommandBuffers(Swapchain* swapchain) {
    m_commandBuffers.resize(swapchain->GetSwapchainDetails().imageCount);
    m_commandBuffersManager.resize(swapchain->GetSwapchainDetails().imageCount);

    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandBufferCount = m_commandBuffers.size();
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandPool = m_commandBufferAllocator->GetCommandPool();

    Util::CHECK_VK_RESULT(
            m_allocateCommandBuffers(m_vulkanDevice->GetDevice(), &allocateInfo,
                                   m_commandBuffers.data()),
             "vkAllocateCommandBuffers (primary)", []() {

            });

    // save the cbs
    for (int i = 0; i < m_commandBuffers.size(); i++) {
        m_commandBuffersManager[i] = {m_commandBuffers[i], false, false};
    }
}

void
ZenithVK::Graphics::CommandBuffer::begin(u32 imageIndex, const std::vector<VkCommandBuffer>& secondaryCommands, Swapchain* swapchain) {
    if(m_commandBuffersManager[imageIndex].dirty) {
        m_resetCommandBuffer(m_commandBuffersManager[imageIndex].commandBuffer, 0);
        m_commandBuffersManager[imageIndex].recorded = false;
    }

    if(m_commandBuffersManager[imageIndex].recorded) {
        return;
    }

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;

    m_beginCommandBuffer(m_commandBuffersManager[imageIndex].commandBuffer, &beginInfo);

    // begin renderpass to secondary commands
    VkRenderPassBeginInfo renderPassBeginInfo{};
    renderPassBeginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassBeginInfo.renderPass = swapchain->GetRenderPass();
    renderPassBeginInfo.framebuffer = swapchain->GetFrameBuffer(imageIndex);
    renderPassBeginInfo.renderArea.offset = {0, 0};
    renderPassBeginInfo.renderArea.extent = swapchain->GetSwapchainDetails().extent;

    std::array<VkClearValue, 2> clearValues{};
    clearValues[0].color = {{1.0f, 1.0f, 1.0f, 1.0f}};
    clearValues[1].depthStencil = {1.0f, 0};

    renderPassBeginInfo.clearValueCount = static_cast<uint32_t>(clearValues.size());
    renderPassBeginInfo.pClearValues = clearValues.data();

    m_cmdBeginRenderPass(m_commandBuffersManager[imageIndex].commandBuffer, &renderPassBeginInfo, VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS);

    // EXECUTE SECONDARY COMMANDS OF SCENE
    m_cmdExecuteCommands(m_commandBuffersManager[imageIndex].commandBuffer, secondaryCommands.size(), secondaryCommands.data());

    // mark the command buffer recorded
}

void ZenithVK::Graphics::CommandBuffer::end(u32 imageIndex) {
    if(m_commandBuffersManager[imageIndex].recorded) {
        return;
    }

    m_cmdEndRenderPass(m_commandBuffersManager[imageIndex].commandBuffer);
    m_endCommandBuffer(m_commandBuffersManager[imageIndex].commandBuffer);

    m_commandBuffersManager[imageIndex].recorded = true;
}

VkCommandBuffer ZenithVK::Graphics::CommandBuffer::beginSingleTimeCommands() {
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandPool = m_commandBufferAllocator->GetCommandPool();
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer commandBuffer;
    m_allocateCommandBuffers(m_vulkanDevice->GetDevice(), &allocInfo, &commandBuffer);

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    m_beginCommandBuffer(commandBuffer, &beginInfo);

    return commandBuffer;
}

void ZenithVK::Graphics::CommandBuffer::endSingleTimeCommands(VkCommandBuffer commandBuffer) {
    m_endCommandBuffer(commandBuffer);

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;

    m_resetFences(m_vulkanDevice->GetDevice(), 1, &m_controlOperations);
    m_queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, m_controlOperations);
    m_waitForFences(m_vulkanDevice->GetDevice(), 1, &m_controlOperations, VK_TRUE, UINT64_MAX);

    // now we can free the buffer after operation has completed
    m_freeCommandBuffers(m_vulkanDevice->GetDevice(), m_commandBufferAllocator->GetCommandPool(), 1, &commandBuffer);
}

VkResult ZenithVK::Graphics::CommandBuffer::submit(const VkCommandBuffer& commandBuffer,
                                                  const VkSemaphore& waitSemaphore,
                                                  const VkSemaphore& signalSemaphore, VkFence inFlightFence) {
    if (!m_queueSubmit) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    constexpr VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &waitSemaphore;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &signalSemaphore;

    return m_queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, inFlightFence);
}

VkResult ZenithVK::Graphics::CommandBuffer::enqueueAcquireWait(VkSemaphore imageAvailable) {
    if (!m_queueSubmit) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    constexpr VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &imageAvailable;
    submitInfo.pWaitDstStageMask = &waitStage;

    return m_queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, VK_NULL_HANDLE);
}

