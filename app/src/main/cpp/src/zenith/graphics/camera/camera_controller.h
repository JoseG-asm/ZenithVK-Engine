#pragma once

#include "core/engine.h"
#include "graphics/input/camera_input.h"
#include "graphics/engine_config.h"

#include <glm/glm.hpp>

namespace ZenithVK::Graphics {
    /// Camera tunables are global: they are owned by CameraConfig and shared by every scene.
    using CameraSettings = CameraConfig;
    /**
     * Free-fly camera shared by every scene. It turns a CameraInput state into an eye position and a
     * forward direction; the scene publishes the matrices, so the controller owns no Vulkan state and
     * no frame-slot data.
     *
     * Movement is relative to the current orientation (forward/back and lateral strafe), yaw/pitch
     * rotate the view, and every quantity is integrated from the frame delta time so the speed is
     * independent of the submission rate. Stick input below the deadzone is ignored, which keeps the
     * view still when a thumb rests near the center.
     */
    class CameraController {
    public:
        explicit CameraController(const CameraSettings& settings = {});

        struct Pose {
            glm::vec3 position{0.0f};
            glm::vec3 forward{0.0f, 0.0f, -1.0f};
            float nearPlane = 0.1f;
            float farPlane = 200.0f;
        };

        void setSettings(const CameraSettings& settings);

        [[nodiscard]] const CameraSettings& GetSettings() const noexcept {
            return m_settings;
        }

        /// Places the camera and derives yaw/pitch from an explicit look-at direction.
        void lookAt(glm::vec3 position, glm::vec3 target);

        /// Places the camera so a sphere at `center` fits the narrower half field of view, looking
        /// towards the center along the current orientation, and widens the depth range to match.
        void frameSphere(glm::vec3 center, float radius, float aspectRatio);

        /// Applies one frame of input and returns the pose the scene should publish.
        [[nodiscard]] Pose update(float deltaTime, const CameraInput::State& input);

        [[nodiscard]] glm::vec3 GetPosition() const noexcept {
            return m_position;
        }

        [[nodiscard]] glm::vec3 GetForward() const noexcept;

        [[nodiscard]] float GetNearPlane() const noexcept {
            return m_nearPlane;
        }

        [[nodiscard]] float GetFarPlane() const noexcept {
            return m_farPlane;
        }

        [[nodiscard]] float GetDistanceTo(glm::vec3 point) const noexcept;

    private:
        static float applyDeadzone(float magnitude, float deadzone, float sensitivity);

        CameraSettings m_settings{};
        glm::vec3 m_position{0.0f, 0.0f, 0.0f};
        float m_yaw = 0.0f;   // radians around +Z, measured from +X
        float m_pitch = 0.0f; // radians above the XY plane
        float m_nearPlane = 0.1f;
        float m_farPlane = 200.0f;
    };
}
