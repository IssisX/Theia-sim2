package com.issisx.theia.engine

import android.content.Context
import android.os.VibrationAttributes
import android.os.VibrationEffect
import android.os.VibratorManager
import kotlin.math.exp
import kotlin.math.roundToInt

/**
 * Milliseconds and strengths of a collision: the blow, and an uneven rumble that dies away. The harder it hits, the
 * stronger and longer, from a third of a second to a little over one.
 */
internal fun blowSteps(strength: Float): Pair<LongArray, IntArray> {
    val s = strength.coerceIn(0f, 1f)
    val timings = mutableListOf<Long>()
    val amplitudes = mutableListOf<Int>()
    while (true) {
        val peak = (95 + 160 * s) * exp(-timings.sum() / (150 + 350 * s))
        if (peak < 20) return timings.toLongArray() to amplitudes.toIntArray()
        val on = 90L - timings.size * 5 % 35
        timings += listOf(on, on / 2)
        amplitudes += listOf(peak.roundToInt(), (0.4f * peak).roundToInt())
    }
}

/**
 * Every collision is felt once. What follows it stays silent: with many particles that takes minutes of
 * real time.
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
