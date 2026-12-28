package com.issisx.theia.model

import com.issisx.theia.ui.ownText
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CrashesTest {
    @Test fun `a ready-made crash stays one with another seed, particle count and engine`() {
        for (preset in PRESETS) assertEquals(listOf(preset), PRESETS.filter { it.fits(preset.params.copy(seed = 7, particles = 250_000, shockEngine = true)) })
    }

    @Test fun `what the sliders were set to is there again after trying a ready-made crash`() {
        val start = SimUiState()
        assertNull(start.withCrash(PRESETS[1].params).own)
        val mine = ImpactParams(angleDeg = 5f, velocity = 1.82f)
        val elsewhere = start.withCrash(mine).withCrash(PRESETS[2].params)
        assertEquals(PRESETS[2].params, elsewhere.params)
        assertEquals(mine, elsewhere.own)
    }

    @Test fun `a ready-made crash that leaves no Moon does not lie in the Moon range, and the ones it is made for do`() {
        val inside = PRESETS.filter { moonZone(it.params)?.holds(it.params.angleDeg, it.params.velocity) == true }.map { it.name }
        assertEquals(listOf("One big moon", "Moon swarm", "Equal halves"), inside)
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

    @Test fun `every crash measured inside the marks left a Moon's mass in orbit`() {
        var inside = 0
        for ((mass, crashes) in measured) for (crash in crashes.split(", ")) {
            val (angle, speed, orbit) = crash.split(" ").map { it.toFloat() }
            if (moonZone(ImpactParams(massRatio = mass))?.holds(angle, speed) != true) continue
            inside++
            assertTrue("$mass at $crash", orbit >= 1f)
        }
        assertTrue("$inside", inside >= 10)
    }

    @Test fun `outside the marks nothing is promised, because some crashes there leave a Moon's mass too`() {
        val steep = ImpactParams(angleDeg = 35f, velocity = 1.15f, massRatio = 0.25f)
        assertTrue("35 1.15 2.54" in measured.getValue(steep.massRatio))
        assertEquals("Outside the Moon range", ownText(steep))
    }

    @Test fun `each slider has a mark that can be reached, whatever the other one is set to`() {
        for (mass in 10..50) for (angle in 0..85) for (speed in 80..120) {
            val zone = moonZone(ImpactParams(massRatio = mass / 100f))!!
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

    @Test fun `there is no Moon range for a spin or an iron core that left less than a Moon's mass`() {
        for ((params, orbit) in spunOrIron) {
            assertEquals("$params", orbit < 1f, noRangeBecause(params) != null)
            assertEquals("$params", orbit >= 1f, moonZone(params)?.holds(43f, 1.02f) == true)
        }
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
