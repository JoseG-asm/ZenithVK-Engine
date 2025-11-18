#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    // to bind in push constants of the buffer
    struct PushTransformData {
        alignas(16) glm::mat4 model;
    };

    struct Transform {
        glm::vec3 position = {0.f, 0.f, 0.f}; // position
        glm::vec3 rotation = {0.f, 0.f, 0.f}; // radians
        glm::vec3 scale    = {1.f, 1.f, 1.f}; // scale

        glm::mat4 getModelMatrix() const {
            glm::mat4 model(1.0f);

            // position x, y, z
            model = glm::translate(model, position);

            // rotation x, y, z
            model = glm::rotate(model, rotation.x, glm::vec3(1, 0, 0));
            model = glm::rotate(model, rotation.y, glm::vec3(0, 1, 0));
            model = glm::rotate(model, rotation.z, glm::vec3(0, 0, 1));

            // scale x, y, z
            model = glm::scale(model, scale);

            return model;
        }

        void rotate(const glm::vec3& deltaRot) {
            rotation += deltaRot;
        }

        void rotate(float pitch, float yaw, float roll) {
            rotation.x += pitch;
            rotation.y += yaw;
            rotation.z += roll;
        }
    };

}
