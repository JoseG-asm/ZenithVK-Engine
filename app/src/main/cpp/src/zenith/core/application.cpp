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

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_engine_core_vulkan_EngineVulkanRendererSurface_updateCameraPositon(JNIEnv *env, jobject thiz, jfloat x, jfloat y, jfloat z) {
    glm::vec3 pos{x, y, z};
    g_renderer->setCameraPosition(pos);
}
