/**
 * @author JoseG asm
 */
#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Buffer;
    class Swapchain;
    class Sampler2D;
    class DescriptorSet;
}

namespace ZenithVK::Graphics {
    struct TextureData {
        int width;
        int height;

        // pointer in memory to pixels
        std::vector<unsigned char> pixels;

        // texture size
        VkDeviceSize m_bytes;
    };

    class TextureLoader {
    public:
        TextureLoader(Device* device, DescriptorSet* descriptorSet, Sampler2D* sampler, Swapchain* swapchain, const std::string& path);
        ~TextureLoader();

        TextureLoader(const TextureLoader&) = delete;
        TextureLoader& operator=(const TextureLoader&) = delete;
        TextureLoader(TextureLoader&&) = delete;
        TextureLoader& operator=(TextureLoader&&) = delete;

        // getters
        VkDescriptorSet& GetTextureDescriptorSet() {
            return m_textureDescriptorSet;
        }

    private:
        void load(const std::string& texturePath);
        void releaseImage() noexcept;

        Swapchain* m_vulkanSwapChain;
        Device* m_vulkanDevice;
        Sampler2D* m_textureSampler;
        DescriptorSet* m_textureSetFactory;

        // texture staging and buffer device real
        std::unique_ptr<Buffer> m_textureStagingBuffer;
        std::unique_ptr<Buffer> m_textureDeviceBuffer;

        // texture image
        VkImage m_textureImage = VK_NULL_HANDLE;
        VkImageView m_textureImageView = VK_NULL_HANDLE;
        VkDeviceMemory m_textureImageMemory = VK_NULL_HANDLE;

        // functions
        PFN_vkDestroyImage m_destroyImage = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
        PFN_vkCreateImageView m_createImageView = nullptr;
        PFN_vkDestroyImageView m_destroyImageView = nullptr;
        PFN_vkUpdateDescriptorSets m_updateDescriptorSets = nullptr;


        // texture descriptor set
        VkDescriptorSet m_textureDescriptorSet = VK_NULL_HANDLE;
    };
}
