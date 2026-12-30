package com.issisx.theia.ui

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.unit.dp
import com.issisx.theia.model.ApproachPreview
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.MILLION_YEARS
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.Swing
import com.issisx.theia.model.Telemetry
import kotlin.math.floor
import kotlin.math.log10
import kotlin.math.pow
import kotlin.math.roundToInt

/** Galaxies on the pages: their numbers, words and small pictures. All else they have in common with other scenes. */

internal fun galaxySettings(screen: Screen, placed: Swing, put: (List<PlacedBody>) -> Unit): List<Setting> {
    // Places and speeds give back the numbers they were made from only nearly.
    val swing = placed.copy(closest = NEAR_GALAXY_SCALE.snap(placed.closest), speed = GALAXY_SPEED_SCALE.snap(placed.speed))
    fun mass(item: Item, i: Int, billions: Float, set: (Float) -> Swing) = partName(screen.state, i).let { name ->
        Setting(item, name, galaxyWeight(billions.toDouble()), "Mass of $name", GALAXY_SCALE, GALAXY_SCALE.snap(log10(billions))) { put(set(billionsAt(it)).bodies()) }
    }
    return listOf(
        Setting(null, "Closest", "${swing.closest.roundToInt()}k light-years", "Distance between their middles at the nearest", NEAR_GALAXY_SCALE, swing.closest) {
            put(swing.copy(closest = it).bodies())
        },
        Setting(null, "Start speed", "${fixed(swing.speed, 2)}×", "Speed at the start over escape speed", GALAXY_SPEED_SCALE, swing.speed) {
            put(swing.copy(speed = it).bodies())
        },
        mass(Item.FIRST, 0, swing.mass) { swing.copy(mass = it) },
        mass(Item.SECOND, 1, swing.otherMass) { swing.copy(otherMass = it) },
    )
}

/** Between their middles at the nearest, in thousands of light-years. */
internal val NEAR_GALAXY_SCALE = Scale(3f..130f, curve = 1.6f) { 1f }
internal val GALAXY_SPEED_SCALE = Scale(0.6f..2f) { 0.01f }
/** 100 billion to 5 trillion Suns, by their powers of ten in billions. */
internal val GALAXY_SCALE = Scale(2f..3.699f) { 0.02f }

/** The mass there in billions of Suns, with three digits that count. */
internal fun billionsAt(power: Float): Float {
    val billions = 10.0.pow(power.toDouble())
    val step = if (billions < 1000) 1 else 10
    return ((billions / step).roundToInt() * step).toFloat().coerceIn(100f, 5000f)
}

/** As the picture says it: "1.4 trillion Suns", "500 billion Suns". */
internal fun galaxyWeight(billions: Double): String = "${sunsText(billions)} Suns"

/** The same without what is counted. */
internal fun sunsText(billions: Double): String = if (billions >= 999.5) "${fixed(billions / 1000, 1)} trillion" else "${fixed(billions, 0)} billion"

private fun millionYears(hours: Double): Double = hours.coerceAtLeast(0.0) * MILLION_YEARS

/** The time of a run as its clock shows it: "3:24", or for galaxies so many million years. */
internal fun clockText(hours: Double, p: ImpactParams): String =
    if (!p.galaxies) formatHours(hours) else if (hours.isFinite()) formatCount(floor(millionYears(hours) + 1e-6).toLong()) else "—"

/** What the clock counts. */
internal fun clockUnit(p: ImpactParams): String = if (p.galaxies) "million years" else "hours"

/** The same with its unit, where nothing around it tells: "3:24 h", "170 million years". */
internal fun clockWithUnit(hours: Double, p: ImpactParams): String = if (p.galaxies) "${clockText(hours, p)} million years" else "${formatHours(hours)} h"

/** So many whole hours of the engine as a time to get somewhere: "3 hours", "750 million years", "1.2 billion years". */
internal fun spanText(hours: Int, p: ImpactParams): String {
    if (!p.galaxies) return if (hours == 1) "an hour" else "$hours hours"
    val years = hours * MILLION_YEARS
    return if (years < 1000) "${years.roundToInt()} million years" else "${fixed(years / 1000, 1).removeSuffix(".0")} billion years"
}

/** Under the clock of galaxies where a million years on it take longer than a second. */
internal fun slowGalaxyText(hours: Double): String = "and ${formatCount(floor(millionYears(hours) % 1 * 100 + 1e-4).toLong() * 10_000)} years"

/** A length of the engine, which counts in Earth radii, in light-years. */
internal fun lightYears(earthRadii: Double): String = "${long(earthRadii / EARTH_RADII_PER_LIGHT_YEAR)} light-years"
private const val EARTH_RADII_PER_LIGHT_YEAR = 1.484968e9

/** What galaxies have come to: of all their stars and gas, what is still in them. */
internal fun galaxyResults(t: Telemetry): List<Stat> = listOf(
    Stat("In galaxies", formatPercent(t.wholePct), Ink.cyan),
    Stat("In their tails", formatPercent((100 - t.wholePct - t.escapingPct).coerceAtLeast(0.0))),
    Stat("Flying off", formatPercent(t.escapingPct), Ink.blue),
)

internal fun galaxyFacts(t: Telemetry): List<Stat> = listOf(
    Stat("New Suns a year", fixed(t.vaporPct, if (t.vaporPct < 9.95) 1 else 0)),
    Stat("Fastest", speedText(t.maxSpeedKms.toFloat())),
)

/** Between their middles where they are nearest: "48,000 light-years". */
internal fun nearText(swing: Swing): String = "${formatCount(swing.closest.roundToInt() * 1000L)} light-years"

internal fun swingText(swing: Swing): String = "Nearest ${nearText(swing)}"

internal fun galaxyForecast(preview: ApproachPreview, p: ImpactParams): String {
    val meeting = preview.meeting ?: return "They never meet"
    return "Nearest after ${clockWithUnit(meeting.hours, p)}, at ${short(meeting.speedKms * MPH_PER_KMS)} mph"
}

/** Two arms around a bright middle, seen at a slant. */
internal fun DrawScope.galaxy(at: Offset, r: Float, turn: Float, color: Color = NEW_STARS) = rotate(turn, at) {
    val line = Stroke(maxOf(r * 0.22f, 1.dp.toPx()), cap = StrokeCap.Round)
    for (side in listOf(0f, 180f)) rotate(side, at) {
        drawArc(color, -160f, 150f, false, at - Offset(r, r * 0.5f), Size(2 * r, r), style = line)
        drawArc(color.copy(alpha = 0.6f), -20f, 80f, false, at - Offset(r * 0.62f, r * 0.31f), Size(r * 1.24f, r * 0.62f), style = line)
    }
    drawCircle(OLD_STARS, r * 0.3f, at)
}

/** Two of them, each with a tail that the other has drawn out. */
internal fun DrawScope.galaxyLeaves() {
    val r = size.height * 0.27f
    val (a, b) = Offset(size.width * 0.32f, size.height * 0.66f) to Offset(size.width * 0.68f, size.height * 0.36f)
    val line = Stroke(1.4.dp.toPx(), cap = StrokeCap.Round)
    drawArc(NEW_STARS.copy(alpha = 0.7f), 150f, 110f, false, a - Offset(r * 1.35f, r * 1.9f), Size(r * 2.4f, r * 2.6f), style = line)
    drawArc(NEW_STARS.copy(alpha = 0.7f), -30f, 110f, false, b - Offset(r * 1.05f, r * 0.7f), Size(r * 2.4f, r * 2.6f), style = line)
    galaxy(a, r, -25f)
    galaxy(b, r, 35f)
}

private val OLD_STARS = Color(0xFFFFE2B0)
private val NEW_STARS = Color(0xFF8FB4FF)
