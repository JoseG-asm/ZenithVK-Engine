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

PFN_vkAllocateCommandBuffers allocateCommandBuffers = nullptr;
PFN_vkQueueSubmit queueSubmit = nullptr;
PFN_vkWaitForFences waitForFences = nullptr;
PFN_vkResetFences resetFences = nullptr;

auto beginCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkBeginCommandBuffer>("vkBeginCommandBuffer");
auto endCommandBuffer = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkEndCommandBuffer>("vkEndCommandBuffer");
auto cmdEndRenderPass = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdEndRenderPass>("vkCmdEndRenderPass");
auto freeCommandBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkFreeCommandBuffers>("vkFreeCommandBuffers");
auto createFence = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateFence>("vkCreateFence");
auto cmdBindVertexBuffers = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindVertexBuffers>("vkCmdBindVertexBuffers");
auto destroyFence = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyFence>("vkDestroyFence");
auto cmdBindDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCmdBindDescriptorSets>("vkCmdBindDescriptorSets");

ZenithVK::Graphics::CommandBuffer::CommandBuffer(ZenithVK::Graphics::Device *device)
        : m_vulkanDevice(device)  {
    allocateCommandBuffers = Driver::GetDriver().GetProcAddr<PFN_vkAllocateCommandBuffers>("vkAllocateCommandBuffers");
    queueSubmit = Driver::GetDriver().GetProcAddr<PFN_vkQueueSubmit>("vkQueueSubmit");
    waitForFences = Driver::GetDriver().GetProcAddr<PFN_vkWaitForFences>("vkWaitForFences");
    resetFences = Driver::GetDriver().GetProcAddr<PFN_vkResetFences>("vkResetFences");

    m_commandBufferAllocator = std::make_unique<CommandPool>(m_vulkanDevice);

    // create fence control
    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    createFence(device->GetDevice(), &fenceInfo, nullptr, &m_controlOperations);
}

ZenithVK::Graphics::CommandBuffer::~CommandBuffer() {
    destroyFence(m_vulkanDevice->GetDevice(), m_controlOperations, nullptr);

    // wait all operations on cmd buffers
    for (auto &cmd_buffer: m_commandBuffers) {
        freeCommandBuffers(m_vulkanDevice->GetDevice(), m_commandBufferAllocator->GetCommandPool(),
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
            allocateCommandBuffers(m_vulkanDevice->GetDevice(), &allocateInfo,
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

        beginCommandBuffer(m_commandBuffers[i], &beginInfo);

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
        cmdBindDescriptorSets(m_commandBuffers[i], VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->GetPipelineLayout(), 0, 1, &frameSet, 0, nullptr);

        // bind vertex data here
        VkBuffer vertexBuffers[] = { buffer->GetDeviceBuffer()->GetBuffer()};
        VkDeviceSize offsets[] = { 0 };
        cmdBindVertexBuffers(m_commandBuffers[i], 0, 1, vertexBuffers, offsets);

        cmdDraw(m_commandBuffers[i], (u32)vertices.size(), 1, 0, 0);
    }
}

void ZenithVK::Graphics::CommandBuffer::end(Swapchain* swapchain) {

    for (u32 i = 0; i < swapchain->GetSwapchainDetails().imageCount; ++i) {
        cmdEndRenderPass(m_commandBuffers[i]);
        endCommandBuffer(m_commandBuffers[i]);
    }
}

VkCommandBuffer ZenithVK::Graphics::CommandBuffer::beginSingleTimeCommands() {
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandPool = m_commandBufferAllocator->GetCommandPool();
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer commandBuffer;
    allocateCommandBuffers(m_vulkanDevice->GetDevice(), &allocInfo, &commandBuffer);

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    beginCommandBuffer(commandBuffer, &beginInfo);

    return commandBuffer;}

void ZenithVK::Graphics::CommandBuffer::endSingleTimeCommands(VkCommandBuffer commandBuffer) {
    endCommandBuffer(commandBuffer);

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;

    resetFences(m_vulkanDevice->GetDevice(), 1, &m_controlOperations);
    queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, m_controlOperations);
    waitForFences(m_vulkanDevice->GetDevice(), 1, &m_controlOperations, VK_TRUE, UINT64_MAX);

    // now we can free the buffer after operaton has completed
    freeCommandBuffers(m_vulkanDevice->GetDevice(), m_commandBufferAllocator->GetCommandPool(), 1, &commandBuffer);
}


