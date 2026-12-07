#include "camera.h"


#include "graphics/pipelines/shader.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/devices/device.h"

ZenithVK::Graphics::Camera::Camera(Device* device, Swapchain* swapchain, DescriptorSet* descriptorSets)
        : m_globalDescriptorSets(descriptorSets), m_vulkanDevice(device) {
    rebind(swapchain, descriptorSets);
}

void ZenithVK::Graphics::Camera::rebind(Swapchain* swapchain, DescriptorSet* descriptors) {
    auto buffer = std::make_unique<UniformBuffer>(m_vulkanDevice, swapchain);
    buffer->allocateCameraBuffer();
    auto sets = descriptors->bindCameraSets(buffer.get());
    m_globalDescriptorSets->releaseUniformSets(m_sets);
    m_globalDescriptorSets = descriptors;
    m_cameraUboBuffer = std::move(buffer);
    m_sets = std::move(sets);
}

ZenithVK::Graphics::Camera::~Camera() {
    m_globalDescriptorSets->releaseUniformSets(m_sets);
}
