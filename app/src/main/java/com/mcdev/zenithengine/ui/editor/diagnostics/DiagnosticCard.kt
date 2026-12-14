package com.mcdev.zenithengine.ui.editor.diagnostics

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

import com.mcdev.zenithengine.ui.theme.EditorTokens

/**
 * One diagnostics category. The outer box, the inner padding and the title style are shared by every
 * card so the row reads as one grid; content is anchored to the top. A category with fewer rows keeps
 * the remaining space empty, and the content column scrolls only when the panel itself is resized
 * below the natural card height.
 */
@Composable
fun DiagnosticCard(
    title: String,
    width: Dp,
    accent: Boolean = false,
    content: @Composable ColumnScope.() -> Unit,
) {
    Column(
        modifier = Modifier
            .width(width)
            .height(EditorTokens.DiagnosticCardHeight)
            .background(
                if (accent) EditorTokens.Surface else EditorTokens.SurfaceRaised,
                RoundedCornerShape(EditorTokens.Corner),
            )
            .border(
                EditorTokens.BorderWidth,
                EditorTokens.Border,
                RoundedCornerShape(EditorTokens.Corner),
            )
            .padding(EditorTokens.DiagnosticCardPadding),
    ) {
        Text(
            text = title,
            style = EditorTokens.DiagnosticTitleStyle,
            color = if (accent) EditorTokens.Accent else EditorTokens.TextPrimary,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
        Spacer(Modifier.height(1.dp))
        Column(
            modifier = Modifier.fillMaxWidth().verticalScroll(rememberScrollState()),
        ) {
            content()
        }
    }
}
