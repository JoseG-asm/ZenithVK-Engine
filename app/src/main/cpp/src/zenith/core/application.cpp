#include "application.h"

#include "graphics/renderer.h"

ZenithVK::Core::Application::Application(ANativeWindow* androidWindow, const std::string& assetDirectory,
                                         const Graphics::EngineConfig& config)
        : m_androidNativeWindow(androidWindow), m_assetDirectory(assetDirectory), m_config(config) {
}

ZenithVK::Core::Application::~Application() = default;

void ZenithVK::Core::Application::onInitRenderer() {
    m_renderer.reset();
    m_renderer = std::make_unique<Graphics::Renderer>(m_androidNativeWindow, m_assetDirectory, m_config);
}

void ZenithVK::Core::Application::requestSurfaceResize(int width, int height) {
    if (m_renderer != nullptr) m_renderer->requestSurfaceResize(width, height);
}

u32 ZenithVK::Core::Application::getActiveScene() const {
    return m_renderer != nullptr ? m_renderer->getActiveScene() : 0u;
}

ZenithVK::Telemetry::TelemetrySnapshot ZenithVK::Core::Application::getTelemetrySnapshot() const {
    return m_renderer != nullptr
            ? m_renderer->GetTelemetrySnapshot() : Telemetry::TelemetrySnapshot{};
}

void ZenithVK::Core::Application::onMainLoop() {
    m_renderer->renderer();
}

void ZenithVK::Core::Application::onSticks(float leftX, float leftY, float rightX, float rightY) {
    if (m_renderer != nullptr) m_renderer->onSticks(leftX, leftY, rightX, rightY);
}

void ZenithVK::Core::Application::resetSticks() {
    if (m_renderer != nullptr) m_renderer->resetSticks();
}

void ZenithVK::Core::Application::requestScene(u32 sceneId) {
    if (m_renderer != nullptr) m_renderer->requestScene(sceneId);
}void ZenithVK::Core::Application::onCleanup() {
    // destroy renderer
    m_renderer.reset();
}

