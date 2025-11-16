#include "shader.h"

#include "graphics/devices/device.h"
#include "graphics/buffers/buffer.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/assets_manager.h"
#include "graphics/util.h"
#include "graphics/driver.h"

PFN_vkCmdCopyBuffer g_cmdCopyBuffer = nullptr;

ZenithVK::Graphics::Shader::Shader(const std::string &shaderPath, Device* device) : m_vulkanDevice(device) {
    g_cmdCopyBuffer = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");

    m_assetsManager = std::make_unique<Graphics::AssetsManager>();
    m_shaderCode = m_assetsManager->readAssetFile(shaderPath);

    createShaderModule();
}

ZenithVK::Graphics::Shader::~Shader() {
    auto destroyShaderModule = Driver::GetDriver().GetProcAddr<PFN_vkDestroyShaderModule>("vkDestroyShaderModule");

    if (destroyShaderModule && m_shaderModule != VK_NULL_HANDLE && m_vulkanDevice->GetDevice() != VK_NULL_HANDLE) {
        destroyShaderModule(m_vulkanDevice->GetDevice(), m_shaderModule, nullptr);
    }
}

void ZenithVK::Graphics::Shader::createShaderModule() {
    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = static_cast<size_t>(m_shaderCode.size());
    createInfo.pCode = reinterpret_cast<const uint32_t*>(m_shaderCode.data());


    auto createShaderModule = Driver::GetDriver().GetProcAddr<PFN_vkCreateShaderModule>("vkCreateShaderModule");

    Util::CHECK_VK_RESULT(createShaderModule(m_vulkanDevice->GetDevice(), &createInfo, nullptr, &m_shaderModule), "shader", [] () {

    });

}

ZenithVK::Graphics::VertexBuffer::VertexBuffer(Device* device, const std::vector<Vertex>& vertices) : m_vulkanDevice(device), m_verticesReference(vertices) {

}

ZenithVK::Graphics::VertexBuffer::~VertexBuffer() {
    m_vertexDeviceBuffer.reset();
    m_vertexStagingBuffer.reset();
}

void
ZenithVK::Graphics::VertexBuffer::allocateBuffer() {
    auto sizeAlloc = m_verticesReference.size() * sizeof(Vertex);

    m_vertexStagingBuffer = std::make_unique<Buffer>(m_vulkanDevice);
    m_vertexStagingBuffer->allocateBuffer(
            sizeAlloc,
            static_cast<VkBufferUsageFlagBits>(VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                               VK_BUFFER_USAGE_VERTEX_BUFFER_BIT),
            static_cast<VkMemoryPropertyFlagBits>(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT),
            true
    );

    memcpy(m_vertexStagingBuffer->GetMappedPtr(), m_verticesReference.data(), (size_t)sizeAlloc);


    m_vertexDeviceBuffer = std::make_unique<Buffer>(m_vulkanDevice);
    m_vertexDeviceBuffer->allocateBuffer(
            sizeAlloc,
            static_cast<VkBufferUsageFlagBits>(VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                               VK_BUFFER_USAGE_VERTEX_BUFFER_BIT),
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            false
    );
}

void ZenithVK::Graphics::VertexBuffer::copyStagingToDeviceBuffer(
        ZenithVK::Graphics::CommandBuffer *oneShotCmdBufferToCopy) {
    auto copyOperation = oneShotCmdBufferToCopy->beginSingleTimeCommands();

    size_t copySize = sizeof(Vertex) * m_verticesReference.size();
    VkBufferCopy copyRegion{};
    copyRegion.srcOffset = 0;
    copyRegion.dstOffset = 0;
    copyRegion.size = copySize;

    g_cmdCopyBuffer(copyOperation, m_vertexStagingBuffer->GetBuffer(), m_vertexDeviceBuffer->GetBuffer(), 1, &copyRegion);
    oneShotCmdBufferToCopy->endSingleTimeCommands(copyOperation);
}

ZenithVK::Graphics::UniformBuffer::UniformBuffer(ZenithVK::Graphics::Device *device,
                                                 ZenithVK::Graphics::Swapchain *swapchain) : m_vulkanDevice(device), m_vulkanSwapChain(swapchain) {

}

ZenithVK::Graphics::UniformBuffer::~UniformBuffer() {
    for (int i = 0; i < m_vulkanSwapChain->GetSwapchainDetails().maxFramesInFlight; ++i) {
        uniformBuffers[i].reset();
    }
}

void ZenithVK::Graphics::UniformBuffer::allocateBuffer() {
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    VkDeviceSize bufferSize = sizeof(Vertex::UniformBufferObject);

    uniformBuffers.resize(imageCount);

    for (size_t i = 0; i < imageCount; i++) {
        uniformBuffers[i] = std::make_unique<Buffer>(m_vulkanDevice);
        uniformBuffers[i]->allocateBuffer(bufferSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                          static_cast<VkMemoryPropertyFlagBits>(
                                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT), true);
    }
}

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

void ZenithVK::Graphics::UniformBuffer::update(u32 currentImage, glm::vec3 cameraPos) {
    Vertex::UniformBufferObject ubo{};
    auto swapChainExtent = m_vulkanSwapChain->GetSwapchainDetails().extent;

    glm::vec3 scale = glm::vec3(1.0f, 1.0f, 1.0f);

    ubo.model = glm::mat4(1.0f);

    ubo.model = glm::scale(ubo.model, scale);


    ubo.view = glm::lookAt(
            cameraPos,
            glm::vec3(0.0f, 0.0f, 0.0f),
            glm::vec3(0.0f, 1.0f, 0.0f)
    );

    float aspect = static_cast<float>(swapChainExtent.width) /
                   static_cast<float>(swapChainExtent.height);

    ubo.proj = glm::perspective(
            glm::radians(45.0f),
            aspect,
            0.1f,
            200.0f
    );

    ubo.proj[1][1] *= -1.0f;

    memcpy(uniformBuffers[currentImage]->GetMappedPtr(), &ubo, sizeof(ubo));
}

