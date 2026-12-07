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

#include <algorithm>
#include <limits>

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

    Util::CHECK_VK_RESULT(m_createFence(device->GetDevice(), &fenceInfo, nullptr, &m_controlOperations),
                          "vkCreateFence (uploads)");
}

ZenithVK::Graphics::CommandBuffer::~CommandBuffer() {
    m_destroyFence(m_vulkanDevice->GetDevice(), m_controlOperations, nullptr);

    // Pool destruction frees all primary allocations, including incomplete setup.
    m_commandBufferAllocator.reset();
#if ZENITHVK_GPU_TIMING
    if (m_timestampPool) m_destroyQueryPool(m_vulkanDevice->GetDevice(), m_timestampPool, nullptr);
#endif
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
#if ZENITHVK_GPU_TIMING
    const u32 count = swapchain->GetSwapchainDetails().imageCount;
    if (m_vulkanDevice->GetTimestampValidBits() == 0 || count > std::numeric_limits<u32>::max() / 2) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "GPU timestamps unavailable for this graphics queue");
        return;
    }
    const auto createPool = m_vulkanDevice->GetDeviceFunction<PFN_vkCreateQueryPool>("vkCreateQueryPool");
    m_destroyQueryPool = m_vulkanDevice->GetDeviceFunction<PFN_vkDestroyQueryPool>("vkDestroyQueryPool");
    m_getQueryPoolResults = m_vulkanDevice->GetDeviceFunction<PFN_vkGetQueryPoolResults>("vkGetQueryPoolResults");
    m_cmdResetQueryPool = m_vulkanDevice->GetDeviceFunction<PFN_vkCmdResetQueryPool>("vkCmdResetQueryPool");
    m_cmdWriteTimestamp = m_vulkanDevice->GetDeviceFunction<PFN_vkCmdWriteTimestamp>("vkCmdWriteTimestamp");
    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = 2 * count;
    VkQueryPool pool = VK_NULL_HANDLE;
    const VkResult result = createPool(m_vulkanDevice->GetDevice(), &info, nullptr, &pool);
    if (result == VK_SUCCESS) m_timestampPool = pool;
    else Util::logVkResult(result, "vkCreateQueryPool (GPU timing disabled)");
#endif
}

void ZenithVK::Graphics::CommandBuffer::invalidatePrimaries() noexcept {
    for (auto& entry : m_commandBuffersManager) entry.dirty = entry.recorded;
}

void
ZenithVK::Graphics::CommandBuffer::begin(u32 imageIndex, const std::vector<VkCommandBuffer>& secondaryCommands, Swapchain* swapchain) {
#if ZENITHVK_GPU_TIMING
    // Timestamps must be written by every submission. The image's previous submission was
    // already retired in Scene before recording, so forcing a re-record here is safe.
    if (m_timestampPool) m_commandBuffersManager[imageIndex].dirty = true;
#endif
    if(m_commandBuffersManager[imageIndex].dirty) {
        Util::CHECK_VK_RESULT(m_resetCommandBuffer(m_commandBuffersManager[imageIndex].commandBuffer, 0), "vkResetCommandBuffer (primary)");
        m_commandBuffersManager[imageIndex].recorded = false;
        m_commandBuffersManager[imageIndex].dirty = false;
    }

    if(m_commandBuffersManager[imageIndex].recorded) {
        return;
    }

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;

    const VkCommandBuffer primary = m_commandBuffersManager[imageIndex].commandBuffer;
    Util::CHECK_VK_RESULT(m_beginCommandBuffer(primary, &beginInfo), "vkBeginCommandBuffer (primary)");
#if ZENITHVK_GPU_TIMING
    if (m_timestampPool) {
        m_cmdResetQueryPool(primary, m_timestampPool, 2 * imageIndex, 2);
        // The queue waits on the acquire semaphore at COLOR_ATTACHMENT_OUTPUT, so this start
        // timestamp excludes the acquire wait and measures the render-pass work.
        m_cmdWriteTimestamp(primary, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, m_timestampPool, 2 * imageIndex);
    }
#endif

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
    if (!secondaryCommands.empty()) {
        m_cmdExecuteCommands(primary, static_cast<u32>(secondaryCommands.size()), secondaryCommands.data());
    }

    // mark the command buffer recorded
}

void ZenithVK::Graphics::CommandBuffer::end(u32 imageIndex) {
    if(m_commandBuffersManager[imageIndex].recorded) {
        return;
    }

    m_cmdEndRenderPass(m_commandBuffersManager[imageIndex].commandBuffer);
#if ZENITHVK_GPU_TIMING
    if (m_timestampPool) {
        m_cmdWriteTimestamp(m_commandBuffersManager[imageIndex].commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            m_timestampPool, 2 * imageIndex + 1);
    }
#endif
    Util::CHECK_VK_RESULT(m_endCommandBuffer(m_commandBuffersManager[imageIndex].commandBuffer), "vkEndCommandBuffer (primary)");

    m_commandBuffersManager[imageIndex].recorded = true;
}

void ZenithVK::Graphics::CommandBuffer::collectGpuTime(u32 imageIndex) {
#if ZENITHVK_GPU_TIMING
    if (!m_timestampPool) return;
    u64 ticks[2]{};
    const VkResult result = m_getQueryPoolResults(m_vulkanDevice->GetDevice(), m_timestampPool,
            2 * imageIndex, 2, sizeof(ticks), ticks, sizeof(u64), VK_QUERY_RESULT_64_BIT);
    if (result != VK_SUCCESS) {
        Util::logVkResult(result, "vkGetQueryPoolResults (completed frame)");
        return;
    }
    const u32 bits = m_vulkanDevice->GetTimestampValidBits();
    const u64 mask = std::numeric_limits<u64>::max() >> (64 - bits);
    const u64 elapsed = (ticks[1] - ticks[0]) & mask;
    const double ms = static_cast<double>(elapsed) * m_vulkanDevice->GetProperties().limits.timestampPeriod / 1e6;
    m_gpuTimeSumMs += ms;
    m_gpuTimeMaxMs = std::max(m_gpuTimeMaxMs, ms);
    constexpr u32 SAMPLE_WINDOW = 120;
    if (++m_gpuSampleCount == SAMPLE_WINDOW) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "GPU render span (%u frames): mean=%.3f ms max=%.3f ms",
                            SAMPLE_WINDOW, m_gpuTimeSumMs / SAMPLE_WINDOW, m_gpuTimeMaxMs);
        m_gpuTimeSumMs = 0.0;
        m_gpuTimeMaxMs = 0.0;
        m_gpuSampleCount = 0;
    }
#endif
}

VkCommandBuffer ZenithVK::Graphics::CommandBuffer::beginSingleTimeCommands() {
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandPool = m_commandBufferAllocator->GetCommandPool();
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    const VkDevice device = m_vulkanDevice->GetDevice();
    Util::CHECK_VK_RESULT(m_allocateCommandBuffers(device, &allocInfo, &commandBuffer), "vkAllocateCommandBuffers (upload)");

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    const VkResult result = m_beginCommandBuffer(commandBuffer, &beginInfo);
    if (result != VK_SUCCESS) {
        m_freeCommandBuffers(device, m_buffersAllocator, 1, &commandBuffer);
        Util::CHECK_VK_RESULT(result, "vkBeginCommandBuffer (upload)");
    }

    return commandBuffer;
}

void ZenithVK::Graphics::CommandBuffer::endSingleTimeCommands(VkCommandBuffer commandBuffer) {
    const VkDevice device = m_vulkanDevice->GetDevice();
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;

    bool mayFree = true;
    try {
        Util::CHECK_VK_RESULT(m_endCommandBuffer(commandBuffer), "vkEndCommandBuffer (upload)");
        Util::CHECK_VK_RESULT(m_resetFences(device, 1, &m_controlOperations), "vkResetFences (upload)");
        Util::CHECK_VK_RESULT(m_queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, m_controlOperations),
                              "vkQueueSubmit (upload)");
        const VkResult wait = m_waitForFences(device, 1, &m_controlOperations, VK_TRUE, UINT64_MAX);
        if (wait != VK_SUCCESS && wait != VK_ERROR_DEVICE_LOST) {
            // An unsuccessful host wait cannot authorize unwinding the caller's staging allocation.
            if (!m_vulkanDevice->waitForSubmittedWork()) {
                mayFree = false;
                throw std::runtime_error("Upload completion could not be confirmed");
            }
        }
        Util::CHECK_VK_RESULT(wait, "vkWaitForFences (upload)");
    } catch (...) {
        // Keep the pool-owned handle alive when the queue operation may still read the upload.
        if (mayFree) m_freeCommandBuffers(device, m_buffersAllocator, 1, &commandBuffer);
        throw;
    }
    m_freeCommandBuffers(device, m_buffersAllocator, 1, &commandBuffer);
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

VkResult ZenithVK::Graphics::CommandBuffer::enqueueAcquireWait(VkSemaphore imageAvailable, VkFence completionFence) {
    if (!m_queueSubmit) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    constexpr VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &imageAvailable;
    submitInfo.pWaitDstStageMask = &waitStage;

    // The completion fence proves the acquired image semaphore was consumed before the slot
    // reuses it for another vkAcquireNextImageKHR.
    return m_queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, completionFence);
}

