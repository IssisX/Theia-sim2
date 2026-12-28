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
    val names = if (p.small) q else p  // those of small worlds only if both are
    return listOfNotNull(
        if (p.small || q.small) row("Worlds", worldsText(p), worldsText(q)) else null,
        row("Impact angle", angle(a), angle(b)),
        row("Speed vs escape", speed(a), speed(b)),
        row("${names.impactor} share", shareText(p.massRatio), shareText(q.massRatio)),
        row("Iron core", shareText(p.coreFraction), shareText(q.coreFraction)),
        row("${names.target}'s day", dayText(p.earthSpin), dayText(q.earthSpin)),
        row("${names.impactor}'s day", dayText(p.theiaSpin), dayText(q.theiaSpin)),
        row("Cooling", "×${fixed(p.coolingBoost, 0)}", "×${fixed(q.coolingBoost, 0)}"),
        row("Shock engine", shockShareText(a.shockShare), shockShareText(b.shockShare)),
        row("Rock", rockText(p), rockText(q)),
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
    val mass = { label: String, u: Double, v: Double, tint: Tint ->
        if (!a.params.small && !b.params.small) amount("$label, Moon masses", u, v, ::formatMass, tint)
        else row(label, massWithUnit(u, a.params), massWithUnit(v, b.params), barFractions(u / a.params.bothLunar, v / b.params.bothLunar), tint)
    }
    return listOf(
        mass("Disk", x.diskMassLunar, y.diskMassLunar, Tint.NONE),
        mass("Moon seed", x.moonSeedMassLunar, y.moonSeedMassLunar, Tint.IRON),
        amount("Disk iron", x.diskIronPct, y.diskIronPct, ::formatPercent, Tint.IRON),
        amount("Escaping", x.escapingPct, y.escapingPct, ::formatPercent, Tint.ESCAPING),
        amount("Peak temperature, K", x.peakTempK, y.peakTempK, { formatCount(it.toLong()) }),
        amount("Planet, Earth masses", x.planetMass, y.planetMass, { fixed(it, if (it < 0.05) 4 else 2) }),
        drift("Energy drift", x.energyDriftPct, y.energyDriftPct),
        drift("Momentum drift", x.angularMomentumDriftPct, y.angularMomentumDriftPct),
    )
}
