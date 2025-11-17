#include "descriptorset.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/textures/texture.h"
#include "graphics/buffers/buffer.h"
#include "graphics/pipelines/shader.h"
#include "graphics/util.h"
#include "graphics/driver.h"
#include <android/log.h>


ZenithVK::Graphics::DescriptorSet::DescriptorSet(ZenithVK::Graphics::Device *device,
                                                 Swapchain *swapchain, UniformBuffer *uniformBuffer,
                                                 TextureLoader *texture)
        : m_vulkanDevice(device), m_vulkanSwapChain(swapchain), m_uboBuffers(uniformBuffer),
          m_textureLoader(texture) {
    m_createDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorSetLayout>("vkCreateDescriptorSetLayout");
    m_destroyDescriptorSetLayout = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyDescriptorSetLayout>("vkDestroyDescriptorSetLayout");
    m_createDescriptorPool = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkCreateDescriptorPool>("vkCreateDescriptorPool");
    m_allocateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkAllocateDescriptorSets>("vkAllocateDescriptorSets");
    m_destroyDescriptorPool = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDestroyDescriptorPool>("vkDestroyDescriptorPool");
    m_updateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkUpdateDescriptorSets>("vkUpdateDescriptorSets");


    createDescriptorSetLayout();
    createDescriptorPool();
    createDescriptorSets();
}

ZenithVK::Graphics::DescriptorSet::~DescriptorSet() {
    m_destroyDescriptorPool(m_vulkanDevice->GetDevice(), m_vulkanDescriptorPool, nullptr);
    m_destroyDescriptorSetLayout(m_vulkanDevice->GetDevice(), m_vulkanDescriptorSetLayout, nullptr);
}

void ZenithVK::Graphics::DescriptorSet::createDescriptorSetLayout() {
    VkDescriptorSetLayoutBinding samplerLayoutBinding{};
    samplerLayoutBinding.binding = 1;
    samplerLayoutBinding.descriptorCount = 1;
    samplerLayoutBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    samplerLayoutBinding.pImmutableSamplers = nullptr;
    samplerLayoutBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutBinding uboLayoutBinding{};
    uboLayoutBinding.binding = 0;
    uboLayoutBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    uboLayoutBinding.descriptorCount = 1;
    uboLayoutBinding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    uboLayoutBinding.pImmutableSamplers = nullptr;

    std::array<VkDescriptorSetLayoutBinding, 2> bindings = {uboLayoutBinding, samplerLayoutBinding};
    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = static_cast<uint32_t>(bindings.size());
    layoutInfo.pBindings = bindings.data();

    m_createDescriptorSetLayout(m_vulkanDevice->GetDevice(), &layoutInfo, nullptr,
                                &m_vulkanDescriptorSetLayout);

}

void ZenithVK::Graphics::DescriptorSet::createDescriptorPool() {
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;

    std::array<VkDescriptorPoolSize, 2> poolSizes{};
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSizes[0].descriptorCount = static_cast<uint32_t>(imageCount);
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSizes[1].descriptorCount = static_cast<uint32_t>(imageCount);

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    poolInfo.maxSets = static_cast<uint32_t>(imageCount);

    m_createDescriptorPool(m_vulkanDevice->GetDevice(), &poolInfo, nullptr,
                           &m_vulkanDescriptorPool);

}

void ZenithVK::Graphics::DescriptorSet::createDescriptorSets() {
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    m_vulkanDescriptorSets.resize(imageCount);
    std::vector<VkDescriptorSetLayout> layouts(imageCount, m_vulkanDescriptorSetLayout);

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_vulkanDescriptorPool;
    allocInfo.descriptorSetCount = static_cast<uint32_t>(imageCount);
    allocInfo.pSetLayouts = layouts.data();

    m_allocateDescriptorSets(m_vulkanDevice->GetDevice(), &allocInfo,
                             m_vulkanDescriptorSets.data());


    std::vector<VkDescriptorBufferInfo> bufferInfos(imageCount);
    std::vector<VkDescriptorImageInfo> imageInfos(imageCount);
    std::vector<VkWriteDescriptorSet> descriptorWrites(2);

    for (uint32_t i = 0; i < imageCount; ++i) {
        auto buffer = m_uboBuffers->GetUboBuffer(i);
        bufferInfos[i].buffer = buffer->GetBuffer();
        bufferInfos[i].offset = 0;
        bufferInfos[i].range = sizeof(Vertex::UniformBufferObject);

        imageInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageInfos[i].imageView = m_textureLoader->GetTextureImageView();
        imageInfos[i].sampler = m_textureLoader->GetTextureSampler();

        descriptorWrites[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[0].dstSet = m_vulkanDescriptorSets[i];
        descriptorWrites[0].dstBinding = 0;
        descriptorWrites[0].dstArrayElement = 0;
        descriptorWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        descriptorWrites[0].descriptorCount = 1;
        descriptorWrites[0].pBufferInfo = &bufferInfos[i];

        descriptorWrites[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[1].dstSet = m_vulkanDescriptorSets[i];
        descriptorWrites[1].dstBinding = 1;
        descriptorWrites[1].dstArrayElement = 0;
        descriptorWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        descriptorWrites[1].descriptorCount = 1;
        descriptorWrites[1].pImageInfo = &imageInfos[i];

        m_updateDescriptorSets(
                m_vulkanDevice->GetDevice(),
                static_cast<uint32_t>(descriptorWrites.size()),
                descriptorWrites.data(),
                0,
                nullptr
        );
    }
}
