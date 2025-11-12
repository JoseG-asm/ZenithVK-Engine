package com.mcdev.zenithengine

import android.content.Intent
import androidx.appcompat.app.AppCompatActivity
import android.os.Bundle
import android.util.Log
import android.widget.TextView
import com.mcdev.zenithengine.databinding.ActivityMainBinding
import com.mcdev.zenithengine.ui.activities.EngineVulkanRendererActivity

class MainActivity : AppCompatActivity() {

    private lateinit var binding: ActivityMainBinding

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        binding.apply {
            buttonOpenEngineActivity.setOnClickListener {
                startActivity(Intent(this@MainActivity, EngineVulkanRendererActivity::class.java))
            }
        }
    }


}