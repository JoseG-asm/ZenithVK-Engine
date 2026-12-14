package com.mcdev.zenithengine.ui.main

import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.mcdev.zenithengine.ui.activities.ZenithBackendActivity
import com.mcdev.zenithengine.ui.theme.EditorTokens
import com.mcdev.zenithengine.ui.theme.ZenithEditorTheme

/**
 * Launcher screen. It is intentionally minimal: the renderer and the editor live in
 * [ZenithBackendActivity], which owns the Vulkan surface. Compose + Material 3 with the ZenithVK design
 * tokens replaces the previous XML/ViewBinding button.
 */
class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            ZenithEditorTheme {
                LaunchScreen(
                    onOpenEditor = {
                        startActivity(Intent(this, ZenithBackendActivity::class.java))
                    },
                )
            }
        }
    }
}

@Composable
private fun LaunchScreen(onOpenEditor: () -> Unit) {
    Column(
        modifier = Modifier.fillMaxSize().padding(24.dp),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text(
            text = "ZenithVK",
            color = EditorTokens.TextPrimary,
            fontSize = EditorTokens.Brand,
            fontWeight = FontWeight.Bold,
        )
        Spacer(Modifier.height(6.dp))
        Text(
            text = "Vulkan renderer and runtime editor",
            color = EditorTokens.TextSecondary,
            fontSize = EditorTokens.Body,
        )
        Spacer(Modifier.height(20.dp))
        Button(
            onClick = onOpenEditor,
            colors = ButtonDefaults.buttonColors(
                containerColor = EditorTokens.Accent,
                contentColor = EditorTokens.Background,
            ),
        ) {
            Text("Open Editor", fontWeight = FontWeight.SemiBold)
        }
    }
}
