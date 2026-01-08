#include "transform.h"

#include "graphics/pipelines/shader.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/devices/device.h"

ZenithVK::Graphics::Transform::Transform(Device* device, Swapchain* swapchain, DescriptorSet *descriptorSets) : m_globalDescriptorSets(descriptorSets), m_vulkanDevice(device), m_vulkanSwapChain(swapchain) {
    m_transformUboBuffer = std::make_unique<Graphics::UniformBuffer>(m_vulkanDevice, m_vulkanSwapChain);
    m_transformUboBuffer->allocateTransformBuffer();

    // bind to descriptor set
    m_globalDescriptorSets->bindTransformSets(m_transformUboBuffer.get());
}

ZenithVK::Graphics::Transform::~Transform() {
    m_transformUboBuffer.reset();
}
