package com.issisx.theia.engine

import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicIntegerArray
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * The sound of a collision, made from what the solver measures. A hit is one deep blow that falls in pitch, the harder
 * the lower, with the crack of breaking rock on top. The shock fronts behind it roar for as long as they are strong.
 * Both echo in a wide space. Nothing here is recorded, and nothing is allocated while it plays.
 */
internal class Thunder(rate: Int) {
    /** Strength of the shock fronts right now, 1 = a usual impact. */
    @Volatile var force = 0f

    private val dt = 1f / rate
    private val strengths = AtomicIntegerArray(8)  // of the last hits, as bits
    private val hits = AtomicInteger()
    @Volatile private var dropped = 0
    private var begun = 0  // of the hits, by the thread that plays

    /** Something hit something, 1 = a usual impact. Always from the same thread, which need not be the one that plays. */
    fun hit(strength: Float) {
        val n = hits.get()
        strengths.set(n % strengths.length(), strength.toRawBits())
        hits.set(n + 1)
    }

    /** Hits that nobody has heard yet no longer count. */
    fun drop() {
        dropped = hits.get()
    }

    private class Blow {
        var strength = 0f
        var turn = 0f  // of its tone, 0 to 1
        var rough = 0f
        var crack = 0f
        val left = FloatArray(LASTS.size)  // what is left of 1 after each of these times
        val over get() = left[LONGEST] < 1e-4f
    }

    private val blows = Array(4) { Blow() }
    private val keeps = FloatArray(LASTS.size) { exp(-dt / LASTS[it]) }

    private var felt = 0f      // the force without its jumps
    private var usual = 0f     // its average of the last seconds
    private var level = 0f     // of the roar
    private var swell = 1f     // rock does not fall evenly
    private var swellTo = 1f
    private var swellFor = 0f
    private val left = FloatArray(2)
    private val right = FloatArray(2)

    private val echoes = Array(ECHOES.size) { FloatArray((ECHOES[it] * rate).toInt()) }
    private val echoKeeps = FloatArray(ECHOES.size) { 10f.pow(-3 * ECHOES[it] / ECHO_LASTS) }
    private val echoAt = IntArray(ECHOES.size)
    private val echoDull = FloatArray(ECHOES.size)
    private val back = FloatArray(ECHOES.size)

    private var slowLeft = 0f
    private var slowRight = 0f
    private var gain = 0f
    private var silentFor = 1f
    private var fresh = true
    private var seed = 0x2545F491

    private fun noise(): Float {
        seed = seed xor (seed shl 13)
        seed = seed xor (seed ushr 17)
        seed = seed xor (seed shl 5)
        return seed * 4.656613e-10f
    }

    /** Share of a step toward a value that is taken in [span] seconds when all but a third of it takes [time]. */
    private fun step(time: Float, span: Float = dt) = 1 - exp(-span / time)

    /** The same for a filter that lets through what is slower than [hertz]. */
    private fun pass(hertz: Float) = 1 - exp(-TURN * hertz * dt)

    /**
     * The next [frames] pairs of samples, left and right. While time stands still, [on] is false and what is still to
     * be heard fades at once. False when there is nothing to hear.
     */
    fun render(out: FloatArray, frames: Int, on: Boolean): Boolean {
        val n = hits.get()
        begun = maxOf(begun, if (on) dropped else n, n - blows.size)
        while (begun < n) begin(Float.fromBits(strengths.get(begun++ % strengths.length())).coerceIn(0f, 1.2f))
        val span = frames * dt
        val now = if (on) force else 0f
        if (on && fresh) {  // begins in the middle of a run: what goes on there is nothing new
            felt = now
            usual = now
            fresh = false
        }
        felt += (now - felt) * step(if (now > felt) 0.03f else 0.25f, span)
        usual += (felt - usual) * step(3f, span)
        // The ear gets used to what stays. Only a strong front goes on rumbling under it.
        var power = maxOf(felt - 0.9f * usual, 0.35f * (felt - 0.25f), 0f)
        for (b in blows) power = maxOf(power, 0.75f * b.strength * (1 - b.left[SHAKE_BEGINS]) * b.left[SHAKE])
        if (silentFor > 0.3f) {
            if (!on || power < 0.02f) {
                out.fill(0f, 0, 2 * frames)
                if (!on) forget()
                return false
            }
            gain = 1f
        }

        val loud = 8.4f * power.pow(0.8f)
        val dark = pass(130 + 620 * min(power, 1f))
        val levelStep = step(0.02f)
        val swellStep = step(0.03f)
        val echoStep = pass(1100f)
        val slowStep = pass(20f)
        val gainStep = step(if (on) 0.01f else 0.03f)
        var loudest = 0f
        for (i in 0 until frames) {
            level += (loud - level) * levelStep
            swellFor -= dt
            if (swellFor <= 0) {
                swellFor = 0.095f + 0.045f * noise()
                swellTo = 0.35f + 1.5f * noise().let { it * it }
            }
            swell += (swellTo - swell) * swellStep

            var struck = 0f
            for (b in blows) if (!b.over) struck += next(b)
            val both = 0.6f * noise()
            val roar = level * swell
            var l = struck + roar * low(left, both + 0.8f * noise(), dark)
            var r = struck + roar * low(right, both + 0.8f * noise(), dark)

            var sum = 0f
            for (k in back.indices) {
                echoDull[k] += (echoes[k][echoAt[k]] - echoDull[k]) * echoStep
                back[k] = echoDull[k] * echoKeeps[k]
                sum += back[k]
            }
            val into = 0.15f * (l + r)
            for (k in back.indices) {
                echoes[k][echoAt[k]] = (if (k % 2 == 1) -into else into) + back[k] - 0.5f * sum
                if (++echoAt[k] == echoes[k].size) echoAt[k] = 0
            }
            l += 0.9f * (back[0] - back[2])
            r += 0.9f * (back[1] - back[3])

            slowLeft += (l - slowLeft) * slowStep
            slowRight += (r - slowRight) * slowStep
            gain += ((if (on) 1f else 0f) - gain) * gainStep
            l = gain * bend(0.95f * (l - slowLeft))
            r = gain * bend(0.95f * (r - slowRight))
            out[2 * i] = l
            out[2 * i + 1] = r
            loudest = maxOf(loudest, abs(l), abs(r))
        }
        silentFor = if (loudest > 1e-4f) 0f else silentFor + span
        return true
    }

    private fun begin(strength: Float) {
        val b = blows.minBy { it.left[LONGEST] }
        b.strength = strength
        b.turn = 0f
        b.rough = 0f
        b.crack = 0f
        b.left.fill(1f)
        silentFor = 0f
    }

    /** The next sample of a blow. */
    private fun next(b: Blow): Float {
        val e = b.left
        val s = b.strength
        for (k in e.indices) e[k] *= keeps[k]
        val deep = (60 - 27 * min(s, 1f)) * (0.82f + 0.18f * e[SINK])
        b.turn += (deep + (190 - 60 * s - deep) * e[FALL]) * dt
        if (b.turn >= 1) b.turn -= 1f
        val tone = sin(TURN * b.turn) * (1 - e[BEGIN]) * (0.72f * e[BODY] + 0.30f * e[LONGEST]) * (0.35f + 0.65f * s) * sqrt(s)
        val sharp = TURN * (350 + 5200 * e[DULL]) * dt
        val open = sharp / (1 + 0.6f * sharp)
        b.rough += (noise() - b.rough) * open
        b.crack += (b.rough - b.crack) * open
        // Bent more to one side than to the other: a small speaker that cannot play the tone still plays its overtones.
        return 0.55f * (bend(5.5f * tone + 0.45f) - BENT) + 1.5f * b.crack * s * (0.9f * e[SNAP] + 0.45f * e[RUBBLE])
    }

    private fun low(state: FloatArray, x: Float, open: Float): Float {
        state[0] += (x - state[0]) * open
        state[1] += (state[0] - state[1]) * open
        return state[1]
    }

    private fun forget() {
        if (fresh) return
        fresh = true
        level = 0f
        for (b in blows) b.left.fill(0f)
        for (e in echoes) e.fill(0f)
        echoDull.fill(0f)
    }

    private companion object {
        const val TURN = (2 * PI).toFloat()

        // Seconds in which the parts of a blow die away, and how long it takes to begin.
        val LASTS = floatArrayOf(0.0025f, 0.34f, 1.25f, 0.075f, 0.7f, 0.025f, 0.05f, 0.4f, 0.9f, 0.05f)
        const val BEGIN = 0
        const val BODY = 1
        const val LONGEST = 2
        const val FALL = 3
        const val SINK = 4
        const val DULL = 5
        const val SNAP = 6
        const val RUBBLE = 7
        const val SHAKE = 8
        const val SHAKE_BEGINS = 9

        val ECHOES = floatArrayOf(0.0613f, 0.0789f, 0.0971f, 0.1187f)  // seconds
        const val ECHO_LASTS = 3.4f

        /** Lets quiet sounds through as they are and never goes beyond 1. */
        fun bend(x: Float): Float {
            if (x >= 3) return 1f
            if (x <= -3) return -1f
            return x * (27 + x * x) / (27 + 9 * x * x)
        }

        val BENT = bend(0.45f)
    }
}
