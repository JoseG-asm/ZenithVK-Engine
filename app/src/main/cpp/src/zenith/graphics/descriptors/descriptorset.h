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

        VkDescriptorSet GetCameraDescriptorSet(u32 index) {
            return m_cameraDescriptorSets[index];
        }

        VkDescriptorSet GetTransformDescriptorSet(u32 index) {
            return m_transformDescriptorSets[index];
        }

        VkDescriptorSet allocateDescriptorSet();
        void allocateDescriptorSets();

        void bindCameraSets(UniformBuffer* cameraUbo);
        void bindTransformSets(UniformBuffer* transformUbo);

    private:
        VkDescriptorSetLayout createDescriptorSetLayout(VkDescriptorType type, VkShaderStageFlags stages,
                                                        const char* operation);
        void createDescriptorPool();
        void destroyDescriptorResources() noexcept;

        Device* m_vulkanDevice;
        const u32 m_imageCount;

        VkDescriptorSetLayout m_vulkanCameraDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorSetLayout m_vulkanTransformDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorSetLayout m_vulkanTextureDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorPool m_vulkanDescriptorPool = VK_NULL_HANDLE;

        // camera sets
        std::vector<VkDescriptorSet> m_cameraDescriptorSets;

        // transform sets
        std::vector<VkDescriptorSet> m_transformDescriptorSets;

        // functions
        PFN_vkCreateDescriptorSetLayout m_createDescriptorSetLayout = nullptr;
        PFN_vkDestroyDescriptorSetLayout m_destroyDescriptorSetLayout = nullptr;
        PFN_vkCreateDescriptorPool m_createDescriptorPool = nullptr;
        PFN_vkAllocateDescriptorSets m_allocateDescriptorSets = nullptr;
        PFN_vkDestroyDescriptorPool m_destroyDescriptorPool = nullptr;
        PFN_vkUpdateDescriptorSets m_updateDescriptorSets = nullptr;
    };
}
