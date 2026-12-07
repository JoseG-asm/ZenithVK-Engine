#include "core/engine.h"
#include "graphics/util.h"

#include <exception>
#include <memory>

namespace {
    using ZenithVK::Core::Engine;
    using ZenithVK::Graphics::Util;
    using NativeWindow = std::unique_ptr<ANativeWindow, decltype(&ANativeWindow_release)>;

    // Only the synchronous SurfaceHolder callbacks access this state.
    NativeWindow g_window{nullptr, ANativeWindow_release};
    std::unique_ptr<Engine> g_engine;
    jobject g_surface = nullptr;

    bool isCurrentSurface(JNIEnv* env, jobject surface) {
        return g_surface && env->IsSameObject(g_surface, surface) == JNI_TRUE;
    }

    void releaseSurface(JNIEnv* env) {
        g_engine.reset();
        g_window.reset();
        if (g_surface) {
            env->DeleteGlobalRef(g_surface);
            g_surface = nullptr;
        }
    }
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_onSurfaceChanged(JNIEnv *env,
                                                                                 jobject thiz,
                                                                                 jobject sfc,
                                                                                 jint format,
                                                                                 jint width,
                                                                                 jint height,
                                                                                 jstring filesDirectory) {

    if (!isCurrentSurface(env, sfc)) {
        return;
    }

    g_engine.reset();
    if (width <= 0 || height <= 0) {
        return;
    }

    try {
        const char* chars = env->GetStringUTFChars(filesDirectory, nullptr);
        if (!chars) return;
        const auto release = [&](const char* value) { env->ReleaseStringUTFChars(filesDirectory, value); };
        const std::unique_ptr<const char, decltype(release)> directory(chars, release);
        auto engine = std::make_unique<Engine>(g_window.get(), directory.get());
        engine->run();
        g_engine = std::move(engine);
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Renderer startup failed: %s", error.what());
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Renderer startup failed: unknown exception");
    }
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_onSurfaceCreated(JNIEnv *env, jobject thiz, jobject sfc) {
    if (isCurrentSurface(env, sfc)) {
        return;
    }

    NativeWindow window{ANativeWindow_fromSurface(env, sfc), ANativeWindow_release};
    if (!window) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Could not acquire the Android native window");
        return;
    }

    jobject surface = env->NewGlobalRef(sfc);
    if (!surface) {
        return;
    }

    releaseSurface(env);
    g_window = std::move(window);
    g_surface = surface;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_onSurfaceDestroyed(JNIEnv *env, jobject thiz, jobject sfc) {
    if (isCurrentSurface(env, sfc)) {
        releaseSurface(env);
    }
}
