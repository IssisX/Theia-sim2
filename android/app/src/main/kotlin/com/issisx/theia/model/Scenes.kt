package com.issisx.theia.model

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.asin
import kotlin.math.cbrt
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.sin
import kotlin.math.sqrt

/** What can stand in a scene. Enum order is part of the native contract. */
enum class BodyType { PLANET, STAR, HOLE, GALAXY }

/** So many bodies a scene can have, and so many black holes among them, as in scenario.h. */
const val MOST_BODIES = 8
const val MOST_HOLES = 4

/** What a body does at the start about the one it goes by: motion.h, in the same order. */
enum class Way { BY_HAND, FALLS, CIRCLES, PASSES, RESTS }

/** What the engine says of a body of a scene: which of its type it is, as in the picture, and what it does about which other one, -1 = none. */
data class Part(val ordinal: Int, val host: Int, val way: Way)

/**
 * A body of a scene as it is placed. The mass of a planet counts in Earths, that of a star or a black hole in Suns, that of a
 * galaxy in billions of them. Places are in Earth radii and speeds in units of 7.91 km/s, but where there is a star, in radii of
 * the Sun and units of 864 km/s, and for galaxies in units of 32,616 light-years and 874 km/s.
 */
data class PlacedBody(
    val type: BodyType, val mass: Float,
    val x: Float = 0f, val y: Float = 0f, val z: Float = 0f,
    val vx: Float = 0f, val vy: Float = 0f, val vz: Float = 0f,
    /** Share of iron in a planet. */
    val iron: Float = 0.3f,
    /** What it was told to do about which other one, or how a galaxy lies, for the engine alone: scenario.h. It goes wherever the scene is kept. */
    val told: Int = 0,
) {
    val numbers: List<Float> get() = listOf(mass, iron, x, y, z, vx, vy, vz, told.toFloat())

    companion object {
        /** So many numbers for each body go to the engine and come back: its type, then [numbers]. */
        const val NUMBERS = 10

        fun of(type: Int, numbers: List<Float>): PlacedBody {
            val (mass, iron, x, y, z) = numbers
            return PlacedBody(BodyType.entries[type], mass, x, y, z, numbers[5], numbers[6], numbers[7], iron, numbers.getOrElse(8) { 0f }.toInt())
        }

        /** One line for the settings and the database. */
        fun write(bodies: List<PlacedBody>): String = bodies.joinToString(";") { "${it.type} ${it.numbers.joinToString(" ")}" }

        /** Nothing at all if any of it cannot be read. Lines from before [told] end one number earlier. */
        fun read(line: String): List<PlacedBody> = runCatching {
            line.split(";").filter { it.isNotBlank() }.map { body ->
                val words = body.trim().split(" ")
                of(BodyType.valueOf(words[0]).ordinal, words.drop(1).map { it.toFloat() }.also { check(it.size in NUMBERS - 2..NUMBERS - 1) })
            }
        }.getOrDefault(emptyList())
    }
}

const val SUN_IN_EARTHS = 332_944.0
/** The mass of the Sun where lengths are radii of the Sun, so that gravity counts one as everywhere. */
private const val SUN = 0.255699
/** Speed of light in either unit. */
private const val LIGHT = 37_901.3
private const val LIGHT_AT_STARS = 347.088
/** Places farther out cannot be staged: kSceneReach in scenario.h. */
private const val FARTHEST = 1490.0
private const val SUN_RADIUS_MILES = 432_290.0
private const val EARTH_RADIUS_MILES = 3_958.8

/** Radius of a star of so many Suns, in radii of the Sun; star.cpp has the same. */
fun starRadius(suns: Double): Double = suns.pow(if (suns < 1) 0.8 else 0.57)

/** Radius of a rocky planet of so many Earths, in Earth radii. The engine works it out from the inside; this is near enough to place it. */
fun planetRadius(earths: Double): Double = 1.033 * earths.pow(0.27)

private fun radius(type: BodyType, mass: Float) = if (type == BodyType.STAR) starRadius(mass.toDouble()) else planetRadius(mass.toDouble())
private fun weight(type: BodyType, mass: Float, stars: Boolean) =
    if (type == BodyType.PLANET) mass.toDouble() else mass * if (stars) SUN else SUN_IN_EARTHS

internal class Between(a: PlacedBody, b: PlacedBody) {
    private val x = (b.x - a.x).toDouble()
    private val y = (b.y - a.y).toDouble()
    private val z = (b.z - a.z).toDouble()
    private val u = (b.vx - a.vx).toDouble()
    private val v = (b.vy - a.vy).toDouble()
    private val w = (b.vz - a.vz).toDouble()
    val distance = sqrt(x * x + y * y + z * z)
    val speed = sqrt(u * u + v * v + w * w)
    /** Angular momentum of a unit of mass. */
    val swing = sqrt((y * w - z * v).pow(2) + (z * u - x * w).pow(2) + (x * v - y * u).pow(2))
}

/** Something that goes by a black hole, told by how near and how fast instead of by places. */
data class Pass(
    /** Its mass in Suns. */
    val hole: Float,
    val type: BodyType,
    val mass: Float,
    /** Between the middles at the nearest, over the distance at which the hole tears it. */
    val closest: Float,
    /** At the start, over the speed with which it would never come back. */
    val speed: Float,
) {
    private val stars = type == BodyType.STAR
    private val pull = weight(BodyType.HOLE, hole, stars)
    private val all = pull + weight(type, mass, stars)
    private val horizon = 2 * pull / (if (stars) LIGHT_AT_STARS else LIGHT).pow(2)

    /** Where the hole tears it, in radii of the Sun or the Earth. */
    val torn: Double = radius(type, mass) * cbrt(pull / weight(type, mass, stars))
    private val start = min(max(START * torn, 3 * radius(type, mass)), FARTHEST)

    /** Energy of a unit of mass at this distance: hole.h has the same, with where it comes from. */
    private fun depth(r: Double): Double {
        val x = horizon / r
        return all / r * (-1 - x * (BEND * INNER / (1 - INNER * x) - 0.5 * OUTER))
    }

    /** What it swings by with to come as near as [r] with this [energy]. */
    private fun swingFor(r: Double, energy: Double) = r * sqrt(max(0.0, 2 * (energy - depth(r))))

    /** Between the middles at the nearest. */
    val miles: Double get() = closest * torn * if (stars) SUN_RADIUS_MILES else EARTH_RADIUS_MILES

    /** From where to where nothing stays whole, as [closest] counts. Null where the hole takes it in before that. */
    val tearing: ClosedFloatingPointRange<Float>? get() {
        val from = if (stars) (NEAR * horizon / torn).toFloat() else 0f
        return if (from < FULLY) from..FULLY else null
    }

    /** The heaviest hole, in Suns, that tears it when it comes as near as this. A heavier one takes it in whole. */
    val heaviest: Float get() = if (stars) (closest * torn / (NEAR * horizon)).pow(1.5).toFloat() * hole else Float.MAX_VALUE

    val end: End get() = when {
        stars && closest * torn < NEAR * horizon -> End.SWALLOWED
        closest <= FULLY -> End.TORN
        closest <= HARMLESS -> End.SHAVED
        else -> End.WHOLE
    }

    /** What becomes of it. */
    enum class End { SWALLOWED, TORN, SHAVED, WHOLE }

    fun bodies(): List<PlacedBody> {
        val near = min(closest * torn, 0.95 * start)
        val turn = max(near, NEAR * horizon)  // nearer than that nothing turns around any more
        var v = speed * sqrt(-2 * depth(start))
        var swing = swingFor(turn, v * v / 2 + depth(start))
        if (swing > v * start) {  // Slower than that it would come nearer. So it starts from the far end of its orbit.
            v = sqrt(2 * (depth(turn) - depth(start)) / (1 - (start / turn).pow(2)))
            swing = v * start
        }
        swing *= near / turn
        val across = swing / start
        return listOf(
            PlacedBody(BodyType.HOLE, hole),
            PlacedBody(type, mass, x = start.toFloat(), vx = -sqrt(max(0.0, v * v - across * across)).toFloat(), vy = across.toFloat()),
        )
    }

    companion object {
        /** It starts so many times as far out as the hole tears it: there it is still round. */
        private const val START = 2.0
        /** Horizons. Nothing circles a hole nearer than that, so the engine counts it as gone. */
        private const val NEAR = 3.0
        /** Tearing distances: nothing is left of a star that comes this near, and next to nothing is torn off outside of the other. */
        private const val FULLY = 0.54f
        private const val HARMLESS = 1.2f
        private const val BEND = 6.93265299
        private const val INNER = 0.39897949
        private const val OUTER = 2.53197265

        /** Null when [bodies] are something else than a black hole and one more. */
        fun of(bodies: List<PlacedBody>): Pass? {
            val hole = bodies.singleOrNull { it.type == BodyType.HOLE } ?: return null
            val other = bodies.singleOrNull { it !== hole } ?: return null
            val way = Between(hole, other)
            return Pass(hole.mass, other.type, other.mass, 1f, 1f).run {
                val edge = max(NEAR * horizon, 1e-3 * way.distance)
                if (way.distance <= edge) return copy(closest = (way.distance / torn).toFloat(), speed = 0f)
                val away = sqrt(-2 * depth(way.distance))
                val energy = (way.speed * way.speed - away * away) / 2
                fun turnsAt(r: Double) = swingFor(r, energy) < way.swing
                val near = if (!turnsAt(edge)) edge * way.swing / swingFor(edge, energy) else {
                    // On the way in, the first place where it swings by too fast to come any nearer.
                    var high = way.distance
                    while (0.98 * high > edge && !turnsAt(0.98 * high)) high *= 0.98
                    var low = max(0.98 * high, edge)
                    repeat(40) { val r = (low + high) / 2; if (turnsAt(r)) low = r else high = r }
                    high
                }
                copy(closest = (near / torn).toFloat(), speed = (way.speed / away).toFloat())
            }
        }
    }
}

/** Two stars or two planets on their way to a hit, told as the crash of Earth and Theia is. */
data class Encounter(
    val type: BodyType,
    val mass: Float,
    val otherMass: Float,
    /** At contact: 0 is head-on, 90 is grazing. */
    val angleDeg: Float,
    /** At contact, over the speed with which they would never come back. */
    val speed: Float,
) {
    private val stars = type == BodyType.STAR
    private val all = weight(type, mass, stars) + weight(type, otherMass, stars)
    private val contact = radius(type, mass) + radius(type, otherMass)

    fun bodies(): List<PlacedBody> {
        val v = speed * sqrt(2 * all / contact)
        val swing = contact * v * sin(angleDeg * PI / 180)
        val energy = v * v / 2 - all / contact
        // Too slow to have come from there: then from as far as it gets.
        val far = if (energy < 0) all / (-2 * energy) * (1 + sqrt(max(0.0, 1 + 2 * energy * (swing / all).pow(2)))) else Double.MAX_VALUE
        val start = min(START * contact, 0.98 * far)
        val across = swing / start
        val fast = 2 * (energy + all / start)
        return listOf(
            PlacedBody(type, mass),
            PlacedBody(type, otherMass, x = start.toFloat(), vx = -sqrt(max(0.0, fast - across * across)).toFloat(), vy = across.toFloat()),
        )
    }

    companion object {
        /** Contact distances between them at the start. */
        private const val START = 3.0

        /** Null when [bodies] are something else than two of a kind that have a surface. */
        fun of(bodies: List<PlacedBody>): Encounter? {
            val (a, b) = bodies.takeIf { it.size == 2 && it[0].type == it[1].type && (it[0].type == BodyType.STAR || it[0].type == BodyType.PLANET) } ?: return null
            val way = Between(a, b)
            return Encounter(a.type, a.mass, b.mass, 0f, 1f).run {
                val v = sqrt(max(0.0, way.speed * way.speed + 2 * all * (1 / contact - 1 / max(way.distance, contact))))
                val slant = if (v > 0) way.swing / (contact * v) else 0.0
                copy(angleDeg = (asin(min(slant, 1.0)) * 180 / PI).toFloat(), speed = (v / sqrt(2 * all / contact)).toFloat())
            }
        }
    }
}

/**
 * Ready-made scenes, black holes first. The words under each say what tests of it came to, with 10,000 particles. The names
 * fit into half a row of the narrow screen.
 */
val SCENES = listOf(
    pass("Star torn apart", Leaves.SHREDDED, "Its gas ends up in a ring", 5, Pass(100_000f, BodyType.STAR, 1f, closest = 0.22f, speed = 0.33f)),
    pass("Close shave", Leaves.SHAVED, "Loses 40 % and flies on", 4, Pass(100_000f, BodyType.STAR, 1f, closest = 0.72f, speed = 1f)),
    pass("Supermassive", Leaves.STREAK, "Our galaxy's own: one streak", 3, Pass(4_300_000f, BodyType.STAR, 14f, closest = 0.36f, speed = 1f)),
    pass("One gulp", Leaves.GULP, "The hole takes the star whole", 1, Pass(10_000_000f, BodyType.STAR, 1f, closest = 0.3f, speed = 1f)),
    pass("Earth torn up", Leaves.PULLED, "Drawn out like dough", 2, Pass((318 / SUN_IN_EARTHS).toFloat(), BodyType.PLANET, 1f, closest = 0.5f, speed = 1f)),
    hit("Suns merge", Leaves.MERGED, "7 % of the gas flies off", 5, Encounter(BodyType.STAR, 1f, 1f, angleDeg = 5f, speed = 1f)),
    hit("Dancing Suns", Leaves.DANCE, "Graze, come back, merge", 7, Encounter(BodyType.STAR, 1f, 1f, angleDeg = 60f, speed = 0.75f)),
    hit("Star eats star", Leaves.EATEN, "10 Suns swallow one", 5, Encounter(BodyType.STAR, 10f, 1f, angleDeg = 15f, speed = 1f)),
    hit("Blown to bits", Leaves.BLOWN, "Nothing left but gas", 1, Encounter(BodyType.STAR, 1f, 1f, angleDeg = 0f, speed = 5f)),
)

private fun pass(name: String, leaves: Leaves, outcome: String, hour: Int, pass: Pass) = Preset(name, leaves, outcome, hour, ImpactParams(bodies = pass.bodies()))
private fun hit(name: String, leaves: Leaves, outcome: String, hour: Int, hit: Encounter) = Preset(name, leaves, outcome, hour, ImpactParams(bodies = hit.bodies()))

/** The same bodies in the same places, as far as anybody could tell. */
fun List<PlacedBody>.sameAs(other: List<PlacedBody>): Boolean {
    val far = maxOf(1f, maxOfOrNull { maxOf(abs(it.x), abs(it.y), abs(it.z)) } ?: 0f)
    val fast = maxOf(1e-3f, maxOfOrNull { maxOf(abs(it.vx), abs(it.vy), abs(it.vz)) } ?: 0f)
    fun near(a: Float, b: Float, of: Float) = abs(a - b) <= 2e-3f * of
    return size == other.size && zip(other).all { (a, b) ->
        a.type == b.type && a.mass == b.mass && a.iron == b.iron &&
            near(a.x, b.x, far) && near(a.y, b.y, far) && near(a.z, b.z, far) &&
            near(a.vx, b.vx, fast) && near(a.vy, b.vy, fast) && near(a.vz, b.vz, fast)
    }
}

/** A black hole and something else, or two of a kind that have a surface: what [Pass] and [Encounter] tell. */
val List<PlacedBody>.areTwoThatMeet: Boolean get() = size == 2 && (this[0].type == this[1].type) != any { it.type == BodyType.HOLE }

/** The black hole in the middle of our galaxy, in Suns. */
private const val OUR_GIANT = 4_300_000f

/** Scenes to start from in the sandbox: each shows something else that can meet. What is said of them was tested like [SCENES]. */
val SANDBOXES = listOf(
    scene(
        "Two giants", Leaves.GIANTS, "Two stars eaten, one flung out", 4,
        hole(OUR_GIANT, -190f, vy = -40.82f), hole(OUR_GIANT, 190f, vy = 40.82f),
        star(10f, -430f, -330f, 30f, 33f, 33f), star(14f, 60f, 620f, 20f, 14f, -62f), star(0.6f, 324f, -600f, 54f, 11.4f, 57.2f),
    ),
    scene(
        "Ring of fire", Leaves.ARCS, "Six stars, drawn out into arcs", 3,
        hole(OUR_GIANT),
        *Array(6) { k ->
            val a = 0.3f + k * PI.toFloat() / 3
            star(if (k % 2 == 0) 14f else 5f, 330f * cos(a), 330f * sin(a), vx = -43.3f * sin(a), vy = 43.3f * cos(a))
        },
    ),
    scene(
        "Wrong way", Leaves.HEAD_ON, "Head-on, then down the hole", 3,
        hole(OUR_GIANT), star(10f, 380f, 270f, vx = 29.8f, vy = -41.95f), star(10f, 380f, -270f, vx = 29.8f, vy = 41.95f),
    ),
    scene(
        "Rogue hole", Leaves.ROGUE, "Tears a sun from its planets", 4,
        hole(10f, -0.636f, -0.273f, -0.036f, 0.078f, 0.0015f, 0.0038f), star(1f, 6.364f, 2.727f, 0.364f, -0.78f, -0.0149f, -0.038f),
        planet(1f, 8.464f, 2.727f, 0.364f, -0.78f, 0.334f, -0.038f), planet(3f, 4.964f, 5.127f, 0.364f, -1.042f, -0.168f, -0.038f),
        planet(8f, 6.964f, -0.873f, 0.364f, -0.0787f, -0.628f),
    ),
    scene(
        "Galaxy's heart", Leaves.HEART, "Three circle on, one is torn", 4,
        hole(OUR_GIANT), star(6f, 400f, vy = 56.08f), star(3f, -420f, 120f, 60f, 14.58f, 51.04f),
        star(10f, 100f, -560f, -40f, 45.32f, 8.094f), star(14f, -560f, -240f, 0f, 60.67f, -9.7f),
    ),
    scene(
        "Seven Suns", Leaves.SEVEN, "They all fall into one", 6,
        star(1.6f, 0.4f, 0.08f, -0.1f), star(1f, 5.1f, 0.88f, 0.5f, vy = 0.12f), star(0.7f, -1.4f, 5.08f, -0.6f, -0.12f),
        star(1.2f, -5.1f, -0.92f, 0.2f, vy = -0.12f), star(0.5f, 2.7f, -4.72f, -0.9f, 0.12f, 0f, 0.05f),
        star(0.8f, -3.5f, -5.52f, 0.6f, 0.1f, -0.1f), star(0.6f, 4.7f, 5.48f, -0.3f, -0.1f, 0.1f),
    ),
    scene(
        "Six worlds", Leaves.GATHERED, "One glowing world is left", 4,
        planet(1f, -0.9f, -0.19f, -0.1f), planet(0.7f, 3.6f, 0.81f, 0.3f), planet(0.5f, -4.4f, 3.61f, -0.1f),
        planet(0.6f, -3.5f, -4.79f, 0.2f), planet(0.3f, 2.1f, -5.69f, -0.5f), planet(0.4f, 5.1f, 6.01f, -0.1f),
    ),
    scene(
        "Bombardment", Leaves.HAIL, "Earth takes seven hits", 3,
        planet(1f, 0.101f, -0.516f, -0.071f, -0.0063f, 0.0778f, 0.0166f),
        planet(0.06f, 2.601f, 0.284f, 0.529f, -0.8715f, 0.1505f, -0.1667f), planet(0.1f, -3.099f, -2.116f, 0.829f, 0.6999f, 0.174f, -0.1608f),
        planet(0.05f, 1.301f, -4.916f, -1.071f, -0.3863f, 0.6703f, 0.1571f), planet(0.12f, -3.299f, 3.384f, -0.871f, 0.257f, -0.5279f, 0.1066f),
        planet(0.08f, 6.101f, -2.716f, 1.429f, -0.6018f, 0.119f, -0.1263f), planet(0.15f, 2.301f, 6.284f, 0.429f, -0.0658f, -0.5961f, -0.0374f),
        planet(0.06f, -7.499f, -2.916f, -1.071f, 0.5849f, 0.0916f, 0.077f),
    ),
)

private fun scene(name: String, leaves: Leaves, outcome: String, hour: Int, vararg bodies: PlacedBody) =
    Preset(name, leaves, outcome, hour, ImpactParams(bodies = bodies.toList()))
private fun hole(suns: Float, x: Float = 0f, y: Float = 0f, z: Float = 0f, vx: Float = 0f, vy: Float = 0f, vz: Float = 0f) =
    PlacedBody(BodyType.HOLE, suns, x, y, z, vx, vy, vz)
private fun star(suns: Float, x: Float = 0f, y: Float = 0f, z: Float = 0f, vx: Float = 0f, vy: Float = 0f, vz: Float = 0f) =
    PlacedBody(BodyType.STAR, suns, x, y, z, vx, vy, vz)
private fun planet(earths: Float, x: Float = 0f, y: Float = 0f, z: Float = 0f, vx: Float = 0f, vy: Float = 0f, vz: Float = 0f) =
    PlacedBody(BodyType.PLANET, earths, x, y, z, vx, vy, vz)
