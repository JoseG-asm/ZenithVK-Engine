#pragma once

#include "core/types.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <stdexcept>

namespace ZenithVK::Graphics {

    /**
     * Renderer preferences requested by the host, separate from the values the device actually grants.
     *
     * The configuration is owned by `Renderer`, which receives it during initialization and forwards it to the
     * subsystems that negotiate capabilities: `Swapchain` (present mode and image count), `Msaa` (coverage
     * samples), `Pipeline` (sample shading), `Sampler2D` (anisotropic filtering) and `Scene` (frame slots, whose
     * fences and acquire semaphores are sized by `maxFramesInFlight`). It is deliberately independent
     * from build-time diagnostics (validation layers, GPU timing, benchmarking): every preference works in Debug
     * and Release, with any combination of those instruments disabled.
     *
     * The structure is immutable for the lifetime of a renderer. Changing it requires recreating the engine, so
     * there is no synchronization around it.
     */
    struct RendererConfig {
        /// Present mode request. It is a preference: the swapchain falls back to FIFO when the surface lacks it.
        enum class PresentMode : u8 {
            Fifo = 0,
            Mailbox = 1,
            Immediate = 2,
            FifoRelaxed = 3,
        };

        /// Values requested by the developer. Defaults preserve the previous renderer behavior.
        struct Requested {
            /// Requested swapchain images. 0 selects the automatic policy derived from the present mode.
            u32 swapchainImages = 0;
            /// Preferred present mode. Mailbox matches the previous automatic choice.
            PresentMode presentMode = PresentMode::Mailbox;
            /// Upper bound on coverage samples. The highest supported power of two at or below it is negotiated.
            u32 maxSamples = 64;
            /// Request full per-sample fragment shading when the device supports sample-rate shading.
            bool sampleShading = true;
            /// Request anisotropic filtering when the device supports it.
            bool anisotropicFiltering = true;
            /// Requested anisotropy level. 0 means the device maximum.
            float maxAnisotropy = 0.0f;
            /// Requested frame slots (fences and acquire semaphores). Clamped to the swapchain image count.
            u32 maxFramesInFlight = 2;
            /// Maximum presents the presentation engine may still have queued before the render loop waits
            /// for the oldest one. `0` keeps the throughput-first behavior and never waits.
            u32 maxPresentsInFlight = 0;
            /// Opt-in instanced rendering: compatible objects become one vkCmdDrawIndexed whose model
            /// matrices are read from the image transform arena. Off by default for A/B comparison. The
            /// instanced triangle.vert.spv must be regenerated before enabling it.
            bool instancing = false;

        };

        /// Values effectively granted by the device for the current swapchain generation.
        struct Negotiated {
            VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
            u32 swapchainImages = 0;
            VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
            bool sampleShading = false;
            bool anisotropicFiltering = false;
            float maxAnisotropy = 1.0f;
            /// Frame slots actually allocated: the requested count, clamped to the swapchain image count.
            u32 framesInFlight = 2;
            /// Effective pacing target: the requested value when present wait is available, otherwise 0.
            u32 maxPresentsInFlight = 0;
        };

        Requested requested{};

        /// Rejects values that have no coverage-sample bit. Call once before the renderer consumes the structure.
        void validate() const {
            switch (requested.maxSamples) {
                case 1: case 2: case 4: case 8: case 16: case 32: case 64: break;
                default: throw std::invalid_argument("RendererConfig::requested.maxSamples must be 1, 2, 4, 8, 16, 32 or 64");
            }
            if (requested.maxAnisotropy < 0.0f) {
                throw std::invalid_argument("RendererConfig::requested.maxAnisotropy must not be negative");
            }
            if (requested.maxFramesInFlight == 0) {
                throw std::invalid_argument("RendererConfig::requested.maxFramesInFlight must be at least 1");
            }
        }

        /// Coverage-sample bits allowed by the requested upper bound, used to mask device capabilities.
        [[nodiscard]] static VkSampleCountFlags sampleMask(const Requested& request) noexcept {
            return static_cast<VkSampleCountFlags>(2ull * request.maxSamples - 1ull);
        }

        /// Translates the preference into the Vulkan enumeration. Availability is checked by the swapchain.
        [[nodiscard]] static VkPresentModeKHR toVulkan(PresentMode mode) noexcept {
            switch (mode) {
                case PresentMode::Mailbox: return VK_PRESENT_MODE_MAILBOX_KHR;
                case PresentMode::Immediate: return VK_PRESENT_MODE_IMMEDIATE_KHR;
                case PresentMode::FifoRelaxed: return VK_PRESENT_MODE_FIFO_RELAXED_KHR;
                case PresentMode::Fifo: break;
            }
            return VK_PRESENT_MODE_FIFO_KHR;
        }

        /// Sample shading needs the feature, more than one coverage sample and a request for it.
        [[nodiscard]] static bool negotiateSampleShading(const Requested& request, bool sampleRateShading,
                                                         VkSampleCountFlagBits samples) noexcept {
            return request.sampleShading && sampleRateShading && samples != VK_SAMPLE_COUNT_1_BIT;
        }

        /// Anisotropic filtering is only meaningful above one tap and when the sampler feature is enabled.
        [[nodiscard]] static bool negotiateAnisotropy(const Requested& request, bool samplerAnisotropy,
                                                      float deviceLimit) noexcept {
            return request.anisotropicFiltering && samplerAnisotropy && deviceLimit > 1.0f;
        }

        /// Clamps the requested level to what the device reports; 0 requests the maximum.
        [[nodiscard]] static float negotiateMaxAnisotropy(const Requested& request, float deviceLimit) noexcept {
            if (request.maxAnisotropy <= 0.0f) return deviceLimit;
            return std::min(request.maxAnisotropy, deviceLimit);
        }
    };
}
