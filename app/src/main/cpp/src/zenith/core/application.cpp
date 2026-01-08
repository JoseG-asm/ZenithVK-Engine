#include "application.h"

#include "graphics/renderer.h"

std::unique_ptr<ZenithVK::Graphics::Renderer> g_renderer;

ZenithVK::Core::Application::Application(ANativeWindow *androidWindow) : m_androidNativeWindow(androidWindow) {
}

void ZenithVK::Core::Application::onInitRenderer() {
    g_renderer = std::make_unique<Graphics::Renderer>(m_androidNativeWindow);
}

void ZenithVK::Core::Application::onMainLoop() {
    g_renderer->renderer();
}

void ZenithVK::Core::Application::onCleanup() {
    // destroy renderer
    g_renderer.reset();
}

