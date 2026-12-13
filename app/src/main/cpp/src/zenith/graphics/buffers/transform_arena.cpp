#include "transform_arena.h"

#include "buffer.h"
#include "../devices/device.h"
#include "../renderpass/swapchain.h"
#include "../util.h"
#include "core/components/transform.h"

#include <algorithm>
#include <cstring>

namespace {
    // Every slot starts at a multiple of ptr->minUniformBufferOffsetAlignment, which is the contract a
    // dynamic uniform offset has to satisfy. Rounding the matrix size up to that alignment (and to 16
    // bytes, the std140 base alignment of a mat4) keeps the slot stride valid on every driver.
    VkDeviceSize alignedStride(ZenithVK::Graphics::Device* device) {
        const auto& limits = device->GetProperties().limits;
        const VkDeviceSize alignment = std::max<VkDeviceSize>(16, limits.minUniformBufferOffsetAlignment);
        const VkDeviceSize size = sizeof(ZenithVK::Graphics::ObjectTransform);
        return (size + alignment - 1) / alignment * alignment;
    }
}

ZenithVK::Graphics::TransformArena::TransformArena(Device* device, Swapchain* swapchain, u32 capacity)
        : m_vulkanDevice(device), m_vulkanSwapchain(swapchain), m_stride(alignedStride(device)) {
    allocate(std::max(1u, capacity));
}

ZenithVK::Graphics::TransformArena::~TransformArena() = default;

void ZenithVK::Graphics::TransformArena::allocate(u32 capacity) {
    m_capacity = std::max(1u, capacity);
    const u32 imageCount = m_vulkanSwapchain->GetSwapchainDetails().imageCount;
    m_images.clear();
    m_images.resize(imageCount);
    for (auto& image : m_images) {
        image.buffer = std::make_unique<Buffer>(m_vulkanDevice);
        image.buffer->allocateBuffer(m_stride * m_capacity,
                                     VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                     true);
        image.lastWrites.assign(m_capacity, glm::mat4(0.0f));
        image.written.assign(m_capacity, false);
    }
}

void ZenithVK::Graphics::TransformArena::retireCurrent() {
    if (m_images.empty()) return;
    m_retired.push_back(std::move(m_images));
    m_images.clear();
}

void ZenithVK::Graphics::TransformArena::destroyRetired() {
    m_retired.clear();
}

void ZenithVK::Graphics::TransformArena::write(u32 image, u32 slot, const glm::mat4& model) {
    if (image >= m_images.size()) return;
    if (slot >= m_capacity) return;
    auto& storage = m_images[image];
    if (storage.written[slot] &&
        std::memcmp(&storage.lastWrites[slot], &model, sizeof(glm::mat4)) == 0) {
        return;
    }
    auto* destination = static_cast<std::byte*>(storage.buffer->GetMappedPtr()) + m_stride * slot;
    std::memcpy(destination, &model, sizeof(glm::mat4));
    storage.lastWrites[slot] = model;
    storage.written[slot] = true;
}

void ZenithVK::Graphics::TransformArena::writeRange(u32 image, u32 firstSlot,
                                                    const glm::mat4* models, u32 count) {
    if (image >= m_images.size() || models == nullptr || count == 0) return;
    const u32 end = std::min(m_capacity, firstSlot + count);
    if (firstSlot >= end) return;
    auto& storage = m_images[image];
    auto* mapped = static_cast<std::byte*>(storage.buffer->GetMappedPtr());
    if (m_stride == sizeof(glm::mat4)) {
        // Aligned stride equals the matrix size: the whole run is one contiguous block.
        std::memcpy(mapped + m_stride * firstSlot, models, sizeof(glm::mat4) * (end - firstSlot));
    } else {
        for (u32 i = firstSlot; i < end; ++i) {
            std::memcpy(mapped + m_stride * i, &models[i - firstSlot], sizeof(glm::mat4));
        }
    }
    for (u32 i = firstSlot; i < end; ++i) {
        storage.lastWrites[i] = models[i - firstSlot];
        storage.written[i] = true;
    }
}

bool ZenithVK::Graphics::TransformArena::ensureCapacity(u32 capacity) {
    if (capacity <= m_capacity) return false;
    // Do not stall the device: the previous buffers stay allocated until the owning frame slots have
    // retired, which the caller guarantees through the retirement queue.
    retireCurrent();
    allocate(capacity);
    return true;
}
