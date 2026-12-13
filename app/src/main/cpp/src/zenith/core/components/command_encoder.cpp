#include "command_encoder.h"

#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/devices/device.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/util.h"

#include <array>

ZenithVK::Graphics::CommandEncoder::CommandEncoder(Pipeline* pipeline, CommandBuffer* commands,
                                                   Swapchain* swapchain, Device* device)
        : m_vulkanDevice(device), m_vulkanSwapchain(swapchain), m_commandBuffers(commands), m_objectPipeline(pipeline) {
    m_cmdBindVertexBuffers = device->GetDeviceFunction<PFN_vkCmdBindVertexBuffers>("vkCmdBindVertexBuffers");
    m_cmdBindIndexBuffer = device->GetDeviceFunction<PFN_vkCmdBindIndexBuffer>("vkCmdBindIndexBuffer");
    m_cmdBindDescriptorSets = device->GetDeviceFunction<PFN_vkCmdBindDescriptorSets>("vkCmdBindDescriptorSets");
    m_cmdDraw = device->GetDeviceFunction<PFN_vkCmdDraw>("vkCmdDraw");
    m_cmdDrawIndexed = device->GetDeviceFunction<PFN_vkCmdDrawIndexed>("vkCmdDrawIndexed");
    m_allocateCommandBuffers = device->GetDeviceFunction<PFN_vkAllocateCommandBuffers>("vkAllocateCommandBuffers");
    m_freeCommandBuffers = device->GetDeviceFunction<PFN_vkFreeCommandBuffers>("vkFreeCommandBuffers");
    m_resetCommandBuffer = device->GetDeviceFunction<PFN_vkResetCommandBuffer>("vkResetCommandBuffer");
    m_beginCommandBuffer = device->GetDeviceFunction<PFN_vkBeginCommandBuffer>("vkBeginCommandBuffer");
    m_endCommandBuffer = device->GetDeviceFunction<PFN_vkEndCommandBuffer>("vkEndCommandBuffer");

    const u32 count = swapchain->GetSwapchainDetails().imageCount;
    m_objectDrawCommands.resize(count);
    m_secondaryCommandBuffers.resize(count);
    m_recording.assign(count, false);
    m_cameraSets.assign(count, VK_NULL_HANDLE);
    m_transformSets.assign(count, VK_NULL_HANDLE);
    m_transformStrides.assign(count, 0);
    m_instanceBuffers.assign(count, VK_NULL_HANDLE);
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

void ZenithVK::Graphics::CommandEncoder::beginDraws(u32 imageIndex, VkDescriptorSet cameraSet,
                                                    VkDescriptorSet transformSet, u32 transformStride,
                                                    VkBuffer instanceBuffer) {
    auto& entry = m_objectDrawCommands[imageIndex];
    if (m_recording[imageIndex]) return;

    // Order matters: a recording that was invalidated still has `recorded == true`, so the dirty flag
    // must be handled first. Checking `recorded` first would keep executing a stale secondary that
    // references meshes, slices and descriptor sets that may already have been released.
    if (entry.dirty) {
        Util::CHECK_VK_RESULT(m_resetCommandBuffer(entry.commandBuffer, 0), "vkResetCommandBuffer (secondary)");
        entry.dirty = false;
        entry.recorded = false;
    }
    if (entry.recorded) return;

    const VkCommandBuffer commands = entry.commandBuffer;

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
    // The camera is uniform for the whole image, so it is bound once per recording instead of per draw.
    m_cmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_objectPipeline->GetPipelineLayout(),
                            0, 1, &cameraSet, 0, nullptr);
    m_cameraSets[imageIndex] = cameraSet;
    m_transformSets[imageIndex] = transformSet;
    m_transformStrides[imageIndex] = transformStride;
    m_instanceBuffers[imageIndex] = instanceBuffer;
    m_recording[imageIndex] = true;
}

void ZenithVK::Graphics::CommandEncoder::appendDraw(u32 imageIndex, VkDescriptorSet textureSet,
                                                    VkBuffer vertexBuffer, VkDeviceSize vertexOffset,
                                                    VkBuffer indexBuffer, VkDeviceSize indexOffset,
                                                    VkIndexType indexType, u32 indexCount, u32 vertexCount,
                                                    u32 transformSlot, u32 instanceCount, u32 firstInstance) {
    if (!m_recording[imageIndex]) return;
    const VkCommandBuffer commands = m_objectDrawCommands[imageIndex].commandBuffer;
    // Sets 1 and 2 change per draw: the texture belongs to the object and the transform is selected by
    // a dynamic offset into the image's arena, so a single transform set serves every object.
    const std::array<VkDescriptorSet, 2> sets{textureSet, m_transformSets[imageIndex]};
    // The texture set holds a combined image sampler and the transform set holds exactly one dynamic
    // uniform block, so the bind takes one offset. Passing one offset per set would make the transform
    // descriptor consume the first entry (always zero) and every draw would read slot 0.
    const u32 dynamicOffset = transformSlot * m_transformStrides[imageIndex];
    const std::array<u32, 1> dynamicOffsets{dynamicOffset};
    m_cmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_objectPipeline->GetPipelineLayout(),
                            1, static_cast<u32>(sets.size()), sets.data(),
                            static_cast<u32>(dynamicOffsets.size()), dynamicOffsets.data());

    m_cmdBindVertexBuffers(commands, 0, 1, &vertexBuffer, &vertexOffset);
    // Binding 1 carries one mat4 per instance from the image transform arena. Grouped draws bind it once
    // and advance with firstInstance; single-object draws use the same buffer with firstInstance = slot.
    if (m_instanceBuffers[imageIndex] != VK_NULL_HANDLE) {
        const VkDeviceSize instanceOffset = 0;
        m_cmdBindVertexBuffers(commands, 1, 1, &m_instanceBuffers[imageIndex], &instanceOffset);
    }
    const bool indexed = indexCount > 0 && indexBuffer != VK_NULL_HANDLE;
    if (indexed) {
        m_cmdBindIndexBuffer(commands, indexBuffer, indexOffset, indexType);
        m_cmdDrawIndexed(commands, indexCount, instanceCount, 0, 0, firstInstance);
    } else {
        m_cmdDraw(commands, vertexCount, instanceCount, 0, firstInstance);
    }
    if (m_diagnosticDraws < 5) {
        ++m_diagnosticDraws;
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Draw emit: image=%u slot=%u stride=%u dynamicOffset=%u draw=%s count=%u",
                            imageIndex, transformSlot, m_transformStrides[imageIndex], dynamicOffset,
                            indexed ? "indexed" : "array", indexed ? indexCount : vertexCount);
    }
}

VkCommandBuffer ZenithVK::Graphics::CommandEncoder::endDraws(u32 imageIndex) {
    auto& entry = m_objectDrawCommands[imageIndex];
    if (m_recording[imageIndex]) {
        Util::CHECK_VK_RESULT(m_endCommandBuffer(entry.commandBuffer), "vkEndCommandBuffer (secondary)");
        m_recording[imageIndex] = false;
        entry.recorded = true;
    }
    return entry.commandBuffer;
}
