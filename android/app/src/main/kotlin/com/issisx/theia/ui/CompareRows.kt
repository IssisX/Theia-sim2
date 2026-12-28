package com.issisx.theia.ui

import com.issisx.theia.model.Experiment

/** One line of the comparison of two saved runs. */
internal data class CompareRow(
    val label: String,
    val a: String,
    val b: String,
    /** The two runs differ in this line, as far as the shown digits tell. */
    val differs: Boolean,
    /** Bar lengths, for quantities where size is meaningful. */
    val bars: Pair<Float, Float>? = null,
    val badA: Boolean = false,
    val badB: Boolean = false,
    val tint: Tint = Tint.NONE,
)

internal enum class Tint { NONE, IRON, ESCAPING }

private fun row(label: String, a: String, b: String, bars: Pair<Float, Float>? = null, tint: Tint = Tint.NONE) =
    CompareRow(label, a, b, a != b, bars, tint = tint)

private fun amount(label: String, a: Double, b: Double, format: (Double) -> String, tint: Tint = Tint.NONE) =
    row(label, format(a), format(b), barFractions(a, b), tint)

internal fun inputRows(a: Experiment, b: Experiment): List<CompareRow> {
    val p = a.params
    val q = b.params
    val angle = { e: Experiment -> if (e.params.custom != null) "slingshot" else angleText(e.params.angleDeg) }
    val speed = { e: Experiment -> if (e.params.custom != null) "slingshot" else "${fixed(e.params.velocity, 2)}×" }
    return listOf(
        row("Impact angle", angle(a), angle(b)),
        row("Speed vs escape", speed(a), speed(b)),
        row("Theia share", shareText(p.massRatio), shareText(q.massRatio)),
        row("Iron core", shareText(p.coreFraction), shareText(q.coreFraction)),
        row("Earth's day", dayText(p.earthSpin), dayText(q.earthSpin)),
        row("Theia's day", dayText(p.theiaSpin), dayText(q.theiaSpin)),
        row("Cooling", "×${fixed(p.coolingBoost, 0)}", "×${fixed(q.coolingBoost, 0)}"),
        row("Shock engine", shockShareText(a.shockShare), shockShareText(b.shockShare)),
        row("Rock", rockText(p.realRock), rockText(q.realRock)),
        row("Seed", p.seed.toString(), q.seed.toString()),
        row("Particles", formatCount(a.particles.toLong()), formatCount(b.particles.toLong())),
        row("Simulated time", formatHours(a.hours), formatHours(b.hours)),
        row(
            "Branched at",
            a.branchedAtHours?.let(::formatHours) ?: "no",
            b.branchedAtHours?.let(::formatHours) ?: "no",
        ),
    )
}

internal fun outcomeRows(a: Experiment, b: Experiment): List<CompareRow> {
    val x = a.outcome
    val y = b.outcome
    val drift = { label: String, u: Double, v: Double ->
        row(label, formatDrift(u), formatDrift(v)).copy(badA = driftIsBad(u), badB = driftIsBad(v))
    }
    return listOf(
        amount("Disk, Moon masses", x.diskMassLunar, y.diskMassLunar, ::formatMass),
        amount("Moon seed, Moon masses", x.moonSeedMassLunar, y.moonSeedMassLunar, ::formatMass, Tint.IRON),
        amount("Disk iron", x.diskIronPct, y.diskIronPct, ::formatPercent, Tint.IRON),
        amount("Escaping", x.escapingPct, y.escapingPct, ::formatPercent, Tint.ESCAPING),
        amount("Peak temperature, K", x.peakTempK, y.peakTempK, { formatCount(it.toLong()) }),
        amount("Planet, Earth masses", x.planetMass, y.planetMass, { fixed(it, 2) }),
        drift("Energy drift", x.energyDriftPct, y.energyDriftPct),
        drift("Momentum drift", x.angularMomentumDriftPct, y.angularMomentumDriftPct),
    )
}
