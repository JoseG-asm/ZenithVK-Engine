#include "descriptorset.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/buffers/buffer.h"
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
                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT, "vkCreateDescriptorSetLayout (transform)");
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
    m_destroyDescriptorPool(device, m_vulkanDescriptorPool, nullptr);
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

    m_availableUniformSets = 2 * m_imageCount * DRAW_CAPACITY;
    m_availableTextureSets = DRAW_CAPACITY;
    const std::array<VkDescriptorPoolSize, 2> poolSizes{{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, m_availableUniformSets},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, m_availableTextureSets}
    }};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = static_cast<u32>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    poolInfo.maxSets = m_availableUniformSets + m_availableTextureSets;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;

    VkDescriptorPool pool = VK_NULL_HANDLE;
    const VkResult result = m_createDescriptorPool(m_vulkanDevice->GetDevice(), &poolInfo, nullptr, &pool);
    if (result != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(result, "vkCreateDescriptorPool", []() {});
    }
    m_vulkanDescriptorPool = pool;
}

VkDescriptorSet ZenithVK::Graphics::DescriptorSet::allocateDescriptorSet() {
    if (!m_availableTextureSets) throw std::runtime_error("Texture descriptor capacity exhausted");
    VkDescriptorSet singleSet = VK_NULL_HANDLE;

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_vulkanDescriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_vulkanTextureDescriptorSetLayout;

    const VkResult result = m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &allocInfo, &singleSet);
    if (result != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(result, "vkAllocateDescriptorSets (texture)", []() {});
    }

    --m_availableTextureSets;
    return singleSet;
}

std::vector<VkDescriptorSet> ZenithVK::Graphics::DescriptorSet::bindUniformSets(UniformBuffer* buffers,
        VkDescriptorSetLayout layout, bool camera) {
    if (m_imageCount > m_availableUniformSets) throw std::runtime_error("Uniform descriptor capacity exhausted");
    std::vector<VkDescriptorSetLayout> layouts(m_imageCount, layout);
    std::vector<VkDescriptorSet> sets(m_imageCount);

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_vulkanDescriptorPool;
    allocInfo.descriptorSetCount = m_imageCount;
    allocInfo.pSetLayouts = layouts.data();

    // Vulkan rolls back the entire allocation if any set in the batch fails.
    const VkResult result = m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &allocInfo, sets.data());
    if (result != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(result, "vkAllocateDescriptorSets (uniforms)", []() {});
    }
    m_availableUniformSets -= m_imageCount;
    for (u32 i = 0; i < m_imageCount; ++i) {
        VkDescriptorBufferInfo buffer{};
        buffer.buffer = (camera ? buffers->GetUboCameraBuffer(i) : buffers->GetUboTransformBuffer(i))->GetBuffer();
        buffer.range = camera ? sizeof(Camera::UniformBufferObject) : sizeof(ObjectTransform);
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

std::vector<VkDescriptorSet> ZenithVK::Graphics::DescriptorSet::bindCameraSets(UniformBuffer* cameraUbo) {
    return bindUniformSets(cameraUbo, m_vulkanCameraDescriptorSetLayout, true);
}

std::vector<VkDescriptorSet> ZenithVK::Graphics::DescriptorSet::bindTransformSets(UniformBuffer* transformUbo) {
    return bindUniformSets(transformUbo, m_vulkanTransformDescriptorSetLayout, false);
}

void ZenithVK::Graphics::DescriptorSet::releaseUniformSets(const std::vector<VkDescriptorSet>& sets) noexcept {
    if (sets.empty()) return;
    const u32 count = static_cast<u32>(sets.size());
    const VkResult result = m_freeDescriptorSets(m_vulkanDevice->GetDevice(), m_vulkanDescriptorPool, count, sets.data());
    if (result == VK_SUCCESS) m_availableUniformSets += count;
    else Util::logVkResult(result, "vkFreeDescriptorSets (uniforms)");
}

void ZenithVK::Graphics::DescriptorSet::releaseTextureSet(VkDescriptorSet set) noexcept {
    if (!set) return;
    const VkResult result = m_freeDescriptorSets(m_vulkanDevice->GetDevice(), m_vulkanDescriptorPool, 1, &set);
    if (result == VK_SUCCESS) ++m_availableTextureSets;
    else Util::logVkResult(result, "vkFreeDescriptorSets (texture)");
}

