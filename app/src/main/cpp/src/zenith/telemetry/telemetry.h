#pragma once

#include "telemetry/telemetry_types.h"

#include <chrono>
#include <mutex>

namespace ZenithVK::Telemetry {
    /**
     * Single-slot snapshot publisher.
     *
     * The render thread builds and publishes at most one snapshot per interval and on lifecycle
     * events; readers copy the published struct by value under a short mutex. `IsDue` and `Publish`
     * must stay on the publishing thread, which is why `IsDue` reads the cadence without locking.
     * `Read` and `GetSequence` are safe from any thread.
     */
    class Publisher {
    public:
        /// Twice the editor collection rate, so every poll observes reasonably fresh data.
        static constexpr std::chrono::milliseconds PUBLISH_INTERVAL{250};

        Publisher() = default;
        Publisher(const Publisher&) = delete;
        Publisher& operator=(const Publisher&) = delete;
        Publisher(Publisher&&) = delete;
        Publisher& operator=(Publisher&&) = delete;
        ~Publisher() = default;

        [[nodiscard]] bool IsDue(std::chrono::steady_clock::time_point now) const noexcept;
        void Publish(const TelemetrySnapshot& snapshot, std::chrono::steady_clock::time_point now) noexcept;
        [[nodiscard]] TelemetrySnapshot Read() const noexcept;
        [[nodiscard]] u64 GetSequence() const noexcept;

    private:
        mutable std::mutex m_mutex;
        TelemetrySnapshot m_snapshot{};
        std::chrono::steady_clock::time_point m_lastPublished{};
        u64 m_sequence = 0;
    };
}
