#pragma once

#include "core/engine.h"
#include "graphics/renderer_config.h"

#include <functional>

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
    struct DrawResources;
    class Camera;
    class MeshManager;
}

namespace ZenithVK::Graphics {
    class Renderable {
    public:
        Renderable(Pipeline* pipeline, DescriptorSet* sets, Swapchain* swapchain, Device* device,
                   CommandBuffer* commandBuffer, const std::string& texturePath,
                   const RendererConfig& config);
        ~Renderable();

        Transform* GetTransform() {
            return m_objectTransform.get();
        }

        UniformBuffer* GetCameraBuffer();
        UniformBuffer* GetTransformBuffer();

        // Writes the camera and model uniforms for the acquired image. Recording itself is
        // owned by the scene, which batches every draw into one buffer per image.
        void updateUniforms(u32 imageIndex);

        void SetTransform(std::unique_ptr<Transform>&& transform);

        // The scene installs this so replacing the transform can drop its cached recordings.
        void setInvalidationCallback(std::function<void()> callback);

        // Resolves the component handles that a draw needs.
        DrawResources drawResources() const;

    private:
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

        std::function<void()> m_invalidateRecordings;

        // requested renderer preferences used to create this object's sampler
        RendererConfig::Requested m_config;

    };
}