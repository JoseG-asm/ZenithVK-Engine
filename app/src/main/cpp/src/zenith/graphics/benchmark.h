#pragma once

#include "util.h"

namespace ZenithVK::Graphics::Benchmark {

#if ZENITHVK_BENCHMARK
    inline constexpr bool ENABLED = true;
#else
    inline constexpr bool ENABLED = false;
#endif

    // Composition and attachment state that changes the measured workload. It is printed with every
    // report so two runs can only be compared when these fields match.
    struct Environment {
        u32 displayWidth{};
        u32 displayHeight{};
        u32 imageWidth{};
        u32 imageHeight{};
        u32 preTransform{};
        u32 imageCount{};
        u32 presentMode{};          // negotiated VkPresentModeKHR
        u32 requestedPresentMode{}; // RendererConfig::PresentMode preference
        u32 samples{};              // negotiated coverage samples
        u32 requestedMaxSamples{};  // RendererConfig upper bound
        u32 requestedImages{};      // RendererConfig image count, 0 when automatic
        bool sampleShading{};       // sample shading effectively enabled on the pipeline
        u32 framesInFlight{};       // frame slots allocated by Scene (requested clamp included)
        u32 scene{};                // SceneId active for this window
        u32 stressObjects{};        // extra stress draws composed by Scene, 0 when off
        bool stressDynamic{};       // stress draws animate every frame
        bool stressChurn{};         // meshes are created and retired while frames are in flight
    };

    /// Preparation-stage split. Times are per frame and the module keeps a mean per report window;
    /// the counters are summed. Only a benchmark build fills it, so production pays nothing.
    struct PrepareSample {
        double retireMs = 0.0;        // RetirementQueue closures drained for the frame
        double churnMs = 0.0;         // churn mesh creation and retirement
        double collectMs = 0.0;       // building the draw candidate list
        double groupMs = 0.0;         // grouping and vkCmdDraw recording
        double animateMs = 0.0;       // matrix computation for animated objects
        double uploadSubmitMs = 0.0;  // queue submission of the synchronous upload batch
        double uploadWaitMs = 0.0;    // fence wait of the synchronous upload batch
        double arenaMs = 0.0;         // TransformArena capacity growth
        double transformMs = 0.0;     // transform arena writes
        double recordMs = 0.0;        // vkBeginCommandBuffer..vkEndCommandBuffer of the secondary
        u32 draws = 0;                // effective vkCmdDraw/vkCmdDrawIndexed calls
        u32 objects = 0;              // draw candidates collected for the frame
        u32 instances = 0;            // instances covered by those draws
        u32 groups = 0;               // draws with instanceCount greater than one
        u32 descriptorBinds = 0;      // vkCmdBindDescriptorSets calls
        u32 bufferBinds = 0;          // vertex and index buffer binds
        u32 recordings = 0;           // secondaries recorded this frame, 0 when the cache was reused
        u32 uploads = 0;              // upload batches submitted this frame
        u32 churnCreated = 0;
        u32 churnRetired = 0;
    };

    // Phases are marked in submission order; the module derives one duration per consecutive pair.
    enum class Phase : u8 {
        FrameBegin,     // entry of Scene::drawScene
        SlotFence,      // slot fence retired, GPU timing collected
        ImageAcquired,  // vkAcquireNextImageKHR returned
        ImageRetired,   // previous submission of this image retired
        PresentSlot,    // present fence of this image retired and reset
        Prepared,       // update, UBO writes, recording and command buffer end finished
        Submitted,      // vkQueueSubmit returned
        Presented,      // vkQueuePresentKHR returned
    };

#if ZENITHVK_BENCHMARK
    void SetEnvironment(const Environment& environment) noexcept;
    void Mark(Phase phase) noexcept;
    void EndFrame() noexcept;
    void AddGpuSpan(double milliseconds) noexcept;
    void AddCapabilityCheck(double milliseconds, bool fullQuery) noexcept;
    void AddPrepareSample(const PrepareSample& sample) noexcept;
#else
    inline void SetEnvironment(const Environment&) noexcept {}
    inline void Mark(Phase) noexcept {}
    inline void EndFrame() noexcept {}
    inline void AddGpuSpan(double) noexcept {}
    inline void AddCapabilityCheck(double, bool) noexcept {}
    inline void AddPrepareSample(const PrepareSample&) noexcept {}
#endif

}
