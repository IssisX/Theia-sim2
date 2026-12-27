package com.issisx.theia.engine

import org.junit.Assert.assertEquals
import org.junit.Test

class HitsTest {
    private val clock = DoubleArray(Hits.CLOCK)
    private var count = 0
    private val hits = Hits()
    private val felt = mutableListOf<List<Float>>()

    /** As the engine notes a hit. */
    private fun hit(strength: Double) {
        clock[4 + count++ % 4] = strength
        clock[3] = count.toDouble()
    }
    private fun look() = hits.take(clock) { felt += it }

    @Test fun `every hit counts once, also when one picture passes several`() {
        look()
        hit(0.5)
        look()
        look()
        hit(0.25)
        hit(1.0)
        look()
        assertEquals(listOf(listOf(0.5f), listOf(0.25f, 1f)), felt)
    }

    @Test fun `of more than the clock keeps, the last ones count`() {
        look()
        for (k in 1..6) hit(k / 8.0)
        look()
        assertEquals(listOf(listOf(0.375f, 0.5f, 0.625f, 0.75f)), felt)
    }

    @Test fun `what nobody looked at is over`() {
        hit(1.0)
        look()  // came into the middle of a run
        hits.forget()
        hit(1.0)
        look()
        assertEquals(emptyList<List<Float>>(), felt)
    }
}
