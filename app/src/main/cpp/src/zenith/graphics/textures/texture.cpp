#include "texture.h"

#include "graphics/devices/device.h"
#include "graphics/buffers/buffer.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/descriptors/descriptorset.h"
#include "sampler2d.h"
#include "graphics/antialiasing/msaa.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::TextureLoader::TextureLoader(Device *device, DescriptorSet* descriptorSet, Sampler2D* sampler, Swapchain* swapchain, const std::string& path) : m_vulkanDevice(device), m_vulkanSwapChain(swapchain), m_textureSampler(sampler), m_textureSetFactory(descriptorSet) {
    m_destroyImage = Driver::GetDriver().GetProcAddr<PFN_vkDestroyImage>("vkDestroyImage");
    m_freeMemory = Driver::GetDriver().GetProcAddr<PFN_vkFreeMemory>("vkFreeMemory");
    m_createImageView = Driver::GetDriver().GetProcAddr<PFN_vkCreateImageView>("vkCreateImageView");
    m_destroyImageView = Driver::GetDriver().GetProcAddr<PFN_vkDestroyImageView>("vkDestroyImageView");
    m_updateDescriptorSets = ZenithVK::Graphics::Driver::GetDriver().GetProcAddr<PFN_vkUpdateDescriptorSets>("vkUpdateDescriptorSets");


    // create those buffers
    m_textureStagingBuffer = std::make_unique<Buffer>(m_vulkanDevice);

    load(path);
}

ZenithVK::Graphics::TextureLoader::~TextureLoader() {
    m_destroyImageView(m_vulkanDevice->GetDevice(), m_textureImageView, nullptr);
    m_destroyImage(m_vulkanDevice->GetDevice(), m_textureImage, nullptr);
    m_freeMemory(m_vulkanDevice->GetDevice(), m_textureImageMemory, nullptr);
}

void ZenithVK::Graphics::TextureLoader::load(const std::string &texturePath) {
    int texWidth, texHeight, texChannels;
    stbi_uc* pixels = stbi_load(texturePath.c_str(), &texWidth, &texHeight, &texChannels, STBI_rgb_alpha);
    VkDeviceSize imageSize = texWidth * texHeight * 4;

    if (!pixels) {
        throw std::runtime_error("failed to load texture image!");
    }

    m_textureStagingBuffer->allocateBuffer(
            imageSize,
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            static_cast<VkMemoryPropertyFlagBits>(
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
            ),
            true
    );

    memcpy(m_textureStagingBuffer->GetMappedPtr(), pixels, imageSize);

    m_vulkanSwapChain->createImage(
            texWidth,
            texHeight,
            VK_FORMAT_R8G8B8A8_SRGB,
            VK_SAMPLE_COUNT_1_BIT,
            VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            m_textureImage,
            m_textureImageMemory
    );

    m_vulkanSwapChain->transitionImageLayout(
            m_textureImage, VK_FORMAT_R8G8B8A8_SRGB,
            VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
    );

    m_vulkanSwapChain->copyBufferToImage(
            m_textureStagingBuffer->GetBuffer(),
            m_textureImage,
            static_cast<uint32_t>(texWidth),
            static_cast<uint32_t>(texHeight)
    );

    m_vulkanSwapChain->transitionImageLayout(
            m_textureImage, VK_FORMAT_R8G8B8A8_SRGB,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
    );

    m_textureStagingBuffer.reset();

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = m_textureImage;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = VK_FORMAT_R8G8B8A8_SRGB;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;

    Util::CHECK_VK_RESULT(
            m_createImageView(m_vulkanDevice->GetDevice(), &viewInfo, nullptr, &m_textureImageView),
            "texture image view", [](){}
    );

    // bind descriptor texture set
    m_textureDescriptorSet = m_textureSetFactory->allocateDescriptorSet();
    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = m_textureImageView;
    imageInfo.sampler = m_textureSampler->GetSampler();

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_textureDescriptorSet;
    write.dstBinding = 0;
    write.dstArrayElement = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;

    m_updateDescriptorSets(
            m_vulkanDevice->GetDevice(),
            1,
            &write,
            0,
            nullptr
    );
}
