#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    /**
     * Marks an entity as having a camera. The scene owns the camera uniform data: one view/projection
     * buffer per swapchain image, written once per image instead of once per object and image.
     */
    class Camera {
    public:
        Camera() = default;
        ~Camera() = default;

        // mvp transforms each vertex
        struct alignas(16) UniformBufferObject {
            glm::mat4 view;
            glm::mat4 proj;
        };
    };
}
