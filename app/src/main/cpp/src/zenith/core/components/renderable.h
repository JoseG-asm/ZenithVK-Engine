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
    class VertexBuffer;
    class UniformBuffer;
    class DescriptorSet;
    class Sampler2D;
    class CommandEncoder;
    class Camera;
    class MeshManager;
}

namespace ZenithVK::Graphics {
    class Renderable {
    public:
        Renderable(Pipeline* pipeline, DescriptorSet* sets, Swapchain* swapchain, Device* device, CommandBuffer* commandBuffer, const std::string& texturePath);
        ~Renderable();

        VkCommandBuffer GetSecondaryCommandBuffer(u32 imageIndex);

        Transform* GetTransform() {
            return m_objectTransform.get();
        }

        UniformBuffer* GetCameraBuffer() {
            return m_cameraUboBuffer;
        }

        UniformBuffer* GetTransformBuffer() {
            return m_transformUboBuffer;
        }

        void SetTransform(std::unique_ptr<Transform>&& transform);

        // draw commands
        void recordCommands(u32 imageIndex);

        // update renderable
        void update(u32 imageIndex);

    private:
        // contexts
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        CommandBuffer* m_commandBuffers;
        Pipeline* m_staticObjectsPipeline;
        DescriptorSet* m_objectDescriptorSets;

        // object texture
        std::unique_ptr<Sampler2D> m_textureSampler;
        std::unique_ptr<TextureLoader> m_objectTexture;

        // transform
        std::unique_ptr<Transform> m_objectTransform;
        UniformBuffer* m_transformUboBuffer;

        std::unique_ptr<Camera> m_objectCamera;
        UniformBuffer* m_cameraUboBuffer;

        // mesh
        std::unique_ptr<MeshManager> m_mesh;

        std::unique_ptr<CommandEncoder> m_commandEncoder;

        // functions
        PFN_vkCmdBindDescriptorSets m_cmdBindDescriptorSets = nullptr;
        PFN_vkCmdBindVertexBuffers m_cmdBindVertexBuffers = nullptr;
        PFN_vkResetCommandBuffer m_resetCommandBuffer = nullptr;
        PFN_vkCmdDraw m_cmdDraw = nullptr;
        PFN_vkFreeCommandBuffers m_freeCommandBuffers = nullptr;
        PFN_vkEndCommandBuffer m_endCommandBuffer = nullptr;
        PFN_vkBeginCommandBuffer m_beginCommandBuffer = nullptr;
        PFN_vkAllocateCommandBuffers m_allocateCommandBuffers = nullptr;
        PFN_vkWaitForFences m_waitForFences = nullptr;
        PFN_vkResetFences m_resetFences = nullptr;

    };
}