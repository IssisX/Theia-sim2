package com.issisx.theia.model

import kotlin.math.abs

/** Enum order is part of the native contract: ordinals cross JNI. */
enum class RunMode { STAGED, RUNNING, PAUSED, REPLAY }
enum class ViewMode { THERMAL, VELOCITY, MATERIAL, PHASE }
/** MANUAL: only fingers move the camera. */
enum class CameraSnap { AUTO, MANUAL, TOP, EDGE, TILT, IMPACT, DISK, TRACK, GROUND }
/** The last four are the bodies of a scene, see Scenes.kt. */
enum class BodyKind { EARTH, IMPACTOR, CLUMP, MOON_SEED, ESCAPING, PLANET, STAR, HOLE, GALAXY }

/** The same names as the labels in the picture (bodyName() in scene.cpp). */
internal fun bodyName(kind: BodyKind, ordinal: Int, small: Boolean = false): String = when (kind) {
    BodyKind.EARTH -> if (small) "BIG WORLD" else "EARTH"
    BodyKind.IMPACTOR -> if (small) "LITTLE WORLD" else "THEIA"
    BodyKind.CLUMP -> if (ordinal == 0) "DEBRIS" else "CLUMP-$ordinal"
    BodyKind.MOON_SEED -> if (ordinal > 1) "MOON-SEED-$ordinal" else "MOON-SEED"
    BodyKind.ESCAPING -> "EJECTA-$ordinal"
    BodyKind.PLANET -> if (ordinal == IS_EARTH) "EARTH" else counted("PLANET", ordinal)
    BodyKind.STAR -> counted("STAR", ordinal)
    BodyKind.HOLE -> counted("BLACK HOLE", ordinal)
    BodyKind.GALAXY -> listOf("GALAXY", "MILKY WAY", "ANDROMEDA", "MILKOMEDA").getOrNull(ordinal) ?: "GALAXY ${ordinal - 3}"
}

/** Bodies of a scene: 0 is the only one of its kind. */
private fun counted(name: String, ordinal: Int) = if (ordinal == 0) name else "$name $ordinal"

/** kIsEarth in scenario.h: the only planet of a scene that weighs one Earth. */
private const val IS_EARTH = 99
/** FLYBY: past a black hole, or two galaxies past each other. */
enum class EventKind { PEAK_IMPACT, RECOLLISION, FLYBY }

/** Slingshot: pull back to set the launch velocity, or move the impactor itself. */
enum class AimTool { PULL, MOVE }
enum class AimPlane { ORBITAL, SCREEN }

/** Bit n of the native overlay mask is the entry with ordinal n. */
enum class Overlay { GRID, ROCHE, ESCAPE, LABELS, TRAILS, SHOCKS }

/**
 * Impactor state relative to Earth, in Earth radii and code velocity units (7.91 km/s). Small worlds have units of their own,
 * see units.h.
 */
data class CustomLaunch(
    val x: Float, val y: Float, val z: Float,
    val vx: Float, val vy: Float, val vz: Float,
)

data class ImpactParams(
    /** Impact angle at contact: 0 is head-on, 90 is grazing. */
    val angleDeg: Float = 45f,
    /** Contact speed in units of the mutual escape speed. */
    val velocity: Float = 1.05f,
    /** Impactor mass as a fraction of the total. */
    val massRatio: Float = 0.13f,
    /** Iron mass fraction of both bodies. */
    val coreFraction: Float = 0.30f,
    /** Multiplier on physical radiative cooling; 0 switches cooling off. */
    val coolingBoost: Float = 500f,
    val seed: Long = 4527,
    /** 0 lets the app choose for this device. */
    val particles: Int = 0,
    /** Set by the slingshot; overrides angle and velocity. */
    val custom: CustomLaunch? = null,
    /** Turns in 24 hours before the impact: above 0 with the orbit, below against it. */
    val earthSpin: Float = 0f,
    val theiaSpin: Float = 0f,
    /** Shock fronts half as thick, for about a fifth more work. */
    val shockEngine: Boolean = false,
    /** Rock and iron as measured, which take up heat to melt and to boil. Else simple formulas. Counts from the start of a run. */
    val realRock: Boolean = false,
    /** Two cold worlds about as big as Pluto instead of Earth and Theia: their rock is stronger than their own pull. */
    val small: Boolean = false,
    /** A scene of planets, stars and black holes, or one of galaxies. Then all above that is about Earth and Theia counts for nothing. */
    val bodies: List<PlacedBody> = emptyList(),
) {
    val scene: Boolean get() = bodies.isNotEmpty()
    /** There all is measured by the Sun, and nothing is made of rock. */
    val stars: Boolean get() = bodies.any { it.type == BodyType.STAR }
    /** There time goes by millions of years, and all is made of stars, gas and dark matter. */
    val galaxies: Boolean get() = bodies.any { it.type == BodyType.GALAXY }
    /** Whether anything is made of rock and iron. */
    val rocky: Boolean get() = !stars && !galaxies

    /** What the two are called. */
    val target: String get() = if (small) "Big world" else "Earth"
    val impactor: String get() = if (small) "Little world" else "Theia"

    /** Moon masses of both together. */
    val bothLunar: Double get() = if (small) 0.167 else 82.9

    /** This crash, calculated as [other] is: seed, particles, engine and kind of rock are the user's own, not part of a crash. */
    fun calculatedLike(other: ImpactParams) =
        copy(seed = other.seed, particles = other.particles, shockEngine = other.shockEngine, realRock = other.realRock)

    companion object {
        val ANGLE = 0f..85f
        val VELOCITY = 0.8f..3.0f
        val MASS_RATIO = 0.02f..0.5f
        val CORE_FRACTION = 0.05f..0.7f
        val COOLING = 0f..5000f
        val SPIN = -9f..9f
        val PARTICLE_CHOICES = listOf(0, 10_000, 20_000, 50_000, 100_000, 150_000, 200_000, 250_000)

        /** The choice nearest to [count], which an old saved run or an older version may have left. */
        fun nearestChoice(count: Int): Int =
            if (count <= 0) 0 else PARTICLE_CHOICES.drop(1).minBy { abs(it - count) }
    }
}

/** What the staged approach leads to. */
data class ApproachPreview(
    val hits: Boolean = true,
    val impactAngleDeg: Float = 45f,
    val impactSpeedKms: Float = 0f,
    /** Impact speed over mutual escape speed. */
    val impactSpeedRatio: Float = 1.05f,
    /** Closest approach of the surfaces in Earth radii when the bodies miss. */
    val missDistance: Float = 0f,
    /** Offset between the centers across the line of flight, in contact distances. */
    val impactParameter: Float = 0f,
    /** Total angular momentum over that of today's Earth-Moon system. */
    val angularMomentum: Float = 0f,
    val speedAtInfinityKms: Float = 0f,
    /** Of a scene: the first two that meet, or null if nobody does. */
    val meeting: Meeting? = null,
    /** Of a scene with stars: the speed at the bright end of the colors for speed. */
    val topSpeedKms: Float = 0f,
) {
    /** The speed that two such planets reach when nothing but their gravity pulls them together; 0 while it is not known. */
    val escapeKms: Float get() = if (impactSpeedRatio > 0) impactSpeedKms / impactSpeedRatio else 0f
}

/** Two bodies of a scene that touch, or one that goes by a black hole. */
data class Meeting(
    val touch: Boolean,
    val hours: Double,
    /** Between their middles at the nearest, in Earth radii. */
    val distance: Double,
    /** Where the two touch, or where the black hole tears the other one. */
    val torn: Double,
    val speedKms: Double,
)

/** How much of a run the shock engine has calculated. In the order of the engine and of the saved runs. */
enum class ShockShare { NONE, ALL, PART }

data class Telemetry(
    val mode: RunMode = RunMode.STAGED,
    /** Simulated time on screen, and the end of the recording. */
    val hours: Double = 0.0,
    val endHours: Double = 0.0,
    /** Progress of the pre-launch relaxation; START takes effect at 1. */
    val settling: Float = 0f,
    val launchPending: Boolean = false,
    val energyDriftPct: Double = 0.0,
    val angularMomentumDriftPct: Double = 0.0,
    /** Total angular momentum over that of today's Earth-Moon system. */
    val angularMomentum: Double = 0.0,
    val peakTempK: Double = 0.0,
    val maxSpeedKms: Double = 0.0,
    /** Shares of the total mass. In galaxies the first one is something else: how many Suns are born there in a year. */
    val vaporPct: Double = 0.0,
    val meltPct: Double = 0.0,
    val escapingPct: Double = 0.0,
    val diskMassLunar: Double = 0.0,
    val diskIronPct: Double = 0.0,
    val moonSeedMassLunar: Double = 0.0,
    /** Earth masses, Earth radii, Earth radii. */
    val planetMass: Double = 0.0,
    val planetRadius: Double = 0.0,
    val rocheLimit: Double = 0.0,
    /** Of a scene, shares of all matter: still in stars and planets, and gone in black holes. */
    val wholePct: Double = 0.0,
    val swallowedPct: Double = 0.0,
    /** Length of one physics step in simulated seconds. */
    val stepSeconds: Double = 0.0,
    val stepsPerSecond: Double = 0.0,
    /** Simulated hours per real second, as achieved. */
    val rate: Double = 0.0,
    /** The fastest pace the phone manages with these particles, 1 = normal; 0 = not known yet. */
    val reach: Double = 0.0,
    val speed: Float = 1f,
    /** Replay is moving (false = parked on a frame). */
    val playing: Boolean = false,
    val fps: Double = 0.0,
    val gpuMs: Double = 0.0,
    val renderScale: Double = 0.0,
    val particles: Int = 0,
    val thermalStatus: Int = 0,
    /** Thermal share of the full physics budget, 0..1. */
    val duty: Double = 1.0,
    val recordedMb: Double = 0.0,
    /** Hours at which this run was branched from a replay, or negative. */
    val branchedAtHours: Double = -1.0,
    val shockShare: ShockShare = ShockShare.NONE,
)

data class Bookmark(
    val hours: Double,
    val kind: EventKind,
    /** Relative to the strongest event of the run, 0..1. */
    val strength: Float,
    val impactorMassLunar: Double,
)

data class Body(
    val id: Int,
    val kind: BodyKind,
    val name: String,
    val massLunar: Double,
    /** Earth radii. */
    val distance: Double,
    val semiMajorAxis: Double,
    val periapsis: Double,
    val eccentricity: Double,
    /** Infinite when unbound. */
    val periodHours: Double,
    val inclinationDeg: Double,
    val ironPct: Double,
    val meanTempK: Double,
)

data class OutcomeMetrics(
    val diskMassLunar: Double,
    val diskIronPct: Double,
    val escapingPct: Double,
    val peakTempK: Double,
    val moonSeedMassLunar: Double,
    val planetMass: Double,
    val energyDriftPct: Double,
    val angularMomentumDriftPct: Double,
    /** Of a scene, see [Telemetry]. */
    val wholePct: Double = 0.0,
    val swallowedPct: Double = 0.0,
)

/** A saved run: what it was, how it went, and usually a file that brings it back as it was left. */
data class Experiment(
    val id: Long,
    val name: String,
    val savedAtMillis: Long,
    val params: ImpactParams,
    /** Particle count actually used (never 0). */
    val particles: Int,
    val hours: Double,
    val branchedAtHours: Double?,
    val outcome: OutcomeMetrics,
    val shockShare: ShockShare = ShockShare.NONE,
    /** Size of its file; 0 when only its settings and results were kept, as in the app's first versions. */
    val fileBytes: Long = 0,
)

/** A run on its way to or from storage. */
sealed interface Filing {
    data class Saving(val progress: Float) : Filing
    data class Loading(val id: Long) : Filing
}
