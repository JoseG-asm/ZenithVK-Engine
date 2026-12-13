#include "shader.h"

#include "graphics/devices/device.h"
#include "graphics/buffers/buffer.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/uploads/uploader.h"
#include "core/components/transform.h"
#include "graphics/assets_manager.h"
#include "graphics/util.h"
#include "graphics/driver.h"
#include "core/components/camera.h"

#include <cstring>

ZenithVK::Graphics::Shader::Shader(const std::string &shaderPath, Device* device) : m_vulkanDevice(device) {
    m_createShaderModule = device->GetDeviceFunction<PFN_vkCreateShaderModule>("vkCreateShaderModule");
    m_destroyShaderModule = device->GetDeviceFunction<PFN_vkDestroyShaderModule>("vkDestroyShaderModule");

    const auto words = AssetsManager::readSpirv(shaderPath);
    // Diagnostic: identifies exactly which SPIR-V binary was loaded. A stale packaged vertex shader is
    // then visible in the log instead of only on screen.
    u32 hash = 2166136261u;
    for (const u32 word : words) {
        hash ^= word;
        hash *= 16777619u;
    }
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Shader loaded: %s bytes=%u fnv1a=%08x", shaderPath.c_str(),
                        static_cast<u32>(words.size() * sizeof(u32)), hash);
    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = words.size() * sizeof(u32);
    createInfo.pCode = words.data();

    Util::CHECK_VK_RESULT(m_createShaderModule(device->GetDevice(), &createInfo, nullptr, &m_shaderModule), "vkCreateShaderModule");
}

ZenithVK::Graphics::Shader::~Shader() {
    m_destroyShaderModule(m_vulkanDevice->GetDevice(), m_shaderModule, nullptr);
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
    m_lastCameraPositions.assign(imageCount, glm::vec3(0.0f));
    m_cameraCacheValid.assign(imageCount, false);
    m_lastCameraAspects.assign(imageCount, 0.0f);
    m_lastClipTransforms.assign(imageCount, glm::mat4(1.0f));
    m_lastCameraTargets.assign(imageCount, glm::vec3(0.0f));
    m_lastCameraNear.assign(imageCount, 0.1f);
    m_lastCameraFar.assign(imageCount, 200.0f);
}

void ZenithVK::Graphics::UniformBuffer::updateCameraBuffer(u32 currentImage, glm::vec3 cameraPos) {
    // The demo camera always looks at the origin through the fixed near/far planes.
    updateCameraBuffer(currentImage, cameraPos, glm::vec3(0.0f, 0.0f, 0.0f), 0.1f, 200.0f);
}

void ZenithVK::Graphics::UniformBuffer::updateCameraBuffer(u32 currentImage, glm::vec3 cameraPos,
                                                           glm::vec3 lookAt, float nearPlane,
                                                           float farPlane) {
    Camera::UniformBufferObject ubo{};
    const auto& target = m_vulkanSwapChain->GetSwapchainDetails();

    // The projection is expressed in display orientation. The swapchain image is identity-oriented
    // (swapped on 90/270) and clipTransform rotates clip space into it, so use the display aspect.
    const float aspect = static_cast<float>(target.displayExtent.width) /
                         static_cast<float>(target.displayExtent.height);
    const bool clipTransformChanged =
            currentImage < m_lastClipTransforms.size() &&
            std::memcmp(&m_lastClipTransforms[currentImage], &target.clipTransform, sizeof(glm::mat4)) != 0;
    if (currentImage < m_cameraCacheValid.size() && m_cameraCacheValid[currentImage] &&
        m_lastCameraPositions[currentImage] == cameraPos &&
        m_lastCameraTargets[currentImage] == lookAt &&
        m_lastCameraAspects[currentImage] == aspect &&
        m_lastCameraNear[currentImage] == nearPlane &&
        m_lastCameraFar[currentImage] == farPlane && !clipTransformChanged) {
        return;
    }

    ubo.view = glm::lookAt(cameraPos, lookAt, glm::vec3(0.0f, 0.0f, 1.0f));

    ubo.proj = glm::perspective(
            glm::radians(45.0f), // fov
            aspect, //  a = w/h to make scalar factor
            nearPlane, // z near plane component
            farPlane // z far plane component
    );

    ubo.proj[1][1] *= -1.0f;
    ubo.proj = target.clipTransform * ubo.proj;

    memcpy(uniformCameraBuffers[currentImage]->GetMappedPtr(), &ubo, sizeof(ubo));

    m_lastCameraPositions[currentImage] = cameraPos;
    m_lastCameraTargets[currentImage] = lookAt;
    m_cameraCacheValid[currentImage] = true;
    m_lastCameraAspects[currentImage] = aspect;
    m_lastCameraNear[currentImage] = nearPlane;
    m_lastCameraFar[currentImage] = farPlane;
    m_lastClipTransforms[currentImage] = target.clipTransform;
}
