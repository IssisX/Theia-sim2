package com.issisx.theia.ui

import com.issisx.theia.model.ImpactParams
import java.util.Locale
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.roundToInt

/** Text for every number the interface shows. Always US digits, so columns line up. */

internal fun fixed(value: Double, decimals: Int): String =
    if (value.isFinite()) String.format(Locale.US, "%.${decimals}f", value) else "—"

internal fun fixed(value: Float, decimals: Int): String = fixed(value.toDouble(), decimals)

/** Simulated time as h:mm. */
internal fun formatHours(hours: Double): String {
    if (!hours.isFinite()) return "—"
    // The nudge keeps 1.5 h from reading 1:29 after floating-point rounding.
    val minutes = floor(hours.coerceAtLeast(0.0) * 60.0 + 1e-6).toLong()
    return "${minutes / 60}:${(minutes % 60).toString().padStart(2, '0')}"
}

/** A conservation error in percent, signed, with precision that shrinks as it grows. */
internal fun formatDrift(pct: Double): String {
    if (!pct.isFinite()) return "—"
    val a = abs(pct)
    val body = when {
        a >= 100.0 -> fixed(a, 0)
        a >= 10.0 -> fixed(a, 1)
        else -> fixed(a, 2)
    }
    val sign = when {
        body.all { it == '0' || it == '.' } -> ""
        pct < 0 -> "−"
        else -> "+"
    }
    return "$sign$body %"
}

/** Drift above one percent is flagged in red. */
internal fun driftIsBad(pct: Double): Boolean = !pct.isFinite() || abs(pct) > 1.0

internal fun formatPercent(pct: Double): String = when {
    !pct.isFinite() -> "—"
    pct > 0.0 && pct < 9.95 -> "${fixed(pct, 1)} %"
    else -> "${fixed(pct, 0)} %"
}

/** 65536 as "65,536". */
internal fun formatCount(value: Long): String = String.format(Locale.US, "%,d", value)

internal fun formatMass(lunar: Double): String = when {
    !lunar.isFinite() -> "—"
    lunar >= 100.0 -> fixed(lunar, 0)
    lunar >= 10.0 -> fixed(lunar, 1)
    else -> fixed(lunar, 2)
}

internal fun formatPeriod(hours: Double): String = when {
    hours.isNaN() -> "—"
    hours.isInfinite() -> "unbound"
    hours >= 100.0 -> "${fixed(hours, 0)} h"
    else -> "${fixed(hours, 1)} h"
}

/** Particle choice on a button: 0 is the automatic choice. */
internal fun particleLabel(count: Int): String =
    if (count == 0) "Auto" else "${(count / 1024.0).roundToInt()}k"

internal fun massRatioText(ratio: Float) = "Theia ${(ratio * 100).roundToInt()} % of the total mass"

internal fun coreText(fraction: Float) = "Iron core ${(fraction * 100).roundToInt()} %"

internal fun coolingText(boost: Float) =
    if (boost <= 0f) "Cooling off" else "Cooling × ${formatCount(boost.roundToInt().toLong())}"

internal fun shareText(fraction: Float) = "${(fraction * 100).roundToInt()} %"

internal fun angleText(deg: Float) = "${deg.roundToInt()}°"

internal fun speedText(ratio: Float, kms: Float): String =
    "${fixed(ratio, 2)} × escape" + if (kms > 0f) " (${fixed(kms, 1)} km/s)" else ""

/** Speed setting such as "0.1×", "1×", "2.5×". */
internal fun paceText(speed: Float): String {
    val hundredths = (speed * 100).roundToInt()
    val s = when {
        hundredths % 100 == 0 -> "${hundredths / 100}"
        hundredths % 10 == 0 -> fixed(hundredths / 100.0, 1)
        else -> fixed(hundredths / 100.0, 2)
    }
    return "$s×"
}

internal fun paramsSummary(p: ImpactParams): String {
    val approach = if (p.custom != null) "Slingshot" else "${angleText(p.angleDeg)}, ${fixed(p.velocity, 2)} × escape"
    return "$approach, Theia ${(p.massRatio * 100).roundToInt()} %"
}

/** A name for a saved run that is unique among [taken]. */
internal fun defaultRunName(p: ImpactParams, taken: Collection<String>): String {
    val base = if (p.custom != null) "Slingshot run" else "${angleText(p.angleDeg)} at ${fixed(p.velocity, 2)}×"
    if (base !in taken) return base
    var n = 2
    while ("$base ($n)" in taken) n++
    return "$base ($n)"
}

/**
 * The stretches of [text] that are numbers, with a sign, degree, percent or times sign
 * written against them, so they can be set in the fixed-width face. A unit after a
 * space stays in the sans face, which keeps the gap before it a normal one.
 */
internal fun numberRanges(text: String): List<IntRange> {
    val out = ArrayList<IntRange>()
    var i = 0
    while (i < text.length) {
        if (!text[i].isDigit()) {
            i++
            continue
        }
        var start = i
        if (start > 0 && text[start - 1] in "+−-×" && (start == 1 || !text[start - 2].isLetter())) start--
        var end = i
        while (end + 1 < text.length) {
            val c = text[end + 1]
            val joins = c in ".,:" && end + 2 < text.length && text[end + 2].isDigit()
            if (c.isDigit() || joins) end++ else break
        }
        if (end + 1 < text.length && text[end + 1] in "°×%") end++
        out.add(start..end)
        i = end + 1
    }
    return out
}
