package com.mcdev.zenithengine.ui.activities

import android.os.Build
import android.os.Bundle
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceHolder.*
import android.view.SurfaceView
import androidx.activity.OnBackPressedCallback
import androidx.annotation.RequiresApi
import androidx.appcompat.app.AppCompatActivity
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
    private var running : AtomicBoolean = AtomicBoolean(false);

    // surface view where were render
    private lateinit var surfaceView: SurfaceView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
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
            }

            override fun surfaceCreated(holder: SurfaceHolder) {
                lifecycleScope.launch {
                    // in new thread
                    onSurfaceCreated(holder.surface)

                    // render is running now
                    running.set(true)
                }
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                onSurfaceDestroyed(holder.surface)
            }
        })
        //surfaceView.holder.setFixedSize(1280, 720)

        setContentView(surfaceView)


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
            while (running.acquire) {
                val fps = getCurrentFPS()
                val frameTime = getCurrentFrameTime()
                binding.fps.text = String.format("FPS: %.2f, FRAMETIME: %.10f", fps, frameTime)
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
    external fun onSurfaceCreated(sfc: Surface)
    external fun onSurfaceDestroyed(sfc: Surface)
}