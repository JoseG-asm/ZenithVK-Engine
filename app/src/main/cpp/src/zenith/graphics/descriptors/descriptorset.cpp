#include "descriptorset.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/buffers/buffer.h"
#include "graphics/buffers/transform_arena.h"
#include "graphics/pipelines/shader.h"
#include "core/components/transform.h"
#include "graphics/util.h"
#include "graphics/driver.h"
#include "core/components/camera.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace {
    constexpr u32 DRAW_CAPACITY = 50;
}

ZenithVK::Graphics::DescriptorSet::DescriptorSet(Device* device, Swapchain* swapchain)
        : m_vulkanDevice(device), m_imageCount(swapchain->GetSwapchainDetails().imageCount) {
    m_createDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorSetLayout>("vkCreateDescriptorSetLayout");
    m_destroyDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyDescriptorSetLayout>("vkDestroyDescriptorSetLayout");
    m_createDescriptorPool = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorPool>("vkCreateDescriptorPool");
    m_allocateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkAllocateDescriptorSets>("vkAllocateDescriptorSets");
    m_freeDescriptorSets = device->GetDeviceFunction<PFN_vkFreeDescriptorSets>("vkFreeDescriptorSets");
    m_destroyDescriptorPool = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyDescriptorPool>("vkDestroyDescriptorPool");
    m_updateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkUpdateDescriptorSets>("vkUpdateDescriptorSets");

    if (!m_createDescriptorSetLayout || !m_destroyDescriptorSetLayout || !m_createDescriptorPool ||
        !m_destroyDescriptorPool || !m_allocateDescriptorSets || !m_updateDescriptorSets) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Resolve descriptor functions", []() {});
    }

    try {
        m_vulkanCameraDescriptorSetLayout = createDescriptorSetLayout(
                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT, "vkCreateDescriptorSetLayout (camera)");
        m_vulkanTextureDescriptorSetLayout = createDescriptorSetLayout(
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT,
                "vkCreateDescriptorSetLayout (texture)");
        m_vulkanTransformDescriptorSetLayout = createDescriptorSetLayout(
                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, VK_SHADER_STAGE_VERTEX_BIT,
                "vkCreateDescriptorSetLayout (transform)");
        createDescriptorPool();
    } catch (...) {
        destroyDescriptorResources();
        throw;
    }
}

ZenithVK::Graphics::DescriptorSet::~DescriptorSet() {
    destroyDescriptorResources();
}

void ZenithVK::Graphics::DescriptorSet::destroyDescriptorResources() noexcept {
    const VkDevice device = m_vulkanDevice->GetDevice();
    for (const Pool& pool : m_vulkanDescriptorPools) {
        m_destroyDescriptorPool(device, pool.handle, nullptr);
    }
    m_vulkanDescriptorPools.clear();
    m_setPools.clear();
    m_destroyDescriptorSetLayout(device, m_vulkanCameraDescriptorSetLayout, nullptr);
    m_destroyDescriptorSetLayout(device, m_vulkanTransformDescriptorSetLayout, nullptr);
    m_destroyDescriptorSetLayout(device, m_vulkanTextureDescriptorSetLayout, nullptr);
}

VkDescriptorSetLayout ZenithVK::Graphics::DescriptorSet::createDescriptorSetLayout(
        VkDescriptorType type, VkShaderStageFlags stages, const char* operation) {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorCount = 1;
    binding.descriptorType = type;
    binding.stageFlags = stages;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &binding;

    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    const VkResult result = m_createDescriptorSetLayout(m_vulkanDevice->GetDevice(), &layoutInfo, nullptr, &layout);
    if (result != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(result, operation, []() {});
    }
    return layout;
}

void ZenithVK::Graphics::DescriptorSet::createDescriptorPool() {
    constexpr u32 MAX_IMAGE_COUNT = (std::numeric_limits<u32>::max() - DRAW_CAPACITY) / (2 * DRAW_CAPACITY);
    if (m_imageCount == 0 || m_imageCount > MAX_IMAGE_COUNT) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Size descriptor pool for swapchain images", []() {});
    }

    const u32 uniformSets = 2 * m_imageCount * DRAW_CAPACITY;
    const u32 textureSets = DRAW_CAPACITY;
    const u32 dynamicSets = m_imageCount * DRAW_CAPACITY;
    const std::array<VkDescriptorPoolSize, 3> poolSizes{{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, uniformSets},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, dynamicSets},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, textureSets}
    }};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = static_cast<u32>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    poolInfo.maxSets = uniformSets + dynamicSets + textureSets;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;

    VkDescriptorPool pool = VK_NULL_HANDLE;
    const VkResult result = m_createDescriptorPool(m_vulkanDevice->GetDevice(), &poolInfo, nullptr, &pool);
    if (result != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(result, "vkCreateDescriptorPool", []() {});
    }
    m_vulkanDescriptorPools.push_back({pool, uniformSets, textureSets});
}

ZenithVK::Graphics::DescriptorSet::Pool* ZenithVK::Graphics::DescriptorSet::poolWithCapacity(
        u32 uniformSets, u32 textureSets) {
    for (Pool& pool : m_vulkanDescriptorPools) {
        if (pool.uniformSets >= uniformSets && pool.textureSets >= textureSets) return &pool;
    }
    // Every pool covers the same draw budget; adding one keeps the draw path independent of how many
    // objects the scene composes instead of failing at the first fixed capacity.
    createDescriptorPool();
    return &m_vulkanDescriptorPools.back();
}

ZenithVK::Graphics::DescriptorSet::Pool* ZenithVK::Graphics::DescriptorSet::poolForHandle(VkDescriptorPool pool) noexcept {
    for (Pool& candidate : m_vulkanDescriptorPools) {
        if (candidate.handle == pool) return &candidate;
    }
    return nullptr;
}

VkDescriptorSet ZenithVK::Graphics::DescriptorSet::allocateDescriptorSet() {
    VkDescriptorSet singleSet = VK_NULL_HANDLE;
    VkResult result = VK_SUCCESS;
    for (u32 attempt = 0; attempt < 2; ++attempt) {
        Pool* pool = poolWithCapacity(0, 1);
        VkDescriptorSetAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocInfo.descriptorPool = pool->handle;
        allocInfo.descriptorSetCount = 1;
        allocInfo.pSetLayouts = &m_vulkanTextureDescriptorSetLayout;

        result = m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &allocInfo, &singleSet);
        if (result == VK_SUCCESS) {
            --pool->textureSets;
            m_setPools.emplace(singleSet, pool->handle);
            return singleSet;
        }
        // Counters and driver can disagree after frees; retire this pool and use a fresh one.
        pool->textureSets = 0;
        if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL) break;
    }
    Util::CHECK_VK_RESULT(result, "vkAllocateDescriptorSets (texture)", []() {});
    return VK_NULL_HANDLE;
}

std::vector<VkDescriptorSet> ZenithVK::Graphics::DescriptorSet::allocateUniformSets(VkDescriptorSetLayout layout) {
    std::vector<VkDescriptorSetLayout> layouts(m_imageCount, layout);
    std::vector<VkDescriptorSet> sets(m_imageCount);

    VkResult result = VK_SUCCESS;
    Pool* pool = nullptr;
    for (u32 attempt = 0; attempt < 2; ++attempt) {
        pool = poolWithCapacity(m_imageCount, 0);
        VkDescriptorSetAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocInfo.descriptorPool = pool->handle;
        allocInfo.descriptorSetCount = m_imageCount;
        allocInfo.pSetLayouts = layouts.data();

        // Vulkan rolls back the entire allocation if any set in the batch fails.
        result = m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &allocInfo, sets.data());
        if (result == VK_SUCCESS) break;
        pool->uniformSets = 0;
        pool = nullptr;
        if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL) break;
    }
    if (!pool) {
        Util::CHECK_VK_RESULT(result, "vkAllocateDescriptorSets (uniforms)", []() {});
        return {};
    }
    pool->uniformSets -= m_imageCount;
    for (const VkDescriptorSet set : sets) m_setPools.emplace(set, pool->handle);
    return sets;
}

std::vector<VkDescriptorSet> ZenithVK::Graphics::DescriptorSet::bindCameraSets(UniformBuffer* cameraUbo) {
    auto sets = allocateUniformSets(m_vulkanCameraDescriptorSetLayout);
    if (sets.empty()) return sets;
    for (u32 i = 0; i < m_imageCount; ++i) {
        VkDescriptorBufferInfo buffer{};
        buffer.buffer = cameraUbo->GetUboCameraBuffer(i)->GetBuffer();
        buffer.range = sizeof(Camera::UniformBufferObject);
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = sets[i];
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.descriptorCount = 1;
        write.pBufferInfo = &buffer;
        m_updateDescriptorSets(m_vulkanDevice->GetDevice(), 1, &write, 0, nullptr);
    }
    return sets;
}

std::vector<VkDescriptorSet> ZenithVK::Graphics::DescriptorSet::bindTransformArenaSets(TransformArena& arena) {
    auto sets = allocateUniformSets(m_vulkanTransformDescriptorSetLayout);
    if (sets.empty()) return sets;
    for (u32 i = 0; i < m_imageCount; ++i) {
        VkDescriptorBufferInfo buffer{};
        buffer.buffer = arena.GetBuffer(i);
        buffer.offset = 0;
        // One ObjectTransform per dynamic offset; the stride between slots is the arena's aligned stride.
        buffer.range = sizeof(ObjectTransform);
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = sets[i];
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        write.descriptorCount = 1;
        write.pBufferInfo = &buffer;
        m_updateDescriptorSets(m_vulkanDevice->GetDevice(), 1, &write, 0, nullptr);
    }
    return sets;
}

void ZenithVK::Graphics::DescriptorSet::releaseUniformSets(const std::vector<VkDescriptorSet>& sets) noexcept {
    if (sets.empty()) return;
    const auto tracked = m_setPools.find(sets.front());
    if (tracked == m_setPools.end()) return;
    const VkDescriptorPool pool = tracked->second;
    const u32 count = static_cast<u32>(sets.size());
    const VkResult result = m_freeDescriptorSets(m_vulkanDevice->GetDevice(), pool, count, sets.data());
    if (result != VK_SUCCESS) {
        // Keep the tracking entries: the driver still owns these sets.
        Util::logVkResult(result, "vkFreeDescriptorSets (uniforms)");
        return;
    }
    for (const VkDescriptorSet set : sets) m_setPools.erase(set);
    if (Pool* state = poolForHandle(pool)) state->uniformSets += count;
}

void ZenithVK::Graphics::DescriptorSet::releaseTextureSet(VkDescriptorSet set) noexcept {
    if (!set) return;
    const auto tracked = m_setPools.find(set);
    if (tracked == m_setPools.end()) return;
    const VkDescriptorPool pool = tracked->second;
    const VkResult result = m_freeDescriptorSets(m_vulkanDevice->GetDevice(), pool, 1, &set);
    if (result != VK_SUCCESS) {
        Util::logVkResult(result, "vkFreeDescriptorSets (texture)");
        return;
    }
    m_setPools.erase(set);
    if (Pool* state = poolForHandle(pool)) ++state->textureSets;
}

