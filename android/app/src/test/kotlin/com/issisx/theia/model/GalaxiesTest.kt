package com.issisx.theia.model

import com.issisx.theia.ui.GALAXY_SCALE
import com.issisx.theia.ui.GALAXY_SPEED_SCALE
import com.issisx.theia.ui.NEAR_GALAXY_SCALE
import com.issisx.theia.ui.billionsAt
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs
import kotlin.math.log10

class GalaxiesTest {
    private val meeting = GALAXIES[0].params.bodies

    private fun List<PlacedBody>.sum(of: (PlacedBody) -> Float) = sumOf { (it.mass * of(it)).toDouble() } / sumOf { it.mass.toDouble() }

    @Test fun `the ready-made ones are ours and its neighbor, on a page of their own`() {
        for (preset in GALAXIES) {
            val (ours, theirs) = preset.params.bodies
            assertEquals("the engine knows them by their masses", listOf(1010f, 1400f), listOf(ours.mass, theirs.mass))
            assertTrue(preset.params.scene && preset.params.galaxies && !preset.params.stars && !preset.params.rocky)
            assertEquals(Kind.GALAXIES, SimUiState(params = preset.params).kind)
            assertEquals(preset, preset.params.copy(seed = 7, particles = 150_000, shockEngine = true, realRock = true).ready)
            assertNull(Pass.of(preset.params.bodies))
            assertNull(Encounter.of(preset.params.bodies))
        }
    }

    @Test fun `how near and how fast they pass is the same told by places`() {
        for ((a, b) in listOf(1010f to 1400f, 100f to 5000f, 300f to 300f)) for (closest in listOf(3f, 20f, 48f, 90f, 130f)) for (speed in listOf(0.6f, 0.8f, 1f, 1.5f, 2f)) {
            val swing = Swing(a, b, closest, speed, lies = 5, otherLies = 77)
            val bodies = swing.bodies()
            assertTrue("$swing", bodies.all { abs(it.x) <= 12 && abs(it.vx) <= 4 && abs(it.vy) <= 4 })
            assertEquals("they stay where they are, $swing", 0.0, bodies.sum { it.x }, 1e-5)
            assertEquals("$swing", 0.0, bodies.sum { it.vx }, 1e-5)
            assertEquals("$swing", 0.0, bodies.sum { it.vy }, 1e-5)
            val told = Swing.of(bodies)!!
            assertEquals("$swing", closest, told.closest, 0.01f * closest)
            assertEquals("$swing", listOf(a, b), listOf(told.mass, told.otherMass))
            assertEquals("$swing", listOf(5, 77), listOf(told.lies, told.otherLies))
            // Slower than that and they would come nearer. Then they start at the far end of their orbit.
            if (abs(told.speed - speed) > 0.005f) assertTrue("$swing: ${told.speed}", told.speed > speed)
        }
    }

    @Test fun `moving a slider and back finds the ready-made one again`() {
        val told = Swing.of(meeting)!!
        val snapped = told.copy(closest = NEAR_GALAXY_SCALE.snap(told.closest), speed = GALAXY_SPEED_SCALE.snap(told.speed))
        assertEquals(48f to 1.06f, snapped.run { closest to speed })
        assertTrue(GALAXIES[0].fits(GALAXIES[0].params.copy(bodies = snapped.copy(closest = 70f).bodies().let { Swing.of(it)!!.copy(closest = 48f) }.bodies())))
    }

    @Test fun `each mass has its place on a slider and comes back from it as a round number`() {
        for (billions in listOf(100f, 200f, 500f, 1010f, 1400f, 5000f)) assertEquals(billions, billionsAt(log10(billions)), 0.006f * billions)
        for (step in 0..200) {
            val at = billionsAt(GALAXY_SCALE.snap(2f + 1.699f * step / 200))
            assertTrue("$at", at in 100f..5000f)
            assertEquals("and stays there", at, billionsAt(log10(at)), 0f)
        }
    }

    @Test fun `anything else is no swing`() {
        val (ours, theirs) = meeting
        for (bodies in listOf(emptyList(), listOf(ours), listOf(ours, theirs, ours), listOf(ours, PlacedBody(BodyType.STAR, 1f)))) assertNull(Swing.of(bodies))
    }

    @Test fun `they survive the settings to the last digit`() = assertEquals(meeting, PlacedBody.read(PlacedBody.write(meeting)))
}
