package com.issisx.theia.ui

import com.issisx.theia.model.BodyType
import com.issisx.theia.model.Encounter
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Pass
import com.issisx.theia.model.SUN_IN_EARTHS
import com.issisx.theia.model.Swing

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
    if (p.scene || q.scene) return listOf(row("What", whatText(p), whatText(q))) + sceneRows(p, q) + runRows(a, b)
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
    ) + runRows(a, b)
}

/** What every run has, whatever it is about. */
private fun runRows(a: Experiment, b: Experiment) = listOf(
    row("Seed", a.params.seed.toString(), b.params.seed.toString()),
    row("Particles", formatCount(a.particles.toLong()), formatCount(b.particles.toLong())),
    row("Simulated time", timeText(a, a.hours), timeText(b, b.hours)),
    row("Branched at", a.branchedAtHours?.let { timeText(a, it) } ?: "no", b.branchedAtHours?.let { timeText(b, it) } ?: "no"),
)

private fun timeText(run: Experiment, hours: Double) = if (run.params.galaxies) clockWithUnit(hours, run.params) else formatHours(hours)

private fun whatText(p: ImpactParams) = if (p.scene) sceneText(p.bodies) else if (p.small) "Small worlds" else "Earth and Theia"

/** Two scenes of the same kind, number by number. */
private fun sceneRows(p: ImpactParams, q: ImpactParams): List<CompareRow> {
    val (x, y) = Pass.of(p.bodies) to Pass.of(q.bodies)
    if (x != null && y != null) return listOf(
        row("Black hole", weightText(x.hole * SUN_IN_EARTHS), weightText(y.hole * SUN_IN_EARTHS)),
        row("The other", weightText(p.bodies.first { it.type != BodyType.HOLE }), weightText(q.bodies.first { it.type != BodyType.HOLE })),
        row("Closest", "${short(x.miles)} mi", "${short(y.miles)} mi"),
        row("Start speed", "${fixed(x.speed, 2)}×", "${fixed(y.speed, 2)}×"),
    )
    val (u, v) = Encounter.of(p.bodies) to Encounter.of(q.bodies)
    if (u != null && v != null) return listOf(
        row("First", weightText(p.bodies[0]), weightText(q.bodies[0])),
        row("Second", weightText(p.bodies[1]), weightText(q.bodies[1])),
        row("Impact angle", angleText(u.angleDeg), angleText(v.angleDeg)),
        row("Speed vs escape", "${fixed(u.speed, 2)}×", "${fixed(v.speed, 2)}×"),
    )
    val (m, n) = Swing.of(p.bodies) to Swing.of(q.bodies)
    if (m != null && n != null) return listOf(
        row("First", weightText(p.bodies[0]), weightText(q.bodies[0])),
        row("Second", weightText(p.bodies[1]), weightText(q.bodies[1])),
        row("Closest", nearText(m), nearText(n)),
        row("Start speed", "${fixed(m.speed, 2)}×", "${fixed(n.speed, 2)}×"),
    )
    return emptyList()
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
    if (a.params.galaxies && b.params.galaxies) return listOf(
        amount("In galaxies", x.wholePct, y.wholePct, ::formatPercent),
        amount("Flying off", x.escapingPct, y.escapingPct, ::formatPercent, Tint.ESCAPING),
        drift("Energy drift", x.energyDriftPct, y.energyDriftPct),
        drift("Momentum drift", x.angularMomentumDriftPct, y.angularMomentumDriftPct),
    )
    if (a.params.scene || b.params.scene) return listOfNotNull(
        if (a.params.scene && b.params.scene) amount("Still whole", x.wholePct, y.wholePct, ::formatPercent) else null,
        if (a.params.scene && b.params.scene) amount("Swallowed", x.swallowedPct, y.swallowedPct, ::formatPercent) else null,
        amount("Flying off", x.escapingPct, y.escapingPct, ::formatPercent, Tint.ESCAPING),
        amount("Peak temperature", x.peakTempK, y.peakTempK, ::temperatureText),
        drift("Energy drift", x.energyDriftPct, y.energyDriftPct),
        drift("Momentum drift", x.angularMomentumDriftPct, y.angularMomentumDriftPct),
    )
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
