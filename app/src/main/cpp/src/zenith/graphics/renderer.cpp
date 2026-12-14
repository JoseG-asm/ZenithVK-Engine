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
#include <algorithm>
#include <chrono>
#include <cmath>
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
                                       const EngineConfig& config)
        : m_window(window), m_assetDirectory(assetDirectory), m_config(config), m_running(false) {
    m_config.renderer.validate();
    // SceneManager starts at its compile-time default (Scene1); adopt the configured initial scene
    // before the first generation is built. Without this the manager ignored EngineConfig::initialScene.
    m_scenes.SetActive(m_config.initialScene);
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Scene init: requestedInitialScene=%u activeScene=%u",
                        static_cast<unsigned>(m_config.initialScene),
                        static_cast<unsigned>(m_scenes.Active()));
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
    logMemoryBudget();

    createSwapchainResources(m_scenes.Active());
}

void ZenithVK::Graphics::Renderer::logMemoryBudget() const {
    // memory_budget is queried at startup and once per report interval, never per frame.
    Device::MemoryBudget budget{};
    if (!m_vulkanDeviceInstance->TryGetMemoryBudget(budget)) return;
    for (u32 heap = 0; heap < budget.heapCount; ++heap) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Memory budget heap[%u]: usage=%.1f MiB budget=%.1f MiB", heap,
                            static_cast<double>(budget.heapUsage[heap]) / (1024.0 * 1024.0),
                            static_cast<double>(budget.heapBudget[heap]) / (1024.0 * 1024.0));
    }
}

std::unique_ptr<ZenithVK::Graphics::Scene> ZenithVK::Graphics::Renderer::createSceneContent(
        SceneId sceneId, Pipeline* pipeline, DescriptorSet* descriptors, Swapchain* swapchain,
        CommandBuffer* commandBuffers) {
    // Scene content is independent of the swapchain generation: it borrows the render pass, framebuffers,
    // arenas, pipeline and descriptor allocator that already exist.
    auto scene = std::make_unique<Scene>(pipeline, descriptors, swapchain, m_vulkanDeviceInstance.get(),
                                         commandBuffers, m_assetDirectory, m_config, sceneId,
                                         &m_cameraInput);
    auto object = std::make_unique<Renderable>(pipeline, descriptors, swapchain,
                                               m_vulkanDeviceInstance.get(), commandBuffers,
                                               m_assetDirectory + "/statue.jpg", m_config.renderer,
                                               scene->GetMeshArena());
    scene->addObject({"cube", std::move(object)});
    return scene;
}

bool ZenithVK::Graphics::Renderer::createSwapchainResources(SceneId sceneId) {
    const auto buildStart = std::chrono::steady_clock::now();
    const VkExtent2D extent = windowExtent();
    const VkSwapchainKHR oldSwapchain = m_vulkanSwapchainInstance
            ? m_vulkanSwapchainInstance->GetHandle() : VK_NULL_HANDLE;

    auto commandBuffers = std::make_unique<Graphics::CommandBuffer>(m_vulkanDeviceInstance.get());
    auto swapchain = std::make_unique<Graphics::Swapchain>(extent, m_vulkanDeviceInstance.get(),
            m_vulkanSurfaceInstance.get(), commandBuffers.get(), m_config.renderer, oldSwapchain);
    // Once vkCreateSwapchainKHR succeeds, the old chain is retired and cannot be used again.
    if (!m_running.load()) return false;
    commandBuffers->createCommandBuffers(swapchain.get());
    const double swapchainMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - buildStart).count();

    auto descriptors = std::make_unique<DescriptorSet>(m_vulkanDeviceInstance.get(), swapchain.get());
    auto pipeline = std::make_unique<Graphics::Pipeline>(m_vulkanDeviceInstance.get(), swapchain.get(),
            descriptors.get(), m_config.renderer, m_assetDirectory + "/triangle.frag.spv", m_assetDirectory + "/triangle.vert.spv");
    auto scene = createSceneContent(sceneId, pipeline.get(), descriptors.get(), swapchain.get(),
                                    commandBuffers.get());
    if (!m_running.load()) return false;
    const double sceneResourcesMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - buildStart).count();

    const auto& details = swapchain->GetSwapchainDetails();
    const auto& features = m_vulkanDeviceInstance->GetEnabledFeatures();
    const float anisotropyLimit = m_vulkanDeviceInstance->GetProperties().limits.maxSamplerAnisotropy;
    m_negotiated.presentMode = details.present_mode;
    m_negotiated.swapchainImages = details.imageCount;
    m_negotiated.samples = swapchain->GetAntialiasingMethod<Msaa>()->GetSamplesCount();
    m_negotiated.sampleShading = pipeline->IsSampleShadingEnabled();
    m_negotiated.anisotropicFiltering = RendererConfig::negotiateAnisotropy(
            m_config.renderer.requested, features.samplerAnisotropy, anisotropyLimit);
    m_negotiated.maxAnisotropy = m_negotiated.anisotropicFiltering
            ? RendererConfig::negotiateMaxAnisotropy(m_config.renderer.requested, anisotropyLimit) : 1.0f;
    m_negotiated.framesInFlight = scene->GetFramesInFlight();
    m_negotiated.maxPresentsInFlight = scene->GetMaxPresentsInFlight();
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Renderer config requested: images=%u present=%d maxSamples=%u sampleShading=%u "
                        "anisotropy=%u maxAnisotropy=%.1f framesInFlight=%u pacing=%u | negotiated: images=%u "
                        "present=%d samples=%u sampleShading=%u anisotropy=%u maxAnisotropy=%.1f "
                        "framesInFlight=%u pacing=%u",
                        m_config.renderer.requested.swapchainImages, static_cast<int>(m_config.renderer.requested.presentMode),
                        m_config.renderer.requested.maxSamples, m_config.renderer.requested.sampleShading ? 1u : 0u,
                        m_config.renderer.requested.anisotropicFiltering ? 1u : 0u, m_config.renderer.requested.maxAnisotropy,
                        m_config.renderer.requested.maxFramesInFlight, m_config.renderer.requested.maxPresentsInFlight,
                        m_negotiated.swapchainImages, static_cast<int>(m_negotiated.presentMode),
                        static_cast<u32>(m_negotiated.samples), m_negotiated.sampleShading ? 1u : 0u,
                        m_negotiated.anisotropicFiltering ? 1u : 0u, m_negotiated.maxAnisotropy,
                        m_negotiated.framesInFlight, m_negotiated.maxPresentsInFlight);

    // Commit in dependency order; each assignment releases the previous generation.
    m_scene = std::move(scene);
    m_vulkanPipelineInstance = std::move(pipeline);
    m_descriptorSetsInstance = std::move(descriptors);
    m_vulkanCommandBufferInstance = std::move(commandBuffers);
    m_vulkanSwapchainInstance = std::move(swapchain);
    m_lastSurfaceExtent = extent;
    ++m_swapchainRecreations;
    const double commitMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - buildStart).count() - sceneResourcesMs;
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Scene build: scene=%u swapchain=%.1f ms resources=%.1f ms commitDestroy=%.1f ms "
                        "total=%.1f ms",
                        static_cast<unsigned>(sceneId), swapchainMs, sceneResourcesMs - swapchainMs,
                        commitMs, swapchainMs + (sceneResourcesMs - swapchainMs) + commitMs);
    return true;
}

bool ZenithVK::Graphics::Renderer::recreateSwapchain() {
    return recreateSwapchain(m_scenes.Active());
}

bool ZenithVK::Graphics::Renderer::recreateSwapchain(SceneId scene) {
    if (!m_vulkanDeviceInstance || !m_vulkanDeviceInstance->HasPresentFences()) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Swapchain recreation skipped: present fences unavailable");
        return false;
    }
    const TraceSection trace("ZenithVK recreate swapchain");
    const auto waitStart = std::chrono::steady_clock::now();
    if (!m_vulkanDeviceInstance->waitForSubmittedWork()) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                            "Swapchain recreation could not confirm GPU completion");
        return false;
    }
    const double waitMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - waitStart).count();
    const auto presentStart = std::chrono::steady_clock::now();
    if (m_scene && !m_scene->waitForPresentation()) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                            "Swapchain recreation could not confirm presentation retirement");
        return false;
    }
    const double presentMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - presentStart).count();
    try {
        const auto rebuildStart = std::chrono::steady_clock::now();
        if (!createSwapchainResources(scene)) return false;
        const double rebuildMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - rebuildStart).count();
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Swapchain recreated scene=%u waitSubmit=%.1f ms waitPresent=%.1f ms "
                            "rebuild=%.1f ms",
                            static_cast<unsigned>(scene), waitMs, presentMs, rebuildMs);
        return true;
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Swapchain recreation failed: %s", error.what());
        return false;
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Swapchain recreation failed: unknown exception");
        return false;
    }
}

bool ZenithVK::Graphics::Renderer::rebuildSceneContent(SceneId sceneId) {
    // Content-only switch: prove completion for the resources the old scene owns (its per-slot fences,
    // render-finished semaphores and arenas), build the next content against the current swapchain
    // generation, and publish it only on success. No swapchain, render pass, framebuffer, pipeline,
    // descriptor allocator or command buffer is recreated here.
    if (!m_vulkanDeviceInstance || !m_vulkanDeviceInstance->HasPresentFences()) return false;
    const auto waitStart = std::chrono::steady_clock::now();
    if (!m_vulkanDeviceInstance->waitForSubmittedWork()) return false;
    const double waitSubmitMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - waitStart).count();
    const auto presentStart = std::chrono::steady_clock::now();
    if (m_scene && !m_scene->waitForPresentation()) return false;
    const double waitPresentMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - presentStart).count();
    try {
        const auto buildStart = std::chrono::steady_clock::now();
        auto scene = createSceneContent(sceneId, m_vulkanPipelineInstance.get(),
                                        m_descriptorSetsInstance.get(), m_vulkanSwapchainInstance.get(),
                                        m_vulkanCommandBufferInstance.get());
        if (!m_running.load()) return false;
        const double buildMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - buildStart).count();
        m_scene = std::move(scene);
        // Primaries recorded for the previous content still reference its secondaries and arenas; mark
        // them dirty so the next frame re-records before executing anything.
        m_vulkanCommandBufferInstance->invalidatePrimaries();
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Scene content rebuilt: scene=%u waitSubmit=%.1f ms waitPresent=%.1f ms "
                            "build=%.1f ms reused=swapchain,pipeline,renderpass,framebuffers,commandbuffers "
                            "swapchainRecreations=%llu",
                            static_cast<unsigned>(sceneId), waitSubmitMs, waitPresentMs, buildMs,
                            static_cast<unsigned long long>(m_swapchainRecreations));
        return true;
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Scene content build failed: %s; keeping the active scene", error.what());
        return false;
    } catch (...) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Scene content build failed: unknown exception; keeping the active scene");
        return false;
    }
}

bool ZenithVK::Graphics::Renderer::swapchainNeedsRecreation(bool& fullQuery) {
    fullQuery = false;
    if (!m_vulkanSwapchainInstance) return false;
    try {
        const VkExtent2D extent = windowExtent();
        // The driver capability query costs milliseconds, and a resize reaches the Surface callback,
        // which rebuilds the renderer. The gate compares the native window extent with the extent the
        // swapchain recorded, so only a real window change reaches the full query. The swapchain image
        // extent may already be swapped for the pre-transform and must not be used here.
        const auto& details = m_vulkanSwapchainInstance->GetSwapchainDetails();
        if (extent.width == details.windowExtent.width && extent.height == details.windowExtent.height) {
            return false;
        }
        fullQuery = true;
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

void ZenithVK::Graphics::Renderer::onSticks(float leftX, float leftY, float rightX, float rightY) {
    // The Activity owns the joystick geometry and pointer assignment; the renderer only normalizes
    // the axes and hands them to the thread-safe input state. Deadzone, sensitivity and speeds are
    // applied by CameraController on the render thread.
    const auto clampAxis = [](float value) { return std::clamp(value, -1.0f, 1.0f); };
    CameraInput::State state;
    state.move.x = clampAxis(leftX);
    state.move.y = clampAxis(leftY);
    state.look.x = clampAxis(rightX);
    state.look.y = clampAxis(rightY);
    m_cameraInput.set(state);
}

void ZenithVK::Graphics::Renderer::resetSticks() {
    m_cameraInput.reset();
}
void ZenithVK::Graphics::Renderer::requestScene(u32 sceneId) noexcept {
    if (sceneId > static_cast<u32>(SceneId::Stress)) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Scene switch: requested=%u result=rejected reason=unknown scene id", sceneId);
        return;
    }
    const auto requested = static_cast<SceneId>(sceneId);
    if (requested == m_scenes.Active()) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Scene switch: requested=%u active=%u result=noop", sceneId,
                            static_cast<unsigned>(m_scenes.Active()));
        return;
    }
    m_sceneRequestNanos.store(std::chrono::steady_clock::now().time_since_epoch().count(),
                              std::memory_order_release);
    m_scenes.Request(requested);
}

void ZenithVK::Graphics::Renderer::requestSurfaceResize(int width, int height) noexcept {
    if (width <= 0 || height <= 0) return;
    m_pendingSurfaceWidth.store(width, std::memory_order_release);
    m_pendingSurfaceHeight.store(height, std::memory_order_release);
    m_hasPendingSurfaceResize.store(true, std::memory_order_release);
}

void ZenithVK::Graphics::Renderer::runFrames() {
    using Clock = std::chrono::steady_clock;
    constexpr u32 SURFACE_CHECK_INTERVAL = 30;
    constexpr u32 MAX_SUBOPTIMAL_RECREATIONS = 3;
    auto lastFrame = Clock::now();
    auto lastUpdate = lastFrame;
    u32 framesUntilSurfaceCheck = SURFACE_CHECK_INTERVAL;
    constexpr u32 MEMORY_REPORT_INTERVAL = 600;
    u32 framesUntilMemoryReport = MEMORY_REPORT_INTERVAL;
    u32 suboptimalRecreations = 0;
    bool warnedSuboptimalWithoutFences = false;
    bool checkedAfterFirstPresent = false;
    const std::function<void(Scene&)> updateScene = [&lastUpdate](Scene& scene) {
        const auto now = Clock::now();
        const float deltaTime = std::chrono::duration<float>(now - lastUpdate).count();
        lastUpdate = now;
        // The delta time is always published: the camera integrates stick input with it and the space
        // scene animates its cubes with it, in every build. A benchmark run freezes only the demo
        // rotation, so repeated captures keep the same workload without disabling the scene motion.
        scene.SetFrameDeltaTime(deltaTime);
        if constexpr (Benchmark::ENABLED) return;
        if (auto* object = scene.GetObject("cube")) {
            object->GetTransform()->rotate({0.0f, deltaTime * glm::radians(45.0f), 0.0f});
        }
    };
    while (m_running.load()) {
        // Safe point: a switch is only applied between frames. Everything submitted earlier is retired
        // first, so the scene and its descriptors cannot be replaced under an in-flight submission.
        SceneId requestedScene = SceneId::Scene1;
        if (m_scenes.ConsumeRequest(requestedScene) && requestedScene != m_scenes.Active()) {
            const SceneId activeScene = m_scenes.Active();
            // Request-to-processing latency, measured from the requesting thread's timestamp.
            const long long requestedAt = m_sceneRequestNanos.load(std::memory_order_acquire);
            const double latencyMs = requestedAt > 0
                    ? std::chrono::duration<double, std::milli>(
                            Clock::now().time_since_epoch() - Clock::duration(requestedAt)).count()
                    : 0.0;
            if (!m_vulkanDeviceInstance->HasPresentFences()) {
                // Rejecting before any destruction keeps the active scene and the current generation.
                __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                    "Scene switch: requested=%u active=%u result=rejected "
                                    "reason=present fences unavailable latency=%.1f ms",
                                    static_cast<unsigned>(requestedScene), static_cast<unsigned>(activeScene),
                                    latencyMs);
            } else {
                const auto switchStart = Clock::now();
                if (!rebuildSceneContent(requestedScene)) {
                    const double failedMs = std::chrono::duration<double, std::milli>(
                            Clock::now() - switchStart).count();
                    __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                                        "Scene switch: requested=%u active=%u result=failed "
                                        "reason=content rebuild latency=%.1f ms elapsed=%.1f ms",
                                        static_cast<unsigned>(requestedScene),
                                        static_cast<unsigned>(activeScene), latencyMs, failedMs);
                    // The old scene and the current generation are still intact; keep rendering them.
                    continue;
                }
                m_scenes.SetActive(requestedScene);
                m_switchCompletedAt = Clock::now();
                m_logFirstFrameAfterSwitch = true;
                const double switchMs = std::chrono::duration<double, std::milli>(
                        Clock::now() - switchStart).count();
                __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                    "Scene switch: requested=%u active=%u result=ok mode=content "
                                    "latency=%.1f ms switch=%.1f ms total=%.1f ms objects=%u "
                                    "swapchainRecreations=%llu",
                                    static_cast<unsigned>(requestedScene),
                                    static_cast<unsigned>(requestedScene), latencyMs, switchMs,
                                    latencyMs + switchMs,
                                    requestedScene == SceneId::Stress
                                            ? m_config.stressScene.objectCount : 0u,
                                    static_cast<unsigned long long>(m_swapchainRecreations));
                continue;
            }
        }
        if (m_hasPendingSurfaceResize.exchange(false, std::memory_order_acq_rel)) {
            const VkExtent2D requested{static_cast<u32>(m_pendingSurfaceWidth.load(std::memory_order_acquire)),
                                       static_cast<u32>(m_pendingSurfaceHeight.load(std::memory_order_acquire))};
            if (requested.width == 0 || requested.height == 0 ||
                (requested.width == m_lastSurfaceExtent.width &&
                 requested.height == m_lastSurfaceExtent.height)) {
                // Duplicate or degenerate request: keep the generation untouched.
            } else {
                __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                    "Surface resize: requested=%ux%u previous=%ux%u; rebuilding "
                                    "swapchain resources",
                                    requested.width, requested.height, m_lastSurfaceExtent.width,
                                    m_lastSurfaceExtent.height);
                const auto resizeStart = Clock::now();
                const glm::vec3 cameraPosition = m_scene ? m_scene->GetCameraPosition() : glm::vec3(0.0f);
                const glm::vec3 cameraForward = m_scene ? m_scene->GetCameraForward() : glm::vec3(1.0f, 0.0f, 0.0f);
                if (!recreateSwapchain(m_scenes.Active())) {
                    __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                                        "Surface resize failed: swapchain resources could not be rebuilt");
                    break;
                }
                if (m_scene) m_scene->SetCameraPose(cameraPosition, cameraForward);
                const double resizeMs = std::chrono::duration<double, std::milli>(
                        Clock::now() - resizeStart).count();
                __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                    "Surface resize done: %ux%u scene=%u elapsed=%.1f ms "
                                    "generations=%llu",
                                    m_lastSurfaceExtent.width, m_lastSurfaceExtent.height,
                                    static_cast<unsigned>(m_scenes.Active()), resizeMs,
                                    static_cast<unsigned long long>(m_swapchainRecreations));
                continue;
            }
        }
        const TraceSection trace("ZenithVK frame");
        const VkResult frameResult = m_scene->drawScene(m_running, updateScene);
        Benchmark::EndFrame();
        if (m_logFirstFrameAfterSwitch) {
            m_logFirstFrameAfterSwitch = false;
            const double firstFrameMs = std::chrono::duration<double, std::milli>(
                    Clock::now() - m_switchCompletedAt).count();
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "Scene first frame: scene=%u after=%.1f ms",
                                static_cast<unsigned>(m_scenes.Active()), firstFrameMs);
        }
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
        if (frameResult == VK_ERROR_DEVICE_LOST) {
            __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG,
                                "Render loop stopped after device loss; no further submissions are issued");
            break;
        }
        if (frameResult != VK_SUCCESS && frameResult != VK_SUBOPTIMAL_KHR) {
            __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Render loop stopped after a frame failure");
            break;
        }

        // Android may only publish the surface's final image-count range after the first present, so
        // one full capability comparison runs once instead of relying on the extent-gated poll.
        if (--framesUntilMemoryReport == 0) {
            framesUntilMemoryReport = MEMORY_REPORT_INTERVAL;
            logMemoryBudget();
        }
        if (!checkedAfterFirstPresent && frameResult == VK_SUCCESS) {
            checkedAfterFirstPresent = true;
            [[maybe_unused]] bool completeQuery = false;
            if (swapchainNeedsRecreation(completeQuery)) {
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
            bool fullQuery = false;
            if constexpr (Benchmark::ENABLED) {
                const auto checkStart = Clock::now();
                capabilitiesChanged = swapchainNeedsRecreation(fullQuery);
                Benchmark::AddCapabilityCheck(
                        std::chrono::duration<double, std::milli>(Clock::now() - checkStart).count(), fullQuery);
            } else {
                capabilitiesChanged = swapchainNeedsRecreation(fullQuery);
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
