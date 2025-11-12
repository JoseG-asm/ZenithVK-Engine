package com.mcdev.zenithengine.ui.activities

import android.os.Build
import android.os.Bundle
import androidx.activity.OnBackPressedCallback
import androidx.annotation.RequiresApi
import androidx.appcompat.app.AppCompatActivity
import com.mcdev.zenithengine.databinding.ActivityEngineVulkanRendererBinding

class EngineVulkanRendererActivity : AppCompatActivity() {
    private lateinit var binding: ActivityEngineVulkanRendererBinding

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

    }

    override fun onDestroy() {
        super.onDestroy()
    }

}