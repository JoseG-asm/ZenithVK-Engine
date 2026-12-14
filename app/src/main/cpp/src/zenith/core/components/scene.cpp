#include "scene.h"

#include "command_encoder.h"
#include "camera.h"
#include "mesh_manager.h"
#include "graphics/pipelines/pipeline.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/buffers/buffer_arena.h"
#include "graphics/buffers/transform_arena.h"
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
#include "graphics/input/camera_input.h"
#include "graphics/camera/camera_controller.h"

#include <exception>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <thread>

namespace {
    // Return to the render loop periodically so it can observe a stop request.
    constexpr u64 FRAME_WAIT_TIMEOUT_NS = 50'000'000;
    // Pacing waits for an actual presentation; a timeout abandons pacing instead of stalling the loop.
    constexpr u64 PRESENT_WAIT_TIMEOUT_NS = 100'000'000;

    // Components detached from a removed entity. They outlive the entity record so the deferred
    // release can wait for the submissions that still reference their resources.
    struct RetiredEntity {
        std::unique_ptr<ZenithVK::Graphics::TextureLoader> texture;
        std::unique_ptr<ZenithVK::Graphics::Sampler2D> sampler;
        std::unique_ptr<ZenithVK::Graphics::MeshManager> mesh;
        std::unique_ptr<ZenithVK::Graphics::Transform> transform;
        std::unique_ptr<ZenithVK::Graphics::Camera> camera;
    };

    // One unit cube shared by every stress draw: 24 vertices give each face its own UV rectangle and
    // the 36 indices wind counter-clockwise when the face is viewed from outside.
    const std::vector<ZenithVK::Graphics::Vertex>& stressCubeVertices() {
        using ZenithVK::Graphics::Vertex;
        static const std::vector<Vertex> vertices = {
                // +Z
                {{-0.5f, -0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
                {{0.5f, -0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
                {{0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
                {{-0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
                // -Z
                {{0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
                {{-0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
                {{-0.5f, 0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
                {{0.5f, 0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
                // +X
                {{0.5f, -0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
                {{0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
                {{0.5f, 0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
                {{0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
                // -X
                {{-0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
                {{-0.5f, -0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
                {{-0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
                {{-0.5f, 0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
                // +Y
                {{-0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
                {{0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
                {{0.5f, 0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
                {{-0.5f, 0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
                // -Y
                {{-0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
                {{0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
                {{0.5f, -0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
                {{-0.5f, -0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
        };
        return vertices;
    }

    const std::vector<u32>& stressCubeIndices() {
        static const std::vector<u32> indices = {
                0, 1, 2, 2, 3, 0,
                4, 5, 6, 6, 7, 4,
                8, 9, 10, 10, 11, 8,
                12, 13, 14, 14, 15, 12,
                16, 17, 18, 18, 19, 16,
                20, 21, 22, 22, 23, 20,
        };
        return indices;
    }
}

ZenithVK::Graphics::Util::Log s_logger(ANDROID_LOG_ERROR, "ZenithVK Renderer");

ZenithVK::Graphics::Scene::Scene(ZenithVK::Graphics::Pipeline *pipeline,
                                 ZenithVK::Graphics::DescriptorSet *sets,
                                 ZenithVK::Graphics::Swapchain *swapchain,
                                 ZenithVK::Graphics::Device *device,
                                 ZenithVK::Graphics::CommandBuffer *commandBuffer,
                                 const std::string& assetDirectory,
                                 const EngineConfig& config,
                                 SceneId sceneId, CameraInput* cameraInput) :
        m_staticObjectsPipeline(pipeline),
        m_objectDescriptorSets(sets),
        m_vulkanSwapchain(swapchain),
        m_vulkanDevice(device),
        m_commandBuffers(commandBuffer), m_assetDirectory(assetDirectory), m_config(config),
        m_sceneId(sceneId), m_stressConfig(config.stressScene), m_cameraInput(cameraInput) {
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

    // Shared draw resources: one camera buffer per image, one transform slot per object, and mesh
    // slices suballocated from a device-local arena shared by the whole scene generation.
    m_cameraBuffer = std::make_unique<UniformBuffer>(m_vulkanDevice, m_vulkanSwapchain);
    m_cameraBuffer->allocateCameraBuffer();
    m_meshArena = std::make_unique<BufferArena>(m_vulkanDevice,
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
            VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false, 4ull * 1024 * 1024);
    m_transformArena = std::make_unique<TransformArena>(m_vulkanDevice, m_vulkanSwapchain, 64);
    m_cameraSets = m_objectDescriptorSets->bindCameraSets(m_cameraBuffer.get());
    m_transformSets = m_objectDescriptorSets->bindTransformArenaSets(*m_transformArena);
    if (m_cameraSets.empty() || m_transformSets.empty()) {
        Util::CHECK_VK_RESULT(VK_ERROR_INITIALIZATION_FAILED, "Allocate scene uniform descriptor sets", []() {});
    }

    // Free-fly camera for every scene. It starts at the demo pose, looking at the origin, so the
    // original framing is preserved until the player moves it.
    CameraSettings cameraSettings;
    cameraSettings.moveSpeed = m_config.camera.moveSpeed;
    cameraSettings.lookSpeed = m_config.camera.lookSpeed;
    cameraSettings.deadzone = m_config.camera.deadzone;
    cameraSettings.sensitivity = m_config.camera.sensitivity;
    m_cameraController = std::make_unique<CameraController>(cameraSettings);
    // Ownership summary: renderer block global, camera block global, stress block scoped to this scene.
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Scene config: id=%u presetObjects=%u presetDynamic=%u presetChurn=%u "
                        "activeStress=%u spacing=%.2f",
                        static_cast<unsigned>(m_sceneId), m_stressConfig.objectCount,
                        m_stressConfig.dynamic ? 1u : 0u, m_stressConfig.churn ? 1u : 0u,
                        (m_sceneId == SceneId::Stress && m_stressConfig.objectCount > 0) ? 1u : 0u,
                        m_stressConfig.gridSpacing);
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Camera config: near=%.3f far=%.1f fov=%.1f move=%.2f look=%.2f deadzone=%.2f "
                        "sensitivity=%.2f",
                        m_config.camera.nearPlane, m_config.camera.farPlane,
                        m_config.camera.fovYDegrees, m_config.camera.moveSpeed,
                        m_config.camera.lookSpeed, m_config.camera.deadzone,
                        m_config.camera.sensitivity);
    // Instance attributes read the transform arena at the pipeline stride; both values must agree or a
    // slot would be read at the wrong address.
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Instancing transport: arenaStride=%u pipelineStride=%u instancing=%u",
                        static_cast<u32>(m_transformArena->GetStride()),
                        m_staticObjectsPipeline->GetInstanceStride(),
                        m_config.renderer.requested.instancing ? 1u : 0u);
    if (m_config.renderer.requested.instancing) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Instancing enabled: the packaged triangle.vert.spv must contain the "
                            "instance attributes at locations 3..6 (check the Shader loaded hash)");
    }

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
    m_framesInFlight = std::min(std::max(1u, m_config.renderer.requested.maxFramesInFlight), imageCount);
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Frame slots: requested=%u effective=%u images=%u",
                        m_config.renderer.requested.maxFramesInFlight, m_framesInFlight, imageCount);
    m_retirements.resize(m_framesInFlight);
    // Pacing needs present ids and vkWaitForPresentKHR. Without that negotiation the loop keeps the
    // throughput-first behavior; a target above the image count would never stall, so it is clamped.
    m_maxPresentsInFlight = m_vulkanSwapchain->HasPresentWait() ? m_config.renderer.requested.maxPresentsInFlight : 0;
    if (m_maxPresentsInFlight > imageCount) m_maxPresentsInFlight = imageCount;
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Present pacing: requested=%u effective=%u presentWait=%u",
                        m_config.renderer.requested.maxPresentsInFlight, m_maxPresentsInFlight,
                        m_vulkanSwapchain->HasPresentWait() ? 1u : 0u);
    if (m_stressConfig.objectCount > 0) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Stress scene: objects=%u dynamic=%u (the first mesh and texture are reused)",
                            m_stressConfig.objectCount, m_stressConfig.dynamic ? 1u : 0u);
    }
    if (m_stressConfig.churn) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Stress churn: enabled (meshes are created and retired while frames are in flight)");
    }
    if (m_stressConfig.objectCount > 0) {
        // One shared cube for every stress draw; the upload batch is flushed before the first frame.
        m_stressMesh = std::make_unique<MeshManager>(*m_meshArena, m_vulkanSwapchain->GetUploader(),
                                                     stressCubeVertices(), stressCubeIndices());
        // Staging for the animated matrices: one allocation, reused every frame by the bulk write.
        m_stressMatrices.resize(m_stressConfig.objectCount);
    }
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
                                   static_cast<u32>(m_config.renderer.requested.presentMode),
                                   static_cast<u32>(m_vulkanSwapchain->GetAntialiasingMethod<Msaa>()->GetSamplesCount()),
                                   m_config.renderer.requested.maxSamples, m_config.renderer.requested.swapchainImages,
                                   m_staticObjectsPipeline->IsSampleShadingEnabled(), m_framesInFlight,
                                   static_cast<u32>(m_sceneId), m_stressConfig.objectCount,
                                   m_stressConfig.dynamic, m_stressConfig.churn});
    }
}

ZenithVK::Graphics::Scene::~Scene() {
    if (m_vulkanSwapchain != nullptr) {
        // Staged copies reference textures and meshes owned below; retire them before destruction.
        try {
            m_vulkanSwapchain->GetUploader().flush();
            // Submitted batches reference textures and meshes owned below; confirm completion before
            // their destructors free the resources.
            m_vulkanSwapchain->GetUploader().waitForCompletion();
        } catch (const std::exception& error) {
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Pending uploads could not be retired during teardown: %s", error.what());
        }
    }
    m_renderablesMap.clear();
    // Mesh slices must return to the arena while it is still alive, so detached and churn meshes are
    // destroyed here instead of at member teardown.
    m_churnMeshes.clear();
    m_meshes.reset();
    m_textures.reset();
    m_samplers.reset();
    m_transforms.reset();
    m_cameras.reset();
    // Renderer confirmed every submission and presentation before destroying this generation, so no
    // command buffer can still reference a retired transform generation.
    m_retirements.collectAll();
    if (m_transformArena != nullptr) m_transformArena->destroyRetired();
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
        m_transforms->add(entityId, std::make_unique<Transform>());
    } else if constexpr (std::is_same_v<T, Sampler2D>) {
        auto sampler = std::make_unique<Sampler2D>(m_vulkanDevice, m_config.renderer.requested);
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
            m_meshes->add(entityId, std::make_unique<MeshManager>(*m_meshArena, m_vulkanSwapchain->GetUploader(), *vertices));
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
                      std::make_unique<MeshManager>(*m_meshArena, m_vulkanSwapchain->GetUploader(), vertices));
    } else if constexpr (std::is_same_v<T, Camera>) {
        m_cameras->add(entityId, std::make_unique<Camera>());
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
    // A failed attempt must never publish counters from a frame that did not present.
    m_pendingFrameMetrics = {};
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
    // Non-blocking: frees staging owned by upload batches the GPU already completed.
    m_vulkanSwapchain->GetUploader().retire();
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
    const auto prepareStart = std::chrono::steady_clock::now();
    try {
        onUpdate(*this);
        prepareDraws(imageIndex);
        // CPU preparation: scene update plus upload/transform preparation. The upload flush may block
        // on the GPU, so that host wait is removed and reported separately instead of inflating CPU.
        const double prepareWallMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - prepareStart).count();
        const double uploadWaitMs = m_pendingFrameMetrics.uploadWaitMs;
        m_pendingFrameMetrics.prepareMs = uploadWaitMs >= prepareWallMs
                ? 0.0 : prepareWallMs - uploadWaitMs;

        m_commandBuffers->begin(imageIndex, m_secondaryBuffersPerFrame, m_vulkanSwapchain);
        m_commandBuffers->end(imageIndex);
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Frame preparation failed: %s", error.what());
        return abortAcquiredFrame(VK_ERROR_UNKNOWN, "Prepare acquired frame", imageIndex, running);
    } catch (...) {
        return abortAcquiredFrame(VK_ERROR_UNKNOWN, "Prepare acquired frame", imageIndex, running);
    }
    // Optional pacing: wait for the oldest present before queueing another one. Pacing is off by
    // default, so this block costs one comparison and issues no Vulkan call in the steady state.
    while (m_maxPresentsInFlight > 0 && m_outstandingPresents.size() >= m_maxPresentsInFlight) {
        const u64 oldest = m_outstandingPresents.front();
        const VkResult pacedResult = m_vulkanSwapchain->waitForPresent(oldest, PRESENT_WAIT_TIMEOUT_NS);
        if (pacedResult != VK_SUCCESS) {
            if (!m_presentWaitFailureLogged) {
                m_presentWaitFailureLogged = true;
                Util::logVkResult(pacedResult, "vkWaitForPresentKHR (pacing)");
                __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                    "Present pacing skipped: the presentation engine did not report id %llu",
                                    static_cast<unsigned long long>(oldest));
            }
            // Forgetting the tracked ids avoids blocking every later frame on a presenter that never
            // reports them; the loop continues without pacing instead of stalling.
            m_outstandingPresents.clear();
            break;
        }
        m_outstandingPresents.pop_front();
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

    const VkResult submitResult = m_commandBuffers->submit(
            commandBuffer, imageAvailable, renderFinished, inFlightFence,
            m_vulkanSwapchain->GetUploader().GetWaitSemaphore(),
            m_vulkanSwapchain->GetUploader().GetWaitValue());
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
    u64 presentId = 0;
    const VkResult presentResult = m_vulkanSwapchain->queuePresent(renderFinished, imageIndex, presentFence, &presentId);
    if (m_maxPresentsInFlight > 0 && presentId != 0 &&
        (presentResult == VK_SUCCESS || presentResult == VK_SUBOPTIMAL_KHR)) {
        m_outstandingPresents.push_back(presentId);
    }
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

    // Publish the frame metrics only after the presentation call accepted the frame. A cache hit also
    // lands here: its pending counters were filled from the last recording.
    m_lastFrameMetrics = m_pendingFrameMetrics;
    m_hasLastFrameMetrics = true;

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
    // The slot fence is signaled, so every submission that could still reference a retired buffer or
    // descriptor set from this slot has completed.
    const auto retireStart = std::chrono::steady_clock::now();
    m_retirements.collect(static_cast<u32>(slot));
    if constexpr (Benchmark::ENABLED) {
        m_retireMs += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - retireStart).count();
    }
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
    std::unique_ptr<Renderable> previous;
    if (m_renderablesMap.contains(renderable.first)) {
        previous = std::move(m_renderablesMap.at(renderable.first));
        previous->setInvalidationCallback(nullptr);
    }
    Renderable* object = renderable.second.get();
    m_renderablesMap.insert_or_assign(std::move(renderable.first), std::move(renderable.second));
    object->setInvalidationCallback([this]() { m_commands->invalidate(); });
    m_commands->invalidate();
    if (previous) releaseDeferred(std::move(previous));
}

bool ZenithVK::Graphics::Scene::removeObject(const std::string& tag) {
    const auto it = m_renderablesMap.find(tag);
    if (it == m_renderablesMap.end()) return false;
    std::unique_ptr<Renderable> removed = std::move(it->second);
    removed->setInvalidationCallback(nullptr);
    m_renderablesMap.erase(it);
    // The recording that referenced this object is dropped now; its meshes, texture and descriptor
    // sets stay alive until the frame slots that may still read them retire.
    m_commands->invalidate();
    releaseDeferred(std::move(removed));
    return true;
}

void ZenithVK::Graphics::Scene::releaseDeferred(std::unique_ptr<Renderable> removed) {
    Uploader& uploader = m_vulkanSwapchain->GetUploader();
    // Staged copies may reference handles owned by the object. Submitting them is cheap; waiting is
    // deferred together with the destruction.
    uploader.flush();
    auto owner = std::make_shared<std::unique_ptr<Renderable>>(std::move(removed));
    m_retirements.enqueueAll([owner, uploader = &uploader]() {
        try {
            if (uploader->hasOutstandingBatches()) uploader->waitForCompletion();
            owner->reset();
        } catch (const std::exception& error) {
            // Unconfirmed completion: keep the resources alive instead of freeing memory the GPU may
            // still read. Teardown drains the queue again after the device wait.
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Deferred release postponed: %s", error.what());
        }
    });
}

ZenithVK::Graphics::Renderable* ZenithVK::Graphics::Scene::GetObject(const std::string& tag) {
    const auto it = m_renderablesMap.find(tag);
    return it == m_renderablesMap.end() ? nullptr : it->second.get();
}

glm::vec3 ZenithVK::Graphics::Scene::GetCameraPosition() const {
    return m_cameraController != nullptr ? m_cameraController->GetPosition() : glm::vec3(0.0f);
}

glm::vec3 ZenithVK::Graphics::Scene::GetCameraForward() const {
    return m_cameraController != nullptr ? m_cameraController->GetForward() : glm::vec3(1.0f, 0.0f, 0.0f);
}

void ZenithVK::Graphics::Scene::SetCameraPose(glm::vec3 position, glm::vec3 forward) {
    if (m_cameraController != nullptr) m_cameraController->lookAt(position, position + forward);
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
    // Detach the components so their destructors run after the slots that may still reference the
    // mesh slices, texture view and descriptor sets have retired.
    auto retired = std::make_shared<RetiredEntity>(RetiredEntity{
            m_textures->take(id), m_samplers->take(id), m_meshes->take(id),
            m_transforms->take(id), m_cameras->take(id)});
    m_entities.erase(it);
    invalidateEntityDraws();
    Uploader& uploader = m_vulkanSwapchain->GetUploader();
    uploader.flush();
    m_retirements.enqueueAll([retired, uploader = &uploader]() {
        try {
            if (uploader->hasOutstandingBatches()) uploader->waitForCompletion();
            retired->texture.reset();
            retired->mesh.reset();
            retired->sampler.reset();
            retired->transform.reset();
            retired->camera.reset();
        } catch (const std::exception& error) {
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Deferred entity release postponed: %s", error.what());
        }
    });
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

void ZenithVK::Graphics::Scene::churnStressMeshes() {
    constexpr u32 CHURN_LIFETIME_FRAMES = 3;
    constexpr u32 CHURN_MAX_ACTIVE = 3;
    Uploader& uploader = m_vulkanSwapchain->GetUploader();

    std::vector<std::unique_ptr<MeshManager>> retired;
    for (auto it = m_churnMeshes.begin(); it != m_churnMeshes.end();) {
        if (++it->age > CHURN_LIFETIME_FRAMES) {
            retired.push_back(std::move(it->mesh));
            it = m_churnMeshes.erase(it);
            ++m_churnRetired;
        } else {
            ++it;
        }
    }

    bool changed = !retired.empty();
    if (m_churnMeshes.size() < CHURN_MAX_ACTIVE) {
        // Both draw paths stay exercised. An indexed quad needs four vertices and six indices; a
        // non-indexed draw consumes vertices in threes, so the same quad needs six vertices with the
        // triangles expanded. The winding is counter-clockwise on both paths, matching the pipeline.
        const Vertex v0{{-0.7f, -0.7f, 0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}};
        const Vertex v1{{0.7f, -0.7f, 0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}};
        const Vertex v2{{0.7f, 0.7f, 0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}};
        const Vertex v3{{-0.7f, 0.7f, 0.0f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}};
        const bool indexed = m_churnCreated % 2u == 0u;
        std::vector<u32> indices;
        std::vector<Vertex> vertices{v0, v1, v2, v3};
        if (indexed) {
            indices = {0u, 1u, 2u, 2u, 3u, 0u};
        } else {
            // Six vertices, two CCW triangles; vkCmdDraw(count) draws count/3 triangles.
            vertices = {v0, v1, v2, v2, v3, v0};
        }
        m_churnMeshes.push_back(
                {std::make_unique<MeshManager>(*m_meshArena, uploader, vertices, indices), 0});
        if (m_churnCreated < 4u) {
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "Stress churn mesh[%u]: indexed=%u vertices=%u indices=%u", m_churnCreated,
                                indexed ? 1u : 0u, static_cast<u32>(vertices.size()),
                                static_cast<u32>(indices.size()));
        }
        ++m_churnCreated;
        changed = true;
    }
    if (changed) {
        // The recording references the created and retired slices; drop it before the release runs.
        m_commands->invalidate();
        if (!m_churnLogged || m_churnCreated % 120u == 0u) {
            m_churnLogged = true;
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "Stress churn: created=%u retired=%u active=%u", m_churnCreated,
                                m_churnRetired, static_cast<u32>(m_churnMeshes.size()));
        }
    }
    if (!retired.empty()) {
        auto owner = std::make_shared<std::vector<std::unique_ptr<MeshManager>>>(std::move(retired));
        m_retirements.enqueueAll([owner, uploader = &uploader]() {
            try {
                if (uploader->hasOutstandingBatches()) uploader->waitForCompletion();
                owner->clear();
            } catch (const std::exception& error) {
                __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                    "Deferred mesh release postponed: %s", error.what());
            }
        });
    }
}

void ZenithVK::Graphics::Scene::buildStressLayout() {
    m_stressLayoutReady = true;

    const u32 count = std::max(1u, m_stressConfig.objectCount);
    // A regular horizontal grid on the XY plane (Z is up): rows and columns follow the count.
    const auto columns = static_cast<u32>(std::ceil(std::sqrt(static_cast<double>(count))));
    const u32 gridX = std::max(1u, columns);
    const u32 gridY = std::max(1u, (count + gridX - 1) / gridX);
    m_stressGrid = glm::ivec3(static_cast<int>(gridX), static_cast<int>(gridY), 1);

    // 2.0 units between centers: a unit cube spinning around any axis sweeps a sphere of radius
    // sqrt(3)/2 = 0.866, so neighbors never touch or overlap. The previous 1.4 spacing let rotating
    // cubes interpenetrate, and the coplanar faces fought for depth.
    m_stressSpacing = std::max(1.8f, m_stressConfig.gridSpacing);
    glm::vec3 extent{static_cast<float>(gridX - 1u) * m_stressSpacing,
                     static_cast<float>(gridY - 1u) * m_stressSpacing, 0.0f};
    if (m_stressConfig.churn) {
        // Reserve room for the auxiliary quads that sit beyond the +Y edge of the grid.
        extent.y += 4.0f;
    }
    // Bounding sphere of the grid plus half the unit cube diagonal.
    m_stressRadius = 0.5f * glm::length(extent) + 0.86602540378f;

    const auto& details = m_vulkanSwapchain->GetSwapchainDetails();
    const float aspect = details.displayExtent.height > 0
            ? static_cast<float>(details.displayExtent.width) /
              static_cast<float>(details.displayExtent.height) : 1.0f;
    // The harness only asks the shared controller to frame the lattice once; every later movement is
    // the same free-fly control used by the demo scene.
    m_cameraController->frameSphere(glm::vec3(0.0f), m_stressRadius, aspect);
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Stress camera: grid=%ux%u plane=XY spacing=%.2f radius=%.2f distance=%.2f "
                        "near=%.2f far=%.2f",
                        gridX, gridY, m_stressSpacing, m_stressRadius,
                        m_cameraController->GetDistanceTo(glm::vec3(0.0f)),
                        m_cameraController->GetNearPlane(), m_cameraController->GetFarPlane());
}

void ZenithVK::Graphics::Scene::prepareDraws(u32 imageIndex) {
    // Benchmark-only split of the preparation stage. When the instrument is compiled out, takeMs()
    // returns a constant zero and only the single start read remains.
    std::chrono::steady_clock::time_point stageStart = std::chrono::steady_clock::now();
    const auto takeMs = [&stageStart]() {
        if constexpr (!Benchmark::ENABLED) return 0.0;
        const auto stageEnd = std::chrono::steady_clock::now();
        const double milliseconds = std::chrono::duration<double, std::milli>(stageEnd - stageStart).count();
        stageStart = stageEnd;
        return milliseconds;
    };
    Benchmark::PrepareSample prepareSample;
    // Drained by completeSubmission, which runs outside this function.
    prepareSample.retireMs = m_retireMs;
    m_retireMs = 0.0;

    m_secondaryBuffersPerFrame.clear();
    // Releases staging of batches the GPU already finished before this frame stages new copies.
    m_vulkanSwapchain->GetUploader().retire();
    prepareSample.retireMs += takeMs();
    // Opt-in churn stress runs before the flush so a mesh created this frame is resident before its
    // first draw.
    const u32 churnCreatedBefore = m_churnCreated;
    const u32 churnRetiredBefore = m_churnRetired;
    if (m_sceneId == SceneId::Stress && m_stressConfig.churn) churnStressMeshes();
    prepareSample.churnMs = takeMs();
    prepareSample.churnCreated = m_churnCreated - churnCreatedBefore;
    prepareSample.churnRetired = m_churnRetired - churnRetiredBefore;
    // Resources staged since the previous frame must be resident before their descriptors are read.
    const bool pendingUploads = m_vulkanSwapchain->GetUploader().hasPendingWork();
    m_vulkanSwapchain->GetUploader().flush();
    const Uploader::FlushTiming flushTiming = m_vulkanSwapchain->GetUploader().GetLastFlushTiming();
    // Timings describe the batch that this frame submitted; without uploads the previous batch cost
    // must not be attributed to the current frame.
    prepareSample.uploadSubmitMs = pendingUploads ? flushTiming.submitMs : 0.0;
    prepareSample.uploadWaitMs = pendingUploads ? flushTiming.waitMs : 0.0;
    prepareSample.uploads = pendingUploads ? 1u : 0u;
    (void) takeMs();

    // One transform slot per draw. Growth replaces the arena buffers and rebuilds the transform sets;
    // the previous generation is retired through the queue instead of waiting for the device.
    const u32 stressObjects = m_stressConfig.objectCount;
    // Only the Stress scene uses the stress preset; Scene 1 keeps it stored but inactive.
    const bool stressMode = m_sceneId == SceneId::Stress && stressObjects > 0;
    // The demo quad is not drawn in stress mode; only the requested cubes and the churn meshes are.
    const u32 sceneDraws = stressMode
            ? 0u : static_cast<u32>(m_renderablesMap.size() + m_entities.size());
    const u32 drawCount = sceneDraws + stressObjects + static_cast<u32>(m_churnMeshes.size());
    if (m_transformArena->ensureCapacity(drawCount)) {
        auto retiredSets = std::move(m_transformSets);
        m_transformSets = m_objectDescriptorSets->bindTransformArenaSets(*m_transformArena);
        // The previous buffers and sets may still be read by submissions of several images. They are
        // released only after every slot that could reference them has retired.
        m_retirements.enqueueAll([arena = m_transformArena.get(), descriptors = m_objectDescriptorSets,
                                  sets = std::move(retiredSets)]() {
            descriptors->releaseUniformSets(sets);
            arena->destroyRetired();
        });
        m_commands->invalidate();
    }
    prepareSample.arenaMs = takeMs();

    if (stressMode && !m_stressLayoutReady) buildStressLayout();
    // One input sample per frame: the free-fly controller integrates it and the scene publishes the
    // resulting matrices for this image. The joysticks move the demo and the stress scene alike.
    const CameraInput::State input =
            m_cameraInput != nullptr ? m_cameraInput->consume() : CameraInput::State{};
    const CameraController::Pose pose = m_cameraController->update(m_frameDeltaTime, input);
    if (stressMode) {
        if (m_stressConfig.dynamic) m_stressTime += m_frameDeltaTime;
        ++m_stressFrame;
    }
    m_cameraBuffer->updateCameraBuffer(imageIndex, pose.position, pose.position + pose.forward,
                                       pose.nearPlane, pose.farPlane);

    // One recording per image holds every draw: the engine submits one secondary buffer per
    // frame instead of one per object, which is what keeps the path viable for large scenes.
    // Direct, inclusive measurement of the recording stage: begin, every appendDraw and end. The
    // transform writes inside it are measured separately and are never subtracted, so no clamp hides a
    // bookkeeping error.
    const auto recordStart = std::chrono::steady_clock::now();
    m_commands->beginDraws(imageIndex, m_cameraSets[imageIndex], m_transformSets[imageIndex],
                           static_cast<u32>(m_transformArena->GetStride()),
                           m_transformArena->GetBuffer(imageIndex));
    const bool recordedThisFrame = m_commands->IsRecording(imageIndex);

    // A static stress scene with no churn and a valid recording needs no transform work: the matrices
    // are already in the image arena and the secondary references them. Skipping the whole draw stage
    // is what turns a cache hit into a real cache hit instead of a full CPU replay.
    const bool staticRecordingHit = !recordedThisFrame && stressMode &&
            !m_stressConfig.dynamic && m_churnMeshes.empty();
    const VkPrimitiveTopology topology = m_staticObjectsPipeline->GetTopology();
    m_pendingFrameMetrics.topology = Telemetry::ClassifyTopology(topology);
    m_pendingFrameMetrics.uploads = prepareSample.uploads;
    m_pendingFrameMetrics.uploadWaitMs = prepareSample.uploadWaitMs;
    m_pendingFrameMetrics.churnCreated = prepareSample.churnCreated;
    m_pendingFrameMetrics.churnRetired = prepareSample.churnRetired;
    if (staticRecordingHit) {
        // The structural result is unchanged: report the cached grouping, not zeros.
        prepareSample.draws = m_cachedDraws;
        prepareSample.objects = m_cachedObjects;
        prepareSample.instances = m_cachedInstances;
        prepareSample.groups = m_cachedGroups;
        prepareSample.descriptorBinds = m_cachedDescriptorBinds;
        prepareSample.bufferBinds = m_cachedBufferBinds;
        prepareSample.recordMs = 0.0;
        m_pendingFrameMetrics.objects = m_cachedObjects;
        m_pendingFrameMetrics.draws = m_cachedDraws;
        m_pendingFrameMetrics.instances = m_cachedInstances;
        m_pendingFrameMetrics.groups = m_cachedGroups;
        m_pendingFrameMetrics.triangles = m_cachedTriangles;
        m_pendingFrameMetrics.descriptorBinds = m_cachedDescriptorBinds;
        m_pendingFrameMetrics.bufferBinds = m_cachedBufferBinds;
        m_pendingFrameMetrics.recordings = 0;
        m_pendingFrameMetrics.recordMs = 0.0;
        m_pendingFrameMetrics.cacheHit = true;
        Benchmark::AddPrepareSample(prepareSample);
        m_secondaryBuffersPerFrame.push_back(m_commands->endDraws(imageIndex));
        return;
    }

    u32 transformSlot = 0;
    // The statue texture is shared with the stress cubes; it is captured from the first composed object
    // before the draw loops so every group reuses one material.
    VkDescriptorSet stressTexture = VK_NULL_HANDLE;

    // One candidate per object. Grouping runs afterwards over this list, so the stress scene and any
    // other scene use the same capability. The key carries the full geometry identity: sharing a
    // VkBuffer is not enough, because slices differ in offset, count and index type.
    struct DrawItem {
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceSize vertexOffset = 0;
        VkBuffer indexBuffer = VK_NULL_HANDLE;
        VkDeviceSize indexOffset = 0;
        VkIndexType indexType = VK_INDEX_TYPE_UINT32;
        u32 indexCount = 0;
        u32 vertexCount = 0;
        VkDescriptorSet texture = VK_NULL_HANDLE;
        u32 slot = 0;
    };
    std::vector<DrawItem> drawItems;
    drawItems.reserve(drawCount);

    const auto publishTransform = [&](const glm::mat4& model, u32 slot) {
        m_transformArena->write(imageIndex, slot, model);
    };
    const auto collectDraw = [&](VkDescriptorSet texture, const MeshManager& mesh, u32 slot) {
        // A valid recording already holds these draws; rebuilding the list only feeds grouping, so it
        // is skipped on a cache hit and nothing structural is recomputed.
        if (!recordedThisFrame) return;
        drawItems.push_back({mesh.GetVertexBuffer(), mesh.GetVertexOffset(), mesh.GetIndexBuffer(),
                             mesh.GetIndexOffset(), mesh.GetIndexType(), mesh.GetIndexCount(),
                             static_cast<u32>(mesh.GetVertexData().size()), texture, slot});
    };

    if (!stressMode) {
        for (const auto& [tag, object] : m_renderablesMap) {
            auto* transform = object->GetTransform();
            auto* mesh = object->GetMesh();
            auto* texture = object->GetTexture();
            if (!transform || !mesh || !texture) continue;
            if (transformSlot >= m_transformArena->GetCapacity()) break;
            publishTransform(transform->getModelMatrix(), transformSlot);
            collectDraw(texture->GetTextureDescriptorSet(), *mesh, transformSlot);
            if (stressTexture == VK_NULL_HANDLE) stressTexture = texture->GetTextureDescriptorSet();
            ++transformSlot;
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
            if (transformSlot >= m_transformArena->GetCapacity()) break;
            publishTransform(transform->getModelMatrix(), transformSlot);
            collectDraw(texture->GetTextureDescriptorSet(), *mesh, transformSlot);
            if (stressTexture == VK_NULL_HANDLE) stressTexture = texture->GetTextureDescriptorSet();
            ++transformSlot;
        }
    } else {
        for (const auto& [tag, object] : m_renderablesMap) {
            auto* texture = object->GetTexture();
            if (texture == nullptr) continue;
            stressTexture = texture->GetTextureDescriptorSet();
            break;
        }
        if (stressTexture == VK_NULL_HANDLE) {
            for (EntityID id : m_entities) {
                auto* texture = m_textures->Get(id);
                if (texture == nullptr) continue;
                stressTexture = texture->GetTextureDescriptorSet();
                break;
            }
        }
    }

    // Opt-in stress scene: one shared indexed mesh and the statue texture, on a centered horizontal
    // grid. Transforms live in the arena, so animating cubes never invalidates the cached recording.
    u32 stressRecorded = 0;
    u32 churnRecorded = 0;
    const bool logDrawGrouping = stressMode && !m_stressLogged;
    if (stressMode && m_stressMesh != nullptr && stressTexture != VK_NULL_HANDLE) {
        const u32 gridX = static_cast<u32>(std::max(1, m_stressGrid.x));
        const u32 gridY = static_cast<u32>(std::max(1, m_stressGrid.y));
        const float halfX = static_cast<float>(gridX - 1u) * 0.5f;
        const float halfY = static_cast<float>(gridY - 1u) * 0.5f;
        const u32 stressFirstSlot = transformSlot;
        const auto animateStart = std::chrono::steady_clock::now();
        for (u32 index = 0; index < stressObjects && transformSlot < m_transformArena->GetCapacity();
             ++index, ++transformSlot) {
            const u32 row = index / gridX;
            const u32 column = index % gridX;
            const glm::vec3 position{
                    (static_cast<float>(column) - halfX) * m_stressSpacing,
                    (static_cast<float>(row) - halfY) * m_stressSpacing,
                    0.0f};
            glm::mat4 model = glm::translate(glm::mat4(1.0f), position);
            if (m_stressConfig.dynamic) {
                const auto f = static_cast<float>(index);
                const float phase = f * 0.37f;
                const float speed = 0.6f + 0.4f * std::sin(f * 0.71f);
                const glm::vec3 axis = glm::normalize(glm::vec3(std::sin(f * 1.3f + 0.5f),
                                                                std::cos(f * 0.9f + 1.1f),
                                                                std::sin(f * 0.5f + 2.3f)));
                model *= glm::rotate(glm::mat4(1.0f), m_stressTime * speed + phase, axis);
            }
            if (index < m_stressMatrices.size()) m_stressMatrices[index] = model;
            collectDraw(stressTexture, *m_stressMesh, transformSlot);
            if (logDrawGrouping && stressRecorded < 5) {
                const u32 stride = static_cast<u32>(m_transformArena->GetStride());
                __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                    "Stress draw[%u]: slot=%u stride=%u dynamicOffset=%u "
                                    "position=(%.2f,%.2f,%.2f) frame=%u",
                                    index, transformSlot, stride, transformSlot * stride,
                                    position.x, position.y, position.z, m_stressFrame);
            }
            ++stressRecorded;
        }
        // The animation loop only fills a contiguous scratch array; one bulk write publishes it. Both
        // are measured once per frame instead of thousands of clock reads per object.
        prepareSample.animateMs += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - animateStart).count();
        if (stressRecorded > 0 && stressRecorded <= m_stressMatrices.size()) {
            const auto transformStart = std::chrono::steady_clock::now();
            m_transformArena->writeRange(imageIndex, stressFirstSlot, m_stressMatrices.data(),
                                         stressRecorded);
            prepareSample.transformMs += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - transformStart).count();
        }
    }
    // Churn meshes reuse the first composed texture so the scenario needs no extra image decode.
    if (!m_churnMeshes.empty() && stressTexture != VK_NULL_HANDLE) {
        u32 index = 0;
        const u32 gridY = static_cast<u32>(std::max(1, m_stressGrid.y));
        const float edgeY = static_cast<float>(gridY - 1u) * 0.5f * m_stressSpacing;
        const float baseY = stressMode ? edgeY + 2.5f : 1.2f;
        const float baseZ = stressMode ? 0.0f : 1.2f;
        const float step = stressMode ? 2.0f : 1.6f;
        for (auto& churn : m_churnMeshes) {
            if (transformSlot >= m_transformArena->GetCapacity()) break;
            MeshManager* mesh = churn.mesh.get();
            if (mesh == nullptr) continue;
            const glm::vec3 offset{(static_cast<float>(index) - 1.0f) * step, baseY, baseZ};
            glm::mat4 model = glm::translate(glm::mat4(1.0f), offset);
            if (stressMode) {
                model = glm::rotate(model, -1.5707963267948966f, glm::vec3(1.0f, 0.0f, 0.0f));
            } else {
                model = glm::rotate(model, static_cast<float>(index) * 0.45f, glm::vec3(0.0f, 0.0f, 1.0f));
            }
            publishTransform(model, transformSlot);
            collectDraw(stressTexture, *mesh, transformSlot);
            ++transformSlot;
            ++index;
            ++churnRecorded;
        }
    }

    // Grouping: a run of consecutive slots with the same full geometry key and material becomes one
    // instanced draw. Slots are contiguous by construction; a non-contiguous key starts a new group, so
    // no draw ever reads another object's transform.
    const bool instancing = m_config.renderer.requested.instancing;
    const auto groupStart = std::chrono::steady_clock::now();
    const auto sameKey = [](const DrawItem& a, const DrawItem& b) {
        return a.vertexBuffer == b.vertexBuffer && a.vertexOffset == b.vertexOffset &&
               a.indexBuffer == b.indexBuffer && a.indexOffset == b.indexOffset &&
               a.indexType == b.indexType && a.indexCount == b.indexCount &&
               a.vertexCount == b.vertexCount && a.texture == b.texture;
    };
    u32 vkDraws = 0;
    u32 instances = 0;
    u32 groups = 0;
    u32 descriptorBinds = 0;
    u32 bufferBinds = 0;
    u64 triangles = 0;
    for (size_t first = 0; first < drawItems.size();) {
        size_t last = first + 1;
        if (instancing) {
            while (last < drawItems.size() && drawItems[last].slot == drawItems[last - 1].slot + 1 &&
                   sameKey(drawItems[first], drawItems[last])) {
                ++last;
            }
        }
        const DrawItem& item = drawItems[first];
        const u32 count = static_cast<u32>(last - first);
        m_commands->appendDraw(imageIndex, item.texture, item.vertexBuffer, item.vertexOffset,
                               item.indexBuffer, item.indexOffset, item.indexType, item.indexCount,
                               item.vertexCount, item.slot, count, item.slot);
        ++vkDraws;
        instances += count;
        if (count > 1) ++groups;
        ++descriptorBinds;
        bufferBinds += 2u + ((item.indexCount > 0 && item.indexBuffer != VK_NULL_HANDLE) ? 1u : 0u);
        // The draw's effective vertex count depends on indexed vs non-indexed submission; topology
        // decides how many triangles the assembled stream produces. Instance count multiplies both.
        const bool indexed = item.indexCount > 0 && item.indexBuffer != VK_NULL_HANDLE;
        const u32 vertices = indexed ? item.indexCount : item.vertexCount;
        triangles += static_cast<u64>(Telemetry::TriangleCount(vertices, topology)) * count;
        first = last;
    }
    if (recordedThisFrame) {
        prepareSample.groupMs += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - groupStart).count();
    }
    if (recordedThisFrame) {
        // Only a real recording rebuilds these totals. A cache hit reuses them, so the counters still
        // describe the submitted work instead of reporting the skipped recording as zero.
        m_cachedObjects = static_cast<u32>(drawItems.size());
        m_cachedInstances = instances;
        m_cachedDraws = vkDraws;
        m_cachedGroups = groups;
        m_cachedDescriptorBinds = descriptorBinds + 1u;
        m_cachedBufferBinds = bufferBinds;
        m_cachedTriangles = triangles > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<u32>(triangles);
    }
    prepareSample.objects = m_cachedObjects;
    prepareSample.instances = m_cachedInstances;
    prepareSample.draws = m_cachedDraws;
    prepareSample.groups = m_cachedGroups;
    prepareSample.descriptorBinds = m_cachedDescriptorBinds;
    prepareSample.bufferBinds = m_cachedBufferBinds;
    m_pendingFrameMetrics.objects = m_cachedObjects;
    m_pendingFrameMetrics.draws = m_cachedDraws;
    m_pendingFrameMetrics.instances = m_cachedInstances;
    m_pendingFrameMetrics.groups = m_cachedGroups;
    m_pendingFrameMetrics.triangles = m_cachedTriangles;
    m_pendingFrameMetrics.descriptorBinds = m_cachedDescriptorBinds;
    m_pendingFrameMetrics.bufferBinds = m_cachedBufferBinds;
    m_pendingFrameMetrics.recordings = recordedThisFrame ? 1u : 0u;
    // A dynamic stress frame can reuse an existing recording without the static early exit above.
    m_pendingFrameMetrics.cacheHit = !recordedThisFrame;
    if (logDrawGrouping) {
        if (instancing && vkDraws == prepareSample.objects && prepareSample.objects > 1) {
            __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                                "Instancing requested but every object is its own draw; check the "
                                "grouping key and the contiguity of the transform slots");
        }
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Draw grouping: objects=%u instances=%u draws=%u groups=%u instancing=%u "
                            "stress=%u churn=%u",
                            prepareSample.objects, instances, vkDraws, groups, instancing ? 1u : 0u,
                            stressRecorded, churnRecorded);
        // Diagnostic: the first draw of the frame and the matrices it will read. A grouped draw keeps the
        // same indexCount/stride but must carry instanceCount = run length and firstInstance = run start.
        const DrawItem& diagnostic = drawItems.front();
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Draw params: objects=%u instances=%u indexCount=%u indexType=%d "
                            "firstInstance=0 instanceCount=%u stride=%u instancing=%u",
                            prepareSample.objects, instances, diagnostic.indexCount,
                            static_cast<int>(diagnostic.indexType), instances,
                            static_cast<u32>(m_transformArena->GetStride()), instancing ? 1u : 0u);
        const u32 probes[] = {0u, 1u, 2u, 499u, 999u};
        for (u32 probe : probes) {
            if (probe >= m_transformArena->GetCapacity()) continue;
            const glm::vec3 at = m_transformArena->ReadTranslation(imageIndex, probe);
            __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                                "Instance slot[%u]: translation=(%.3f,%.3f,%.3f)", probe, at.x, at.y, at.z);
        }
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                            "Stress draws: requested=%u created=%u recorded=%u grid=%ux%u plane=XY "
                            "spacing=%.2f radius=%.2f churn=%u capacity=%u",
                            stressObjects, m_stressMesh != nullptr ? stressObjects : 0u,
                            stressRecorded, m_stressGrid.x, m_stressGrid.y,
                            m_stressSpacing, m_stressRadius, churnRecorded,
                            m_transformArena->GetCapacity());
        m_stressLogged = true;
    }
    m_secondaryBuffersPerFrame.push_back(m_commands->endDraws(imageIndex));
    prepareSample.recordings = recordedThisFrame ? 1u : 0u;
    // The recording span covers begin, every appendDraw and end; the transform writes it contains are
    // measured separately so a per-frame UBO publication can be told apart from command recording.
    // Recording time only exists when a recording happened; a cache hit must not charge the unused
    // span as if it were a Vulkan recording.
    prepareSample.recordMs = recordedThisFrame
            ? std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - recordStart).count()
            : 0.0;
    m_pendingFrameMetrics.recordMs = prepareSample.recordMs;
    Benchmark::AddPrepareSample(prepareSample);
}

