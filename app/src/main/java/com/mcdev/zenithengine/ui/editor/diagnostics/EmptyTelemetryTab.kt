package com.mcdev.zenithengine.ui.editor.diagnostics

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import com.mcdev.zenithengine.ui.theme.EditorTokens

/**
 * Placeholder shown by diagnostics tabs whose telemetry is not transported to the UI yet. It keeps the
 * panel honest instead of displaying invented values.
 */
@Composable
fun EmptyTelemetryTab(
    message: String = "Telemetry for this tab is not transported to the UI yet.",
) {
    Box(
        modifier = Modifier.fillMaxWidth().height(70.dp).padding(horizontal = 4.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = message,
            color = EditorTokens.TextMuted,
            fontSize = EditorTokens.Body,
            textAlign = TextAlign.Center,
        )
    }
}
