package com.issisx.theia.model

/** A ready-made crash: its name, what comes of it in a few words, and how it begins. */
data class Preset(val name: String, val outcome: String, val params: ImpactParams) {
    /** Whether [other] is this crash. The seed and the particle count are the user's own, not part of it. */
    fun fits(other: ImpactParams): Boolean = params == other.copy(seed = params.seed, particles = params.particles)
}

/** What comes of them is what one test of each came to, with 10,000 particles after 14 hours. */
val PRESETS = listOf(
    Preset("Makes a Moon", "1.7 Moons in orbit", ImpactParams()),
    Preset("Hit and run", "Theia gets away", ImpactParams(angleDeg = 60f, velocity = 1.35f, massRatio = 0.18f)),
    Preset("Dead center", "Swallowed whole", ImpactParams(angleDeg = 5f, velocity = 1.2f, massRatio = 0.13f)),
    Preset("Small and fast", "No Moon is left", ImpactParams(angleDeg = 20f, velocity = 2.0f, massRatio = 0.05f)),
    Preset("Equal halves", "3 Moons in orbit", ImpactParams(angleDeg = 40f, velocity = 1.02f, massRatio = 0.45f)),
)

/** The crash is [params] now. What is none of the ready-made ones stays at hand as the user's own. */
fun SimUiState.withCrash(params: ImpactParams): SimUiState =
    copy(params = params, own = if (PRESETS.any { it.fits(params) }) own else params)

/** The Moon range: angles and speeds, over escape speed, that together left a Moon's mass in orbit when they were tried. */
class MoonZone(val angles: ClosedFloatingPointRange<Float>, val speeds: ClosedFloatingPointRange<Float>) {
    fun holds(angleDeg: Float, velocity: Float) = angleDeg in angles && velocity in speeds
}

private class Measured(val mass: Float, val angle: Float, val toAngle: Float, val speed: Float, val toSpeed: Float)

/**
 * The widest box in angle and speed, for some masses of Theia, in which every crash tried left a Moon's mass or more in
 * orbit. It ends steeply: a little faster or a little more of a graze, and Theia gets away.
 */
private val MEASURED = listOf(
    Measured(0.10f, 44f, 46f, 1.03f, 1.08f),
    Measured(0.13f, 41f, 46f, 0.97f, 1.07f),
    Measured(0.18f, 38f, 46f, 0.97f, 1.04f),
    Measured(0.25f, 36f, 45f, 0.97f, 1.04f),
    Measured(0.45f, 34f, 45f, 0.97f, 1.04f),
)

/** From this mass on the crashes that were tried left a Moon's mass with any spin and any share of iron. */
private const val HEAVY = 0.25f

/**
 * Why there is no Moon range for [params], or null if there is one. The crashes that were tried like this left less than
 * a Moon's mass; other angles and speeds were tried for the light Theia only, so it is no forecast.
 */
fun noRangeBecause(params: ImpactParams): String? = when {
    params.massRatio < MEASURED.first().mass -> "No Moon range at this mass"
    params.massRatio >= HEAVY -> null
    params.earthSpin <= -3f -> "No Moon range at this spin"
    params.theiaSpin >= 7f -> "No Moon range at this spin"
    params.coreFraction >= 0.65f -> "No Moon range at this iron share"
    else -> null
}

/** The Moon range for a Theia as heavy as in [params], or null if there is none. Outside of it nothing is claimed. */
fun moonZone(params: ImpactParams): MoonZone? {
    if (noRangeBecause(params) != null) return null
    val mass = params.massRatio.coerceAtMost(MEASURED.last().mass)
    val next = MEASURED.indexOfFirst { it.mass >= mass }
    val b = MEASURED[next]
    val a = MEASURED[(next - 1).coerceAtLeast(0)]
    val share = if (a === b) 1f else (mass - a.mass) / (b.mass - a.mass)
    fun between(value: (Measured) -> Float) = value(a) + (value(b) - value(a)) * share
    return MoonZone(between { it.angle }..between { it.toAngle }, between { it.speed }..between { it.toSpeed })
}
