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
    struct DrawResources;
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

        UniformBuffer* GetCameraBuffer();
        UniformBuffer* GetTransformBuffer();
        VkCommandBuffer prepareDraw(u32 imageIndex);

        void SetTransform(std::unique_ptr<Transform>&& transform);

        // draw commands
        void recordCommands(u32 imageIndex);

        // update renderable
        void update(u32 imageIndex);

    private:
        DrawResources drawResources() const;
        // contexts
        Device* m_vulkanDevice;

        // object texture
        std::unique_ptr<Sampler2D> m_textureSampler;
        std::unique_ptr<TextureLoader> m_objectTexture;

        // transform
        std::unique_ptr<Transform> m_objectTransform;

        std::unique_ptr<Camera> m_objectCamera;

        // mesh
        std::unique_ptr<MeshManager> m_mesh;

        std::unique_ptr<CommandEncoder> m_commandEncoder;

    };
}