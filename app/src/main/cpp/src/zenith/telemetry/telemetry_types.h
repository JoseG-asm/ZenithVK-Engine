#pragma once

#include "core/types.h"

#include <vulkan/vulkan.h>

#include <array>

namespace ZenithVK::Telemetry {
    /**
     * Native telemetry contract shared by the engine and the future JNI transport.
     *
     * The snapshot is a fixed-size plain struct: it owns no heap memory, has no strings or containers,
     * and is copied by value. Availability is explicit per metric so a valid zero is never confused
     * with missing information. The render thread owns every source; consumers only read published
     * copies (see Publisher).
     */
    inline constexpr u32 SCHEMA_VERSION = 1;

    /// Distinguishes a feature that the device cannot expose from one that is supported but inactive.
    enum class FeatureState : u8 {
        Unknown = 0,
        Unsupported = 1,
        Disabled = 2,
        Enabled = 3,
    };

    /// Renderer lifecycle as observed by the render thread.
    enum class LifecycleState : u8 {
        Starting = 0,
        Running = 1,
        Stopping = 2,
        Stopped = 3,
        Failed = 4,
    };

    /// Topology used by the draw submission; triangle counts follow it instead of assuming a list.
    enum class PrimitiveTopology : u8 {
        Unknown = 0,
        TriangleList = 1,
        TriangleStrip = 2,
        TriangleFan = 3,
        Other = 4,
    };

    template<typename T>
    struct Metric {
        T value{};
        bool available = false;
    };

    /// Work submitted by the last presented frame. Structural counters are reused on recording cache
    /// hits, so a hit reports the submitted workload instead of a misleading set of zeros.
    struct FrameMetrics {
        u32 objects = 0;
        u32 draws = 0;
        u32 instances = 0;
        u32 groups = 0;
        u32 triangles = 0;
        u32 descriptorBinds = 0;
        u32 bufferBinds = 0;
        u32 recordings = 0;
        u32 uploads = 0;
        u32 churnCreated = 0;
        u32 churnRetired = 0;
        /// CPU time spent updating and preparing the frame. Synchronous upload waits are excluded
        /// (reported by uploadWaitMs) so this span is not mistaken for GPU or presentation time.
        double prepareMs = 0.0;
        /// Host wait inside the upload flush. It is GPU/presentation time, not CPU preparation.
        double uploadWaitMs = 0.0;
        /// Command recording CPU span; zero with cacheHit=true means no recording was needed.
        double recordMs = 0.0;
        PrimitiveTopology topology = PrimitiveTopology::Unknown;
        bool cacheHit = false;
    };

    /// Immutable scene selection plus the preset values that shape its content.
    struct SceneInfo {
        u32 activeSceneId = 0;
        u32 stressObjects = 0;
        bool stressDynamic = false;
        bool stressChurn = false;
        bool instancingRequested = false;
    };

    /// Counters accumulated since renderer startup, separated from the per-frame values above.
    struct CumulativeCounters {
        u64 presentedFrames = 0;
        u64 failedFrames = 0;
        u64 swapchainRecreations = 0;
        u64 sceneSwitches = 0;
        u64 sceneSwitchFailures = 0;
        u64 sceneSwitchRejections = 0;
    };

    /// Surface/swapchain values for the current generation.
    struct SurfaceInfo {
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkColorSpaceKHR colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        u32 extentWidth = 0;
        u32 extentHeight = 0;
        u32 displayWidth = 0;
        u32 displayHeight = 0;
        u32 preTransform = 0;
        u32 compositeAlpha = 0;
        u32 imageCount = 0;
    };

    /// Requested renderer preferences next to the values actually negotiated for this generation.
    struct GraphicsSettings {
        u32 requestedPresentMode = 0;
        u32 requestedSwapchainImages = 0;
        u32 requestedMaxSamples = 0;
        bool requestedSampleShading = false;
        bool requestedAnisotropicFiltering = false;
        float requestedMaxAnisotropy = 0.0f;
        u32 requestedFramesInFlight = 0;
        u32 requestedMaxPresentsInFlight = 0;
        bool requestedInstancing = false;
        u32 presentMode = 0;
        u32 swapchainImages = 0;
        u32 samples = 0;
        bool sampleShading = false;
        bool anisotropicFiltering = false;
        float maxAnisotropy = 1.0f;
        u32 framesInFlight = 0;
        u32 maxPresentsInFlight = 0;
        u32 pipelineTopology = 0;
    };

    /// Device memory budget, refreshed only where the renderer already queries it during startup and
    /// the low-frequency budget report. No Vulkan call is added to the publication path.
    struct MemoryInfo {
        u32 heapCount = 0;
        u64 totalUsage = 0;
        u64 totalBudget = 0;
        std::array<u64, VK_MAX_MEMORY_HEAPS> heapUsage{};
        std::array<u64, VK_MAX_MEMORY_HEAPS> heapBudget{};
        /// VkMemoryHeapFlags per heap; consumers use them to separate device-local and host-visible
        /// memory instead of assuming heap index 0 is the GPU heap.
        std::array<u32, VK_MAX_MEMORY_HEAPS> heapFlags{};
    };

    /// Instance/device identity and the effective state of every capability the editor displays.
    struct VulkanInfo {
        u32 apiVersion = 0;
        u32 deviceApiVersion = 0;
        u32 vendorId = 0;
        u32 deviceId = 0;
        VkPhysicalDeviceType deviceType = VK_PHYSICAL_DEVICE_TYPE_OTHER;
        u32 timestampValidBits = 0;
        float timestampPeriod = 0.0f;
        char deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE]{};
        bool surfaceMaintenanceKHR = false;
        bool surfaceMaintenanceEXT = false;
        bool properties2Extension = false;
        bool validationRequested = false;
        bool validationLayerAvailable = false;
        bool validationLayerEnabled = false;
        bool debugMessengerActive = false;
        bool synchronizationValidationEnabled = false;
        FeatureState timelineSemaphores = FeatureState::Unknown;
        FeatureState presentWait = FeatureState::Unknown;
        FeatureState presentFences = FeatureState::Unknown;
        FeatureState memoryBudget = FeatureState::Unknown;
        FeatureState synchronization2 = FeatureState::Unknown;
        FeatureState sampleRateShading = FeatureState::Unknown;
        FeatureState samplerAnisotropy = FeatureState::Unknown;
        FeatureState gpuTiming = FeatureState::Unknown;
    };

    /**
     * Published telemetry. `sequence` increases on every publication and lets the transport detect a
     * fresh snapshot without comparing timestamps. Interval and FPS are measured between accepted
     * presentations; CPU preparation lives in FrameMetrics and is never mixed with the interval.
     */
    struct TelemetrySnapshot {
        u32 schemaVersion = SCHEMA_VERSION;
        u64 sequence = 0;
        LifecycleState lifecycle = LifecycleState::Starting;
        SceneInfo scene{};
        CumulativeCounters cumulative{};
        Metric<double> uptimeSeconds{};
        Metric<double> fps{};
        Metric<double> frameIntervalMs{};
        Metric<double> averageFrameIntervalMs{};
        Metric<double> gpuFrameMs{};
        Metric<FrameMetrics> frame{};
        Metric<SurfaceInfo> surface{};
        Metric<GraphicsSettings> graphics{};
        Metric<MemoryInfo> memory{};
        Metric<VulkanInfo> vulkan{};
    };

    [[nodiscard]] constexpr FeatureState ClassifyFeature(bool supported, bool enabled) noexcept {
        if (!supported) return FeatureState::Unsupported;
        return enabled ? FeatureState::Enabled : FeatureState::Disabled;
    }

    [[nodiscard]] constexpr PrimitiveTopology ClassifyTopology(VkPrimitiveTopology topology) noexcept {
        switch (topology) {
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST: return PrimitiveTopology::TriangleList;
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP: return PrimitiveTopology::TriangleStrip;
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN: return PrimitiveTopology::TriangleFan;
            default: return PrimitiveTopology::Other;
        }
    }

    /// Triangles effectively assembled from a draw's vertex or index count.
    [[nodiscard]] constexpr u32 TriangleCount(u32 vertices, VkPrimitiveTopology topology) noexcept {
        switch (topology) {
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST: return vertices / 3u;
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP:
            case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN: return vertices >= 3u ? vertices - 2u : 0u;
            default: return 0u;
        }
    }
}
