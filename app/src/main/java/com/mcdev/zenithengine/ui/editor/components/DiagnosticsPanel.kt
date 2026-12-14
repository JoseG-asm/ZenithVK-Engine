package com.mcdev.zenithengine.ui.editor.components

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.KeyboardArrowUp
import androidx.compose.material.icons.automirrored.filled.List
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

import com.mcdev.zenithengine.ui.editor.diagnostics.EmptyTelemetryTab
import com.mcdev.zenithengine.ui.editor.diagnostics.StatsTab
import com.mcdev.zenithengine.ui.theme.EditorPanel
import com.mcdev.zenithengine.ui.theme.EditorTokens

private class DiagnosticsTab(val label: String, val icon: ImageVector)

private val DiagnosticsTabs = listOf(
    DiagnosticsTab("Stats", Icons.Filled.Info),
    DiagnosticsTab("Log", Icons.AutoMirrored.Filled.List),
    DiagnosticsTab("Profiler", Icons.Filled.PlayArrow),
    DiagnosticsTab("GPU", Icons.Filled.Build),
)

@Composable
fun DiagnosticsPanel(
    modifier: Modifier,
    collapsed: Boolean,
    onToggleCollapsed: () -> Unit,
    activeScene: Int,
    fps: Float,
    frameTime: Float,
    pendingHeight: Dp? = null,
) {
    // Saved so the selection survives collapse/expand and configuration changes.
    var tab by rememberSaveable { mutableIntStateOf(0) }
    EditorPanel(modifier = modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            // Compact tab bar grouped at the leading edge. Material 3 TabRow measures every tab with a
            // weight, which spread four short labels across the whole panel; this bar sizes each tab to
            // its content and paints the cyan indicator only under the selected label.
            Row(verticalAlignment = Alignment.CenterVertically) {
                DiagnosticsTabs.forEachIndexed { index, entry ->
                    val selected = tab == index
                    Column(
                        modifier = Modifier
                            // Intrinsic width keeps the tab as wide as its icon, label and padding. The
                            // indicator below uses fillMaxWidth, so without this constraint it would
                            // expand to the remaining row width and swallow the other tabs.
                            .width(IntrinsicSize.Max)
                            .clip(RoundedCornerShape(EditorTokens.CornerSmall))
                            .selectable(
                                selected = selected,
                                role = Role.Tab,
                                onClick = { tab = index },
                            ),
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Row(
                            modifier = Modifier.padding(
                                horizontal = EditorTokens.DiagnosticTabHorizontalPadding,
                                vertical = EditorTokens.DiagnosticTabVerticalPadding,
                            ),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Icon(
                                imageVector = entry.icon,
                                contentDescription = null,
                                modifier = Modifier.size(12.dp),
                                tint = if (selected) EditorTokens.Accent else EditorTokens.TextSecondary,
                            )
                            Spacer(Modifier.width(4.dp))
                            Text(
                                text = entry.label,
                                style = EditorTokens.DiagnosticTabStyle,
                                color = if (selected) EditorTokens.Accent else EditorTokens.TextSecondary,
                                maxLines = 1,
                            )
                        }
                        Box(
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(EditorTokens.DiagnosticTabIndicatorHeight)
                                .background(if (selected) EditorTokens.Accent else Color.Transparent),
                        )
                    }
                    Spacer(Modifier.width(EditorTokens.DiagnosticTabGap))
                }
            }
            Spacer(Modifier.weight(1f))
            if (pendingHeight != null) {
                Text(
                    text = "${pendingHeight.value.toInt()} dp",
                    style = EditorTokens.DiagnosticInfoStyle,
                    color = EditorTokens.Accent,
                )
                Spacer(Modifier.width(6.dp))
            }
            PanelToggle(
                icon = if (collapsed) Icons.Filled.KeyboardArrowUp else Icons.Filled.KeyboardArrowDown,
                onClick = onToggleCollapsed,
            )
        }
        if (collapsed) return@EditorPanel
        Spacer(Modifier.height(EditorTokens.DiagnosticTabGap))
        // The card row gets the remaining height; a panel shorter than the natural card height scrolls
        // the content instead of clipping it behind the resize handle.
        Box(modifier = Modifier.fillMaxWidth().weight(1f)) {
            Column(modifier = Modifier.fillMaxWidth().verticalScroll(rememberScrollState())) {
                when (tab) {
                    0 -> StatsTab(activeScene = activeScene, fps = fps, frameTime = frameTime)
                    else -> EmptyTelemetryTab()
                }
            }
        }
    }
}
