#include "scene.h"

#include "command_encoder.h"
#include "camera.h"
#include "mesh_manager.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/renderpass/swapchain.h"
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

#include <exception>

namespace {
    // Return to the render loop periodically so it can observe a stop request.
    constexpr u64 FRAME_WAIT_TIMEOUT_NS = 50'000'000;
}

ZenithVK::Graphics::Util::Log s_logger(ANDROID_LOG_ERROR, "ZenithVK Renderer");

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

    // command encoders
    m_commandEncoders = std::make_unique<ComponentManager<CommandEncoder>>();

    if (!m_createSemaphore || !m_destroySemaphore || !m_createFence || !m_destroyFence) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Resolve scene synchronization entry points", []() {});
    }

    const u32 imageCount = m_vulkanSwapchain->GetSwapchainDetails().imageCount;
    if (imageCount == 0) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Create frame synchronization (no swapchain images)", []() {});
    }
    m_renderFinishedSemaphores.resize(imageCount, VK_NULL_HANDLE);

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

    for (int slot = 0; slot < MAX_FRAMES_IN_FLIGHT; ++slot) {
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
        checkCreation(m_createSemaphore(deviceHandle, &semInfo, nullptr, &imageAvailable),
                      "vkCreateSemaphore (image available)");
        m_imageAvailableSemaphores[slot] = imageAvailable;

        VkFence inFlightFence = VK_NULL_HANDLE;
        checkCreation(m_createFence(deviceHandle, &fenceInfo, nullptr, &inFlightFence), "vkCreateFence (frame)");
        m_inFlightFences[slot] = inFlightFence;
    }

    for (VkSemaphore& renderFinished : m_renderFinishedSemaphores) {
        VkSemaphore semaphore = VK_NULL_HANDLE;
        checkCreation(m_createSemaphore(deviceHandle, &semInfo, nullptr, &semaphore),
                      "vkCreateSemaphore (render finished)");
        renderFinished = semaphore;
    }
}

ZenithVK::Graphics::Scene::~Scene() {
    m_renderablesMap.clear();
    destroyFrameSynchronization();
}

void ZenithVK::Graphics::Scene::destroyFrameSynchronization() noexcept {
    const VkDevice deviceHandle = m_vulkanDevice->GetDevice();
    for (VkSemaphore renderFinished : m_renderFinishedSemaphores) {
        if (renderFinished != VK_NULL_HANDLE) {
            m_destroySemaphore(deviceHandle, renderFinished, nullptr);
        }
    }
    for (int slot = 0; slot < MAX_FRAMES_IN_FLIGHT; ++slot) {
        if (m_imageAvailableSemaphores[slot] != VK_NULL_HANDLE) {
            m_destroySemaphore(deviceHandle, m_imageAvailableSemaphores[slot], nullptr);
        }
        if (m_inFlightFences[slot] != VK_NULL_HANDLE) {
            m_destroyFence(deviceHandle, m_inFlightFences[slot], nullptr);
        }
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
    if constexpr (std::is_same_v<T, Transform>) {
        m_transforms->add(entityId, std::make_unique<Transform>(m_vulkanDevice, m_vulkanSwapchain,
                                                                m_objectDescriptorSets));
    } else if constexpr (std::is_same_v<T, Sampler2D>) {
        m_samplers->add(entityId, std::make_unique<Sampler2D>(m_vulkanDevice));
    } else if constexpr (std::is_same_v<T, TextureLoader>) {
        // get sampler of entity to create texture
        auto sampler2d_attached = GetComponent<Sampler2D>(entityId);

        if (!sampler2d_attached)
            throw std::runtime_error("No sampler attached to entity to create texture!");

        // if texture component get optional that will be texture path
        auto texturePath = std::get<std::string>(optionals);

        m_textures->add(entityId,
                        std::make_unique<TextureLoader>(m_vulkanDevice, m_objectDescriptorSets,
                                                        sampler2d_attached, m_vulkanSwapchain,
                                                        "/data/data/com.mcdev.zenithengine/files/statue.jpg"));
    } else if constexpr (std::is_same_v<T, MeshManager>) {
        std::vector<Vertex> vertices = {
                {{-0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
                {{0.5f,  -0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
                {{-0.5f, 0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
                {{0.5f,  0.5f,  0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
        };

        m_meshes->add(entityId,
                      std::make_unique<MeshManager>(m_vulkanDevice, m_commandBuffers, vertices));
    } else if constexpr (std::is_same_v<T, Camera>) {
        m_cameras->add(entityId, std::make_unique<Camera>(m_vulkanDevice, m_vulkanSwapchain,
                                                          m_objectDescriptorSets));
    } else if constexpr (std::is_same_v<T, CommandEncoder>) {
        // global camera
        auto g_camera = m_entities[0];
        auto camera = GetComponent<Camera>(g_camera);

        auto transform = GetComponent<Transform>(entityId);
        auto mesh = GetComponent<MeshManager>(entityId);

        auto texture = GetComponent<TextureLoader>(entityId);
        // fallback dummy texture
        if (texture == nullptr) {
            m_samplers->add(entityId, std::make_unique<Sampler2D>(m_vulkanDevice));

            auto sampler2d_attached = GetComponent<Sampler2D>(entityId);

            m_textures->add(entityId,
                            std::make_unique<TextureLoader>(m_vulkanDevice, m_objectDescriptorSets,
                                                            sampler2d_attached, m_vulkanSwapchain,
                                                            "/data/data/com.mcdev.zenithengine/files/dummy.jpg"));

            texture = GetComponent<TextureLoader>(entityId);
        }


        m_commandEncoders->add(entityId, std::make_unique<CommandEncoder>(mesh, texture,
                                                                          m_staticObjectsPipeline,
                                                                          m_objectDescriptorSets,
                                                                          m_commandBuffers,
                                                                          m_vulkanSwapchain,
                                                                          m_vulkanDevice));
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
    } else if constexpr (std::is_same_v<T, CommandEncoder>) {
        auto commandEncoder = m_commandEncoders->Get(entityId);
        return commandEncoder;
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

// command encoder
template
void ZenithVK::Graphics::Scene::addComponent<ZenithVK::Graphics::CommandEncoder>(EntityID,
                                                                                 std::variant<std::string, std::vector<Vertex>>);

template
ZenithVK::Graphics::CommandEncoder *
ZenithVK::Graphics::Scene::GetComponent<ZenithVK::Graphics::CommandEncoder>(EntityID);

VkResult ZenithVK::Graphics::Scene::drawScene(const std::atomic<bool>& running,
                                             const std::function<void(Scene&)>& onUpdate) {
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
    m_submittedImages[m_currentFrame].reset();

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
        return abortAcquiredFrame(VK_ERROR_INITIALIZATION_FAILED, "Select presentation semaphore", imageIndex);
    }
#if ZENITHVK_ENABLE_VULKAN_VALIDATION
    Util::logVkResult(acquireResult, "vkAcquireNextImageKHR", m_currentFrame, imageIndex);
#endif

    // The acquire semaphore orders GPU access, not host writes to the image's UBOs.
    const VkResult imageWaitResult = waitForImageSubmission(imageIndex, running);
    if (imageWaitResult != VK_SUCCESS) {
        return abortAcquiredFrame(imageWaitResult, "vkWaitForFences (previous image submission)", imageIndex);
    }
    try {
        onUpdate(*this);
        updateUniforms(imageIndex);

        // Collect secondary command buffers, recording them on a cache miss.
        m_secondaryBuffersPerFrame.clear();
        for (auto& [tag, object] : m_renderablesMap) {
            object->recordCommands(imageIndex);
            m_secondaryBuffersPerFrame.emplace_back(object->GetSecondaryCommandBuffer(imageIndex));
        }

        m_commandBuffers->begin(imageIndex, m_secondaryBuffersPerFrame, m_vulkanSwapchain);
        m_commandBuffers->end(imageIndex);
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Frame preparation failed: %s", error.what());
        return abortAcquiredFrame(VK_ERROR_UNKNOWN, "Prepare acquired frame", imageIndex);
    } catch (...) {
        return abortAcquiredFrame(VK_ERROR_UNKNOWN, "Prepare acquired frame", imageIndex);
    }
    const VkCommandBuffer commandBuffer = m_commandBuffers->GetCommandBuffer(imageIndex);
    // Waiting on this image's acquire semaphore orders the prior present wait before the next signal.
    const VkSemaphore renderFinished = m_renderFinishedSemaphores[imageIndex];

    // Leave the slot fence untouched until the frame is ready to submit.
    const VkResult resetResult = m_resetFences(device, 1, &inFlightFence);
    if (resetResult != VK_SUCCESS) {
        return abortAcquiredFrame(resetResult, "vkResetFences (frame)", imageIndex);
    }

    const VkResult submitResult = m_commandBuffers->submit(commandBuffer, imageAvailable, renderFinished, inFlightFence);
    if (submitResult != VK_SUCCESS) {
        return abortAcquiredFrame(submitResult, "vkQueueSubmit", imageIndex);
    }
    m_submittedImages[m_currentFrame] = imageIndex;

    const VkResult presentResult = m_vulkanSwapchain->queuePresent(renderFinished, imageIndex);
    if (presentResult != VK_SUCCESS && presentResult != VK_SUBOPTIMAL_KHR) {
        Util::logVkResult(presentResult, "vkQueuePresentKHR", m_currentFrame, imageIndex);
        return presentResult;
    }
#if ZENITHVK_ENABLE_VULKAN_VALIDATION
    Util::logVkResult(presentResult, "vkQueuePresentKHR", m_currentFrame, imageIndex);
#endif

    m_currentFrame = (m_currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
    return presentResult == VK_SUCCESS ? acquireResult : presentResult;
}

VkResult ZenithVK::Graphics::Scene::waitForImageSubmission(u32 imageIndex, const std::atomic<bool>& running) {
    for (int slot = 0; slot < MAX_FRAMES_IN_FLIGHT; ++slot) {
        if (m_submittedImages[slot] != imageIndex) {
            continue;
        }

        VkResult result;
        do {
            result = m_waitForFences(m_vulkanDevice->GetDevice(), 1, &m_inFlightFences[slot], VK_TRUE,
                                     FRAME_WAIT_TIMEOUT_NS);
        } while (result == VK_TIMEOUT && running.load(std::memory_order_relaxed));

        if (result == VK_SUCCESS) {
            m_submittedImages[slot].reset();
        }
        return result;
    }
    return VK_SUCCESS;
}

VkResult ZenithVK::Graphics::Scene::abortAcquiredFrame(VkResult result, const char* operation, u32 imageIndex) {
    Util::logVkResult(result, operation, m_currentFrame, imageIndex);
    if (result != VK_ERROR_DEVICE_LOST) {
        // The acquire signal has no graphics wait. Queue a wait for the teardown device wait to cover.
        const VkResult cleanupResult = m_commandBuffers->enqueueAcquireWait(m_imageAvailableSemaphores[m_currentFrame]);
        Util::logVkResult(cleanupResult, "vkQueueSubmit (abandoned acquire)", m_currentFrame, imageIndex);
    }
    return result;
}

void ZenithVK::Graphics::Scene::addObject(
        std::pair<std::string, std::unique_ptr<Renderable>> renderable) {
    m_renderablesMap[renderable.first] = (std::move(renderable.second));

}

ZenithVK::Graphics::Renderable *ZenithVK::Graphics::Scene::GetObject(std::string tag) {
    return m_renderablesMap[tag].get();
}

void ZenithVK::Graphics::Scene::updateUniforms(u32 imageIndex) {
    for (auto& [tag, object] : m_renderablesMap) {
        object->GetCameraBuffer()->updateCameraBuffer(imageIndex, {1.0f, 2.0f, 2.0f});
        object->GetTransformBuffer()->updateTransformBuffer(imageIndex, object->GetTransform()->getModelMatrix());
    }
}

