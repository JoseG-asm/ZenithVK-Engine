#include "camera_controller.h"

#include <algorithm>
#include <cmath>

namespace {
    constexpr float HALF_PI = 1.5707963267948966f;
    constexpr float MAX_PITCH = HALF_PI - 0.02f;
    // A single long frame must not teleport the camera; the cap keeps movement continuous.
    constexpr float MAX_STEP_SECONDS = 0.25f;
    constexpr glm::vec3 WORLD_UP{0.0f, 0.0f, 1.0f};
}

ZenithVK::Graphics::CameraController::CameraController(const CameraSettings& settings) {
    setSettings(settings);
    lookAt(glm::vec3(1.0f, 2.0f, 2.0f), glm::vec3(0.0f));
}

void ZenithVK::Graphics::CameraController::setSettings(const CameraSettings& settings) {
    m_settings = settings;
    m_settings.moveSpeed = std::max(0.0f, m_settings.moveSpeed);
    m_settings.lookSpeed = std::max(0.0f, m_settings.lookSpeed);
    m_settings.deadzone = std::clamp(m_settings.deadzone, 0.0f, 0.9f);
    m_settings.sensitivity = std::max(0.0f, m_settings.sensitivity);
    m_nearPlane = std::max(0.01f, m_settings.nearPlane);
    m_farPlane = std::max(m_nearPlane + 1.0f, m_settings.farPlane);
}

void ZenithVK::Graphics::CameraController::lookAt(glm::vec3 position, glm::vec3 target) {
    m_position = position;
    const glm::vec3 direction = target - position;
    const float length = glm::length(direction);
    if (length <= 1e-6f) return;
    const glm::vec3 normalized = direction / length;
    m_yaw = std::atan2(normalized.y, normalized.x);
    m_pitch = std::clamp(std::asin(std::clamp(normalized.z, -1.0f, 1.0f)), -MAX_PITCH, MAX_PITCH);
}

void ZenithVK::Graphics::CameraController::frameSphere(glm::vec3 center, float radius, float aspectRatio) {
    const float halfFovY = glm::radians(std::max(1.0f, m_settings.fovYDegrees)) * 0.5f;
    const float halfFovX = std::atan(std::tan(halfFovY) * std::max(0.05f, aspectRatio));
    const float halfFov = std::max(0.05f, std::min(halfFovY, halfFovX));
    const float distance = std::max(radius, 0.1f) / std::sin(halfFov) * 1.05f;
    // Keep the current orientation and back away from the center, so the lattice is framed without
    // touching the interaction state.
    m_position = center - GetForward() * distance;
    // Framing changes only the distance. The near and far planes belong to the global CameraConfig: a
    // scene-derived near plane of tens of units clipped objects as soon as the camera flew close.
}

float ZenithVK::Graphics::CameraController::applyDeadzone(float magnitude, float deadzone,
                                                          float sensitivity) {
    if (magnitude <= deadzone) return 0.0f;
    const float span = std::max(1e-4f, 1.0f - deadzone);
    return std::clamp((magnitude - deadzone) / span, 0.0f, 1.0f) * sensitivity;
}

glm::vec3 ZenithVK::Graphics::CameraController::GetForward() const noexcept {
    const float cosPitch = std::cos(m_pitch);
    return glm::normalize(glm::vec3(cosPitch * std::cos(m_yaw), cosPitch * std::sin(m_yaw),
                                    std::sin(m_pitch)));
}

float ZenithVK::Graphics::CameraController::GetDistanceTo(glm::vec3 point) const noexcept {
    return glm::length(point - m_position);
}

ZenithVK::Graphics::CameraController::Pose
ZenithVK::Graphics::CameraController::update(float deltaTime, const CameraInput::State& input) {
    const float dt = std::clamp(deltaTime, 0.0f, MAX_STEP_SECONDS);

    const float moveMagnitude = std::min(1.0f, std::hypot(input.move.x, input.move.y));
    const float lookMagnitude = std::min(1.0f, std::hypot(input.look.x, input.look.y));

    if (lookMagnitude > 0.0f) {
        const float response = applyDeadzone(lookMagnitude, m_settings.deadzone, m_settings.sensitivity);
        const float directionX = input.look.x / lookMagnitude;
        const float directionY = input.look.y / lookMagnitude;
        // Yaw is measured counter-clockwise around +Z, so a positive yaw turns the view to the left.
        // The right stick reports right-positive, which therefore subtracts from the yaw.
        m_yaw -= directionX * response * m_settings.lookSpeed * dt;
        m_pitch = std::clamp(m_pitch + directionY * response * m_settings.lookSpeed * dt,
                             -MAX_PITCH, MAX_PITCH);
    }

    if (moveMagnitude > 0.0f) {
        const float response = applyDeadzone(moveMagnitude, m_settings.deadzone, m_settings.sensitivity);
        const float directionX = input.move.x / moveMagnitude;
        const float directionY = input.move.y / moveMagnitude;
        const glm::vec3 forward = GetForward();
        const glm::vec3 right = glm::normalize(glm::cross(forward, WORLD_UP));
        // Forward/back follows the full orientation, so the camera can climb or dive while looking up
        // or down; strafe stays on the horizontal right vector.
        const glm::vec3 movement = forward * directionY + right * directionX;
        m_position += movement * (response * m_settings.moveSpeed * dt);
    }

    Pose pose;
    pose.position = m_position;
    pose.forward = GetForward();
    pose.nearPlane = m_nearPlane;
    pose.farPlane = m_farPlane;
    return pose;
}
