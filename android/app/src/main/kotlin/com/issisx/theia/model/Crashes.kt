package com.issisx.theia.model

/** What a crash leaves around Earth, for the small picture in front of its name. */
enum class Leaves { MOON, BIG_MOON, TWO_MOONS, RING, THEIA, NOTHING, SPRAY, SWARM }

/** A ready-made crash: its name, what comes of it in a few words, and how it begins. */
data class Preset(val name: String, val leaves: Leaves, val outcome: String, val params: ImpactParams) {
    /** Whether [other] is this crash. The seed and the particle count are the user's own, not part of it. */
    fun fits(other: ImpactParams): Boolean = params == other.copy(seed = params.seed, particles = params.particles)
}

/**
 * Named after what comes out, so that the sliders need not be understood to get there. The words under each say what tests
 * of it came to, with 10,000 particles after 14 hours; those that count moons were repeated with other seeds and with
 * 40,000 particles.
 */
val PRESETS = listOf(
    Preset("Makes a Moon", Leaves.MOON, "1.7 Moons of rock in orbit", ImpactParams()),
    Preset("One big moon", Leaves.BIG_MOON, "A lump of 1 to 1.8 Moons", ImpactParams(angleDeg = 46f, velocity = 1.05f, massRatio = 0.18f)),
    Preset("Two moons", Leaves.TWO_MOONS, "About 1.3 and 0.8 Moons", ImpactParams(angleDeg = 55f, velocity = 1.0f, massRatio = 0.25f)),
    Preset("Just a ring", Leaves.RING, "1.5 Moons of loose rock", ImpactParams(angleDeg = 30f, velocity = 1.1f, massRatio = 0.45f)),
    Preset("Theia survives", Leaves.THEIA, "She flies on, a bit smaller", ImpactParams(angleDeg = 60f, velocity = 1.35f, massRatio = 0.18f)),
    Preset("Swallowed up", Leaves.NOTHING, "Next to nothing in orbit", ImpactParams(angleDeg = 5f, velocity = 1.2f, massRatio = 0.13f)),
    Preset("Small and fast", Leaves.SPRAY, "Rock flies off, no Moon", ImpactParams(angleDeg = 20f, velocity = 2.0f, massRatio = 0.05f)),
    Preset("Equal halves", Leaves.SWARM, "3 Moons of rock in orbit", ImpactParams(angleDeg = 40f, velocity = 1.02f, massRatio = 0.45f)),
)

/** The crash is [params] now. What is none of the ready-made ones stays at hand as the user's own. */
fun SimUiState.withCrash(params: ImpactParams): SimUiState =
    copy(params = params, own = if (PRESETS.any { it.fits(params) }) own else params)

/** The Moon range: angles and speeds, over escape speed, that together left a Moon's mass in orbit when they were tried. */
class MoonZone(private val angles: ClosedFloatingPointRange<Float>, private val speeds: ClosedFloatingPointRange<Float>, private val graze: Float) {
    fun anglesAt(velocity: Float) = if (velocity <= SLOW) angles.start..graze else angles
    fun speedsAt(angleDeg: Float) = if (angleDeg > angles.endInclusive && angleDeg <= graze) speeds.start..SLOW else speeds
    fun holds(angleDeg: Float, velocity: Float) = angleDeg in anglesAt(velocity) && velocity in speedsAt(angleDeg)

    private companion object {
        /** No faster than this Theia comes back even after a graze, and is torn apart in the second hit. */
        const val SLOW = 1f
    }
}

private class Measured(val mass: Float, val angle: Float, val toAngle: Float, val speed: Float, val toSpeed: Float, val graze: Float)

/**
 * The widest box in angle and speed, for some masses of Theia, in which every crash tried left a Moon's mass or more in
 * orbit. It ends steeply: a little faster or a little more of a graze, and Theia gets away. At escape speed and below it
 * reaches further, to [Measured.graze].
 */
private val MEASURED = listOf(
    Measured(0.10f, 44f, 46f, 1.03f, 1.08f, 46f),
    Measured(0.13f, 41f, 46f, 0.97f, 1.07f, 52f),
    Measured(0.18f, 38f, 46f, 0.97f, 1.05f, 52f),
    Measured(0.25f, 36f, 45f, 0.97f, 1.05f, 55f),
    Measured(0.45f, 34f, 45f, 0.97f, 1.05f, 55f),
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
    return MoonZone(between { it.angle }..between { it.toAngle }, between { it.speed }..between { it.toSpeed }, between { it.graze })
}
