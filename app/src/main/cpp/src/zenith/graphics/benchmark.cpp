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
        double g_capabilityQuerySum = 0.0;
        double g_capabilityQueryMax = 0.0;
        u32 g_capabilityQueries = 0;

        // Preparation split. Means are per report window; the counters are summed.
        Distribution g_prepRetireSamples;
        Distribution g_prepChurnSamples;
        Distribution g_prepCollectSamples;
        Distribution g_prepGroupSamples;
        Distribution g_prepAnimateSamples;
        Distribution g_prepUploadSubmitSamples;
        Distribution g_prepUploadWaitSamples;
        Distribution g_prepArenaSamples;
        Distribution g_prepTransformSamples;
        Distribution g_prepRecordSamples;
        u32 g_prepObjects = 0;
        u32 g_prepInstances = 0;
        u32 g_prepGroups = 0;
        u32 g_prepDescriptorBinds = 0;
        u32 g_prepBufferBinds = 0;
        u32 g_prepDraws = 0;
        u32 g_prepRecordings = 0;
        u32 g_prepUploads = 0;
        u32 g_prepChurnCreated = 0;
        u32 g_prepChurnRetired = 0;

        double elapsed(Phase from, Phase to) {
            const auto first = static_cast<size_t>(from);
            const auto last = static_cast<size_t>(to);
            if (!g_marked[first] || !g_marked[last]) return 0.0;
            return milliseconds(g_stamps[last] - g_stamps[first]);
        }

        void logEnvironment() {
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "BENCHMARK state scene=%u display=%ux%u image=%ux%u preTransform=%#x images=%u "
                                "presentMode=%d requestedPresent=%d samples=%u requestedMaxSamples=%u "
                                "requestedImages=%u sampleShading=%d framesInFlight=%u "
                                "stressObjects=%u stressDynamic=%d stressChurn=%d validation=%d gpuTiming=%d",
                                static_cast<unsigned>(g_environment.scene),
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
                                static_cast<unsigned>(g_environment.stressObjects),
                                g_environment.stressDynamic ? 1 : 0,
                                g_environment.stressChurn ? 1 : 0,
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
            g_capabilityQuerySum = 0.0;
            g_capabilityQueryMax = 0.0;
            g_capabilityQueries = 0;
            g_prepRetireSamples.values.clear();
            g_prepChurnSamples.values.clear();
            g_prepCollectSamples.values.clear();
            g_prepGroupSamples.values.clear();
            g_prepAnimateSamples.values.clear();
            g_prepUploadSubmitSamples.values.clear();
            g_prepUploadWaitSamples.values.clear();
            g_prepArenaSamples.values.clear();
            g_prepTransformSamples.values.clear();
            g_prepRecordSamples.values.clear();
            g_prepObjects = 0;
            g_prepInstances = 0;
            g_prepGroups = 0;
            g_prepDescriptorBinds = 0;
            g_prepBufferBinds = 0;
            g_prepDraws = 0;
            g_prepRecordings = 0;
            g_prepUploads = 0;
            g_prepChurnCreated = 0;
            g_prepChurnRetired = 0;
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
            const double capabilityQueryMean = g_capabilityQueries
                    ? g_capabilityQuerySum / static_cast<double>(g_capabilityQueries) : 0.0;
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "BENCHMARK interval n=%u %s skipped=%u ms",
                                static_cast<unsigned>(g_intervalSamples.values.size()), interval,
                                static_cast<unsigned>(g_skipped));
            // presentCall reports the vkQueuePresentKHR call itself; p99 exposes the tail where the
            // presentation queue is full. other is the residual no phase covered.
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "BENCHMARK phases mean_ms fence=%.3f acquire=%.3f image=%.3f present=%.3f "
                                "prepare=%.3f submit=%.3f presentCall=%.3f presentCallP99=%.3f other=%.3f "
                                "wsiCheck=%.3f wsiMax=%.3f wsiCount=%u wsiQuery=%.3f wsiQueryMax=%.3f "
                                "wsiQueryCount=%u",
                                g_fenceSamples.mean(), g_acquireSamples.mean(), g_imageSamples.mean(),
                                g_presentSamples.mean(), g_prepareSamples.mean(), g_submitSamples.mean(),
                                g_presentCallSamples.mean(), g_presentCallSamples.at(0.99),
                                g_otherSamples.mean(), capabilityMean, g_capabilityCheckMax,
                                static_cast<unsigned>(g_capabilityChecks), capabilityQueryMean,
                                g_capabilityQueryMax, static_cast<unsigned>(g_capabilityQueries));
            // `record` is inclusive when a recording happened, so its internal phases are not
            // subtracted again. On a cache hit there is no recording and the surviving per-object work
            // (animation, collection, arena writes) is charged directly.
            const double recordedSpan = g_prepRecordSamples.mean();
            const double objectSpan = recordedSpan > 0.0
                    ? recordedSpan
                    : g_prepAnimateSamples.mean() + g_prepCollectSamples.mean() +
                      g_prepTransformSamples.mean();
            const double prepareResidual = g_prepareSamples.mean() -
                    (g_prepRetireSamples.mean() + g_prepChurnSamples.mean() +
                     g_prepUploadSubmitSamples.mean() + g_prepUploadWaitSamples.mean() +
                     g_prepArenaSamples.mean() + objectSpan);
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "BENCHMARK prepare residual=%.3f retire=%.3f churn=%.3f collect=%.3f group=%.3f "
                                "uploadSubmit=%.3f uploadWait=%.3f arena=%.3f animate=%.3f transform=%.3f "
                                "record=%.3f objects=%u instances=%u draws=%u "
                                "groups=%u descriptorBinds=%u bufferBinds=%u recordings=%u uploads=%u "
                                "churnCreated=%u churnRetired=%u",
                                prepareResidual, g_prepRetireSamples.mean(), g_prepChurnSamples.mean(),
                                g_prepCollectSamples.mean(), g_prepGroupSamples.mean(),
                                g_prepUploadSubmitSamples.mean(), g_prepUploadWaitSamples.mean(),
                                g_prepArenaSamples.mean(), g_prepAnimateSamples.mean(),
                                g_prepTransformSamples.mean(),
                                g_prepRecordSamples.mean(), static_cast<unsigned>(g_prepObjects),
                                static_cast<unsigned>(g_prepInstances), static_cast<unsigned>(g_prepDraws),
                                static_cast<unsigned>(g_prepGroups),
                                static_cast<unsigned>(g_prepDescriptorBinds),
                                static_cast<unsigned>(g_prepBufferBinds),
                                static_cast<unsigned>(g_prepRecordings), static_cast<unsigned>(g_prepUploads),
                                static_cast<unsigned>(g_prepChurnCreated),
                                static_cast<unsigned>(g_prepChurnRetired));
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

    void AddPrepareSample(const PrepareSample& sample) noexcept {
        if (g_warmup > 0) return;
        g_prepRetireSamples.add(sample.retireMs);
        g_prepChurnSamples.add(sample.churnMs);
        g_prepUploadSubmitSamples.add(sample.uploadSubmitMs);
        g_prepUploadWaitSamples.add(sample.uploadWaitMs);
        g_prepArenaSamples.add(sample.arenaMs);
        g_prepTransformSamples.add(sample.transformMs);
        g_prepRecordSamples.add(sample.recordMs);
        g_prepObjects += sample.objects;
        g_prepInstances += sample.instances;
        g_prepGroups += sample.groups;
        g_prepDescriptorBinds += sample.descriptorBinds;
        g_prepBufferBinds += sample.bufferBinds;
        g_prepDraws += sample.draws;
        g_prepRecordings += sample.recordings;
        g_prepUploads += sample.uploads;
        g_prepChurnCreated += sample.churnCreated;
        g_prepChurnRetired += sample.churnRetired;
    }

    void AddCapabilityCheck(double milliseconds, bool fullQuery) noexcept {
        if (g_warmup > 0) return;
        g_capabilityCheckSum += milliseconds;
        g_capabilityCheckMax = std::max(g_capabilityCheckMax, milliseconds);
        ++g_capabilityChecks;
        // The extent gate is the cheap check; the driver capability query is the expensive one. Keeping
        // them apart prevents a historical query stall from being attributed to the gated path.
        if (fullQuery) {
            g_capabilityQuerySum += milliseconds;
            g_capabilityQueryMax = std::max(g_capabilityQueryMax, milliseconds);
            ++g_capabilityQueries;
        }
    }
}

#endif
