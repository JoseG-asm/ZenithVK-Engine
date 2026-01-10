package com.mcdev.zenithengine

import android.app.Application
import android.content.Context
import android.content.res.AssetManager
import android.util.Log
import java.io.File

class ZenithApplication() : Application() {
    companion object {
        init {
            System.loadLibrary("zenithengine")
        }

        var _application: ZenithApplication? = null
        val application get() = _application!!
    }

    override fun onCreate() {
        super.onCreate()
        _application = this
        copyAssetToFilesFlat(this, "shaders/triangle.vert.spv")
        copyAssetToFilesFlat(this, "shaders/triangle.frag.spv")
        copyAssetToFilesFlat(this, "textures/statue.jpg")
        copyAssetToFilesFlat(this, "textures/grass.jpg")
        copyAssetToFilesFlat(this, "textures/dummy.jpg")
    }

    fun copyAssetToFilesFlat(context: Context, assetPath: String) {
        val input = context.assets.open(assetPath)

        val fileName = assetPath.substringAfterLast('/')

        val outFile = File(context.filesDir, fileName)

        input.use { inputStream ->
            outFile.outputStream().use { outputStream ->
                inputStream.copyTo(outputStream)
            }
        }

        Log.d("AssetCopy", "Copiado para: ${outFile.absolutePath}")
        Log.d("AssetCopy", "Tamanho: ${outFile.length()}")
    }




}