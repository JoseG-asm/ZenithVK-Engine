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
fun EditorStatusBar(
    modifier: Modifier,
    activeScene: Int,
    fps: Float,
    frameTime: Float,
    debugBuild: Boolean,
) {
    Row(
        modifier = modifier
            .height(22.dp)
            .background(EditorTokens.SurfaceDeep)
            .border(EditorTokens.BorderWidth, EditorTokens.Border)
            .padding(horizontal = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text("Running", color = EditorTokens.Positive, fontSize = EditorTokens.Compact, maxLines = 1)
        StatusSeparator()
        Text("Vulkan", color = EditorTokens.TextSecondary, fontSize = EditorTokens.Compact, maxLines = 1)
        StatusSeparator()
        Text("GPU ${EditorTelemetry.NA}", color = EditorTokens.TextSecondary, fontSize = EditorTokens.Compact, maxLines = 1)
        StatusSeparator()
        Text(EditorTelemetry.sceneName(activeScene), color = EditorTokens.TextSecondary, fontSize = EditorTokens.Compact, maxLines = 1)
        StatusSeparator()
        Text("Objects ${EditorTelemetry.NA}", color = EditorTokens.TextSecondary, fontSize = EditorTokens.Compact, maxLines = 1)
        Spacer(Modifier.weight(1f))
        Text(
            "Frame ${EditorTelemetry.frameTime(frameTime)} | ${EditorTelemetry.fps(fps)} FPS",
            color = EditorTokens.TextSecondary,
            fontSize = EditorTokens.Compact,
            maxLines = 1,
        )
        Spacer(Modifier.width(8.dp))
        Text(if (debugBuild) "Debug" else "Release", color = EditorTokens.TextPrimary, fontSize = EditorTokens.Compact, maxLines = 1)
    }
}

@Composable
private fun StatusSeparator() {
    Text("  |  ", color = EditorTokens.TextMuted, fontSize = EditorTokens.Compact)
}
