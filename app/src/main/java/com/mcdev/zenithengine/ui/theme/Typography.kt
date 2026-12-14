package com.mcdev.zenithengine.ui.theme

import androidx.compose.ui.unit.sp

/** Text sizes. Monospace is applied by the widgets that render measurements. */
object EditorType {
    val Micro = 9.sp
    val CardTitle = 11.sp
    // Diagnostics owns an explicit vertical rhythm: Text(fontSize = ...) keeps the Material 3
    // LocalTextStyle line height, so every diagnostics string sets fontSize and lineHeight together.
    val DiagnosticInfo = 9.sp
    val DiagnosticInfoLine = 11.sp
    val DiagnosticPill = 8.5.sp
    val DiagnosticPillLine = 10.5.sp
    val DiagnosticTitle = 10.sp
    val DiagnosticTitleLine = 12.sp
    val DiagnosticTab = 9.sp
    val DiagnosticTabLine = 11.sp
    val Label = 11.sp
    val Body = 12.sp
    val Compact = 10.sp
    val Title = 13.sp
    val Brand = 18.sp
}
