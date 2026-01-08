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
        void createTextureDescriptorSetLayout();
        void createCameraDescriptorSetLayout();
        void createTransformDescriptorSetLayout();
        void createDescriptorPool();

        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapChain;

        VkDescriptorSetLayout m_vulkanCameraDescriptorSetLayout;
        VkDescriptorSetLayout m_vulkanTransformDescriptorSetLayout;
        VkDescriptorSetLayout m_vulkanTextureDescriptorSetLayout;
        VkDescriptorPool m_vulkanDescriptorPool;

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