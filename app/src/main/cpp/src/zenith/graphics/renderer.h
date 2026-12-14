#pragma once

#include "core/engine.h"
#include "graphics/renderer_config.h"
#include "graphics/engine_config.h"
#include "graphics/scene_manager.h"
#include "graphics/input/camera_input.h"
#include "telemetry/telemetry.h"

#include <array>
#include <atomic>

// forward declarations
namespace ZenithVK::Android {
    class Surface;
}

namespace ZenithVK::Graphics {
    class Instance;
    class PhysicalDevice;
    class Device;
    class Swapchain;
    class Pipeline;
    class CommandBuffer;
    class DescriptorSet;
    class Renderable;
    class Scene;
}

namespace ZenithVK::Graphics {
    class Renderer {
    public:
        Renderer(ANativeWindow* window, const std::string& assetDirectory,
                 const EngineConfig& config = EngineConfig{});
        ~Renderer();

        void renderer();
        /// Scene id the renderer has actually published; queried by the editor UI.
        [[nodiscard]] u32 getActiveScene() const noexcept { return static_cast<u32>(m_scenes.Active()); }

        /// Virtual joystick state forwarded from the Android input thread: left stick moves, right
        /// stick looks. The values are normalized offsets; CameraInput carries them to the render
        /// thread, so the callback never touches scene state directly.
        void onSticks(float leftX, float leftY, float rightX, float rightY);
        /// Requests a surface-extent change. Safe from the Android thread; applied on the render thread.
        void requestSurfaceResize(int width, int height) noexcept;
        /// Clears both sticks, used on cancel, pause and focus loss.
        void resetSticks();

        /// Requests a runtime scene switch. Safe from any thread; the render thread applies it at a
        /// frame boundary. Unknown ids are ignored.
        void requestScene(u32 sceneId) noexcept;

        /// Last telemetry snapshot published by the render thread. Safe from any thread; the returned
        /// value is a copy. Before the first publication the snapshot reports Starting with every
        /// source unavailable.
        [[nodiscard]] Telemetry::TelemetrySnapshot GetTelemetrySnapshot() const noexcept;

    private:
        /// Fixed-window presentation timing. Intervals are measured between accepted presentations;
        /// CPU prep/record spans live in FrameMetrics and are never mixed with the interval.
        struct TimingWindow {
            static constexpr u32 CAPACITY = 120;
            std::array<double, CAPACITY> intervals{};
            u32 intervalCount = 0;
            u32 intervalNext = 0;
            double intervalSum = 0.0;
            double lastIntervalMs = 0.0;
        };

        void initialize();
        bool createSwapchainResources(SceneId sceneId);
        // Builds only the scene content against the existing generation, or null on failure.
        std::unique_ptr<Scene> createSceneContent(SceneId sceneId, Pipeline* pipeline,
                                                  DescriptorSet* descriptors, Swapchain* swapchain,
                                                  CommandBuffer* commandBuffers);
        bool rebuildSceneContent(SceneId sceneId);
        void logMemoryBudget();
        void recordFrameTiming(std::chrono::steady_clock::time_point presentedAt) noexcept;
        void maybePublishTelemetry() noexcept;
        void publishTelemetry(bool force) noexcept;
        [[nodiscard]] Telemetry::TelemetrySnapshot buildTelemetrySnapshot() const noexcept;
        bool recreateSwapchain();
        bool recreateSwapchain(SceneId scene);
        bool swapchainNeedsRecreation(bool& fullQuery);
        [[nodiscard]] VkExtent2D windowExtent() const;
        void runFrames();
        void releaseResources() noexcept;
        ANativeWindow* m_window;
        std::string m_assetDirectory;
        // Renderer preferences received at construction and forwarded to every negotiating subsystem.
        EngineConfig m_config;
        // Values the device granted for the current swapchain generation, refreshed on every recreation.
        RendererConfig::Negotiated m_negotiated;
        // Uploaded configuration, kept so a scene switch can restore stress parameters.
        SceneManager m_scenes;
        // Nanoseconds of the last accepted switch request, measured on the requesting thread.
        std::atomic<long long> m_sceneRequestNanos{0};
        std::atomic<int> m_pendingSurfaceWidth{0};
        std::atomic<int> m_pendingSurfaceHeight{0};
        std::atomic<bool> m_hasPendingSurfaceResize{false};
        // Extent of the generation currently alive, to ignore duplicate or zero-size requests.
        VkExtent2D m_lastSurfaceExtent{};
        // First successful frame after a switch, to report time-to-first-submission.
        std::chrono::steady_clock::time_point m_switchCompletedAt{};
        bool m_logFirstFrameAfterSwitch = false;
        // Effective swapchain generations created since startup, to prove content switches do not add one.
        u64 m_swapchainRecreations = 0;
        /* vulkan renderer components */
        std::unique_ptr<Instance> m_vulkanInstance;
        std::unique_ptr<Android::Surface> m_vulkanSurfaceInstance;
        std::unique_ptr<PhysicalDevice> m_vulkanPhysicalDeviceInstance;
        std::unique_ptr<Device> m_vulkanDeviceInstance;
        std::unique_ptr<Swapchain> m_vulkanSwapchainInstance;
        std::unique_ptr<Pipeline> m_vulkanPipelineInstance;
        std::unique_ptr<CommandBuffer> m_vulkanCommandBufferInstance;
        std::unique_ptr<DescriptorSet> m_descriptorSetsInstance;
        std::unique_ptr<Scene> m_scene;

        /* render thread */
        std::thread m_renderThread;
        std::atomic<bool> m_running;

        // Stick offsets are produced on the UI thread and consumed by the render thread.
        CameraInput m_cameraInput;

        // Telemetry: sources stay on the render thread; only the published copy is shared. The render
        // thread builds a snapshot at most every Publisher::PUBLISH_INTERVAL and on state changes.
        Telemetry::Publisher m_telemetryPublisher;
        Telemetry::LifecycleState m_lifecycle = Telemetry::LifecycleState::Starting;
        Telemetry::MemoryInfo m_memoryInfo{};
        bool m_memoryInfoAvailable = false;
        const std::chrono::steady_clock::time_point m_startedAt = std::chrono::steady_clock::now();
        TimingWindow m_timing;
        std::chrono::steady_clock::time_point m_lastPresentedAt{};
        bool m_hasPresentedAt = false;
        u64 m_presentedFrames = 0;
        u64 m_failedFrames = 0;
        u64 m_sceneSwitches = 0;
        u64 m_sceneSwitchFailures = 0;
        u64 m_sceneSwitchRejections = 0;
        bool m_runtimeFailed = false;

    };
}

