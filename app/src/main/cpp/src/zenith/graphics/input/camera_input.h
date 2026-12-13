#pragma once

#include <mutex>

namespace ZenithVK::Graphics {
    /**
     * Virtual joystick state produced on the Android input thread and consumed once per frame by the
     * render thread. It carries normalized stick offsets only: deadzone, sensitivity, speeds and the
     * camera pose itself live in CameraController, so this type stays a transport with no policy.
     *
     * The input callback must never touch engine state directly: the renderer may be mid-frame on
     * another thread, and the scene is rebuilt on every swapchain generation.
     *
     * Axis convention: `x` is right-positive, `y` is up-positive, both clamped to [-1, 1].
     */
    class CameraInput {
    public:
        struct Stick {
            float x = 0.0f;
            float y = 0.0f;
        };

        struct State {
            Stick move; // left stick: forward/backward and lateral strafe
            Stick look; // right stick: yaw and pitch
        };

        /// Replaces the whole state. The Activity sends this on every move, including the zeroed
        /// sticks it emits when a pointer lifts, so a released stick returns to the center.
        void set(const State& state) {
            const std::lock_guard lock(m_mutex);
            m_pending = state;
        }

        /// Forgets any held stick. Used on cancel, pause and focus loss.
        void reset() {
            const std::lock_guard lock(m_mutex);
            m_pending = State{};
        }

        /// Returns the latest state. The render thread reads it once a frame, and the value persists
        /// until the producer replaces it or calls reset(), so a thumb held still keeps moving the
        /// camera even when Android sends no further move events.
        [[nodiscard]] State consume() {
            const std::lock_guard lock(m_mutex);
            return m_pending;
        }

    private:
        mutable std::mutex m_mutex;
        State m_pending{};
    };
}
