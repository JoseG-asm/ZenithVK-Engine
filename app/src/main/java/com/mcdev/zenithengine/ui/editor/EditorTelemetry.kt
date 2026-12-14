package com.mcdev.zenithengine.ui.editor

/** Telemetry the UI can read today. Everything else renders as N/A until a native transport exists. */
object EditorTelemetry {
    const val NA = "N/A"

    fun sceneName(id: Int): String = when (id) {
        0 -> "Scene 1"
        1 -> "Stress Scene"
        else -> "Unknown"
    }

    fun fps(value: Float?): String = value?.takeIf { it > 0f }?.let { String.format("%.1f", it) } ?: NA

    fun frameTime(value: Float?): String =
        value?.takeIf { it > 0f }?.let { String.format("%.2f ms", it * 1000f) } ?: NA
}
