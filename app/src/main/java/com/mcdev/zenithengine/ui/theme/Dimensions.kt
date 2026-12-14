package com.mcdev.zenithengine.ui.theme

import androidx.compose.ui.unit.dp

/** Spacing and sizing tokens. Panel sizes themselves live in the layout state. */
object EditorDimensions {
    val Gap = 4.dp
    val GapSmall = 6.dp
    val GapMedium = 8.dp
    val GapLarge = 12.dp
    val PanelPadding = 10.dp
    val Corner = 8.dp
    val CornerSmall = 6.dp
    val BorderWidth = 1.dp
    /** Hit target and visual thickness of the draggable panel dividers. */
    val Divider = 6.dp
    /** Compact diagnostics: every card shares the same height, padding, gap and row rhythm. */
    val DiagnosticCardHeight = 102.dp
    val DiagnosticCardPadding = 4.dp
    val DiagnosticCardGap = 4.dp
    val DiagnosticRowSpacing = 2.dp
    /** Tab strip height and the width policy: four equal cards plus a wider Vulkan card. */
    val DiagnosticTabHeight = 24.dp
    val DiagnosticTabHorizontalPadding = 8.dp
    val DiagnosticTabVerticalPadding = 4.dp
    val DiagnosticTabIndicatorHeight = 2.dp
    val DiagnosticTabGap = 2.dp
    val DiagnosticCardMinWidth = 128.dp
    val DiagnosticCardMaxWidth = 172.dp
    val DiagnosticVulkanWidthFactor = 1.8f
    /** Preferred panel height that fits the tab strip and a full card row without scrolling. */
    val DiagnosticsPreferred = 150.dp
}
