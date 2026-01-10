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
    m_deviceWaitIdle = Graphics::Driver::GetDriver().GetProcAddr<PFN_vkDeviceWaitIdle>("vkDeviceWaitIdle");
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

    // create scene synchronization objects
    VkSemaphoreCreateInfo semInfo{};
    semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        m_createSemaphore(m_vulkanDevice->GetDevice(), &semInfo, nullptr, &m_imageAvailableSemaphores[i]);
        m_createSemaphore(m_vulkanDevice->GetDevice(), &semInfo, nullptr, &m_renderFinishedSemaphores[i]);
        m_createFence(m_vulkanDevice->GetDevice(), &fenceInfo, nullptr, &m_inFlightFences[i]);
    }

}

ZenithVK::Graphics::Scene::~Scene() {
    m_renderablesMap.clear();

    // destroy sync objects
    for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        m_destroySemaphore(m_vulkanDevice->GetDevice(), m_renderFinishedSemaphores[i], nullptr);
        m_destroySemaphore(m_vulkanDevice->GetDevice(), m_imageAvailableSemaphores[i], nullptr);
        m_destroyFence(m_vulkanDevice->GetDevice(), m_inFlightFences[i], nullptr);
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

void ZenithVK::Graphics::Scene::computeDeltaDeviation() {
    m_lastTime = std::chrono::high_resolution_clock::now();
}

void ZenithVK::Graphics::Scene::drawScene() {
    // get free image to render
    // wait fences
    m_vulkanSwapchain->acquireNextImage(m_imageAvailableSemaphores[m_currentFrame], &m_inFlightFences[m_currentFrame],
                                        &m_swapChainImageIndex);

    // record secondary command buffers if necessary

    // clear secondary buffers of frame first to news ones
    m_secondaryBuffersPerFrame.clear();
    for (auto &[tag, object]: m_renderablesMap) {
        object->recordCommands(m_swapChainImageIndex);
        m_secondaryBuffersPerFrame.emplace_back(
                object->GetSecondaryCommandBuffer(m_swapChainImageIndex));
    }

    // if command buffer is already recorded this function simple returns through the flag 'recorded' this is only recorded when the command buffer is dirty
    m_commandBuffers->begin(m_swapChainImageIndex, m_secondaryBuffersPerFrame, m_vulkanSwapchain);
    m_commandBuffers->end(m_swapChainImageIndex);

    // get pre recorded command buffer to submit
    auto cmdFrame = m_commandBuffers->GetCommandBuffer(m_swapChainImageIndex);

    // submit the frame command buffer + secondary buffers of scene objects
    m_commandBuffers->submit(cmdFrame, m_imageAvailableSemaphores[m_currentFrame], m_renderFinishedSemaphores[m_currentFrame],
                             m_inFlightFences[m_currentFrame]);

    // present frame
    m_vulkanSwapchain->queuePresent(m_renderFinishedSemaphores[m_currentFrame], &m_swapChainImageIndex);

    // next frame
    m_currentFrame = (m_currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;

    // delta time deviation
    m_actualTime = std::chrono::high_resolution_clock::now();
    m_deltaTime = m_actualTime - m_lastTime;
    m_lastTime = m_actualTime;
}

void ZenithVK::Graphics::Scene::addObject(
        std::pair<std::string, std::unique_ptr<Renderable>> renderable) {
    m_renderablesMap[renderable.first] = (std::move(renderable.second));

}

ZenithVK::Graphics::Renderable *ZenithVK::Graphics::Scene::GetObject(std::string tag) {
    return m_renderablesMap[tag].get();
}

void ZenithVK::Graphics::Scene::update(float deltaTime, const std::function<void(float deltaTime,
                                                                                 Scene *)> &onUpdate) {
    // update scene consume buffers
    for (auto &[tag, object]: m_renderablesMap) {
        object->GetCameraBuffer()->updateCameraBuffer(m_deltaTime.count(), m_swapChainImageIndex,
                                                      {1.0f, 2.0f, 2.0f});

        object->GetTransformBuffer()->updateTransformBuffer(m_deltaTime.count(),
                                                            m_swapChainImageIndex,
                                                            object->GetTransform()->getModelMatrix());
    }

    onUpdate(deltaTime, this);
}

