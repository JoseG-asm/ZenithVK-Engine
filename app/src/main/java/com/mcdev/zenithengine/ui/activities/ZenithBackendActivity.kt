package com.mcdev.zenithengine.ui.activities

import android.os.Build
import android.os.Bundle
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceHolder.*
import android.view.SurfaceView
import android.view.WindowInsets
import android.widget.FrameLayout
import androidx.activity.OnBackPressedCallback
import androidx.activity.enableEdgeToEdge
import androidx.annotation.RequiresApi
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.lifecycleScope
import com.mcdev.zenithengine.databinding.ActivityZenithBackendBinding
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.util.concurrent.atomic.AtomicBoolean

class ZenithBackendActivity : AppCompatActivity() {
    private lateinit var binding: ActivityZenithBackendBinding

    /**
     * engine is running
     */
    private var running : AtomicBoolean = AtomicBoolean(true);

    // surface view where were render
    private lateinit var surfaceView: SurfaceView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        enableEdgeToEdge()

        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsets.Type.systemBars())
        controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE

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
                lifecycleScope.launch {
                    onSurfaceChanged(holder.surface, format, width, height)

                    // render is running now
                    running.set(true)
                }
            }

            override fun surfaceCreated(holder: SurfaceHolder) {
                lifecycleScope.launch {
                    // in new thread
                    onSurfaceCreated(holder.surface)
                }
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                onSurfaceDestroyed(holder.surface)
            }
        })
        //surfaceView.holder.setFixedSize(1280, 720)
        binding.vulkanContainer.addView(surfaceView, FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT,
            FrameLayout.LayoutParams.MATCH_PARENT
        ))

        onBackPressedDispatcher.addCallback(object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                finish()
            }
        })
    }

    @RequiresApi(Build.VERSION_CODES.O)
    override fun onPostCreate(savedInstanceState: Bundle?) {
        super.onPostCreate(savedInstanceState)

        // loop for update fps and frametime metrics from native renderer
        lifecycleScope.launch {
            while (running.get()) {
                val fps = getCurrentFPS()
                val frameTime = getCurrentFrameTime()

                runOnUiThread {
                    binding.fps.text = String.format("FPS: %.2f", fps)
                }

                delay(1000L)
            }
        }

    }

    override fun onDestroy() {
        super.onDestroy()
        running.set(false)
    }

    // renderer native functions

    // metrics
    external fun getCurrentFPS() : Float
    external fun getCurrentFrameTime() : Float

    // surface hookup
    external fun onSurfaceChanged(sfc: Surface, format: Int, width: Int, height: Int)
    external fun onSurfaceCreated(sfc: Surface)
    external fun onSurfaceDestroyed(sfc: Surface)
}