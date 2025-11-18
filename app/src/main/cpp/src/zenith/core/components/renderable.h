#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Device;
    class CommandBuffer;

    // contains some helpers to texture creation
    class Swapchain;
    class TextureLoader;
    class Pipeline;
    class Transform;
    struct PushTransformData;
    class VertexBuffer;
    class UniformBuffer;
    class DescriptorSet;
}

namespace ZenithVK::Graphics {
    struct SecondaryCommandBuffer {
        VkCommandBuffer commandBuffer{nullptr};
        bool recorded = false;
        bool dirty = false;
        u32 imageIndex = 0;
    };

    class Renderable {
    public:
        Renderable(Pipeline* pipeline, DescriptorSet* sets, Swapchain* swapchain, Device* device, CommandBuffer* commandBuffer, const std::string& texturePath);
        ~Renderable();

        VkCommandBuffer GetSecondaryCommandBuffer() {
            return m_objectDrawCommands->commandBuffer;
        }

        void setTransform(std::unique_ptr<Transform> transform);

        void rotate(glm::vec3 rotation);

        // draw commands
        void recordCommands(u32 imageIndex);

        // update renderable
        void update(float deltaTime, u32 imageIndex);

    private:
        // contexts
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        CommandBuffer* m_commandBuffers;
        Pipeline* m_staticObjectsPipeline;
        DescriptorSet* m_objectDescriptorSets;

        // object texture
        std::unique_ptr<TextureLoader> m_objectTexture;

        // transform
        std::unique_ptr<Transform> m_objectTransform;

        // constant data
        std::unique_ptr<PushTransformData> m_pushData;

        // vertices buffer
        std::unique_ptr<VertexBuffer> m_vertexBuffer;

        // global mvp matrix uniform buffer for now
        std::unique_ptr<UniformBuffer> m_globalCameraUbo;

        // functions
        PFN_vkCmdBindDescriptorSets m_cmdBindDescriptorSets = nullptr;
        PFN_vkCmdBindVertexBuffers m_cmdBindVertexBuffers = nullptr;
        PFN_vkResetCommandBuffer m_resetCommandBuffer = nullptr;
        PFN_vkCmdDraw m_cmdDraw = nullptr;
        PFN_vkFreeCommandBuffers m_freeCommandBuffers = nullptr;
        PFN_vkEndCommandBuffer m_endCommandBuffer = nullptr;
        PFN_vkBeginCommandBuffer m_beginCommandBuffer = nullptr;
        PFN_vkAllocateCommandBuffers m_allocateCommandBuffers = nullptr;
        PFN_vkCmdPushConstants m_cmdPushConstants = nullptr;

        // draw commands
        std::unique_ptr<SecondaryCommandBuffer> m_objectDrawCommands;
    };
}