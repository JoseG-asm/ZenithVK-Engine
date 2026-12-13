#pragma once

#include "core/engine.h"
#include "graphics/engine_config.h"

#include <atomic>

namespace ZenithVK::Graphics {
    /**
     * Owns which scene the renderer should build and the request/apply handshake for switching at
     * runtime. A request may come from any thread (JNI, UI); it is only stored atomically here and is
     * applied by the render thread at a safe point, never inside a frame that is already in flight.
     *
     * Scene presets live in EngineConfig and are never mutated here: switching only changes which preset
     * the next Scene generation reads, so global renderer and camera settings stay intact.
     */
    class SceneManager {
    public:
        static constexpr SceneId DEFAULT_SCENE = SceneId::Scene1;

        SceneManager() = default;
        SceneManager(const SceneManager&) = delete;
        SceneManager& operator=(const SceneManager&) = delete;

        /// Stores a switch request. Safe to call from any thread; repeated requests collapse.
        void Request(SceneId id) noexcept {
            m_pending.store(id, std::memory_order_release);
            m_hasPending.store(true, std::memory_order_release);
        }

        /// Render-thread side: returns true once per stored request.
        [[nodiscard]] bool ConsumeRequest(SceneId& requested) noexcept {
            if (!m_hasPending.exchange(false, std::memory_order_acquire)) return false;
            requested = m_pending.load(std::memory_order_acquire);
            return true;
        }

        [[nodiscard]] SceneId Active() const noexcept {
            return m_active.load(std::memory_order_acquire);
        }

        void SetActive(SceneId id) noexcept {
            m_active.store(id, std::memory_order_release);
        }

    private:
        std::atomic<SceneId> m_pending{DEFAULT_SCENE};
        std::atomic<SceneId> m_active{DEFAULT_SCENE};
        std::atomic<bool> m_hasPending{false};
    };
}
