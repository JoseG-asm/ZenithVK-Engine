package com.mcdev.zenithengine.viewmodel

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import androidx.lifecycle.viewmodel.initializer
import androidx.lifecycle.viewmodel.viewModelFactory
import com.mcdev.zenithengine.data.engine.EngineBridge
import com.mcdev.zenithengine.ui.editor.EditorAction
import com.mcdev.zenithengine.ui.editor.EditorUiState
import com.mcdev.zenithengine.data.engine.EngineRepository
import com.mcdev.zenithengine.data.engine.EngineSnapshot
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import java.util.concurrent.atomic.AtomicReference

/**
 * Single source of truth for the editor. Structural intents are reduced here; engine telemetry is a
 * separate flow combined on demand.
 *
 * The ViewModel survives configuration changes, so it never holds an Activity through the bridge.
 * [attach] installs the bridge owned by the current Activity and [detach] drops it; the repository reads
 * it through an atomic provider. `WhileSubscribed` stops polling when the screen stops observing, so an
 * idle or backgrounded editor does not call into JNI.
 */
class EditorViewModel : ViewModel() {

    private val bridge = AtomicReference<EngineBridge?>(null)
    private val repository = EngineRepository(bridgeProvider = { bridge.get() })

    private val structural = MutableStateFlow(EditorUiState())

    private val telemetry: StateFlow<EngineSnapshot> = repository.snapshots().stateIn(
        scope = viewModelScope,
        started = SharingStarted.WhileSubscribed(TELEMETRY_STOP_TIMEOUT_MS),
        initialValue = EngineSnapshot(),
    )

    val state: StateFlow<EditorUiState> = combine(structural, telemetry) { current, snapshot ->
        current.copy(
            activeScene = snapshot.activeScene,
            fps = snapshot.fps,
            frameTime = snapshot.frameTime,
            telemetry = snapshot.telemetry,
            engineAvailable = snapshot.available,
        )
    }.stateIn(
        scope = viewModelScope,
        started = SharingStarted.WhileSubscribed(TELEMETRY_STOP_TIMEOUT_MS),
        initialValue = EditorUiState(),
    )

    /** Installs the bridge of the current Activity. Called from `onCreate`. */
    fun attach(engineBridge: EngineBridge) {
        bridge.set(engineBridge)
    }

    /** Drops the bridge before the Activity is destroyed so no lambda outlives its owner. */
    fun detach() {
        bridge.set(null)
    }

    fun onAction(action: EditorAction) {
        when (action) {
            is EditorAction.RequestScene -> repository.requestScene(action.sceneId)

            EditorAction.ToggleHierarchy -> update { it.copy(showHierarchy = !it.showHierarchy) }
            EditorAction.ToggleInspector -> update { it.copy(showInspector = !it.showInspector) }
            EditorAction.ToggleDiagnostics -> update { it.copy(showDiagnostics = !it.showDiagnostics) }
            EditorAction.ToggleStatusBar -> update { it.copy(showStatusBar = !it.showStatusBar) }

            EditorAction.ToggleHierarchyCollapsed ->
                update { it.copy(hierarchyCollapsed = !it.hierarchyCollapsed) }

            EditorAction.ToggleInspectorCollapsed ->
                update { it.copy(inspectorCollapsed = !it.inspectorCollapsed) }

            EditorAction.ToggleDiagnosticsCollapsed ->
                update { it.copy(diagnosticsCollapsed = !it.diagnosticsCollapsed) }

            EditorAction.ToggleSettings -> update { it.copy(settingsVisible = !it.settingsVisible) }

            EditorAction.ResetLayout -> update {
                it.copy(
                    showHierarchy = true,
                    showInspector = true,
                    showDiagnostics = true,
                    showStatusBar = true,
                    hierarchyCollapsed = false,
                    inspectorCollapsed = false,
                    diagnosticsCollapsed = false,
                    layoutRevision = it.layoutRevision + 1,
                )
            }
        }
    }

    private fun update(reducer: (EditorUiState) -> EditorUiState) {
        structural.update(reducer)
    }

    companion object {
        /** Telemetry stops when no composition observes the state, with a short grace period. */
        const val TELEMETRY_STOP_TIMEOUT_MS = 5_000L

        fun factory() = viewModelFactory {
            initializer { EditorViewModel() }
        }
    }
}
