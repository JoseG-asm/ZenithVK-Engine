#include "renderer.h"


#include "graphics/devices/instance.h"
#include "android/surface_android.h"
#include "graphics/devices/physical_device.h"
#include "graphics/devices/device.h"
#include "graphics/pipelines/shader.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/buffers/buffer.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/textures/texture.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/driver.h"
#include "graphics/util.h"


ZenithVK::Graphics::Util::Log logger(ANDROID_LOG_ERROR, "ZenithVK Renderer");
std::vector<ZenithVK::Graphics::Vertex> vertices = {
        {{-0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
        {{0.5f,  -0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{0.5f,  0.5f,  0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
};

ZenithVK::Graphics::Renderer::Renderer(ANativeWindow *window) : m_running(false) {
    m_deviceWaitIdle = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDeviceWaitIdle>(
            "vkDeviceWaitIdle");

    m_vulkanInstance = std::make_unique<Graphics::Instance>(false);

    m_vulkanSurfaceInstance = std::make_unique<Android::Surface>(m_vulkanInstance->GetInstance(),
                                                                 window);

    VkPhysicalDeviceFeatures req_features{};
    //  req_features.fillModeNonSolid = VK_TRUE;
    //  req_features.samplerAnisotropy = VK_TRUE;

    std::vector<const char *> req_extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    m_vulkanPhysicalDeviceInstance = std::make_unique<Graphics::PhysicalDevice>(
            m_vulkanSurfaceInstance->GetSurface(), m_vulkanInstance->GetInstance(), req_extensions,
            &req_features);

    m_vulkanDeviceInstance = std::make_unique<Graphics::Device>(
            m_vulkanPhysicalDeviceInstance.get(), m_vulkanInstance->GetInstance());

    m_vulkanCommandBufferInstance = std::make_unique<Graphics::CommandBuffer>(
            m_vulkanDeviceInstance.get());

    m_vulkanSwapchainInstance = std::make_unique<Graphics::Swapchain>(nullptr,
                                                                      m_vulkanDeviceInstance.get(),
                                                                      m_vulkanSurfaceInstance.get(),
                                                                      m_vulkanCommandBufferInstance.get());

    // texture loader
    m_textureLoaderInstance = std::make_unique<TextureLoader>(m_vulkanDeviceInstance.get(),
                                                              m_vulkanSwapchainInstance.get());
    m_textureLoaderInstance->load("/data/data/com.mcdev.zenithengine/files/statue.jpg");

    m_uniformBufferInstance = std::make_unique<Graphics::UniformBuffer>(
            m_vulkanDeviceInstance.get(), m_vulkanSwapchainInstance.get());
    m_uniformBufferInstance->allocateBuffer();

    m_descriptorSetsInstance = std::make_unique<Graphics::DescriptorSet>(
            m_vulkanDeviceInstance.get(), m_vulkanSwapchainInstance.get(),
            m_uniformBufferInstance.get(), m_textureLoaderInstance.get());

    m_vulkanPipelineInstance = std::make_unique<Graphics::Pipeline>(m_vulkanDeviceInstance.get(),
                                                                    m_vulkanSwapchainInstance.get(),
                                                                    m_descriptorSetsInstance.get(),
                                                                    "/data/data/com.mcdev.zenithengine/files/triangle.frag.spv",
                                                                    "/data/data/com.mcdev.zenithengine/files/triangle.vert.spv");

    m_vertexBufferInstance = std::make_unique<Graphics::VertexBuffer>(m_vulkanDeviceInstance.get(),
                                                                      vertices);
    m_vertexBufferInstance->allocateBuffer();

    // copy data to final buffer!! where the gpu will access the vertices of
    m_vertexBufferInstance->copyStagingToDeviceBuffer(m_vulkanCommandBufferInstance.get());

    // record all command buffers to frames
    m_vulkanCommandBufferInstance->createCommandBuffers(m_vulkanSwapchainInstance.get());
    m_vulkanCommandBufferInstance->begin(m_vulkanSwapchainInstance.get(),
                                         m_vulkanPipelineInstance.get(),
                                         m_descriptorSetsInstance.get(), vertices,
                                         m_vertexBufferInstance.get());
    m_vulkanCommandBufferInstance->end(m_vulkanSwapchainInstance.get());
}

void ZenithVK::Graphics::Renderer::setCameraPosition(glm::vec3 &newPosition) {
    m_cameraPosition = newPosition;
}

float g_fps = 0;
float g_frameTime = 0;
void ZenithVK::Graphics::Renderer::renderer() {
    m_lastTime = std::chrono::high_resolution_clock::now();
    m_running.store(true);
    m_renderThread = std::thread([this] {
        while (m_running.load()) {
            // draw frame

            // get free image to render
            m_vulkanSwapchainInstance->acquireNextImage(&m_swapChainImageIndex);

            // update camera pos
            m_uniformBufferInstance->update(m_lastTime.time_since_epoch().count() * 0.5f, m_swapChainImageIndex, m_cameraPosition);

            // get pre recorded command buffer to submit
            auto cmdFrame = m_vulkanCommandBufferInstance->GetCommandBuffer(m_swapChainImageIndex);

            // submit work to gpu
            m_vulkanSwapchainInstance->submitCommandBuffer(&cmdFrame, &m_swapChainImageIndex);

            // delta time deviation
            auto now = std::chrono::high_resolution_clock::now();
            std::chrono::duration<float> delta = now - m_lastTime;
            m_lastTime = now;

            // update frame metrics
            m_fps = 1.0f / delta.count();
            m_totalFrameTime = delta.count();

            g_fps = m_fps;
            g_frameTime = m_totalFrameTime;

            logger >> "FPS: " >> g_fps >> "FRAMETIME" >> g_frameTime >> "\n";
        }
    });
}

void ZenithVK::Graphics::Renderer::update(float deltaTime) {

}

ZenithVK::Graphics::Renderer::~Renderer() {
    m_running.store(false);
    if (m_renderThread.joinable()) m_renderThread.join();

    if (m_vulkanDeviceInstance) {
        if (m_deviceWaitIdle) m_deviceWaitIdle(m_vulkanDeviceInstance->GetDevice());
    }

    m_vulkanPipelineInstance.reset();
    m_descriptorSetsInstance.reset();
    m_vulkanCommandBufferInstance.reset();
    m_vertexBufferInstance.reset();
    m_textureLoaderInstance.reset();
    m_uniformBufferInstance.reset();
    m_vulkanSwapchainInstance.reset();
    m_vulkanDeviceInstance.reset();
    m_vulkanPhysicalDeviceInstance.reset();
    m_vulkanSurfaceInstance.reset();
    m_vulkanInstance.reset();
}


extern "C"
JNIEXPORT jfloat JNICALL
Java_com_mcdev_zenithengine_ui_activities_EngineVulkanRendererActivity_getCurrentFPS(JNIEnv *env,jobject thiz) {
    return g_fps;
}

extern "C"
JNIEXPORT jfloat JNICALL
Java_com_mcdev_zenithengine_ui_activities_EngineVulkanRendererActivity_getCurrentFrameTime(JNIEnv *env,jobject thiz) {
    return g_frameTime;
}