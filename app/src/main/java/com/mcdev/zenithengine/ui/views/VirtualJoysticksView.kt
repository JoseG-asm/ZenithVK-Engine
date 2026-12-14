package com.mcdev.zenithengine.ui.views

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View
import kotlin.math.hypot
import kotlin.math.min

/**
 * Two minimal translucent joysticks drawn over the SurfaceView.
 *
 * The left stick reports forward/backward and lateral strafe, the right stick reports yaw and pitch.
 * Both axes are normalized to [-1, 1] with y up-positive. Pointer assignment is based on the half of
 * the screen where the finger lands, and every pointer keeps its own stick until it lifts, so the two
 * sticks work at the same time.
 *
 * This view only captures input. Deadzone, sensitivity, speeds and the camera pose live in the native
 * CameraController, so the UI stays reusable and contains no camera policy.
 */
class VirtualJoysticksView(context: Context) : View(context) {

    interface Listener {
        fun onSticks(leftX: Float, leftY: Float, rightX: Float, rightY: Float)

        /** Called when no stick is held anymore, so the native side can zero the state. */
        fun onSticksReleased()
    }

    var listener: Listener? = null

    private val basePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeWidth = 3f
        color = Color.BLACK
    }
    private val knobPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.FILL
        color = Color.BLACK
    }

    private var baseRadius = 0f
    private var knobRadius = 0f
    private var leftCenterX = 0f
    private var leftCenterY = 0f
    private var rightCenterX = 0f
    private var rightCenterY = 0f

    private val leftOffset = floatArrayOf(0f, 0f)
    private val rightOffset = floatArrayOf(0f, 0f)
    private var leftPointerId = MotionEvent.INVALID_POINTER_ID
    private var rightPointerId = MotionEvent.INVALID_POINTER_ID

    init {
        isClickable = true
        setBackgroundColor(0x00000000)
    }

    override fun onSizeChanged(width: Int, height: Int, oldWidth: Int, oldHeight: Int) {
        super.onSizeChanged(width, height, oldWidth, oldHeight)
        baseRadius = min(width, height) * 0.11f
        knobRadius = baseRadius * 0.45f
        val inset = baseRadius * 1.6f
        leftCenterX = inset
        rightCenterX = width - inset
        leftCenterY = height - inset
        rightCenterY = height - inset
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        drawStick(canvas, leftCenterX, leftCenterY, leftOffset)
        drawStick(canvas, rightCenterX, rightCenterY, rightOffset)
    }

    private fun drawStick(canvas: Canvas, centerX: Float, centerY: Float, offset: FloatArray) {
        canvas.drawCircle(centerX, centerY, baseRadius, basePaint)
        canvas.drawCircle(centerX + offset[0] * baseRadius, centerY - offset[1] * baseRadius,
            knobRadius, knobPaint)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                assignPointer(event.getPointerId(0), event.getX(0), event.getY(0))
                dispatchSticks()
            }

            MotionEvent.ACTION_POINTER_DOWN -> {
                val index = event.actionIndex
                assignPointer(event.getPointerId(index), event.getX(index), event.getY(index))
                dispatchSticks()
            }

            MotionEvent.ACTION_MOVE -> {
                for (index in 0 until event.pointerCount) {
                    updatePointer(event.getPointerId(index), event.getX(index), event.getY(index))
                }
                dispatchSticks()
            }

            MotionEvent.ACTION_POINTER_UP -> {
                val index = event.actionIndex
                releasePointer(event.getPointerId(index))
                dispatchSticks()
            }

            MotionEvent.ACTION_UP -> {
                releasePointer(event.getPointerId(0))
                dispatchSticks()
            }

            MotionEvent.ACTION_CANCEL -> {
                reset()
            }

            else -> return false
        }
        invalidate()
        return true
    }

    /** Releases both sticks. Called on cancel, pause and focus loss so nothing stays latched. */
    fun reset() {
        leftOffset[0] = 0f
        leftOffset[1] = 0f
        rightOffset[0] = 0f
        rightOffset[1] = 0f
        leftPointerId = MotionEvent.INVALID_POINTER_ID
        rightPointerId = MotionEvent.INVALID_POINTER_ID
        listener?.onSticksReleased()
        invalidate()
    }

    override fun onDetachedFromWindow() {
        reset()
        super.onDetachedFromWindow()
    }

    private fun assignPointer(pointerId: Int, x: Float, y: Float) {
        // A stick only captures a pointer that starts inside its visual area; touches elsewhere in the
        // viewport never grab a stick. Once captured, movement tracking continues anywhere.
        val captureRadius = baseRadius * 1.4f
        val leftHit = hypot(x - leftCenterX, y - leftCenterY) <= captureRadius
        val rightHit = hypot(x - rightCenterX, y - rightCenterY) <= captureRadius
        when {
            leftHit && leftPointerId == MotionEvent.INVALID_POINTER_ID -> leftPointerId = pointerId
            rightHit && rightPointerId == MotionEvent.INVALID_POINTER_ID -> rightPointerId = pointerId
            else -> return
        }
        updatePointer(pointerId, x, y)
    }

    private fun updatePointer(pointerId: Int, x: Float, y: Float) {
        when (pointerId) {
            leftPointerId -> updateOffset(leftOffset, x, y, leftCenterX, leftCenterY)
            rightPointerId -> updateOffset(rightOffset, x, y, rightCenterX, rightCenterY)
        }
    }

    private fun releasePointer(pointerId: Int) {
        when (pointerId) {
            leftPointerId -> {
                leftOffset[0] = 0f
                leftOffset[1] = 0f
                leftPointerId = MotionEvent.INVALID_POINTER_ID
            }

            rightPointerId -> {
                rightOffset[0] = 0f
                rightOffset[1] = 0f
                rightPointerId = MotionEvent.INVALID_POINTER_ID
            }
        }
    }

    private fun updateOffset(offset: FloatArray, x: Float, y: Float, centerX: Float,
                             centerY: Float) {
        if (baseRadius <= 0f) return
        val dx = x - centerX
        val dy = centerY - y
        val distance = hypot(dx, dy)
        if (distance <= baseRadius) {
            offset[0] = dx / baseRadius
            offset[1] = dy / baseRadius
        } else {
            // Clamp to the rim so a finger outside the base still drives the axis at full deflection.
            offset[0] = dx / distance
            offset[1] = dy / distance
        }
    }

    private fun dispatchSticks() {
        listener?.onSticks(leftOffset[0], leftOffset[1], rightOffset[0], rightOffset[1])
        if (leftPointerId == MotionEvent.INVALID_POINTER_ID &&
            rightPointerId == MotionEvent.INVALID_POINTER_ID
        ) {
            listener?.onSticksReleased()
        }
    }
}
