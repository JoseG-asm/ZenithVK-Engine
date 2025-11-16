package com.mcdev.zenithengine.ui.main

import android.content.Intent
import androidx.appcompat.app.AppCompatActivity
import android.os.Bundle
import com.mcdev.zenithengine.databinding.ActivityMainBinding
import com.mcdev.zenithengine.ui.activities.FilamentBackendActivity
import com.mcdev.zenithengine.ui.activities.ZenithBackendActivity

class MainActivity : AppCompatActivity() {

    private lateinit var binding: ActivityMainBinding

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        binding.apply {
            buttonOpenZenithBackend.setOnClickListener {
                startActivity(Intent(this@MainActivity, ZenithBackendActivity::class.java))
            }

            buttonOpenFilamentBackend.setOnClickListener {
                startActivity(Intent(this@MainActivity, FilamentBackendActivity::class.java))
            }
        }
    }


}