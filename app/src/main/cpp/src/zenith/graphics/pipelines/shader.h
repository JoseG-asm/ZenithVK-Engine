#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Graphics {
    class AssetsManager;
    class CommandBuffer;
    class Device;
    class Buffer;
    class Swapchain;
}

namespace ZenithVK::Graphics {
    class Shader {
    public:
        Shader(const std::string &shaderPath, Device *device);
        ~Shader();

        VkShaderModule GetShaderModule() {
            return m_shaderModule;
        }

    private:
        void createShaderModule();

        VkShaderModule m_shaderModule{};
        Device *m_vulkanDevice{};

        std::unique_ptr<AssetsManager> m_assetsManager;
        std::vector<char> m_shaderCode;


        // functions
        PFN_vkCreateShaderModule m_createShaderModule = nullptr;
        PFN_vkDestroyShaderModule m_destroyShaderModule = nullptr;
        PFN_vkCmdCopyBuffer m_cmdCopyBuffer = nullptr;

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

        Buffer* GetUboTransformBuffer(u32 index) {
            return uniformTransformBuffers[index].get();
        }

        void allocateCameraBuffer();
        void updateCameraBuffer(u32 currentImage, glm::vec3 cameraPos);

        void allocateTransformBuffer();
        void updateTransformBuffer(u32 currentImage, const glm::mat4& model);


    public:
        Device *m_vulkanDevice;
        Swapchain* m_vulkanSwapChain;

        std::vector<std::unique_ptr<Buffer>> uniformCameraBuffers;
        std::vector<std::unique_ptr<Buffer>> uniformTransformBuffers;

    };

    class VertexBuffer {
    public:
        VertexBuffer(Device *device, const std::vector<Vertex>& vertices);
        ~VertexBuffer();

        void allocateBuffer();

        void copyStagingToDeviceBuffer(CommandBuffer *oneShotCmdBufferToCopy);

        Buffer *GetDeviceBuffer() {
            return m_vertexDeviceBuffer.get();
        }

    private:

        const std::vector<Vertex>& m_verticesReference;
        Device *m_vulkanDevice;
        std::unique_ptr<Buffer> m_vertexStagingBuffer;
        std::unique_ptr<Buffer> m_vertexDeviceBuffer;

        // functions
        PFN_vkCmdCopyBuffer m_cmdCopyBuffer = nullptr;
        PFN_vkCmdPipelineBarrier m_cmdPipelineBarrier = nullptr;
    };

}
