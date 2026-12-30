package com.issisx.theia.ui

import com.issisx.theia.model.BodyKind
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.Encounter
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.LabState
import com.issisx.theia.model.LabWait
import com.issisx.theia.model.MILLION_YEARS
import com.issisx.theia.model.NightLab
import com.issisx.theia.model.Pass
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.SUN_IN_EARTHS
import com.issisx.theia.model.ShockShare
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Swing
import com.issisx.theia.model.ready
import java.util.Locale
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.max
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

/** Under the clock. Where a minute on it takes longer than a second, its seconds show that it does not stand still. */
internal fun runningText(hours: Double, rate: Double, p: ImpactParams): String {
    if (p.galaxies && rate > 0 && rate < 1 / MILLION_YEARS && hours.isFinite()) return slowGalaxyText(hours)
    if (p.galaxies || rate <= 0 || rate > 1.0 / 60 || !hours.isFinite()) return "running"
    return "and ${floor(hours.coerceAtLeast(0.0) * 3600 + 1e-4).toLong() % 60} seconds"
}

/** A speed as "37,800 mph", with the three digits that count, or as "1.38 million mph". */
internal fun speedText(kms: Float): String = "${long(kms * MPH_PER_KMS.toDouble())} mph"

/** Three digits that count, the largest numbers in millions. */
internal fun long(value: Double): String = millions(value)?.let { "$it million" } ?: mph(value.toFloat())

/** The same where there is little room: "1.38M". */
internal fun short(value: Double): String = millions(value)?.let { "${it}M" } ?: mph(value.toFloat())

/** Null below a million. */
private fun millions(value: Double): String? {
    val m = abs(value) / 1e6
    return if (m < 0.9995 || !m.isFinite()) null else (if (value < 0) "−" else "") + if (m < 9.995) fixed(m, 2) else if (m < 99.95) fixed(m, 1) else fixed(m, 0)
}

/** The same number without its unit, and any other with three digits that count. */
internal fun mph(value: Float): String {
    if (!value.isFinite()) return "—"
    var step = 1
    while (abs(value) / step >= 1000) step *= 10
    return formatCount((value / step).roundToInt() * step.toLong())
}

internal const val MPH_PER_KMS = 2236.936f

/** [ratio] times the speed at which two planets fall together, which is [escapeKms], or 0 while nobody knows it. */
internal fun ratioText(ratio: Float, escapeKms: Float): String =
    if (escapeKms > 0) speedText(ratio * escapeKms) else "${fixed(ratio, 2)}×"

/** How far a run has come while nobody was watching: "3.2 h simulated". */
/** How far a run is that nobody watches. */
internal fun awayText(state: SimUiState): String = "${if (state.params.galaxies) clockWithUnit(state.telemetry.hours, state.params) else "${fixed(state.telemetry.hours, 1)} h"} simulated" +
    if (state.waiting) ". Waiting for the charger: battery below ${NightLab.RESERVE} %" else ""

/** What the phone says when a run has paused out of sight, at one of the hours the user wants to be asked at. */
internal fun pausedTitle(hours: Double, p: ImpactParams): String = "Paused at ${spanText(hours.roundToInt(), p)}"
internal fun pausedText(hours: Double, every: Int, p: ImpactParams): String =
    if (every > 0) "Continue goes on to ${spanText(((hours / every + 0.01).toInt() + 1) * every, p)}." else "Continue lets it go on."
internal fun pauseText(every: Int, p: ImpactParams): String = if (every <= 0) "never" else if (p.galaxies) spanText(every, p) else "$every h"

internal fun savingText(progress: Float): String = "Saving ${shareText(progress)}"

/** What the lab is doing, "40° at 21,800 mph". */
internal fun labText(lab: LabState, escapeKms: Float): String = when (lab.waiting) {
    LabWait.CHARGER -> "Waiting for the charger"
    LabWait.BATTERY -> "Waiting: battery below ${NightLab.RESERVE} %"
    null -> lab.running?.let { "${angleText(it.angleDeg)} at ${ratioText(it.velocity, escapeKms)}" } ?: "Off"
}

/** The size of a file, "2.4 GB". */
internal fun formatBytes(bytes: Long): String = when {
    bytes >= 999_500_000 -> "${fixed(bytes / 1e9, 1)} GB"
    else -> "${fixed(max(bytes / 1e6, 1.0), 0)} MB"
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

/** Whole degrees, or millions of them inside stars. */
internal fun temperatureText(kelvin: Double): String = "${if (kelvin < 999_500) formatCount(kelvin.toLong()) else short(kelvin)} K"

/** 65536 as "65,536". */
internal fun formatCount(value: Long): String = String.format(Locale.US, "%,d", value)

internal fun formatMass(lunar: Double): String = when {
    !lunar.isFinite() -> "—"
    lunar >= 100.0 -> fixed(lunar, 0)
    lunar >= 10.0 -> fixed(lunar, 1)
    else -> fixed(lunar, 2)
}

/** What a body of a scene weighs: stars and heavy black holes in Suns, planets and light holes in Earths, as in the picture. */
internal fun weightText(earths: Double, star: Boolean = false): String {
    val suns = earths / SUN_IN_EARTHS
    if (star || suns >= 0.0995) return "${weight(suns)} ${if (abs(suns - 1) < 0.005) "Sun" else "Suns"}"
    return "${weight(earths)} ${if (abs(earths - 1) < 0.005) "Earth" else "Earths"}"
}

private fun weight(value: Double): String = when {
    abs(value - 1) < 0.005 -> "1"
    value >= 999_500 -> "${fixed(value / 1e6, if (value < 9.95e6) 1 else 0).removeSuffix(".0")}M"
    value >= 99.5 -> mph(value.toFloat())
    value >= 9.95 -> fixed(value, 0)
    else -> fixed(value, 2)
}

internal fun weightText(body: PlacedBody): String =
    if (body.type == BodyType.GALAXY) galaxyWeight(body.mass.toDouble()) else weightText(if (body.type == BodyType.PLANET) body.mass.toDouble() else body.mass * SUN_IN_EARTHS, body.type == BodyType.STAR)

/** What a body on screen weighs. */
internal fun bodyMassText(lunar: Double, kind: BodyKind, p: ImpactParams): String =
    if (p.galaxies) sunsText(lunar / MOONS_PER_EARTH / SUN_IN_EARTHS / 1e9)
    else if (p.scene) weightText(lunar / MOONS_PER_EARTH, kind == BodyKind.STAR) else massText(lunar, p)

/** What is in a scene: "Black hole and star", "Two stars", "Black hole, 2 stars and planet". */
internal fun sceneText(bodies: List<PlacedBody>): String {
    fun count(type: BodyType, one: String): String? = when (val n = bodies.count { it.type == type }) {
        0 -> null
        1 -> one
        2 -> if (n == bodies.size) "two ${many(one)}" else "2 ${many(one)}"
        else -> "$n ${many(one)}"
    }
    val all = listOfNotNull(count(BodyType.HOLE, "black hole"), count(BodyType.STAR, "star"), count(BodyType.PLANET, "planet"), count(BodyType.GALAXY, "galaxy"))
    val text = if (all.size < 2) all.firstOrNull() ?: "nothing" else "${all.dropLast(1).joinToString(", ")} and ${all.last()}"
    return text.replaceFirstChar { it.uppercase() }
}

private fun many(one: String) = if (one.endsWith("xy")) "${one.dropLast(1)}ies" else "${one}s"

/** What becomes of the one that goes by a black hole. */
internal fun endText(pass: Pass): String = when (pass.end) {
    Pass.End.SWALLOWED -> "Swallowed whole"
    Pass.End.TORN -> "Torn apart"
    Pass.End.SHAVED -> if (pass.type == BodyType.STAR) "Loses gas, flies on" else "Loses rock, flies on"
    Pass.End.WHOLE -> "Too far out to be torn"
}

/** Moon masses, but for small worlds the share of both together: next to the Moon they are nothing. */
internal fun massText(lunar: Double, p: ImpactParams): String =
    if (p.small) formatPercent(100 * lunar / p.bothLunar) else formatMass(lunar)

/** The same with its unit: "1.62 Moons" or "17 %". */
internal fun massWithUnit(lunar: Double, p: ImpactParams): String = if (p.small) massText(lunar, p) else "${formatMass(lunar)} Moons"

/** A distance in Earth radii, but for small worlds and in scenes in miles, and between galaxies in light-years. */
internal fun distanceText(earthRadii: Double, p: ImpactParams): String =
    if (p.galaxies) lightYears(earthRadii) else if (p.small || p.scene) "${short(earthRadii * 3958.76)} mi" else "${fixed(earthRadii, 1)} R⊕"

private const val MOONS_PER_EARTH = 81.3006

internal fun worldsText(p: ImpactParams): String = if (p.small) "small, cold" else "Earth size"

internal fun formatPeriod(hours: Double): String = when {
    hours.isNaN() -> "—"
    hours.isInfinite() -> "unbound"
    hours >= 100.0 -> "${fixed(hours, 0)} h"
    else -> "${fixed(hours, 1)} h"
}

/** A particle count in short, "33k"; 0 is the automatic choice. */
internal fun particleLabel(count: Int): String = when {
    count == 0 -> "Auto"
    count < 1000 -> "$count"
    else -> "${(count / 1000.0).roundToInt()}k"
}

/** Cooling as a multiple of the real rate. */
internal fun coolingValue(boost: Float) = if (boost <= 0f) "off" else "×${formatCount(boost.roundToInt().toLong())}"

internal fun shockShareText(share: ShockShare) = when (share) {
    ShockShare.NONE -> "off"
    ShockShare.ALL -> "on"
    ShockShare.PART -> "part of it"
}

internal fun rockText(params: ImpactParams) = if (params.small) "strong" else if (params.realRock) "real" else "simple"

internal fun shareText(fraction: Float) = "${(fraction * 100).roundToInt()} %"

/** Length of a day for so many turns in 24 hours: "2.7 h", "−24 h" when turning against the orbit, or "none". */
internal fun dayText(turns: Float): String {
    if (turns == 0f) return "none"
    val hours = 24f / abs(turns)
    return "${if (turns < 0) "−" else ""}${fixed(hours, if (hours < 9.95f) 1 else 0)} h"
}

internal fun angleText(deg: Float) = "${deg.roundToInt()}°"

/** Speed setting such as "0.1×", "1×", "2.5×", or "Max". */
internal fun paceText(speed: Float): String {
    if (speed >= FULL_PACE) return "Max"
    val hundredths = (speed * 100).roundToInt()
    val s = when {
        hundredths % 100 == 0 -> "${hundredths / 100}"
        hundredths % 10 == 0 -> fixed(hundredths / 100.0, 1)
        else -> fixed(hundredths / 100.0, 2)
    }
    return "$s×"
}

/** A measured pace, with fewer digits than a chosen one because it keeps moving: "0.3×". */
internal fun reachedText(pace: Float): String = "${fixed(pace, if (pace < 0.095f) 2 else 1)}×"

internal fun paramsSummary(p: ImpactParams): String {
    if (p.scene) {
        Pass.of(p.bodies)?.let {
            val other = if (it.type == BodyType.STAR) "star" else "planet"
            return "Black hole ${weightText(p.bodies.first { b -> b.type == BodyType.HOLE })}, $other ${weightText(p.bodies.first { b -> b.type != BodyType.HOLE })}, nearest ${long(it.miles)} mi"
        }
        Encounter.of(p.bodies)?.let {
            return "${sceneText(p.bodies)}, ${p.bodies.joinToString(" and ") { b -> weightText(b) }}, ${angleText(it.angleDeg)}, ${fixed(it.speed, 2)} × escape"
        }
        Swing.of(p.bodies)?.let {
            return "${sceneText(p.bodies)}, ${p.bodies.joinToString(" and ") { b -> weightText(b) }}, ${swingText(it).replaceFirstChar(Char::lowercase)}"
        }
        return sceneText(p.bodies)
    }
    val approach = if (p.custom != null) "Slingshot" else "${angleText(p.angleDeg)}, ${fixed(p.velocity, 2)} × escape"
    return "$approach, ${if (p.small) "little world" else "Theia"} ${shareText(p.massRatio)}"
}

/** A name for a saved run that is unique among [taken]. */
internal fun defaultRunName(p: ImpactParams, taken: Collection<String>): String {
    val start = if (p.scene) p.ready?.name ?: sceneText(p.bodies) else if (p.custom != null) "Slingshot run" else "${angleText(p.angleDeg)} at ${fixed(p.velocity, 2)}×"
    val base = if (p.small) "$start, small worlds" else start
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
