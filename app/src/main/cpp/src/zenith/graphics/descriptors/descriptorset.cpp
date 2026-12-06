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
    constexpr u32 TEXTURE_SET_CAPACITY = 50;
}

ZenithVK::Graphics::DescriptorSet::DescriptorSet(Device* device, Swapchain* swapchain)
        : m_vulkanDevice(device), m_imageCount(swapchain->GetSwapchainDetails().imageCount) {
    m_createDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorSetLayout>("vkCreateDescriptorSetLayout");
    m_destroyDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyDescriptorSetLayout>("vkDestroyDescriptorSetLayout");
    m_createDescriptorPool = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorPool>("vkCreateDescriptorPool");
    m_allocateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkAllocateDescriptorSets>("vkAllocateDescriptorSets");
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
    constexpr u32 MAX_IMAGE_COUNT = (std::numeric_limits<u32>::max() - TEXTURE_SET_CAPACITY) / 2;
    if (m_imageCount == 0 || m_imageCount > MAX_IMAGE_COUNT) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Size descriptor pool for swapchain images", []() {});
    }

    // One camera and one transform set per image, plus the texture set budget.
    const u32 uniformSetCount = 2 * m_imageCount;
    const std::array<VkDescriptorPoolSize, 2> poolSizes{{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, uniformSetCount},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, TEXTURE_SET_CAPACITY}
    }};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = static_cast<u32>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    poolInfo.maxSets = uniformSetCount + TEXTURE_SET_CAPACITY;

    VkDescriptorPool pool = VK_NULL_HANDLE;
    const VkResult result = m_createDescriptorPool(m_vulkanDevice->GetDevice(), &poolInfo, nullptr, &pool);
    if (result != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(result, "vkCreateDescriptorPool", []() {});
    }
    m_vulkanDescriptorPool = pool;
}

VkDescriptorSet ZenithVK::Graphics::DescriptorSet::allocateDescriptorSet() {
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

    return singleSet;
}

void ZenithVK::Graphics::DescriptorSet::allocateDescriptorSets() {
    if (!m_cameraDescriptorSets.empty()) {
        return;
    }

    const u32 uniformSetCount = 2 * m_imageCount;
    std::vector<VkDescriptorSetLayout> layouts(uniformSetCount, m_vulkanTransformDescriptorSetLayout);
    std::fill_n(layouts.begin(), m_imageCount, m_vulkanCameraDescriptorSetLayout);
    std::vector<VkDescriptorSet> sets(uniformSetCount);
    std::vector<VkDescriptorSet> cameraSets(m_imageCount);
    std::vector<VkDescriptorSet> transformSets(m_imageCount);

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_vulkanDescriptorPool;
    allocInfo.descriptorSetCount = uniformSetCount;
    allocInfo.pSetLayouts = layouts.data();

    // Vulkan rolls back the entire allocation if any set in the batch fails.
    const VkResult result = m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &allocInfo, sets.data());
    if (result != VK_SUCCESS) {
        Util::CHECK_VK_RESULT(result, "vkAllocateDescriptorSets (uniforms)", []() {});
    }
    std::copy_n(sets.begin(), m_imageCount, cameraSets.begin());
    std::copy_n(sets.begin() + m_imageCount, m_imageCount, transformSets.begin());
    m_cameraDescriptorSets = std::move(cameraSets);
    m_transformDescriptorSets = std::move(transformSets);
}

void
ZenithVK::Graphics::DescriptorSet::bindCameraSets(UniformBuffer* cameraUbo) {
    std::vector<VkDescriptorBufferInfo> cameraBufferInfos(m_imageCount);
    VkWriteDescriptorSet descriptorWrite{};

    for (u32 i = 0; i < m_imageCount; ++i) {
        cameraBufferInfos[i].buffer = cameraUbo->GetUboCameraBuffer(i)->GetBuffer();
        cameraBufferInfos[i].offset = 0;
        cameraBufferInfos[i].range = sizeof(Camera::UniformBufferObject);

        descriptorWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrite.dstSet = m_cameraDescriptorSets[i];
        descriptorWrite.dstBinding = 0;
        descriptorWrite.dstArrayElement = 0;
        descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        descriptorWrite.descriptorCount = 1;
        descriptorWrite.pBufferInfo = &cameraBufferInfos[i];

        m_updateDescriptorSets(
                m_vulkanDevice->GetDevice(),
                1,
                &descriptorWrite,
                0,
                nullptr
        );
    }
}

void ZenithVK::Graphics::DescriptorSet::bindTransformSets(UniformBuffer *transformUbo) {
    std::vector<VkDescriptorBufferInfo> transformBufferInfos(m_imageCount);
    VkWriteDescriptorSet descriptorWrite{};

    for (u32 i = 0; i < m_imageCount; ++i) {
        transformBufferInfos[i].buffer = transformUbo->GetUboTransformBuffer(i)->GetBuffer();
        transformBufferInfos[i].offset = 0;
        transformBufferInfos[i].range = sizeof(ObjectTransform);

        descriptorWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrite.dstSet = m_transformDescriptorSets[i];
        descriptorWrite.dstBinding = 0;
        descriptorWrite.dstArrayElement = 0;
        descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        descriptorWrite.descriptorCount = 1;
        descriptorWrite.pBufferInfo = &transformBufferInfos[i];

        m_updateDescriptorSets(
                m_vulkanDevice->GetDevice(),
                1,
                &descriptorWrite,
                0,
                nullptr
        );
    }
}

