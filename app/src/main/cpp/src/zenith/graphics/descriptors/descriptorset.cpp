#include "descriptorset.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/textures/texture.h"
#include "graphics/buffers/buffer.h"
#include "graphics/pipelines/shader.h"
#include "core/components/transform.h"
#include "graphics/util.h"
#include "graphics/driver.h"
#include "core/components/camera.h"
#include <android/log.h>


ZenithVK::Graphics::DescriptorSet::DescriptorSet(Device *device, Swapchain *swapchain) : m_vulkanDevice(device), m_vulkanSwapChain(swapchain) {
    m_createDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorSetLayout>("vkCreateDescriptorSetLayout");
    m_destroyDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyDescriptorSetLayout>("vkDestroyDescriptorSetLayout");
    m_createDescriptorPool = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorPool>("vkCreateDescriptorPool");
    m_allocateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkAllocateDescriptorSets>("vkAllocateDescriptorSets");
    m_destroyDescriptorPool = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyDescriptorPool>("vkDestroyDescriptorPool");
    m_updateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkUpdateDescriptorSets>("vkUpdateDescriptorSets");

    createCameraDescriptorSetLayout();
    createTextureDescriptorSetLayout();
    createTransformDescriptorSetLayout();
    createDescriptorPool();
}

ZenithVK::Graphics::DescriptorSet::~DescriptorSet() {
    m_destroyDescriptorPool(m_vulkanDevice->GetDevice(), m_vulkanDescriptorPool, nullptr);
    m_destroyDescriptorSetLayout(m_vulkanDevice->GetDevice(), m_vulkanCameraDescriptorSetLayout, nullptr);
    m_destroyDescriptorSetLayout(m_vulkanDevice->GetDevice(), m_vulkanTransformDescriptorSetLayout, nullptr);
    m_destroyDescriptorSetLayout(m_vulkanDevice->GetDevice(), m_vulkanTextureDescriptorSetLayout, nullptr);
}

void ZenithVK::Graphics::DescriptorSet::createCameraDescriptorSetLayout() {
    // binding 0 - camera UBO
    VkDescriptorSetLayoutBinding cameraBinding{};
    cameraBinding.binding = 0;
    cameraBinding.descriptorCount = 1;
    cameraBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    cameraBinding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

    std::array<VkDescriptorSetLayoutBinding, 1> bindings = {
            cameraBinding
    };

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = bindings.size();
    layoutInfo.pBindings = bindings.data();

    m_createDescriptorSetLayout(
            m_vulkanDevice->GetDevice(), &layoutInfo, nullptr, &m_vulkanCameraDescriptorSetLayout
    );
}

void ZenithVK::Graphics::DescriptorSet::createTextureDescriptorSetLayout() {
    // binding 0 - texture sampler
    VkDescriptorSetLayoutBinding samplerBinding{};
    samplerBinding.binding = 0;
    samplerBinding.descriptorCount = 1;
    samplerBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    samplerBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    std::array<VkDescriptorSetLayoutBinding, 1> bindings = {
            samplerBinding
    };

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = bindings.size();
    layoutInfo.pBindings = bindings.data();

    m_createDescriptorSetLayout(
            m_vulkanDevice->GetDevice(), &layoutInfo, nullptr, &m_vulkanTextureDescriptorSetLayout
    );
}

void ZenithVK::Graphics::DescriptorSet::createTransformDescriptorSetLayout() {
    // binding 0 - transform UBO
    VkDescriptorSetLayoutBinding transformBinding{};
    transformBinding.binding = 0;
    transformBinding.descriptorCount = 1;
    transformBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    transformBinding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

    std::array<VkDescriptorSetLayoutBinding, 1> bindings = {
            transformBinding
    };

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = bindings.size();
    layoutInfo.pBindings = bindings.data();

    m_createDescriptorSetLayout(
            m_vulkanDevice->GetDevice(), &layoutInfo, nullptr, &m_vulkanTransformDescriptorSetLayout
    );
}


void ZenithVK::Graphics::DescriptorSet::createDescriptorPool() {
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;

    std::array<VkDescriptorPoolSize, 3> poolSizes{};

    // camera
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSizes[0].descriptorCount = static_cast<u32>(imageCount);

    // texture
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSizes[1].descriptorCount = 50;

    // transform
    poolSizes[2].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSizes[2].descriptorCount = 50;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = static_cast<u32>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    poolInfo.maxSets = static_cast<u32>(imageCount);

    m_createDescriptorPool(m_vulkanDevice->GetDevice(), &poolInfo, nullptr,
                           &m_vulkanDescriptorPool);

}

VkDescriptorSet ZenithVK::Graphics::DescriptorSet::allocateDescriptorSet() {
    VkDescriptorSet singleSet;

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_vulkanDescriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_vulkanTextureDescriptorSetLayout;

    m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &allocInfo,
                             &singleSet);

    return singleSet;
}

void ZenithVK::Graphics::DescriptorSet::allocateDescriptorSets() {

    // camera sets
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    m_cameraDescriptorSets.resize(imageCount);
    std::vector<VkDescriptorSetLayout> camera_layouts(imageCount, m_vulkanCameraDescriptorSetLayout);

    VkDescriptorSetAllocateInfo cameraAllocInfo{};
    cameraAllocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    cameraAllocInfo.descriptorPool = m_vulkanDescriptorPool;
    cameraAllocInfo.descriptorSetCount = static_cast<u32>(imageCount);
    cameraAllocInfo.pSetLayouts = camera_layouts.data();

    m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &cameraAllocInfo,
                             m_cameraDescriptorSets.data());

    // transform sets
    m_transformDescriptorSets.resize(imageCount);
    std::vector<VkDescriptorSetLayout> transform_layouts(imageCount, m_vulkanTransformDescriptorSetLayout);

    VkDescriptorSetAllocateInfo transformAllocInfo{};
    transformAllocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    transformAllocInfo.descriptorPool = m_vulkanDescriptorPool;
    transformAllocInfo.descriptorSetCount = static_cast<u32>(imageCount);
    transformAllocInfo.pSetLayouts = transform_layouts.data();

    m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &transformAllocInfo,
                             m_transformDescriptorSets.data());
}

void
ZenithVK::Graphics::DescriptorSet::bindCameraSets(UniformBuffer* cameraUbo) {
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    std::vector<VkDescriptorBufferInfo> cameraBufferInfos(imageCount);
    VkWriteDescriptorSet descriptorWrite{};

    for (u32 i = 0; i < imageCount; ++i) {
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
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    std::vector<VkDescriptorBufferInfo> transformBufferInfos(imageCount);
    VkWriteDescriptorSet descriptorWrite{};

    for (u32 i = 0; i < imageCount; ++i) {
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

