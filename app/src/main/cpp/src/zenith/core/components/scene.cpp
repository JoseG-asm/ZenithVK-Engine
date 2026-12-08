#include "scene.h"

#include "command_encoder.h"
#include "camera.h"
#include "mesh_manager.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/uploads/uploader.h"
#include "graphics/devices/device.h"
#include "core/components/renderable.h"
#include "core/components/transform.h"
#include "core/components/entity.h"
#include "graphics/textures/sampler2d.h"
#include "graphics/textures/texture.h"
#include "core/components/component_manager.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/pipelines/shader.h"
#include "graphics/driver.h"
#include "graphics/util.h"
#include "graphics/benchmark.h"
#include "graphics/antialiasing/msaa.h"

#include <exception>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

namespace {
    // Return to the render loop periodically so it can observe a stop request.
    constexpr u64 FRAME_WAIT_TIMEOUT_NS = 50'000'000;
}

ZenithVK::Graphics::Util::Log s_logger(ANDROID_LOG_ERROR, "ZenithVK Renderer");

ZenithVK::Graphics::Scene::Scene(ZenithVK::Graphics::Pipeline *pipeline,
                                 ZenithVK::Graphics::DescriptorSet *sets,
                                 ZenithVK::Graphics::Swapchain *swapchain,
                                 ZenithVK::Graphics::Device *device,
                                 ZenithVK::Graphics::CommandBuffer *commandBuffer,
                                 const std::string& assetDirectory,
                                 const RendererConfig& config) :
        m_staticObjectsPipeline(pipeline),
        m_objectDescriptorSets(sets),
        m_vulkanSwapchain(swapchain),
        m_vulkanDevice(device),
        m_commandBuffers(commandBuffer), m_assetDirectory(assetDirectory), m_config(config) {
    // helpers functions first
    m_resetFences = Driver::GetDriver().GetProcAddr<PFN_vkResetFences>("vkResetFences");
    m_waitForFences = Driver::GetDriver().GetProcAddr<PFN_vkWaitForFences>("vkWaitForFences");
    m_destroySemaphore = Driver::GetDriver().GetProcAddr<PFN_vkDestroySemaphore>("vkDestroySemaphore");
    m_destroyFence = Driver::GetDriver().GetProcAddr<PFN_vkDestroyFence>("vkDestroyFence");
    m_createSemaphore = Driver::GetDriver().GetProcAddr<PFN_vkCreateSemaphore>("vkCreateSemaphore");
    m_createFence = Driver::GetDriver().GetProcAddr<PFN_vkCreateFence>("vkCreateFence");

    // ecs initialization
    m_entityManager = std::make_unique<Entity>();

    // transform components
    m_transforms = std::make_unique<ComponentManager<Transform>>();

    // samplers
    m_samplers = std::make_unique<ComponentManager<Sampler2D>>();

    // textures
    m_textures = std::make_unique<ComponentManager<TextureLoader>>();

    // meshes
    m_meshes = std::make_unique<ComponentManager<MeshManager>>();

    // cameras
    m_cameras = std::make_unique<ComponentManager<Camera>>();

    // one recorder for every draw in the scene
    m_commands = std::make_unique<CommandEncoder>(m_staticObjectsPipeline, m_commandBuffers,
                                                  m_vulkanSwapchain, m_vulkanDevice);

    if (!m_createSemaphore || !m_destroySemaphore || !m_createFence || !m_destroyFence) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Resolve scene synchronization entry points", []() {});
    }

    const u32 imageCount = m_vulkanSwapchain->GetSwapchainDetails().imageCount;
    if (imageCount == 0) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Create frame synchronization (no swapchain images)", []() {});
    }
    m_renderFinishedSemaphores.resize(imageCount, VK_NULL_HANDLE);
    if (device->HasPresentFences()) m_presentFences.resize(imageCount);

    // Frame slots own one fence and one acquire semaphore each. More slots than swapchain images
    // cannot be fed by the presentation engine, so the request is clamped to the image count.
    m_framesInFlight = std::min(std::max(1u, m_config.requested.maxFramesInFlight), imageCount);
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Frame slots: requested=%u effective=%u images=%u",
                        m_config.requested.maxFramesInFlight, m_framesInFlight, imageCount);
    m_imageAvailableSemaphores.assign(m_framesInFlight, VK_NULL_HANDLE);
    m_inFlightFences.assign(m_framesInFlight, VK_NULL_HANDLE);
    m_submittedImages.assign(m_framesInFlight, std::nullopt);

    const auto checkCreation = [this](VkResult result, const char* operation) {
        if (result != VK_SUCCESS) {
            destroyFrameSynchronization();
            Util::CHECK_VK_RESULT(result, operation, []() {});
        }
    };

    const VkDevice deviceHandle = m_vulkanDevice->GetDevice();
    VkSemaphoreCreateInfo semInfo{};
    semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (u32 slot = 0; slot < m_framesInFlight; ++slot) {
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
        checkCreation(m_createSemaphore(deviceHandle, &semInfo, nullptr, &imageAvailable),
                      "vkCreateSemaphore (image available)");
        m_imageAvailableSemaphores[slot] = imageAvailable;

        VkFence inFlightFence = VK_NULL_HANDLE;
        checkCreation(m_createFence(deviceHandle, &fenceInfo, nullptr, &inFlightFence), "vkCreateFence (frame)");
        m_inFlightFences[slot] = inFlightFence;
    }

    // Created signaled: the first abandoned acquire can reset and reuse it immediately.
    VkFence drainFence = VK_NULL_HANDLE;
    checkCreation(m_createFence(deviceHandle, &fenceInfo, nullptr, &drainFence), "vkCreateFence (acquire drain)");
    m_acquireDrainFence = drainFence;

    for (VkSemaphore& renderFinished : m_renderFinishedSemaphores) {
        VkSemaphore semaphore = VK_NULL_HANDLE;
        checkCreation(m_createSemaphore(deviceHandle, &semInfo, nullptr, &semaphore),
                      "vkCreateSemaphore (render finished)");
        renderFinished = semaphore;
    }
    fenceInfo.flags = 0;
    for (auto& present : m_presentFences) {
        VkFence fence = VK_NULL_HANDLE;
        checkCreation(m_createFence(deviceHandle, &fenceInfo, nullptr, &fence), "vkCreateFence (present)");
        present.handle = fence;
    }

    if constexpr (Benchmark::ENABLED) {
        // The measured workload depends on these values, so they travel with every report.
        const auto& details = m_vulkanSwapchain->GetSwapchainDetails();
        Benchmark::SetEnvironment({details.displayExtent.width, details.displayExtent.height,
                                   details.extent.width, details.extent.height,
                                   static_cast<u32>(details.preTransform), details.imageCount,
                                   static_cast<u32>(details.present_mode),
                                   static_cast<u32>(m_config.requested.presentMode),
                                   static_cast<u32>(m_vulkanSwapchain->GetAntialiasingMethod<Msaa>()->GetSamplesCount()),
                                   m_config.requested.maxSamples, m_config.requested.swapchainImages,
                                   m_staticObjectsPipeline->IsSampleShadingEnabled(), m_framesInFlight});
    }
}

ZenithVK::Graphics::Scene::~Scene() {
    if (m_vulkanSwapchain != nullptr) {
        // Staged copies reference textures and meshes owned below; retire them before destruction.
        try {
            m_vulkanSwapchain->GetUploader().flush();
        } catch (const std::exception& error) {
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Pending uploads could not be retired during teardown: %s", error.what());
        }
    }
    m_renderablesMap.clear();
    destroyFrameSynchronization();
}

void ZenithVK::Graphics::Scene::destroyFrameSynchronization() noexcept {
    const VkDevice deviceHandle = m_vulkanDevice->GetDevice();
    // The Renderer confirms presentation retirement before destroying a generation. This loop is
    // a last-resort fallback for construction failures, where no present can be pending.
    for (auto& present : m_presentFences) {
        if (present.pending) retirePresentFence(present);
    }
    for (const auto& present : m_presentFences) {
        if (present.handle != VK_NULL_HANDLE) {
            m_destroyFence(deviceHandle, present.handle, nullptr);
        }
    }
    for (VkSemaphore renderFinished : m_renderFinishedSemaphores) {
        if (renderFinished != VK_NULL_HANDLE) {
            m_destroySemaphore(deviceHandle, renderFinished, nullptr);
        }
    }
    for (u32 slot = 0; slot < m_framesInFlight; ++slot) {
        if (m_imageAvailableSemaphores[slot] != VK_NULL_HANDLE) {
            m_destroySemaphore(deviceHandle, m_imageAvailableSemaphores[slot], nullptr);
        }
        if (m_inFlightFences[slot] != VK_NULL_HANDLE) {
            m_destroyFence(deviceHandle, m_inFlightFences[slot], nullptr);
        }
    }
    if (m_acquireDrainFence != VK_NULL_HANDLE) {
        m_destroyFence(deviceHandle, m_acquireDrainFence, nullptr);
    }
}


EntityID ZenithVK::Graphics::Scene::newEntity() {
    auto id = m_entityManager->createEntity();

    // emplace back to scene entities
    m_entities.push_back(id);
    return id;
}

template<class T>
void ZenithVK::Graphics::Scene::addComponent(EntityID entityId,
                                             std::variant<std::string, std::vector<Vertex>> optionals) {
    if (!std::ranges::contains(m_entities, entityId)) throw std::invalid_argument("Entity does not belong to this scene");
    if (GetComponent<T>(entityId)) waitForDraws();
    invalidateEntityDraws();
    if constexpr (std::is_same_v<T, Transform>) {
        m_transforms->add(entityId, std::make_unique<Transform>(m_vulkanDevice, m_vulkanSwapchain,
                                                                m_objectDescriptorSets));
    } else if constexpr (std::is_same_v<T, Sampler2D>) {
        auto sampler = std::make_unique<Sampler2D>(m_vulkanDevice, m_config.requested);
        if (auto* texture = m_textures->Get(entityId)) texture->bindSampler(sampler.get());
        m_samplers->add(entityId, std::move(sampler));
    } else if constexpr (std::is_same_v<T, TextureLoader>) {
        // get sampler of entity to create texture
        auto sampler2d_attached = GetComponent<Sampler2D>(entityId);

        if (!sampler2d_attached)
            throw std::runtime_error("No sampler attached to entity to create texture!");

        const auto* path = std::get_if<std::string>(&optionals);
        if (!path || path->empty()) throw std::invalid_argument("Texture component requires an asset path");
        const auto texturePath = std::filesystem::path(m_assetDirectory) / *path;

        m_textures->add(entityId,
                        std::make_unique<TextureLoader>(m_vulkanDevice, m_objectDescriptorSets,
                                                        sampler2d_attached, m_vulkanSwapchain,
                                                        texturePath.string()));
    } else if constexpr (std::is_same_v<T, MeshManager>) {
        if (const auto* vertices = std::get_if<std::vector<Vertex>>(&optionals)) {
            m_meshes->add(entityId, std::make_unique<MeshManager>(m_vulkanDevice, m_vulkanSwapchain->GetUploader(), *vertices));
            return;
        }
        if (!std::get<std::string>(optionals).empty()) throw std::invalid_argument("Mesh component requires vertices");
        const std::vector<Vertex> vertices = {
                {{-0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
                {{0.5f,  -0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
                {{-0.5f, 0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
                {{0.5f,  0.5f,  0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        };

        m_meshes->add(entityId,
                      std::make_unique<MeshManager>(m_vulkanDevice, m_vulkanSwapchain->GetUploader(), vertices));
    } else if constexpr (std::is_same_v<T, Camera>) {
        m_cameras->add(entityId, std::make_unique<Camera>(m_vulkanDevice, m_vulkanSwapchain,
                                                          m_objectDescriptorSets));
        if (!m_defaultCamera) m_defaultCamera = entityId;
    } else if constexpr (std::is_same_v<T, CommandEncoder>) {
        if (!cameraFor(entityId) || !m_transforms->has(entityId) || !m_meshes->has(entityId)) {
            throw std::invalid_argument("A draw requires a camera, a transform and a mesh");
        }
        const bool needsSampler = !m_samplers->has(entityId);
        const bool needsTexture = !m_textures->has(entityId);
        try {
            if (needsSampler) addComponent<Sampler2D>(entityId);
            if (needsTexture) addComponent<TextureLoader>(entityId, "dummy.jpg");
            // The scene owns the only recorder, so a new draw only invalidates the cached buffers.
            m_commands->invalidate();
        } catch (...) {
            if (needsTexture) m_textures->remove(entityId);
            if (needsSampler) m_samplers->remove(entityId);
            throw;
        }
    }
}

template<class T>
T *ZenithVK::Graphics::Scene::GetComponent(EntityID entityId) {
    if constexpr (std::is_same_v<T, Transform>) {
        auto transform = m_transforms->Get(entityId);
        return transform;
    } else if constexpr (std::is_same_v<T, Sampler2D>) {
        auto sampler2d = m_samplers->Get(entityId);
        return sampler2d;
    } else if constexpr (std::is_same_v<T, TextureLoader>) {
        auto textureLoader = m_textures->Get(entityId);
        return textureLoader;
    } else if constexpr (std::is_same_v<T, MeshManager>) {
        auto mesh = m_meshes->Get(entityId);
        return mesh;
    } else if constexpr (std::is_same_v<T, Camera>) {
        auto camera = m_cameras->Get(entityId);
        return camera;
    }

    // if entity dont have any component
    return nullptr;
}

// instantiation of template functions

// transform
template
void ZenithVK::Graphics::Scene::addComponent<ZenithVK::Graphics::Transform>(EntityID,
                                                                            std::variant<std::string, std::vector<Vertex>>);

template
ZenithVK::Graphics::Transform *
ZenithVK::Graphics::Scene::GetComponent<ZenithVK::Graphics::Transform>(EntityID);

// sampler
template
void ZenithVK::Graphics::Scene::addComponent<ZenithVK::Graphics::Sampler2D>(EntityID,
                                                                            std::variant<std::string, std::vector<Vertex>>);

template
ZenithVK::Graphics::Sampler2D *
ZenithVK::Graphics::Scene::GetComponent<ZenithVK::Graphics::Sampler2D>(EntityID);

// texture
template
void ZenithVK::Graphics::Scene::addComponent<ZenithVK::Graphics::TextureLoader>(EntityID,
                                                                                std::variant<std::string, std::vector<Vertex>>);

template
ZenithVK::Graphics::TextureLoader *
ZenithVK::Graphics::Scene::GetComponent<ZenithVK::Graphics::TextureLoader>(EntityID);

// mesh
template
void ZenithVK::Graphics::Scene::addComponent<ZenithVK::Graphics::MeshManager>(EntityID,
                                                                              std::variant<std::string, std::vector<Vertex>>);

template
ZenithVK::Graphics::MeshManager *
ZenithVK::Graphics::Scene::GetComponent<ZenithVK::Graphics::MeshManager>(EntityID);

// camera
template
void ZenithVK::Graphics::Scene::addComponent<ZenithVK::Graphics::Camera>(EntityID,
                                                                         std::variant<std::string, std::vector<Vertex>>);

template
ZenithVK::Graphics::Camera *
ZenithVK::Graphics::Scene::GetComponent<ZenithVK::Graphics::Camera>(EntityID);

// command encoder: only the finalization marker remains, the scene owns the recorder
template
void ZenithVK::Graphics::Scene::addComponent<ZenithVK::Graphics::CommandEncoder>(EntityID,
                                                                                 std::variant<std::string, std::vector<Vertex>>);

VkResult ZenithVK::Graphics::Scene::drawScene(const std::atomic<bool>& running,
                                             const std::function<void(Scene&)>& onUpdate) {
    Benchmark::Mark(Benchmark::Phase::FrameBegin);
    if (!m_waitForFences || !m_resetFences) {
        Util::logVkResult(VK_ERROR_INITIALIZATION_FAILED, "Resolve frame fence entry points", m_currentFrame);
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    const VkDevice device = m_vulkanDevice->GetDevice();
    const VkFence inFlightFence = m_inFlightFences[m_currentFrame];
    const VkResult waitResult = m_waitForFences(device, 1, &inFlightFence, VK_TRUE, FRAME_WAIT_TIMEOUT_NS);
    if (waitResult != VK_SUCCESS) {
        if (waitResult != VK_TIMEOUT || ZENITHVK_ENABLE_VULKAN_VALIDATION) {
            Util::logVkResult(waitResult, "vkWaitForFences (frame)", m_currentFrame);
        }
        return waitResult;
    }
    completeSubmission(m_currentFrame);
    Benchmark::Mark(Benchmark::Phase::SlotFence);

    const VkSemaphore imageAvailable = m_imageAvailableSemaphores[m_currentFrame];
    u32 imageIndex = 0;
    const VkResult acquireResult = m_vulkanSwapchain->acquireNextImage(imageAvailable, FRAME_WAIT_TIMEOUT_NS, imageIndex);
    if (acquireResult != VK_SUCCESS && acquireResult != VK_SUBOPTIMAL_KHR) {
        if ((acquireResult != VK_TIMEOUT && acquireResult != VK_NOT_READY) || ZENITHVK_ENABLE_VULKAN_VALIDATION) {
            Util::logVkResult(acquireResult, "vkAcquireNextImageKHR", m_currentFrame);
        }
        return acquireResult;
    }
    if (imageIndex >= m_renderFinishedSemaphores.size()) {
        return abortAcquiredFrame(VK_ERROR_INITIALIZATION_FAILED, "Select presentation semaphore", imageIndex, running);
    }
    Benchmark::Mark(Benchmark::Phase::ImageAcquired);
#if ZENITHVK_ENABLE_VULKAN_VALIDATION
    Util::logVkResult(acquireResult, "vkAcquireNextImageKHR", m_currentFrame, imageIndex);
#endif

    // The acquire semaphore orders GPU access, not host writes to the image's UBOs.
    const VkResult imageWaitResult = waitForImageSubmission(imageIndex, running);
    if (imageWaitResult != VK_SUCCESS) {
        return abortAcquiredFrame(imageWaitResult, "vkWaitForFences (previous image submission)", imageIndex, running);
    }
    Benchmark::Mark(Benchmark::Phase::ImageRetired);
    const VkResult fenceReady = preparePresentFence(imageIndex, running);
    if (fenceReady != VK_SUCCESS) return abortAcquiredFrame(fenceReady, "Prepare present fence", imageIndex, running);
    Benchmark::Mark(Benchmark::Phase::PresentSlot);
    try {
        onUpdate(*this);
        prepareDraws(imageIndex);

        m_commandBuffers->begin(imageIndex, m_secondaryBuffersPerFrame, m_vulkanSwapchain);
        m_commandBuffers->end(imageIndex);
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Frame preparation failed: %s", error.what());
        return abortAcquiredFrame(VK_ERROR_UNKNOWN, "Prepare acquired frame", imageIndex, running);
    } catch (...) {
        return abortAcquiredFrame(VK_ERROR_UNKNOWN, "Prepare acquired frame", imageIndex, running);
    }
    Benchmark::Mark(Benchmark::Phase::Prepared);
    const VkCommandBuffer commandBuffer = m_commandBuffers->GetCommandBuffer(imageIndex);
    // Waiting on this image's acquire semaphore orders the prior present wait before the next signal.
    const VkSemaphore renderFinished = m_renderFinishedSemaphores[imageIndex];

    // Leave the slot fence untouched until the frame is ready to submit.
    const VkResult resetResult = m_resetFences(device, 1, &inFlightFence);
    if (resetResult != VK_SUCCESS) {
        return abortAcquiredFrame(resetResult, "vkResetFences (frame)", imageIndex, running);
    }

    const VkResult submitResult = m_commandBuffers->submit(commandBuffer, imageAvailable, renderFinished, inFlightFence);
    if (submitResult != VK_SUCCESS) {
        // The failed submit may already have consumed the acquire semaphore. Draining it again
        // could enqueue a second wait and hang the queue. Stop the loop; teardown waits for the
        // device before destroying the semaphore and the unsignaled fence.
        Util::logVkResult(submitResult, "vkQueueSubmit", m_currentFrame, imageIndex);
        return submitResult;
    }
    m_submittedImages[m_currentFrame] = imageIndex;
    Benchmark::Mark(Benchmark::Phase::Submitted);

    const VkFence presentFence = m_presentFences.empty() ? VK_NULL_HANDLE : m_presentFences[imageIndex].handle;
    const VkResult presentResult = m_vulkanSwapchain->queuePresent(renderFinished, imageIndex, presentFence);
    if (presentFence) {
        // Surface loss and out-of-date reject the image but still enqueue the present queue operations.
        m_presentFences[imageIndex].pending = presentResult == VK_SUCCESS || presentResult == VK_SUBOPTIMAL_KHR ||
                presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_ERROR_SURFACE_LOST_KHR;
    }
    if (presentResult != VK_SUCCESS && presentResult != VK_SUBOPTIMAL_KHR) {
        Util::logVkResult(presentResult, "vkQueuePresentKHR", m_currentFrame, imageIndex);
        return presentResult;
    }
#if ZENITHVK_ENABLE_VULKAN_VALIDATION
    Util::logVkResult(presentResult, "vkQueuePresentKHR", m_currentFrame, imageIndex);
#endif
    Benchmark::Mark(Benchmark::Phase::Presented);

    m_currentFrame = (m_currentFrame + 1) % m_framesInFlight;
    return presentResult == VK_SUCCESS ? acquireResult : presentResult;
}

VkResult ZenithVK::Graphics::Scene::waitForImageSubmission(u32 imageIndex, const std::atomic<bool>& running) {
    for (u32 slot = 0; slot < m_framesInFlight; ++slot) {
        if (m_submittedImages[slot] != imageIndex) {
            continue;
        }

        VkResult result;
        do {
            result = m_waitForFences(m_vulkanDevice->GetDevice(), 1, &m_inFlightFences[slot], VK_TRUE,
                                     FRAME_WAIT_TIMEOUT_NS);
        } while (result == VK_TIMEOUT && running.load(std::memory_order_relaxed));

        if (result == VK_SUCCESS) {
            completeSubmission(slot);
        }
        return result;
    }
    return VK_SUCCESS;
}

void ZenithVK::Graphics::Scene::completeSubmission(size_t slot) {
#if ZENITHVK_GPU_TIMING
    if (m_submittedImages[slot]) m_commandBuffers->collectGpuTime(*m_submittedImages[slot]);
#endif
    m_submittedImages[slot].reset();
}

VkResult ZenithVK::Graphics::Scene::preparePresentFence(u32 imageIndex, const std::atomic<bool>& running) {
    if (m_presentFences.empty()) return VK_SUCCESS;
    auto& present = m_presentFences[imageIndex];
    if (!present.pending) return VK_SUCCESS;
    const VkDevice device = m_vulkanDevice->GetDevice();
    VkResult result;
    do {
        result = m_waitForFences(device, 1, &present.handle, VK_TRUE, FRAME_WAIT_TIMEOUT_NS);
    } while (result == VK_TIMEOUT && running.load(std::memory_order_relaxed));
    if (result != VK_SUCCESS) return result;
    present.pending = false;
    return m_resetFences(device, 1, &present.handle);
}

bool ZenithVK::Graphics::Scene::waitForPresentation() noexcept {
    bool retired = true;
    for (auto& present : m_presentFences) {
        if (present.pending && !retirePresentFence(present)) retired = false;
    }
    return retired;
}

VkResult ZenithVK::Graphics::Scene::abortAcquiredFrame(VkResult result, const char* operation, u32 imageIndex,
                                                        const std::atomic<bool>& running) {
    Util::logVkResult(result, operation, m_currentFrame, imageIndex);
    if (result == VK_ERROR_DEVICE_LOST) {
        return result;
    }

    // The acquire signal has no graphics consumer here. Drain it with the dedicated fence and
    // wait for completion so the slot's acquire semaphore is unsignaled before it is reused.
    // Never touch m_inFlightFences here: a failed submit may have left it unsignaled, and
    // vkResetFences requires a signaled fence.
    const VkDevice device = m_vulkanDevice->GetDevice();
    VkResult cleanup = m_waitForFences(device, 1, &m_acquireDrainFence, VK_TRUE, FRAME_WAIT_TIMEOUT_NS);
    if (cleanup == VK_SUCCESS) cleanup = m_resetFences(device, 1, &m_acquireDrainFence);
    if (cleanup == VK_SUCCESS) {
        cleanup = m_commandBuffers->enqueueAcquireWait(m_imageAvailableSemaphores[m_currentFrame],
                                                       m_acquireDrainFence);
    }
    if (cleanup == VK_SUCCESS) {
        constexpr auto GIVE_UP_AFTER = std::chrono::seconds(2);
        const auto deadline = std::chrono::steady_clock::now() + GIVE_UP_AFTER;
        do {
            cleanup = m_waitForFences(device, 1, &m_acquireDrainFence, VK_TRUE, FRAME_WAIT_TIMEOUT_NS);
        } while (cleanup == VK_TIMEOUT && running.load(std::memory_order_relaxed) &&
                 std::chrono::steady_clock::now() < deadline);
    }
    Util::logVkResult(cleanup, "Retire abandoned acquire", m_currentFrame, imageIndex);
    if (cleanup == VK_SUCCESS) return result;
    // A timeout here means the acquire semaphore may still be signaled. Do not let the render
    // loop retry the slot with that semaphore.
    return cleanup == VK_TIMEOUT ? VK_ERROR_UNKNOWN : cleanup;
}

bool ZenithVK::Graphics::Scene::retirePresentFence(PresentFence& present) noexcept {
    constexpr auto GIVE_UP_AFTER = std::chrono::seconds(2);
    const auto deadline = std::chrono::steady_clock::now() + GIVE_UP_AFTER;
    const VkDevice device = m_vulkanDevice->GetDevice();
    for (;;) {
        const VkResult result = m_waitForFences(device, 1, &present.handle, VK_TRUE, FRAME_WAIT_TIMEOUT_NS);
        if (result == VK_SUCCESS || result == VK_ERROR_DEVICE_LOST) {
            if (result == VK_ERROR_DEVICE_LOST) {
                // Device loss terminates presentation work; resource destruction is safe.
                Util::logVkResult(result, "vkWaitForFences (retire presentation)");
            }
            present.pending = false;
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            Util::logVkResult(result, "vkWaitForFences (retire presentation)");
            return false;
        }
    }
}

void ZenithVK::Graphics::Scene::addObject(
        std::pair<std::string, std::unique_ptr<Renderable>> renderable) {
    if (!renderable.second) throw std::invalid_argument("Cannot add a null renderable");
    if (m_renderablesMap.contains(renderable.first)) {
        waitForDraws();
        // The replaced object is destroyed below, so its queued uploads must be retired first.
        m_vulkanSwapchain->GetUploader().flush();
    }
    m_commands->invalidate();
    Renderable* object = renderable.second.get();
    m_renderablesMap.insert_or_assign(std::move(renderable.first), std::move(renderable.second));
    object->setInvalidationCallback([this]() { m_commands->invalidate(); });
}

bool ZenithVK::Graphics::Scene::removeObject(const std::string& tag) {
    const auto it = m_renderablesMap.find(tag);
    if (it == m_renderablesMap.end()) return false;
    waitForDraws();
    // Pending staging may still reference this object's texture and mesh handles.
    m_vulkanSwapchain->GetUploader().flush();
    m_commands->invalidate();
    it->second->setInvalidationCallback(nullptr);
    m_renderablesMap.erase(it);
    return true;
}

ZenithVK::Graphics::Renderable* ZenithVK::Graphics::Scene::GetObject(const std::string& tag) {
    const auto it = m_renderablesMap.find(tag);
    return it == m_renderablesMap.end() ? nullptr : it->second.get();
}

ZenithVK::Graphics::Camera* ZenithVK::Graphics::Scene::cameraFor(EntityID id) {
    if (auto* local = m_cameras->Get(id)) return local;
    return m_defaultCamera ? m_cameras->Get(*m_defaultCamera) : nullptr;
}

void ZenithVK::Graphics::Scene::waitForDraws() {
    for (size_t slot = 0; slot < m_framesInFlight; ++slot) {
        if (!m_submittedImages[slot]) continue;
        Util::CHECK_VK_RESULT(m_waitForFences(m_vulkanDevice->GetDevice(), 1, &m_inFlightFences[slot], VK_TRUE, UINT64_MAX),
                              "vkWaitForFences (retire scene resources)");
        completeSubmission(slot);
    }
}

void ZenithVK::Graphics::Scene::invalidateEntityDraws() {
    m_commands->invalidate();
}

bool ZenithVK::Graphics::Scene::removeEntity(EntityID id) {
    const auto it = std::ranges::find(m_entities, id);
    if (it == m_entities.end()) return false;
    waitForDraws();
    m_vulkanSwapchain->GetUploader().flush();
    invalidateEntityDraws();
    m_textures->remove(id);
    m_samplers->remove(id);
    m_meshes->remove(id);
    m_transforms->remove(id);
    m_cameras->remove(id);
    m_entities.erase(it);
    if (m_defaultCamera == id) {
        m_defaultCamera.reset();
        for (EntityID remaining : m_entities) {
            if (m_cameras->has(remaining)) {
                m_defaultCamera = remaining;
                break;
            }
        }
    }
    return true;
}

void ZenithVK::Graphics::Scene::prepareDraws(u32 imageIndex) {
    m_secondaryBuffersPerFrame.clear();
    // Resources staged since the previous frame must be resident before their descriptors are read.
    m_vulkanSwapchain->GetUploader().flush();
    // One recording per image holds every draw: the engine submits one secondary buffer per
    // frame instead of one per object, which is what keeps the path viable for large scenes.
    m_commands->beginDraws(imageIndex);
    for (const auto& [tag, object] : m_renderablesMap) {
        object->updateUniforms(imageIndex);
        m_commands->appendDraw(imageIndex, object->drawResources());
    }
    for (EntityID id : m_entities) {
        auto* camera = cameraFor(id);
        auto* texture = m_textures->Get(id);
        auto* transform = m_transforms->Get(id);
        auto* mesh = m_meshes->Get(id);
        if (!camera || !texture || !transform || !mesh) {
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Skipping entity draw because a required component is missing");
            continue;
        }
        camera->GetUboCameraBuffer()->updateCameraBuffer(imageIndex, {1.0f, 2.0f, 2.0f});
        transform->GetUboTransformBuffer()->updateTransformBuffer(imageIndex, transform->getModelMatrix());
        DrawResources draw{*camera, *texture, *transform, *mesh};
        m_commands->appendDraw(imageIndex, draw);
    }
    m_secondaryBuffersPerFrame.push_back(m_commands->endDraws(imageIndex));
}

