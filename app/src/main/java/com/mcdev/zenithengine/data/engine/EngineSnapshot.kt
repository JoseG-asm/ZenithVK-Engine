package com.mcdev.zenithengine.data.engine

/**
 * Immutable view of what the native renderer last reported. Telemetry only; structural editor state
 * lives in the ViewModel and never depends on the engine being alive.
 *
 * [telemetry] is null when the native engine is not available; availability is explicit and no stale
 * sample is retained after teardown. The legacy scalar properties are derived from the consolidated
 * snapshot to keep the current editor surface compatible.
 */
data class EngineSnapshot(
    val telemetry: EngineTelemetry? = null,
    val available: Boolean = true,
) {
    val activeScene: Int get() = telemetry?.scene?.activeSceneId ?: SceneIds.SCENE_1

    /** Last accepted presentation interval, matching the previous native FPS getter. */
    val fps: Float
        get() {
            val interval = telemetry?.timing?.frameIntervalMs ?: return 0f
            if (!interval.available || interval.value <= 0.0) return 0f
            return (1000.0 / interval.value).toFloat()
        }

    /** Last accepted presentation interval in seconds, for the existing millisecond formatter. */
    val frameTime: Float
        get() {
            val interval = telemetry?.timing?.frameIntervalMs ?: return 0f
            if (!interval.available || interval.value <= 0.0) return 0f
            return (interval.value / 1000.0).toFloat()
        }
}

/** Stable scene identifiers shared with the native scene manager. */
object SceneIds {
    const val SCENE_1 = 0
    const val STRESS_SCENE = 1

    fun isValid(sceneId: Int): Boolean = sceneId == SCENE_1 || sceneId == STRESS_SCENE
}
