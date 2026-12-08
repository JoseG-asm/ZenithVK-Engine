#include "graphics/benchmark.h"

#if ZENITHVK_BENCHMARK

#include <android/log.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace ZenithVK::Graphics::Benchmark {
    namespace {
        using Clock = std::chrono::steady_clock;
        // The first frames include pipeline and shader cache warming, so they are discarded.
        constexpr u32 WARMUP_FRAMES = 300;
        // A full window is reported independently and then discarded.
        constexpr u32 SAMPLE_WINDOW = 600;
        constexpr size_t PHASE_COUNT = 8;

        double milliseconds(Clock::duration duration) {
            return std::chrono::duration<double, std::milli>(duration).count();
        }

        struct Distribution {
            std::vector<double> values;

            void add(double value) { values.push_back(value); }

            double mean() const {
                if (values.empty()) return 0.0;
                double sum = 0.0;
                for (const double value : values) sum += value;
                return sum / static_cast<double>(values.size());
            }

            // Percentiles require the values sorted ascending; the caller sorts once per report.
            void sort() { std::ranges::sort(values); }

            double at(double percentile) const {
                if (values.empty()) return 0.0;
                const double position = std::ceil(percentile * static_cast<double>(values.size())) - 1.0;
                const auto index = static_cast<size_t>(
                        std::clamp(position, 0.0, static_cast<double>(values.size() - 1)));
                return values[index];
            }

            // Writes "p50=%.3f p95=%.3f p99=%.3f max=%.3f mean=%.3f" for an already sorted window.
            void describe(char* buffer, size_t size) const {
                if (values.empty()) {
                    buffer[0] = '\0';
                    return;
                }
                std::snprintf(buffer, size, "p50=%.3f p95=%.3f p99=%.3f max=%.3f mean=%.3f",
                              at(0.50), at(0.95), at(0.99), values.back(), mean());
            }
        };

        Environment g_environment{};
        std::array<Clock::time_point, PHASE_COUNT> g_stamps{};
        std::array<bool, PHASE_COUNT> g_marked{};
        bool g_inFrame = false;
        bool g_havePreviousBegin = false;
        Clock::time_point g_previousBegin{};
        bool g_havePreviousPresented = false;
        Clock::time_point g_previousPresented{};
        // A frame is accounted at the next frame entry, where the tail between its last present and
        // the new entry is known; that keeps interval = sum(phases) + other exact for one cycle.
        std::array<double, 7> g_pendingPhases{};
        bool g_pendingValid = false;
        u32 g_warmup = WARMUP_FRAMES;
        u32 g_windowFrames = 0;
        u32 g_skipped = 0;

        Distribution g_intervalSamples;
        Distribution g_fenceSamples;
        Distribution g_acquireSamples;
        Distribution g_imageSamples;
        Distribution g_presentSamples;
        Distribution g_prepareSamples;
        Distribution g_submitSamples;
        Distribution g_presentCallSamples;
        Distribution g_otherSamples;
        Distribution g_gpuSamples;
        double g_capabilityCheckSum = 0.0;
        double g_capabilityCheckMax = 0.0;
        u32 g_capabilityChecks = 0;

        double elapsed(Phase from, Phase to) {
            const auto first = static_cast<size_t>(from);
            const auto last = static_cast<size_t>(to);
            if (!g_marked[first] || !g_marked[last]) return 0.0;
            return milliseconds(g_stamps[last] - g_stamps[first]);
        }

        void logEnvironment() {
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "BENCHMARK state display=%ux%u image=%ux%u preTransform=%#x images=%u "
                                "presentMode=%d requestedPresent=%d samples=%u requestedMaxSamples=%u "
                                "requestedImages=%u sampleShading=%d framesInFlight=%u validation=%d gpuTiming=%d",
                                static_cast<unsigned>(g_environment.displayWidth),
                                static_cast<unsigned>(g_environment.displayHeight),
                                static_cast<unsigned>(g_environment.imageWidth),
                                static_cast<unsigned>(g_environment.imageHeight),
                                static_cast<unsigned>(g_environment.preTransform),
                                static_cast<unsigned>(g_environment.imageCount),
                                static_cast<int>(g_environment.presentMode),
                                static_cast<int>(g_environment.requestedPresentMode),
                                static_cast<unsigned>(g_environment.samples),
                                static_cast<unsigned>(g_environment.requestedMaxSamples),
                                static_cast<unsigned>(g_environment.requestedImages),
                                g_environment.sampleShading ? 1 : 0,
                                static_cast<unsigned>(g_environment.framesInFlight),
                                ZENITHVK_ENABLE_VULKAN_VALIDATION ? 1 : 0,
                                ZENITHVK_GPU_TIMING ? 1 : 0);
        }

        void resetWindow() {
            g_intervalSamples.values.clear();
            g_fenceSamples.values.clear();
            g_acquireSamples.values.clear();
            g_imageSamples.values.clear();
            g_presentSamples.values.clear();
            g_prepareSamples.values.clear();
            g_submitSamples.values.clear();
            g_presentCallSamples.values.clear();
            g_otherSamples.values.clear();
            g_gpuSamples.values.clear();
            g_capabilityCheckSum = 0.0;
            g_capabilityCheckMax = 0.0;
            g_capabilityChecks = 0;
            g_windowFrames = 0;
            g_skipped = 0;
        }

        void report() {
            g_intervalSamples.sort();
            g_gpuSamples.sort();
            g_presentCallSamples.sort();
            char interval[160];
            char gpu[160];
            g_intervalSamples.describe(interval, sizeof(interval));
            g_gpuSamples.describe(gpu, sizeof(gpu));
            const double capabilityMean = g_capabilityChecks
                    ? g_capabilityCheckSum / static_cast<double>(g_capabilityChecks) : 0.0;
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "BENCHMARK interval n=%u %s skipped=%u ms",
                                static_cast<unsigned>(g_intervalSamples.values.size()), interval,
                                static_cast<unsigned>(g_skipped));
            // presentCall reports the vkQueuePresentKHR call itself; p99 exposes the tail where the
            // presentation queue is full. other is the residual no phase covered.
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "BENCHMARK phases mean_ms fence=%.3f acquire=%.3f image=%.3f present=%.3f "
                                "prepare=%.3f submit=%.3f presentCall=%.3f presentCallP99=%.3f other=%.3f "
                                "wsiCheck=%.3f wsiMax=%.3f wsiCount=%u",
                                g_fenceSamples.mean(), g_acquireSamples.mean(), g_imageSamples.mean(),
                                g_presentSamples.mean(), g_prepareSamples.mean(), g_submitSamples.mean(),
                                g_presentCallSamples.mean(), g_presentCallSamples.at(0.99),
                                g_otherSamples.mean(), capabilityMean, g_capabilityCheckMax,
                                static_cast<unsigned>(g_capabilityChecks));
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "BENCHMARK gpu n=%u %s ms",
                                static_cast<unsigned>(g_gpuSamples.values.size()), gpu);
            resetWindow();
        }
    }

    void SetEnvironment(const Environment& environment) noexcept {
        g_environment = environment;
        logEnvironment();
    }

    void Mark(Phase phase) noexcept {
        const auto index = static_cast<size_t>(phase);
        const auto now = Clock::now();
        if (phase == Phase::FrameBegin) {
            // The cycle closes here: its interval, its phases, and the tail up to this entry are all
            // known now, so the three quantities describe the same frame.
            const double interval = g_havePreviousBegin ? milliseconds(now - g_previousBegin) : 0.0;
            if (g_pendingValid && g_havePreviousPresented) {
                std::array<Distribution*, 7> phaseSamples{&g_fenceSamples, &g_acquireSamples, &g_imageSamples,
                                                          &g_presentSamples, &g_prepareSamples, &g_submitSamples,
                                                          &g_presentCallSamples};
                g_intervalSamples.add(interval);
                for (size_t i = 0; i < phaseSamples.size(); ++i) phaseSamples[i]->add(g_pendingPhases[i]);
                g_otherSamples.add(milliseconds(now - g_previousPresented));
                ++g_windowFrames;
                if (g_windowFrames >= SAMPLE_WINDOW) report();
            }
            g_pendingValid = false;
            g_previousBegin = now;
            g_havePreviousBegin = true;
            g_marked.fill(false);
            g_inFrame = true;
        }
        if (!g_inFrame) return;
        g_stamps[index] = now;
        g_marked[index] = true;
        if (phase == Phase::Presented) {
            g_previousPresented = now;
            g_havePreviousPresented = true;
        }
    }

    void EndFrame() noexcept {
        if (!g_inFrame) return;
        g_inFrame = false;
        // Frames that return before presenting (timeouts, aborts) did not submit work.
        if (!g_marked[static_cast<size_t>(Phase::Presented)]) {
            ++g_skipped;
            // Without a present there is no tail boundary for the next cycle.
            g_havePreviousPresented = false;
            return;
        }
        if (g_warmup > 0) {
            --g_warmup;
            return;
        }
        g_pendingPhases[0] = elapsed(Phase::FrameBegin, Phase::SlotFence);
        g_pendingPhases[1] = elapsed(Phase::SlotFence, Phase::ImageAcquired);
        g_pendingPhases[2] = elapsed(Phase::ImageAcquired, Phase::ImageRetired);
        g_pendingPhases[3] = elapsed(Phase::ImageRetired, Phase::PresentSlot);
        g_pendingPhases[4] = elapsed(Phase::PresentSlot, Phase::Prepared);
        g_pendingPhases[5] = elapsed(Phase::Prepared, Phase::Submitted);
        // vkQueuePresentKHR is measured on its own: the call can block in the driver once the
        // presentation queue has no free slot.
        g_pendingPhases[6] = elapsed(Phase::Submitted, Phase::Presented);
        g_pendingValid = true;
    }

    void AddGpuSpan(double milliseconds) noexcept {
        if (g_warmup > 0) return;
        g_gpuSamples.add(milliseconds);
    }

    void AddCapabilityCheck(double milliseconds) noexcept {
        if (g_warmup > 0) return;
        g_capabilityCheckSum += milliseconds;
        g_capabilityCheckMax = std::max(g_capabilityCheckMax, milliseconds);
        ++g_capabilityChecks;
    }
}

#endif
