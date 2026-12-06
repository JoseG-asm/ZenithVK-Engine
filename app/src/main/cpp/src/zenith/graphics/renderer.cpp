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
#include "core/components/transform.h"
#include "core/components/renderable.h"
#include "core/components/entity.h"
#include "core/components/scene.h"
#include "core/components/command_encoder.h"
#include "graphics/driver.h"
#include "graphics/util.h"

#include <exception>

ZenithVK::Graphics::Util::Log logger(ANDROID_LOG_ERROR, "ZenithVK Renderer");

ZenithVK::Graphics::Renderer::Renderer(ANativeWindow *window) : m_running(false) {
    m_deviceWaitIdle = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDeviceWaitIdle>(
            "vkDeviceWaitIdle");

    m_vulkanInstance = std::make_unique<Graphics::Instance>(ZENITHVK_ENABLE_VULKAN_VALIDATION != 0);

    // real metrics
    u32 width  = ANativeWindow_getWidth(window);
    u32 height = ANativeWindow_getHeight(window);

    m_vulkanSurfaceInstance = std::make_unique<Android::Surface>(m_vulkanInstance->GetInstance(),
                                                                 window);

    VkPhysicalDeviceFeatures req_features{};
    req_features.fillModeNonSolid = VK_TRUE;
    req_features.samplerAnisotropy = VK_TRUE;
    req_features.sampleRateShading = VK_TRUE;

    std::vector<const char *> req_extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    m_vulkanPhysicalDeviceInstance = std::make_unique<Graphics::PhysicalDevice>(
            m_vulkanSurfaceInstance->GetSurface(), m_vulkanInstance->GetInstance(), req_extensions,
            &req_features);

    m_vulkanDeviceInstance = std::make_unique<Graphics::Device>(
            m_vulkanPhysicalDeviceInstance.get(), m_vulkanInstance->GetInstance());

    m_vulkanCommandBufferInstance = std::make_unique<Graphics::CommandBuffer>(
            m_vulkanDeviceInstance.get());

    VkExtent2D customExtent{width, height};

    m_vulkanSwapchainInstance = std::make_unique<Graphics::Swapchain>(nullptr,
                                                                      m_vulkanDeviceInstance.get(),
                                                                      m_vulkanSurfaceInstance.get(),
                                                                      m_vulkanCommandBufferInstance.get());

    m_descriptorSetsInstance = std::make_unique<DescriptorSet>(m_vulkanDeviceInstance.get(),
                                                               m_vulkanSwapchainInstance.get());

    m_vulkanPipelineInstance = std::make_unique<Graphics::Pipeline>(m_vulkanDeviceInstance.get(),
                                                                    m_vulkanSwapchainInstance.get(),
                                                                    m_descriptorSetsInstance.get(),
                                                                    "/data/data/com.mcdev.zenithengine/files/triangle.frag.spv",
                                                                    "/data/data/com.mcdev.zenithengine/files/triangle.vert.spv");

    // create all primary command buffers to frames
    m_descriptorSetsInstance->allocateDescriptorSets();
    m_vulkanCommandBufferInstance->createCommandBuffers(m_vulkanSwapchainInstance.get());

    try {
        m_scene = std::make_unique<Scene>(m_vulkanPipelineInstance.get(),
                                          m_descriptorSetsInstance.get(),
                                          m_vulkanSwapchainInstance.get(), m_vulkanDeviceInstance.get(),
                                          m_vulkanCommandBufferInstance.get());
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Scene initialization failed: %s", error.what());
        return;
    }

    //EntityID cube = m_scene->newEntity();
   // m_scene->addComponent<Camera>(cube);
   // m_scene->addComponent<Transform>(cube);
   // m_scene->addComponent<Sampler2D>(cube);
   // m_scene->addComponent<TextureLoader>(cube,
      //                                   "/data/data/com.mcdev.zenithengine/files/statue.jpg");

    //m_scene->addComponent<MeshManager>(cube);
    //m_scene->addComponent<CommandEncoder>(cube);

    // new renderable object
    auto object = std::make_unique<Renderable>(m_vulkanPipelineInstance.get(),
                                               m_descriptorSetsInstance.get(),
                                               m_vulkanSwapchainInstance.get(),
                                               m_vulkanDeviceInstance.get(),
                                               m_vulkanCommandBufferInstance.get(),
                                               "/data/data/com.mcdev.zenithengine/files/statue.jpg");


    m_scene->addObject({"cube", std::move(object)});

}

float g_fps = 0;
float g_frameTime = 0;

void ZenithVK::Graphics::Renderer::renderer() {
    if (!m_scene) {
        return;
    }

    m_scene->computeDeltaDeviation();
    m_running.store(true);
    m_renderThread = std::thread([this] {
        while (m_running.load()) {
            const VkResult frameResult = m_scene->drawScene();
            if (frameResult == VK_TIMEOUT || frameResult == VK_NOT_READY) {
                continue;
            }
            if (frameResult != VK_SUCCESS && frameResult != VK_SUBOPTIMAL_KHR) {
                __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Render loop stopped after a frame failure");
                break;
            }

            m_scene->update(m_scene->GetDeltaDeviation(), [] (float deltaTime, Scene* scene) {
                scene->GetObject("cube")->GetTransform()->rotate({0.0f, deltaTime * glm::radians(45.0f), 0.0f});
            });

            m_fps = 1.0f / m_scene->GetDeltaDeviation();
            m_totalFrameTime = m_scene->GetDeltaDeviation();

            g_fps = m_fps;
            g_frameTime = m_scene->GetDeltaDeviation();
        }
        m_running.store(false);
    });
}

ZenithVK::Graphics::Renderer::~Renderer() {
    m_running.store(false);
    if (m_renderThread.joinable()) m_renderThread.join();

    if (m_vulkanDeviceInstance && m_deviceWaitIdle) {
        Util::logVkResult(m_deviceWaitIdle(m_vulkanDeviceInstance->GetDevice()), "vkDeviceWaitIdle (renderer teardown)");
    }

    m_scene.reset();
    m_descriptorSetsInstance.reset();
    m_vulkanPipelineInstance.reset();
    m_vulkanCommandBufferInstance.reset();
    m_vulkanSwapchainInstance.reset();
    m_vulkanDeviceInstance.reset();
    m_vulkanPhysicalDeviceInstance.reset();
    m_vulkanSurfaceInstance.reset();
    m_vulkanInstance.reset();
}


extern "C"
JNIEXPORT jfloat JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_getCurrentFPS(JNIEnv *env,
                                                                                     jobject thiz) {
    return g_fps;
}

extern "C"
JNIEXPORT jfloat JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_getCurrentFrameTime(
        JNIEnv *env, jobject thiz) {
    return g_frameTime;
}
