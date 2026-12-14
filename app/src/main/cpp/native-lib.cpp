#include "core/engine.h"
#include "graphics/util.h"
#include "telemetry/jni_transport.h"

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

    if (width <= 0 || height <= 0) {
        return;
    }
    if (g_engine) {
        // Extent changed while the surface lives: keep the engine, its scene and its camera. The render
        // thread rebuilds the swapchain-dependent resources at a frame boundary.
        g_engine->requestSurfaceResize(width, height);
        return;
    }

    try {
        const char* chars = env->GetStringUTFChars(filesDirectory, nullptr);
        if (!chars) return;
        const auto release = [&](const char* value) { env->ReleaseStringUTFChars(filesDirectory, value); };
        const std::unique_ptr<const char, decltype(release)> directory(chars, release);
        ZenithVK::Graphics::EngineConfig config;
        // Global renderer preferences: automatic swapchain depth unless an experiment overrides it,
        // MAILBOX with FIFO fallback, MSAA, sample shading, anisotropy, instancing and pacing. The
        // experimental 8/2 baseline sets swapchainImages = 8 explicitly; it is not an engine default.
        config.renderer.requested.swapchainImages = 8;
        config.renderer.requested.instancing = true;
        config.renderer.requested.maxFramesInFlight = 2;
        config.renderer.requested.presentMode = ZenithVK::Graphics::RendererConfig::PresentMode::Mailbox;
        config.renderer.requested.maxSamples = 1;
        config.renderer.requested.sampleShading = false;
        config.renderer.requested.anisotropicFiltering = false;
        config.renderer.requested.maxAnisotropy = 0;
        config.renderer.validate();
        // Global camera configuration: shared by every scene and never derived from scene parameters.
        config.camera.moveSpeed = 4.0f;
        config.camera.lookSpeed = 1.6f;
        config.camera.deadzone = 0.15f;
        config.camera.sensitivity = 1.0f;
        config.camera.nearPlane = 0.1f;
        config.camera.farPlane = 1000.0f;
        // Stress preset: kept intact while Scene 1 is active and used when the runner switches back.
        config.stressScene.objectCount = 1000;
        config.stressScene.dynamic = true;
        config.stressScene.churn = true;

        config.initialScene = ZenithVK::Graphics::SceneId::Stress;
        auto engine = std::make_unique<Engine>(g_window.get(), directory.get(), config);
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

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_handleSticks(
        JNIEnv *env, jobject thiz, jfloat leftX, jfloat leftY, jfloat rightX, jfloat rightY) {
    // Runs on the Android input thread; the renderer stores the offsets behind CameraInput's mutex.
    if (g_engine) {
        g_engine->onSticks(static_cast<float>(leftX), static_cast<float>(leftY),
                           static_cast<float>(rightX), static_cast<float>(rightY));
    }
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_switchScene(JNIEnv *env, jobject thiz,
                                                                           jint sceneId) {
    // Any thread: the renderer only stores the request and applies it at a frame boundary.
    if (g_engine) g_engine->requestScene(static_cast<u32>(sceneId));
}

extern "C"
JNIEXPORT jobject JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_getTelemetry(JNIEnv *env,
                                                                              jobject thiz) {
    // The publisher lock and the snapshot copy finish before any JNI object is built. No renderer or
    // Vulkan state is read from this thread.
    if (!g_engine) return nullptr;
    const auto snapshot = g_engine->getTelemetrySnapshot();
    return ZenithVK::Telemetry::Jni::BuildTelemetryDto(env, snapshot);
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_handleSticksReset(JNIEnv *env,
                                                                                  jobject thiz) {
    // Cancel, pause and focus loss must not leave a stick latched at its last deflection.
    if (g_engine) g_engine->resetSticks();
}
