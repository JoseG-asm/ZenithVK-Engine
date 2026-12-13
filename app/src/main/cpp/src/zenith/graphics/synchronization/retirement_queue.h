#pragma once

#include "core/engine.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace ZenithVK::Graphics {
    /// Releases resources only after the submissions that could reference them have completed.
    ///
    /// A resource recorded into the command buffers of image `i` is only safe to destroy after the
    /// frame slot that last submitted image `i` has retired. Callers therefore enqueue a closure for
    /// every slot that may still reference the resource; `Scene::completeSubmission` drains the slot
    /// once its fence is known to be signaled. The queue never blocks and never infers completion:
    /// it trusts the caller's fence observation.
    class RetirementQueue {
    public:
        explicit RetirementQueue(u32 slots = 0) {
            resize(slots);
        }

        RetirementQueue(const RetirementQueue&) = delete;
        RetirementQueue& operator=(const RetirementQueue&) = delete;

        void resize(u32 slots) {
            m_slots.resize(slots);
        }

        [[nodiscard]] u32 slotCount() const noexcept {
            return static_cast<u32>(m_slots.size());
        }

        /// Queues `release` for one frame slot. Must be called with a valid slot index.
        void enqueue(u32 slot, std::function<void()> release) {
            if (m_slots.empty()) {
                release();
                return;
            }
            m_slots[std::min<u32>(slot, static_cast<u32>(m_slots.size()) - 1u)].push_back(std::move(release));
        }

        /// Queues one release that waits for every slot, e.g. a buffer generation replaced while
        /// submissions of several images may still read it.
        void enqueueAll(std::function<void()> release) {
            if (m_slots.empty()) {
                release();
                return;
            }
            auto remaining = std::make_shared<size_t>(m_slots.size());
            for (auto& slot : m_slots) {
                slot.push_back([remaining, release]() {
                    if (--*remaining == 0) release();
                });
            }
        }

        /// Drains one slot. The caller has already confirmed that this slot's last submission completed.
        void collect(u32 slot) {
            if (slot >= m_slots.size()) return;
            std::vector<std::function<void()>> pending;
            pending.swap(m_slots[slot]);
            for (auto& release : pending) release();
        }

        /// Drains every slot. The caller guarantees that every slot completed (teardown or a global wait).
        void collectAll() {
            for (auto& slot : m_slots) {
                std::vector<std::function<void()>> pending;
                pending.swap(slot);
                for (auto& release : pending) release();
            }
        }

        [[nodiscard]] size_t pending() const noexcept {
            size_t count = 0;
            for (const auto& slot : m_slots) count += slot.size();
            return count;
        }

    private:
        std::vector<std::vector<std::function<void()>>> m_slots;
    };
}
