#include "telemetry/jni_transport.h"

#include <android/log.h>

#include <algorithm>
#include <array>

#define ZENITH_DTO_PATH "com/mcdev/zenithengine/data/engine/"

namespace {
    using namespace ZenithVK;
    using namespace ZenithVK::Telemetry;

    constexpr const char* LOG_TAG = "ZenithVKTelemetry";

    struct ConstructorBinding {
        jclass clazz = nullptr;
        jmethodID constructor = nullptr;
    };

    struct DtoBindings {
        // Intentional process-lifetime global refs: these are application classes and the native
        // library lives at least as long as their class loader.
        bool ready = false;
        bool failed = false;
        ConstructorBinding engineTelemetry;
        ConstructorBinding metricDouble;
        ConstructorBinding scene;
        ConstructorBinding cumulative;
        ConstructorBinding timing;
        ConstructorBinding frame;
        ConstructorBinding surface;
        ConstructorBinding graphics;
        ConstructorBinding memory;
        ConstructorBinding extensions;
        ConstructorBinding validation;
        ConstructorBinding features;
        ConstructorBinding vulkan;
    };

    DtoBindings g_bindings;

    bool loadBinding(JNIEnv* env, const char* name, const char* constructorSignature,
                     ConstructorBinding& binding) {
        jclass local = env->FindClass(name);
        if (local == nullptr) return false;
        binding.clazz = static_cast<jclass>(env->NewGlobalRef(local));
        env->DeleteLocalRef(local);
        if (binding.clazz == nullptr) return false;
        binding.constructor = env->GetMethodID(binding.clazz, "<init>", constructorSignature);
        return binding.constructor != nullptr;
    }

    bool ensureBindings(JNIEnv* env) {
        if (g_bindings.ready) return true;
        if (g_bindings.failed) return false;

        const bool loaded =
                loadBinding(env, "com/mcdev/zenithengine/data/engine/EngineTelemetry",
                            "(IJIL" ZENITH_DTO_PATH "SceneTelemetry;L" ZENITH_DTO_PATH "CumulativeTelemetry;L"
                            ZENITH_DTO_PATH "TimingTelemetry;L" ZENITH_DTO_PATH "FrameTelemetry;L" ZENITH_DTO_PATH
                            "SurfaceTelemetry;L" ZENITH_DTO_PATH "GraphicsTelemetry;L" ZENITH_DTO_PATH
                            "MemoryTelemetry;L" ZENITH_DTO_PATH "VulkanTelemetry;)V",
                            g_bindings.engineTelemetry) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/TelemetryMetricDouble",
                            "(DZ)V", g_bindings.metricDouble) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/SceneTelemetry",
                            "(IIZZZ)V", g_bindings.scene) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/CumulativeTelemetry",
                            "(JJJJJJ)V", g_bindings.cumulative) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/TimingTelemetry",
                            "(L" ZENITH_DTO_PATH "TelemetryMetricDouble;L" ZENITH_DTO_PATH
                            "TelemetryMetricDouble;L" ZENITH_DTO_PATH "TelemetryMetricDouble;L" ZENITH_DTO_PATH
                            "TelemetryMetricDouble;L" ZENITH_DTO_PATH "TelemetryMetricDouble;)V",
                            g_bindings.timing) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/FrameTelemetry",
                            "(IIIIIIIIIIIDDDIZ)V", g_bindings.frame) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/SurfaceTelemetry",
                            "(IIIIIIIII)V", g_bindings.surface) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/GraphicsTelemetry",
                            "(IIIZZFIIZIIIZZFIII)V", g_bindings.graphics) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/MemoryTelemetry",
                            "(IJJ[J[J[I)V", g_bindings.memory) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/VulkanExtensionsTelemetry",
                            "(ZZZ)V", g_bindings.extensions) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/VulkanValidationTelemetry",
                            "(ZZZZZ)V", g_bindings.validation) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/VulkanFeaturesTelemetry",
                            "(IIIIIIII)V", g_bindings.features) &&
                loadBinding(env, "com/mcdev/zenithengine/data/engine/VulkanTelemetry",
                            "(IIIIIIFLjava/lang/String;L" ZENITH_DTO_PATH
                            "VulkanExtensionsTelemetry;L" ZENITH_DTO_PATH
                            "VulkanValidationTelemetry;L" ZENITH_DTO_PATH "VulkanFeaturesTelemetry;)V",
                            g_bindings.vulkan);

        if (!loaded) {
            g_bindings.failed = true;
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "Could not bind the Kotlin telemetry DTO classes");
            return false;
        }
        g_bindings.ready = true;
        return true;
    }

    jobject buildMetric(JNIEnv* env, const Metric<double>& metric) {
        return env->NewObject(g_bindings.metricDouble.clazz, g_bindings.metricDouble.constructor,
                              static_cast<jdouble>(metric.value),
                              static_cast<jboolean>(metric.available));
    }

    jobject buildScene(JNIEnv* env, const SceneInfo& scene) {
        return env->NewObject(g_bindings.scene.clazz, g_bindings.scene.constructor,
                              static_cast<jint>(scene.activeSceneId),
                              static_cast<jint>(scene.stressObjects),
                              static_cast<jboolean>(scene.stressDynamic),
                              static_cast<jboolean>(scene.stressChurn),
                              static_cast<jboolean>(scene.instancingRequested));
    }

    jobject buildCumulative(JNIEnv* env, const CumulativeCounters& counters) {
        return env->NewObject(g_bindings.cumulative.clazz, g_bindings.cumulative.constructor,
                              static_cast<jlong>(counters.presentedFrames),
                              static_cast<jlong>(counters.failedFrames),
                              static_cast<jlong>(counters.swapchainRecreations),
                              static_cast<jlong>(counters.sceneSwitches),
                              static_cast<jlong>(counters.sceneSwitchFailures),
                              static_cast<jlong>(counters.sceneSwitchRejections));
    }

    jobject buildTiming(JNIEnv* env, const TelemetrySnapshot& snapshot) {
        const jobject uptime = buildMetric(env, snapshot.uptimeSeconds);
        if (uptime == nullptr) return nullptr;
        const jobject fps = buildMetric(env, snapshot.fps);
        if (fps == nullptr) return nullptr;
        const jobject interval = buildMetric(env, snapshot.frameIntervalMs);
        if (interval == nullptr) return nullptr;
        const jobject average = buildMetric(env, snapshot.averageFrameIntervalMs);
        if (average == nullptr) return nullptr;
        const jobject gpu = buildMetric(env, snapshot.gpuFrameMs);
        if (gpu == nullptr) return nullptr;
        return env->NewObject(g_bindings.timing.clazz, g_bindings.timing.constructor,
                              uptime, fps, interval, average, gpu);
    }

    jobject buildFrame(JNIEnv* env, const FrameMetrics& frame) {
        return env->NewObject(g_bindings.frame.clazz, g_bindings.frame.constructor,
                              static_cast<jint>(frame.objects),
                              static_cast<jint>(frame.draws),
                              static_cast<jint>(frame.instances),
                              static_cast<jint>(frame.groups),
                              static_cast<jint>(frame.triangles),
                              static_cast<jint>(frame.descriptorBinds),
                              static_cast<jint>(frame.bufferBinds),
                              static_cast<jint>(frame.recordings),
                              static_cast<jint>(frame.uploads),
                              static_cast<jint>(frame.churnCreated),
                              static_cast<jint>(frame.churnRetired),
                              static_cast<jdouble>(frame.prepareMs),
                              static_cast<jdouble>(frame.uploadWaitMs),
                              static_cast<jdouble>(frame.recordMs),
                              static_cast<jint>(frame.topology),
                              static_cast<jboolean>(frame.cacheHit));
    }

    jobject buildSurface(JNIEnv* env, const SurfaceInfo& surface) {
        return env->NewObject(g_bindings.surface.clazz, g_bindings.surface.constructor,
                              static_cast<jint>(surface.format),
                              static_cast<jint>(surface.colorSpace),
                              static_cast<jint>(surface.extentWidth),
                              static_cast<jint>(surface.extentHeight),
                              static_cast<jint>(surface.displayWidth),
                              static_cast<jint>(surface.displayHeight),
                              static_cast<jint>(surface.preTransform),
                              static_cast<jint>(surface.compositeAlpha),
                              static_cast<jint>(surface.imageCount));
    }

    jobject buildGraphics(JNIEnv* env, const GraphicsSettings& settings) {
        return env->NewObject(g_bindings.graphics.clazz, g_bindings.graphics.constructor,
                              static_cast<jint>(settings.requestedPresentMode),
                              static_cast<jint>(settings.requestedSwapchainImages),
                              static_cast<jint>(settings.requestedMaxSamples),
                              static_cast<jboolean>(settings.requestedSampleShading),
                              static_cast<jboolean>(settings.requestedAnisotropicFiltering),
                              static_cast<jfloat>(settings.requestedMaxAnisotropy),
                              static_cast<jint>(settings.requestedFramesInFlight),
                              static_cast<jint>(settings.requestedMaxPresentsInFlight),
                              static_cast<jboolean>(settings.requestedInstancing),
                              static_cast<jint>(settings.presentMode),
                              static_cast<jint>(settings.swapchainImages),
                              static_cast<jint>(settings.samples),
                              static_cast<jboolean>(settings.sampleShading),
                              static_cast<jboolean>(settings.anisotropicFiltering),
                              static_cast<jfloat>(settings.maxAnisotropy),
                              static_cast<jint>(settings.framesInFlight),
                              static_cast<jint>(settings.maxPresentsInFlight),
                              static_cast<jint>(settings.pipelineTopology));
    }

    jobject buildMemory(JNIEnv* env, const MemoryInfo& memory) {
        const jint count = static_cast<jint>(
                std::min<u32>(memory.heapCount, static_cast<u32>(VK_MAX_MEMORY_HEAPS)));
        std::array<jlong, VK_MAX_MEMORY_HEAPS> usage{};
        std::array<jlong, VK_MAX_MEMORY_HEAPS> budget{};
        std::array<jint, VK_MAX_MEMORY_HEAPS> flags{};
        for (jint index = 0; index < count; ++index) {
            usage[static_cast<size_t>(index)] = static_cast<jlong>(memory.heapUsage[index]);
            budget[static_cast<size_t>(index)] = static_cast<jlong>(memory.heapBudget[index]);
            flags[static_cast<size_t>(index)] = static_cast<jint>(memory.heapFlags[index]);
        }

        jlongArray usageArray = env->NewLongArray(count);
        jlongArray budgetArray = env->NewLongArray(count);
        jintArray flagsArray = env->NewIntArray(count);
        if (usageArray == nullptr || budgetArray == nullptr || flagsArray == nullptr) {
            return nullptr;
        }
        if (count > 0) {
            env->SetLongArrayRegion(usageArray, 0, count, usage.data());
            env->SetLongArrayRegion(budgetArray, 0, count, budget.data());
            env->SetIntArrayRegion(flagsArray, 0, count, flags.data());
        }
        return env->NewObject(g_bindings.memory.clazz, g_bindings.memory.constructor,
                              count,
                              static_cast<jlong>(memory.totalUsage),
                              static_cast<jlong>(memory.totalBudget),
                              usageArray, budgetArray, flagsArray);
    }

    jobject buildExtensions(JNIEnv* env, const VulkanInfo& vulkan) {
        return env->NewObject(g_bindings.extensions.clazz, g_bindings.extensions.constructor,
                              static_cast<jboolean>(vulkan.surfaceMaintenanceKHR),
                              static_cast<jboolean>(vulkan.surfaceMaintenanceEXT),
                              static_cast<jboolean>(vulkan.properties2Extension));
    }

    jobject buildValidation(JNIEnv* env, const VulkanInfo& vulkan) {
        return env->NewObject(g_bindings.validation.clazz, g_bindings.validation.constructor,
                              static_cast<jboolean>(vulkan.validationRequested),
                              static_cast<jboolean>(vulkan.validationLayerAvailable),
                              static_cast<jboolean>(vulkan.validationLayerEnabled),
                              static_cast<jboolean>(vulkan.debugMessengerActive),
                              static_cast<jboolean>(vulkan.synchronizationValidationEnabled));
    }

    jobject buildFeatures(JNIEnv* env, const VulkanInfo& vulkan) {
        return env->NewObject(g_bindings.features.clazz, g_bindings.features.constructor,
                              static_cast<jint>(vulkan.timelineSemaphores),
                              static_cast<jint>(vulkan.presentWait),
                              static_cast<jint>(vulkan.presentFences),
                              static_cast<jint>(vulkan.memoryBudget),
                              static_cast<jint>(vulkan.synchronization2),
                              static_cast<jint>(vulkan.sampleRateShading),
                              static_cast<jint>(vulkan.samplerAnisotropy),
                              static_cast<jint>(vulkan.gpuTiming));
    }

    jstring buildDeviceName(JNIEnv* env, const VulkanInfo& vulkan) {
        std::array<char, VK_MAX_PHYSICAL_DEVICE_NAME_SIZE> sanitized{};
        size_t length = 0;
        while (length + 1 < sanitized.size() && vulkan.deviceName[length] != '\0') {
            const unsigned char value = static_cast<unsigned char>(vulkan.deviceName[length]);
            sanitized[length] = value >= 32 && value <= 126 ? static_cast<char>(value) : '?';
            ++length;
        }
        sanitized[length] = '\0';
        return env->NewStringUTF(sanitized.data());
    }

    jobject buildVulkan(JNIEnv* env, const VulkanInfo& vulkan) {
        const jobject extensions = buildExtensions(env, vulkan);
        if (extensions == nullptr) return nullptr;
        const jobject validation = buildValidation(env, vulkan);
        if (validation == nullptr) return nullptr;
        const jobject features = buildFeatures(env, vulkan);
        if (features == nullptr) return nullptr;
        const jstring deviceName = buildDeviceName(env, vulkan);
        if (deviceName == nullptr) return nullptr;
        return env->NewObject(g_bindings.vulkan.clazz, g_bindings.vulkan.constructor,
                              static_cast<jint>(vulkan.apiVersion),
                              static_cast<jint>(vulkan.deviceApiVersion),
                              static_cast<jint>(vulkan.vendorId),
                              static_cast<jint>(vulkan.deviceId),
                              static_cast<jint>(vulkan.deviceType),
                              static_cast<jint>(vulkan.timestampValidBits),
                              static_cast<jfloat>(vulkan.timestampPeriod),
                              deviceName, extensions, validation, features);
    }
}

jobject ZenithVK::Telemetry::Jni::BuildTelemetryDto(JNIEnv* env, const TelemetrySnapshot& snapshot) {
    if (env == nullptr || !ensureBindings(env)) return nullptr;

    const jobject scene = buildScene(env, snapshot.scene);
    const jobject cumulative = buildCumulative(env, snapshot.cumulative);
    const jobject timing = buildTiming(env, snapshot);
    if (scene == nullptr || cumulative == nullptr || timing == nullptr) return nullptr;

    jobject frame = nullptr;
    if (snapshot.frame.available) {
        frame = buildFrame(env, snapshot.frame.value);
        if (frame == nullptr) return nullptr;
    }

    jobject surface = nullptr;
    if (snapshot.surface.available) {
        surface = buildSurface(env, snapshot.surface.value);
        if (surface == nullptr) return nullptr;
    }

    jobject graphics = nullptr;
    if (snapshot.graphics.available) {
        graphics = buildGraphics(env, snapshot.graphics.value);
        if (graphics == nullptr) return nullptr;
    }

    jobject memory = nullptr;
    if (snapshot.memory.available) {
        memory = buildMemory(env, snapshot.memory.value);
        if (memory == nullptr) return nullptr;
    }

    jobject vulkan = nullptr;
    if (snapshot.vulkan.available) {
        vulkan = buildVulkan(env, snapshot.vulkan.value);
        if (vulkan == nullptr) return nullptr;
    }

    return env->NewObject(g_bindings.engineTelemetry.clazz, g_bindings.engineTelemetry.constructor,
                          static_cast<jint>(snapshot.schemaVersion),
                          static_cast<jlong>(snapshot.sequence),
                          static_cast<jint>(snapshot.lifecycle),
                          scene, cumulative, timing, frame, surface, graphics, memory, vulkan);
}
