package com.mcdev.zenithengine.data.engine

/**
 * Explicit bridge between the editor UI and the Activity-owned JNI surface.
 *
 * The bridge never holds the Activity: it only receives lambdas that the Activity owns and can
 * invalidate. Every call is guarded, so a request racing with teardown degrades to "no engine"
 * instead of throwing into the UI thread. JNI symbols stay declared on the Activity.
 *
 * Lifetime contract (the guard is defensive only, not the safety mechanism):
 * - All JNI entry points are main-thread serialized: surface callbacks and ViewModel polling both run
 *   on the main looper, and `native-lib.cpp` only touches `g_engine` from those callbacks. No JNI call
 *   can overlap the engine destruction in `onSurfaceDestroyed`.
 * - On teardown the owner first sets `available()` to false, which the bridge checks before every call,
 *   and only then destroys the renderer.
 * - `collectAsStateWithLifecycle` stops collection below STARTED, so `WhileSubscribed` cancels polling
 *   shortly after the Activity stops being visible; the ViewModel itself never retains this bridge
 *   across an Activity recreation because the owner calls `detach`.
 */
class EngineBridge(
    private val telemetryProvider: () -> EngineTelemetry?,
    private val sceneRequest: (Int) -> Unit,
    private val available: () -> Boolean = { true },
) {
    fun snapshot(): EngineSnapshot {
        if (!available()) return EngineSnapshot(available = false)
        return try {
            // One consolidated JNI read per collection cycle; no per-field native calls.
            val telemetry = telemetryProvider()
            if (telemetry == null) {
                EngineSnapshot(available = false)
            } else {
                EngineSnapshot(telemetry = telemetry, available = true)
            }
        } catch (_: Throwable) {
            // A surface teardown can invalidate the native engine between the check and the call.
            EngineSnapshot(available = false)
        }
    }

    fun requestScene(sceneId: Int) {
        if (!SceneIds.isValid(sceneId) || !available()) return
        try {
            sceneRequest(sceneId)
        } catch (_: Throwable) {
            // The renderer owns rejection and reports it in the native log; the UI stays responsive.
        }
    }
}
