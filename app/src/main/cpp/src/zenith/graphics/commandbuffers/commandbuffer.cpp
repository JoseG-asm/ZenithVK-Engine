#include "commandbuffer.h"
#include "commandpool.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/pipelines/shader.h"
#include "graphics/descriptors/descriptorset.h"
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


    m_commandBufferAllocator = std::make_unique<CommandPool>(m_vulkanDevice);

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
    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandBufferCount = m_commandBuffers.size();
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandPool = m_commandBufferAllocator->GetCommandPool();

    Util::CHECK_VK_RESULT(
            m_allocateCommandBuffers(m_vulkanDevice->GetDevice(), &allocateInfo,
                                   m_commandBuffers.data()),
            "commandbuffers", []() {

            });
}

void
ZenithVK::Graphics::CommandBuffer::begin(Swapchain* swapchain, Pipeline* pipeline, DescriptorSet* descriptorSets, std::vector<Graphics::Vertex> vertices, VertexBuffer* buffer) {
    auto resetCommandPool = Driver::GetDriver().GetProcAddr<PFN_vkResetCommandPool>("vkResetCommandPool");
    auto cmdBeginRenderPass = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBeginRenderPass>(
            "vkCmdBeginRenderPass");
    auto cmdDraw = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdDraw>("vkCmdDraw");

    resetCommandPool(m_vulkanDevice->GetDevice(), m_commandBufferAllocator->GetCommandPool(), 0);

    for (u32 i = 0; i < swapchain->GetSwapchainDetails().imageCount; ++i) {
        VkCommandBufferBeginInfo beginInfo{};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;

        m_beginCommandBuffer(m_commandBuffers[i], &beginInfo);

        VkRenderPassBeginInfo renderPassBeginInfo{};
        renderPassBeginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassBeginInfo.renderPass = swapchain->GetRenderPass();
        renderPassBeginInfo.framebuffer = swapchain->GetFrameBuffer(i);
        renderPassBeginInfo.renderArea.offset = {0, 0};
        renderPassBeginInfo.renderArea.extent = swapchain->GetSwapchainDetails().extent;

        std::array<VkClearValue, 2> clearValues{};
        clearValues[0].color = {{0.0f, 0.0f, 0.0f, 1.0f}};
        clearValues[1].depthStencil = {1.0f, 0};

        renderPassBeginInfo.clearValueCount = static_cast<uint32_t>(clearValues.size());
        renderPassBeginInfo.pClearValues = clearValues.data();

        cmdBeginRenderPass(m_commandBuffers[i], &renderPassBeginInfo, VK_SUBPASS_CONTENTS_INLINE);

        pipeline->bind(m_commandBuffers[i]);

        // descriptor sets
        auto frameSet = descriptorSets->GetDescriptorSet(i);
        m_cmdBindDescriptorSets(m_commandBuffers[i], VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->GetPipelineLayout(), 0, 1, &frameSet, 0, nullptr);

        // bind vertex data here
        VkBuffer vertexBuffers[] = { buffer->GetDeviceBuffer()->GetBuffer()};
        VkDeviceSize offsets[] = { 0 };
        m_cmdBindVertexBuffers(m_commandBuffers[i], 0, 1, vertexBuffers, offsets);

        cmdDraw(m_commandBuffers[i], (u32)vertices.size(), 1, 0, 0);
    }
}

void ZenithVK::Graphics::CommandBuffer::end(Swapchain* swapchain) {

    for (u32 i = 0; i < swapchain->GetSwapchainDetails().imageCount; ++i) {
        m_cmdEndRenderPass(m_commandBuffers[i]);
        m_endCommandBuffer(m_commandBuffers[i]);
    }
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

    return commandBuffer;}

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


