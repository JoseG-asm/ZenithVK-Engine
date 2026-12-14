#pragma once

#include "core/engine.h"

#include "graphics/pipelines/shader.h"
#include "graphics/engine_config.h"
#include "graphics/synchronization/retirement_queue.h"
#include "telemetry/telemetry_types.h"

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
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
    class UniformBuffer;
    class BufferArena;
    class TransformArena;
    class CameraInput;
    class CameraController;

    template<typename T>
    class ComponentManager;
}

namespace ZenithVK::Graphics {
    class Scene {
    public:
        Scene(Pipeline* pipeline, DescriptorSet* sets, Swapchain* swapchain, Device* device,
              CommandBuffer* commandBuffer, const std::string& assetDirectory, const EngineConfig& config,
              SceneId sceneId = SceneId::Scene1,
              CameraInput* cameraInput = nullptr);
        ~Scene();

        Scene(const Scene&) = delete;
        Scene& operator=(const Scene&) = delete;
        Scene(Scene&&) = delete;
        Scene& operator=(Scene&&) = delete;

        [[nodiscard]] VkResult drawScene(const std::atomic<bool>& running, const std::function<void(Scene&)>& onUpdate);

        // Waits for every pending present fence. Renderer::recreateSwapchain and releaseResources
        // call this after vkDeviceWaitIdle and before destroying the scene's synchronization
        // objects; a false result means the caller must keep the whole device generation alive.
        [[nodiscard]] bool waitForPresentation() noexcept;

        void addObject(std::pair<std::string, std::unique_ptr<Renderable>> renderable);
        bool removeObject(const std::string& tag);

        Renderable* GetObject(const std::string& tag);

        EntityID newEntity();
        bool removeEntity(EntityID entityId);

        template<class T>
        void addComponent(EntityID entityId, std::variant<std::string, std::vector<Vertex>> optionals = {});

        // getters
        template<class T>
        T* GetComponent(EntityID entityId);

        /// Frame slots actually allocated for this generation (requested value clamped to the image count).
        [[nodiscard]] u32 GetFramesInFlight() const noexcept {
            return m_framesInFlight;
        }

        /// Camera pose, preserved across surface-driven generation rebuilds.
        [[nodiscard]] glm::vec3 GetCameraPosition() const;
        [[nodiscard]] glm::vec3 GetCameraForward() const;
        void SetCameraPose(glm::vec3 position, glm::vec3 forward);

        /// Effective pacing target: zero when pacing is off or present wait is unavailable.
        [[nodiscard]] u32 GetMaxPresentsInFlight() const noexcept {
            return m_maxPresentsInFlight;
        }

        /// Device-local arena that backs every mesh of this scene generation.
        [[nodiscard]] BufferArena& GetMeshArena() const noexcept {
            return *m_meshArena;
        }

        /// Frame interval published by the renderer; only the opt-in stress animation reads it.
        void SetFrameDeltaTime(float deltaTime) noexcept {
            m_frameDeltaTime = deltaTime;
        }

        /// Counters and CPU spans for the last frame whose presentation was accepted. Unavailable
        /// until this scene presents once, so a freshly built scene never reports the old content.
        [[nodiscard]] Telemetry::Metric<Telemetry::FrameMetrics> GetLastFrameMetrics() const noexcept {
            return {m_lastFrameMetrics, m_hasLastFrameMetrics};
        }

    private:
        struct PresentFence {
            VkFence handle = VK_NULL_HANDLE;
            bool pending = false;
        };

        VkResult waitForImageSubmission(u32 imageIndex, const std::atomic<bool>& running);
        VkResult preparePresentFence(u32 imageIndex, const std::atomic<bool>& running);
        void completeSubmission(size_t slot);
        void prepareDraws(u32 imageIndex);
        Camera* cameraFor(EntityID id);
        void waitForDraws();
        void invalidateEntityDraws();
        // Frees a detached object's resources only after the frame slots that may read them retire.
        void releaseDeferred(std::unique_ptr<Renderable> removed);
        // Opt-in churn stress: creates and retires meshes while frames are in flight.
        void churnStressMeshes();
        // Opt-in stress layout: automatic framing of the cube grid. The camera itself is scene-wide.
        void buildStressLayout();
        VkResult abortAcquiredFrame(VkResult result, const char* operation, u32 imageIndex,
                                    const std::atomic<bool>& running);
        bool retirePresentFence(PresentFence& present) noexcept;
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

        // synchronization
        // Frame slots are allocated from RendererConfig::requested.maxFramesInFlight, clamped to the
        // swapchain image count. Frame slots and swapchain images are independent indices.
        u32 m_framesInFlight = 2;

        std::vector<VkSemaphore> m_renderFinishedSemaphores; // One per swapchain image.
        std::vector<PresentFence> m_presentFences;
        std::vector<VkSemaphore> m_imageAvailableSemaphores;
        std::vector<VkFence> m_inFlightFences;
        // Drains an abandoned acquire without touching the slot's in-flight fence.
        VkFence m_acquireDrainFence = VK_NULL_HANDLE;
        std::vector<std::optional<u32>> m_submittedImages;

        // Optional pacing: ids of presents the presentation engine has not retired yet. Empty when
        // pacing is disabled, which is the default and costs no work in the frame loop.
        u32 m_maxPresentsInFlight = 0;
        std::deque<u64> m_outstandingPresents;
        bool m_presentWaitFailureLogged = false;

        // Opt-in stress scene counter: only advances when stress draws are configured, so the normal
        // path costs nothing.
        u32 m_stressFrame = 0;
        bool m_stressLogged = false;

        // Stress scene: one shared unit cube on a centered XY grid (Z is up). The camera is the scene-wide
        // free-fly controller and is independent of this harness.
        bool m_stressLayoutReady = false;
        glm::ivec3 m_stressGrid{1, 1, 1};
        float m_stressSpacing = 1.4f;
        float m_stressRadius = 1.0f;
        float m_stressTime = 0.0f;
        float m_frameDeltaTime = 0.0f;
        // Retirement work drained by completeSubmission; consumed by the benchmark prepare split.
        double m_retireMs = 0.0;
        // Last structural result, reused while the recording cache stays valid.
        u32 m_cachedObjects = 0;
        u32 m_cachedInstances = 0;
        u32 m_cachedDraws = 0;
        u32 m_cachedGroups = 0;
        u32 m_cachedDescriptorBinds = 0;
        u32 m_cachedBufferBinds = 0;
        u32 m_cachedTriangles = 0;
        // Filled while a frame is prepared; committed only after its present is accepted.
        Telemetry::FrameMetrics m_pendingFrameMetrics{};
        Telemetry::FrameMetrics m_lastFrameMetrics{};
        bool m_hasLastFrameMetrics = false;

        // Opt-in churn stress: meshes kept alive for a few frames, then released through the
        // retirement queue. Empty in the default configuration.
        struct ChurnMesh {
            std::unique_ptr<MeshManager> mesh;
            u32 age = 0;
        };
        std::vector<ChurnMesh> m_churnMeshes;
        u32 m_churnCreated = 0;
        u32 m_churnRetired = 0;
        bool m_churnLogged = false;

        // current frame in process
        size_t m_currentFrame = 0;

        // ecs system
        std::unique_ptr<Entity> m_entityManager;
        std::vector<EntityID> m_entities;
        std::optional<EntityID> m_defaultCamera;
        std::string m_assetDirectory;

        // renderer preferences used when the scene creates samplers for entities
        EngineConfig m_config;
        SceneId m_sceneId = SceneId::Scene1;
        // Stress preset, kept independently so it survives while Scene 1 is active.
        StressSceneConfig m_stressConfig;
        // Virtual joystick state; null when the scene is built without one. The controller consumes it
        // once per frame, so neither the demo nor the stress scene owns the input policy.
        CameraInput* m_cameraInput = nullptr;
        // Free-fly camera shared by the demo and the stress scene. The stress harness only frames it.
        std::unique_ptr<CameraController> m_cameraController;

        // Shared per-image resources. Declared before the component managers so the arena outlives
        // every MeshManager and the camera buffer outlives the descriptor sets that reference it.
        std::unique_ptr<UniformBuffer> m_cameraBuffer;
        std::unique_ptr<BufferArena> m_meshArena;
        // Declared after the arena so its destructor returns the slices before the arena dies.
        std::unique_ptr<MeshManager> m_stressMesh;
        // One matrix per stress object, filled in the animation loop and written to the arena in a single
        // contiguous run. Allocated once when the stress scene is configured.
        std::vector<glm::mat4> m_stressMatrices;
        std::unique_ptr<TransformArena> m_transformArena;

        // Resources replaced while the GPU may still read them; drained by completeSubmission.
        RetirementQueue m_retirements;
        std::vector<VkDescriptorSet> m_cameraSets;
        std::vector<VkDescriptorSet> m_transformSets;

        // components
        std::unique_ptr<ComponentManager<Transform>> m_transforms;
        std::unique_ptr<ComponentManager<Sampler2D>> m_samplers;
        std::unique_ptr<ComponentManager<TextureLoader>> m_textures;
        std::unique_ptr<ComponentManager<MeshManager>> m_meshes;
        std::unique_ptr<ComponentManager<Camera>> m_cameras;

        // One recorder for the whole scene: every draw of an image lands in one secondary buffer.
        std::unique_ptr<CommandEncoder> m_commands;

        // functions
        PFN_vkDestroySemaphore m_destroySemaphore = nullptr;
        PFN_vkCreateSemaphore m_createSemaphore = nullptr;
        PFN_vkCreateFence m_createFence = nullptr;
        PFN_vkDestroyFence m_destroyFence = nullptr;
        PFN_vkResetFences m_resetFences = nullptr;
        PFN_vkWaitForFences m_waitForFences = nullptr;

    };
}
