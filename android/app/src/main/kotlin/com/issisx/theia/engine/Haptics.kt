package com.issisx.theia.engine

import android.content.Context
import android.os.VibrationAttributes
import android.os.VibrationEffect
import android.os.VibratorManager
import kotlin.math.roundToInt

/** Milliseconds and strengths of a collision that hits hard and dies away. */
internal fun blowSteps(strength: Float): Pair<LongArray, IntArray> {
    val peak = 90 + 165 * strength.coerceIn(0f, 1f)
    val falloff = floatArrayOf(1f, 0.55f, 0.78f, 0.42f, 0.24f, 0.11f)
    val timings = longArrayOf(70, 30, 60, 90, 110, 140)
    return timings to IntArray(falloff.size) { (peak * falloff[it]).roundToInt().coerceIn(1, 255) }
}

/**
 * Every collision is felt once, as a blow of half a second. What follows it stays silent: with many
 * particles that takes minutes of real time.
 */
internal class Haptics(context: Context) {
    private val vibrator = context.getSystemService(VibratorManager::class.java).defaultVibrator
    private val graded = vibrator.hasAmplitudeControl()
    private val collisions = VibrationAttributes.createForUsage(VibrationAttributes.USAGE_MEDIA)
    private val controls = VibrationAttributes.createForUsage(VibrationAttributes.USAGE_TOUCH)
    private var felt = -1

    /** Call on every frame while time moves. [pulses] counts the collisions so far. */
    fun follow(pulses: Int, strength: Float) {
        val hit = felt in 0 until pulses
        felt = pulses
        if (!hit) return
        val (timings, amplitudes) = blowSteps(strength)
        vibrator.vibrate(
            if (graded) VibrationEffect.createWaveform(timings, amplitudes, -1)
            else VibrationEffect.createPredefined(VibrationEffect.EFFECT_HEAVY_CLICK),
            collisions,
        )
    }

    /** Time stopped or the app went away. */
    fun rest() {
        if (felt >= 0) vibrator.cancel()
        felt = -1
    }

    fun tick() = vibrator.vibrate(VibrationEffect.createPredefined(VibrationEffect.EFFECT_TICK), controls)
    fun click() = vibrator.vibrate(VibrationEffect.createPredefined(VibrationEffect.EFFECT_CLICK), controls)
}
