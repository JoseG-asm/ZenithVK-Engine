package com.mcdev.zenithengine.ui.editor

/** Every user intent the editor accepts. The ViewModel is the only reducer for these events. */
sealed interface EditorAction {
    data class RequestScene(val sceneId: Int) : EditorAction

    data object ToggleHierarchy : EditorAction
    data object ToggleInspector : EditorAction
    data object ToggleDiagnostics : EditorAction
    data object ToggleStatusBar : EditorAction

    data object ToggleHierarchyCollapsed : EditorAction
    data object ToggleInspectorCollapsed : EditorAction
    data object ToggleDiagnosticsCollapsed : EditorAction

    data object ToggleSettings : EditorAction
    data object ResetLayout : EditorAction
}
