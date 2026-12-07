#include "application.h"

#include "graphics/renderer.h"

ZenithVK::Core::Application::Application(ANativeWindow* androidWindow, const std::string& assetDirectory)
        : m_androidNativeWindow(androidWindow), m_assetDirectory(assetDirectory) {
}

ZenithVK::Core::Application::~Application() = default;

void ZenithVK::Core::Application::onInitRenderer() {
    m_renderer.reset();
    m_renderer = std::make_unique<Graphics::Renderer>(m_androidNativeWindow, m_assetDirectory);
}

void ZenithVK::Core::Application::onMainLoop() {
    m_renderer->renderer();
}

void ZenithVK::Core::Application::onCleanup() {
    // destroy renderer
    m_renderer.reset();
}

