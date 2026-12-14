#include "core/engine.h"

// project includes
#include "core/application.h"
#include "core/log.h"

ZenithVK::Core::Engine::Engine(ANativeWindow* androidWindow, const std::string& assetDirectory,
                               const Graphics::EngineConfig& config) {
    m_applicationInstance = std::make_unique<Application>(androidWindow, assetDirectory, config);
}

void ZenithVK::Core::Engine::run() {
    m_applicationInstance->onInitRenderer();
    m_applicationInstance->onMainLoop();
}

void ZenithVK::Core::Engine::onSticks(float leftX, float leftY, float rightX, float rightY) {
    m_applicationInstance->onSticks(leftX, leftY, rightX, rightY);
}

void ZenithVK::Core::Engine::resetSticks() {
    m_applicationInstance->resetSticks();
}

void ZenithVK::Core::Engine::requestScene(u32 sceneId) {
    m_applicationInstance->requestScene(sceneId);
}

void ZenithVK::Core::Engine::requestSurfaceResize(int width, int height) {
    m_applicationInstance->requestSurfaceResize(width, height);
}

ZenithVK::Telemetry::TelemetrySnapshot ZenithVK::Core::Engine::getTelemetrySnapshot() const {
    return m_applicationInstance != nullptr
            ? m_applicationInstance->getTelemetrySnapshot() : Telemetry::TelemetrySnapshot{};
}

u32 ZenithVK::Core::Engine::getActiveScene() const {
    return m_applicationInstance->getActiveScene();
}ZenithVK::Core::Engine::~Engine() {
    // here cleanup engine resources
    m_applicationInstance->onCleanup();
}
