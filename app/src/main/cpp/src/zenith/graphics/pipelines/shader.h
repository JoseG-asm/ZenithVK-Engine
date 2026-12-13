#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class AssetsManager;
    class CommandBuffer;
    class Device;
    class Buffer;
    class Swapchain;
    class Uploader;
}

namespace ZenithVK::Graphics {
    class Shader {
    public:
        Shader(const std::string &shaderPath, Device *device);
        ~Shader();
        Shader(const Shader&) = delete;
        Shader& operator=(const Shader&) = delete;
        Shader(Shader&&) = delete;
        Shader& operator=(Shader&&) = delete;

        VkShaderModule GetShaderModule() {
            return m_shaderModule;
        }

    private:
        VkShaderModule m_shaderModule{};
        Device *m_vulkanDevice{};

        // functions
        PFN_vkCreateShaderModule m_createShaderModule = nullptr;
        PFN_vkDestroyShaderModule m_destroyShaderModule = nullptr;

    };

    struct Vertex {
        // x, y, z
        glm::vec3 position;

        // rgb color per vertex
        glm::vec3 color;

        // texture coordinate
        glm::vec2 texCoord;

        static std::vector<VkVertexInputBindingDescription> getBindingDescriptions() {
            VkVertexInputBindingDescription bindingDescription{};
            bindingDescription.binding = 0;
            bindingDescription.stride = sizeof(Vertex);
            bindingDescription.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

            return {bindingDescription};
        };

        static std::array<VkVertexInputAttributeDescription, 3> getAttributeDescriptions() {
            std::array<VkVertexInputAttributeDescription, 3> attributeDescriptions{};

            // position ATTR
            attributeDescriptions[0].binding = 0;
            attributeDescriptions[0].location = 0; // location = 0 in vertex shader
            attributeDescriptions[0].format = VK_FORMAT_R32G32B32_SFLOAT; // vec3 x, y, z
            attributeDescriptions[0].offset = offsetof(Vertex, position);

            // color ATTR
            attributeDescriptions[1].binding = 0;
            attributeDescriptions[1].location = 1; // location = 1 in vertex shader
            attributeDescriptions[1].format = VK_FORMAT_R32G32B32_SFLOAT; // vec3
            attributeDescriptions[1].offset = offsetof(Vertex, color);

            // texCoord ATTR
            attributeDescriptions[2].binding = 0;
            attributeDescriptions[2].location = 2;
            attributeDescriptions[2].format = VK_FORMAT_R32G32_SFLOAT;
            attributeDescriptions[2].offset = offsetof(Vertex, texCoord);

            return attributeDescriptions;
        };
    };


    class UniformBuffer {
    public:
        UniformBuffer(Device *device, Swapchain* swapchain);
        ~UniformBuffer();

        Buffer* GetUboCameraBuffer(u32 index) {
            return uniformCameraBuffers[index].get();
        }

        void allocateCameraBuffer();
        void updateCameraBuffer(u32 currentImage, glm::vec3 cameraPos);
        /// Orbital variant: explicit look-at target and depth range. The stress camera uses it; the
        /// demo path keeps the origin and the fixed near/far planes.
        void updateCameraBuffer(u32 currentImage, glm::vec3 cameraPos, glm::vec3 target,
                                float nearPlane, float farPlane);

    public:
        Device *m_vulkanDevice;
        Swapchain* m_vulkanSwapChain;

        std::vector<std::unique_ptr<Buffer>> uniformCameraBuffers;

        // A camera update costs a lookAt, a perspective and a copy, and the draw path used to repeat
        // it for every draw and every image even though the camera only changes with the surface.
        // The cached inputs make an unchanged camera a no-op; the buffers are host coherent, so the
        // previous contents remain valid. The cache is cleared by the allocate method.
        std::vector<glm::vec3> m_lastCameraPositions;
        std::vector<bool> m_cameraCacheValid;
        std::vector<float> m_lastCameraAspects;
        std::vector<glm::mat4> m_lastClipTransforms;
        std::vector<glm::vec3> m_lastCameraTargets;
        std::vector<float> m_lastCameraNear;
        std::vector<float> m_lastCameraFar;

    };
}
