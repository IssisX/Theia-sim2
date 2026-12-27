package com.issisx.theia.engine

import kotlin.math.abs
import kotlin.math.sqrt
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ThunderTest {
    /** Plays [seconds] of it and gives back what a listener gets. */
    private fun Thunder.play(seconds: Double, on: Boolean = true): FloatArray {
        val sound = FloatArray(2 * BLOCK * (seconds * 100).toInt())
        val block = FloatArray(2 * BLOCK)
        for (at in sound.indices step block.size) {
            render(block, BLOCK, on)
            block.copyInto(sound, at)
        }
        return sound
    }

    private fun loudness(sound: FloatArray) = sqrt(sound.sumOf { it.toDouble() * it } / sound.size)

    @Test fun `nothing happens, nothing is heard`() {
        val thunder = Thunder(RATE)
        val block = FloatArray(2 * BLOCK) { 1f }
        repeat(300) { assertFalse(thunder.render(block, BLOCK, on = true)) }
        assertTrue(block.all { it == 0f })
    }

    @Test fun `a hit is heard at once, dies away and ends`() {
        val thunder = Thunder(RATE)
        thunder.play(0.5)
        thunder.hit(1f)
        val parts = List(5) { loudness(thunder.play(0.5)) }
        assertTrue("$parts", parts[0] > 0.2)
        for ((louder, quieter) in parts.zipWithNext()) assertTrue("$parts", quieter < louder)
        thunder.play(12.0)
        assertFalse(thunder.render(FloatArray(2 * BLOCK), BLOCK, on = true))
    }

    @Test fun `a harder hit is louder, and never too loud`() {
        val heard = listOf(0.3f, 0.6f, 1f, 1.2f).map { strength ->
            val thunder = Thunder(RATE)
            thunder.hit(strength)
            val sound = thunder.play(1.0)
            assertTrue(sound.all { abs(it) <= 1 })
            loudness(sound)
        }
        for ((softer, harder) in heard.zipWithNext()) assertTrue("$heard", harder > softer)
        // As bad as it gets: four hits on top of each other in the strongest fronts there are.
        val thunder = Thunder(RATE)
        thunder.force = 1.2f
        val sound = List(4) { thunder.hit(1.2f); thunder.play(0.1) } + thunder.play(1.0)
        assertTrue(sound.all { part -> part.all { abs(it) <= 1 } })
    }

    @Test fun `two hits at the same time are both heard`() {
        fun play(vararg strengths: Float) = Thunder(RATE).run {
            strengths.forEach(::hit)
            loudness(play(0.5))
        }
        val both = play(0.4f, 0.5f)
        assertTrue(both > 1.1 * play(0.5f))
        assertEquals(both, play(0.5f, 0.4f), 0.02 * both)
    }

    @Test fun `a hit that nobody heard does not come later`() {
        val thunder = Thunder(RATE)
        thunder.hit(1f)
        thunder.drop()
        assertEquals(0.0, loudness(thunder.play(0.5)), 0.0)
        thunder.hit(1f)
        thunder.play(0.1, on = false)
        assertEquals(0.0, loudness(thunder.play(0.5)), 0.0)
        thunder.hit(1f)
        assertTrue(loudness(thunder.play(0.5)) > 0.2)
    }

    @Test fun `the roar follows the shock fronts and is quieter once it goes on and on`() {
        val thunder = Thunder(RATE)
        thunder.play(0.2)
        thunder.force = 1f
        val begins = loudness(thunder.play(1.0))
        thunder.play(10.0)
        val goesOn = loudness(thunder.play(1.0))
        thunder.force = 0f
        thunder.play(6.0)
        val after = loudness(thunder.play(1.0))
        assertTrue("$begins, $goesOn, $after", begins > 1.5 * goesOn && goesOn > 0.01 && after < 0.1 * goesOn)
    }

    @Test fun `coming into the middle of a run is no hit`() {
        val new = Thunder(RATE).apply { play(0.1); force = 0.25f }
        val old = Thunder(RATE).apply { force = 0.25f }
        val hit = loudness(new.play(0.5))
        val entered = loudness(old.play(0.5))
        assertTrue("$hit, $entered", entered < 0.2 * hit)
    }

    @Test fun `when time stops, it fades at once, and nothing is left of it for later`() {
        val thunder = Thunder(RATE)
        thunder.hit(1f)
        val before = loudness(thunder.play(0.3))
        thunder.play(0.15, on = false)
        val block = FloatArray(2 * BLOCK)
        thunder.render(block, BLOCK, on = false)
        assertTrue(loudness(block) < 0.02 * before)
        thunder.play(1.0, on = false)
        assertFalse(thunder.render(block, BLOCK, on = false))
        assertEquals(0.0, loudness(thunder.play(1.0)), 0.0)
    }

    @Test fun `the same collision sounds the same`() {
        val twice = List(2) {
            val thunder = Thunder(RATE)
            thunder.hit(0.8f)
            thunder.play(0.5)
        }
        assertArrayEquals(twice[0], twice[1], 0f)
    }

    private companion object {
        const val RATE = 48_000
        const val BLOCK = RATE / 100
    }
}
