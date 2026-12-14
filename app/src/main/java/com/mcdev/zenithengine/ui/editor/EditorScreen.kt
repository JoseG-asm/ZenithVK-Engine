package com.mcdev.zenithengine.ui.editor

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.mcdev.zenithengine.viewmodel.EditorViewModel
import com.mcdev.zenithengine.ui.editor.components.DiagnosticsPanel
import com.mcdev.zenithengine.ui.editor.components.EditorStatusBar
import com.mcdev.zenithengine.ui.editor.components.HierarchyPanel
import com.mcdev.zenithengine.ui.editor.components.InspectorPanel
import com.mcdev.zenithengine.ui.editor.components.PanelDivider
import com.mcdev.zenithengine.ui.editor.components.SettingsStrip
import com.mcdev.zenithengine.ui.editor.components.TopToolbar
import com.mcdev.zenithengine.ui.editor.components.ViewportPanel
import com.mcdev.zenithengine.ui.theme.EditorTokens
import androidx.compose.foundation.gestures.Orientation

private val ViewportMinWidth = 320.dp
private val ViewportMinHeight = 160.dp
private val SidePanelMin = 170.dp
private val SidePanelMax = 300.dp
private val DiagnosticsMin = 120.dp
// Fits the tab strip and one full card row; shorter panels scroll instead of clipping.
private val DiagnosticsPreferred = 150.dp

/**
 * Composition root of the editor. It observes [EditorViewModel.state] and forwards user intent through
 * [EditorAction]; panel sizes and drag previews stay local because they depend on constraints resolved
 * here. Polling is owned by the ViewModel and stops when this composable leaves composition.
 */
@Composable
fun EditorScreen(
    viewModel: EditorViewModel,
    viewport: @Composable () -> Unit,
    debugBuild: Boolean,
) {
    val state by viewModel.state.collectAsStateWithLifecycle()
    val dispatch = viewModel::onAction

    var leftWidth by remember { mutableStateOf(SidePanelMin) }
    var rightWidth by remember { mutableStateOf(SidePanelMin) }
    var diagnosticsHeight by remember { mutableStateOf(DiagnosticsMin) }
    // Drag previews: the committed size only changes on release, because a live width change resizes the
    // SurfaceView and the native side rebuilds its swapchain resources on surfaceChanged.
    var leftDragging by remember { mutableStateOf(false) }
    var leftPreview by remember { mutableStateOf(0.dp) }
    var rightDragging by remember { mutableStateOf(false) }
    var rightPreview by remember { mutableStateOf(0.dp) }
    var diagnosticsDragging by remember { mutableStateOf(false) }
    var diagnosticsPreview by remember { mutableStateOf(0.dp) }

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(EditorTokens.Background)
            .windowInsetsPadding(WindowInsets.safeDrawing),
    ) {
        val availableWidth = maxWidth
        val availableHeight = maxHeight
        val density = LocalDensity.current
        val maxPanelWidth = (availableWidth - ViewportMinWidth - EditorTokens.Divider * 2)
            .coerceAtLeast(SidePanelMin)
        val initialLeft = (availableWidth * 0.18f).coerceIn(SidePanelMin, SidePanelMax)
        val initialRight = (availableWidth * 0.20f).coerceIn(SidePanelMin, SidePanelMax)
        val initialDiagnostics = DiagnosticsPreferred.coerceIn(
            DiagnosticsMin,
            (availableHeight * 0.45f).coerceAtLeast(DiagnosticsMin),
        )

        LaunchedEffect(state.layoutRevision, availableWidth, availableHeight) {
            leftWidth = initialLeft
            rightWidth = initialRight
            diagnosticsHeight = initialDiagnostics
        }

        fun clampLeft(value: Dp): Dp {
            val rightVisibleWidth = if (state.showInspector) rightWidth else 0.dp
            val limit = (availableWidth - ViewportMinWidth - rightVisibleWidth - EditorTokens.Divider * 2)
                .coerceAtLeast(SidePanelMin)
            return value.coerceIn(SidePanelMin, limit.coerceAtMost(maxPanelWidth))
        }

        fun clampRight(value: Dp): Dp {
            val leftVisibleWidth = if (state.showHierarchy) leftWidth else 0.dp
            val limit = (availableWidth - ViewportMinWidth - leftVisibleWidth - EditorTokens.Divider * 2)
                .coerceAtLeast(SidePanelMin)
            return value.coerceIn(SidePanelMin, limit.coerceAtMost(maxPanelWidth))
        }

        fun clampDiagnostics(value: Dp): Dp {
            val maxAllowed = (availableHeight - 44.dp - ViewportMinHeight -
                (if (state.showStatusBar) 22.dp else 0.dp)).coerceAtLeast(DiagnosticsMin)
            return value.coerceIn(DiagnosticsMin, maxAllowed)
        }

        Column(modifier = Modifier.fillMaxSize()) {
            TopToolbar(
                activeScene = state.activeScene,
                fps = state.fps,
                debugBuild = debugBuild,
                showLeft = state.showHierarchy,
                showRight = state.showInspector,
                showDiagnostics = state.showDiagnostics,
                showStatus = state.showStatusBar,
                onSceneRequest = { sceneId -> dispatch(EditorAction.RequestScene(sceneId)) },
                onToggleLeft = { dispatch(EditorAction.ToggleHierarchy) },
                onToggleRight = { dispatch(EditorAction.ToggleInspector) },
                onToggleDiagnostics = { dispatch(EditorAction.ToggleDiagnostics) },
                onToggleStatus = { dispatch(EditorAction.ToggleStatusBar) },
                onResetLayout = { dispatch(EditorAction.ResetLayout) },
                onSettings = { dispatch(EditorAction.ToggleSettings) },
            )
            if (state.settingsVisible) {
                SettingsStrip(onClose = { dispatch(EditorAction.ToggleSettings) })
            }
            Row(modifier = Modifier.weight(1f).fillMaxWidth().padding(horizontal = 6.dp)) {
                if (state.showHierarchy) {
                    HierarchyPanel(
                        modifier = Modifier
                            .width(if (state.hierarchyCollapsed) 48.dp else leftWidth)
                            .fillMaxHeight(),
                        collapsed = state.hierarchyCollapsed,
                        onToggleCollapsed = { dispatch(EditorAction.ToggleHierarchyCollapsed) },
                        stress = state.stress,
                        pendingWidth = if (leftDragging) leftPreview else null,
                    )
                    PanelDivider(
                        orientation = Orientation.Horizontal,
                        onStart = {
                            leftPreview = leftWidth
                            leftDragging = true
                        },
                        onDelta = { delta ->
                            leftPreview = clampLeft(leftPreview + with(density) { delta.toDp() })
                        },
                        onStop = {
                            leftWidth = leftPreview
                            leftDragging = false
                        },
                    )
                }
                ViewportPanel(
                    modifier = Modifier.weight(1f).fillMaxHeight(),
                    viewport = viewport,
                )
                if (state.showInspector) {
                    PanelDivider(
                        orientation = Orientation.Horizontal,
                        onStart = {
                            rightPreview = rightWidth
                            rightDragging = true
                        },
                        onDelta = { delta ->
                            rightPreview = clampRight(rightPreview - with(density) { delta.toDp() })
                        },
                        onStop = {
                            rightWidth = rightPreview
                            rightDragging = false
                        },
                    )
                    InspectorPanel(
                        modifier = Modifier
                            .width(if (state.inspectorCollapsed) 48.dp else rightWidth)
                            .fillMaxHeight(),
                        collapsed = state.inspectorCollapsed,
                        onToggleCollapsed = { dispatch(EditorAction.ToggleInspectorCollapsed) },
                        stress = state.stress,
                        pendingWidth = if (rightDragging) rightPreview else null,
                    )
                }
            }
            if (state.showDiagnostics) {
                PanelDivider(
                    orientation = Orientation.Vertical,
                    onStart = {
                        diagnosticsPreview = diagnosticsHeight
                        diagnosticsDragging = true
                    },
                    onDelta = { delta ->
                        diagnosticsPreview = clampDiagnostics(
                            diagnosticsPreview - with(density) { delta.toDp() },
                        )
                    },
                    onStop = {
                        diagnosticsHeight = diagnosticsPreview
                        diagnosticsDragging = false
                    },
                )
                DiagnosticsPanel(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 6.dp, vertical = 4.dp)
                        .height(if (state.diagnosticsCollapsed) 42.dp else diagnosticsHeight),
                    collapsed = state.diagnosticsCollapsed,
                    onToggleCollapsed = { dispatch(EditorAction.ToggleDiagnosticsCollapsed) },
                    activeScene = state.activeScene,
                    fps = state.fps,
                    frameTime = state.frameTime,
                    pendingHeight = if (diagnosticsDragging) diagnosticsPreview else null,
                )
            }
            if (state.showStatusBar) {
                EditorStatusBar(
                    modifier = Modifier.fillMaxWidth(),
                    activeScene = state.activeScene,
                    fps = state.fps,
                    frameTime = state.frameTime,
                    debugBuild = debugBuild,
                )
            }
        }
    }
}
