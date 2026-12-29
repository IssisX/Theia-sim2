package com.issisx.theia.engine

import kotlin.math.hypot

/**
 * Turns fingers into camera and slingshot input: one finger orbits or aims, two or more zoom and
 * pan. After a pinch the last finger does nothing, so lifting two fingers never spins the view.
 * A finger that leaves soon and has stayed within [slop] pixels was a tap.
 */
internal class Gestures(private val output: Output, private val slop: Float = 0f, private val onTap: () -> Unit = {}) {
    interface Output {
        fun down(x: Float, y: Float)
        fun move(x: Float, y: Float)
        /** Speed at which the finger left, in pixels per second, and whether all of it was a tap. */
        fun up(vx: Float, vy: Float, tapped: Boolean)
        fun pinch(scale: Float, dx: Float, dy: Float)
    }

    private enum class Phase { NONE, SINGLE, MULTI, SPENT }

    private var phase = Phase.NONE
    private var centerX = 0f
    private var centerY = 0f
    private var span = 0f
    private var downX = 0f
    private var downY = 0f
    private var downAt = 0L
    private var still = false

    fun firstDown(x: Float, y: Float, atMillis: Long = 0) {
        phase = Phase.SINGLE
        downX = x
        downY = y
        downAt = atMillis
        still = true
        output.down(x, y)
    }

    /** The set of fingers changed; [xs] and [ys] hold those still down. */
    fun fingersChanged(xs: FloatArray, ys: FloatArray) {
        if (phase == Phase.SINGLE) output.up(0f, 0f, false)
        if (xs.size >= 2) {
            phase = Phase.MULTI
            measure(xs, ys)
        } else {
            phase = Phase.SPENT
        }
    }

    fun moved(xs: FloatArray, ys: FloatArray) {
        when (phase) {
            Phase.SINGLE -> {
                if (hypot(xs[0] - downX, ys[0] - downY) > slop) still = false
                output.move(xs[0], ys[0])
            }
            Phase.MULTI -> {
                val x = centerX
                val y = centerY
                val s = span
                measure(xs, ys)
                output.pinch(if (s > MIN_SPAN && span > MIN_SPAN) span / s else 1f, centerX - x, centerY - y)
            }
            else -> Unit
        }
    }

    fun lastUp(vx: Float, vy: Float, atMillis: Long = Long.MAX_VALUE) {
        val tapped = phase == Phase.SINGLE && still && atMillis - downAt <= TAP_MILLIS
        // A tap must not set the view spinning.
        if (phase == Phase.SINGLE) output.up(if (tapped) 0f else vx, if (tapped) 0f else vy, tapped)
        phase = Phase.NONE
        if (tapped) onTap()
    }

    /** The system took the touch away. */
    fun canceled() {
        if (phase == Phase.SINGLE) output.up(0f, 0f, false)
        phase = Phase.NONE
    }

    private fun measure(xs: FloatArray, ys: FloatArray) {
        centerX = xs.average().toFloat()
        centerY = ys.average().toFloat()
        span = xs.indices.sumOf { hypot((xs[it] - centerX).toDouble(), (ys[it] - centerY).toDouble()) }.toFloat() / xs.size
    }

    private companion object {
        /** Pixels; below this the ratio of two spans is noise. */
        const val MIN_SPAN = 8f
        const val TAP_MILLIS = 300L
    }
}
