#include "renderer.h"


#include "graphics/devices/instance.h"
#include "android/surface_android.h"
#include "graphics/devices/physical_device.h"
#include "graphics/devices/device.h"
#include "graphics/pipelines/shader.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/antialiasing/msaa.h"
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
#include "graphics/benchmark.h"

#include <android/trace.h>
#include <chrono>
#include <functional>

namespace {
    std::atomic<float> g_frameTime{0.0f};

    class TraceSection {
    public:
        explicit TraceSection(const char* name) : m_enabled(ATrace_isEnabled()) {
            if (m_enabled) {
                ATrace_beginSection(name);
            }
        }

        ~TraceSection() {
            if (m_enabled) {
                ATrace_endSection();
            }
        }

        TraceSection(const TraceSection&) = delete;
        TraceSection& operator=(const TraceSection&) = delete;

    private:
        bool m_enabled;
    };
}

ZenithVK::Graphics::Util::Log logger(ANDROID_LOG_ERROR, "ZenithVK Renderer");

ZenithVK::Graphics::Renderer::Renderer(ANativeWindow* window, const std::string& assetDirectory,
                                       const RendererConfig& config)
        : m_window(window), m_assetDirectory(assetDirectory), m_config(config), m_running(false) {
    m_config.validate();
}

VkExtent2D ZenithVK::Graphics::Renderer::windowExtent() const {
    const int width = ANativeWindow_getWidth(m_window);
    const int height = ANativeWindow_getHeight(m_window);
    if (width <= 0 || height <= 0) throw std::runtime_error("Native window has no drawable extent");
    return {static_cast<u32>(width), static_cast<u32>(height)};
}

void ZenithVK::Graphics::Renderer::initialize() {
    const TraceSection trace("ZenithVK initialize");
    m_vulkanInstance = std::make_unique<Graphics::Instance>(ZENITHVK_ENABLE_VULKAN_VALIDATION != 0);

    m_vulkanSurfaceInstance = std::make_unique<Android::Surface>(m_vulkanInstance->GetInstance(), m_window);
    m_vulkanPhysicalDeviceInstance = std::make_unique<Graphics::PhysicalDevice>(
            m_vulkanSurfaceInstance->GetSurface(), *m_vulkanInstance);
    m_vulkanDeviceInstance = std::make_unique<Graphics::Device>(
            m_vulkanPhysicalDeviceInstance.get(), m_vulkanInstance->GetInstance());
    if (!m_running.load()) return;

    createSwapchainResources();
}

bool ZenithVK::Graphics::Renderer::createSwapchainResources() {
    const VkExtent2D extent = windowExtent();
    const VkSwapchainKHR oldSwapchain = m_vulkanSwapchainInstance
            ? m_vulkanSwapchainInstance->GetHandle() : VK_NULL_HANDLE;

    auto commandBuffers = std::make_unique<Graphics::CommandBuffer>(m_vulkanDeviceInstance.get());
    auto swapchain = std::make_unique<Graphics::Swapchain>(extent, m_vulkanDeviceInstance.get(),
            m_vulkanSurfaceInstance.get(), commandBuffers.get(), m_config, oldSwapchain);
    // Once vkCreateSwapchainKHR succeeds, the old chain is retired and cannot be used again.
    if (!m_running.load()) return false;
    commandBuffers->createCommandBuffers(swapchain.get());

    auto descriptors = std::make_unique<DescriptorSet>(m_vulkanDeviceInstance.get(), swapchain.get());
    auto pipeline = std::make_unique<Graphics::Pipeline>(m_vulkanDeviceInstance.get(), swapchain.get(),
            descriptors.get(), m_config, m_assetDirectory + "/triangle.frag.spv", m_assetDirectory + "/triangle.vert.spv");
    auto scene = std::make_unique<Scene>(pipeline.get(), descriptors.get(), swapchain.get(),
            m_vulkanDeviceInstance.get(), commandBuffers.get(), m_assetDirectory, m_config);
    auto object = std::make_unique<Renderable>(pipeline.get(), descriptors.get(), swapchain.get(),
            m_vulkanDeviceInstance.get(), commandBuffers.get(), m_assetDirectory + "/statue.jpg", m_config);
    scene->addObject({"cube", std::move(object)});
    if (!m_running.load()) return false;

    const auto& details = swapchain->GetSwapchainDetails();
    const auto& features = m_vulkanDeviceInstance->GetEnabledFeatures();
    const float anisotropyLimit = m_vulkanDeviceInstance->GetProperties().limits.maxSamplerAnisotropy;
    m_negotiated.presentMode = details.present_mode;
    m_negotiated.swapchainImages = details.imageCount;
    m_negotiated.samples = swapchain->GetAntialiasingMethod<Msaa>()->GetSamplesCount();
    m_negotiated.sampleShading = pipeline->IsSampleShadingEnabled();
    m_negotiated.anisotropicFiltering = RendererConfig::negotiateAnisotropy(
            m_config.requested, features.samplerAnisotropy, anisotropyLimit);
    m_negotiated.maxAnisotropy = m_negotiated.anisotropicFiltering
            ? RendererConfig::negotiateMaxAnisotropy(m_config.requested, anisotropyLimit) : 1.0f;
    m_negotiated.framesInFlight = scene->GetFramesInFlight();
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Renderer config requested: images=%u present=%d maxSamples=%u sampleShading=%u "
                        "anisotropy=%u maxAnisotropy=%.1f framesInFlight=%u | negotiated: images=%u present=%d "
                        "samples=%u sampleShading=%u anisotropy=%u maxAnisotropy=%.1f framesInFlight=%u",
                        m_config.requested.swapchainImages, static_cast<int>(m_config.requested.presentMode),
                        m_config.requested.maxSamples, m_config.requested.sampleShading ? 1u : 0u,
                        m_config.requested.anisotropicFiltering ? 1u : 0u, m_config.requested.maxAnisotropy,
                        m_config.requested.maxFramesInFlight,
                        m_negotiated.swapchainImages, static_cast<int>(m_negotiated.presentMode),
                        static_cast<u32>(m_negotiated.samples), m_negotiated.sampleShading ? 1u : 0u,
                        m_negotiated.anisotropicFiltering ? 1u : 0u, m_negotiated.maxAnisotropy,
                        m_negotiated.framesInFlight);

    // Commit in dependency order; each assignment releases the previous generation.
    m_scene = std::move(scene);
    m_vulkanPipelineInstance = std::move(pipeline);
    m_descriptorSetsInstance = std::move(descriptors);
    m_vulkanCommandBufferInstance = std::move(commandBuffers);
    m_vulkanSwapchainInstance = std::move(swapchain);
    return true;
}

bool ZenithVK::Graphics::Renderer::recreateSwapchain() {
    if (!m_vulkanDeviceInstance || !m_vulkanDeviceInstance->HasPresentFences()) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Swapchain recreation skipped: present fences unavailable");
        return false;
    }
    const TraceSection trace("ZenithVK recreate swapchain");
    if (!m_vulkanDeviceInstance->waitForSubmittedWork()) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                            "Swapchain recreation could not confirm GPU completion");
        return false;
    }
    if (m_scene && !m_scene->waitForPresentation()) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                            "Swapchain recreation could not confirm presentation retirement");
        return false;
    }
    try {
        if (!createSwapchainResources()) return false;
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Swapchain recreated");
        return true;
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Swapchain recreation failed: %s", error.what());
        return false;
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Swapchain recreation failed: unknown exception");
        return false;
    }
}

bool ZenithVK::Graphics::Renderer::swapchainNeedsRecreation() {
    if (!m_vulkanSwapchainInstance) return false;
    try {
        const VkExtent2D extent = windowExtent();
        // The driver capability query costs milliseconds, and a resize reaches the Surface callback,
        // which rebuilds the renderer. The query therefore only runs for a window-extent change.
        const auto& details = m_vulkanSwapchainInstance->GetSwapchainDetails();
        if (extent.width == details.displayExtent.width && extent.height == details.displayExtent.height) {
            return false;
        }
        return m_vulkanSwapchainInstance->needsRecreation(extent);
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Swapchain capability query failed: %s", error.what());
        return false;
    }
}

void ZenithVK::Graphics::Renderer::renderer() {
    g_frameTime.store(0.0f, std::memory_order_relaxed);
    m_running.store(true);
    m_renderThread = std::thread([this] {
        try {
            if (m_running.load()) initialize();
            if (m_running.load()) runFrames();
        } catch (const std::exception& error) {
            __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Renderer failed: %s", error.what());
        } catch (...) {
            __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Renderer failed: unknown exception");
        }
        g_frameTime.store(0.0f, std::memory_order_relaxed);
        releaseResources();
        m_running.store(false);
    });
}

void ZenithVK::Graphics::Renderer::runFrames() {
    using Clock = std::chrono::steady_clock;
    constexpr u32 SURFACE_CHECK_INTERVAL = 30;
    constexpr u32 MAX_SUBOPTIMAL_RECREATIONS = 3;
    auto lastFrame = Clock::now();
    auto lastUpdate = lastFrame;
    u32 framesUntilSurfaceCheck = SURFACE_CHECK_INTERVAL;
    u32 suboptimalRecreations = 0;
    bool warnedSuboptimalWithoutFences = false;
    bool checkedAfterFirstPresent = false;
    const std::function<void(Scene&)> updateScene = [&lastUpdate](Scene& scene) {
        // A benchmark run keeps the workload identical across revisions and runs.
        if constexpr (Benchmark::ENABLED) return;
        const auto now = Clock::now();
        const float deltaTime = std::chrono::duration<float>(now - lastUpdate).count();
        lastUpdate = now;
        if (auto* object = scene.GetObject("cube")) {
            object->GetTransform()->rotate({0.0f, deltaTime * glm::radians(45.0f), 0.0f});
        }
    };
    while (m_running.load()) {
        const TraceSection trace("ZenithVK frame");
        const VkResult frameResult = m_scene->drawScene(m_running, updateScene);
        Benchmark::EndFrame();
        if (frameResult == VK_TIMEOUT || frameResult == VK_NOT_READY) continue;
        if (frameResult == VK_ERROR_SURFACE_LOST_KHR) {
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Render loop stopped after surface loss; the Surface lifecycle owns recovery");
            break;
        }
        if (frameResult == VK_ERROR_OUT_OF_DATE_KHR) {
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Swapchain out of date; recreating");
            if (!recreateSwapchain()) break;
            framesUntilSurfaceCheck = SURFACE_CHECK_INTERVAL;
            suboptimalRecreations = 0;
            continue;
        }
        if (frameResult != VK_SUCCESS && frameResult != VK_SUBOPTIMAL_KHR) {
            __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Render loop stopped after a frame failure");
            break;
        }

        // Android may only publish the surface's final image-count range after the first present, so
        // one full capability comparison runs once instead of relying on the extent-gated poll.
        if (!checkedAfterFirstPresent && frameResult == VK_SUCCESS) {
            checkedAfterFirstPresent = true;
            if (swapchainNeedsRecreation()) {
                __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                    "Surface capabilities settled after the first present; recreating");
                if (!recreateSwapchain()) break;
                framesUntilSurfaceCheck = SURFACE_CHECK_INTERVAL;
                suboptimalRecreations = 0;
                continue;
            }
        }

        bool recreated = false;
        if (--framesUntilSurfaceCheck == 0) {
            framesUntilSurfaceCheck = SURFACE_CHECK_INTERVAL;
            bool capabilitiesChanged = false;
            if constexpr (Benchmark::ENABLED) {
                const auto checkStart = Clock::now();
                capabilitiesChanged = swapchainNeedsRecreation();
                Benchmark::AddCapabilityCheck(
                        std::chrono::duration<double, std::milli>(Clock::now() - checkStart).count());
            } else {
                capabilitiesChanged = swapchainNeedsRecreation();
            }
            if (capabilitiesChanged) {
                __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Surface capabilities changed; recreating");
                if (!recreateSwapchain()) break;
                recreated = true;
                suboptimalRecreations = 0;
            }
        }

        if (!recreated && frameResult == VK_SUBOPTIMAL_KHR) {
            if (!m_vulkanDeviceInstance->HasPresentFences()) {
                if (!warnedSuboptimalWithoutFences) {
                    warnedSuboptimalWithoutFences = true;
                    __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                        "Swapchain is suboptimal and present fences are unavailable; continuing without recreation");
                }
            } else if (suboptimalRecreations < MAX_SUBOPTIMAL_RECREATIONS) {
                ++suboptimalRecreations;
                __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                    "Swapchain is suboptimal; recreation %u of %u",
                                    suboptimalRecreations, MAX_SUBOPTIMAL_RECREATIONS);
                if (!recreateSwapchain()) break;
            } else if (suboptimalRecreations == MAX_SUBOPTIMAL_RECREATIONS) {
                ++suboptimalRecreations;
                __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                    "Swapchain remains suboptimal after %u recreations; keeping the current chain",
                                    MAX_SUBOPTIMAL_RECREATIONS);
            }
        } else if (!recreated && frameResult == VK_SUCCESS) {
            suboptimalRecreations = 0;
        }

        const auto now = Clock::now();
        g_frameTime.store(std::chrono::duration<float>(now - lastFrame).count(), std::memory_order_relaxed);
        lastFrame = now;
    }
}

void ZenithVK::Graphics::Renderer::releaseResources() noexcept {
    const TraceSection trace("ZenithVK teardown");
    bool completionConfirmed = true;
    if (m_vulkanDeviceInstance && !m_vulkanDeviceInstance->waitForSubmittedWork()) {
        completionConfirmed = false;
    }
    if (completionConfirmed && m_scene && !m_scene->waitForPresentation()) {
        completionConfirmed = false;
    }
    if (!completionConfirmed) {
        // Vulkan requires every child object to be destroyed before vkDestroyDevice, but a
        // persistent host failure gives no proof that pending work or the presentation engine has
        // released this generation. Leaking the device-owned objects is safer than invoking
        // destruction on resources the GPU may still reference. This is a last-resort path.
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                            "GPU completion unconfirmed; abandoning Vulkan objects instead of destroying them");
        (void) m_scene.release();
        (void) m_vulkanPipelineInstance.release();
        (void) m_descriptorSetsInstance.release();
        (void) m_vulkanSwapchainInstance.release();
        (void) m_vulkanCommandBufferInstance.release();
        (void) m_vulkanDeviceInstance.release();
        (void) m_vulkanPhysicalDeviceInstance.release();
        (void) m_vulkanSurfaceInstance.release();
        (void) m_vulkanInstance.release();
        return;
    }

    m_scene.reset();
    m_vulkanPipelineInstance.reset();
    m_descriptorSetsInstance.reset();
    m_vulkanSwapchainInstance.reset();
    m_vulkanCommandBufferInstance.reset();
    m_vulkanDeviceInstance.reset();
    m_vulkanPhysicalDeviceInstance.reset();
    m_vulkanSurfaceInstance.reset();
    m_vulkanInstance.reset();
}

ZenithVK::Graphics::Renderer::~Renderer() {
    const TraceSection trace("ZenithVK stop/join");
    m_running.store(false);
    if (m_renderThread.joinable()) m_renderThread.join();
}

extern "C"
JNIEXPORT jfloat JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_getCurrentFPS(JNIEnv *env,
                                                                                     jobject thiz) {
    const float frameTime = g_frameTime.load(std::memory_order_relaxed);
    return frameTime > 0.0f ? 1.0f / frameTime : 0.0f;
}

extern "C"
JNIEXPORT jfloat JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_getCurrentFrameTime(
        JNIEnv *env, jobject thiz) {
    return g_frameTime.load(std::memory_order_relaxed);
}
