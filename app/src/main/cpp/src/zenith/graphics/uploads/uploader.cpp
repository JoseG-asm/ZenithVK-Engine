#include "uploader.h"

#include "graphics/buffers/buffer.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/devices/device.h"
#include "core/types.h"
#include "graphics/driver.h"
#include "graphics/util.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace {
    // Buffer image copies require a four-byte aligned source offset; texels of every uploaded format are
    // at least that wide, so aligning each reservation to four bytes keeps the arena compact.
    constexpr u64 OFFSET_ALIGNMENT = 4;

    // A batch stops growing here and is flushed instead. Bounding the arena keeps the peak host memory
    // proportional to one chunk of assets instead of the whole asset set.
    constexpr u64 STAGING_GROWTH_LIMIT = 64ull * 1024 * 1024;

    u64 alignOffset(u64 value) {
        return (value + OFFSET_ALIGNMENT - 1) & ~(OFFSET_ALIGNMENT - 1);
    }
}

ZenithVK::Graphics::Uploader::Uploader(Device* device, CommandBuffer* commandBuffers)
        : m_vulkanDevice(device), m_vulkanCommandBuffers(commandBuffers) {
    if (m_vulkanDevice == nullptr || m_vulkanCommandBuffers == nullptr) {
        throw std::invalid_argument("uploader requires a device and a command buffer owner");
    }
    m_cmdPipelineBarrier = Driver::GetDriver().GetProcAddr<PFN_vkCmdPipelineBarrier>("vkCmdPipelineBarrier");
    // vkCmdPipelineBarrier2 may only be called when the feature was enabled at device creation.
    m_cmdPipelineBarrier2 = m_vulkanDevice->HasSynchronization2()
            ? Driver::GetDriver().GetProcAddr<PFN_vkCmdPipelineBarrier2>("vkCmdPipelineBarrier2")
            : nullptr;
    m_cmdCopyBuffer = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");
    m_cmdCopyBufferToImage = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBufferToImage>("vkCmdCopyBufferToImage");
    if (!m_cmdPipelineBarrier || !m_cmdCopyBuffer || !m_cmdCopyBufferToImage) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Resolve uploader functions", []() {});
    }

    if (m_vulkanDevice->HasTimelineSemaphores()) {
        try {
            m_createSemaphore = m_vulkanDevice->GetDeviceFunction<PFN_vkCreateSemaphore>("vkCreateSemaphore");
            m_destroySemaphore = m_vulkanDevice->GetDeviceFunction<PFN_vkDestroySemaphore>("vkDestroySemaphore");
            m_getSemaphoreCounterValue =
                    m_vulkanDevice->GetDeviceFunction<PFN_vkGetSemaphoreCounterValue>("vkGetSemaphoreCounterValue");
            m_waitSemaphores = m_vulkanDevice->GetDeviceFunction<PFN_vkWaitSemaphores>("vkWaitSemaphores");

            VkSemaphoreTypeCreateInfo typeInfo{};
            typeInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
            typeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
            typeInfo.initialValue = 0;
            VkSemaphoreCreateInfo semaphoreInfo{};
            semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            semaphoreInfo.pNext = &typeInfo;
            Util::CHECK_VK_RESULT(m_createSemaphore(m_vulkanDevice->GetDevice(), &semaphoreInfo, nullptr,
                                                   &m_timelineSemaphore),
                                  "vkCreateSemaphore (upload timeline)", []() {});
        } catch (const std::exception& error) {
            // Timeline semaphores are optional: without them the uploader keeps the synchronous path.
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Asynchronous uploads unavailable: %s", error.what());
            m_timelineSemaphore = VK_NULL_HANDLE;
        }
    }
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Upload batches: asynchronous=%u synchronization2=%u",
                        m_timelineSemaphore != VK_NULL_HANDLE ? 1u : 0u,
                        m_cmdPipelineBarrier2 != nullptr ? 1u : 0u);
}

ZenithVK::Graphics::Uploader::~Uploader() {
    // The staging arena and the destination resources must outlive every submitted transfer. This is
    // the only blocking path and it runs during teardown, never on the frame hot path.
    try {
        waitForCompletion();
    } catch (...) {
        // A device that can no longer report completion cannot free GPU objects; leak deliberately.
        return;
    }
    if (m_timelineSemaphore != VK_NULL_HANDLE && m_destroySemaphore) {
        m_destroySemaphore(m_vulkanDevice->GetDevice(), m_timelineSemaphore, nullptr);
        m_timelineSemaphore = VK_NULL_HANDLE;
    }
}

void ZenithVK::Graphics::Uploader::stageTexture(VkImage image, const void* pixels, VkDeviceSize size,
                                                u32 width, u32 height) {
    if (image == VK_NULL_HANDLE || pixels == nullptr || size == 0 || width == 0 || height == 0) {
        throw std::invalid_argument("texture upload requires an image, pixels and a nonzero extent");
    }

    PendingCopy copy{};
    copy.texture = true;
    copy.sourceOffset = append(pixels, size);
    copy.source = m_stagingBuffer->GetBuffer();
    copy.size = size;
    copy.destinationImage = image;
    copy.width = width;
    copy.height = height;
    m_pendingCopies.push_back(copy);
}

void ZenithVK::Graphics::Uploader::stageBuffer(VkBuffer destination, VkDeviceSize destinationOffset,
                                              const void* data, VkDeviceSize size) {
    if (destination == VK_NULL_HANDLE || data == nullptr || size == 0) {
        throw std::invalid_argument("buffer upload requires a destination, data and a nonzero size");
    }

    PendingCopy copy{};
    copy.texture = false;
    copy.sourceOffset = append(data, size);
    copy.source = m_stagingBuffer->GetBuffer();
    copy.size = size;
    copy.destinationBuffer = destination;
    copy.destinationOffset = destinationOffset;
    m_pendingCopies.push_back(copy);
}

void ZenithVK::Graphics::Uploader::barrier(VkCommandBuffer commands, VkPipelineStageFlags srcStage,
                                           VkPipelineStageFlags dstStage, VkBufferMemoryBarrier* bufferBarrier,
                                           VkImageMemoryBarrier* imageBarrier) {
    if (m_cmdPipelineBarrier2 != nullptr && imageBarrier != nullptr) {
        VkImageMemoryBarrier2 barrier2{};
        barrier2.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        barrier2.srcStageMask = srcStage;
        barrier2.srcAccessMask = imageBarrier->srcAccessMask;
        barrier2.dstStageMask = dstStage;
        barrier2.dstAccessMask = imageBarrier->dstAccessMask;
        barrier2.oldLayout = imageBarrier->oldLayout;
        barrier2.newLayout = imageBarrier->newLayout;
        barrier2.srcQueueFamilyIndex = imageBarrier->srcQueueFamilyIndex;
        barrier2.dstQueueFamilyIndex = imageBarrier->dstQueueFamilyIndex;
        barrier2.image = imageBarrier->image;
        barrier2.subresourceRange = imageBarrier->subresourceRange;
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier2;
        m_cmdPipelineBarrier2(commands, &dependency);
        return;
    }
    if (m_cmdPipelineBarrier2 != nullptr && bufferBarrier != nullptr) {
        VkBufferMemoryBarrier2 barrier2{};
        barrier2.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
        barrier2.srcStageMask = srcStage;
        barrier2.srcAccessMask = bufferBarrier->srcAccessMask;
        barrier2.dstStageMask = dstStage;
        barrier2.dstAccessMask = bufferBarrier->dstAccessMask;
        barrier2.srcQueueFamilyIndex = bufferBarrier->srcQueueFamilyIndex;
        barrier2.dstQueueFamilyIndex = bufferBarrier->dstQueueFamilyIndex;
        barrier2.buffer = bufferBarrier->buffer;
        barrier2.offset = bufferBarrier->offset;
        barrier2.size = bufferBarrier->size;
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.bufferMemoryBarrierCount = 1;
        dependency.pBufferMemoryBarriers = &barrier2;
        m_cmdPipelineBarrier2(commands, &dependency);
        return;
    }
    m_cmdPipelineBarrier(commands, srcStage, dstStage, 0, 0, nullptr,
                         bufferBarrier != nullptr ? 1u : 0u, bufferBarrier,
                         imageBarrier != nullptr ? 1u : 0u, imageBarrier);
}

void ZenithVK::Graphics::Uploader::flush() {
    if (m_pendingCopies.empty()) {
        return;
    }

    const VkCommandBuffer commands = m_vulkanCommandBuffers->beginSingleTimeCommands();
    for (const PendingCopy& copy : m_pendingCopies) {
        if (copy.texture) {
            // The image is created UNDEFINED and stays in TRANSFER_DST until this batch completes.
            VkImageMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.image = copy.destinationImage;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            this->barrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          nullptr, &barrier);

            VkBufferImageCopy region{};
            region.bufferOffset = copy.sourceOffset;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageExtent = {copy.width, copy.height, 1};
            m_cmdCopyBufferToImage(commands, copy.source, copy.destinationImage,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            this->barrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                          nullptr, &barrier);
            continue;
        }

        // WAR: the arena reuses slices whose previous owners retired, but this copy is a separate batch
        // that may still overlap draws of an earlier frame reading the same buffer. Order the write after
        // those vertex/index reads for the exact range being overwritten; ALL_COMMANDS is the stage that
        // covers both attribute and index fetch under legacy and synchronization2. This is an execution
        // dependency inside the upload batch, not a host or device wait.
        VkBufferMemoryBarrier warBarrier{};
        warBarrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        warBarrier.srcAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        warBarrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        warBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        warBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        warBarrier.buffer = copy.destinationBuffer;
        warBarrier.offset = copy.destinationOffset;
        warBarrier.size = copy.size;
        this->barrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                      &warBarrier, nullptr);

        VkBufferCopy region{};
        region.srcOffset = copy.sourceOffset;
        region.dstOffset = copy.destinationOffset;
        region.size = copy.size;
        m_cmdCopyBuffer(commands, copy.source, copy.destinationBuffer, 1, &region);

        VkBufferMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.buffer = copy.destinationBuffer;
        barrier.offset = 0;
        barrier.size = VK_WHOLE_SIZE;
        this->barrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                      &barrier, nullptr);
    }

    m_pendingCopies.clear();

    if (m_timelineSemaphore == VK_NULL_HANDLE) {
        // Fallback: the one-shot path ends, submits and waits before returning, so the arena is reusable.
        m_vulkanCommandBuffers->endSingleTimeCommands(commands, &m_lastSubmitMs, &m_lastWaitMs);
        releaseStaging();
        return;
    }

    const auto endCommandBuffer =
            m_vulkanDevice->GetDeviceFunction<PFN_vkEndCommandBuffer>("vkEndCommandBuffer");
    const auto queueSubmit = m_vulkanDevice->GetDeviceFunction<PFN_vkQueueSubmit>("vkQueueSubmit");
    Util::CHECK_VK_RESULT(endCommandBuffer(commands), "vkEndCommandBuffer (upload batch)");

    const u64 value = ++m_timelineValue;
    VkTimelineSemaphoreSubmitInfo timelineInfo{};
    timelineInfo.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
    timelineInfo.signalSemaphoreValueCount = 1;
    timelineInfo.pSignalSemaphoreValues = &value;

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commands;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &m_timelineSemaphore;
    submitInfo.pNext = &timelineInfo;
    Util::CHECK_VK_RESULT(queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, VK_NULL_HANDLE),
                          "vkQueueSubmit (upload batch)");

    ++m_submittedBatches;
    m_batches.push_back({std::move(m_stagingBuffer), commands, value});
    m_stagingCapacity = 0;
    m_stagingOffset = 0;
}

void ZenithVK::Graphics::Uploader::retire() {
    if (m_batches.empty()) {
        return;
    }
    if (m_timelineSemaphore == VK_NULL_HANDLE) {
        // Without timeline semaphores flush() already waited; nothing can remain outstanding.
        m_batches.clear();
        return;
    }
    u64 completed = 0;
    if (m_getSemaphoreCounterValue(m_vulkanDevice->GetDevice(), m_timelineSemaphore, &completed) != VK_SUCCESS) {
        return;
    }
    std::size_t retired = 0;
    while (retired < m_batches.size() && m_batches[retired].value <= completed) {
        m_vulkanCommandBuffers->freeSingleTimeCommands(m_batches[retired].commands);
        // Destroying the staging buffer is now safe: the GPU signalled completion for this batch.
        m_batches[retired].staging.reset();
        ++retired;
    }
    if (retired > 0) {
        m_batches.erase(m_batches.begin(), m_batches.begin() + static_cast<std::ptrdiff_t>(retired));
    }
}

void ZenithVK::Graphics::Uploader::waitForCompletion() {
    if (m_batches.empty()) {
        retire();
        return;
    }
    if (m_timelineSemaphore == VK_NULL_HANDLE) {
        m_batches.clear();
        return;
    }
    VkSemaphoreWaitInfo waitInfo{};
    waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    waitInfo.semaphoreCount = 1;
    waitInfo.pSemaphores = &m_timelineSemaphore;
    waitInfo.pValues = &m_timelineValue;
    const VkResult result = m_waitSemaphores(m_vulkanDevice->GetDevice(), &waitInfo, UINT64_MAX);
    if (result == VK_SUCCESS) {
        retire();
        return;
    }
    Util::logVkResult(result, "vkWaitSemaphores (upload batch)");
    if (!m_vulkanDevice->waitForSubmittedWork()) {
        throw std::runtime_error("Upload completion could not be confirmed");
    }
    retire();
}

ZenithVK::Graphics::Uploader::Statistics ZenithVK::Graphics::Uploader::GetStatistics() const noexcept {
    Statistics statistics{};
    statistics.submittedBatches = m_submittedBatches;
    statistics.outstandingBatches = static_cast<u32>(m_batches.size());
    statistics.stagedBytes = m_stagedBytes;
    return statistics;
}

VkDeviceSize ZenithVK::Graphics::Uploader::append(const void* data, VkDeviceSize size) {
    const VkDeviceSize aligned = alignOffset(size);
    if (m_stagingBuffer == nullptr || m_stagingOffset + aligned > m_stagingCapacity) {
        if (!m_pendingCopies.empty()) {
            // The batch owns its staging buffer, so freeing it here only needs a new arena for the next copy.
            flush();
        }
        if (m_stagingBuffer == nullptr || aligned > m_stagingCapacity) {
            grow(aligned);
        }
    }

    const VkDeviceSize offset = m_stagingOffset;
    std::memcpy(static_cast<char*>(m_stagingBuffer->GetMappedPtr()) + offset, data, static_cast<std::size_t>(size));
    m_stagingOffset += aligned;
    m_stagedBytes += size;
    return offset;
}

void ZenithVK::Graphics::Uploader::grow(VkDeviceSize required) {
    const VkDeviceSize doubled = m_stagingCapacity * 2;
    VkDeviceSize target = std::max(required, doubled);
    target = std::min(target, STAGING_GROWTH_LIMIT);
    target = std::max(target, required);

    auto staging = std::make_unique<Buffer>(m_vulkanDevice);
    staging->allocateBuffer(target, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                            true);
    m_stagingBuffer = std::move(staging);
    m_stagingCapacity = target;
    m_stagingOffset = 0;
}

void ZenithVK::Graphics::Uploader::releaseStaging() {
    m_stagingBuffer.reset();
    m_stagingCapacity = 0;
    m_stagingOffset = 0;
}
