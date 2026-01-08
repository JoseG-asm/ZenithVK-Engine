#include "core/engine.h"
#include "core/log.h"

// zenith backend renderer main
using namespace ZenithVK::Core;

Engine *g_engineInstance;
ANativeWindow *g_windowInstance = nullptr;

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_onSurfaceChanged(JNIEnv *env,
                                                                                 jobject thiz,
                                                                                 jobject sfc,
                                                                                 jint format,
                                                                                 jint width,
                                                                                 jint height) {

    auto pair = std::make_pair(width, height);

    if (g_windowInstance != nullptr) {
        g_engineInstance = new ZenithVK::Core::Engine(g_windowInstance);
        g_engineInstance->run();
    }
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_onSurfaceCreated(JNIEnv *env, jobject thiz, jobject sfc) {
    g_windowInstance = ANativeWindow_fromSurface(env, sfc);
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_onSurfaceDestroyed(JNIEnv *env, jobject thiz, jobject sfc) {
    delete g_engineInstance;
}
