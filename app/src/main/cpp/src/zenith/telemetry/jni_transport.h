#pragma once

#include <jni.h>

#include "telemetry/telemetry_types.h"

namespace ZenithVK::Telemetry::Jni {
    /**
     * Builds the immutable Kotlin DTO from a snapshot that the caller already copied out of the
     * publisher. No renderer or Vulkan state is touched here.
     */
    jobject BuildTelemetryDto(JNIEnv* env, const TelemetrySnapshot& snapshot);
}
