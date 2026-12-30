package com.issisx.theia.model

/** What a crash leaves around Earth, of two small worlds or of a scene, for the small picture in front of its name. */
enum class Leaves {
    MOON, MOONS, RING, THEIA, NOTHING, SPRAY, SWARM, CLOUD, STUCK, TORN,
    SHREDDED, SHAVED, STREAK, GULP, PULLED, MERGED, DANCE, EATEN, BLOWN,
    GIANTS, ARCS, HEAD_ON, ROGUE, HEART, SEVEN, GATHERED, HAIL,
    GALAXIES,
}

/**
 * A ready-made crash: its name, what comes of it in a few words, the hour by which that is there, how it begins, and what
 * comes of it with real rock where that is something else. Without words for the simple rock it only works with the real one.
 */
data class Preset(
    val name: String, val leaves: Leaves, private val simple: String?, val hour: Int, val params: ImpactParams, private val real: String = simple.orEmpty(),
) {
    val needsRealRock get() = simple == null

    fun outcome(realRock: Boolean) = if (realRock || simple == null) real else simple

    /** This crash, calculated as [other] is. */
    fun like(other: ImpactParams): ImpactParams = params.calculatedLike(other).copy(realRock = needsRealRock || other.realRock)

    /** Whether [other] is this crash. */
    fun fits(other: ImpactParams): Boolean {
        val here = like(other)
        return here == other || (here.bodies.sameAs(other.bodies) && here.copy(bodies = other.bodies) == other)
    }
}

/**
 * Named after what comes out, so that the sliders need not be understood to get there. The words under each say what tests
 * of it came to. Few particles gather in fewer and larger lumps than many, and earlier, so what is said of moons, rings and
 * small worlds comes from crashes of 40,000 particles.
 */
val PRESETS = listOf(
    Preset("One big moon", Leaves.MOON, "One, heavier than our Moon", 9, ImpactParams(), "One, lighter than our Moon"),
    Preset("Moon swarm", Leaves.MOONS, "Six or more, up to 0.7 Moons", 17, ImpactParams(angleDeg = 55f, velocity = 1.0f, massRatio = 0.25f), "Three, up to 0.3 Moons"),
    Preset("Just a ring", Leaves.RING, "1.5 Moons of rock, no big lump", 12, ImpactParams(angleDeg = 30f, velocity = 1.1f, massRatio = 0.45f)),
    Preset("Theia survives", Leaves.THEIA, "She flies on, a bit smaller", 2, ImpactParams(angleDeg = 60f, velocity = 1.35f, massRatio = 0.18f)),
    Preset("Swallowed up", Leaves.NOTHING, "Next to nothing in orbit", 3, ImpactParams(angleDeg = 5f, velocity = 1.2f, massRatio = 0.13f)),
    Preset("Small and fast", Leaves.SPRAY, "Rock flies off, no Moon", 3, ImpactParams(angleDeg = 20f, velocity = 2.0f, massRatio = 0.05f)),
    Preset("Equal halves", Leaves.SWARM, "3 Moons of rock in orbit", 12, ImpactParams(angleDeg = 40f, velocity = 1.02f, massRatio = 0.45f), "Nearly 4 Moons of rock in orbit"),
    Preset("Synestia", Leaves.CLOUD, null, 5, ImpactParams(angleDeg = 15f, velocity = 1.2f, massRatio = 0.45f, earthSpin = 9f, theiaSpin = 9f), "A glowing doughnut of vapor"),
    Preset("Stuck", Leaves.STUCK, "Two worlds turn as one", 3, ImpactParams(angleDeg = 45f, velocity = 1.0f, massRatio = 0.2f, small = true)),
    Preset("Torn off", Leaves.TORN, "Leaves a small solid moon", 8, ImpactParams(angleDeg = 60f, velocity = 1.0f, massRatio = 0.2f, small = true)),
)

/** What a crash is made of. Each kind has a page of its own, with sliders that fit it. */
enum class Kind {
    /** Earth and Theia, or two small worlds. */
    PLANETS,
    /** A black hole and what goes by it, or two stars that meet. */
    STARS,
    /** Two of them on their way past each other. */
    GALAXIES,
    /** Anything, placed by the user. */
    SANDBOX,
}

/** The ready-made ones of a kind. */
val Kind.presets: List<Preset>
    get() = when (this) {
        Kind.PLANETS -> PRESETS
        Kind.STARS -> SCENES
        Kind.GALAXIES -> GALAXIES
        Kind.SANDBOX -> SANDBOXES
    }

/** The ready-made crash or scene that these settings are. */
val ImpactParams.ready: Preset? get() = (if (galaxies) GALAXIES else if (scene) SCENES + SANDBOXES else PRESETS).find { it.fits(this) }

/** The kind at hand. What the two sliders for [Kind.STARS] cannot tell belongs into the sandbox, and there is anything the user has taken there. */
val SimUiState.kind: Kind
    get() = when {
        !params.scene -> Kind.PLANETS
        params.galaxies -> Kind.GALAXIES
        sandbox || !params.bodies.areTwoThatMeet -> Kind.SANDBOX
        else -> Kind.STARS
    }

/**
 * The crash is [params] now. What is none of the ready-made ones stays at hand as the user's own, one of each kind, and so
 * does the kind of rock.
 */
fun SimUiState.withCrash(params: ImpactParams): SimUiState {
    // How stars meet says nothing about planets or galaxies, nor the other way around. The engine has not looked at the new ones yet.
    val alike = params.scene == this.params.scene && params.galaxies == this.params.galaxies
    val next = copy(params = params, preview = if (alike) preview else ApproachPreview())
    val ready = next.kind.presets.find { it.fits(params) }
    return next.copy(
        own = if (ready == null) own + (next.kind to params) else own,
        last = last + (next.kind to params),
        ownRock = if (ready?.needsRealRock == true) ownRock else params.realRock,
    )
}

/** What was set up last of a kind: where a tap on its name goes. */
fun SimUiState.lastOf(kind: Kind): ImpactParams =
    if (kind == this.kind) params else (last[kind] ?: own[kind] ?: kind.presets.first().params).calculatedLike(usual)

/** The planets that the night lab lets crash: those at hand, or the last there were. */
val SimUiState.labWorld: ImpactParams get() = lastOf(Kind.PLANETS)

/** What the next crash is calculated like: as [SimUiState.params], with the user's own kind of rock. */
val SimUiState.usual: ImpactParams get() = params.copy(realRock = ownRock)

/** The Moon range: angles and speeds, over escape speed, that together left a Moon's mass in orbit when they were tried. */
class MoonZone(private val angles: ClosedFloatingPointRange<Float>, private val speeds: ClosedFloatingPointRange<Float>, graze: Float) {
    /** A light Theia needs more than escape speed: no speed is left for a graze. */
    private val graze = if (speeds.start < SLOW) graze else angles.endInclusive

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

/** The same with real rock, which leaves less in orbit after a steep hit. */
private val MEASURED_REAL = listOf(
    Measured(0.10f, 45f, 46f, 1.03f, 1.08f, 46f),
    Measured(0.13f, 44f, 46f, 0.97f, 1.07f, 52f),
    Measured(0.18f, 39f, 46f, 0.97f, 1.05f, 52f),
    Measured(0.25f, 38f, 45f, 0.97f, 1.05f, 55f),
    Measured(0.45f, 34f, 45f, 0.97f, 1.05f, 52f),
)

/** From this mass on the crashes that were tried left a Moon's mass with any spin and any share of iron. */
private const val HEAVY = 0.25f

/**
 * Why there is no Moon range for [params], or null if there is one. The crashes that were tried like this left less than
 * a Moon's mass; other angles and speeds were tried for the light Theia only, so it is no forecast.
 */
fun noRangeBecause(params: ImpactParams): String? = when {
    params.small -> "No Moon range for small worlds"
    params.massRatio < MEASURED.first().mass -> "No Moon range at this mass"
    params.massRatio >= HEAVY -> null
    params.earthSpin <= -3f -> "No Moon range at this spin"
    params.theiaSpin >= (if (params.realRock) 6f else 7f) -> "No Moon range at this spin"
    params.coreFraction >= 0.65f -> "No Moon range at this iron share"
    else -> null
}

/** The Moon range for a Theia as heavy as in [params], or null if there is none. Outside of it nothing is claimed. */
fun moonZone(params: ImpactParams): MoonZone? {
    if (noRangeBecause(params) != null) return null
    val measured = if (params.realRock) MEASURED_REAL else MEASURED
    val mass = params.massRatio.coerceAtMost(measured.last().mass)
    val next = measured.indexOfFirst { it.mass >= mass }
    val b = measured[next]
    val a = measured[(next - 1).coerceAtLeast(0)]
    val share = if (a === b) 1f else (mass - a.mass) / (b.mass - a.mass)
    fun between(value: (Measured) -> Float) = value(a) + (value(b) - value(a)) * share
    return MoonZone(between { it.angle }..between { it.toAngle }, between { it.speed }..between { it.toSpeed }, between { it.graze })
}
