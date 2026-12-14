package com.mcdev.zenithengine.ui.theme

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.PlatformTextStyle
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/**
 * Single entry point for the design tokens. Colours, dimensions and type sizes live in their own
 * files; this object keeps the historical `EditorTokens.*` access path used by the widgets.
 */
object EditorTokens {
    val Background = EditorColors.Background
    val SurfaceDeep = EditorColors.SurfaceDeep
    val Surface = EditorColors.Surface
    val SurfaceRaised = EditorColors.SurfaceRaised
    val SurfaceField = EditorColors.SurfaceField
    val Border = EditorColors.Border
    val BorderSubtle = EditorColors.BorderSubtle
    val Accent = EditorColors.Accent
    val AccentDim = EditorColors.AccentDim
    val Positive = EditorColors.Positive
    val Warning = EditorColors.Warning
    val TextPrimary = EditorColors.TextPrimary
    val TextSecondary = EditorColors.TextSecondary
    val TextMuted = EditorColors.TextMuted
    val Selection = EditorColors.Selection

    val Gap = EditorDimensions.Gap
    val GapSmall = EditorDimensions.GapSmall
    val GapMedium = EditorDimensions.GapMedium
    val GapLarge = EditorDimensions.GapLarge
    val PanelPadding = EditorDimensions.PanelPadding
    val Corner = EditorDimensions.Corner
    val CornerSmall = EditorDimensions.CornerSmall
    val BorderWidth = EditorDimensions.BorderWidth
    val Divider = EditorDimensions.Divider
    val DiagnosticCardHeight = EditorDimensions.DiagnosticCardHeight
    val DiagnosticCardPadding = EditorDimensions.DiagnosticCardPadding
    val DiagnosticCardGap = EditorDimensions.DiagnosticCardGap
    val DiagnosticRowSpacing = EditorDimensions.DiagnosticRowSpacing
    val DiagnosticTabHeight = EditorDimensions.DiagnosticTabHeight
    val DiagnosticTabHorizontalPadding = EditorDimensions.DiagnosticTabHorizontalPadding
    val DiagnosticTabVerticalPadding = EditorDimensions.DiagnosticTabVerticalPadding
    val DiagnosticTabIndicatorHeight = EditorDimensions.DiagnosticTabIndicatorHeight
    val DiagnosticTabGap = EditorDimensions.DiagnosticTabGap
    val DiagnosticCardMinWidth = EditorDimensions.DiagnosticCardMinWidth
    val DiagnosticCardMaxWidth = EditorDimensions.DiagnosticCardMaxWidth
    val DiagnosticVulkanWidthFactor = EditorDimensions.DiagnosticVulkanWidthFactor
    val DiagnosticsPreferred = EditorDimensions.DiagnosticsPreferred

    val Micro = EditorType.Micro
    val CardTitle = EditorType.CardTitle
    val Label = EditorType.Label
    val Body = EditorType.Body
    val Compact = EditorType.Compact
    val Title = EditorType.Title
    val Brand = EditorType.Brand

    // Diagnostics styles. includeFontPadding = false removes the extra top/bottom font padding that
    // Android adds by default; the explicit line height keeps the row pitch independent of the
    // Material 3 LocalTextStyle.
    val DiagnosticInfoStyle = TextStyle(
        fontSize = EditorType.DiagnosticInfo,
        lineHeight = EditorType.DiagnosticInfoLine,
        platformStyle = PlatformTextStyle(includeFontPadding = false),
    )
    val DiagnosticPillStyle = TextStyle(
        fontSize = EditorType.DiagnosticPill,
        lineHeight = EditorType.DiagnosticPillLine,
        platformStyle = PlatformTextStyle(includeFontPadding = false),
    )
    val DiagnosticTitleStyle = TextStyle(
        fontSize = EditorType.DiagnosticTitle,
        lineHeight = EditorType.DiagnosticTitleLine,
        fontWeight = FontWeight.SemiBold,
        platformStyle = PlatformTextStyle(includeFontPadding = false),
    )
    val DiagnosticTabStyle = TextStyle(
        fontSize = EditorType.DiagnosticTab,
        lineHeight = EditorType.DiagnosticTabLine,
        platformStyle = PlatformTextStyle(includeFontPadding = false),
    )
}

private val EditorColorScheme = darkColorScheme(
    primary = EditorTokens.Accent,
    onPrimary = EditorTokens.Background,
    secondary = EditorTokens.Positive,
    background = EditorTokens.Background,
    onBackground = EditorTokens.TextPrimary,
    surface = EditorTokens.Surface,
    onSurface = EditorTokens.TextPrimary,
    surfaceVariant = EditorTokens.SurfaceRaised,
    onSurfaceVariant = EditorTokens.TextSecondary,
    outline = EditorTokens.Border,
    error = EditorColors.Danger,
)

@Composable
fun ZenithEditorTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = EditorColorScheme) {
        Surface(color = EditorTokens.Background, modifier = Modifier.fillMaxSize()) { content() }
    }
}

/** Panel chrome shared by hierarchy, inspector, diagnostics and cards. */
@Composable
fun EditorPanel(
    modifier: Modifier = Modifier,
    background: Color = EditorTokens.SurfaceDeep,
    content: @Composable ColumnScope.() -> Unit,
) {
    Column(
        modifier = modifier
            .background(background, RoundedCornerShape(EditorTokens.Corner))
            .border(EditorTokens.BorderWidth, EditorTokens.Border, RoundedCornerShape(EditorTokens.Corner))
            .padding(horizontal = EditorTokens.PanelPadding, vertical = EditorTokens.GapMedium),
        content = content,
    )
}

@Composable
fun EditorSectionTitle(text: String, trailing: @Composable RowScope.() -> Unit = {}) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = EditorTokens.GapSmall),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = text.uppercase(),
            color = EditorTokens.TextSecondary,
            fontSize = EditorTokens.Compact,
            fontWeight = FontWeight.SemiBold,
            letterSpacing = 0.8.sp,
            modifier = Modifier.weight(1f),
        )
        trailing()
    }
}

@Composable
fun EditorValueRow(
    label: String,
    value: String,
    valueColor: Color = EditorTokens.TextPrimary,
    fontSize: TextUnit = EditorTokens.Body,
    verticalPadding: Dp = 2.dp,
) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = verticalPadding),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = label,
            color = EditorTokens.TextSecondary,
            fontSize = fontSize,
            modifier = Modifier.weight(1f),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
        Text(text = value, color = valueColor, fontSize = fontSize, fontFamily = FontFamily.Monospace)
    }
}

@Composable
fun EditorPill(
    text: String,
    color: Color = EditorTokens.Accent,
    filled: Boolean = false,
    modifier: Modifier = Modifier,
) {
    Surface(
        modifier = modifier,
        color = if (filled) color.copy(alpha = 0.16f) else Color.Transparent,
        border = BorderStroke(EditorTokens.BorderWidth, color.copy(alpha = if (filled) 0.55f else 0.4f)),
        shape = RoundedCornerShape(EditorTokens.CornerSmall),
    ) {
        Text(
            text = text,
            color = color,
            fontSize = EditorTokens.Compact,
            modifier = Modifier.padding(horizontal = 6.dp, vertical = 2.dp),
        )
    }
}

@Composable
fun EditorChip(text: String, selected: Boolean, enabled: Boolean = true, onClick: () -> Unit) {
    Surface(
        onClick = onClick,
        enabled = enabled,
        color = if (selected) EditorTokens.Selection else EditorTokens.Surface,
        border = BorderStroke(
            EditorTokens.BorderWidth,
            if (selected) EditorTokens.Accent else EditorTokens.Border,
        ),
        shape = RoundedCornerShape(EditorTokens.CornerSmall),
    ) {
        Text(
            text = text,
            color = when {
                !enabled -> EditorTokens.TextMuted
                selected -> EditorTokens.Accent
                else -> EditorTokens.TextSecondary
            },
            fontSize = EditorTokens.Compact,
            modifier = Modifier.padding(horizontal = 8.dp, vertical = 4.dp),
        )
    }
}

@Composable
fun EditorIconButton(glyph: String, enabled: Boolean = true, onClick: () -> Unit) {
    Surface(
        onClick = onClick,
        enabled = enabled,
        color = Color.Transparent,
        shape = RoundedCornerShape(EditorTokens.CornerSmall),
    ) {
        Text(
            text = glyph,
            color = if (enabled) EditorTokens.TextPrimary else EditorTokens.TextMuted,
            fontSize = 14.sp,
            modifier = Modifier.padding(horizontal = 7.dp, vertical = 5.dp),
        )
    }
}

@Immutable
data class EditorMetric(val label: String, val value: String, val color: Color = EditorTokens.TextPrimary)
