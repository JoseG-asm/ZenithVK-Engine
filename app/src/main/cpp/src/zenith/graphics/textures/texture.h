#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Buffer;
    class Swapchain;
    class Sampler2D;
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
        TextureLoader(Device* device, Swapchain* swapchain);
        ~TextureLoader();

        void load(const std::string& texturePath);

        VkImageView GetTextureImageView() {
            return m_textureImageView;
        };

        VkSampler GetTextureSampler() {
            return m_textureSamplerBase;
        }

    private:
        Swapchain* m_vulkanSwapChain;
        Device* m_vulkanDevice;

        // texture staging and buffer device real
        std::unique_ptr<Buffer> m_textureStagingBuffer;
        std::unique_ptr<Buffer> m_textureDeviceBuffer;

        // texture image
        VkImage m_textureImage;
        VkImageView m_textureImageView;
        VkDeviceMemory m_textureImageMemory;

        // sampler
        std::unique_ptr<Sampler2D> m_textureSampler;
        VkSampler m_textureSamplerBase;

        // functions
        PFN_vkDestroyImage m_destroyImage = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
        PFN_vkCreateImageView m_createImageView = nullptr;
        PFN_vkDestroyImageView m_destroyImageView = nullptr;


    };
}
