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
        double g_interval = 0.0;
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
                                "presentMode=%d samples=%u sampleShading=%d validation=%d gpuTiming=%d maxSamples=%d",
                                static_cast<unsigned>(g_environment.displayWidth),
                                static_cast<unsigned>(g_environment.displayHeight),
                                static_cast<unsigned>(g_environment.imageWidth),
                                static_cast<unsigned>(g_environment.imageHeight),
                                static_cast<unsigned>(g_environment.preTransform),
                                static_cast<unsigned>(g_environment.imageCount),
                                static_cast<int>(g_environment.presentMode),
                                static_cast<unsigned>(g_environment.samples),
                                ZENITHVK_SAMPLE_SHADING ? 1 : 0, ZENITHVK_ENABLE_VULKAN_VALIDATION ? 1 : 0,
                                ZENITHVK_GPU_TIMING ? 1 : 0, ZENITHVK_MAX_SAMPLES);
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
            // The interval is measured between frame entries, so skipped iterations are included.
            g_interval = g_havePreviousBegin ? milliseconds(now - g_previousBegin) : 0.0;
            g_previousBegin = now;
            g_havePreviousBegin = true;
            g_marked.fill(false);
            g_inFrame = true;
        }
        if (!g_inFrame) return;
        g_stamps[index] = now;
        g_marked[index] = true;
    }

    void EndFrame() noexcept {
        if (!g_inFrame) return;
        g_inFrame = false;
        // Frames that return before presenting (timeouts, aborts) did not submit work.
        if (!g_marked[static_cast<size_t>(Phase::Presented)]) {
            ++g_skipped;
            return;
        }
        if (g_warmup > 0) {
            --g_warmup;
            return;
        }
        g_intervalSamples.add(g_interval);
        const double fence = elapsed(Phase::FrameBegin, Phase::SlotFence);
        const double acquire = elapsed(Phase::SlotFence, Phase::ImageAcquired);
        const double image = elapsed(Phase::ImageAcquired, Phase::ImageRetired);
        const double present = elapsed(Phase::ImageRetired, Phase::PresentSlot);
        const double prepare = elapsed(Phase::PresentSlot, Phase::Prepared);
        const double submit = elapsed(Phase::Prepared, Phase::Submitted);
        // vkQueuePresentKHR is measured on its own: the call can block in the driver once the
        // presentation queue has no free slot.
        const double presentCall = elapsed(Phase::Submitted, Phase::Presented);
        g_fenceSamples.add(fence);
        g_acquireSamples.add(acquire);
        g_imageSamples.add(image);
        g_presentSamples.add(present);
        g_prepareSamples.add(prepare);
        g_submitSamples.add(submit);
        g_presentCallSamples.add(presentCall);
        // The remainder is only what no phase covered: the loop tail (capability poll and metric
        // publication) plus the time the scheduler took away from this thread.
        const double other = g_interval - (fence + acquire + image + present + prepare + submit + presentCall);
        g_otherSamples.add(other > 0.0 ? other : 0.0);
        ++g_windowFrames;
        if (g_windowFrames >= SAMPLE_WINDOW) report();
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
