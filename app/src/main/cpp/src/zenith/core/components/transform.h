#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class UniformBuffer;
    class DescriptorSet;
    class Device;
    class Swapchain;
}

namespace ZenithVK::Graphics {
    // represents mat4 matrix expected by the shader set in binding = 0, set = 2
    struct alignas(16) ObjectTransform {
        glm::mat4 model;
    };

    struct Transform {
        Transform(Device* device, Swapchain* swapchain, DescriptorSet* descriptorSets);
        ~Transform();
        VkDescriptorSet GetDescriptorSet(u32 image) const { return m_sets[image]; }
        void rebind(Swapchain* swapchain, DescriptorSet* descriptors);

        UniformBuffer* GetUboTransformBuffer() {
            return m_transformUboBuffer.get();
        }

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

        void translate(const glm::vec3& deltaPos) {
            position += deltaPos;
        }

        void translate(float dx, float dy, float dz) {
            position.x += dx;
            position.y += dy;
            position.z += dz;
        }

        void scaleBy(const glm::vec3& deltaScale) {
            scale *= deltaScale;
        }

        void scaleBy(float sx, float sy, float sz) {
            scale.x *= sx;
            scale.y *= sy;
            scale.z *= sz;
        }

    private:
        DescriptorSet* m_globalDescriptorSets;
        Device* m_vulkanDevice;

        std::unique_ptr<UniformBuffer> m_transformUboBuffer;
        std::vector<VkDescriptorSet> m_sets;
    };

}
