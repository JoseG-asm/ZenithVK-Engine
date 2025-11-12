package com.mcdev.zenithengine.ui.activities

import android.os.Build
import android.os.Bundle
import androidx.activity.OnBackPressedCallback
import androidx.annotation.RequiresApi
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import com.mcdev.zenithengine.databinding.ActivityEngineVulkanRendererBinding
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

class EngineVulkanRendererActivity : AppCompatActivity() {
    private lateinit var binding: ActivityEngineVulkanRendererBinding
    private var running = true;

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        binding = ActivityEngineVulkanRendererBinding.inflate(layoutInflater)
        setContentView(binding.root)

        onBackPressedDispatcher.addCallback(object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                finish()
            }
        })
    }

    @RequiresApi(Build.VERSION_CODES.O)
    override fun onPostCreate(savedInstanceState: Bundle?) {
        super.onPostCreate(savedInstanceState)

        lifecycleScope.launch {
            while (running) {
                val fps = getCurrentFPS()
                val frameTime = getCurrentFrameTime()
                binding.fps.text = String.format("FPS: %.2f, FRAMETIME: %.10f", fps, frameTime)
                delay(1000L)
            }
        }

    }

    override fun onDestroy() {
        super.onDestroy()
        running = false
    }

    external fun getCurrentFPS() : Float
    external fun getCurrentFrameTime() : Float
}