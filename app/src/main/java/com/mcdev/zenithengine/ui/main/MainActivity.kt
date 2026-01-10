package com.mcdev.zenithengine.ui.main

import android.content.Intent
import androidx.appcompat.app.AppCompatActivity
import android.os.Bundle
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.mcdev.zenithengine.databinding.ActivityMainBinding
import com.mcdev.zenithengine.ui.activities.ZenithBackendActivity
import com.mcdev.zenithengine.ui.dialogs.DialogFactory

class MainActivity : AppCompatActivity() {

    private lateinit var binding: ActivityMainBinding

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        binding.apply {
            buttonOpenZenithBackend.setOnClickListener {
                startActivity(Intent(this@MainActivity, ZenithBackendActivity::class.java))
              //  DialogFactory.newInstance(this@MainActivity, "Teste").show(supportFragmentManager, "dialog_engine_mode")
            }
        }
    }


}