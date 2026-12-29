package com.issisx.theia.model

import com.issisx.theia.ui.ownText
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CrashesTest {
    @Test fun `a ready-made crash stays one with another seed, particle count, engine and kind of rock`() {
        for (preset in PRESETS) assertEquals(listOf(preset), PRESETS.filter { it.fits(preset.params.copy(seed = 7, particles = 250_000, shockEngine = true, realRock = true)) })
    }

    @Test fun `a crash that needs real rock ticks it for itself only`() {
        val synestia = PRESETS.single { it.needsRealRock }
        fun SimUiState.pick(preset: Preset) = withCrash(preset.like(usual))
        val picked = SimUiState().pick(synestia)
        assertTrue(picked.params.realRock && synestia.fits(picked.params))
        assertEquals(PRESETS[0].params, picked.pick(PRESETS[0]).params)
        assertNull(PRESETS.find { it.fits(picked.params.copy(realRock = false)) })
        val real = SimUiState().withCrash(PRESETS[1].params.copy(realRock = true)).pick(synestia).pick(PRESETS[0])
        assertEquals(PRESETS[0].params.copy(realRock = true), real.params)
    }

    @Test fun `what the sliders were set to is there again after trying a ready-made crash`() {
        val start = SimUiState()
        assertNull(start.withCrash(PRESETS[1].params).own[Kind.PLANETS])
        val mine = ImpactParams(angleDeg = 5f, velocity = 1.82f)
        val elsewhere = start.withCrash(mine).withCrash(PRESETS[2].params)
        assertEquals(PRESETS[2].params, elsewhere.params)
        assertEquals(mine, elsewhere.own[Kind.PLANETS])
    }

    @Test fun `a ready-made crash that leaves no Moon does not lie in the Moon range, and the ones it is made for do`() {
        for (realRock in listOf(false, true)) {
            val inside = PRESETS.filter { moonZone(it.params.copy(realRock = realRock))?.holds(it.params.angleDeg, it.params.velocity) == true }
            assertEquals(listOf("One big moon", "Moon swarm", "Equal halves"), inside.map { it.name })
        }
    }

    @Test fun `small worlds make another crash of the same angle and speed, and say what they are`() {
        val small = PRESETS.filter { it.params.small }
        assertEquals(listOf("Stuck", "Torn off"), small.map { it.name })
        for (preset in small) {
            assertTrue(PRESETS.none { it.fits(preset.params.copy(small = false)) })
            assertNull(moonZone(preset.params))
            assertEquals("Two small, cold worlds", ownText(preset.params))
        }
    }

    /** Moon masses in orbit 14 hours after a start with 10,000 particles, per mass of Theia: angle, speed, result. */
    private val measured = mapOf(
        0.05f to "35 1 0, 35 1.05 0.02, 35 1.15 0, 45 1 0.13, 45 1.05 0.12, 45 1.15 0.36, 55 1 0.34, " +
            "55 1.05 0.14, 55 1.15 0.03",
        0.08f to "43 1 0.24, 43 1.1 0.43",
        0.1f to "42 1 0.49, 42 1.1 1.19, 44 1 0.76, 45 1.05 1.36",
        0.13f to "35 1 0.12, 35 1.05 0.18, 35 1.1 0.48, 35 1.15 0.68, 35 1.2 0.94, 38 1 0.39, 38 1.05 0.86, " +
            "38 1.1 1.14, 38 1.15 1.03, 38 1.2 1.02, 40 1 1.01, 40 1.1 1.2, 41 0.95 0.84, 41 0.97 1.01, " +
            "42 1 1.68, 42 1.05 1.67, 42 1.1 1.03, 42 1.15 0.97, 42 1.2 0.36, 43 0.9 0.75, 43 0.95 1.34, " +
            "45 1 1.99, 45 1.05 1.69, 45 1.1 1.45, 45 1.15 1.03, 45 1.2 0.11, 46 0.95 1.72, 46 1.07 2.23, " +
            "46 1.1 0.49, 47 1.05 1.71, 48 1 1.68, 48 1.05 0.51, 48 1.1 0.17, 48 1.15 0.04, 48 1.2 0.05, " +
            "52 0.97 1.37, 52 1 2.46, 52 1.05 0.08, 52 1.1 0.08, 52 1.15 0.02, 52 1.2 0.02, 55 1 0.12, " +
            "55 1.05 0.02, 55 1.1 0.06, 55 1.15 0.04, 55 1.2 0.06",
        0.18f to "38 0.95 1.09, 38 1 1.42, 38 1.1 2.42, 42 1.1 1.92, 45 1 1.88, 46 1.05 2.28, 46 1.06 2.78, " +
            "46 1.1 0.08, 52 0.97 3.18, 52 1 3",
        0.25f to "30 1 0.57, 30 1.1 1.35, 35 1 1.33, 35 1.05 1.47, 35 1.15 2.54, 36 0.95 1.19, 40 0.95 1.26, " +
            "45 1 3.33, 45 1.05 3.41, 45 1.1 0.08, 45 1.15 0.04, 48 1.05 0.15, 50 1 4.02, 55 0.97 3.95, " +
            "55 1 4.49, 55 1.05 0.01, 55 1.15 0",
        0.3f to "35 0.95 1.52",
        0.45f to "30 1 1.05, 30 1.1 1.5, 31 0.95 0.61, 34 0.97 1.26, 35 1 2.4, 35 1.05 2.44, 35 1.15 3.62, " +
            "40 0.95 2.31, 40 1.1 2.01, 45 1 3.69, 45 1.05 2, 45 1.1 0.01, 45 1.15 0.02, 48 1 4.15, " +
            "55 0.97 4.66, 55 1 6.73, 55 1.05 0, 55 1.15 0",
    )

    /** The same with real rock, 12 hours after a start with 8,000 particles. */
    private val measuredReal = mapOf(
        0.1f to "44 1.03 0.98, 44 1.08 1.05, 45 1.03 1.58, 45 1.08 1.29, 46 1.03 1.61, 46 1.08 1.51",
        0.13f to "41 0.97 0.59, 41 1.07 1.19, 42 0.97 0.93, 43 0.97 0.97, 43 1.07 2.15, 44 0.97 1.24, " +
            "44 1.07 1.77, 46 0.97 1.68, 46 1.07 1.92, 52 0.97 2, 52 1 1.95",
        0.18f to "38 0.97 0.96, 38 1.05 1.99, 39 0.97 1.34, 40 0.97 1.38, 40 1.05 2.21, 46 0.97 1.75, " +
            "46 1.05 2.46, 52 0.97 3.09, 52 1 2.75",
        0.25f to "36 0.97 1.11, 36 1.05 0.98, 38 0.97 1.1, 38 1.05 2.95, 45 0.97 2.7, 45 1.05 3.15, " +
            "52 1 3.25, 55 0.97 3.49, 55 1 3.21",
        0.45f to "34 0.97 1.9, 34 1.05 2.34, 35 0.97 2.22, 36 0.97 2.3, 36 1.05 2.91, 45 0.97 3.37, " +
            "45 1 4.45, 45 1.05 1.46, 48 1 6.22, 50 1 5.44, 52 0.97 6.33, 52 1 5.97, 55 0.97 5.77, " +
            "55 1 0.04",
    )

    @Test fun `every crash measured inside the marks left a Moon's mass in orbit`() {
        for ((realRock, all) in listOf(false to measured, true to measuredReal)) {
            var inside = 0
            for ((mass, crashes) in all) for (crash in crashes.split(", ")) {
                val (angle, speed, orbit) = crash.split(" ").map { it.toFloat() }
                if (moonZone(ImpactParams(massRatio = mass, realRock = realRock))?.holds(angle, speed) != true) continue
                inside++
                assertTrue("$mass at $crash, real rock $realRock", orbit >= 1f)
            }
            assertTrue("$inside", inside >= 10)
        }
    }

    @Test fun `outside the marks nothing is promised, because some crashes there leave a Moon's mass too`() {
        val steep = ImpactParams(angleDeg = 35f, velocity = 1.15f, massRatio = 0.25f)
        assertTrue("35 1.15 2.54" in measured.getValue(steep.massRatio))
        assertEquals("Outside the Moon range", ownText(steep))
    }

    @Test fun `each slider has a mark that can be reached, whatever the other one is set to`() {
        for (realRock in listOf(false, true)) for (mass in 10..50) for (angle in 0..85) for (speed in 80..120) {
            val zone = moonZone(ImpactParams(massRatio = mass / 100f, realRock = realRock))!!
            val angles = zone.anglesAt(speed / 100f)
            val speeds = zone.speedsAt(angle.toFloat())
            assertTrue("$mass $angle $speed", angles.start < angles.endInclusive && speeds.start < speeds.endInclusive)
            assertEquals(angle.toFloat() in angles && speed / 100f in speeds, zone.holds(angle.toFloat(), speed / 100f))
            // With the angle in its mark there is a speed that brings both in, and that is where the other mark lies.
            if (angle.toFloat() in angles) assertTrue(zone.holds(angle.toFloat(), (speeds.start + speeds.endInclusive) / 2))
        }
        assertTrue(!moonZone(ImpactParams(massRatio = 0.11f))!!.holds(47f, 1f))
        assertTrue(moonZone(ImpactParams(massRatio = 0.25f))!!.holds(55f, 1f))
    }

    /** The same for spins and iron, all at 43 degrees and 1.02 times escape speed. */
    private val spunOrIron = listOf(
        ImpactParams(massRatio = 0.13f, coreFraction = 0.1f) to 1.51f,
        ImpactParams(massRatio = 0.13f, coreFraction = 0.5f) to 1.60f,
        ImpactParams(massRatio = 0.13f, coreFraction = 0.6f) to 1.20f,
        ImpactParams(massRatio = 0.13f, coreFraction = 0.7f) to 0.78f,
        ImpactParams(massRatio = 0.13f, earthSpin = -9f) to 0.41f,
        ImpactParams(massRatio = 0.13f, earthSpin = -4f) to 0.94f,
        ImpactParams(massRatio = 0.13f, earthSpin = -3f) to 0.87f,
        ImpactParams(massRatio = 0.13f, earthSpin = -2f) to 1.40f,
        ImpactParams(massRatio = 0.13f, earthSpin = 4f) to 1.88f,
        ImpactParams(massRatio = 0.13f, earthSpin = 9f) to 2.46f,
        ImpactParams(massRatio = 0.13f, theiaSpin = -9f) to 1.01f,
        ImpactParams(massRatio = 0.13f, theiaSpin = -5f) to 1.79f,
        ImpactParams(massRatio = 0.13f, theiaSpin = 2f) to 2.17f,
        ImpactParams(massRatio = 0.13f, theiaSpin = 4f) to 1.86f,
        ImpactParams(massRatio = 0.13f, theiaSpin = 6f) to 2.42f,
        ImpactParams(massRatio = 0.13f, theiaSpin = 7f) to 0.48f,
        ImpactParams(massRatio = 0.13f, theiaSpin = 8f) to 0.61f,
        ImpactParams(massRatio = 0.13f, theiaSpin = 9f) to 0.36f,
        ImpactParams(massRatio = 0.25f, coreFraction = 0.7f) to 2.60f,
        ImpactParams(massRatio = 0.25f, earthSpin = -9f) to 1.31f,
        ImpactParams(massRatio = 0.25f, theiaSpin = 9f) to 1.35f,
    )

    /** With real rock. The Moon range leaves out more than it has to, but nothing that left less than a Moon's mass. */
    private val spunOrIronReal = listOf(
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, coreFraction = 0.1f, realRock = true) to 1.7f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, coreFraction = 0.5f, realRock = true) to 1.68f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, coreFraction = 0.6f, realRock = true) to 1.3f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, coreFraction = 0.7f, realRock = true) to 1.41f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, earthSpin = -4f, realRock = true) to 2.09f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, earthSpin = -3f, realRock = true) to 1.41f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, earthSpin = -2f, realRock = true) to 1.83f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, earthSpin = 9f, realRock = true) to 2.83f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, theiaSpin = -9f, realRock = true) to 1.91f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, theiaSpin = 2f, realRock = true) to 2.06f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, theiaSpin = 4f, realRock = true) to 1.76f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, theiaSpin = 5f, realRock = true) to 1.36f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, theiaSpin = 6f, realRock = true) to 0.94f,
        ImpactParams(angleDeg = 45f, velocity = 1.02f, massRatio = 0.13f, theiaSpin = 7f, realRock = true) to 0.98f,
        ImpactParams(angleDeg = 43f, velocity = 1.02f, massRatio = 0.25f, coreFraction = 0.7f, realRock = true) to 2.49f,
        ImpactParams(angleDeg = 43f, velocity = 1.02f, massRatio = 0.25f, earthSpin = -9f, realRock = true) to 1.46f,
        ImpactParams(angleDeg = 43f, velocity = 1.02f, massRatio = 0.25f, theiaSpin = 9f, realRock = true) to 1.99f,
    )

    @Test fun `there is no Moon range for a spin or an iron core that left less than a Moon's mass`() {
        for ((params, orbit) in spunOrIron) {
            assertEquals("$params", orbit < 1f, noRangeBecause(params) != null)
            assertEquals("$params", orbit >= 1f, moonZone(params)?.holds(43f, 1.02f) == true)
        }
        for ((params, orbit) in spunOrIronReal) {
            if (moonZone(params)?.holds(params.angleDeg, params.velocity) == true) assertTrue("$params", orbit >= 1f)
        }
        assertTrue(spunOrIronReal.count { (params, _) -> moonZone(params) != null } >= 8)
    }

    @Test fun `the marks move evenly with the mass, and there are none for a light Theia`() {
        assertNull(moonZone(ImpactParams(massRatio = 0.09f)))
        val zones = (10..50).map { moonZone(ImpactParams(massRatio = it / 100f))!! }
        for ((a, b) in zones.zipWithNext()) {
            val (from, to) = a.anglesAt(1.05f) to b.anglesAt(1.05f)
            assertTrue(to.start <= from.start && from.start - to.start <= 1.01f && to.start < to.endInclusive)
            assertTrue(b.speedsAt(45f).run { start < endInclusive })
        }
    }
}
