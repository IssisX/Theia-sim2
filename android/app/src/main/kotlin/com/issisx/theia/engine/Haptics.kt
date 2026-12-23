package com.issisx.theia.engine

import android.content.Context
import android.os.VibrationAttributes
import android.os.VibrationEffect
import android.os.VibratorManager
import kotlin.math.pow
import kotlin.math.roundToInt

/** Below this shock level nothing is felt; planets that merely settle stay silent. */
private const val QUIET = 0.10f

/** Vibration strength, 0..255, for a shock level between 0 and 1. */
internal fun rumbleAmplitude(level: Float): Int {
    val x = ((level - QUIET) / (1f - QUIET)).coerceIn(0f, 1f)
    return if (x > 0f) (12 + 150 * x.pow(1.6f)).roundToInt() else 0  // also for NaN
}

/** Milliseconds and strengths of a collision that hits hard and dies away. */
internal fun blowSteps(strength: Float): Pair<LongArray, IntArray> {
    val peak = 90 + 165 * strength.coerceIn(0f, 1f)
    val falloff = floatArrayOf(1f, 0.55f, 0.78f, 0.42f, 0.24f, 0.11f)
    val timings = longArrayOf(70, 30, 60, 90, 110, 140)
    return timings to IntArray(falloff.size) { (peak * falloff[it]).roundToInt().coerceIn(1, 255) }
}

/** Collisions are felt as a blow, matter grinding on as a rumble that follows the shock heating. */
internal class Haptics(context: Context) {
    private val vibrator = context.getSystemService(VibratorManager::class.java).defaultVibrator
    private val graded = vibrator.hasAmplitudeControl()
    private val collisions = VibrationAttributes.createForUsage(VibrationAttributes.USAGE_MEDIA)
    private val controls = VibrationAttributes.createForUsage(VibrationAttributes.USAGE_TOUCH)
    private var felt = -1
    private var busyUntil = 0L
    private var rumbling = false

    /** Call on every frame while time moves. [pulses] counts the collisions so far. */
    fun follow(nowMs: Long, level: Float, pulses: Int, strength: Float) {
        val hit = felt in 0 until pulses
        felt = pulses
        if (hit) {
            val (timings, amplitudes) = blowSteps(strength)
            vibrator.vibrate(
                if (graded) VibrationEffect.createWaveform(timings, amplitudes, -1)
                else VibrationEffect.createPredefined(VibrationEffect.EFFECT_HEAVY_CLICK),
                collisions,
            )
            busyUntil = nowMs + timings.sum()
            rumbling = false
        } else if (graded && nowMs >= busyUntil) {
            val amplitude = rumbleAmplitude(level)
            if (amplitude > 0) {
                // Each piece outlasts the wait for the next one, so the rumble has no gaps.
                vibrator.vibrate(VibrationEffect.createOneShot(RUMBLE_MS + 40, amplitude), collisions)
                busyUntil = nowMs + RUMBLE_MS
                rumbling = true
            } else {
                rumbling = false
            }
        }
    }

    /** Time stopped or the app went away. */
    fun rest() {
        if (rumbling || busyUntil > 0) vibrator.cancel()
        rumbling = false
        busyUntil = 0
        felt = -1
    }

    fun tick() = vibrator.vibrate(VibrationEffect.createPredefined(VibrationEffect.EFFECT_TICK), controls)
    fun click() = vibrator.vibrate(VibrationEffect.createPredefined(VibrationEffect.EFFECT_CLICK), controls)

    private companion object {
        const val RUMBLE_MS = 80L
    }
}
