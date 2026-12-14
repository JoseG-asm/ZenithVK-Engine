package com.mcdev.zenithengine.ui.editor.diagnostics

import android.annotation.SuppressLint
import androidx.compose.foundation.border
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.material3.VerticalDivider
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp

import com.mcdev.zenithengine.ui.editor.EditorTelemetry
import com.mcdev.zenithengine.ui.theme.EditorTokens

/**
 * Compact stats grid matching the editor reference. Runtime, Render, Scene and Graphics share one
 * width; Vulkan is wider and splits into general information and a features column separated by a
 * hairline divider. Every text uses the diagnostics style (explicit font size and line height), so the
 * row rhythm does not inherit the Material 3 body line height.
 */
@SuppressLint("UnusedBoxWithConstraintsScope")
@Composable
fun StatsTab(activeScene: Int, fps: Float, frameTime: Float) {
    BoxWithConstraints(modifier = Modifier.fillMaxWidth()) {
        val availableWidth = maxWidth
        val gap = EditorTokens.DiagnosticCardGap
        val baseWidth = ((availableWidth - gap * 4) /
                (4f + EditorTokens.DiagnosticVulkanWidthFactor))
            .coerceIn(EditorTokens.DiagnosticCardMinWidth, EditorTokens.DiagnosticCardMaxWidth)
        val vulkanWidth = baseWidth * EditorTokens.DiagnosticVulkanWidthFactor
        Row(
            modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.Start,
        ) {
            DiagnosticCard("Runtime", baseWidth) {
                InfoRow("FPS", EditorTelemetry.fps(fps), EditorTokens.Positive)
                InfoRow("Frame Time", EditorTelemetry.frameTime(frameTime))
                InfoRow("GPU Time", EditorTelemetry.NA)
                InfoRow("CPU Prepare", EditorTelemetry.NA)
                InfoRow("CPU Record", EditorTelemetry.NA)
            }
            Spacer(Modifier.width(gap))
            DiagnosticCard("Render", baseWidth) {
                InfoRow("Draw Calls", EditorTelemetry.NA)
                InfoRow("Instances", EditorTelemetry.NA)
                InfoRow("Objects", EditorTelemetry.NA)
                InfoRow("Triangles", EditorTelemetry.NA)
                InfoRow("Memory (GPU)", EditorTelemetry.NA)
                InfoRow("Memory (CPU)", EditorTelemetry.NA)
            }
            Spacer(Modifier.width(gap))
            DiagnosticCard("Vulkan", vulkanWidth, accent = true) {
                Row(modifier = Modifier.fillMaxWidth()) {
                    Column(modifier = Modifier.weight(1f)) {
                        InfoRow("API Version", EditorTelemetry.NA)
                        InfoRow("Device", EditorTelemetry.NA)
                        InfoRow("Present Mode", EditorTelemetry.NA)
                        InfoRow("Swapchain Images", EditorTelemetry.NA)
                        InfoRow("Frames In Flight", EditorTelemetry.NA)
                        InfoRow("Validation", EditorTelemetry.NA)
                    }
                    VerticalDivider(
                        modifier = Modifier.fillMaxHeight().padding(horizontal = 4.dp),
                        thickness = EditorTokens.BorderWidth,
                        color = EditorTokens.BorderSubtle,
                    )
                    Column(modifier = Modifier.weight(1.35f)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(
                                text = "Features",
                                style = EditorTokens.DiagnosticInfoStyle,
                                color = EditorTokens.TextMuted,
                                maxLines = 1,
                            )
                            Spacer(Modifier.width(4.dp))
                            Text(
                                text = EditorTelemetry.NA,
                                style = EditorTokens.DiagnosticInfoStyle,
                                color = EditorTokens.TextMuted,
                                maxLines = 1,
                            )
                        }
                        VULKAN_FEATURES.forEach { name -> FeatureRow(name) }
                    }
                }
            }
            Spacer(Modifier.width(gap))
            DiagnosticCard("Scene", baseWidth) {
                InfoRow("Active", EditorTelemetry.sceneName(activeScene), EditorTokens.Accent)
                InfoRow("Camera", "Camera")
                InfoRow("Objects", EditorTelemetry.NA)
                InfoRow("Instancing", EditorTelemetry.NA)
                InfoRow("Mode", if (activeScene == 1) "Benchmark" else "Editable")
            }
            Spacer(Modifier.width(gap))
            DiagnosticCard("Graphics", baseWidth) {
                InfoRow("Render Mode", EditorTelemetry.NA)
                InfoRow("MSAA", EditorTelemetry.NA)
                InfoRow("Sample Shading", EditorTelemetry.NA)
                InfoRow("Anisotropy", EditorTelemetry.NA)
                InfoRow("Future properties", EditorTelemetry.NA)
            }
        }
    }
}

private val VULKAN_FEATURES = listOf(
    "Timeline Semaphores",
    "Synchronization2",
    "Present Wait",
    "Memory Budget",
    "Swapchain Maintenance1",
)

/** One label/value line. Both texts share the diagnostics style, so the row is exactly one line tall. */
@Composable
private fun InfoRow(label: String, value: String, valueColor: Color = EditorTokens.TextPrimary) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = label,
            style = EditorTokens.DiagnosticInfoStyle,
            color = EditorTokens.TextSecondary,
            maxLines = 1,
            modifier = Modifier.weight(1f),
        )
        Text(
            text = value,
            style = EditorTokens.DiagnosticInfoStyle,
            color = valueColor,
            fontFamily = FontFamily.Monospace,
            maxLines = 1,
        )
    }
}

/**
 * Neutral feature indicator built from plain Compose primitives: a thin border sized to its content,
 * the complete extension name on one line and no Material chip minimum height.
 */
@Composable
private fun FeatureRow(name: String) {
    Row(
        modifier = Modifier
            .padding(vertical = 0.5.dp)
            .border(
                EditorTokens.BorderWidth,
                EditorTokens.Border,
                RoundedCornerShape(EditorTokens.CornerSmall),
            )
            .padding(horizontal = 4.dp, vertical = 0.5.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = name,
            style = EditorTokens.DiagnosticPillStyle,
            color = EditorTokens.TextSecondary,
            maxLines = 1,
        )
    }
}
