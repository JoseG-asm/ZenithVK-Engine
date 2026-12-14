#include "telemetry/telemetry.h"

bool ZenithVK::Telemetry::Publisher::IsDue(std::chrono::steady_clock::time_point now) const noexcept {
    if (m_lastPublished.time_since_epoch().count() == 0) return true;
    return now - m_lastPublished >= PUBLISH_INTERVAL;
}

void ZenithVK::Telemetry::Publisher::Publish(const TelemetrySnapshot& snapshot,
                                             std::chrono::steady_clock::time_point now) noexcept {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_snapshot = snapshot;
    m_snapshot.sequence = ++m_sequence;
    m_lastPublished = now;
}

ZenithVK::Telemetry::TelemetrySnapshot ZenithVK::Telemetry::Publisher::Read() const noexcept {
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

u64 ZenithVK::Telemetry::Publisher::GetSequence() const noexcept {
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_sequence;
}
