#include "shader.h"

#include "graphics/devices/device.h"
#include "graphics/buffers/buffer.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/renderpass/swapchain.h"
#include "core/components/transform.h"
#include "graphics/assets_manager.h"
#include "graphics/util.h"
#include "graphics/driver.h"
#include "core/components/camera.h"

ZenithVK::Graphics::Shader::Shader(const std::string &shaderPath, Device* device) : m_vulkanDevice(device) {
    m_cmdCopyBuffer = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");
    m_createShaderModule = Driver::GetDriver().GetProcAddr<PFN_vkCreateShaderModule>("vkCreateShaderModule");
    m_destroyShaderModule = Driver::GetDriver().GetProcAddr<PFN_vkDestroyShaderModule>("vkDestroyShaderModule");

    m_assetsManager = std::make_unique<Graphics::AssetsManager>();
    m_shaderCode = m_assetsManager->readAssetFile(shaderPath);

    createShaderModule();
}

ZenithVK::Graphics::Shader::~Shader() {
    m_destroyShaderModule(m_vulkanDevice->GetDevice(), m_shaderModule, nullptr);
}

void ZenithVK::Graphics::Shader::createShaderModule() {
    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = static_cast<size_t>(m_shaderCode.size());
    createInfo.pCode = reinterpret_cast<const uint32_t*>(m_shaderCode.data());

    Util::CHECK_VK_RESULT(m_createShaderModule(m_vulkanDevice->GetDevice(), &createInfo, nullptr, &m_shaderModule), "shader", [] () {});
}


ZenithVK::Graphics::VertexBuffer::VertexBuffer(Device* device, const std::vector<Vertex>& vertices) : m_vulkanDevice(device), m_verticesReference(vertices) {
    m_cmdCopyBuffer = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBuffer>("vkCmdCopyBuffer");
    m_cmdPipelineBarrier = Driver::GetDriver().GetProcAddr<PFN_vkCmdPipelineBarrier>("vkCmdPipelineBarrier");
    if (!m_cmdCopyBuffer || !m_cmdPipelineBarrier) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Resolve vertex upload functions", []() {});
    }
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

    m_cmdCopyBuffer(copyOperation, m_vertexStagingBuffer->GetBuffer(), m_vertexDeviceBuffer->GetBuffer(), 1, &copyRegion);

    VkBufferMemoryBarrier vertexBarrier{};
    vertexBarrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
    vertexBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vertexBarrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
    vertexBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    vertexBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    vertexBarrier.buffer = m_vertexDeviceBuffer->GetBuffer();
    vertexBarrier.offset = 0;
    vertexBarrier.size = copyRegion.size;
    m_cmdPipelineBarrier(copyOperation, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                         0, 0, nullptr, 1, &vertexBarrier, 0, nullptr);

    oneShotCmdBufferToCopy->endSingleTimeCommands(copyOperation);
}


ZenithVK::Graphics::UniformBuffer::UniformBuffer(ZenithVK::Graphics::Device *device,
                                                 ZenithVK::Graphics::Swapchain *swapchain) : m_vulkanDevice(device), m_vulkanSwapChain(swapchain) {

}

ZenithVK::Graphics::UniformBuffer::~UniformBuffer() = default;

void ZenithVK::Graphics::UniformBuffer::allocateCameraBuffer() {
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    VkDeviceSize bufferSize = sizeof(Camera::UniformBufferObject);

    uniformCameraBuffers.resize(imageCount);

    for (size_t i = 0; i < imageCount; i++) {
        uniformCameraBuffers[i] = std::make_unique<Buffer>(m_vulkanDevice);
        uniformCameraBuffers[i]->allocateBuffer(bufferSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                          static_cast<VkMemoryPropertyFlagBits>(
                                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT), true);
    }
}

void ZenithVK::Graphics::UniformBuffer::updateCameraBuffer(u32 currentImage, glm::vec3 cameraPos) {
    Camera::UniformBufferObject ubo{};
    auto swapChainExtent = m_vulkanSwapChain->GetSwapchainDetails().extent;

    ubo.view = glm::lookAt(cameraPos, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));

    float aspect = static_cast<float>(swapChainExtent.width) /
                   static_cast<float>(swapChainExtent.height);

    ubo.proj = glm::perspective(
            glm::radians(45.0f), // fov
            aspect, //  a = w/h to make scalar factor
            0.1f, // z near plane component
            200.0f // z far plane component
    );

    ubo.proj[1][1] *= -1.0f;

    memcpy(uniformCameraBuffers[currentImage]->GetMappedPtr(), &ubo, sizeof(ubo));
}

void ZenithVK::Graphics::UniformBuffer::allocateTransformBuffer() {
    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    VkDeviceSize bufferSize = sizeof(ObjectTransform);

    uniformTransformBuffers.resize(imageCount);

    for (size_t i = 0; i < imageCount; i++) {
        uniformTransformBuffers[i] = std::make_unique<Buffer>(m_vulkanDevice);
        uniformTransformBuffers[i]->allocateBuffer(bufferSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                                static_cast<VkMemoryPropertyFlagBits>(
                                                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT), true);
    }
}

void ZenithVK::Graphics::UniformBuffer::updateTransformBuffer(u32 currentImage, const glm::mat4& model) {
    const ObjectTransform data{model};
    memcpy(uniformTransformBuffers[currentImage]->GetMappedPtr(), &data, sizeof(data));
}

