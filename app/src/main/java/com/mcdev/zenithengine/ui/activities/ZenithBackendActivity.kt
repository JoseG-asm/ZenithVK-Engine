package com.mcdev.zenithengine.ui.activities

import android.os.Bundle
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceHolder.*
import android.view.SurfaceView
import android.widget.FrameLayout
import androidx.activity.OnBackPressedCallback
import androidx.activity.enableEdgeToEdge
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.lifecycleScope
import com.mcdev.zenithengine.databinding.ActivityZenithBackendBinding
import com.mcdev.zenithengine.ui.views.VirtualJoysticksView
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.util.concurrent.atomic.AtomicBoolean

class ZenithBackendActivity : AppCompatActivity() {
    private lateinit var binding: ActivityZenithBackendBinding

    /**
     * engine is running
     */
    private var running: AtomicBoolean = AtomicBoolean(true);

    // surface view where were render
    private lateinit var surfaceView: SurfaceView

    // Translucent joysticks over the surface: left moves, right looks.
    private lateinit var joysticks: VirtualJoysticksView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        enableEdgeToEdge()

        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE

        binding = ActivityZenithBackendBinding.inflate(layoutInflater)
        setContentView(binding.root)

        surfaceView = SurfaceView(this)
        surfaceView.holder.addCallback(object : Callback2 {
            override fun surfaceRedrawNeeded(holder: SurfaceHolder) {

            }

            override fun surfaceChanged(
                holder: SurfaceHolder,
                format: Int,
                width: Int,
                height: Int
            ) {
                onSurfaceChanged(holder.surface, format, width, height, filesDir.absolutePath)
                running.set(true)
            }

            override fun surfaceCreated(holder: SurfaceHolder) {
                onSurfaceCreated(holder.surface)
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                onSurfaceDestroyed(holder.surface)
            }
        })
        //surfaceView.holder.setFixedSize(1280, 720)
        binding.vulkanContainer.addView(
            surfaceView, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT
            )
        )
        // Minimal translucent joysticks: the left stick moves and strafes, the right stick yaws and
        // pitches. The view assigns one pointer per stick and only reports normalized offsets; the
        // native CameraController owns deadzone, sensitivity and speed, so both scenes use it.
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
        binding.vulkanContainer.addView(
            joysticks, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT
            )
        )

        // Temporary Debug-only scene switch controls; the final editor layout replaces them.

        val density = resources.displayMetrics.density
        val buttonWidth = (96 * density).toInt()
        val buttonHeight = (32 * density).toInt()
        fun addSceneButton(label: String, sceneId: Int, index: Int) {
            val button = android.widget.Button(this)
            button.text = label
            button.alpha = 0.6f
            button.textSize = 11f
            button.setOnClickListener { switchScene(sceneId) }
            val params = FrameLayout.LayoutParams(buttonWidth, buttonHeight)
            params.gravity = android.view.Gravity.TOP or android.view.Gravity.START
            params.leftMargin = (16 * density).toInt()
            params.topMargin =
                (16 * density).toInt() + index * (buttonHeight + (8 * density).toInt())
            binding.vulkanContainer.addView(button, params)
        }
        addSceneButton("Scene 1", 0, 0)
        addSceneButton("Stress Scene", 1, 1)

        onBackPressedDispatcher.addCallback(object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                finish()
            }
        })
    }

    override fun onPostCreate(savedInstanceState: Bundle?) {
        super.onPostCreate(savedInstanceState)

        // loop for submission rate and loop interval metrics from the native renderer
        lifecycleScope.launch {
            while (running.get()) {
                val fps = getCurrentFPS()
                val frameTime = getCurrentFrameTime()

                runOnUiThread {
                    binding.fps.text = String.format("SUBMISSIONS/S: %.2f", fps)
                }

                delay(1000L)
            }
        }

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
        super.onDestroy()
        running.set(false)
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
        filesDirectory: String
    )

    external fun onSurfaceCreated(sfc: Surface)
    external fun onSurfaceDestroyed(sfc: Surface)

    // input hookup
    external fun handleSticks(leftX: Float, leftY: Float, rightX: Float, rightY: Float)
    external fun handleSticksReset()

    // Runtime scene switch: 0 = original demo, 1 = stress scene. Applied at a frame boundary.
    external fun switchScene(sceneId: Int)
}
