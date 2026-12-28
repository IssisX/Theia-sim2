package com.issisx.theia.engine

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Context
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.MotionEvent
import android.view.PixelCopy
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.VelocityTracker
import android.view.ViewConfiguration
import kotlin.coroutines.resume
import kotlinx.coroutines.suspendCancellableCoroutine

/** The picture. The native render thread draws straight into this view's surface. */
@SuppressLint("ViewConstructor")
internal class SimSurface(context: Context, private val model: SimViewModel) : SurfaceView(context), SurfaceHolder.Callback {
    var onTap: () -> Unit = {}

    private val gestures = Gestures(model.touch, ViewConfiguration.get(context).scaledTouchSlop.toFloat()) { performClick() }
    private var velocity: VelocityTracker? = null

    init {
        holder.addCallback(this)
        contentDescription = "3D view of the collision"
    }

    override fun surfaceCreated(holder: SurfaceHolder) = Unit  // surfaceChanged always follows

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        model.attach(holder.surface, width, height, resources.displayMetrics.density, ::screen)
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        model.rescale(resources.displayMetrics.density)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) = model.detach(holder.surface)

    /** What is on the screen now: the picture and all that lies over it. Null when one of the two is not there yet. */
    private suspend fun screen(): Bitmap? {
        val window = (context as Activity).window
        if (!isAttachedToWindow || width == 0 || height == 0) return null
        val picture = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
        val controls = Bitmap.createBitmap(window.decorView.width, window.decorView.height, Bitmap.Config.ARGB_8888)
        if (!copied { PixelCopy.request(this, picture, it, handler) } || !copied { PixelCopy.request(window, controls, it, handler) }) return null
        val at = IntArray(2).also(::getLocationInWindow)
        val both = Bitmap.createBitmap(controls.width, controls.height, Bitmap.Config.ARGB_8888)
        Canvas(both).run {
            drawBitmap(picture, at[0].toFloat(), at[1].toFloat(), null)
            drawBitmap(controls, 0f, 0f, null)
        }
        picture.recycle()
        controls.recycle()
        return both
    }

    private suspend fun copied(request: (PixelCopy.OnPixelCopyFinishedListener) -> Unit): Boolean = suspendCancellableCoroutine { going ->
        try {
            request { result -> going.resume(result == PixelCopy.SUCCESS) }
        } catch (e: IllegalArgumentException) {
            going.resume(false)  // nothing has been drawn yet
        }
    }

    override fun performClick(): Boolean {
        super.performClick()
        onTap()
        return true
    }

    @SuppressLint("ClickableViewAccessibility")  // a tap ends in performClick, by way of Gestures
    override fun onTouchEvent(event: MotionEvent): Boolean {
        val tracker = velocity ?: VelocityTracker.obtain().also { velocity = it }
        tracker.addMovement(event)
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                requestUnbufferedDispatch(event)  // samples arrive as they are taken, not once per frame
                gestures.firstDown(event.x, event.y, event.eventTime)
            }
            MotionEvent.ACTION_POINTER_DOWN -> gestures.fingersChanged(event.xs(), event.ys())
            MotionEvent.ACTION_POINTER_UP ->
                gestures.fingersChanged(event.xs(without = event.actionIndex), event.ys(without = event.actionIndex))
            MotionEvent.ACTION_MOVE -> gestures.moved(event.xs(), event.ys())
            MotionEvent.ACTION_UP -> {
                tracker.computeCurrentVelocity(1000)
                gestures.lastUp(tracker.xVelocity, tracker.yVelocity, event.eventTime)
                release()
            }
            MotionEvent.ACTION_CANCEL -> {
                gestures.canceled()
                release()
            }
        }
        return true
    }

    private fun release() {
        velocity?.recycle()
        velocity = null
    }

    private fun MotionEvent.xs(without: Int = -1) = coordinates(without) { getX(it) }
    private fun MotionEvent.ys(without: Int = -1) = coordinates(without) { getY(it) }

    private inline fun MotionEvent.coordinates(without: Int, read: (Int) -> Float): FloatArray {
        val out = FloatArray(if (without < 0) pointerCount else pointerCount - 1)
        var n = 0
        for (i in 0 until pointerCount) if (i != without) out[n++] = read(i)
        return out
    }
}
