#include "transform.h"

#include "graphics/pipelines/shader.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/devices/device.h"

ZenithVK::Graphics::Transform::Transform(Device* device, Swapchain* swapchain, DescriptorSet* descriptorSets)
        : m_globalDescriptorSets(descriptorSets), m_vulkanDevice(device) {
    rebind(swapchain, descriptorSets);
}

void ZenithVK::Graphics::Transform::rebind(Swapchain* swapchain, DescriptorSet* descriptors) {
    auto buffer = std::make_unique<UniformBuffer>(m_vulkanDevice, swapchain);
    buffer->allocateTransformBuffer();
    auto sets = descriptors->bindTransformSets(buffer.get());
    m_globalDescriptorSets->releaseUniformSets(m_sets);
    m_globalDescriptorSets = descriptors;
    m_transformUboBuffer = std::move(buffer);
    m_sets = std::move(sets);
}

ZenithVK::Graphics::Transform::~Transform() {
    m_globalDescriptorSets->releaseUniformSets(m_sets);
}
