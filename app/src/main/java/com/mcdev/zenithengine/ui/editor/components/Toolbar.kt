package com.mcdev.zenithengine.ui.editor.components


import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.gestures.draggable
import androidx.compose.foundation.gestures.rememberDraggableState
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.KeyboardArrowLeft
import androidx.compose.material.icons.filled.KeyboardArrowRight
import androidx.compose.material.icons.filled.KeyboardArrowUp
import androidx.compose.material.icons.filled.List
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.windowInsetsPadding
import kotlinx.coroutines.delay

import com.mcdev.zenithengine.ui.theme.*
import com.mcdev.zenithengine.ui.editor.EditorTelemetry

@Composable
fun TopToolbar(
    activeScene: Int,
    fps: Float,
    debugBuild: Boolean,
    showLeft: Boolean,
    showRight: Boolean,
    showDiagnostics: Boolean,
    showStatus: Boolean,
    onSceneRequest: (Int) -> Unit,
    onToggleLeft: () -> Unit,
    onToggleRight: () -> Unit,
    onToggleDiagnostics: () -> Unit,
    onToggleStatus: () -> Unit,
    onResetLayout: () -> Unit,
    onSettings: () -> Unit,
) {
    var sceneMenu by remember { mutableStateOf(false) }
    var apiMenu by remember { mutableStateOf(false) }
    var windowMenu by remember { mutableStateOf(false) }

    Row(
        modifier = Modifier.fillMaxWidth().height(46.dp).padding(horizontal = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Canvas(modifier = Modifier.size(18.dp)) {
            val path = androidx.compose.ui.graphics.Path().apply {
                moveTo(size.width * 0.5f, 0f)
                lineTo(size.width, size.height)
                lineTo(0f, size.height)
                close()
            }
            drawPath(path, EditorTokens.Accent)
        }
        Text(
            " ZenithVK",
            color = EditorTokens.TextPrimary,
            fontSize = EditorTokens.Brand,
            fontWeight = FontWeight.Bold,
        )
        Spacer(Modifier.width(14.dp))
        Box {
            ToolbarButton("Vulkan", trailing = Icons.Filled.ArrowDropDown) { apiMenu = true }
            DropdownMenu(expanded = apiMenu, onDismissRequest = { apiMenu = false }) {
                DropdownMenuItem(
                    text = { Text("Vulkan - only available API", fontSize = EditorTokens.Body) },
                    onClick = { apiMenu = false },
                )
            }
        }
        Spacer(Modifier.width(6.dp))
        Box {
            ToolbarButton(
                if (activeScene == 1) "Stress Scene" else "Scene 1",
                trailing = Icons.Filled.ArrowDropDown,
            ) { sceneMenu = true }
            DropdownMenu(expanded = sceneMenu, onDismissRequest = { sceneMenu = false }) {
                DropdownMenuItem(
                    text = { Text("Scene 1", fontSize = EditorTokens.Body) },
                    onClick = { sceneMenu = false; onSceneRequest(0) },
                )
                DropdownMenuItem(
                    text = { Text("Stress Scene (Benchmark)", fontSize = EditorTokens.Body) },
                    onClick = { sceneMenu = false; onSceneRequest(1) },
                )
            }
        }
        Spacer(Modifier.width(8.dp))
        ToolbarIcon(Icons.Filled.PlayArrow, enabled = false) {}
        PauseIconButton(enabled = false)
        ToolbarIcon(Icons.Filled.Refresh, enabled = false) {}
        GridIconButton(enabled = false)
        ToolbarIcon(Icons.Filled.Settings, enabled = true, onClick = onSettings)
        Box {
            ToolbarIcon(Icons.Filled.List, enabled = true, onClick = { windowMenu = true })
            WindowMenu(
                expanded = windowMenu,
                showHierarchy = showLeft,
                showInspector = showRight,
                showDiagnostics = showDiagnostics,
                showStatusBar = showStatus,
                onDismiss = { windowMenu = false },
                onToggleHierarchy = onToggleLeft,
                onToggleInspector = onToggleRight,
                onToggleDiagnostics = onToggleDiagnostics,
                onToggleStatusBar = onToggleStatus,
                onResetLayout = onResetLayout,
            )
        }
        Spacer(Modifier.weight(1f))
        Text("FPS ", color = EditorTokens.TextSecondary, fontSize = EditorTokens.Body)
        Text(
            EditorTelemetry.fps(fps),
            color = EditorTokens.Positive,
            fontSize = EditorTokens.Title,
            fontFamily = FontFamily.Monospace,
        )
        Spacer(Modifier.width(10.dp))
        EditorPill(if (debugBuild) "Debug" else "Release", EditorTokens.TextSecondary)
    }
}

@Composable
fun MenuToggle(label: String, checked: Boolean, onClick: () -> Unit) {
    DropdownMenuItem(
        text = { Text(label, fontSize = EditorTokens.Body) },
        trailingIcon = { Text(if (checked) "On" else "Off", color = if (checked) EditorTokens.Positive else EditorTokens.TextMuted, fontSize = EditorTokens.Compact) },
        onClick = onClick,
    )
}

@Composable
private fun ToolbarButton(label: String, trailing: ImageVector, onClick: () -> Unit) {
    androidx.compose.material3.Surface(
        onClick = onClick,
        color = EditorTokens.Surface,
        border = androidx.compose.foundation.BorderStroke(EditorTokens.BorderWidth, EditorTokens.Border),
        shape = RoundedCornerShape(EditorTokens.CornerSmall),
        modifier = Modifier.height(28.dp),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(label, color = EditorTokens.TextPrimary, fontSize = EditorTokens.Body, maxLines = 1)
            Icon(trailing, contentDescription = null, tint = EditorTokens.TextSecondary, modifier = Modifier.size(16.dp))
        }
    }
}

@Composable
fun PanelToggle(icon: ImageVector, onClick: () -> Unit) {
    androidx.compose.material3.IconButton(onClick = onClick, modifier = Modifier.size(26.dp)) {
        Icon(icon, contentDescription = null, tint = EditorTokens.TextSecondary, modifier = Modifier.size(18.dp))
    }
}

@Composable
private fun ToolbarIcon(icon: ImageVector, enabled: Boolean = true, onClick: () -> Unit) {
    androidx.compose.material3.IconButton(onClick = onClick, enabled = enabled, modifier = Modifier.size(30.dp)) {
        Icon(
            icon,
            contentDescription = null,
            tint = if (enabled) EditorTokens.TextPrimary else EditorTokens.TextMuted,
            modifier = Modifier.size(17.dp),
        )
    }
}

@Composable
private fun PauseIconButton(enabled: Boolean) {
    androidx.compose.material3.IconButton(onClick = {}, enabled = enabled, modifier = Modifier.size(30.dp)) {
        Canvas(modifier = Modifier.size(14.dp)) {
            val bar = size.width * 0.28f
            drawRect(if (enabled) EditorTokens.TextPrimary else EditorTokens.TextMuted, Offset(0f, 0f), androidx.compose.ui.geometry.Size(bar, size.height))
            drawRect(if (enabled) EditorTokens.TextPrimary else EditorTokens.TextMuted, Offset(size.width - bar, 0f), androidx.compose.ui.geometry.Size(bar, size.height))
        }
    }
}

@Composable
private fun GridIconButton(enabled: Boolean) {
    androidx.compose.material3.IconButton(onClick = {}, enabled = enabled, modifier = Modifier.size(30.dp)) {
        Canvas(modifier = Modifier.size(14.dp)) {
            val color = if (enabled) EditorTokens.TextPrimary else EditorTokens.TextMuted
            val cell = size.width * 0.4f
            drawRect(color, Offset(0f, 0f), androidx.compose.ui.geometry.Size(cell, cell))
            drawRect(color, Offset(size.width - cell, 0f), androidx.compose.ui.geometry.Size(cell, cell))
            drawRect(color, Offset(0f, size.height - cell), androidx.compose.ui.geometry.Size(cell, cell))
            drawRect(color, Offset(size.width - cell, size.height - cell), androidx.compose.ui.geometry.Size(cell, cell))
        }
    }
}

@Composable
fun SettingsStrip(onClose: () -> Unit) {
    EditorPanel(modifier = Modifier.fillMaxWidth().padding(horizontal = 6.dp, vertical = 4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                "Renderer settings are pending a native settings transport; this panel is the future home of Settings.",
                color = EditorTokens.TextSecondary,
                fontSize = EditorTokens.Body,
                modifier = Modifier.weight(1f),
            )
            androidx.compose.material3.IconButton(onClick = onClose, modifier = Modifier.size(26.dp)) {
                Icon(Icons.Filled.Close, contentDescription = "Close", tint = EditorTokens.TextSecondary, modifier = Modifier.size(16.dp))
            }
        }
    }
}

