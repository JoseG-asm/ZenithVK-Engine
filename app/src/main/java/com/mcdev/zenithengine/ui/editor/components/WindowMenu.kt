package com.mcdev.zenithengine.ui.editor.components

import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import com.mcdev.zenithengine.ui.theme.EditorTokens

/**
 * Window menu: panel visibility, collapse-free toggles and layout reset. The state is hoisted so the
 * menu only describes intent and never owns editor state.
 */
@Composable
fun WindowMenu(
    expanded: Boolean,
    showHierarchy: Boolean,
    showInspector: Boolean,
    showDiagnostics: Boolean,
    showStatusBar: Boolean,
    onDismiss: () -> Unit,
    onToggleHierarchy: () -> Unit,
    onToggleInspector: () -> Unit,
    onToggleDiagnostics: () -> Unit,
    onToggleStatusBar: () -> Unit,
    onResetLayout: () -> Unit,
) {
    DropdownMenu(expanded = expanded, onDismissRequest = onDismiss) {
        MenuToggle("Hierarchy", showHierarchy) {
            onDismiss()
            onToggleHierarchy()
        }
        MenuToggle("Inspector", showInspector) {
            onDismiss()
            onToggleInspector()
        }
        MenuToggle("Diagnostics", showDiagnostics) {
            onDismiss()
            onToggleDiagnostics()
        }
        MenuToggle("Status Bar", showStatusBar) {
            onDismiss()
            onToggleStatusBar()
        }
        DropdownMenuItem(
            text = { Text("Reset Layout", fontSize = EditorTokens.Body) },
            onClick = {
                onDismiss()
                onResetLayout()
            },
        )
    }
}
