package com.issisx.theia.model

import kotlin.math.max
import kotlin.math.sqrt

/** What counts as an hour everywhere in the engine is so many million years for galaxies: units.h. */
const val MILLION_YEARS = 50.0

/** The masses by which the engine knows ours and its neighbor, in billions of Suns: scenario.h. */
private const val MILKY_WAY = 1010f
private const val ANDROMEDA = 1400f

/** How their discs lie, for the engine alone: liesAs() in galaxy.h of 0.45 and 2.2, and of 0.95 and -1. */
private const val OURS_LIES = 5_874_251
private const val THEIRS_LIES = 14_107_863

/** Two galaxies on their way past each other, told by how near and how fast instead of by places. */
data class Swing(
    /** In billions of Suns, dark matter and all. */
    val mass: Float,
    val otherMass: Float,
    /** Between their middles at the nearest, in thousands of light-years. */
    val closest: Float,
    /** At the start, over the speed with which they would never come back. */
    val speed: Float,
    val lies: Int = OURS_LIES,
    val otherLies: Int = THEIRS_LIES,
) {
    private val all = (mass + otherMass) * BILLION_SUNS

    /** Energy of a unit of mass at this distance, by the pull that the engine foresees their way with: galaxy_scene.cpp. */
    private fun depth(r: Double) = -FELT * all / sqrt(r * r + DEEP * DEEP)

    fun bodies(): List<PlacedBody> {
        val near = (closest / THOUSAND_LIGHT_YEARS).coerceAtMost(0.95 * START)
        var v = speed * sqrt(-2 * depth(START))
        var across = near * sqrt(v * v + 2 * (depth(START) - depth(near))) / START
        if (across > v) {  // Slower than that they would come nearer. So they start from the far end of their orbit.
            v = sqrt(2 * (depth(START) - depth(near)) / ((START / near) * (START / near) - 1))
            across = v
        }
        val ahead = sqrt(max(0.0, v * v - across * across))
        // The heavier one starts nearer to the middle and moves less, so that both together stay where they are.
        val share = otherMass.toDouble() / (mass + otherMass)
        return listOf(
            PlacedBody(
                BodyType.GALAXY, mass, x = (-START * share).toFloat(), vx = (ahead * share).toFloat(), vy = (-across * share).toFloat(), told = lies,
            ),
            PlacedBody(
                BodyType.GALAXY, otherMass, x = (START * (1 - share)).toFloat(), vx = (-ahead * (1 - share)).toFloat(), vy = (across * (1 - share)).toFloat(),
                told = otherLies,
            ),
        )
    }

    companion object {
        /** Ten thousand parsecs, the unit of their places, and a billion Suns in the unit of their masses: units.h. */
        private const val THOUSAND_LIGHT_YEARS = 32.6156
        private const val BILLION_SUNS = 5.6306e-4
        /** Between them at the start: 310,000 light-years, where their stars do not yet feel each other. */
        private const val START = 9.5
        private const val FELT = 0.55
        private const val DEEP = 0.3

        /** Null when [bodies] are something else than two galaxies. */
        fun of(bodies: List<PlacedBody>): Swing? {
            val (a, b) = bodies.takeIf { it.size == 2 && it.all { one -> one.type == BodyType.GALAXY } } ?: return null
            val way = Between(a, b)
            return Swing(a.mass, b.mass, 1f, 1f, a.told, b.told).run {
                val energy = way.speed * way.speed / 2 + depth(way.distance)
                /** Whether they swing by too fast to come as near as that. */
                fun turnsAt(r: Double) = r * sqrt(max(0.0, 2 * (energy - depth(r)))) < way.swing
                var low = 0.0
                var high = 1e-3
                while (high < way.distance && turnsAt(high)) low = high.also { high *= 1.05 }
                repeat(40) { val r = (low + high) / 2; if (turnsAt(r)) low = r else high = r }
                copy(closest = (high * THOUSAND_LIGHT_YEARS).toFloat(), speed = (way.speed / sqrt(-2 * depth(way.distance))).toFloat())
            }
        }
    }
}

/** Ready-made ones. What is said of each is what a run of 75,000 particles came to. */
val GALAXIES = listOf(
    Preset(
        "Two galaxies collide", Leaves.GALAXIES, "Long tails, then one galaxy", 22,
        ImpactParams(bodies = Swing(MILKY_WAY, ANDROMEDA, closest = 48f, speed = 1.06f).bodies()),
    ),
)
