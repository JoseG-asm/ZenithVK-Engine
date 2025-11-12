package com.mcdev.zenithengine.engine.core.vulkan

import android.annotation.SuppressLint
import android.content.Context
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import kotlin.math.*

class EngineVulkanRendererSurface(context: Context, attributeSet: AttributeSet) :
    SurfaceView(context, attributeSet), SurfaceHolder.Callback2 {

    var rendererRunning = false

    init {
        setZOrderOnTop(false)
        setZOrderMediaOverlay(false)

        isFocusable = true
        isClickable = true
        isFocusableInTouchMode = true

        holder.addCallback(this)
    }

    override fun surfaceRedrawNeeded(holder: SurfaceHolder) {}

    override fun surfaceChanged(
        holder: SurfaceHolder,
        format: Int,
        width: Int,
        height: Int
    ) {}

    override fun surfaceCreated(holder: SurfaceHolder) {
        Thread {
            onSurfaceCreated(holder.surface)
            rendererRunning = true
        }.start()
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        onSurfaceDestroyed(holder.surface)
    }


    private var lastX = 0f
    private var lastY = 0f
    private var yaw = 0f
    private var pitch = 20f
    private var distance = 3.5f
    private val sensitivity = 0.4f
    private var rotating = false
    private var lastDistance = 0f

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                if (event.pointerCount == 1) {
                    lastX = event.x
                    lastY = event.y
                    rotating = true
                }
            }

            MotionEvent.ACTION_POINTER_DOWN -> {
                if (event.pointerCount == 2) {
                    lastDistance = getDistance(event)
                    rotating = false
                }
            }

            MotionEvent.ACTION_MOVE -> {
                when (event.pointerCount) {
                    1 -> if (rotating) {
                        val dx = event.x - lastX
                        val dy = event.y - lastY
                        lastX = event.x
                        lastY = event.y

                        yaw = (yaw + dx * sensitivity) % 360f
                        pitch -= dy * sensitivity
                        updateCameraOrbit()
                    }

                    2 -> {
                        val newDistance = getDistance(event)
                        val scale = newDistance / lastDistance
                        lastDistance = newDistance
                        distance /= scale
                        distance = distance.coerceIn(1.5f, 10f)
                        updateCameraOrbit()
                    }
                }
            }

            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> rotating = false
        }
        return true
    }

    private fun getDistance(event: MotionEvent): Float {
        if (event.pointerCount < 2) return 0f
        val dx = event.getX(0) - event.getX(1)
        val dy = event.getY(0) - event.getY(1)
        return sqrt(dx * dx + dy * dy)
    }

    private fun updateCameraOrbit() {
        val radYaw = Math.toRadians(yaw.toDouble())
        val radPitch = Math.toRadians(pitch.toDouble())

        val x = (distance * cos(radPitch) * sin(radYaw)).toFloat()
        val y = (distance * sin(radPitch)).toFloat()
        val z = (distance * cos(radPitch) * cos(radYaw)).toFloat()

        updateCameraPositon(x, y, z)
    }

    external fun updateCameraPositon(x: Float, y: Float, z: Float)
    external fun onSurfaceCreated(sfc: Surface)
    external fun onSurfaceDestroyed(sfc: Surface)
}
