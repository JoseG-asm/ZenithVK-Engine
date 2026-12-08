#include "core/engine.h"

// project includes
#include "core/application.h"
#include "core/log.h"

ZenithVK::Core::Engine::Engine(ANativeWindow* androidWindow, const std::string& assetDirectory,
                               const Graphics::RendererConfig& config) {
    m_applicationInstance = std::make_unique<Application>(androidWindow, assetDirectory, config);
}

void ZenithVK::Core::Engine::run() {
    m_applicationInstance->onInitRenderer();
    m_applicationInstance->onMainLoop();
}

ZenithVK::Core::Engine::~Engine() {
    // here cleanup engine resources
    m_applicationInstance->onCleanup();
}
