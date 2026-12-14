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
fun InspectorPanel(
    modifier: Modifier,
    collapsed: Boolean,
    onToggleCollapsed: () -> Unit,
    stress: Boolean,
    pendingWidth: Dp? = null,
) {
    EditorPanel(modifier = modifier) {
        if (collapsed) {
            PanelToggle(Icons.Filled.KeyboardArrowLeft, onToggleCollapsed)
            return@EditorPanel
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                "Inspector",
                color = EditorTokens.TextPrimary,
                fontSize = EditorTokens.Title,
                fontWeight = FontWeight.SemiBold,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            if (pendingWidth != null) {
                Text("${pendingWidth.value.toInt()} dp", color = EditorTokens.Accent, fontSize = EditorTokens.Compact)
            }
            PanelToggle(Icons.Filled.KeyboardArrowRight, onToggleCollapsed)
        }
        Column(modifier = Modifier.weight(1f).verticalScroll(rememberScrollState())) {
            if (stress) {
                EditorPill("READ-ONLY BENCHMARK", EditorTokens.Warning, filled = true)
                Spacer(Modifier.height(EditorTokens.GapSmall))
                FieldBox("Stress Scene")
                SectionLabel("Benchmark")
                EditorValueRow("Objects", EditorTelemetry.NA)
                EditorValueRow("Dynamic", EditorTelemetry.NA)
                EditorValueRow("Churn", EditorTelemetry.NA)
                EditorValueRow("Grid spacing", EditorTelemetry.NA)
                EditorValueRow("Instancing", EditorTelemetry.NA)
                Text(
                    "Benchmark parameters are managed by dedicated presets in a future stage.",
                    color = EditorTokens.TextMuted,
                    fontSize = EditorTokens.Compact,
                    modifier = Modifier.padding(top = 8.dp),
                )
                return@Column
            }
            FieldBox("Quad")
            SectionLabel("Transform")
            TransformRow("Position")
            TransformRow("Rotation")
            TransformRow("Scale")
            SectionLabel("Mesh")
            FieldBox("Quad")
            SectionLabel("Material")
            FieldBox("Statue texture")
            SectionLabel("Render")
            ToggleRow("Cast Shadows", false)
            ToggleRow("Receive Shadows", false)
            TransformRow("Exposure", values = listOf("N/A"))
            TransformRow("Gamma", values = listOf("N/A"))
            Text(
                "Editing is disabled until the native entity and property transport is implemented.",
                color = EditorTokens.TextMuted,
                fontSize = EditorTokens.Compact,
                modifier = Modifier.padding(top = 8.dp),
            )
        }
    }
}

@Composable
private fun SectionLabel(text: String) {
    Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 10.dp, bottom = 4.dp)) {
        Text(text, color = EditorTokens.TextPrimary, fontSize = EditorTokens.Body, fontWeight = FontWeight.Medium)
    }
}

@Composable
private fun FieldBox(value: String) {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(26.dp)
            .background(EditorTokens.SurfaceField, RoundedCornerShape(EditorTokens.CornerSmall))
            .border(EditorTokens.BorderWidth, EditorTokens.Border, RoundedCornerShape(EditorTokens.CornerSmall))
            .padding(horizontal = 8.dp),
        contentAlignment = Alignment.CenterStart,
    ) {
        Text(value, color = EditorTokens.TextSecondary, fontSize = EditorTokens.Body, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun TransformRow(label: String, values: List<String> = listOf("N/A", "N/A", "N/A")) {
    Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 2.dp)) {
        Text(label, color = EditorTokens.TextSecondary, fontSize = EditorTokens.Compact, modifier = Modifier.width(56.dp))
        values.forEachIndexed { index, value ->
            if (index > 0) Spacer(Modifier.width(3.dp))
            Box(
                modifier = Modifier
                    .weight(1f)
                    .height(22.dp)
                    .background(EditorTokens.SurfaceField, RoundedCornerShape(4.dp))
                    .border(EditorTokens.BorderWidth, EditorTokens.BorderSubtle, RoundedCornerShape(4.dp))
                    .padding(horizontal = 4.dp),
                contentAlignment = Alignment.CenterStart,
            ) {
                Text(value, color = EditorTokens.TextMuted, fontSize = EditorTokens.Compact, maxLines = 1)
            }
        }
    }
}

@Composable
private fun ToggleRow(label: String, checked: Boolean) {
    Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 3.dp)) {
        Text(label, color = EditorTokens.TextSecondary, fontSize = EditorTokens.Compact, modifier = Modifier.weight(1f))
        Box(
            modifier = Modifier
                .size(width = 26.dp, height = 14.dp)
                .background(if (checked) EditorTokens.AccentDim else EditorTokens.SurfaceField, RoundedCornerShape(7.dp))
                .border(EditorTokens.BorderWidth, EditorTokens.Border, RoundedCornerShape(7.dp)),
        )
    }
}

