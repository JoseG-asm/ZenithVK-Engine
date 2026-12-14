package com.mcdev.zenithengine.data.engine

/**
 * Immutable view of what the native renderer last reported. Telemetry only; structural editor state
 * lives in the ViewModel and never depends on the engine being alive.
 */
data class EngineSnapshot(
    val activeScene: Int = SceneIds.SCENE_1,
    val fps: Float = 0f,
    val frameTime: Float = 0f,
    val available: Boolean = true,
)

/** Stable scene identifiers shared with the native scene manager. */
object SceneIds {
    const val SCENE_1 = 0
    const val STRESS_SCENE = 1

    fun isValid(sceneId: Int): Boolean = sceneId == SCENE_1 || sceneId == STRESS_SCENE
}
