#include "core/engine.h"
#include "core/log.h"

using namespace ZenithVK::Core;

Engine *g_engineInstance;
ANativeWindow *g_windowInstance = nullptr;

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_engine_core_vulkan_EngineVulkanRendererSurface_onSurfaceChanged(JNIEnv *env, jobject thiz, jint width,
                                                        jint height, jint format, jobject sfc) {

}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_engine_core_vulkan_EngineVulkanRendererSurface_onSurfaceCreated(JNIEnv *env, jobject thiz, jobject sfc) {
    g_windowInstance = ANativeWindow_fromSurface(env, sfc);
    if (g_windowInstance != nullptr) {
        g_engineInstance = new ZenithVK::Core::Engine(g_windowInstance);
    }

    g_engineInstance->run();
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_engine_core_vulkan_EngineVulkanRendererSurface_onSurfaceDestroyed(JNIEnv *env, jobject thiz, jobject sfc) {
    delete g_engineInstance;
}