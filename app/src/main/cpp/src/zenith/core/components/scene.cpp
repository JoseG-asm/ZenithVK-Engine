#include "scene.h"

#include "graphics/pipelines/pipeline.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/devices/device.h"
#include "core/components/renderable.h"
#include "graphics/commandbuffers/commandbuffer.h"

ZenithVK::Graphics::Scene::Scene(ZenithVK::Graphics::Pipeline *pipeline,
                                 ZenithVK::Graphics::DescriptorSet *sets,
                                 ZenithVK::Graphics::Swapchain *swapchain,
                                 ZenithVK::Graphics::Device *device,
                                 ZenithVK::Graphics::CommandBuffer *commandBuffer) :
                                 m_staticObjectsPipeline(pipeline),
                                 m_objectDescriptorSets(sets),
                                 m_vulkanSwapchain(swapchain),
                                 m_vulkanDevice(device),
                                 m_commandBuffers(commandBuffer) {

}

ZenithVK::Graphics::Scene::~Scene() {
    m_renderablesMap.clear();
}

void ZenithVK::Graphics::Scene::computeDeltaDeviation() {
    m_lastTime = std::chrono::high_resolution_clock::now();
}

void ZenithVK::Graphics::Scene::drawScene() {
    // get free image to render
    m_vulkanSwapchain->acquireNextImage(&m_swapChainImageIndex);

    // update scene
    // delta
    update(m_deltaTime.count());

    // record secondary command buffers if necessary
    // clear secondary buffers of frame first to news ones
    m_secondaryBuffersPerFrame.clear();
    for (auto& [tag, object] : m_renderablesMap) {
        object->recordCommands(m_swapChainImageIndex);

        // put to array of secondary command buffer of frame
        m_secondaryBuffersPerFrame.emplace_back(object->GetSecondaryCommandBuffer());
    }

    // now record the actual primary cb buffer and pass the draw commands of renderable
    m_commandBuffers->begin(m_swapChainImageIndex, m_secondaryBuffersPerFrame, m_vulkanSwapchain);
    m_commandBuffers->end(m_swapChainImageIndex);

    // get pre recorded command buffer to submit
    auto cmdFrame = m_commandBuffers->GetCommandBuffer(m_swapChainImageIndex);

    // submit work to gpu
    m_vulkanSwapchain->submitCommandBuffer(&cmdFrame, &m_swapChainImageIndex);

    // delta time deviation
    m_actualTime = std::chrono::high_resolution_clock::now();
    m_deltaTime = m_actualTime - m_lastTime;
    m_lastTime = m_actualTime;
}

void ZenithVK::Graphics::Scene::addObject(std::pair<std::string, std::unique_ptr<Renderable>> renderable) {
    m_renderablesMap[renderable.first] = (std::move(renderable.second));
}

void ZenithVK::Graphics::Scene::update(float deltaTime) {
    for (auto& [tag, object] : m_renderablesMap) {
        object->update(deltaTime, m_swapChainImageIndex);
    }
}