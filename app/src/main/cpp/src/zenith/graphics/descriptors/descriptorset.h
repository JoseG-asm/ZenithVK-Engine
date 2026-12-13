#pragma once

#include "core/engine.h"

#include <unordered_map>
#include <vector>

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class Swapchain;
    class UniformBuffer;
    class TextureLoader;
    class TransformArena;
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
        /// Allocates one dynamic uniform set per image pointing at that image's transform arena buffer.
        std::vector<VkDescriptorSet> bindTransformArenaSets(TransformArena& arena);
        void releaseUniformSets(const std::vector<VkDescriptorSet>& sets) noexcept;
        void releaseTextureSet(VkDescriptorSet set) noexcept;

    private:
        // One pool covers a fixed draw budget. The list grows on demand so a scene is not limited to
        // the first budget: a pool is added when no existing pool has the requested capacity.
        struct Pool {
            VkDescriptorPool handle = VK_NULL_HANDLE;
            u32 uniformSets = 0;
            u32 textureSets = 0;
        };

        VkDescriptorSetLayout createDescriptorSetLayout(VkDescriptorType type, VkShaderStageFlags stages,
                                                        const char* operation);
        void createDescriptorPool();
        void destroyDescriptorResources() noexcept;
        Pool* poolWithCapacity(u32 uniformSets, u32 textureSets);
        Pool* poolForHandle(VkDescriptorPool pool) noexcept;
        std::vector<VkDescriptorSet> allocateUniformSets(VkDescriptorSetLayout layout);

        Device* m_vulkanDevice;
        const u32 m_imageCount;

        VkDescriptorSetLayout m_vulkanCameraDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorSetLayout m_vulkanTransformDescriptorSetLayout = VK_NULL_HANDLE;
        VkDescriptorSetLayout m_vulkanTextureDescriptorSetLayout = VK_NULL_HANDLE;
        std::vector<Pool> m_vulkanDescriptorPools;
        // Every allocated set is tracked with the pool that owns it so it can be freed correctly.
        std::unordered_map<VkDescriptorSet, VkDescriptorPool> m_setPools;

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
