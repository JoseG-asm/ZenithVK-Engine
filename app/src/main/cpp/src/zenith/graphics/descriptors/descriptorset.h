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
        DescriptorSet(Device* device, Swapchain* swapchain);
        ~DescriptorSet();

        DescriptorSet(const DescriptorSet&) = delete;
        DescriptorSet& operator=(const DescriptorSet&) = delete;
        DescriptorSet(DescriptorSet&&) = delete;
        DescriptorSet& operator=(DescriptorSet&&) = delete;

        VkDescriptorSetLayout GetTransformDescriptorSetLayout() {
            return m_vulkanTransformDescriptorSetLayout;
        }

        VkDescriptorSetLayout& GetCameraDescriptorSetLayout() {
            return m_vulkanCameraDescriptorSetLayout;
        }

        VkDescriptorSetLayout& GetTextureDescriptorSetLayout() {
            return m_vulkanTextureDescriptorSetLayout;
        }

        VkDescriptorSet allocateDescriptorSet();
        std::vector<VkDescriptorSet> bindCameraSets(UniformBuffer* cameraUbo);
        std::vector<VkDescriptorSet> bindTransformSets(UniformBuffer* transformUbo);
        void releaseUniformSets(const std::vector<VkDescriptorSet>& sets) noexcept;
        void releaseTextureSet(VkDescriptorSet set) noexcept;

    private:
        VkDescriptorSetLayout createDescriptorSetLayout(VkDescriptorType type, VkShaderStageFlags stages,
                                                        const char* operation);
        void createDescriptorPool();
        void destroyDescriptorResources() noexcept;
        std::vector<VkDescriptorSet> bindUniformSets(UniformBuffer* buffers, VkDescriptorSetLayout layout,
                                                     bool camera);

        Device* m_vulkanDevice;
        const u32 m_imageCount;

        VkDescriptorSetLayout m_vulkanCameraDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorSetLayout m_vulkanTransformDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorSetLayout m_vulkanTextureDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorPool m_vulkanDescriptorPool = VK_NULL_HANDLE;

        u32 m_availableUniformSets = 0;
        u32 m_availableTextureSets = 0;

        // functions
        PFN_vkCreateDescriptorSetLayout m_createDescriptorSetLayout = nullptr;
        PFN_vkDestroyDescriptorSetLayout m_destroyDescriptorSetLayout = nullptr;
        PFN_vkCreateDescriptorPool m_createDescriptorPool = nullptr;
        PFN_vkAllocateDescriptorSets m_allocateDescriptorSets = nullptr;
        PFN_vkFreeDescriptorSets m_freeDescriptorSets = nullptr;
        PFN_vkDestroyDescriptorPool m_destroyDescriptorPool = nullptr;
        PFN_vkUpdateDescriptorSets m_updateDescriptorSets = nullptr;
    };
}
