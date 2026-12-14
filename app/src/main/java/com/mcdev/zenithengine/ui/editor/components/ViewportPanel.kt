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

@Composable
fun ViewportPanel(modifier: Modifier, viewport: @Composable () -> Unit) {
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(EditorTokens.Corner))
            .background(EditorTokens.Background)
            .border(EditorTokens.BorderWidth, EditorTokens.Border, RoundedCornerShape(EditorTokens.Corner)),
    ) {
        viewport()
        androidx.compose.material3.Surface(
            color = Color(0xFFF5F8FC),
            shape = RoundedCornerShape(EditorTokens.CornerSmall),
            border = androidx.compose.foundation.BorderStroke(EditorTokens.BorderWidth, Color(0xFFCBD5E1)),
            modifier = Modifier.align(Alignment.TopStart).padding(10.dp),
        ) {
            Text(
                "Perspective",
                color = Color.Black,
                fontSize = EditorTokens.Body,
                modifier = Modifier.padding(horizontal = 8.dp, vertical = 4.dp),
            )
        }
        Row(
            modifier = Modifier.align(Alignment.BottomCenter).padding(bottom = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            listOf("Select", "Move", "Rotate", "Scale", "Full").forEach { label ->
                Box(
                    modifier = Modifier
                        .height(26.dp)
                        .background(EditorTokens.SurfaceRaised.copy(alpha = 0.9f), RoundedCornerShape(EditorTokens.CornerSmall))
                        .border(EditorTokens.BorderWidth, EditorTokens.Border, RoundedCornerShape(EditorTokens.CornerSmall))
                        .padding(horizontal = 8.dp),
                    contentAlignment = Alignment.Center,
                ) {
                    Text(label, color = EditorTokens.TextSecondary, fontSize = EditorTokens.Compact, maxLines = 1)
                }
            }
        }
    }
}

