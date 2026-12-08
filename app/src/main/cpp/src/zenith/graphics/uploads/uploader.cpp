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
    m_cmdCopyBuffer = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");
    m_cmdCopyBufferToImage = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBufferToImage>("vkCmdCopyBufferToImage");
    if (!m_cmdPipelineBarrier || !m_cmdCopyBuffer || !m_cmdCopyBufferToImage) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Resolve uploader functions", []() {});
    }
}

ZenithVK::Graphics::Uploader::~Uploader() {
    if (!m_pendingCopies.empty()) {
        // A failed flush may have submitted a batch whose completion was never confirmed. The staging
        // arena cannot be freed while the device may still read it, so wait without throwing.
        (void) m_vulkanDevice->waitForSubmittedWork();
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

void ZenithVK::Graphics::Uploader::stageBuffer(VkBuffer destination, const void* data, VkDeviceSize size) {
    if (destination == VK_NULL_HANDLE || data == nullptr || size == 0) {
        throw std::invalid_argument("buffer upload requires a destination, data and a nonzero size");
    }

    PendingCopy copy{};
    copy.texture = false;
    copy.sourceOffset = append(data, size);
    copy.source = m_stagingBuffer->GetBuffer();
    copy.size = size;
    copy.destinationBuffer = destination;
    m_pendingCopies.push_back(copy);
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
                m_cmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     0, 0, nullptr, 0, nullptr, 1, &barrier);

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
                m_cmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                     0, 0, nullptr, 0, nullptr, 1, &barrier);
                continue;
            }

            VkBufferCopy region{};
            region.srcOffset = copy.sourceOffset;
            region.dstOffset = 0;
            region.size = copy.size;
            m_cmdCopyBuffer(commands, copy.source, copy.destinationBuffer, 1, &region);

            VkBufferMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer = copy.destinationBuffer;
            barrier.offset = 0;
            barrier.size = VK_WHOLE_SIZE;
            m_cmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                                 0, 0, nullptr, 1, &barrier, 0, nullptr);
    }
    m_vulkanCommandBuffers->endSingleTimeCommands(commands);

    // endSingleTimeCommands only returns after the copied ranges were consumed by the device, so the
    // arena can be reused for the next chunk and the pending handles are now retired.
    m_pendingCopies.clear();
    m_stagingOffset = 0;
}

VkDeviceSize ZenithVK::Graphics::Uploader::append(const void* data, VkDeviceSize size) {
    const VkDeviceSize aligned = alignOffset(size);
    if (m_stagingOffset + aligned > m_stagingCapacity) {
        if (!m_pendingCopies.empty()) {
            // Freeing or reusing the arena is only safe once the queued copies are retired.
            flush();
        }
        if (m_stagingOffset + aligned > m_stagingCapacity) {
            grow(aligned);
        }
    }

    const VkDeviceSize offset = m_stagingOffset;
    std::memcpy(static_cast<char*>(m_stagingBuffer->GetMappedPtr()) + offset, data, static_cast<std::size_t>(size));
    m_stagingOffset += aligned;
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
