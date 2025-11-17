#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Swapchain;
    class UniformBuffer;
    class TextureLoader;
}

namespace ZenithVK::Graphics {
    class DescriptorSet {
    public:
        DescriptorSet(Device* device, Swapchain* swapchain, UniformBuffer* uniformBuffer, TextureLoader* texture);
        ~DescriptorSet();

        VkDescriptorSetLayout& GetDescriptorSetLayout() {
            return m_vulkanDescriptorSetLayout;
        }

        VkDescriptorSet GetDescriptorSet(u32 index) {
            return m_vulkanDescriptorSets[index];
        }

    private:
        void createDescriptorSetLayout();
        void createDescriptorPool();
        void createDescriptorSets();

        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapChain;
        TextureLoader* m_textureLoader;

        VkDescriptorSetLayout m_vulkanDescriptorSetLayout;
        VkDescriptorPool m_vulkanDescriptorPool;
        std::vector<VkDescriptorSet> m_vulkanDescriptorSets;

        UniformBuffer* m_uboBuffers;

        // functions
        PFN_vkCreateDescriptorSetLayout m_createDescriptorSetLayout = nullptr;
        PFN_vkDestroyDescriptorSetLayout m_destroyDescriptorSetLayout = nullptr;
        PFN_vkCreateDescriptorPool m_createDescriptorPool = nullptr;
        PFN_vkAllocateDescriptorSets m_allocateDescriptorSets = nullptr;
        PFN_vkDestroyDescriptorPool m_destroyDescriptorPool = nullptr;
        PFN_vkUpdateDescriptorSets m_updateDescriptorSets = nullptr;
    };
}