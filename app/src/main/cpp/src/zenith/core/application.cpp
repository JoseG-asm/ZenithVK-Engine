#include "application.h"

#include "graphics/renderer.h"

ZenithVK::Core::Application::Application(ANativeWindow* androidWindow, const std::string& assetDirectory,
                                         const Graphics::RendererConfig& config)
        : m_androidNativeWindow(androidWindow), m_assetDirectory(assetDirectory), m_config(config) {
}

ZenithVK::Core::Application::~Application() = default;

void ZenithVK::Core::Application::onInitRenderer() {
    m_renderer.reset();
    m_renderer = std::make_unique<Graphics::Renderer>(m_androidNativeWindow, m_assetDirectory, m_config);
}

void ZenithVK::Core::Application::onMainLoop() {
    m_renderer->renderer();
}

void ZenithVK::Core::Application::onCleanup() {
    // destroy renderer
    m_renderer.reset();
}

