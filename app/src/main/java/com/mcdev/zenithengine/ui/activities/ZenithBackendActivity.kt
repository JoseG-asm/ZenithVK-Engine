package com.mcdev.zenithengine.ui.activities

import android.os.Bundle
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceHolder.Callback2
import android.view.SurfaceView
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.widget.FrameLayout
import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.mcdev.zenithengine.BuildConfig
import com.mcdev.zenithengine.data.engine.EngineBridge
import com.mcdev.zenithengine.ui.editor.EditorScreen
import com.mcdev.zenithengine.viewmodel.EditorViewModel
import com.mcdev.zenithengine.ui.theme.ZenithEditorTheme
import com.mcdev.zenithengine.ui.views.VirtualJoysticksView

/**
 * Hosts the Vulkan surface and the editor. The Activity owns the JNI symbols, the SurfaceView and the
 * joysticks; the ViewModel owns editor state and receives an [EngineBridge] built from these lambdas, so
 * no retained object captures a destroyed Activity.
 */
class ZenithBackendActivity : ComponentActivity() {
    private lateinit var surfaceView: SurfaceView
    private lateinit var joysticks: VirtualJoysticksView
    private lateinit var viewportHost: FrameLayout

    /** Cleared before teardown so a queued telemetry poll degrades instead of calling dead JNI. */
    @Volatile
    private var nativeAvailable = true

    private val editorViewModel: EditorViewModel by viewModels { EditorViewModel.factory() }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        enableEdgeToEdge()

        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE

        editorViewModel.attach(
            EngineBridge(
                activeSceneProvider = { if (nativeAvailable) getActiveScene() else 0 },
                fpsProvider = { if (nativeAvailable) getCurrentFPS() else 0f },
                frameTimeProvider = { if (nativeAvailable) getCurrentFrameTime() else 0f },
                sceneRequest = { sceneId -> if (nativeAvailable) switchScene(sceneId) },
                available = { nativeAvailable },
            ),
        )

        surfaceView = SurfaceView(this)
        surfaceView.holder.addCallback(object : Callback2 {
            override fun surfaceRedrawNeeded(holder: SurfaceHolder) = Unit

            override fun surfaceChanged(
                holder: SurfaceHolder,
                format: Int,
                width: Int,
                height: Int,
            ) {
                // The swapchain follows the real surface extent of the viewport, not a fixed size.
                onSurfaceChanged(holder.surface, format, width, height, filesDir.absolutePath)
            }

            override fun surfaceCreated(holder: SurfaceHolder) {
                onSurfaceCreated(holder.surface)
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                onSurfaceDestroyed(holder.surface)
            }
        })

        joysticks = VirtualJoysticksView(this).apply {
            listener = object : VirtualJoysticksView.Listener {
                override fun onSticks(leftX: Float, leftY: Float, rightX: Float, rightY: Float) {
                    handleSticks(leftX, leftY, rightX, rightY)
                }

                override fun onSticksReleased() {
                    handleSticksReset()
                }
            }
        }

        // The host keeps the SurfaceView instance for the whole Activity lifetime. Compose only places
        // it, so recompositions never recreate the surface or the swapchain.
        viewportHost = FrameLayout(this).apply {
            addView(surfaceView, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
            addView(joysticks, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        }

        setContent {
            ZenithEditorTheme {
                EditorScreen(
                    viewModel = editorViewModel,
                    viewport = {
                        AndroidView(
                            factory = { viewportHost },
                            modifier = Modifier.fillMaxSize(),
                        )
                    },
                    debugBuild = BuildConfig.DEBUG,
                )
            }
        }

        onBackPressedDispatcher.addCallback(object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                finish()
            }
        })
    }

    override fun onPause() {
        // A paused Activity receives no more move events; release the sticks before the engine idles.
        if (::joysticks.isInitialized) joysticks.reset()
        super.onPause()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus && ::joysticks.isInitialized) joysticks.reset()
    }

    override fun onDestroy() {
        // Stop telemetry before the native library can go away, then drop the bridge so the retained
        // ViewModel cannot call into this destroyed Activity.
        nativeAvailable = false
        editorViewModel.detach()
        super.onDestroy()
    }

    // renderer native functions

    // metrics
    external fun getCurrentFPS(): Float
    external fun getCurrentFrameTime(): Float

    // surface hookup
    external fun onSurfaceChanged(
        sfc: Surface,
        format: Int,
        width: Int,
        height: Int,
        filesDirectory: String,
    )

    external fun onSurfaceCreated(sfc: Surface)
    external fun onSurfaceDestroyed(sfc: Surface)

    // input hookup
    external fun handleSticks(leftX: Float, leftY: Float, rightX: Float, rightY: Float)
    external fun handleSticksReset()

    // Runtime scene switch: 0 = original demo, 1 = stress scene. Applied at a frame boundary.
    external fun switchScene(sceneId: Int)

    // Effective scene published by the renderer; 0 = Scene 1, 1 = Stress Scene.
    external fun getActiveScene(): Int
}
