package com.issisx.theia.ui

import com.issisx.theia.model.ImpactParams
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.log10
import kotlin.math.pow
import kotlin.math.round
import kotlin.math.roundToInt

/** The arithmetic behind the sliders, steppers and timeline, free of any Compose types. */

/**
 * A parameter's slider. [curve] above 1 gives the low end more travel;
 * [stepAt] is the grid that values snap to and that the steppers move by.
 */
internal class Scale(
    val range: ClosedFloatingPointRange<Float>,
    val curve: Float = 1f,
    val stepAt: (Float) -> Float,
) {
    private val span get() = range.endInclusive - range.start

    fun fraction(value: Float): Float =
        ((value - range.start) / span).coerceIn(0f, 1f).pow(1f / curve)

    fun value(fraction: Float): Float = snap(range.start + span * fraction.coerceIn(0f, 1f).pow(curve))

    fun snap(value: Float): Float {
        val v = value.coerceIn(range.start, range.endInclusive)
        val step = stepAt(v)
        return clean((v / step).roundToInt() * step).coerceIn(range.start, range.endInclusive)
    }

    /** One press of − or +: the next grid value in that direction, stopping at the limits. */
    fun step(value: Float, direction: Int): Float {
        if (direction == 0) return value
        // Just below a boundary the finer step applies, so that stepping down and up is symmetric.
        val step = stepAt(if (direction < 0) value - 1e-3f else value)
        val units = value / step
        val next = if (direction > 0) floor(units + 1e-3f) + 1 else -floor(-units + 1e-3f) - 1
        return clean(next * step).coerceIn(range.start, range.endInclusive)
    }

    fun canStep(value: Float, direction: Int): Boolean =
        if (direction > 0) value < range.endInclusive - 1e-4f else value > range.start + 1e-4f

    private fun clean(v: Float): Float = (v * 1000f).roundToInt() / 1000f
}

internal val ANGLE_SCALE = Scale(ImpactParams.ANGLE) { 1f }
/** Squared: between 1 and 1.2 times escape speed a hundredth matters more than at 3 times. */
internal val VELOCITY_SCALE = Scale(ImpactParams.VELOCITY, curve = 2f) { 0.01f }
internal val MASS_SCALE = Scale(ImpactParams.MASS_RATIO) { 0.01f }
internal val CORE_SCALE = Scale(ImpactParams.CORE_FRACTION) { 0.01f }
internal val SPIN_SCALE = Scale(ImpactParams.SPIN) { 0.5f }

/** Cubed, so the default of 500 sits near the middle of 0..5000. */
internal val COOLING_SCALE = Scale(ImpactParams.COOLING, curve = 3f) { v ->
    when {
        v < 100f -> 10f
        v < 1000f -> 50f
        else -> 250f
    }
}

// Of scenes. Masses go by their powers of ten, a tenth of one to the next in two steps.

/** Closest pass over the distance at which the hole tears. Below its start a hole near a planet takes in more than it would. */
internal val NEAR_STAR_SCALE = Scale(0.02f..1.8f, curve = 2f) { 0.01f }
internal val NEAR_PLANET_SCALE = Scale(0.08f..1.8f, curve = 2f) { 0.01f }
/** Speed of a pass at its start, and of two stars at the hit, both over the one with which they would never come back. */
internal val PASS_SPEED_SCALE = Scale(0.1f..2f) { 0.01f }
internal val HIT_SPEED_SCALE = Scale(0.5f..6f, curve = 2f) { 0.01f }
/** 10 to 10 million Suns. */
internal val HOLE_SCALE = Scale(1f..7f) { 0.05f }
/** Near planets, one Earth to 3 million of them, which is 10 Suns. */
internal val LIGHT_HOLE_SCALE = Scale(0f..6.5f) { 0.05f }
/** 0.1 to 60 Suns. */
internal val STAR_SCALE = Scale(-1f..1.778f) { 0.05f }
/** 0.01 to 8 Earths. */
internal val PLANET_SCALE = Scale(-2f..0.9f) { 0.05f }

/** Where a mass stands on one of these. */
internal fun Scale.powerOf(mass: Double): Float = snap(log10(mass).toFloat())

/** The mass there, with the two digits that count. */
internal fun massAt(power: Float): Double {
    val step = 10.0.pow(floor(power + 1e-4) - 1)
    return round(10.0.pow(power.toDouble()) / step) * step
}

/**
 * Whether a window gets the open layout. Shape decides, not size: the open Fold is nearly square and the
 * cover screen is tall and narrow at every screen zoom. Large tall windows, such as a tablet's, have the
 * room as well.
 */
internal fun isOpenShape(width: Int, height: Int, pxPerDp: Float): Boolean =
    width >= 0.7f * height || minOf(width, height) >= 600 * pxPerDp

/** As fast as the phone goes. */
internal const val FULL_PACE = 1000f

private val PACE_STOPS = listOf(
    0.02f, 0.05f, 0.1f, 0.15f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1f, 1.25f, 1.5f, 1.75f, 2f, 2.5f, 3f, 3.5f, 4f,
    5f, 6f, 8f, 10f,
)

/**
 * The paces the slider offers when the phone can do [reach]: every one that it can hold, then full
 * speed. So moving the slider always changes something, whatever the particle count.
 */
internal fun paceStops(reach: Double): List<Float> =
    PACE_STOPS.filter { if (reach > 0) it < 0.93 * reach else it <= 4f } + FULL_PACE

internal val REPLAY_SPEEDS = listOf(0.1f, 0.25f, 0.5f, 1f, 2f, 4f)

/** Where [speed] sits on a slider with these [stops]; at the end when the phone cannot reach it. */
internal fun paceFraction(speed: Float, stops: List<Float>): Float =
    if (stops.size < 2) 1f else (stops.indexOfFirst { it >= speed * 0.999f }.takeIf { it >= 0 } ?: stops.lastIndex) / stops.lastIndex.toFloat()

internal fun paceFromFraction(fraction: Float, stops: List<Float>): Float =
    stops[(fraction.coerceIn(0f, 1f) * stops.lastIndex).roundToInt()]

/** Simulated hours per real second at a pace of 1×. */
private const val HOURS_PER_SECOND = 0.2

/** The pace the phone reaches, when that is clearly less than [asked]; null while it keeps up. */
internal fun reachedPace(rate: Double, asked: Float): Float? =
    (rate / HOURS_PER_SECOND).toFloat().takeIf { it > 0f && it < 0.9f * abs(asked) }

// Particle slider: the choices, evenly spaced.

internal fun particleFraction(count: Int): Float =
    ImpactParams.run { PARTICLE_CHOICES.indexOf(nearestChoice(count)) / (PARTICLE_CHOICES.size - 1f) }

internal fun particlesFromFraction(fraction: Float): Int =
    ImpactParams.PARTICLE_CHOICES.run { this[(fraction.coerceIn(0f, 1f) * (size - 1)).roundToInt()] }

// Timeline

/** Hours under a touch at [x] on a bar [width] wide. */
internal fun hoursAt(x: Float, width: Float, endHours: Double): Double =
    if (width <= 0f || endHours <= 0.0) 0.0 else (x / width).coerceIn(0f, 1f) * endHours

/** How much a drag is slowed when the finger is [distanceDp] above or below the bar. */
internal fun scrubFactor(distanceDp: Float): Float = when {
    distanceDp <= 24f -> 1f
    distanceDp <= 88f -> 0.25f
    else -> 0.1f
}

/** The new time after the finger moved [dx] pixels sideways while slowed by [factor]. */
internal fun scrubStep(hours: Double, dx: Float, width: Float, endHours: Double, factor: Float): Double {
    if (width <= 0f || endHours <= 0.0) return 0.0
    return (hours + dx.toDouble() / width * endHours * factor).coerceIn(0.0, endHours)
}

/**
 * Left edges for labels that should sit centered on [centers] (ascending) without
 * overlapping each other or leaving 0..[total].
 */
internal fun placeLabels(centers: List<Float>, widths: List<Float>, total: Float, gap: Float): List<Float> {
    val left = FloatArray(centers.size)
    var edge = 0f
    for (i in centers.indices) {
        left[i] = maxOf(centers[i] - widths[i] / 2f, edge)
        edge = left[i] + widths[i] + gap
    }
    var limit = total
    for (i in centers.indices.reversed()) {
        left[i] = maxOf(0f, minOf(left[i], limit - widths[i]))
        limit = left[i] - gap
    }
    return left.toList()
}

/**
 * Which bookmarks get a label when not all fit in [total]: the strongest first,
 * returned in time order.
 */
internal fun fittingLabels(strengths: List<Float>, widths: List<Float>, total: Float, gap: Float): List<Int> {
    var used = -gap
    val chosen = ArrayList<Int>()
    for (i in strengths.indices.sortedByDescending { strengths[it] }) {
        if (used + gap + widths[i] <= total) {
            used += gap + widths[i]
            chosen.add(i)
        }
    }
    return chosen.sorted()
}

/** The bookmark within [reach] pixels of a tap, or -1. */
internal fun nearestMark(x: Float, marks: List<Float>, reach: Float): Int {
    var best = -1
    var bestDistance = reach
    for (i in marks.indices) {
        val d = abs(marks[i] - x)
        if (d <= bestDistance) {
            best = i
            bestDistance = d
        }
    }
    return best
}

/** A legend whose labels name its colors one for one is a key; otherwise it is a scale. */
internal fun isCategorical(colorCount: Int, labels: List<String>): Boolean =
    colorCount == labels.size && labels.none { label -> label.any { it.isDigit() } }

/** Bar lengths for two compared quantities, relative to the larger. */
internal fun barFractions(a: Double, b: Double): Pair<Float, Float> {
    val x = if (a.isFinite()) abs(a) else 0.0
    val y = if (b.isFinite()) abs(b) else 0.0
    val top = maxOf(x, y)
    return if (top <= 0.0) 0f to 0f else (x / top).toFloat() to (y / top).toFloat()
}
