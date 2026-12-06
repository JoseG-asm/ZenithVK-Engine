#pragma once

#include "core/engine.h"

#include "graphics/pipelines/shader.h"

#include <vector>

// forward declarations
namespace ZenithVK::Graphics {
    class Renderable;
    class Device;
    class Pipeline;
    class DescriptorSet;
    class Swapchain;
    class CommandBuffer;
    class Entity;
    struct Transform;
    // struct Vertex;
    class Sampler2D;
    class TextureLoader;
    class MeshManager;
    class Camera;
    class CommandEncoder;

    template<typename T>
    class ComponentManager;
}

namespace ZenithVK::Graphics {
    class Scene {
    public:
        Scene(Pipeline* pipeline, DescriptorSet* sets, Swapchain* swapchain, Device* device, CommandBuffer* commandBuffer);
        ~Scene();

        Scene(const Scene&) = delete;
        Scene& operator=(const Scene&) = delete;
        Scene(Scene&&) = delete;
        Scene& operator=(Scene&&) = delete;

        void computeDeltaDeviation();

        [[nodiscard]] VkResult drawScene();

        void addObject(std::pair<std::string, std::unique_ptr<Renderable>> renderable);

        Renderable* GetObject(std::string tag);

        void update(float deltaTime, const std::function<void(float deltaTime, Scene*)>& onUpdate);

        EntityID newEntity();

        template<class T>
        void addComponent(EntityID entityId, std::variant<std::string, std::vector<Vertex>> optionals = {});

        // getters
        template<class T>
        T* GetComponent(EntityID entityId);

        float GetDeltaDeviation() {
            return m_deltaTime.count();
        }

    private:
        VkResult abortAcquiredFrame(VkResult result, const char* operation, u32 imageIndex);
        void destroyFrameSynchronization() noexcept;

        // contexts
        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        CommandBuffer* m_commandBuffers;
        Pipeline* m_staticObjectsPipeline;
        DescriptorSet* m_objectDescriptorSets;

        // objects
        std::unordered_map<std::string, std::unique_ptr<Renderable>> m_renderablesMap;
        std::vector<VkCommandBuffer> m_secondaryBuffersPerFrame;

        // misc
        /* calc delta time */
        std::chrono::high_resolution_clock::time_point m_lastTime;
        std::chrono::high_resolution_clock::time_point m_actualTime;
        std::chrono::duration<float> m_deltaTime;

        // swapchain current image index
        u32 m_swapChainImageIndex = 0;

        // synchronization
        static const int MAX_FRAMES_IN_FLIGHT = 2; // double buffer

        std::vector<VkSemaphore> m_renderFinishedSemaphores; // One per swapchain image.
        VkSemaphore m_imageAvailableSemaphores[MAX_FRAMES_IN_FLIGHT]{};
        VkFence m_inFlightFences[MAX_FRAMES_IN_FLIGHT]{};

        // current frame in process
        size_t m_currentFrame = 0;

        // ecs system
        std::unique_ptr<Entity> m_entityManager;
        std::vector<EntityID> m_entities;

        // components
        std::unique_ptr<ComponentManager<Transform>> m_transforms;
        std::unique_ptr<ComponentManager<Sampler2D>> m_samplers;
        std::unique_ptr<ComponentManager<TextureLoader>> m_textures;
        std::unique_ptr<ComponentManager<MeshManager>> m_meshes;
        std::unique_ptr<ComponentManager<Camera>> m_cameras;
        std::unique_ptr<ComponentManager<CommandEncoder>> m_commandEncoders;

        // functions
        PFN_vkDestroySemaphore m_destroySemaphore = nullptr;
        PFN_vkCreateSemaphore m_createSemaphore = nullptr;
        PFN_vkCreateFence m_createFence = nullptr;
        PFN_vkDestroyFence m_destroyFence = nullptr;
        PFN_vkResetFences m_resetFences = nullptr;
        PFN_vkWaitForFences m_waitForFences = nullptr;

    };
}
