package com.mcdev.zenithengine.ui.editor

import com.mcdev.zenithengine.data.engine.EngineTelemetry
import com.mcdev.zenithengine.data.engine.SceneIds

/**
 * Structural editor state plus the latest telemetry sample. Layout widths and drag previews stay in
 * the composable because they depend on constraints; everything that survives recomposition and
 * process-level recreation is reduced here.
 */
data class EditorUiState(
    val activeScene: Int = SceneIds.SCENE_1,
    val fps: Float = 0f,
    val frameTime: Float = 0f,
    val telemetry: EngineTelemetry? = null,
    val engineAvailable: Boolean = true,
    val showHierarchy: Boolean = true,
    val showInspector: Boolean = true,
    val showDiagnostics: Boolean = true,
    val showStatusBar: Boolean = true,
    val hierarchyCollapsed: Boolean = false,
    val inspectorCollapsed: Boolean = false,
    val diagnosticsCollapsed: Boolean = false,
    val settingsVisible: Boolean = false,
    /** Incremented by Reset Layout so the composable can restore the constraint-derived widths. */
    val layoutRevision: Int = 0,
) {
    val stress: Boolean get() = activeScene == SceneIds.STRESS_SCENE
}
